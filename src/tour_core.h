// Tutorial de la primera vez: los pasos, los botones y cuándo se abre solo. Y cuándo se
// cierra el menú porque se ha ido el mando. Sin nada de Windows, para probarlo en Linux.
#pragma once
#include <cstdint>

namespace tour {

constexpr int kSteps = 9;

struct State {
    bool on = false;
    int step = 0;  // 0 .. kSteps - 1
};

inline bool Last(const State& s) { return s.step == kSteps - 1; }

// Confirm = ✕, Next = ▶ o ▼, Prev = ◀ o ▲, Skip = ○, Home = PS, Other = □ L1 R1.
enum class Press { Confirm, Next, Prev, Skip, Home, Other };
enum class Out { None, Moved, Bumped, Finished, Skipped, SkippedClose };

inline void Start(State& s) { s = State{true, 0}; }

inline Out Apply(State& s, Press p) {
    if (!s.on) return Out::None;
    switch (p) {
        case Press::Confirm:
        case Press::Next:
            if (!Last(s)) {
                ++s.step;
                return Out::Moved;
            }
            if (p == Press::Next) return Out::Bumped;  // para terminar, ✕
            s.on = false;
            return Out::Finished;
        case Press::Prev:
            if (s.step == 0) return Out::Bumped;
            --s.step;
            return Out::Moved;
        case Press::Skip: s.on = false; return Out::Skipped;
        case Press::Home: s.on = false; return Out::SkippedClose;
        case Press::Other: break;
    }
    return Out::None;
}

// Solo terminarlo o saltarlo lo da por visto.
inline bool CountsAsSeen(Out o) { return o == Out::Finished || o == Out::Skipped || o == Out::SkippedClose; }

// --- Abrirse solo, una vez por arranque
constexpr uint64_t kAutoEvery = 1000;         // se vuelve a mirar cada segundo
constexpr uint64_t kAutoPadMs = 1500;         // el mando lleva este rato conectado
constexpr uint64_t kAutoLimit = 10 * 60000;   // como mucho 10 minutos desde el arranque

struct Auto {
    uint64_t start = 0;  // arranque del programa
    uint64_t looked = 0, padSince = 0;
    bool pad = false;
    bool done = false;  // ya visto, ya enseñado o se acabó el tiempo
};

// Se llama a cada momento. true = toca mirar lo demás (con el mando ya listo).
inline bool Due(Auto& a, uint64_t now, bool padConnected) {
    if (a.done) return false;
    if (now - a.start > kAutoLimit) {
        a.done = true;
        return false;
    }
    if (!padConnected) {
        a.pad = false;
        return false;
    }
    if (!a.pad) {
        a.pad = true;
        a.padSince = now;
    }
    if (now - a.padSince < kAutoPadMs || (a.looked && now - a.looked < kAutoEvery)) return false;
    a.looked = now;
    return true;
}

// Lo que impide abrirse solo: no interrumpir nada ni ponerse encima del instalador.
struct Around {
    bool installing = false;       // se está instalando un driver o la música
    bool rebootPending = false;    // hay drivers esperando un reinicio
    bool fullscreen = false;       // lo de delante tapa su monitor entero
    bool installerInFront = false;
};
inline bool MayOpen(const Around& x) {
    return !x.installing && !x.rebootPending && !x.fullscreen && !x.installerInFront;
}

// --- Menú abierto y el mando se va (batería, Bluetooth)
constexpr uint64_t kPadGoneMs = 4000;

struct PadWatch {
    bool withPad = false;  // se abrió habiendo un mando
    bool gone = false;
    uint64_t since = 0;
    void Opened(bool padConnected) {
        withPad = padConnected;
        gone = false;
    }
    // true = hay que cerrar el menú.
    bool Tick(uint64_t now, bool padConnected) {
        if (!withPad) return false;
        if (padConnected) {
            gone = false;
            return false;
        }
        if (!gone) {
            gone = true;
            since = now;
        }
        return now - since >= kPadGoneMs;
    }
};

}  // namespace tour
