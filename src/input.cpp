#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
extern "C" {
#include <hidsdi.h>
#include <hidpi.h>
}

#include <atomic>
#include <cwctype>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "lang.h"
#include "dualsense.h"
#include "input.h"

namespace input {
namespace {

// ---------------------------------------------------------------- DualSense
struct Reader {
    std::wstring path;
    std::wstring instanceId;
    HANDLE handle = INVALID_HANDLE_VALUE;       // lectura (asíncrona)
    HANDLE writeHandle = INVALID_HANDLE_VALUE;  // vibración y modo completo
    size_t inputLen = 0;
    size_t outputLen = 0;
    size_t featureLen = 0;
    bool bluetooth = false;
    bool fullModeRequested = false;
    std::atomic<uint32_t> buttons{0};
    std::atomic<unsigned long> reports{0};
    std::atomic<int> battery{-1};
    std::atomic<int> charge{0};  // 0 descargando, 1 cargando, 2 completa
    std::atomic<bool> alive{true};
    std::atomic<bool> stop{false};
    std::thread thread;
};

std::map<std::wstring, std::unique_ptr<Reader>> g_readers;
std::map<std::wstring, DWORD> g_failed;          // rutas que no se pudieron abrir
std::map<std::wstring, std::wstring> g_instanceIds;  // ruta -> identificador de dispositivo
std::mutex g_writeMutex;                          // escrituras al mando (vibración)
uint8_t g_outputSeq = 0;
std::atomic<bool> g_fullMode{false};
std::atomic<int> g_ignoreSlot{-1};
void (*g_log)(const std::wstring&) = nullptr;
std::atomic<void (*)(const ds::PadState&)> g_listener{nullptr};

void Log(const std::wstring& s) {
    if (g_log) g_log(s);
}

std::wstring Num(unsigned long v) { return std::to_wstring(v); }

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

bool Contains(const std::wstring& h, const wchar_t* n) { return h.find(n) != std::wstring::npos; }

bool PathLooksLikeDualSense(const std::wstring& path) {
    std::wstring p = Lower(path);
    if (!Contains(p, L"054c")) return false;
    return Contains(p, L"pid_0ce6") || Contains(p, L"pid&0ce6") || Contains(p, L"pid_0df2") ||
           Contains(p, L"pid&0df2");
}

bool IsBluetoothPath(const std::wstring& path) {
    std::wstring p = Lower(path);
    return Contains(p, L"00001124-0000-1000-8000-00805f9b34fb") || Contains(p, L"bth");
}

uint32_t ToMask(const ds::PadState& s) {
    uint32_t m = 0;
    if (s.ps) m |= PS;
    if (s.cross) m |= Cross;
    if (s.circle) m |= Circle;
    if (s.square) m |= Square;
    if (s.triangle) m |= Triangle;
    if (s.up) m |= Up;
    if (s.down) m |= Down;
    if (s.left) m |= Left;
    if (s.right) m |= Right;
    if (s.touchpad) m |= Touchpad;
    if (s.l1) m |= L1;
    if (s.r1) m |= R1;
    return m;
}

struct Found {
    std::wstring path;
    std::wstring instanceId;
};

std::vector<Found> FindDualSense() {
    std::vector<Found> result;
    GUID hidGuid;
    HidD_GetHidGuid(&hidGuid);
    HDEVINFO set = SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr,
                                        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return result;
    SP_DEVICE_INTERFACE_DATA ifd;
    ifd.cbSize = sizeof(ifd);
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &hidGuid, i, &ifd); ++i) {
        DWORD required = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &ifd, nullptr, 0, &required, nullptr);
        if (required == 0) continue;
        std::vector<BYTE> mem(required);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(mem.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        SP_DEVINFO_DATA devInfo;
        devInfo.cbSize = sizeof(devInfo);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &ifd, detail, required, nullptr, &devInfo))
            continue;
        std::wstring path = detail->DevicePath;
        bool match = PathLooksLikeDualSense(path);
        if (!match) {
            HANDLE h = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                   OPEN_EXISTING, 0, nullptr);
            if (h != INVALID_HANDLE_VALUE) {
                HIDD_ATTRIBUTES attr;
                attr.Size = sizeof(attr);
                match = HidD_GetAttributes(h, &attr) &&
                        ds::IsDualSense(attr.VendorID, attr.ProductID);
                CloseHandle(h);
            }
        }
        if (!match) continue;
        Found f;
        f.path = path;
        wchar_t id[MAX_DEVICE_ID_LEN + 1] = L"";
        if (CM_Get_Device_IDW(devInfo.DevInst, id, MAX_DEVICE_ID_LEN, 0) == CR_SUCCESS)
            f.instanceId = id;
        result.push_back(f);
    }
    SetupDiDestroyDeviceInfoList(set);
    return result;
}

// Pedir el informe de calibración (0x05) hace que el mando por Bluetooth pase al modo completo.
void RequestFullMode(Reader* r) {
    if (!r->bluetooth || r->fullModeRequested || r->writeHandle == INVALID_HANDLE_VALUE) return;
    r->fullModeRequested = true;
    // El tamaño tiene que ser el que declara el mando (como mínimo 41 bytes para el 0x05).
    std::vector<uint8_t> buf(r->featureLen >= 41 ? r->featureLen : 64, 0);
    buf[0] = 0x05;
    bool ok = HidD_GetFeature(r->writeHandle, buf.data(), static_cast<ULONG>(buf.size())) != FALSE;
    Log(ok ? L"Mando Bluetooth: modo completo pedido" : L"Mando Bluetooth: no acepto el modo completo");
}

void ReaderLoop(Reader* r) {
    std::vector<uint8_t> buf(r->inputLen ? r->inputLen : 128);
    OVERLAPPED ov = {};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bool running = ov.hEvent != nullptr;
    while (running && !r->stop) {
        ResetEvent(ov.hEvent);
        DWORD got = 0;
        BOOL ok = ReadFile(r->handle, buf.data(), static_cast<DWORD>(buf.size()), nullptr, &ov);
        if (!ok && GetLastError() != ERROR_IO_PENDING) break;
        if (!ok) {
            for (;;) {
                if (WaitForSingleObject(ov.hEvent, 250) == WAIT_OBJECT_0) break;
                if (r->stop) {
                    CancelIoEx(r->handle, &ov);
                    WaitForSingleObject(ov.hEvent, 1000);
                    running = false;
                    break;
                }
            }
            if (!running) break;
        }
        if (!GetOverlappedResult(r->handle, &ov, &got, FALSE)) break;
        if (got == 0) continue;
        ds::PadState s = ds::ParseReport(buf.data(), got, r->bluetooth);
        if (!s.valid) continue;
        if (r->reports++ == 0) {
            const wchar_t* mode = s.link == ds::Link::Usb             ? L"cable"
                                  : s.link == ds::Link::BluetoothFull ? L"Bluetooth completo"
                                                                      : L"Bluetooth simple";
            Log(std::wstring(L"Primer mensaje del mando: ") + mode + L", " + Num(got) + L" bytes");
        }
        r->buttons = ToMask(s);
        if (s.battery >= 0) {
            r->battery = s.battery;
            r->charge = s.full ? 2 : (s.charging ? 1 : 0);
        }
        auto listener = g_listener.load();
        if (listener) listener(s);
    }
    DWORD err = GetLastError();
    if (ov.hEvent) CloseHandle(ov.hEvent);
    r->buttons = 0;
    r->alive = false;
    if (!r->stop) Log(L"El mando dejo de enviar datos (error " + Num(err) + L")");
}

void StopReader(Reader* r) {
    r->stop = true;
    if (r->handle != INVALID_HANDLE_VALUE) CancelIoEx(r->handle, nullptr);
    if (r->thread.joinable()) r->thread.join();
    if (r->handle != INVALID_HANDLE_VALUE) {
        CloseHandle(r->handle);
        r->handle = INVALID_HANDLE_VALUE;
    }
    std::lock_guard<std::mutex> lock(g_writeMutex);
    if (r->writeHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(r->writeHandle);
        r->writeHandle = INVALID_HANDLE_VALUE;
    }
}

// ---------------------------------------------------------------- XInput
struct XInputStateEx {
    DWORD packet;
    WORD buttons;
    BYTE leftTrigger;
    BYTE rightTrigger;
    SHORT lx, ly, rx, ry;
    DWORD reserved;
};
typedef DWORD(WINAPI* XInputGetStateFn)(DWORD, XInputStateEx*);

XInputGetStateFn g_xget = nullptr;
bool g_xConnected[4] = {};
ULONGLONG g_xNextCheck[4] = {};

void LoadXInput() {
    const wchar_t* dlls[] = {L"xinput1_4.dll", L"xinput1_3.dll"};
    for (const wchar_t* name : dlls) {
        HMODULE m = LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m) continue;
        auto ex = reinterpret_cast<XInputGetStateFn>(reinterpret_cast<void*>(
            GetProcAddress(m, reinterpret_cast<LPCSTR>(static_cast<ULONG_PTR>(100)))));
        if (ex) {
            g_xget = ex;
            return;
        }
        auto normal = reinterpret_cast<XInputGetStateFn>(
            reinterpret_cast<void*>(GetProcAddress(m, "XInputGetState")));
        if (normal && !g_xget) g_xget = normal;
    }
}

uint32_t PollXInput() {
    if (!g_xget) return 0;
    uint32_t mask = 0;
    ULONGLONG now = GetTickCount64();
    int ignore = g_ignoreSlot;
    for (int i = 0; i < 4; ++i) {
        if (i == ignore) continue;  // nuestro propio mando virtual
        if (!g_xConnected[i] && now < g_xNextCheck[i]) continue;
        XInputStateEx st = {};
        if (g_xget(static_cast<DWORD>(i), &st) == ERROR_SUCCESS) {
            if (!g_xConnected[i]) Log(L"Mando Xbox virtual conectado en ranura " + Num(i + 1));
            g_xConnected[i] = true;
            WORD b = st.buttons;
            if (b & 0x0400) mask |= PS;  // Guide
            if (b & 0x1000) mask |= Cross;
            if (b & 0x2000) mask |= Circle;
            if (b & 0x4000) mask |= Square;
            if (b & 0x8000) mask |= Triangle;
            if (b & 0x0001) mask |= Up;
            if (b & 0x0002) mask |= Down;
            if (b & 0x0004) mask |= Left;
            if (b & 0x0008) mask |= Right;
            if (b & 0x0100) mask |= L1;
            if (b & 0x0200) mask |= R1;
        } else {
            if (g_xConnected[i]) Log(L"Mando Xbox virtual desconectado de ranura " + Num(i + 1));
            g_xConnected[i] = false;
            g_xNextCheck[i] = now + 1000;
        }
    }
    return mask;
}

}  // namespace

void SetLogger(void (*log)(const std::wstring&)) { g_log = log; }
void SetPadListener(void (*listener)(const ds::PadState&)) { g_listener = listener; }

void Init() {
    LoadXInput();
    Log(g_xget ? L"XInput cargado" : L"XInput no disponible");
}

void Refresh() {
    for (auto it = g_readers.begin(); it != g_readers.end();) {
        if (!it->second->alive) {
            Log(L"Mando quitado de la lista");
            StopReader(it->second.get());
            std::lock_guard<std::mutex> lock(g_writeMutex);  // la vibración puede estar mirando la lista
            it = g_readers.erase(it);
        } else {
            ++it;
        }
    }

    std::map<std::wstring, std::wstring> ids;
    for (const auto& f : FindDualSense()) {
        ids[f.path] = f.instanceId;
        if (g_readers.count(f.path)) continue;
        const std::wstring& path = f.path;
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            DWORD err = GetLastError();
            if (!g_failed.count(path) || g_failed[path] != err)
                Log(std::wstring(L"Mando visto pero no se puede abrir (") +
                    (IsBluetoothPath(path) ? L"Bluetooth" : L"cable") + L", error " + Num(err) + L")");
            g_failed[path] = err;
            continue;
        }
        g_failed.erase(path);
        size_t inputLen = 0, outputLen = 0, featureLen = 0;
        PHIDP_PREPARSED_DATA pp = nullptr;
        if (HidD_GetPreparsedData(h, &pp)) {
            HIDP_CAPS caps;
            if (HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS) {
                inputLen = caps.InputReportByteLength;
                outputLen = caps.OutputReportByteLength;
                featureLen = caps.FeatureReportByteLength;
            }
            HidD_FreePreparsedData(pp);
        }
        auto r = std::make_unique<Reader>();
        r->path = path;
        r->instanceId = f.instanceId;
        r->handle = h;
        r->inputLen = inputLen;
        r->outputLen = outputLen;
        r->featureLen = featureLen;
        r->bluetooth = IsBluetoothPath(path) || inputLen > 64;
        r->writeHandle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                                     nullptr);
        if (r->writeHandle == INVALID_HANDLE_VALUE)
            Log(L"Aviso: no se puede escribir al mando (sin vibracion), error " + Num(GetLastError()));
        Reader* raw = r.get();
        if (g_fullMode) RequestFullMode(raw);
        raw->thread = std::thread(ReaderLoop, raw);
        {
            std::lock_guard<std::mutex> lock(g_writeMutex);
            g_readers[path] = std::move(r);
        }
        Log(std::wstring(L"Mando abierto: ") + (raw->bluetooth ? L"Bluetooth" : L"cable") +
            L", report de " + Num(static_cast<unsigned long>(inputLen)) + L" bytes, salida " +
            Num(static_cast<unsigned long>(outputLen)) + L" bytes");
    }
    g_instanceIds = ids;
}

static void StopAll() {
    for (auto& kv : g_readers) StopReader(kv.second.get());
    std::lock_guard<std::mutex> lock(g_writeMutex);
    g_readers.clear();
}

void Reopen() {
    StopAll();
    g_failed.clear();
    for (int i = 0; i < 4; ++i) g_xNextCheck[i] = 0;
    Refresh();
}

uint32_t Poll() {
    uint32_t mask = PollXInput();
    for (auto& kv : g_readers)
        if (kv.second->alive) mask |= kv.second->buttons.load();
    return mask;
}

bool DualSenseConnected() {
    for (auto& kv : g_readers)
        if (kv.second->alive) return true;
    return false;
}

bool AnyConnected() {
    for (auto& kv : g_readers)
        if (kv.second->alive) return true;
    for (int i = 0; i < 4; ++i)
        if (g_xConnected[i] && i != g_ignoreSlot) return true;
    return false;
}

bool Battery(int& percent, bool& charging, bool& full) {
    for (auto& kv : g_readers) {
        Reader* r = kv.second.get();
        if (!r->alive) continue;
        int b = r->battery;
        if (b < 0) continue;
        percent = b;
        charging = r->charge == 1;
        full = r->charge == 2;
        return true;
    }
    return false;
}

std::wstring StatusText() {
    bool cable = false, bt = false, virt = false;
    for (auto& kv : g_readers) {
        if (!kv.second->alive) continue;
        if (kv.second->bluetooth) bt = true;
        else cable = true;
    }
    for (int i = 0; i < 4; ++i) virt = virt || (g_xConnected[i] && i != g_ignoreSlot);
    if (bt && cable) return T(lang::S_PAD_BOTH);
    if (bt) return T(lang::S_PAD_BT);
    if (cable) return T(lang::S_PAD_CABLE);
    if (virt) return T(lang::S_PAD_VIRTUAL);
    return T(lang::S_PAD_NONE);
}

void Shutdown() {
    g_listener = nullptr;
    StopAll();
}

std::vector<std::wstring> DualSenseInstanceIds() {
    std::vector<std::wstring> out;
    for (const auto& kv : g_instanceIds)
        if (!kv.second.empty()) out.push_back(kv.second);
    return out;
}

void SetFullMode(bool on) {
    g_fullMode = on;
    if (!on) return;
    for (auto& kv : g_readers)
        if (kv.second->alive) RequestFullMode(kv.second.get());
}

void SetRumble(uint8_t large, uint8_t small) {
    std::lock_guard<std::mutex> lock(g_writeMutex);
    for (auto& kv : g_readers) {
        Reader* r = kv.second.get();
        if (!r->alive || r->writeHandle == INVALID_HANDLE_VALUE) continue;
        size_t size = r->bluetooth ? ds::kBtOutputSize : ds::kUsbOutputSize;
        if (r->outputLen > size) size = r->outputLen;
        std::vector<uint8_t> buf(size, 0);
        size_t n = ds::BuildRumbleReport(buf.data(), buf.size(), r->bluetooth, g_outputSeq, large, small);
        g_outputSeq = static_cast<uint8_t>((g_outputSeq + 1) & 0x0F);
        if (n == 0) continue;
        DWORD written = 0;
        if (!WriteFile(r->writeHandle, buf.data(), static_cast<DWORD>(r->outputLen ? r->outputLen : n),
                       &written, nullptr)) {
            static int fails = 0;
            if (fails++ < 3) Log(L"Aviso: el mando no acepto la vibracion, error " + Num(GetLastError()));
        }
    }
}

void IgnoreXInputSlot(int slot) { g_ignoreSlot = slot; }

}  // namespace input
