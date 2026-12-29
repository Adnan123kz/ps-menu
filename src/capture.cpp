#include "capture.h"
#include "lang.h"

#include <objbase.h>
#include <shlobj.h>

#include <atomic>
#include <cstdarg>
#include <cwchar>
#include <deque>
#include <list>
#include <mutex>
#include <thread>

namespace capture {
namespace {

using capc::Action;
using capc::Tool;

static_assert(capc::kShift == VK_SHIFT && capc::kAlt == VK_MENU && capc::kSnapshot == VK_SNAPSHOT &&
                  capc::kWin == VK_LWIN && capc::kF1 == VK_F1 && capc::kF9 == VK_F9 && capc::kF10 == VK_F10,
              "codigos de tecla");

constexpr ULONGLONG kWait = 15000;  // cuánto se espera al archivo

std::atomic<LogFn> g_log{nullptr};
void Log(const wchar_t* fmt, ...) {
    LogFn fn = g_log.load();
    if (!fn) return;
    wchar_t buf[512];
    va_list ap;
    va_start(ap, fmt);
    vswprintf(buf, 512, fmt, ap);
    va_end(ap);
    buf[511] = 0;
    fn(std::wstring(L"Capturas: ") + buf);
}

std::mutex g_mutex;
std::deque<Result> g_results;
std::atomic<bool> g_quit{false};
std::atomic<int> g_checking{0};
std::atomic<bool> g_recording{false}, g_stopAsked{false};
std::atomic<ULONGLONG> g_recSince{0};

void Say(const std::wstring& text, bool ok) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_results.push_back({text, ok});
    while (g_results.size() > 4) g_results.pop_front();
}

// ---------------------------------------------------------------- registro (solo leer)
int Dword(const wchar_t* key, const wchar_t* name) {
    DWORD v = 0, size = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, nullptr, &v, &size) != ERROR_SUCCESS) return -1;
    return static_cast<int>(std::min<DWORD>(v, 0x7FFFFFFF));
}

int BarInstalled() {
    using Fn = LONG(WINAPI*)(PCWSTR, UINT32*, PWSTR*, UINT32*, WCHAR*);
    auto fn = reinterpret_cast<Fn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetPackagesByPackageFamily")));
    if (!fn) return -1;
    UINT32 count = 0, length = 0;
    const LONG r = fn(L"Microsoft.XboxGamingOverlay_8wekyb3d8bbwe", &count, nullptr, &length, nullptr);
    if (r == ERROR_INSUFFICIENT_BUFFER) return 1;
    if (r == ERROR_SUCCESS) return count ? 1 : 0;
    return -1;
}

std::wstring Known(const GUID& id) {
    wchar_t* base = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &base)) && base) dir = base;
    CoTaskMemFree(base);
    return dir;
}

// ---------------------------------------------------------------- archivos
void List(const std::wstring& dir, int depth, std::vector<std::wstring>& out) {
    if (dir.empty() || out.size() > 20000) return;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (d.cFileName[0] == L'.') continue;
        const std::wstring path = dir + L"\\" + d.cFileName;
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth > 0 && !(d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) List(path, depth - 1, out);
        } else {
            out.push_back(path);
        }
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

std::vector<std::wstring> Snapshot(Tool tool) {
    std::vector<std::wstring> out;
    if (tool == Tool::Nvidia) List(VideosFolder(), 2, out);  // NVIDIA: una carpeta por juego
    else List(CapturesFolder(), 0, out);
    return out;
}

// Tamaño de verdad (la lista de la carpeta puede ir retrasada) y si alguien lo escribe.
void Look(const std::wstring& path, uint64_t& size, bool& locked) {
    size = 0;
    HANDLE f = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER s;
        if (GetFileSizeEx(f, &s)) size = static_cast<uint64_t>(s.QuadPart);
        CloseHandle(f);
    }
    f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    locked = f == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION;
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
}

// ---------------------------------------------------------------- teclas
struct Sent {
    UINT ok = 0, total = 0;
    DWORD error = 0;
};

void Key(int vk, bool up, Sent& s) {
    INPUT in = {};
    in.type = INPUT_KEYBOARD;
    bool extended = false;
    WORD scan = 0;
    switch (vk) {
        case VK_LWIN: scan = 0x5B, extended = true; break;
        case VK_RWIN: scan = 0x5C, extended = true; break;
        case VK_SNAPSHOT: scan = 0x37, extended = true; break;
        case VK_RCONTROL: scan = 0x1D, extended = true; break;
        case VK_RMENU: scan = 0x38, extended = true; break;
        case VK_RSHIFT: scan = 0x36; break;
        default: scan = static_cast<WORD>(MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC)); break;
    }
    in.ki.wScan = scan;
    in.ki.dwFlags = KEYEVENTF_SCANCODE | (extended ? KEYEVENTF_EXTENDEDKEY : 0) | (up ? KEYEVENTF_KEYUP : 0);
    ++s.total;
    if (SendInput(1, &in, sizeof(INPUT)) == 1) ++s.ok;
    else s.error = GetLastError();
}

// Suelta las teclas de acompañar que Windows vea pulsadas.
void ReleaseHeld(Sent& s) {
    for (int vk : {VK_LSHIFT, VK_RSHIFT, VK_LCONTROL, VK_RCONTROL, VK_LMENU, VK_RMENU, VK_LWIN, VK_RWIN})
        if (GetAsyncKeyState(vk) & 0x8000) Key(vk, true, s);
}

Sent SendChord(const std::vector<int>& keys) {
    Sent s;
    if (keys.empty()) return s;
    ReleaseHeld(s);  // lo que tengas pulsado en el teclado estropearía el atajo
    std::vector<int> down;
    for (const capc::Stroke& k : capc::Strokes(keys)) {
        const UINT before = s.ok;
        Key(k.vk, k.up, s);
        if (!k.up) {
            // Si una tecla no entra (p. ej. Win), no se sigue: nunca un Alt+letra suelto.
            if (s.ok == before) {
                for (size_t i = down.size(); i-- > 0;) Key(down[i], true, s);
                break;
            }
            down.push_back(k.vk);
        }
        if (k.wait) Sleep(static_cast<DWORD>(k.wait));
    }
    Sleep(30);
    ReleaseHeld(s);  // que no se quede ninguna pulsada
    return s;
}

const wchar_t* ActionName(Action a) {
    switch (a) {
        case Action::Shot: return L"captura";
        case Action::Save: return L"guardar lo ultimo";
        case Action::Record: return L"grabar";
        case Action::Stop: return L"parar";
        case Action::Bar: return L"barra";
        case Action::Replay: return L"repeticion";
    }
    return L"?";
}

void LogRequest(const Request& r, const Sent* s) {
    const capc::Settings& g = r.settings;
    Log(L"%ls con %ls. Juego delante: %ls (%d ms). SendInput: %u de %u (error %lu). Administrador: %ls. "
        L"Registro: AppCapture=%d Historical=%d duracion=%d GameDVR=%d barra=%d",
        ActionName(r.action), r.tool == Tool::Nvidia ? L"NVIDIA" : L"Windows", s ? L"si" : L"NO", r.restoredMs,
        s ? s->ok : 0, s ? s->total : 0, s ? s->error : 0, r.elevated ? L"juego si" : L"no", g.appCapture, g.background,
        g.seconds, g.gameDvr, g.bar);
}

void LogFile(bool found, uint64_t size, ULONGLONG since) {
    Log(L"archivo nuevo: %ls, %.1f MB, a los %.1f s", found ? L"si" : L"no", size / 1048576.0,
        (GetTickCount64() - since) / 1000.0);
}

// Tras pedir grabar: el archivo tiene que aparecer y crecer. Luego se sigue hasta
// que se cierra (por el menú, por la barra o porque se cerró el juego).
void WatchRecording(const Request& r, std::vector<std::wstring> before, ULONGLONG since) {
    std::wstring file;
    capc::Growth growth;
    bool verified = false;
    ULONGLONG stopSince = 0;
    for (;;) {
        Sleep(500);
        if (g_quit) break;
        const ULONGLONG now = GetTickCount64();
        if (file.empty()) {
            const std::vector<std::wstring> files = Snapshot(r.tool);
            const int i = capc::FindNew(before, files, Action::Record);
            if (i >= 0) file = files[static_cast<size_t>(i)];
        }
        if (!file.empty()) {
            uint64_t size = 0;
            bool locked = false;
            Look(file, size, locked);
            growth.Feed(static_cast<int64_t>(now), size, locked);
        }
        if (!verified) {
            if (growth.Grew()) {
                verified = true;
                g_recSince = since;
                g_recording = true;
                --g_checking;
                LogFile(true, growth.Size(), since);
                Log(L"grabacion comprobada: el archivo crece");
                continue;
            }
            if (now - since >= kWait) {
                LogFile(!file.empty(), growth.Size(), since);
                --g_checking;
                Say(capc::Failure(r.tool, Action::Record, r.elevated), false);
                break;
            }
            continue;
        }
        if (g_stopAsked && !stopSince) stopSince = now;
        const bool gone = !file.empty() && GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES;
        if (gone || growth.Done(stopSince ? 1500 : 5000)) {
            const int seconds = static_cast<int>(((stopSince ? stopSince : now - 5000) - since) / 1000);
            Log(L"grabacion terminada: %.1f MB, %d s%ls", growth.Size() / 1048576.0, seconds, gone ? L" (archivo movido)" : L"");
            g_recording = false;
            g_stopAsked = false;
            Say(capc::Success(r.tool, Action::Stop, r.settings, seconds), true);
            break;
        }
        if (stopSince && now - stopSince >= kWait) {
            Log(L"parar: el archivo sigue creciendo");
            stopSince = 0;
            g_stopAsked = false;
            Say(T(capc::kStillRecording), false);
        }
    }
}

// Captura, guardar lo último y todo lo de NVIDIA: esperar un archivo nuevo entero.
void WatchFile(const Request& r, std::vector<std::wstring> before, ULONGLONG since) {
    std::wstring file;
    capc::Growth growth;
    bool done = false;
    while (!g_quit && GetTickCount64() - since < kWait) {
        Sleep(300);
        if (file.empty()) {
            const std::vector<std::wstring> files = Snapshot(r.tool);
            const int i = capc::FindNew(before, files, r.action);
            if (i >= 0) file = files[static_cast<size_t>(i)];
        }
        if (file.empty()) continue;
        uint64_t size = 0;
        bool locked = false;
        Look(file, size, locked);
        growth.Feed(static_cast<int64_t>(GetTickCount64()), size, locked);
        if ((done = growth.Done(1200))) break;
    }
    if (g_quit) return;
    const bool ok = done || growth.Size() > 0;
    LogFile(ok, growth.Size(), since);
    --g_checking;
    if (ok) Say(capc::Success(r.tool, r.action, r.settings, 0), true);
    else Say(capc::Failure(r.tool, r.action, r.elevated), false);
}

void Work(Request r) {
    const bool watch = r.action != Action::Bar && r.action != Action::Replay;
    const bool stopping = r.action == Action::Stop && r.tool == Tool::Windows;
    std::vector<std::wstring> before;
    if (watch && !stopping) before = Snapshot(r.tool);
    const ULONGLONG since = GetTickCount64();
    const Sent sent = SendChord(capc::Keys(r.tool, r.action));
    LogRequest(r, &sent);
    if (sent.ok != sent.total) {
        if (watch && !stopping) --g_checking;
        Say(r.elevated ? T(capc::kElevated) : T(capc::kNotSent), false);
        return;
    }
    if (stopping) {
        if (g_recording) g_stopAsked = true;  // lo termina de comprobar el hilo de la grabación
        return;
    }
    if (!watch) {
        if (r.elevated) Say(T(capc::kElevated), false);
        else if (r.action == Action::Replay) Say(T(lang::S_CAP_NV_CHANGED), true);
        return;
    }
    if (r.tool == Tool::Windows && r.action == Action::Record) WatchRecording(r, std::move(before), since);
    else WatchFile(r, std::move(before), since);
}

struct Worker {
    std::thread thread;
    std::atomic<bool> done{false};
};
std::list<Worker> g_workers;  // solo los toca el hilo del menú

}  // namespace

void SetLogger(LogFn log) { g_log = log; }

capc::Settings ReadSettings() {
    const wchar_t* dvr = L"Software\\Microsoft\\Windows\\CurrentVersion\\GameDVR";
    capc::Settings s;
    s.appCapture = Dword(dvr, L"AppCaptureEnabled");
    s.background = Dword(dvr, L"HistoricalCaptureEnabled");
    s.seconds = capc::BufferSeconds(Dword(dvr, L"HistoricalBufferLength"), Dword(dvr, L"HistoricalBufferLengthUnit"));
    s.gameDvr = Dword(L"System\\GameConfigStore", L"GameDVR_Enabled");
    s.bar = BarInstalled();
    return s;
}

std::wstring VideosFolder() { return Known(FOLDERID_Videos); }

std::wstring CapturesFolder() {
    const GUID appCaptures = {0xedc0fe71, 0x98d8, 0x4f4a, {0xb9, 0x20, 0xc8, 0xdc, 0x13, 0x3c, 0xb1, 0x65}};
    std::wstring dir = Known(appCaptures);
    if (dir.empty()) {
        const std::wstring videos = VideosFolder();
        if (!videos.empty()) dir = videos + L"\\Captures";
    }
    return dir;
}

bool Elevated(HWND game) {
    auto level = [](HANDLE process, DWORD& out) {
        HANDLE token = nullptr;
        if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return false;
        DWORD len = 0;
        GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &len);
        std::vector<BYTE> buf(len ? len : 1);
        bool ok = len && GetTokenInformation(token, TokenIntegrityLevel, buf.data(), len, &len);
        if (ok) {
            PSID sid = reinterpret_cast<TOKEN_MANDATORY_LABEL*>(buf.data())->Label.Sid;
            out = *GetSidSubAuthority(sid, static_cast<DWORD>(*GetSidSubAuthorityCount(sid) - 1));
        }
        CloseHandle(token);
        return ok;
    };
    DWORD pid = 0;
    if (!game || !GetWindowThreadProcessId(game, &pid)) return false;
    DWORD mine = 0, theirs = 0;
    if (!level(GetCurrentProcess(), mine)) return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    bool higher = false;
    if (level(process, theirs)) higher = theirs > mine;
    else higher = GetLastError() == ERROR_ACCESS_DENIED && mine < SECURITY_MANDATORY_HIGH_RID;
    CloseHandle(process);
    return higher;
}

void Run(const Request& r) {
    for (auto it = g_workers.begin(); it != g_workers.end();) {  // recoger los terminados
        if (it->done) {
            it->thread.join();
            it = g_workers.erase(it);
        } else {
            ++it;
        }
    }
    const bool watch = r.action != Action::Bar && r.action != Action::Replay;
    if (watch && !(r.action == Action::Stop && r.tool == Tool::Windows)) ++g_checking;
    g_workers.emplace_back();
    Worker* w = &g_workers.back();
    w->thread = std::thread([r, w] {
        try {
            Work(r);
        } catch (...) {
            Log(L"fallo inesperado al comprobar");
        }
        w->done = true;
    });
}

void Abandon(const Request& r) {
    LogRequest(r, nullptr);
    Say(r.elevated ? T(capc::kElevated) : T(capc::kNoFocus), false);
}

bool Pending() { return g_checking > 0 || g_stopAsked; }
bool Recording() { return g_recording; }
int RecordingSeconds() {
    return g_recording ? static_cast<int>((GetTickCount64() - g_recSince) / 1000) : 0;
}

bool Poll(Result& out) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_results.empty()) return false;
    out = g_results.front();
    g_results.pop_front();
    return true;
}

void Stop() {
    g_quit = true;
    for (auto& w : g_workers)
        if (w.thread.joinable()) w.thread.join();
    g_workers.clear();
}

}  // namespace capture
