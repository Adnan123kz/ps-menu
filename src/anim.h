// Motor de animación: interpolación exponencial con dt acotado. No usa Windows:
// se puede probar en Linux. Cambiar de idea a medias solo cambia el destino; el
// valor sigue desde donde está (nada se reinicia ni se pone en cola).
#pragma once
#include <cmath>

namespace anim {

constexpr float kMaxDtMs = 33.0f;    // un tirón del PC no hace saltar la animación
constexpr float kFirstDtMs = 16.0f;  // primer fotograma después de estar parado

// Tiempos (tau, en ms). Se nota terminado más o menos a 4,5 × tau.
constexpr float kPanelOpenTau = 65.0f;   // ~300 ms
constexpr float kPanelCloseTau = 40.0f;  // ~180 ms
constexpr float kMoveTau = 40.0f;        // marco blanco y desplazamientos
constexpr float kFadeTau = 40.0f;        // columna derecha, transiciones
constexpr float kCoverTau = 60.0f;       // portada que llega (~180 ms)
constexpr float kPopTau = 55.0f;         // rebote al pulsar

inline float ClampDt(float ms) { return !(ms > 0) ? 0.0f : (ms > kMaxDtMs ? kMaxDtMs : ms); }

// Parte del camino que falta que se recorre en dt.
inline float Factor(float dtMs, float tauMs) {
    return tauMs <= 0 ? 1.0f : 1.0f - std::exp(-ClampDt(dtMs) / tauMs);
}

// Acerca v a target. Devuelve true si v ha cambiado.
inline bool Approach(float& v, float target, float dtMs, float tauMs, float eps) {
    if (v == target) return false;
    v += (target - v) * Factor(dtMs, tauMs);
    if (std::fabs(target - v) <= eps) v = target;
    return true;
}

struct Value {
    float v = 0, target = 0;
    void Snap(float x) { v = target = x; }
    bool Moving() const { return v != target; }
    bool Step(float dtMs, float tauMs, float eps) { return Approach(v, target, dtMs, tauMs, eps); }
};

// Reloj de fotogramas. Se le llama solo mientras algo se mueve; al parar se
// reinicia para que el siguiente primer fotograma no salte.
struct Clock {
    double lastMs = 0;
    bool running = false;
    float Tick(double nowMs) {
        const float dt = running ? ClampDt(static_cast<float>(nowMs - lastMs)) : kFirstDtMs;
        running = true;
        lastMs = nowMs;
        return dt;
    }
    void Reset() { running = false; }
};

}  // namespace anim
