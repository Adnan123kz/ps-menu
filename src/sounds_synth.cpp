// Síntesis de los sonidos del menú (sin Windows: se puede probar en Linux).
#include <algorithm>
#include <cmath>
#include <vector>

#include "sounds.h"

namespace snd {
int Resolve(Sound event, unsigned have) {
    if (event < 0 || event >= kCount) return kSilent;
    if (!(have & ((1u << kCount) - 1))) return kSynth;
    if (have & (1u << event)) return event;
    Sound other = event;
    switch (event) {
        case Toggle: other = Move; break;
        case Select: other = SideMove; break;
        case Open:
        case Close:
        case Back:
        case Fly: other = Section; break;
        case Bump: other = Error; break;
        default: break;  // mover, mover_lado, seccion, error y mensaje no tienen sustituto
    }
    return (have & (1u << other)) ? static_cast<int>(other) : kSilent;
}

std::vector<short> Restart(const std::vector<short>& old, size_t from, const std::vector<short>& fresh) {
    std::vector<short> out = fresh;
    const size_t frames = old.size() / 2;
    if (from >= frames) return out;
    const size_t tail = std::min(kFadeFrames, frames - from);
    if (out.size() < tail * 2) out.resize(tail * 2, 0);
    for (size_t i = 0; i < tail; ++i) {
        const float g = 1.0f - static_cast<float>(i + 1) / tail;
        for (int c = 0; c < 2; ++c) {
            const int v = out[i * 2 + c] + static_cast<int>(old[(from + i) * 2 + c] * g);
            out[i * 2 + c] = static_cast<short>(std::max(-32767, std::min(32767, v)));
        }
    }
    return out;
}

namespace synth {

static const int kRate = 48000;
static const double kPi = 3.14159265358979323846;

// Tono con envolvente: sube en "attack" segundos y luego baja exponencialmente.
// La frecuencia va de f0 a f1 durante "glide" segundos. h2 = cuánto segundo armónico.
static void Tone(std::vector<float>& b, double f0, double f1, double glide, double t0, double dur,
                 double amp, double attack, double tau, double h2) {
    size_t s = static_cast<size_t>(t0 * kRate);
    size_t n = static_cast<size_t>(dur * kRate);
    if (b.size() < s + n) b.resize(s + n, 0.0f);
    double phase = 0;
    const double fade = 0.004;  // 4 ms de salida suave para que no haga "clic"
    for (size_t i = 0; i < n; ++i) {
        double t = static_cast<double>(i) / kRate;
        double k = glide > 0 ? std::min(1.0, t / glide) : 1.0;
        k = 1 - (1 - k) * (1 - k);  // el deslizamiento frena al final
        double f = f0 + (f1 - f0) * k;
        phase += 2 * kPi * f / kRate;
        double env = t < attack ? t / attack : std::exp(-(t - attack) / tau);
        double left = dur - t;
        if (left < fade) env *= left / fade;
        b[s + i] += static_cast<float>(amp * env * (std::sin(phase) + h2 * std::sin(2 * phase)));
    }
}

// Ruido suave (paso bajo de un polo) con la misma envolvente.
static void Noise(std::vector<float>& b, double t0, double dur, double amp, double attack, double tau,
                  double smooth) {
    size_t s = static_cast<size_t>(t0 * kRate);
    size_t n = static_cast<size_t>(dur * kRate);
    if (b.size() < s + n) b.resize(s + n, 0.0f);
    unsigned int seed = 12345;
    double lp = 0;
    for (size_t i = 0; i < n; ++i) {
        seed = seed * 1664525u + 1013904223u;
        double white = ((seed >> 9) / static_cast<double>(1u << 23)) * 2.0 - 1.0;
        lp += (white - lp) * smooth;
        double t = static_cast<double>(i) / kRate;
        double env = t < attack ? t / attack : std::exp(-(t - attack) / tau);
        double left = dur - t;
        if (left < 0.004) env *= left / 0.004;
        b[s + i] += static_cast<float>(amp * env * lp);
    }
}

// Un poco de "sala" para que no suene seco: eco corto que se apaga.
static void Room(std::vector<float>& b) {
    const size_t d1 = static_cast<size_t>(0.023 * kRate), d2 = static_cast<size_t>(0.037 * kRate);
    b.resize(b.size() + static_cast<size_t>(0.12 * kRate), 0.0f);
    std::vector<float> wet(b.size(), 0.0f);
    for (size_t i = 0; i < b.size(); ++i) {
        float v = 0;
        if (i >= d1) v += 0.55f * (b[i - d1] + 0.35f * wet[i - d1]);
        if (i >= d2) v += 0.45f * (b[i - d2] + 0.30f * wet[i - d2]);
        wet[i] = v * 0.5f;
    }
    for (size_t i = 0; i < b.size(); ++i) b[i] += 0.16f * wet[i];
    // salida suave del final
    size_t tail = std::min(b.size(), static_cast<size_t>(0.02 * kRate));
    for (size_t i = 0; i < tail; ++i) b[b.size() - 1 - i] *= static_cast<float>(i) / tail;
}

static std::vector<short> ToPcm(std::vector<float> b) {
    Room(b);
    std::vector<short> out(b.size());
    for (size_t i = 0; i < b.size(); ++i) {
        float v = b[i];
        if (v > 0.98f) v = 0.98f;
        if (v < -0.98f) v = -0.98f;
        out[i] = static_cast<short>(v * 32767.0f);
    }
    return out;
}

std::vector<short> Make(Sound s) {
    std::vector<float> b;
    switch (s) {
        case Move:  // "toc" corto y suave
            Tone(b, 1180, 1040, 0.03, 0.0, 0.09, 0.30, 0.0015, 0.020, 0.18);
            Noise(b, 0.0, 0.006, 0.05, 0.0005, 0.0015, 0.6);
            break;
        case Select:  // dos notas que suben (la → mi)
            Tone(b, 880.0, 880.0, 0, 0.0, 0.26, 0.24, 0.002, 0.07, 0.25);
            Tone(b, 1318.5, 1318.5, 0, 0.055, 0.32, 0.22, 0.002, 0.09, 0.20);
            break;
        case Back:  // dos notas que bajan (do → sol)
            Tone(b, 1046.5, 1046.5, 0, 0.0, 0.18, 0.20, 0.002, 0.05, 0.20);
            Tone(b, 784.0, 784.0, 0, 0.05, 0.25, 0.18, 0.002, 0.07, 0.15);
            break;
        case Open:  // barrido hacia arriba + campanita
            Tone(b, 520, 1040, 0.12, 0.0, 0.17, 0.16, 0.03, 0.06, 0.10);
            Noise(b, 0.0, 0.18, 0.06, 0.05, 0.06, 0.15);
            Tone(b, 1568, 1568, 0, 0.09, 0.36, 0.18, 0.002, 0.11, 0.25);
            break;
        case Close:  // barrido hacia abajo
            Tone(b, 980, 490, 0.14, 0.0, 0.17, 0.17, 0.01, 0.05, 0.10);
            Noise(b, 0.0, 0.14, 0.045, 0.02, 0.04, 0.15);
            break;
        case Toggle:  // "clic" doble
            Tone(b, 1500, 1500, 0, 0.0, 0.05, 0.22, 0.001, 0.012, 0.30);
            Tone(b, 2200, 2200, 0, 0.025, 0.05, 0.16, 0.001, 0.012, 0.20);
            break;
        case Fly:  // "fiu" suave: se abre el desplegable
            Tone(b, 700, 1150, 0.06, 0.0, 0.10, 0.12, 0.012, 0.035, 0.12);
            Noise(b, 0.0, 0.09, 0.035, 0.02, 0.03, 0.25);
            break;
        case SideMove:  // "tic" más agudo y breve: moverse a los lados
            Tone(b, 1560, 1480, 0.02, 0.0, 0.06, 0.24, 0.0012, 0.013, 0.15);
            Noise(b, 0.0, 0.005, 0.04, 0.0004, 0.0012, 0.7);
            break;
        case Section:  // dos toques que suben: cambias de zona o de pestaña
            Tone(b, 784.0, 830.0, 0.02, 0.0, 0.09, 0.22, 0.002, 0.025, 0.20);
            Tone(b, 1175.0, 1175.0, 0, 0.04, 0.14, 0.20, 0.002, 0.035, 0.20);
            break;
        case Error:  // dos notas graves iguales: algo no ha salido bien
            Tone(b, 330, 311, 0.05, 0.0, 0.10, 0.28, 0.004, 0.045, 0.35);
            Tone(b, 277, 262, 0.05, 0.11, 0.17, 0.28, 0.004, 0.060, 0.35);
            break;
        case Message:  // campanita de tres notas
            Tone(b, 1046.5, 1046.5, 0, 0.0, 0.30, 0.18, 0.003, 0.08, 0.20);
            Tone(b, 1318.5, 1318.5, 0, 0.08, 0.34, 0.17, 0.003, 0.09, 0.20);
            Tone(b, 1568.0, 1568.0, 0, 0.16, 0.46, 0.17, 0.003, 0.14, 0.25);
            break;
        case Bump:  // golpe grave: no hay más opciones por ahí
        default:
            Tone(b, 260, 220, 0.05, 0.0, 0.09, 0.33, 0.002, 0.025, 0.30);
            break;
    }
    return ToPcm(b);
}

}  // namespace synth
}  // namespace snd
