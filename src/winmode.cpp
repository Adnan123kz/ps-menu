#include "winmode.h"

#include <shellapi.h>

#include <map>

#include "capture.h"
#include "system.h"

namespace winmode {
namespace {

constexpr LONG_PTR kFrameStyle = WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
constexpr LONG_PTR kFrameEx = WS_EX_DLGMODALFRAME | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_WINDOWEDGE;

LogFn g_log = nullptr;
bool (*g_probe)(HWND) = nullptr;

void Log(const std::wstring& text) {
    if (g_log) g_log(L"Ventana: " + text);
}

struct Saved {
    DWORD pid = 0;
    LONG_PTR style = 0, ex = 0;
    RECT rect = {};  // medida de ventana (sin maximizar)
    bool maximized = false;
};
std::map<HWND, Saved> g_saved;
std::map<HWND, ULONGLONG> g_maximize;  // ventanas que hay que volver a maximizar

DWORD PidOf(HWND w) {
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    return pid;
}

bool MonitorRect(HWND w, RECT& out) {
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi)) return false;
    out = mi.rcMonitor;
    return true;
}

bool Exclusive(HWND w) {
    if (GetForegroundWindow() != w) return false;
    if (g_probe) return g_probe(w);
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    return SUCCEEDED(SHQueryUserNotificationState(&state)) && state == QUNS_RUNNING_D3D_FULL_SCREEN;
}

std::wstring IniPath() { return sys::DataDir() + L"\\ajustes.ini"; }

// Alt+Intro, con códigos de tecla físicos (así lo leen los juegos).
void SendAltEnter() {
    auto key = [](WORD scan, bool up) {
        INPUT in = {};
        in.type = INPUT_KEYBOARD;
        in.ki.wScan = scan;
        in.ki.dwFlags = KEYEVENTF_SCANCODE | (up ? KEYEVENTF_KEYUP : 0);
        SendInput(1, &in, sizeof(INPUT));
    };
    key(0x38, false);
    Sleep(30);
    key(0x1C, false);
    Sleep(30);
    key(0x1C, true);
    key(0x38, true);
}

}  // namespace

void SetLogger(LogFn log) { g_log = log; }
void SetExclusiveProbe(bool (*probe)(HWND)) { g_probe = probe; }

std::wstring GameExe(HWND w) {
    if (!w || !IsWindow(w) || !IsWindowVisible(w) || sys::IsShellWindow(w)) return L"";
    if (GetWindowLongPtrW(w, GWL_STYLE) & WS_CHILD) return L"";
    const DWORD pid = PidOf(w);
    if (!pid || pid == GetCurrentProcessId()) return L"";
    // El escritorio, los avisos de Windows y los cuadros de diálogo no son juegos.
    wchar_t cls[64] = L"";
    GetClassNameW(w, cls, 64);
    if (lstrcmpW(cls, L"#32770") == 0) return L"";
    std::wstring path;
    if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t buf[MAX_PATH];
        DWORD size = MAX_PATH;
        if (QueryFullProcessImageNameW(process, 0, buf, &size)) path = buf;
        CloseHandle(process);
    }
    const std::wstring exe = winc::ExeName(path);
    return winc::Excluded(exe) ? std::wstring() : exe;
}

winc::Seen Inspect(HWND w) {
    winc::Seen s;
    s.exe = GameExe(w);
    if (s.exe.empty() || IsIconic(w)) return winc::Seen();
    s.window = reinterpret_cast<uintptr_t>(w);
    const LONG_PTR style = GetWindowLongPtrW(w, GWL_STYLE);
    s.borders = (style & WS_CAPTION) == WS_CAPTION || (style & WS_THICKFRAME) != 0;
    RECT r, m;
    s.covers = GetWindowRect(w, &r) && MonitorRect(w, m) && r.left <= m.left && r.top <= m.top && r.right >= m.right &&
               r.bottom >= m.bottom;
    s.exclusive = Exclusive(w);
    return s;
}

bool IsBorderless(HWND w) {
    RECT r, m;
    if (!IsWindow(w) || !GetWindowRect(w, &r) || !MonitorRect(w, m)) return false;
    const LONG_PTR style = GetWindowLongPtrW(w, GWL_STYLE);
    return (style & WS_CAPTION) != WS_CAPTION && !(style & WS_THICKFRAME) && EqualRect(&r, &m);
}

bool MakeBorderless(HWND w) {
    // Una ventana colgada nos colgaría a nosotros al cambiarle el estilo.
    if (!IsWindow(w) || IsHungAppWindow(w) || IsIconic(w) || capture::Elevated(w)) return false;
    g_maximize.erase(w);
    RECT monitor;
    if (!MonitorRect(w, monitor)) return false;
    auto it = g_saved.find(w);
    if (it == g_saved.end() || it->second.pid != PidOf(w)) {  // la primera vez: se apunta como estaba
        Saved s;
        s.pid = PidOf(w);
        s.style = GetWindowLongPtrW(w, GWL_STYLE);
        s.ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
        s.maximized = IsZoomed(w) != FALSE;
        if (s.maximized) ShowWindow(w, SW_RESTORE);  // así se ve su medida de ventana
        if (!GetWindowRect(w, &s.rect)) return false;
        g_saved[w] = s;
    } else if (IsZoomed(w)) {
        ShowWindow(w, SW_RESTORE);
    }
    const LONG_PTR style = GetWindowLongPtrW(w, GWL_STYLE), ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
    SetLastError(0);
    if (!SetWindowLongPtrW(w, GWL_STYLE, style & ~kFrameStyle) && GetLastError()) return false;
    SetWindowLongPtrW(w, GWL_EXSTYLE, ex & ~kFrameEx);
    return SetWindowPos(w, nullptr, monitor.left, monitor.top, monitor.right - monitor.left,
                        monitor.bottom - monitor.top,
                        SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS) != FALSE;
}

void Restore(HWND w) {
    const auto it = g_saved.find(w);
    if (it == g_saved.end()) return;
    const Saved s = it->second;
    g_saved.erase(it);
    if (!IsWindow(w) || PidOf(w) != s.pid || IsHungAppWindow(w)) return;
    SetWindowLongPtrW(w, GWL_STYLE, s.style & ~static_cast<LONG_PTR>(WS_MAXIMIZE));
    SetWindowLongPtrW(w, GWL_EXSTYLE, s.ex);
    const UINT flags = SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS;
    SetWindowPos(w, nullptr, s.rect.left, s.rect.top, s.rect.right - s.rect.left, s.rect.bottom - s.rect.top, flags);
    // Maximizar va un momento después: antes, el cambio de medida podría deshacerlo.
    if (s.maximized) g_maximize[w] = GetTickCount64() + 300;
}

bool Remembered(const std::wstring& exe) {
    return !exe.empty() && GetPrivateProfileIntW(L"Ventana", exe.c_str(), 0, IniPath().c_str()) == 1;
}

void Remember(const std::wstring& exe, bool on) {
    if (!exe.empty()) WritePrivateProfileStringW(L"Ventana", exe.c_str(), on ? L"1" : nullptr, IniPath().c_str());
}

Event Controller::Begin(HWND w, const std::wstring& exe, bool altEnter, bool asked, uint64_t now) {
    pending_ = Pending();
    pending_.window = w;
    pending_.exe = exe;
    pending_.altEnter = altEnter;
    pending_.asked = asked;
    if (altEnter) {
        Log(L"en pantalla exclusiva, mando Alt+Intro a " + exe);
        SendAltEnter();
        pending_.deadline = now + 2000;
    } else {
        if (!MakeBorderless(w)) return Fail();
        pending_.deadline = now + 250;  // un momento y se comprueba
    }
    return Event::None;
}

Event Controller::Fail() {
    Log(L"no se dejo: " + pending_.exe);
    watcher_.Refused(pending_.exe);
    if (pending_.asked) Remember(pending_.exe, false);
    Restore(pending_.window);
    pending_ = Pending();
    return Event::Failed;
}

Event Controller::Finish(bool ok, bool& asked) {
    asked = pending_.asked;
    if (!ok) return Fail();
    Log(L"sin bordes: " + pending_.exe);
    Remember(pending_.exe, true);
    pending_ = Pending();
    return Event::Done;
}

Event Controller::Enable(HWND w, uint64_t now) {
    const std::wstring exe = GameExe(w);
    if (exe.empty()) return Event::Failed;
    watcher_.Forgive(exe);
    watcher_.Drop(reinterpret_cast<uintptr_t>(w));
    Remember(exe, true);
    if (capture::Elevated(w)) {
        Log(L"el juego va como administrador: " + exe);
        Remember(exe, false);
        return Event::Failed;
    }
    watcher_.Applied(reinterpret_cast<uintptr_t>(w));
    return Begin(w, exe, Exclusive(w), true, now);
}

void Controller::Disable(HWND w) {
    const std::wstring exe = GameExe(w);
    if (pending_.window == w) pending_ = Pending();
    Remember(exe, false);
    Restore(w);
    Log(L"como estaba: " + exe);
}

Event Controller::Tick(uint64_t now, bool automatic, bool menuVisible, bool& asked) {
    asked = false;
    if (now - last_ < 100) return Event::None;
    last_ = now;
    for (auto it = g_maximize.begin(); it != g_maximize.end();) {
        if (GetTickCount64() < it->second) {
            ++it;
            continue;
        }
        if (IsWindow(it->first)) ShowWindowAsync(it->first, SW_MAXIMIZE);
        it = g_maximize.erase(it);
    }
    if (pending_.window) {
        const HWND w = pending_.window;
        if (!IsWindow(w)) {
            pending_ = Pending();
            return Event::None;
        }
        if (pending_.altEnter) {
            const bool front = GetForegroundWindow() == w;
            if (front && !Exclusive(w)) {
                if (!pending_.out) pending_.out = now;
                if (now - pending_.out < 300) return Event::None;  // que termine de cambiar
                pending_.altEnter = false;
                watcher_.Applied(reinterpret_cast<uintptr_t>(w));
                if (!MakeBorderless(w)) return Finish(false, asked);
                pending_.deadline = now + 250;
            } else if (now >= pending_.deadline) {
                asked = pending_.asked;
                if (front) return Fail();  // sigue en exclusiva: no se insiste
                pending_ = Pending();      // te has ido a otra ventana: nada
            }
            return Event::None;
        }
        if (now < pending_.deadline) return Event::None;
        if (IsBorderless(w)) return Finish(true, asked);
        if (!pending_.retried) {  // un reintento
            pending_.retried = true;
            MakeBorderless(w);
            pending_.deadline = now + 300;
            return Event::None;
        }
        return Finish(false, asked);
    }
    if (menuVisible) return Event::None;  // con el menú abierto solo se hace lo que pidas
    // Con mirar cuatro veces por segundo sobra (las esperas son de varios segundos).
    if (now - looked_ < 250) return Event::None;
    looked_ = now;
    const HWND front = GetForegroundWindow();
    const winc::Seen seen = Inspect(front);
    const winc::Action action = watcher_.Tick(now, seen, Remembered(seen.exe), automatic);
    if (action == winc::Action::None) return Event::None;
    return Begin(front, seen.exe, action == winc::Action::AltEnter, false, now);
}

}  // namespace winmode
