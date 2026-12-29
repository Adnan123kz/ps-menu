#include "system.h"

#include <dwmapi.h>
#include <shlobj.h>

#include <cwctype>
#include <initializer_list>
#include <vector>

#include "lang.h"
#include "audio.h"  // FriendlyExeName

namespace sys {
void SetText(const wchar_t* key, const std::wstring& value);
namespace {

void SendKey(WORD vk, bool up) {
    INPUT in = {};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    in.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    switch (vk) {
        case VK_LWIN:
        case VK_RWIN:
        case VK_SNAPSHOT:
        case VK_MEDIA_PLAY_PAUSE:
        case VK_MEDIA_NEXT_TRACK:
        case VK_MEDIA_PREV_TRACK:
        case VK_RMENU:
        case VK_RCONTROL:
            in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
            break;
    }
    SendInput(1, &in, sizeof(INPUT));
}

// Pulsa las teclas en orden y las suelta al revés (un atajo como Alt+F10).
void Chord(std::initializer_list<WORD> keys) {
    std::vector<WORD> v(keys);
    for (WORD k : v) {
        SendKey(k, false);
        ::Sleep(15);
    }
    ::Sleep(40);
    for (auto it = v.rbegin(); it != v.rend(); ++it) {
        SendKey(*it, true);
        ::Sleep(15);
    }
}

std::wstring ProcessPath(DWORD pid) {
    std::wstring path;
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return path;
    wchar_t buf[MAX_PATH];
    DWORD size = MAX_PATH;
    if (QueryFullProcessImageNameW(proc, 0, buf, &size)) path = buf;
    CloseHandle(proc);
    return path;
}

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

std::wstring FileName(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

bool IsCloaked(HWND h) {
    DWORD cloaked = 0;
    return SUCCEEDED(DwmGetWindowAttribute(h, 14 /* DWMWA_CLOAKED */, &cloaked, sizeof(cloaked))) &&
           cloaked != 0;
}

BOOL CALLBACK EnumProc(HWND h, LPARAM lp) {
    auto* out = reinterpret_cast<std::vector<WindowInfo>*>(lp);
    if (!IsWindowVisible(h)) return TRUE;
    if (GetWindow(h, GW_OWNER) != nullptr) return TRUE;
    LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return TRUE;
    if (IsCloaked(h)) return TRUE;
    if (GetWindowTextLengthW(h) == 0) return TRUE;
    if (IsShellWindow(h)) return TRUE;
    WindowInfo w = Describe(h);
    if (w.pid == GetCurrentProcessId()) return TRUE;
    out->push_back(w);
    return TRUE;
}

bool EnablePrivilege(const wchar_t* name) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return false;
    TOKEN_PRIVILEGES tp = {};
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    bool ok = LookupPrivilegeValueW(nullptr, name, &tp.Privileges[0].Luid) &&
              AdjustTokenPrivileges(token, FALSE, &tp, 0, nullptr, nullptr) &&
              GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return ok;
}

const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t* kRunValue = L"PSMenu";

std::wstring SelfPath() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return (n > 0 && n < MAX_PATH) ? std::wstring(buf) : std::wstring();
}

std::wstring IniPath() { return DataDir() + L"\\ajustes.ini"; }

// Deja "to" igual que "from": copia lo nuevo o cambiado y quita lo que ya no está.
void MirrorSounds(const std::wstring& from, const std::wstring& to) {
    if (Lower(from) == Lower(to)) return;
    const DWORD attr = GetFileAttributesW(from.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return;  // sin origen no se toca
    CreateDirectoryW(to.c_str(), nullptr);
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((from + L"\\*").c_str(), &d);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            const std::wstring target = to + L"\\" + d.cFileName;
            WIN32_FILE_ATTRIBUTE_DATA have;
            const bool same = GetFileAttributesExW(target.c_str(), GetFileExInfoStandard, &have) &&
                              have.nFileSizeLow == d.nFileSizeLow && have.nFileSizeHigh == d.nFileSizeHigh &&
                              CompareFileTime(&have.ftLastWriteTime, &d.ftLastWriteTime) == 0;
            if (!same) CopyFileW((from + L"\\" + d.cFileName).c_str(), target.c_str(), FALSE);
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    h = FindFirstFileW((to + L"\\*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (GetFileAttributesW((from + L"\\" + d.cFileName).c_str()) == INVALID_FILE_ATTRIBUTES)
            DeleteFileW((to + L"\\" + d.cFileName).c_str());
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

// La carpeta PSMenu-Sonidos que está junto a "self" se copia junto a la copia instalada,
// y se recuerda de dónde salió para refrescarla cuando cambie.
void CopySounds(const std::wstring& self, const std::wstring& dir) {
    const std::wstring from = self.substr(0, self.find_last_of(L"\\/")) + L"\\PSMenu-Sonidos";
    const std::wstring to = dir + L"\\PSMenu-Sonidos";
    if (Lower(from) == Lower(to) || GetFileAttributesW(from.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    SetText(L"SonidosOrigen", from);
    MirrorSounds(from, to);
}

}  // namespace

// ---------------------------------------------------------------- multimedia
void MediaPlayPause() { Chord({VK_MEDIA_PLAY_PAUSE}); }
void MediaNext() { Chord({VK_MEDIA_NEXT_TRACK}); }
void MediaPrevious() { Chord({VK_MEDIA_PREV_TRACK}); }

// ---------------------------------------------------------------- ventanas
bool IsShellWindow(HWND h) {
    if (!h) return true;
    wchar_t cls[128] = L"";
    GetClassNameW(h, cls, 128);
    std::wstring c = cls;
    if (c == L"Progman" || c == L"WorkerW" || c == L"Shell_TrayWnd" ||
        c == L"Shell_SecondaryTrayWnd" || c == L"Windows.UI.Core.CoreWindow")
        return true;
    return false;
}

WindowInfo Describe(HWND h) {
    WindowInfo w;
    w.hwnd = h;
    GetWindowThreadProcessId(h, &w.pid);
    w.exePath = ProcessPath(w.pid);
    wchar_t title[256] = L"";
    GetWindowTextW(h, title, 256);
    w.title = title;
    std::wstring exe = Lower(FileName(w.exePath));
    if (exe == L"applicationframehost.exe" || w.exePath.empty()) w.app = w.title;
    else w.app = audio::FriendlyExeName(w.exePath);
    if (exe == L"explorer.exe") w.app = T(lang::S_EXPLORER);
    return w;
}

std::vector<WindowInfo> ListWindows() {
    std::vector<WindowInfo> out;
    EnumWindows(EnumProc, reinterpret_cast<LPARAM>(&out));
    return out;
}

bool SwitchTo(HWND h) {
    if (!IsWindow(h)) return false;
    if (IsIconic(h)) ShowWindow(h, SW_RESTORE);

    HWND fg = GetForegroundWindow();
    DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    DWORD me = GetCurrentThreadId();
    bool attached = fgThread && fgThread != me && AttachThreadInput(me, fgThread, TRUE);
    BringWindowToTop(h);
    SetForegroundWindow(h);
    if (attached) AttachThreadInput(me, fgThread, FALSE);

    if (GetForegroundWindow() != h) {
        // Truco habitual: con Alt pulsado Windows sí deja cambiar de ventana.
        SendKey(VK_MENU, false);
        SetForegroundWindow(h);
        SendKey(VK_MENU, true);
    }
    return GetForegroundWindow() == h;
}

void CloseApp(HWND h) {
    if (IsWindow(h)) PostMessageW(h, WM_CLOSE, 0, 0);
}

bool CanForceClose(DWORD pid) {
    if (pid == 0 || pid == GetCurrentProcessId()) return false;
    std::wstring name = ProcessPath(pid);
    name = name.substr(name.find_last_of(L'\\') + 1);
    for (const wchar_t* windows : {L"explorer.exe", L"ApplicationFrameHost.exe", L"dwm.exe", L"sihost.exe",
                                   L"ShellExperienceHost.exe", L"StartMenuExperienceHost.exe", L"SearchHost.exe"})
        if (_wcsicmp(name.c_str(), windows) == 0) return false;
    return true;
}

bool ForceClose(DWORD pid) {
    if (!CanForceClose(pid)) return false;
    HANDLE proc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (!proc) return false;
    bool ok = TerminateProcess(proc, 1) != FALSE;
    CloseHandle(proc);
    return ok;
}

// ---------------------------------------------------------------- energía
bool Sleep() {
    typedef BOOLEAN(WINAPI * SetSuspendStateFn)(BOOLEAN, BOOLEAN, BOOLEAN);
    HMODULE m = LoadLibraryExW(L"powrprof.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return false;
    auto fn = reinterpret_cast<SetSuspendStateFn>(
        reinterpret_cast<void*>(GetProcAddress(m, "SetSuspendState")));
    return fn && fn(FALSE, FALSE, FALSE);
}

bool Restart() {
    EnablePrivilege(SE_SHUTDOWN_NAME);
    DWORD rc = InitiateShutdownW(nullptr, nullptr, 0, SHUTDOWN_RESTART,
                                 SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED);
    return rc == ERROR_SUCCESS;
}

bool Shutdown() {
    EnablePrivilege(SE_SHUTDOWN_NAME);
    DWORD reason = SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED;
    // Igual que "Apagar" del menú Inicio (con inicio rápido si está activado).
    DWORD rc = InitiateShutdownW(nullptr, nullptr, 0, SHUTDOWN_POWEROFF | SHUTDOWN_HYBRID, reason);
    if (rc != ERROR_SUCCESS) rc = InitiateShutdownW(nullptr, nullptr, 0, SHUTDOWN_POWEROFF, reason);
    return rc == ERROR_SUCCESS;
}

// ---------------------------------------------------------------- arranque
std::wstring DataDir() {
    wchar_t* base = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base)) && base) {
        dir = std::wstring(base) + L"\\PSMenu";
        CoTaskMemFree(base);
    }
    if (!dir.empty()) CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

static std::wstring InstallIni() {
    const std::wstring self = SelfPath();
    return self.empty() ? self : self.substr(0, self.find_last_of(L"\\/")) + L"\\instalado.ini";
}

bool Installed() { return GetFileAttributesW(InstallIni().c_str()) != INVALID_FILE_ATTRIBUTES; }

std::wstring InstallerLanguage() {
    if (!Installed()) return L"";
    wchar_t code[8] = L"";
    GetPrivateProfileStringW(L"Instalado", L"Idioma", L"", code, 8, InstallIni().c_str());
    return code;
}

static void SetDword(const wchar_t* path, const wchar_t* name, DWORD value) {
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return;
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
    RegCloseKey(key);
}

void FirstInstalledRun() {
    if (!Installed() || GetSetting(L"PrimerArranque", 0) == 1) return;
    const std::wstring ini = InstallIni();
    auto chosen = [&](const wchar_t* key) {
        return static_cast<int>(GetPrivateProfileIntW(L"Instalado", key, 0, ini.c_str())) == 1;
    };
    // Lo que ya esté en ajustes.ini manda.
    if (GetText(L"Bloqueo").empty()) SetSetting(L"Bloqueo", chosen(L"Bloqueo") ? 1 : 0);
    if (GetText(L"VentanaAuto").empty()) SetSetting(L"VentanaAuto", chosen(L"JuegosEnVentana") ? 1 : 0);
    if (chosen(L"AbrirAlIniciar")) {
        std::wstring error;
        SetAutostart(true, error);
    }
    if (chosen(L"Grabar30s")) {  // la grabación de Windows, con los últimos 30 segundos
        const wchar_t* dvr = L"Software\\Microsoft\\Windows\\CurrentVersion\\GameDVR";
        DWORD already = 0, size = sizeof(already);
        RegGetValueW(HKEY_CURRENT_USER, dvr, L"HistoricalCaptureEnabled", RRF_RT_REG_DWORD, nullptr, &already, &size);
        SetDword(dvr, L"AppCaptureEnabled", 1);
        if (already != 1) {  // si ya grababa, se respeta la duración que tenga puesta
            SetDword(dvr, L"HistoricalCaptureEnabled", 1);
            SetDword(dvr, L"HistoricalBufferLength", 30);
            SetDword(dvr, L"HistoricalBufferLengthUnit", 1);
        }
        SetDword(L"System\\GameConfigStore", L"GameDVR_Enabled", 1);
    }
    SetSetting(L"PrimerArranque", 1);
}

bool AutostartEnabled() {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    bool exists = RegQueryValueExW(key, kRunValue, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
    RegCloseKey(key);
    return exists;
}

bool SetAutostart(bool on, std::wstring& error) {
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS) {
        error = T(lang::S_SYSTEM_DIR_FAILED);
        return false;
    }
    bool ok = true;
    if (on) {
        std::wstring self = SelfPath();
        std::wstring dir = DataDir();
        // Instalado, arranca el propio programa; suelto, una copia tuya.
        const bool installed = Installed();
        std::wstring target = installed ? self : dir + L"\\PSMenu.exe";
        if (self.empty() || dir.empty()) {
            error = T(lang::S_NO_PROGRAM_DIR);
            ok = false;
        } else if (Lower(self) != Lower(target) && !CopyFileW(self.c_str(), target.c_str(), FALSE)) {
            error = T(lang::S_COPY_PROGRAM_FAILED);
            ok = false;
        }
        if (ok) {
            if (!installed) CopySounds(self, dir);
            std::wstring cmd = L"\"" + target + L"\" --inicio";
            ok = RegSetValueExW(key, kRunValue, 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                                static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t))) ==
                 ERROR_SUCCESS;
            if (!ok) error = T(lang::S_REG_SAVE_FAILED);
        }
    } else {
        LONG rc = RegDeleteValueW(key, kRunValue);
        ok = (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND);
        if (!ok) error = T(lang::S_REG_REMOVE_FAILED);
    }
    RegCloseKey(key);
    return ok;
}

void SyncSounds() {
    if (Installed()) return;  // los sonidos se leen de su propia carpeta
    wchar_t self[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    const std::wstring path(self, n), dir = DataDir();
    const std::wstring own = path.substr(0, path.find_last_of(L"\\/"));
    if (Lower(own) == Lower(dir)) {  // somos la copia instalada
        const std::wstring from = GetText(L"SonidosOrigen");
        if (!from.empty()) MirrorSounds(from, dir + L"\\PSMenu-Sonidos");
    } else if (AutostartEnabled()) {
        CopySounds(path, dir);
    }
}

// ---------------------------------------------------------------- ajustes
int GetSetting(const wchar_t* key, int def) {
    return static_cast<int>(GetPrivateProfileIntW(L"PSMenu", key, def, IniPath().c_str()));
}

std::wstring GetText(const wchar_t* key) {
    wchar_t buf[1024];
    DWORD n = GetPrivateProfileStringW(L"PSMenu", key, L"", buf, 1024, IniPath().c_str());
    return std::wstring(buf, n);
}

void SetText(const wchar_t* key, const std::wstring& value) {
    WritePrivateProfileStringW(L"PSMenu", key, value.c_str(), IniPath().c_str());
}

void SetSetting(const wchar_t* key, int value) {
    std::wstring v = std::to_wstring(value);
    WritePrivateProfileStringW(L"PSMenu", key, v.c_str(), IniPath().c_str());
}

}  // namespace sys
