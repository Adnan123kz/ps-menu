#include "ytm_win.h"

#include <objbase.h>
#include <objidl.h>
#include <shlwapi.h>
#include <tlhelp32.h>
#include <winhttp.h>
#include <gdiplus.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <cwchar>
#include <set>

#include "cover_core.h"

namespace ytmwin {

namespace {

bool FileExists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring Env(const wchar_t* name) {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(name, buf, MAX_PATH);
    return n && n < MAX_PATH ? std::wstring(buf, n) : std::wstring();
}

const wchar_t* const kExeNames[] = {L"YouTube Music.exe", L"Pear Desktop.exe", L"pear-desktop.exe",
                                    L"youtube-music.exe"};

std::wstring InFolder(std::wstring folder) {
    if (folder.empty()) return L"";
    if (folder.front() == L'"') folder.erase(0, 1);
    while (!folder.empty() && (folder.back() == L'\\' || folder.back() == L'"')) folder.pop_back();
    for (const wchar_t* exe : kExeNames) {
        std::wstring p = folder + L"\\" + exe;
        if (FileExists(p)) return p;
    }
    return L"";
}

std::wstring RegText(HKEY key, const wchar_t* value) {
    wchar_t buf[1024];
    DWORD size = sizeof(buf) - sizeof(wchar_t), type = 0;
    if (RegQueryValueExW(key, value, nullptr, &type, reinterpret_cast<BYTE*>(buf), &size) != ERROR_SUCCESS) return L"";
    if (type != REG_SZ && type != REG_EXPAND_SZ) return L"";
    buf[size / sizeof(wchar_t)] = 0;
    return buf;
}

// Busca en la lista de programas instalados.
std::wstring FromUninstallList(HKEY root) {
    HKEY list;
    if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0, KEY_READ, &list) !=
        ERROR_SUCCESS)
        return L"";
    std::wstring found;
    wchar_t name[256];
    for (DWORD i = 0; found.empty(); ++i) {
        DWORD len = 256;
        if (RegEnumKeyExW(list, i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        HKEY app;
        if (RegOpenKeyExW(list, name, 0, KEY_READ, &app) != ERROR_SUCCESS) continue;
        std::wstring title = RegText(app, L"DisplayName");
        if (title.find(L"YouTube Music") != std::wstring::npos || title.find(L"Pear") != std::wstring::npos) {
            found = InFolder(RegText(app, L"InstallLocation"));
            if (found.empty()) {
                std::wstring icon = RegText(app, L"DisplayIcon");  // "C:\...\algo.exe,0"
                size_t cut = icon.find_last_of(L'\\');
                if (cut != std::wstring::npos) found = InFolder(icon.substr(0, cut));
            }
        }
        RegCloseKey(app);
    }
    RegCloseKey(list);
    return found;
}

}  // namespace

std::wstring FindPear(const std::wstring& configured) {
    if (!configured.empty() && FileExists(configured)) return configured;
    const std::wstring local = Env(L"LOCALAPPDATA"), programs = Env(L"ProgramFiles");
    const std::wstring folders[] = {
        local + L"\\Programs\\youtube-music", local + L"\\Programs\\pear-desktop",
        local + L"\\Programs\\YouTube Music", programs + L"\\YouTube Music",
        Env(L"USERPROFILE") + L"\\scoop\\apps\\pear-desktop\\current",
    };
    for (const auto& f : folders) {
        std::wstring p = InFolder(f);
        if (!p.empty()) return p;
    }
    std::wstring p = FromUninstallList(HKEY_CURRENT_USER);
    return p.empty() ? FromUninstallList(HKEY_LOCAL_MACHINE) : p;
}

bool IsRunning(const std::wstring& exePath) {
    size_t cut = exePath.find_last_of(L'\\');
    const std::wstring name = cut == std::wstring::npos ? exePath : exePath.substr(cut + 1);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e = {};
    e.dwSize = sizeof(e);
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e))
        found = lstrcmpiW(e.szExeFile, name.c_str()) == 0;
    CloseHandle(snap);
    return found;
}

namespace {

Player* g_hooked = nullptr;  // solo hay un Pear a la vez

DWORD PidOf(HWND w) {
    DWORD pid = 0;
    if (w) GetWindowThreadProcessId(w, &pid);
    return pid;
}

// ¿Puede ser la ventana principal? (de Chromium, sin dueño, con título y grande)
long MainScore(HWND w) {
    if (GetWindow(w, GW_OWNER) || GetWindowTextLengthW(w) == 0) return 0;
    wchar_t cls[64] = L"";
    GetClassNameW(w, cls, 64);
    if (std::wcsncmp(cls, L"Chrome_WidgetWin", 16) != 0) return 0;
    WINDOWPLACEMENT wp = {};
    wp.length = sizeof(wp);
    if (!GetWindowPlacement(w, &wp)) return 0;
    const long width = wp.rcNormalPosition.right - wp.rcNormalPosition.left;
    const long height = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
    return width >= 300 && height >= 200 ? width * height : 0;
}

struct EnumData {
    DWORD pid;
    HWND best;
    long score;
    std::vector<HWND> visible;
};

BOOL CALLBACK Collect(HWND hwnd, LPARAM param) {
    auto* data = reinterpret_cast<EnumData*>(param);
    if (PidOf(hwnd) != data->pid) return TRUE;
    if (IsWindowVisible(hwnd)) data->visible.push_back(hwnd);
    const long score = MainScore(hwnd);
    if (score > data->score) {
        data->score = score;
        data->best = hwnd;
    }
    return TRUE;
}

EnumData WindowsOf(DWORD pid) {
    EnumData data = {pid, nullptr, 0, {}};
    if (pid) EnumWindows(Collect, reinterpret_cast<LPARAM>(&data));
    return data;
}

}  // namespace

bool Player::Start(const std::wstring& exePath, bool hidden, std::wstring& error) {
    Stop();
    SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
    HANDLE childRead = nullptr, childWrite = nullptr;
    if (!CreatePipe(&childRead, &toChild_, &sa, 1 << 20) || !CreatePipe(&fromChild_, &childWrite, &sa, 1 << 20)) {
        error = L"No se pudo crear la tubería (error " + std::to_wstring(GetLastError()) + L")";
        if (childRead) CloseHandle(childRead);
        Stop();
        return false;
    }
    SetHandleInformation(toChild_, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(fromChild_, HANDLE_FLAG_INHERIT, 0);

    // Windows reparte los descriptores 3 y 4 (los que usa Chromium) con este bloque:
    // cuántos, sus marcas y sus manejadores.
    const int count = 5;
    std::vector<BYTE> block(sizeof(int) + count + count * sizeof(HANDLE), 0);
    std::memcpy(block.data(), &count, sizeof(count));
    BYTE* flags = block.data() + sizeof(int);
    BYTE* handles = flags + count;
    const HANDLE values[count] = {INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE, childRead,
                                  childWrite};
    std::memcpy(handles, values, sizeof(values));
    flags[3] = flags[4] = 0x01 | 0x08;  // abierto + tubería

    // Que herede solo estos dos manejadores, nada más.
    HANDLE inherit[2] = {childRead, childWrite};
    SIZE_T attrSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attrSize);
    std::vector<BYTE> attrBuf(attrSize);
    auto* attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrBuf.data());
    bool attrsOk = InitializeProcThreadAttributeList(attrs, 1, 0, &attrSize) &&
                   UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof(inherit),
                                             nullptr, nullptr);

    STARTUPINFOEXW si = {};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.cbReserved2 = static_cast<WORD>(block.size());
    si.StartupInfo.lpReserved2 = block.data();
    if (hidden) {
        si.StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
        si.StartupInfo.wShowWindow = SW_HIDE;
    }
    si.lpAttributeList = attrs;

    // Los tres últimos: que siga sonando y actualizándose aunque no se vea la ventana.
    std::wstring command = L"\"" + exePath +
                           L"\" --remote-debugging-pipe --disable-background-timer-throttling"
                           L" --disable-renderer-backgrounding --disable-backgrounding-occluded-windows";
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(0);
    // Si PS Menu se cierra de golpe, Windows cierra también el proceso de Pear (sus
    // procesos hijos se cierran solos detrás). Lo que abra aparte no entra en el grupo.
    job_ = CreateJobObjectW(nullptr, nullptr);
    if (job_) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
        limits.BasicLimitInformation.LimitFlags =
            JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK;
        SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
    }
    lastFront_ = GetForegroundWindow();
    PROCESS_INFORMATION pi = {};
    BOOL ok = attrsOk && CreateProcessW(exePath.c_str(), mutableCommand.data(), nullptr, nullptr, TRUE,
                                        EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED, nullptr, nullptr,
                                        &si.StartupInfo, &pi);
    DWORD code = GetLastError();
    if (attrsOk) DeleteProcThreadAttributeList(attrs);
    CloseHandle(childRead);
    CloseHandle(childWrite);
    if (!ok) {
        error = L"No se pudo abrir Pear Desktop (error " + std::to_wstring(code) + L")";
        Stop();
        return false;
    }
    if (job_) AssignProcessToJobObject(job_, pi.hProcess);
    process_ = pi.hProcess;
    pid_ = pi.dwProcessId;
    started_ = true;
    broken_ = false;
    readerDone_ = false;
    hidden_ = hidden;
    hiddenCount_ = 0;
    main_ = nullptr;
    startedAt_ = GetTickCount64();
    nextLook_ = 0;
    // Aviso de Windows en cuanto Pear enseña una ventana (llega por el bucle de mensajes).
    g_hooked = this;
    hook_ = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, &Player::OnShow, pid_, 0,
                            WINEVENT_OUTOFCONTEXT);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    reader_ = std::thread([this, pipe = fromChild_] {
        char buf[65536];
        DWORD n = 0;
        while (ReadFile(pipe, buf, sizeof(buf), &n, nullptr) && n) {
            std::lock_guard<std::mutex> g(lock_);
            if (inbox_.size() < 64u * 1024 * 1024) inbox_.append(buf, n);
        }
        broken_ = true;
        readerDone_ = true;
    });
    return true;
}

void Player::Stop() {
    if (hook_) {
        UnhookWinEvent(hook_);
        hook_ = nullptr;
    }
    if (g_hooked == this) g_hooked = nullptr;
    // Primero por las buenas (así guarda la sesión): como cerrar su ventana.
    if (process_ && !broken_) {
        if (HWND w = Window()) {
            PostMessageW(w, WM_CLOSE, 0, 0);
            WaitForSingleObject(process_, 2000);
        }
    }
    if (toChild_) {
        CloseHandle(toChild_);
        toChild_ = nullptr;
    }
    // Si sigue abierto (colgado, o se ha quedado junto al reloj), se le obliga.
    if (process_ && WaitForSingleObject(process_, 1000) == WAIT_TIMEOUT) {
        TerminateProcess(process_, 0);
        WaitForSingleObject(process_, 1000);
    }
    if (reader_.joinable()) {
        for (int i = 0; i < 50 && !readerDone_; ++i) Sleep(20);
        while (!readerDone_) {
            CancelIoEx(fromChild_, nullptr);
            Sleep(20);
        }
        reader_.join();
    }
    if (fromChild_) {
        CloseHandle(fromChild_);
        fromChild_ = nullptr;
    }
    if (process_) {
        CloseHandle(process_);
        process_ = nullptr;
    }
    if (job_) {
        CloseHandle(job_);
        job_ = nullptr;
    }
    pid_ = 0;
    main_ = nullptr;
    started_ = false;
    std::lock_guard<std::mutex> g(lock_);
    inbox_.clear();
}

bool Player::Write(const std::string& message) {
    if (!toChild_ || broken_) return false;
    std::string framed = message;
    framed.push_back('\0');
    size_t sent = 0;
    while (sent < framed.size()) {
        DWORD n = 0;
        if (!WriteFile(toChild_, framed.data() + sent, static_cast<DWORD>(framed.size() - sent), &n, nullptr)) {
            broken_ = true;
            return false;
        }
        sent += n;
    }
    return true;
}

std::string Player::Take() {
    std::lock_guard<std::mutex> g(lock_);
    std::string out;
    out.swap(inbox_);
    return out;
}

HWND Player::Window() {
    if (!pid_) return nullptr;
    if (main_ && IsWindow(main_) && PidOf(main_) == pid_) return main_;
    main_ = WindowsOf(pid_).best;
    return main_;
}

void Player::HideOne(HWND w) {
    if (!main_ && MainScore(w) > 0) main_ = w;
    const bool wasFront = GetForegroundWindow() == w;
    ShowWindowAsync(w, SW_HIDE);  // sin esperar: no se cuelga el menú aunque Pear esté ocupado
    if (wasFront && lastFront_ && IsWindow(lastFront_)) SetForegroundWindow(lastFront_);  // devuelve el foco
    ++hiddenCount_;
}

void Player::HideAll() {
    for (HWND w : WindowsOf(pid_).visible) HideOne(w);
}

void CALLBACK Player::OnShow(HWINEVENTHOOK, DWORD, HWND hwnd, LONG object, LONG child, DWORD, DWORD) {
    Player* p = g_hooked;
    if (!p || !p->hidden_ || object != OBJID_WINDOW || child != CHILDID_SELF || !hwnd) return;
    if (PidOf(hwnd) != p->pid_ || (GetWindowLongW(hwnd, GWL_STYLE) & WS_CHILD)) return;
    p->HideOne(hwnd);
}

void Player::Tick(ULONGLONG now) {
    if (!started_) return;
    HWND front = GetForegroundWindow();
    if (front && PidOf(front) != pid_) lastFront_ = front;
    if (!hidden_ || now < nextLook_) return;
    // Por si el aviso se pierde: al arrancar se mira muy a menudo, luego cada segundo.
    nextLook_ = now + (now - startedAt_ < 30000 ? 80 : 1000);
    HideAll();
}

HWND Player::Show() {
    hidden_ = false;
    HWND w = Window();
    if (w) ShowWindowAsync(w, IsIconic(w) ? SW_RESTORE : SW_SHOW);
    return w;
}

void Player::Hide() {
    hidden_ = true;
    nextLook_ = 0;
    HideAll();
}

int Player::TakeHiddenCount() {
    const int n = hiddenCount_;
    hiddenCount_ = 0;
    return n;
}

// ---------------------------------------------------------------------------
// Portadas
// ---------------------------------------------------------------------------
namespace {

constexpr int kWorkers = 6;
constexpr size_t kMaxBytes = 4u * 1024 * 1024;
constexpr ULONGLONG kRetryDelay = 1500;   // un reintento después de esto
constexpr ULONGLONG kFailedFor = 60000;   // una que falla se puede volver a pedir pasado esto

struct Job {
    std::string url;
    ULONGLONG notBefore = 0;
    int tries = 0;
};

std::vector<unsigned char> Download(HINTERNET session, const std::string& url, const std::atomic<bool>& stop) {
    std::vector<unsigned char> out;
    std::wstring wide(url.begin(), url.end());  // las direcciones de miniaturas son ASCII
    URL_COMPONENTS u = {};
    u.dwStructSize = sizeof(u);
    wchar_t host[256] = {}, path[2048] = {};
    u.lpszHostName = host;
    u.dwHostNameLength = 255;
    u.lpszUrlPath = path;
    u.dwUrlPathLength = 2047;
    if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &u)) return out;
    std::wstring full = path;
    if (u.lpszExtraInfo) full += u.lpszExtraInfo;
    // Con la misma sesión, WinHTTP reutiliza las conexiones ya abiertas.
    HINTERNET conn = WinHttpConnect(session, host, u.nPort, 0);
    if (!conn) return out;
    HINTERNET req = WinHttpOpenRequest(conn, L"GET", full.c_str(), nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (req) {
        DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
        DWORD status = 0, size = sizeof(status);
        if (WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(req, nullptr) &&
            WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size,
                                nullptr) &&
            status == 200) {
            unsigned char buf[16384];
            DWORD n = 0;
            bool complete = false;
            while (!stop) {
                if (!WinHttpReadData(req, buf, sizeof(buf), &n)) break;
                if (!n) {
                    complete = true;
                    break;
                }
                out.insert(out.end(), buf, buf + n);
                if (out.size() > kMaxBytes) break;
            }
            if (!complete) out.clear();
        }
        WinHttpCloseHandle(req);
    }
    WinHttpCloseHandle(conn);
    return out;
}

// Imagen -> cuadrado de kCoverSide, recortado por el centro. Vacío si está rota.
std::vector<uint32_t> Decode(const std::vector<unsigned char>& bytes) {
    namespace G = Gdiplus;
    std::vector<uint32_t> out;
    if (bytes.empty()) return out;
    IStream* stream = SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size()));
    if (!stream) return out;
    {
        G::Bitmap source(stream);
        const UINT w = source.GetWidth(), h = source.GetHeight();
        if (source.GetLastStatus() == G::Ok && w > 0 && h > 0 && w <= 4096 && h <= 4096) {
            const int crop = static_cast<int>(w < h ? w : h);
            out.assign(static_cast<size_t>(kCoverSide) * kCoverSide, 0);
            G::Bitmap target(kCoverSide, kCoverSide, kCoverSide * 4, PixelFormat32bppPARGB,
                             reinterpret_cast<BYTE*>(out.data()));
            G::Graphics g(&target);
            g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
            g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
            G::ImageAttributes wrap;
            wrap.SetWrapMode(G::WrapModeTileFlipXY);
            if (g.DrawImage(&source, G::Rect(0, 0, kCoverSide, kCoverSide), (static_cast<int>(w) - crop) / 2,
                            (static_cast<int>(h) - crop) / 2, crop, crop, G::UnitPixel, &wrap) != G::Ok)
                out.clear();
        }
    }
    stream->Release();
    return out;
}

bool ReadWhole(const std::wstring& path, std::vector<unsigned char>& out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size = {};
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart <= static_cast<LONGLONG>(kMaxBytes);
    if (ok) {
        out.resize(static_cast<size_t>(size.QuadPart));
        DWORD n = 0;
        ok = ReadFile(f, out.data(), static_cast<DWORD>(out.size()), &n, nullptr) && n == out.size();
    }
    CloseHandle(f);
    if (!ok) out.clear();
    return true;  // el archivo existe (si no se pudo leer bien, sale vacío)
}

// Escritura "de golpe": primero a un temporal y luego se le cambia el nombre.
void WriteAtomic(const std::wstring& path, const std::vector<unsigned char>& bytes) {
    const std::wstring tmp = path + L"." + std::to_wstring(GetCurrentThreadId()) + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD n = 0;
    const bool ok = WriteFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &n, nullptr) && n == bytes.size();
    CloseHandle(f);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileW(tmp.c_str());
}

void TrimCache(const std::wstring& dir) {
    std::vector<covercore::File> files;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::wstring name = d.cFileName;
        const bool ours = name.size() > 4 && (name.compare(name.size() - 4, 4, L".img") == 0 ||
                                              name.compare(name.size() - 4, 4, L".tmp") == 0);
        if (!ours) continue;
        covercore::File f;
        f.name = name;
        f.size = (static_cast<uint64_t>(d.nFileSizeHigh) << 32) | d.nFileSizeLow;
        f.time = (static_cast<uint64_t>(d.ftLastWriteTime.dwHighDateTime) << 32) | d.ftLastWriteTime.dwLowDateTime;
        files.push_back(std::move(f));
    } while (FindNextFileW(h, &d));
    FindClose(h);
    for (const auto& name : covercore::PlanEviction(std::move(files), covercore::kDiskCap, covercore::kDiskTrim))
        DeleteFileW((dir + L"\\" + name).c_str());
}

}  // namespace

// Todo lo que comparten los hilos. Vive mientras quede alguno.
struct Downloader::State {
    std::mutex lock;
    std::condition_variable wake, idle;
    std::deque<Job> queue[3];
    std::map<std::string, int> pending;          // dirección -> prioridad
    std::set<std::string> pixelsWanted;          // las que hay que dejar decodificadas
    int background = 0;                          // hilos ocupados con lo que no urge
    std::map<std::string, ULONGLONG> failed;     // dirección -> cuándo falló
    std::vector<Cover> ready;
    std::atomic<bool> stop{false};
    int alive = 0, decoding = 0, written = 0;
    bool trimmed = false;
    HINTERNET session = nullptr;
    std::wstring dir;
};

bool Downloader::Allowed(const std::string& url) {
    if (url.rfind("https://", 0) != 0 || url.size() > 1500) return false;
    for (unsigned char c : url)
        if (c <= 0x20 || c >= 0x7f) return false;
    size_t end = url.find('/', 8);
    if (end == std::string::npos) return false;
    const std::string host = url.substr(8, end - 8);
    if (host.find_first_of("@:\\?#") != std::string::npos) return false;
    for (const char* ok : {".googleusercontent.com", ".ytimg.com", ".ggpht.com", ".gstatic.com"}) {
        const size_t n = std::strlen(ok);
        if (host.size() > n && host.compare(host.size() - n, n, ok) == 0) return true;
    }
    return host == "cdn.discordapp.com";  // fotos de tus amigos de Discord (solo ese)
}

bool Downloader::Request(const std::string& url, Priority priority, bool diskOnly) {
    if (!Allowed(url)) return false;
    const int p = static_cast<int>(priority);
    if (!state_) {
        state_ = std::make_shared<State>();
        state_->dir = cacheDir_;
        state_->session = WinHttpOpen(L"PSMenu", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                      WINHTTP_NO_PROXY_BYPASS, 0);
        if (state_->session) WinHttpSetTimeouts(state_->session, 4000, 4000, 4000, 6000);
        state_->alive = kWorkers;
        for (int i = 0; i < kWorkers; ++i) workers_.emplace_back(&Downloader::Run, state_);
    }
    State& s = *state_;
    std::lock_guard<std::mutex> g(s.lock);
    auto failed = s.failed.find(url);
    if (failed != s.failed.end()) {
        if (GetTickCount64() - failed->second < kFailedFor) return false;
        s.failed.erase(failed);
    }
    if (!diskOnly) s.pixelsWanted.insert(url);
    auto it = s.pending.find(url);
    if (it != s.pending.end()) {
        if (p >= it->second) return true;
        auto& old = s.queue[it->second];  // ahora se ve: sube de cola (si no se está bajando ya)
        for (auto j = old.begin(); j != old.end(); ++j)
            if (j->url == url) {
                s.queue[p].push_back(*j);
                old.erase(j);
                it->second = p;
                break;
            }
        s.wake.notify_one();
        return true;
    }
    s.pending[url] = p;
    s.queue[p].push_back(Job{url, 0, 0});
    s.wake.notify_one();
    return true;
}

std::vector<Cover> Downloader::TakeReady() {
    std::vector<Cover> out;
    if (!state_) return out;
    std::lock_guard<std::mutex> g(state_->lock);
    out.swap(state_->ready);
    return out;
}

void Downloader::Run(std::shared_ptr<State> s) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::unique_lock<std::mutex> g(s->lock);
    if (!s->trimmed && !s->dir.empty()) {
        s->trimmed = true;
        const std::wstring dir = s->dir;
        g.unlock();
        CreateDirectoryW(dir.c_str(), nullptr);
        TrimCache(dir);
        g.lock();
    }
    while (!s->stop) {
        // El primero que toque, empezando por la cola más urgente.
        Job job;
        int from = -1;
        const ULONGLONG now = GetTickCount64();
        // Lo que no urge usa como mucho dos hilos, para no estorbar al juego ni a la música.
        for (int p = 0; p < 3 && from < 0; ++p) {
            if (p == 2 && s->background >= 2) break;
            for (auto j = s->queue[p].begin(); j != s->queue[p].end(); ++j)
                if (j->notBefore <= now) {
                    job = *j;
                    s->queue[p].erase(j);
                    from = p;
                    break;
                }
        }
        if (from < 0) {
            const bool waiting = !s->queue[0].empty() || !s->queue[1].empty() || !s->queue[2].empty();
            if (waiting) s->wake.wait_for(g, std::chrono::milliseconds(200));
            else s->wake.wait(g);
            continue;
        }
        const bool slow = from == 2;
        if (slow) ++s->background;
        bool wantPixels = s->pixelsWanted.count(job.url) != 0;
        g.unlock();
        SetThreadPriority(GetCurrentThread(), slow ? THREAD_PRIORITY_LOWEST : THREAD_PRIORITY_BELOW_NORMAL);

        const std::wstring path =
            s->dir.empty() ? std::wstring() : s->dir + L"\\" + [&] {
                const std::string n = covercore::FileName(job.url);
                return std::wstring(n.begin(), n.end());
            }();
        auto decode = [&](const std::vector<unsigned char>& bytes) {
            {
                std::lock_guard<std::mutex> l(s->lock);
                if (s->stop) return std::vector<uint32_t>();
                ++s->decoding;
            }
            std::vector<uint32_t> px = Decode(bytes);
            std::lock_guard<std::mutex> l(s->lock);
            --s->decoding;
            s->idle.notify_all();
            return px;
        };

        Cover cover;
        cover.url = job.url;
        std::vector<unsigned char> bytes;
        bool wrote = false, stored = false;  // stored: ya está en disco
        if (!wantPixels && !path.empty() && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
            stored = true;
            cover.source = Source::Disk;
        } else if (!path.empty() && ReadWhole(path, bytes)) {
            cover.pixels = decode(bytes);
            if (!cover.pixels.empty()) cover.source = Source::Disk;
            else if (!s->stop) DeleteFileW(path.c_str());  // archivo estropeado: se baja otra vez
        }
        if (cover.pixels.empty() && !stored && !s->stop && s->session) {
            bytes = Download(s->session, job.url, s->stop);
            if (wantPixels || path.empty()) cover.pixels = decode(bytes);
            const bool good = wantPixels || path.empty() ? !cover.pixels.empty() : !bytes.empty();
            if (good) {
                cover.source = Source::Network;
                if (!path.empty()) {
                    WriteAtomic(path, bytes);
                    wrote = true;
                    stored = !wantPixels;
                }
            }
        }
        // Mientras tanto ha podido hacer falta verla: se decodifica ya.
        g.lock();
        if (stored && s->pixelsWanted.count(job.url)) {
            g.unlock();
            if (bytes.empty()) ReadWhole(path, bytes);
            cover.pixels = decode(bytes);
            if (cover.pixels.empty()) stored = false;
            g.lock();
        }
        if (slow) --s->background;

        if (wrote && ++s->written % 100 == 0) {
            const std::wstring dir = s->dir;
            g.unlock();
            TrimCache(dir);
            g.lock();
        }
        if (s->stop) break;
        const bool ok = !cover.pixels.empty() || stored;
        if (!ok && job.tries == 0) {  // un reintento, un poco más tarde
            job.tries = 1;
            job.notBefore = GetTickCount64() + kRetryDelay;
            const int p = s->pending.count(job.url) ? s->pending[job.url] : from;
            s->queue[p].push_back(job);
            continue;
        }
        if (!ok) {
            s->failed[job.url] = GetTickCount64();
            cover.source = Source::Failed;
        }
        cover.diskOnly = cover.pixels.empty() && stored;
        s->pending.erase(job.url);
        s->pixelsWanted.erase(job.url);
        s->ready.push_back(std::move(cover));
    }
    --s->alive;
    s->idle.notify_all();
    g.unlock();
    if (SUCCEEDED(com)) CoUninitialize();
}

void Downloader::Stop() {
    if (!state_) return;
    bool all = false;
    {
        std::unique_lock<std::mutex> g(state_->lock);
        state_->stop = true;
        state_->wake.notify_all();
        all = state_->idle.wait_for(g, std::chrono::milliseconds(1500), [this] { return state_->alive == 0; });
        // Nadie puede quedarse usando GDI+ cuando se apague (decodificar es rápido).
        state_->idle.wait_for(g, std::chrono::milliseconds(500), [this] { return state_->decoding == 0; });
    }
    for (auto& t : workers_) {
        if (all) t.join();
        else t.detach();  // atascado en la red: ya no tocará nada y se irá solo
    }
    workers_.clear();
    if (all && state_->session) WinHttpCloseHandle(state_->session);
    state_.reset();
}

}  // namespace ytmwin
