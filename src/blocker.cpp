#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <winioctl.h>

#include <atomic>
#include <cwctype>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "ViGEm/Client.h"
#include "blocker.h"
#include "setup.h"
#include "lang.h"
#include "input.h"
#include "system.h"

namespace blocker {
namespace {

// ----------------------------------------------------------------- HidHide
// Códigos de control oficiales de HidHide (HidHideIoctlContract.h).
constexpr DWORD kHidHideType = 32769;
constexpr DWORD Ioctl(DWORD fn) { return CTL_CODE(kHidHideType, fn, METHOD_BUFFERED, FILE_READ_DATA); }
const DWORD IOCTL_GET_WHITELIST = Ioctl(2048);
const DWORD IOCTL_SET_WHITELIST = Ioctl(2049);
const DWORD IOCTL_GET_BLACKLIST = Ioctl(2050);
const DWORD IOCTL_SET_BLACKLIST = Ioctl(2051);
const DWORD IOCTL_GET_ACTIVE = Ioctl(2052);
const DWORD IOCTL_SET_ACTIVE = Ioctl(2053);
const DWORD IOCTL_GET_WLINVERSE = Ioctl(2054);
const DWORD IOCTL_ADD_SESSION_BLACKLIST = Ioctl(2056);
const DWORD IOCTL_CLR_SESSION_BLACKLIST = Ioctl(2057);

void (*g_log)(const std::wstring&) = nullptr;
void Log(const std::wstring& s) {
    if (g_log) g_log(s);
}

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

HANDLE OpenHidHide() {
    return CreateFileW(L"\\\\.\\HidHide", GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, nullptr);
}

bool GetBool(HANDLE h, DWORD code, bool& value) {
    BOOLEAN b = FALSE;
    DWORD needed = 0;
    if (!DeviceIoControl(h, code, nullptr, 0, &b, sizeof(b), &needed, nullptr)) return false;
    value = b != FALSE;
    return true;
}

bool SetActive(HANDLE h, bool on) {
    BOOLEAN b = on ? TRUE : FALSE;
    DWORD needed = 0;
    return DeviceIoControl(h, IOCTL_SET_ACTIVE, &b, sizeof(b), nullptr, 0, &needed, nullptr) != FALSE;
}

std::vector<std::wstring> FromMulti(const std::vector<wchar_t>& buf) {
    std::vector<std::wstring> out;
    size_t i = 0;
    while (i < buf.size() && buf[i] != L'\0') {
        std::wstring s;
        while (i < buf.size() && buf[i] != L'\0') s += buf[i++];
        out.push_back(s);
        ++i;
    }
    return out;
}

std::vector<wchar_t> ToMulti(const std::vector<std::wstring>& list) {
    std::vector<wchar_t> buf;
    for (const auto& s : list) {
        buf.insert(buf.end(), s.begin(), s.end());
        buf.push_back(L'\0');
    }
    buf.push_back(L'\0');
    if (list.empty()) buf.push_back(L'\0');  // lista vacía = dos ceros
    return buf;
}

bool GetList(HANDLE h, DWORD code, std::vector<std::wstring>& out) {
    DWORD needed = 0;
    if (!DeviceIoControl(h, code, nullptr, 0, nullptr, 0, &needed, nullptr)) return false;
    std::vector<wchar_t> buf(needed / sizeof(wchar_t) + 2, L'\0');
    if (!DeviceIoControl(h, code, nullptr, 0, buf.data(),
                         static_cast<DWORD>((buf.size() - 2) * sizeof(wchar_t)), &needed, nullptr))
        return false;
    out = FromMulti(buf);
    return true;
}

bool SetList(HANDLE h, DWORD code, const std::vector<std::wstring>& list) {
    std::vector<wchar_t> buf = ToMulti(list);
    DWORD needed = 0;
    return DeviceIoControl(h, code, buf.data(), static_cast<DWORD>(buf.size() * sizeof(wchar_t)),
                           nullptr, 0, &needed, nullptr) != FALSE;
}

// "C:\Users\...\PSMenu.exe" -> "\Device\HarddiskVolume3\Users\...\PSMenu.exe" (formato de HidHide)
std::wstring FullImageName(const std::wstring& path) {
    wchar_t mount[MAX_PATH];
    if (!GetVolumePathNameW(path.c_str(), mount, MAX_PATH)) return L"";
    std::wstring mp = mount;  // "C:\"
    if (mp.size() < 2 || mp[1] != L':') return L"";
    wchar_t dev[MAX_PATH];
    std::wstring drive = mp.substr(0, 2);  // "C:"
    if (!QueryDosDeviceW(drive.c_str(), dev, MAX_PATH)) return L"";
    std::wstring rest = path.substr(mp.size());  // sin "C:\"
    return std::wstring(dev) + L"\\" + rest;
}

std::wstring SelfPath() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return (n > 0 && n < MAX_PATH) ? std::wstring(buf) : std::wstring();
}

// Programas que hacen lo mismo y chocarían con PS Menu.
std::wstring ConflictingProgram() {
    const wchar_t* names[] = {L"dsx.exe",        L"dualsensex.exe", L"ds4windows.exe",
                              L"dsadvance.exe",  L"dualsensy.exe",  L"handheldcompanion.exe"};
    std::wstring found;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return found;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        std::wstring exe = Lower(pe.szExeFile);
        for (const wchar_t* n : names)
            if (exe == n) found = pe.szExeFile;
    }
    CloseHandle(snap);
    return found;
}

// ----------------------------------------------------------------- estado
std::mutex g_mutex;  // protege el mando virtual y el estado compartido
std::atomic<bool> g_enabled{false};
std::atomic<bool> g_menuOpen{false};
std::atomic<bool> g_latchPending{false};

HANDLE g_hidhide = INVALID_HANDLE_VALUE;
bool g_sessionMode = false;        // HidHide moderno: se deshace solo al cerrar PS Menu
bool g_weActivated = false;        // fuimos nosotros quienes encendimos HidHide
std::set<std::wstring> g_hidden;   // identificadores ya escondidos (en minúsculas)
std::vector<std::wstring> g_persistentAdded;  // los añadidos a la lista permanente

PVIGEM_CLIENT g_client = nullptr;
PVIGEM_TARGET g_target = nullptr;
PadType g_type = PadType::Xbox;
uint32_t g_latchMask = 0;  // botones que seguían pulsados al cerrar el menú
uint8_t g_lastLarge = 0, g_lastSmall = 0;

// Máscara propia de todos los botones digitales (para el "enganche" al cerrar el menú).
enum : uint32_t {
    bCross = 1u << 0, bCircle = 1u << 1, bSquare = 1u << 2, bTriangle = 1u << 3,
    bL1 = 1u << 4, bR1 = 1u << 5, bL2 = 1u << 6, bR2 = 1u << 7, bL3 = 1u << 8, bR3 = 1u << 9,
    bCreate = 1u << 10, bOptions = 1u << 11, bTouch = 1u << 12,
    bUp = 1u << 13, bDown = 1u << 14, bLeft = 1u << 15, bRight = 1u << 16,
};

uint32_t Digital(const ds::PadState& s) {
    uint32_t m = 0;
    if (s.cross) m |= bCross;
    if (s.circle) m |= bCircle;
    if (s.square) m |= bSquare;
    if (s.triangle) m |= bTriangle;
    if (s.l1) m |= bL1;
    if (s.r1) m |= bR1;
    if (s.l2Button) m |= bL2;
    if (s.r2Button) m |= bR2;
    if (s.l3) m |= bL3;
    if (s.r3) m |= bR3;
    if (s.create) m |= bCreate;
    if (s.options) m |= bOptions;
    if (s.touchpad) m |= bTouch;
    if (s.up) m |= bUp;
    if (s.down) m |= bDown;
    if (s.left) m |= bLeft;
    if (s.right) m |= bRight;
    return m;
}

SHORT AxisToShort(uint8_t v, bool invert) {
    int x = static_cast<int>(v) - 128;
    if (invert) x = -x - 1;
    int r = x * 258;
    if (r > 32767) r = 32767;
    if (r < -32768) r = -32768;
    return static_cast<SHORT>(r);
}

void SubmitNeutral() {
    if (!g_client || !g_target) return;
    if (g_type == PadType::Xbox) {
        XUSB_REPORT r;
        XUSB_REPORT_INIT(&r);
        vigem_target_x360_update(g_client, g_target, r);
    } else {
        DS4_REPORT r;
        DS4_REPORT_INIT(&r);
        vigem_target_ds4_update(g_client, g_target, r);
    }
}

void Submit(const ds::PadState& s, uint32_t keep) {
    if (!g_client || !g_target) return;
    auto on = [&](uint32_t b) { return (keep & b) != 0; };
    if (g_type == PadType::Xbox) {
        XUSB_REPORT r;
        XUSB_REPORT_INIT(&r);
        USHORT w = 0;
        if (on(bCross)) w |= XUSB_GAMEPAD_A;
        if (on(bCircle)) w |= XUSB_GAMEPAD_B;
        if (on(bSquare)) w |= XUSB_GAMEPAD_X;
        if (on(bTriangle)) w |= XUSB_GAMEPAD_Y;
        if (on(bL1)) w |= XUSB_GAMEPAD_LEFT_SHOULDER;
        if (on(bR1)) w |= XUSB_GAMEPAD_RIGHT_SHOULDER;
        if (on(bL3)) w |= XUSB_GAMEPAD_LEFT_THUMB;
        if (on(bR3)) w |= XUSB_GAMEPAD_RIGHT_THUMB;
        if (on(bCreate) || on(bTouch)) w |= XUSB_GAMEPAD_BACK;
        if (on(bOptions)) w |= XUSB_GAMEPAD_START;
        if (on(bUp)) w |= XUSB_GAMEPAD_DPAD_UP;
        if (on(bDown)) w |= XUSB_GAMEPAD_DPAD_DOWN;
        if (on(bLeft)) w |= XUSB_GAMEPAD_DPAD_LEFT;
        if (on(bRight)) w |= XUSB_GAMEPAD_DPAD_RIGHT;
        r.wButtons = w;
        r.bLeftTrigger = s.l2;
        r.bRightTrigger = s.r2;
        r.sThumbLX = AxisToShort(s.lx, false);
        r.sThumbLY = AxisToShort(s.ly, true);
        r.sThumbRX = AxisToShort(s.rx, false);
        r.sThumbRY = AxisToShort(s.ry, true);
        vigem_target_x360_update(g_client, g_target, r);
    } else {
        DS4_REPORT r;
        DS4_REPORT_INIT(&r);
        r.bThumbLX = s.lx;
        r.bThumbLY = s.ly;
        r.bThumbRX = s.rx;
        r.bThumbRY = s.ry;
        r.bTriggerL = s.l2;
        r.bTriggerR = s.r2;
        USHORT w = 0;
        if (on(bCross)) w |= DS4_BUTTON_CROSS;
        if (on(bCircle)) w |= DS4_BUTTON_CIRCLE;
        if (on(bSquare)) w |= DS4_BUTTON_SQUARE;
        if (on(bTriangle)) w |= DS4_BUTTON_TRIANGLE;
        if (on(bL1)) w |= DS4_BUTTON_SHOULDER_LEFT;
        if (on(bR1)) w |= DS4_BUTTON_SHOULDER_RIGHT;
        if (on(bL2)) w |= DS4_BUTTON_TRIGGER_LEFT;
        if (on(bR2)) w |= DS4_BUTTON_TRIGGER_RIGHT;
        if (on(bL3)) w |= DS4_BUTTON_THUMB_LEFT;
        if (on(bR3)) w |= DS4_BUTTON_THUMB_RIGHT;
        if (on(bCreate)) w |= DS4_BUTTON_SHARE;
        if (on(bOptions)) w |= DS4_BUTTON_OPTIONS;
        r.wButtons = w;
        // Cruceta (solo con las direcciones que no estén "enganchadas")
        bool u = on(bUp), d = on(bDown), l = on(bLeft), rt = on(bRight);
        DS4_DPAD_DIRECTIONS dir = DS4_BUTTON_DPAD_NONE;
        if (u && rt) dir = DS4_BUTTON_DPAD_NORTHEAST;
        else if (u && l) dir = DS4_BUTTON_DPAD_NORTHWEST;
        else if (d && rt) dir = DS4_BUTTON_DPAD_SOUTHEAST;
        else if (d && l) dir = DS4_BUTTON_DPAD_SOUTHWEST;
        else if (u) dir = DS4_BUTTON_DPAD_NORTH;
        else if (d) dir = DS4_BUTTON_DPAD_SOUTH;
        else if (l) dir = DS4_BUTTON_DPAD_WEST;
        else if (rt) dir = DS4_BUTTON_DPAD_EAST;
        DS4_SET_DPAD(&r, dir);
        r.bSpecial = on(bTouch) ? DS4_SPECIAL_BUTTON_TOUCHPAD : 0;
        vigem_target_ds4_update(g_client, g_target, r);
    }
}

// Vibración que pide el juego -> al DualSense real.
VOID CALLBACK X360Notify(PVIGEM_CLIENT, PVIGEM_TARGET, UCHAR large, UCHAR small, UCHAR, LPVOID) {
    if (large == g_lastLarge && small == g_lastSmall) return;
    g_lastLarge = large;
    g_lastSmall = small;
    input::SetRumble(large, small);
}

VOID CALLBACK Ds4Notify(PVIGEM_CLIENT, PVIGEM_TARGET, UCHAR large, UCHAR small, DS4_LIGHTBAR_COLOR,
                        LPVOID) {
    if (large == g_lastLarge && small == g_lastSmall) return;
    g_lastLarge = large;
    g_lastSmall = small;
    input::SetRumble(large, small);
}

// Quita el mando copia. A propósito NO se libera su memoria ni la conexión:
// el hilo de vibración de la librería ViGEm puede seguir usándolas un momento
// después, y liberarlas podría cerrar PS Menu de golpe. Son unos pocos bytes;
// Windows lo recoge todo al salir (y ViGEmBus quita el mando al cerrarse PS Menu).
void RemoveVirtualPad() {
    if (g_client && g_target) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
        if (g_type == PadType::Xbox) vigem_target_x360_unregister_notification(g_target);
        else vigem_target_ds4_unregister_notification(g_target);
#pragma GCC diagnostic pop
        vigem_target_remove(g_client, g_target);
    }
    g_target = nullptr;
    input::IgnoreXInputSlot(-1);
}

// Mientras haya un mando escondido en la lista permanente, Windows tiene el encargo de
// soltarlo la próxima vez que se entre, por si se va la luz o se mata el programa.
// Con PS Menu abierto, ese encargo no hace nada (mira wWinMain, "--soltar-mando").
void ReleaseOnLogon(bool on) {
    const wchar_t* key = L"Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce";
    if (!on) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, key, L"PSMenuSoltarMando");
        return;
    }
    wchar_t self[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    const std::wstring line = L"\"" + std::wstring(self, n) + L"\" --soltar-mando";
    RegSetKeyValueW(HKEY_CURRENT_USER, key, L"PSMenuSoltarMando", REG_SZ, line.c_str(),
                    static_cast<DWORD>((line.size() + 1) * sizeof(wchar_t)));
}

// Guardar en los ajustes lo añadido a la lista permanente (por si PS Menu se cuelga).
void SavePersistentRecord() {
    std::wstring joined;
    for (const auto& s : g_persistentAdded) joined += s + L"|";
    WritePrivateProfileStringW(L"PSMenu", L"HidHideAnadidos", joined.c_str(),
                               (sys::DataDir() + L"\\ajustes.ini").c_str());
    sys::SetSetting(L"HidHideActivadoPorPSMenu", g_weActivated ? 1 : 0);
    ReleaseOnLogon(!g_persistentAdded.empty() || g_weActivated);
}

std::vector<std::wstring> LoadPersistentRecord() {
    wchar_t buf[4096] = L"";
    GetPrivateProfileStringW(L"PSMenu", L"HidHideAnadidos", L"", buf, 4096,
                             (sys::DataDir() + L"\\ajustes.ini").c_str());
    std::vector<std::wstring> out;
    std::wstring cur;
    for (const wchar_t* p = buf; *p; ++p) {
        if (*p == L'|') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur += *p;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// Quita de la lista permanente lo que añadió PS Menu.
void RemovePersistent(HANDLE h, const std::vector<std::wstring>& ours) {
    if (ours.empty()) return;
    std::vector<std::wstring> list;
    if (!GetList(h, IOCTL_GET_BLACKLIST, list)) return;
    std::set<std::wstring> remove;
    for (const auto& s : ours) remove.insert(Lower(s));
    std::vector<std::wstring> kept;
    for (const auto& s : list)
        if (!remove.count(Lower(s))) kept.push_back(s);
    if (kept.size() != list.size()) {
        bool ok = SetList(h, IOCTL_SET_BLACKLIST, kept);
        Log(ok ? L"HidHide: mando quitado de la lista permanente" : L"HidHide: ERROR al limpiar la lista");
    }
}

// Mandos que PS Menu ya ha visto alguna vez (para esconderlos antes de que se
// conecten: si no, Steam podría cogerlos primero al encender el mando).
std::vector<std::wstring> LoadKnown() {
    wchar_t buf[8192] = L"";
    GetPrivateProfileStringW(L"PSMenu", L"MandosConocidos", L"", buf, 8192,
                             (sys::DataDir() + L"\\ajustes.ini").c_str());
    std::vector<std::wstring> out;
    std::wstring cur;
    for (const wchar_t* p = buf; *p; ++p) {
        if (*p == L'|') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur += *p;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

void SaveKnown(const std::vector<std::wstring>& ids) {
    std::wstring joined;
    for (const auto& s : ids) joined += s + L"|";
    WritePrivateProfileStringW(L"PSMenu", L"MandosConocidos", joined.c_str(),
                               (sys::DataDir() + L"\\ajustes.ini").c_str());
}

// Esconde los DualSense (conectados ahora o vistos antes) que aún no estén escondidos.
bool HideNew() {
    std::vector<std::wstring> known = LoadKnown();
    std::set<std::wstring> knownLower;
    for (const auto& k : known) knownLower.insert(Lower(k));
    bool knownChanged = false;
    for (const auto& id : input::DualSenseInstanceIds()) {
        if (!knownLower.count(Lower(id))) {
            known.push_back(id);
            knownLower.insert(Lower(id));
            knownChanged = true;
        }
    }
    if (knownChanged) {
        while (known.size() > 12) known.erase(known.begin());  // como mucho 12 recordados
        SaveKnown(known);
    }

    std::vector<std::wstring> fresh;
    for (const auto& id : known)
        if (!g_hidden.count(Lower(id))) fresh.push_back(id);
    if (fresh.empty()) return true;

    bool ok;
    if (g_sessionMode) {
        std::vector<wchar_t> buf = ToMulti(fresh);
        DWORD needed = 0;
        ok = DeviceIoControl(g_hidhide, IOCTL_ADD_SESSION_BLACKLIST, buf.data(),
                             static_cast<DWORD>(buf.size() * sizeof(wchar_t)), nullptr, 0, &needed,
                             nullptr) != FALSE;
    } else {
        std::vector<std::wstring> list;
        ok = GetList(g_hidhide, IOCTL_GET_BLACKLIST, list);
        if (ok) {
            std::set<std::wstring> have;
            for (const auto& s : list) have.insert(Lower(s));
            for (const auto& id : fresh) {
                if (!have.count(Lower(id))) {
                    list.push_back(id);
                    g_persistentAdded.push_back(id);
                }
            }
            SavePersistentRecord();
            ok = SetList(g_hidhide, IOCTL_SET_BLACKLIST, list);
        }
    }
    if (ok) {
        for (const auto& id : fresh) g_hidden.insert(Lower(id));
        Log(L"HidHide: mando escondido a los juegos (" + std::to_wstring(fresh.size()) + L")");
    } else {
        Log(L"HidHide: ERROR al esconder el mando, error " + std::to_wstring(GetLastError()));
    }
    return ok;
}

}  // namespace

void DisableLocked();

namespace {

// ¿Existe HidHide? (Si dice "acceso denegado", existe pero no nos deja.)
bool HidHidePresent() {
    HANDLE h = OpenHidHide();
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED;
    CloseHandle(h);
    return true;
}

// Conecta con ViGEmBus una vez y guarda la conexión. Hay que tener g_mutex.
bool EnsureVigemLocked() {
    if (g_client) return true;
    PVIGEM_CLIENT c = vigem_alloc();
    VIGEM_ERROR err = c ? vigem_connect(c) : VIGEM_ERROR_BUS_NOT_FOUND;
    if (!VIGEM_SUCCESS(err)) {
        if (c) vigem_free(c);
        Log(L"ViGEmBus no disponible, codigo " + std::to_wstring(static_cast<long>(err)));
        return false;
    }
    g_client = c;
    return true;
}

}  // namespace

std::wstring DriverReport() {
    std::lock_guard<std::mutex> lock(g_mutex);
    bool hid = HidHidePresent();
    bool vig = EnsureVigemLocked();
    return T(hid ? lang::S_DRIVER_HIDHIDE_OK : lang::S_DRIVER_HIDHIDE_NO) + L"  ·  " +
           T(vig ? lang::S_DRIVER_VIGEM_OK : lang::S_DRIVER_VIGEM_NO);
}

bool DriversRespond() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return HidHidePresent() && EnsureVigemLocked();
}

void SetLogger(void (*log)(const std::wstring&)) { g_log = log; }

void CleanupLeftovers() {
    auto ours = LoadPersistentRecord();
    bool weActivated = sys::GetSetting(L"HidHideActivadoPorPSMenu", 0) == 1;
    if (ours.empty() && !weActivated) return;
    HANDLE h = OpenHidHide();
    if (h == INVALID_HANDLE_VALUE) return;
    Log(L"Limpiando restos de un cierre anterior de PS Menu");
    RemovePersistent(h, ours);
    if (weActivated) {
        std::vector<std::wstring> list;
        if (GetList(h, IOCTL_GET_BLACKLIST, list) && list.empty()) SetActive(h, false);
    }
    CloseHandle(h);
    g_persistentAdded.clear();
    g_weActivated = false;
    SavePersistentRecord();
}

bool Enable(PadType type, std::wstring& message) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_enabled) return true;

    std::wstring conflict = ConflictingProgram();
    if (!conflict.empty()) {
        message = T(lang::S_CLOSE_CONFLICT, {conflict});
        Log(L"Bloqueo: no activado, esta abierto " + conflict);
        return false;
    }

    // 0) ¿Están los dos drivers? Se dice todo lo que falta de una vez.
    {
        bool hid = HidHidePresent();
        bool vig = EnsureVigemLocked();
        if (!hid || !vig) {
            // Si lo que falta ya tiene su servicio, está puesto y solo falta reiniciar.
            if ((hid || setup::ServiceExists(L"HidHide")) && (vig || setup::ServiceExists(L"ViGEmBus"))) {
                message = T(lang::S_RESTART_TO_FINISH);
                Log(L"Bloqueo: " + lang::ForLog(message));
                return false;
            }
            message = !hid && !vig ? T(lang::S_MISSING_BOTH)
                      : !hid       ? T(lang::S_MISSING_HIDHIDE)
                                   : T(lang::S_MISSING_VIGEM);
            Log(L"Bloqueo: " + lang::ForLog(message));
            return false;
        }
    }

    // 1) HidHide
    g_hidhide = OpenHidHide();
    if (g_hidhide == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        message = err == ERROR_ACCESS_DENIED ? T(lang::S_HIDHIDE_DENIED)
                                             : setup::ServiceExists(L"HidHide") ? T(lang::S_RESTART_TO_FINISH)
                                                                      : T(lang::S_MISSING_HIDHIDE);
        Log(L"Bloqueo: no se pudo abrir HidHide, error " + std::to_wstring(err));
        return false;
    }

    // Lista blanca: PS Menu tiene que poder seguir leyendo el mando escondido.
    std::wstring me = FullImageName(SelfPath());
    bool inverse = false;
    GetBool(g_hidhide, IOCTL_GET_WLINVERSE, inverse);
    std::vector<std::wstring> white;
    if (!me.empty() && GetList(g_hidhide, IOCTL_GET_WHITELIST, white)) {
        bool present = false;
        std::vector<std::wstring> next;
        for (const auto& s : white) {
            if (Lower(s) == Lower(me)) present = true;
            else next.push_back(s);
        }
        if (!inverse && !present) {
            next.push_back(me);
            bool ok = SetList(g_hidhide, IOCTL_SET_WHITELIST, next);
            Log(ok ? L"HidHide: PS Menu en la lista blanca" : L"HidHide: ERROR con la lista blanca");
        } else if (inverse && present) {
            SetList(g_hidhide, IOCTL_SET_WHITELIST, next);  // en modo inverso, fuera de la lista
        }
    }

    // ¿Está HidHide encendido? Si no, lo encendemos solo si no hay nada más en su lista
    // permanente (para no esconder de golpe otros mandos que tuvieras configurados).
    bool active = false;
    GetBool(g_hidhide, IOCTL_GET_ACTIVE, active);
    if (!active) {
        std::vector<std::wstring> list;
        GetList(g_hidhide, IOCTL_GET_BLACKLIST, list);
        if (!list.empty()) {
            message = T(lang::S_HIDHIDE_OTHERS);
            Log(L"Bloqueo: HidHide apagado con lista no vacia, no lo toco");
            CloseHandle(g_hidhide);
            g_hidhide = INVALID_HANDLE_VALUE;
            return false;
        }
        if (!SetActive(g_hidhide, true)) {
            message = T(lang::S_HIDHIDE_ON_FAILED);
            CloseHandle(g_hidhide);
            g_hidhide = INVALID_HANDLE_VALUE;
            return false;
        }
        g_weActivated = true;
        SavePersistentRecord();
        Log(L"HidHide: encendido por PS Menu");
    }

    // ¿Tiene el modo "mientras PS Menu esté abierto"? Se prueba con una lista vacía.
    {
        std::vector<wchar_t> empty = ToMulti({});
        DWORD needed = 0;
        g_sessionMode = DeviceIoControl(g_hidhide, IOCTL_ADD_SESSION_BLACKLIST, empty.data(),
                                        static_cast<DWORD>(empty.size() * sizeof(wchar_t)), nullptr, 0,
                                        &needed, nullptr) != FALSE;
        Log(g_sessionMode ? L"HidHide: modo sesion disponible (seguro ante cierres)"
                          : L"HidHide: version antigua, uso la lista permanente con limpieza");
    }

    // 2) Mando copia (ViGEmBus). La conexión se abre una vez y se reutiliza.
    VIGEM_ERROR err = VIGEM_ERROR_NONE;
    if (!g_client) {
        PVIGEM_CLIENT c = vigem_alloc();
        err = c ? vigem_connect(c) : VIGEM_ERROR_BUS_NOT_FOUND;
        if (!VIGEM_SUCCESS(err)) {
            if (c) vigem_free(c);
            message = setup::ServiceExists(L"ViGEmBus") ? T(lang::S_RESTART_TO_FINISH)
                                                        : T(lang::S_MISSING_VIGEM);
            Log(L"Bloqueo: ViGEmBus no disponible, codigo " + std::to_wstring(static_cast<long>(err)));
            DisableLocked();
            return false;
        }
        g_client = c;
    }
    g_type = type;
    g_target = type == PadType::Xbox ? vigem_target_x360_alloc() : vigem_target_ds4_alloc();
    err = vigem_target_add(g_client, g_target);
    if (!VIGEM_SUCCESS(err)) {
        message = T(lang::S_NO_VIRTUAL_PAD);
        Log(L"Bloqueo: vigem_target_add fallo, codigo " + std::to_wstring(static_cast<long>(err)));
        vigem_target_free(g_target);  // nunca llegó a conectarse: se puede liberar
        g_target = nullptr;
        DisableLocked();
        return false;
    }
    if (type == PadType::Xbox) {
        vigem_target_x360_register_notification(g_client, g_target, &X360Notify, nullptr);
        ULONG index = 0;
        if (VIGEM_SUCCESS(vigem_target_x360_get_user_index(g_client, g_target, &index)))
            input::IgnoreXInputSlot(static_cast<int>(index));
    } else {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
        vigem_target_ds4_register_notification(g_client, g_target, &Ds4Notify, nullptr);
#pragma GCC diagnostic pop
    }
    SubmitNeutral();
    Log(type == PadType::Xbox ? L"Mando copia creado: Xbox" : L"Mando copia creado: PS4");

    // 3) Esconder el real
    g_hidden.clear();
    if (!HideNew()) {
        message = T(lang::S_HIDE_FAILED);
        // Deshacer todo: sin esconder el real, el juego vería dos mandos.
        DisableLocked();
        return false;
    }

    input::SetFullMode(true);
    g_latchPending = true;  // lo que esté pulsado ahora no pasa al juego hasta soltarlo
    g_enabled = true;
    message = T(lang::S_BLOCK_RESTART_GAMES);
    return true;
}

// Deshace el bloqueo. Hay que llamarla con g_mutex ya cogido.
void DisableLocked() {
    bool was = g_enabled;
    g_enabled = false;
    input::SetRumble(0, 0);
    RemoveVirtualPad();
    if (g_hidhide != INVALID_HANDLE_VALUE) {
        if (g_sessionMode) {
            DWORD needed = 0;
            DeviceIoControl(g_hidhide, IOCTL_CLR_SESSION_BLACKLIST, nullptr, 0, nullptr, 0, &needed,
                            nullptr);
        } else {
            RemovePersistent(g_hidhide, g_persistentAdded);
        }
        if (g_weActivated) {
            std::vector<std::wstring> list;
            if (GetList(g_hidhide, IOCTL_GET_BLACKLIST, list) && list.empty()) SetActive(g_hidhide, false);
        }
        CloseHandle(g_hidhide);
        g_hidhide = INVALID_HANDLE_VALUE;
    }
    g_persistentAdded.clear();
    g_weActivated = false;
    g_hidden.clear();
    SavePersistentRecord();
    if (was) Log(L"Bloqueo desactivado: el mando real vuelve a verse en los juegos");
}

void EmergencyRestore() {
    if (g_hidhide == INVALID_HANDLE_VALUE) return;
    if (g_sessionMode) {
        DWORD needed = 0;
        DeviceIoControl(g_hidhide, IOCTL_CLR_SESSION_BLACKLIST, nullptr, 0, nullptr, 0, &needed, nullptr);
    } else {
        RemovePersistent(g_hidhide, g_persistentAdded);
    }
}

void Disable() {
    std::lock_guard<std::mutex> lock(g_mutex);
    DisableLocked();
}

bool Enabled() { return g_enabled; }

void SetMenuOpen(bool open) {
    bool was = g_menuOpen.exchange(open);
    if (was && !open) g_latchPending = true;
    if (open && g_enabled) {
        std::lock_guard<std::mutex> lock(g_mutex);
        SubmitNeutral();
    }
}

void Refresh() {
    if (!g_enabled) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_hidhide != INVALID_HANDLE_VALUE) HideNew();
}

void OnPadState(const ds::PadState& s) {
    if (!g_enabled) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_enabled) return;
    uint32_t pressed = Digital(s);
    if (g_menuOpen) {
        SubmitNeutral();
        return;
    }
    if (g_latchPending.exchange(false)) g_latchMask = pressed;
    g_latchMask &= pressed;  // al soltar un botón, deja de estar enganchado
    Submit(s, pressed & ~g_latchMask);
}

std::wstring StatusText() {
    if (!g_enabled) return L"";
    return g_type == PadType::Xbox ? T(lang::S_BLOCK_ON_XBOX) : T(lang::S_BLOCK_ON_PS4);
}

}  // namespace blocker
