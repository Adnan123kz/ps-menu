#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <audiopolicy.h>
#include <propidl.h>
#include <propsys.h>

#include <algorithm>
#include <cwctype>
#include <map>
#include <string>
#include <vector>

#include "lang.h"
#include "audio.h"

namespace audio {
namespace {

// Identificadores COM (definidos aquí para no depender de librerías extra).
const CLSID kMMDeviceEnumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
const IID kIMMDeviceEnumerator = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
const IID kIAudioEndpointVolume = {0x5CDF2C82, 0x841E, 0x4546, {0x97, 0x22, 0x0C, 0xF7, 0x40, 0x78, 0x22, 0x9A}};
const IID kIAudioSessionManager2 = {0x77AA99A0, 0x1BD6, 0x484F, {0x8B, 0xC7, 0x2C, 0x65, 0x4C, 0x9A, 0x9B, 0x6F}};
const IID kIAudioSessionControl2 = {0xBFB7FF88, 0x7239, 0x4FC9, {0x8F, 0xA2, 0x07, 0xC9, 0x50, 0xBE, 0x9C, 0x6D}};
const IID kISimpleAudioVolume = {0x87CE5498, 0x68D6, 0x44E5, {0x92, 0x15, 0x6D, 0xA4, 0x7E, 0xF8, 0x83, 0xD8}};
const PROPERTYKEY kFriendlyName = {{0xA45C254E, 0xDF1C, 0x4EFD, {0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0}}, 14};

// Interfaz no documentada (la usan muchos programas, como SoundSwitch) para
// cambiar el dispositivo predeterminado.
const CLSID kPolicyConfigClient = {0x870AF99C, 0x171D, 0x4F9E, {0xAF, 0x0D, 0xE6, 0x3D, 0xF4, 0x0C, 0x2B, 0xC9}};
const IID kIPolicyConfig = {0xF8679F50, 0x850A, 0x41CF, {0x9C, 0x72, 0x43, 0x0F, 0x29, 0x02, 0x90, 0xC8}};
const IID kIPolicyConfigVista = {0x568B9108, 0x44BF, 0x40B4, {0x90, 0x06, 0x86, 0xAF, 0xE5, 0xB5, 0xA6, 0x20}};

struct IPolicyConfig : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, void*, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR, ERole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};

// Versión antigua (sin ResetDeviceFormat).
struct IPolicyConfigVista : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, void*, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR, ERole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};

// Puntero COM mínimo que libera solo.
template <class T>
struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { Reset(); }
    void Reset() {
        if (p) p->Release();
        p = nullptr;
    }
    T** Out() {
        Reset();
        return &p;
    }
    void** OutVoid() { return reinterpret_cast<void**>(Out()); }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

bool Enumerator(Com<IMMDeviceEnumerator>& e) {
    return SUCCEEDED(CoCreateInstance(kMMDeviceEnumerator, nullptr, CLSCTX_ALL, kIMMDeviceEnumerator,
                                      e.OutVoid()));
}

bool DefaultDevice(EDataFlow flow, Com<IMMDevice>& dev) {
    Com<IMMDeviceEnumerator> e;
    if (!Enumerator(e)) return false;
    return SUCCEEDED(e->GetDefaultAudioEndpoint(flow, eConsole, dev.Out()));
}

bool EndpointVolume(EDataFlow flow, Com<IAudioEndpointVolume>& vol) {
    Com<IMMDevice> dev;
    if (!DefaultDevice(flow, dev)) return false;
    return SUCCEEDED(dev->Activate(kIAudioEndpointVolume, CLSCTX_ALL, nullptr, vol.OutVoid()));
}

std::wstring DeviceName(IMMDevice* dev) {
    Com<IPropertyStore> store;
    if (FAILED(dev->OpenPropertyStore(STGM_READ, store.Out()))) return L"?";
    PROPVARIANT pv;
    PropVariantInit(&pv);
    std::wstring name = L"?";
    if (SUCCEEDED(store->GetValue(kFriendlyName, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal)
        name = pv.pwszVal;
    PropVariantClear(&pv);
    return name;
}

std::wstring DeviceId(IMMDevice* dev) {
    LPWSTR id = nullptr;
    std::wstring s;
    if (SUCCEEDED(dev->GetId(&id)) && id) {
        s = id;
        CoTaskMemFree(id);
    }
    return s;
}

std::vector<Device> List(EDataFlow flow) {
    std::vector<Device> out;
    Com<IMMDeviceEnumerator> e;
    if (!Enumerator(e)) return out;
    std::wstring defId;
    {
        Com<IMMDevice> def;
        if (SUCCEEDED(e->GetDefaultAudioEndpoint(flow, eConsole, def.Out()))) defId = DeviceId(def.p);
    }
    Com<IMMDeviceCollection> coll;
    if (FAILED(e->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, coll.Out()))) return out;
    UINT count = 0;
    coll->GetCount(&count);
    for (UINT i = 0; i < count; ++i) {
        Com<IMMDevice> dev;
        if (FAILED(coll->Item(i, dev.Out()))) continue;
        Device d;
        d.id = DeviceId(dev.p);
        d.name = DeviceName(dev.p);
        d.isDefault = (d.id == defId);
        out.push_back(d);
    }
    return out;
}

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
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

std::wstring FileName(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

// Recorre las sesiones de sonido de la salida principal.
template <class F>
void ForEachSession(F fn) {
    Com<IMMDevice> dev;
    if (!DefaultDevice(eRender, dev)) return;
    Com<IAudioSessionManager2> mgr;
    if (FAILED(dev->Activate(kIAudioSessionManager2, CLSCTX_ALL, nullptr, mgr.OutVoid()))) return;
    Com<IAudioSessionEnumerator> sessions;
    if (FAILED(mgr->GetSessionEnumerator(sessions.Out()))) return;
    int count = 0;
    sessions->GetCount(&count);
    for (int i = 0; i < count; ++i) {
        Com<IAudioSessionControl> ctl;
        if (FAILED(sessions->GetSession(i, ctl.Out()))) continue;
        AudioSessionState state;
        if (SUCCEEDED(ctl->GetState(&state)) && state == AudioSessionStateExpired) continue;
        Com<IAudioSessionControl2> ctl2;
        if (FAILED(ctl->QueryInterface(kIAudioSessionControl2, ctl2.OutVoid()))) continue;
        Com<ISimpleAudioVolume> vol;
        if (FAILED(ctl->QueryInterface(kISimpleAudioVolume, vol.OutVoid()))) continue;

        std::wstring key, path;
        if (ctl2->IsSystemSoundsSession() == S_OK) {
            key = L"system";
        } else {
            DWORD pid = 0;
            ctl2->GetProcessId(&pid);
            if (pid == 0) continue;
            path = ProcessPath(pid);
            key = Lower(FileName(path));
            if (key.empty()) key = L"pid" + std::to_wstring(pid);
        }
        fn(key, path, vol.p);
    }
}

}  // namespace

std::wstring FriendlyExeName(const std::wstring& path) {
    std::wstring fallback = FileName(path);
    size_t dot = fallback.find_last_of(L'.');
    if (dot != std::wstring::npos) fallback = fallback.substr(0, dot);
    if (!fallback.empty()) fallback[0] = static_cast<wchar_t>(towupper(fallback[0]));
    if (path.empty()) return fallback;

    DWORD dummy = 0;
    DWORD size = GetFileVersionInfoSizeW(path.c_str(), &dummy);
    if (size == 0) return fallback;
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return fallback;
    struct LangCp {
        WORD lang;
        WORD cp;
    }* trans = nullptr;
    UINT len = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<LPVOID*>(&trans),
                        &len) ||
        len < sizeof(LangCp))
        return fallback;
    wchar_t query[64];
    swprintf(query, 64, L"\\StringFileInfo\\%04x%04x\\FileDescription", trans[0].lang, trans[0].cp);
    wchar_t* desc = nullptr;
    if (VerQueryValueW(data.data(), query, reinterpret_cast<LPVOID*>(&desc), &len) && desc &&
        len > 1) {
        std::wstring d = desc;
        while (!d.empty() && iswspace(d.back())) d.pop_back();
        if (!d.empty() && d.size() < 48) return d;
    }
    return fallback;
}

bool GetMaster(float& volume, bool& muted) {
    Com<IAudioEndpointVolume> v;
    if (!EndpointVolume(eRender, v)) return false;
    BOOL m = FALSE;
    if (FAILED(v->GetMasterVolumeLevelScalar(&volume)) || FAILED(v->GetMute(&m))) return false;
    muted = m != FALSE;
    return true;
}

void SetMasterVolume(float volume) {
    Com<IAudioEndpointVolume> v;
    if (!EndpointVolume(eRender, v)) return;
    volume = std::max(0.0f, std::min(1.0f, volume));
    v->SetMasterVolumeLevelScalar(volume, nullptr);
    if (volume > 0) v->SetMute(FALSE, nullptr);
}

void ToggleMasterMute() {
    Com<IAudioEndpointVolume> v;
    if (!EndpointVolume(eRender, v)) return;
    BOOL m = FALSE;
    v->GetMute(&m);
    v->SetMute(!m, nullptr);
}

bool GetMic(float& volume, bool& muted) {
    Com<IAudioEndpointVolume> v;
    if (!EndpointVolume(eCapture, v)) return false;
    BOOL m = FALSE;
    if (FAILED(v->GetMasterVolumeLevelScalar(&volume)) || FAILED(v->GetMute(&m))) return false;
    muted = m != FALSE;
    return true;
}

void SetMicVolume(float volume) {
    Com<IAudioEndpointVolume> v;
    if (!EndpointVolume(eCapture, v)) return;
    volume = std::max(0.0f, std::min(1.0f, volume));
    v->SetMasterVolumeLevelScalar(volume, nullptr);
}

void ToggleMicMute() {
    Com<IAudioEndpointVolume> v;
    if (!EndpointVolume(eCapture, v)) return;
    BOOL m = FALSE;
    v->GetMute(&m);
    v->SetMute(!m, nullptr);
}

std::vector<Device> ListOutputs() { return List(eRender); }
std::vector<Device> ListInputs() { return List(eCapture); }

bool SetDefaultDevice(const std::wstring& id) {
    const ERole roles[] = {eConsole, eMultimedia, eCommunications};
    Com<IPolicyConfig> pc;
    if (SUCCEEDED(CoCreateInstance(kPolicyConfigClient, nullptr, CLSCTX_ALL, kIPolicyConfig,
                                   pc.OutVoid()))) {
        bool ok = true;
        for (ERole r : roles) ok = SUCCEEDED(pc->SetDefaultEndpoint(id.c_str(), r)) && ok;
        return ok;
    }
    Com<IPolicyConfigVista> pv;
    if (SUCCEEDED(CoCreateInstance(kPolicyConfigClient, nullptr, CLSCTX_ALL, kIPolicyConfigVista,
                                   pv.OutVoid()))) {
        bool ok = true;
        for (ERole r : roles) ok = SUCCEEDED(pv->SetDefaultEndpoint(id.c_str(), r)) && ok;
        return ok;
    }
    return false;
}

std::vector<AppVolume> ListApps() {
    std::map<std::wstring, AppVolume> byKey;
    std::vector<std::wstring> order;
    ForEachSession([&](const std::wstring& key, const std::wstring& path, ISimpleAudioVolume* vol) {
        if (byKey.count(key)) return;  // la primera sesión de cada app manda
        AppVolume a;
        a.key = key;
        a.name = (key == L"system") ? T(lang::S_SYSTEM_SOUNDS) : FriendlyExeName(path);
        float v = 1.0f;
        BOOL m = FALSE;
        vol->GetMasterVolume(&v);
        vol->GetMute(&m);
        a.volume = v;
        a.muted = m != FALSE;
        byKey[key] = a;
        order.push_back(key);
    });
    std::vector<AppVolume> out;
    for (const auto& k : order)
        if (k != L"system") out.push_back(byKey[k]);
    std::sort(out.begin(), out.end(), [](const AppVolume& a, const AppVolume& b) {
        return Lower(a.name) < Lower(b.name);
    });
    if (byKey.count(L"system")) out.push_back(byKey[L"system"]);
    return out;
}

void SetAppVolume(const std::wstring& key, float volume) {
    volume = std::max(0.0f, std::min(1.0f, volume));
    ForEachSession([&](const std::wstring& k, const std::wstring&, ISimpleAudioVolume* vol) {
        if (k != key) return;
        vol->SetMasterVolume(volume, nullptr);
        if (volume > 0) vol->SetMute(FALSE, nullptr);
    });
}

void ToggleAppMute(const std::wstring& key) {
    bool decided = false, target = false;
    ForEachSession([&](const std::wstring& k, const std::wstring&, ISimpleAudioVolume* vol) {
        if (k != key) return;
        if (!decided) {
            BOOL m = FALSE;
            vol->GetMute(&m);
            target = !m;
            decided = true;
        }
        vol->SetMute(target ? TRUE : FALSE, nullptr);
    });
}

}  // namespace audio
