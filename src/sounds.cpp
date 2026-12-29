// Reproducción de los sonidos del menú con XAudio2 (Windows 10/11 lo traen).
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <xaudio2.h>

#include <string>
#include <vector>

#include "custom.h"
#include "sounds.h"

namespace snd {
namespace synth {
std::vector<short> Make(Sound s);
}

namespace {

const GUID kClsidEnumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
const GUID kIidEnumerator = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};

void (*g_log)(const std::wstring&) = nullptr;
void Log(const std::wstring& s) {
    if (g_log) g_log(s);
}

std::vector<short> g_pcm[kCount];     // los de PS Menu (estéreo 48 kHz)
std::vector<short> g_custom[kCount];  // los del usuario (vacío = no hay)
std::wstring g_customPath[kCount];
ULONGLONG g_customTime[kCount] = {};
unsigned g_have = 0;  // qué archivos tuyos existen (aunque alguno no se pueda leer)
PressGate g_gate;
const wchar_t* kNames[kCount] = {L"mover", L"elegir", L"abrir", L"cerrar", L"interruptor", L"tope", L"lado", L"seccion", L"error", L"mensaje", L"menu", L"mover_lado"};
const wchar_t* kExts[] = {L".wav", L".mp3", L".m4a", L".wma", L".flac", L".aac"};

typedef HRESULT(WINAPI* XAudio2CreateFn)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
HMODULE g_dll = nullptr;
XAudio2CreateFn g_create = nullptr;
bool g_loadTried = false;

IXAudio2* g_xa = nullptr;
IXAudio2MasteringVoice* g_master = nullptr;
// Una voz por sonido: repetirlo corta el anterior (con 5 ms de bajada), nunca se amontona.
struct Voice {
    IXAudio2SourceVoice* v = nullptr;
    std::vector<short> buffer[2];  // se alternan: XAudio2 aún puede estar leyendo el anterior
    int current = 0;
    UINT64 base = 0;  // muestras ya tocadas antes del buffer actual
};
Voice g_voices[kCount];
float g_volume = 0.6f;
bool g_running = false;
std::wstring g_deviceId;
volatile LONG g_broken = 0;  // el motor dio un error grave o la salida cambió
bool g_loggedFail = false;

struct EngineCallback : public IXAudio2EngineCallback {
    void STDMETHODCALLTYPE OnProcessingPassStart() override {}
    void STDMETHODCALLTYPE OnProcessingPassEnd() override {}
    void STDMETHODCALLTYPE OnCriticalError(HRESULT) override { InterlockedExchange(&g_broken, 1); }
};
EngineCallback g_callback;

std::wstring DefaultOutputId() {
    std::wstring id;
    IMMDeviceEnumerator* en = nullptr;
    if (FAILED(CoCreateInstance(kClsidEnumerator, nullptr, CLSCTX_ALL, kIidEnumerator,
                                reinterpret_cast<void**>(&en))) ||
        !en)
        return id;
    IMMDevice* dev = nullptr;
    if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && dev) {
        LPWSTR s = nullptr;
        if (SUCCEEDED(dev->GetId(&s)) && s) {
            id = s;
            CoTaskMemFree(s);
        }
        dev->Release();
    }
    en->Release();
    return id;
}

void DestroyEngine() {
    for (auto& v : g_voices) {
        if (v.v) v.v->DestroyVoice();
        v.v = nullptr;
    }
    if (g_master) g_master->DestroyVoice();
    g_master = nullptr;
    if (g_xa) {
        g_xa->UnregisterForCallbacks(&g_callback);
        g_xa->StopEngine();
        g_xa->Release();
    }
    g_xa = nullptr;
    g_running = false;
}

bool CreateEngine() {
    if (!g_loadTried) {
        g_loadTried = true;
        g_dll = LoadLibraryExW(L"xaudio2_9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!g_dll) g_dll = LoadLibraryExW(L"xaudio2_8.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (g_dll)
            g_create = reinterpret_cast<XAudio2CreateFn>(
                reinterpret_cast<void*>(GetProcAddress(g_dll, "XAudio2Create")));
        Log(g_create ? L"Sonidos: XAudio2 cargado" : L"Sonidos: no hay XAudio2, el menú irá sin sonido");
    }
    if (!g_create) return false;

    HRESULT hr = g_create(&g_xa, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr) || !g_xa) {
        g_xa = nullptr;
        if (!g_loggedFail) Log(L"Sonidos: no se pudo crear el motor de audio");
        g_loggedFail = true;
        return false;
    }
    g_xa->RegisterForCallbacks(&g_callback);
    hr = g_xa->CreateMasteringVoice(&g_master, XAUDIO2_DEFAULT_CHANNELS, XAUDIO2_DEFAULT_SAMPLERATE, 0,
                                    nullptr, nullptr, AudioCategory_GameEffects);
    if (FAILED(hr) || !g_master) {
        g_master = nullptr;
        if (!g_loggedFail) Log(L"Sonidos: no hay salida de audio disponible");
        g_loggedFail = true;
        DestroyEngine();
        return false;
    }
    WAVEFORMATEX fmt = {};
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = 2;
    fmt.nSamplesPerSec = static_cast<DWORD>(SampleRate());
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = 4;
    fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * 4;
    for (auto& v : g_voices) {
        if (FAILED(g_xa->CreateSourceVoice(&v.v, &fmt, 0, XAUDIO2_DEFAULT_FREQ_RATIO, nullptr, nullptr,
                                           nullptr)))
            v.v = nullptr;
    }
    g_deviceId = DefaultOutputId();
    InterlockedExchange(&g_broken, 0);
    g_running = true;  // el motor arranca encendido
    g_loggedFail = false;
    return true;
}

}  // namespace

void SetLogger(void (*log)(const std::wstring&)) { g_log = log; }

void Init() {
    for (int i = 0; i < kCount; ++i) {
        std::vector<short> mono = synth::Make(static_cast<Sound>(i));
        g_pcm[i].resize(mono.size() * 2);
        for (size_t k = 0; k < mono.size(); ++k) g_pcm[i][2 * k] = g_pcm[i][2 * k + 1] = mono[k];
    }
}

const wchar_t* FileName(Sound s) { return s >= 0 && s < kCount ? kNames[s] : L""; }

std::wstring ReloadCustom(const std::wstring& folder, const std::wstring& second) {
    std::wstring report;
    bool stopped = false;
    for (int i = 0; i < kCount; ++i) {
        std::wstring found;
        ULONGLONG stamp = 0;
        for (const std::wstring* dir : {&folder, &second}) {  // la primera manda
            if (dir->empty()) continue;
            for (const wchar_t* ext : kExts) {
                std::wstring path = *dir + L"\\" + kNames[i] + ext;
                WIN32_FILE_ATTRIBUTE_DATA fa;
                if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa) &&
                    !(fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                    found = path;
                    stamp = (static_cast<ULONGLONG>(fa.ftLastWriteTime.dwHighDateTime) << 32) |
                            fa.ftLastWriteTime.dwLowDateTime;
                    break;
                }
            }
            if (!found.empty()) break;
        }
        if (found.empty()) g_have &= ~(1u << i);
        else g_have |= 1u << i;
        if (found == g_customPath[i] && stamp == g_customTime[i]) continue;  // sin cambios
        // Antes de cambiar un sonido hay que parar el audio (podría estar sonando).
        if (!stopped) {
            Sleep();
            stopped = true;
        }
        g_customPath[i] = found;
        g_customTime[i] = stamp;
        g_custom[i].clear();
        if (found.empty()) {
            report += std::wstring(L" ") + kNames[i] + L": sin archivo tuyo;";
            continue;
        }
        std::wstring why;
        if (custom::DecodeAudio(found, g_custom[i], why)) {
            report += std::wstring(L" ") + kNames[i] + L": tuyo (" +
                      std::to_wstring(g_custom[i].size() / 2 * 1000 / SampleRate()) + L" ms);";
        } else {
            g_custom[i].clear();
            report += std::wstring(L" ") + kNames[i] + L": NO se pudo leer (" + why + L");";
        }
    }
    if (!report.empty()) {
        if (!g_have) {
            report += L" No hay sonidos tuyos: suenan los de PS Menu.";
        } else {
            report += L" Sustitutos (ninguno de PS Menu):";
            for (int i = 0; i < kCount; ++i) {
                const int r = Resolve(static_cast<Sound>(i), g_have);
                if (r == i || i == SwapFile) continue;  // "mover_lado" solo es un archivo
                report += std::wstring(L" ") + kNames[i] + (r < 0 ? L" en silencio;" : L" usa " + std::wstring(kNames[r]) + L";");
            }
        }
    }
    return report;
}

int SampleRate() { return 48000; }

const std::vector<short>& Samples(Sound s) { return g_pcm[s]; }

void SetVolume(float v) {
    g_volume = v < 0 ? 0 : (v > 1 ? 1 : v);
    if (g_volume <= 0) Sleep();
}

float Volume() { return g_volume; }

void Wake() {
    if (g_volume <= 0) return;
    bool broken = InterlockedCompareExchange(&g_broken, 0, 0) != 0;
    if (g_xa && !g_running && !broken) {
        // Al volver a encender, comprobar que la salida de Windows sigue siendo la misma.
        if (DefaultOutputId() != g_deviceId) broken = true;
    }
    if (broken) DestroyEngine();
    if (!g_xa) {
        CreateEngine();
        return;
    }
    if (!g_running && SUCCEEDED(g_xa->StartEngine())) g_running = true;
}

void Sleep() {
    if (!g_xa || !g_running) return;
    for (auto& v : g_voices)
        if (v.v) {
            v.v->Stop(0);
            v.v->FlushSourceBuffers();
        }
    g_xa->StopEngine();
    g_running = false;
}

void DeviceChanged() { InterlockedExchange(&g_broken, 1); }

namespace {

// Las muestras para un aviso y la voz (la del sonido que de verdad se toca).
const std::vector<short>* Data(Sound s, int& voice) {
    const int r = Resolve(s, g_have);
    if (r == kSilent) return nullptr;
    voice = r == kSynth ? static_cast<int>(s) : r;
    const std::vector<short>& d = r == kSynth ? g_pcm[s] : g_custom[r];
    return d.empty() ? nullptr : &d;
}

// Pone "fresh" en la voz, bajando en 5 ms lo que tuviera a medias.
void Start(Voice& voice, const std::vector<short>& fresh) {
    if (!voice.v) return;
    voice.v->Stop(0);
    XAUDIO2_VOICE_STATE st = {};
    voice.v->GetState(&st);
    std::vector<short> next = fresh;
    if (st.BuffersQueued > 0 && st.SamplesPlayed >= voice.base)
        next = Restart(voice.buffer[voice.current], static_cast<size_t>(st.SamplesPlayed - voice.base), fresh);
    voice.v->FlushSourceBuffers();
    if (next.empty()) return;
    voice.current ^= 1;
    std::vector<short>& data = voice.buffer[voice.current];
    data = std::move(next);
    XAUDIO2_BUFFER b = {};
    b.Flags = XAUDIO2_END_OF_STREAM;
    b.AudioBytes = static_cast<UINT32>(data.size() * sizeof(short));
    b.pAudioData = reinterpret_cast<const BYTE*>(data.data());
    voice.v->GetState(&st);
    voice.base = st.SamplesPlayed;
    if (FAILED(voice.v->SubmitSourceBuffer(&b, nullptr))) return;
    voice.v->SetVolume(g_volume, XAUDIO2_COMMIT_NOW);
    voice.v->Start(0, XAUDIO2_COMMIT_NOW);
}

}  // namespace

int DurationMs(Sound s) {
    int voice = 0;
    const std::vector<short>* d = s >= 0 && s < kCount ? Data(s, voice) : nullptr;
    return d ? static_cast<int>(d->size() / 2 * 1000 / SampleRate()) : 0;
}

void BeginPress() { g_gate.Begin(); }
void EndPress() { g_gate.End(); }

void Play(Sound s) {
    if (g_volume <= 0 || s < 0 || s >= kCount) return;
    int voice = 0;
    const std::vector<short>* data = Data(s, voice);
    if (!data || !g_gate.Allow(s)) return;
    Wake();
    if (!g_xa || !g_running) return;
    if (s != Message) {  // el de pasar de menú es largo: lo siguiente que hagas lo corta
        int menu = 0;
        if (Data(Menu, menu) && menu != voice && g_voices[menu].v) {
            XAUDIO2_VOICE_STATE st = {};
            g_voices[menu].v->GetState(&st);
            if (st.BuffersQueued > 0) Start(g_voices[menu], std::vector<short>());
        }
    }
    if (s == Error)  // un error sustituye a lo que sonara al pulsar
        for (int i = 0; i < kCount; ++i) {
            XAUDIO2_VOICE_STATE st = {};
            if (i == voice || i == Message || !g_voices[i].v) continue;
            g_voices[i].v->GetState(&st);
            if (st.BuffersQueued > 0) Start(g_voices[i], std::vector<short>());
        }
    Start(g_voices[voice], *data);
}

void Shutdown() {
    DestroyEngine();
    if (g_dll) FreeLibrary(g_dll);
    g_dll = nullptr;
    g_create = nullptr;
}

}  // namespace snd
