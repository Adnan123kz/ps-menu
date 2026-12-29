// Capturas con lo que ya trae Windows (Xbox Game Bar) o con NVIDIA: las
// decisiones, los textos y cómo se comprueba que el archivo ha salido. Sin nada
// de Windows, para probarlo en Linux.
#pragma once
#include "lang.h"
#include <cstdint>
#include <cwctype>
#include <string>
#include <vector>

namespace capc {

enum class Tool { Windows = 0, Nvidia = 1 };
// Record = empezar a grabar; Stop = parar; Bar = abrir la barra; Replay =
// encender o apagar la repetición de NVIDIA.
enum class Action { Shot, Save, Record, Stop, Bar, Replay };

// ---------------------------------------------------------------- atajos
// Códigos de tecla de Windows (se comprueban en capture.cpp).
constexpr int kShift = 0x10, kAlt = 0x12, kSnapshot = 0x2C, kWin = 0x5B, kF1 = 0x70, kF9 = 0x78, kF10 = 0x79;

// Teclas en el orden en que se pulsan (primero las de acompañar). Vacío = no hay.
inline std::vector<int> Keys(Tool tool, Action a) {
    if (tool == Tool::Nvidia) {
        switch (a) {
            case Action::Shot: return {kAlt, kF1};
            case Action::Save: return {kAlt, kF10};
            case Action::Record:
            case Action::Stop: return {kAlt, kF9};
            case Action::Replay: return {kAlt, kShift, kF10};
            case Action::Bar: return {kWin, 'G'};
        }
    }
    switch (a) {
        case Action::Shot: return {kWin, kAlt, kSnapshot};
        case Action::Save: return {kWin, kAlt, 'G'};
        case Action::Record:
        case Action::Stop: return {kWin, kAlt, 'R'};
        case Action::Bar: return {kWin, 'G'};
        case Action::Replay: return {};
    }
    return {};
}

// Cada pulsación y suelta, en orden, con la espera de después (ms). Se sueltan al
// revés: en los atajos de Windows, Win baja la primera y sube la última, así el
// juego nunca ve un Alt+G o un Alt+R sueltos (Alt+R es de las gráficas de NVIDIA).
struct Stroke {
    int vk;
    bool up;
    int wait;
};
inline std::vector<Stroke> Strokes(const std::vector<int>& keys) {
    std::vector<Stroke> v;
    for (size_t i = 0; i < keys.size(); ++i) v.push_back({keys[i], false, i + 1 < keys.size() ? 30 : 60});
    for (size_t i = keys.size(); i-- > 0;) v.push_back({keys[i], true, i ? 30 : 0});
    return v;
}

// ---------------------------------------------------------------- ajustes de Windows
// -1 = no se sabe (el valor no está).
struct Settings {
    int appCapture = -1;  // AppCaptureEnabled
    int background = -1;  // HistoricalCaptureEnabled
    int gameDvr = -1;     // GameDVR_Enabled
    int seconds = 0;      // duración de "lo que ha ocurrido"; 0 = no se sabe
    int bar = -1;         // Xbox Game Bar instalada
};

// HistoricalBufferLengthUnit: 0 = megabytes, 1 = segundos.
inline int BufferSeconds(int length, int unit) {
    if (unit == 0 || length <= 0 || length > 3600) return 0;
    return length;
}

// Windows guarda 30 s si no se ha cambiado.
inline std::wstring Span(int seconds) {
    if (seconds <= 0) seconds = 30;
    if (seconds >= 60 && seconds % 60 == 0) return std::to_wstring(seconds / 60) + L" min";
    return std::to_wstring(seconds) + L" s";
}
inline std::wstring SaveLabel(Tool tool, const Settings& s) {
    // De NVIDIA no se sabe cuánto guarda.
    if (tool == Tool::Nvidia) return T(lang::S_SAVE_REPLAY);
    return T(lang::S_SAVE_LAST_SPAN, {Span(s.seconds)});
}

// ---------------------------------------------------------------- ¿se puede?
enum class Block { None, NoBar, Off, NoApp };

// El escritorio y el Explorador de archivos no se pueden grabar con Game Bar.
inline bool IsApp(bool hasWindow, bool shellWindow, const std::wstring& exePath) {
    if (!hasWindow || shellWindow) return false;
    const size_t slash = exePath.find_last_of(L"\\/");
    std::wstring name = slash == std::wstring::npos ? exePath : exePath.substr(slash + 1);
    for (auto& c : name) c = static_cast<wchar_t>(towlower(c));
    return name != L"explorer.exe";
}

inline Block Check(Tool tool, Action a, const Settings& s, bool app) {
    if (tool == Tool::Nvidia || a == Action::Bar) return (a == Action::Bar && s.bar == 0) ? Block::NoBar : Block::None;
    if (s.bar == 0) return Block::NoBar;
    if (a == Action::Stop) return Block::None;  // lo que se está grabando se para siempre
    if (!app) return Block::NoApp;
    // "No se sabe" no es "apagado": se intenta.
    if (a == Action::Save && (s.background == 0 || s.appCapture == 0 || s.gameDvr == 0)) return Block::Off;
    return Block::None;
}

// ---------------------------------------------------------------- resultados
inline std::wstring Elapsed(int seconds) {
    if (seconds < 0) seconds = 0;
    auto two = [](int v) { return (v < 10 ? L"0" : L"") + std::to_wstring(v); };
    const int h = seconds / 3600, m = seconds / 60 % 60, s = seconds % 60;
    if (h) return std::to_wstring(h) + L":" + two(m) + L":" + two(s);
    return std::to_wstring(m) + L":" + two(s);
}

constexpr lang::K kElevated = lang::S_CAP_ELEVATED;
constexpr lang::K kNoApp = lang::S_CAP_NO_APP;
constexpr lang::K kBusy = lang::S_CAP_BUSY;
constexpr lang::K kNoFocus = lang::S_CAP_NO_FOCUS;
constexpr lang::K kNotSent = lang::S_CAP_NOT_SENT;
constexpr lang::K kStillRecording = lang::S_CAP_STILL_RECORDING;

// Qué decir cuando ha aparecido el archivo.
inline std::wstring Success(Tool tool, Action a, const Settings& s, int recordedSeconds) {
    switch (a) {
        case Action::Shot: return T(lang::S_CAP_SHOT_SAVED);
        case Action::Save:
            return tool == Tool::Nvidia ? T(lang::S_CAP_REPLAY_SAVED) : T(lang::S_CAP_LAST_SAVED, {Span(s.seconds)});
        case Action::Record:
        case Action::Stop:
            return recordedSeconds > 0 ? T(lang::S_CAP_REC_SAVED_TIME, {Elapsed(recordedSeconds)}) : T(lang::S_CAP_REC_SAVED);
        default: return L"";
    }
}
// Qué decir cuando en 15 segundos no ha salido nada.
inline std::wstring Failure(Tool tool, Action a, bool elevated) {
    if (elevated) return T(kElevated);
    if (tool == Tool::Nvidia)
        return T(a == Action::Record || a == Action::Stop ? lang::S_CAP_NV_RECORDED : lang::S_CAP_NV_SAVED);
    if (a == Action::Save) return T(lang::S_CAP_NOTHING_REPLAY);
    return T(lang::S_CAP_NOTHING);
}

// ---------------------------------------------------------------- archivos
// ¿Es el tipo de archivo que deja esta acción?
inline bool Matches(Action a, const std::wstring& path) {
    const size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    std::wstring ext = path.substr(dot);
    for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
    if (a == Action::Shot) return ext == L".png" || ext == L".jpg" || ext == L".jxr";
    return ext == L".mp4";
}

// El primer archivo del tipo pedido que no estaba antes. Devuelve -1 si no hay.
inline int FindNew(const std::vector<std::wstring>& before, const std::vector<std::wstring>& now, Action a) {
    for (size_t i = 0; i < now.size(); ++i) {
        if (!Matches(a, now[i])) continue;
        bool old = false;
        for (const auto& b : before)
            if (b == now[i]) {
                old = true;
                break;
            }
        if (!old) return static_cast<int>(i);
    }
    return -1;
}

// Sigue un archivo en el tiempo. "locked" = alguien lo tiene abierto escribiendo.
class Growth {
public:
    void Reset() { *this = Growth(); }
    void Feed(int64_t ms, uint64_t size, bool locked) {
        if (first_) {
            first_ = false;
            changedAt_ = ms;
        } else if (size != size_) {
            if (size > size_) grew_ = true;
            changedAt_ = ms;
        }
        size_ = size;
        locked_ = locked;
        now_ = ms;
    }
    bool Grew() const { return grew_; }
    uint64_t Size() const { return size_; }
    // Terminado: tiene algo dentro, nadie lo escribe y lleva "quiet" sin cambiar.
    bool Done(int64_t quiet) const { return !first_ && size_ > 0 && !locked_ && now_ - changedAt_ >= quiet; }

private:
    bool first_ = true, grew_ = false, locked_ = false;
    uint64_t size_ = 0;
    int64_t changedAt_ = 0, now_ = 0;
};

}  // namespace capc
