// g++ -std=c++17 -Wall -Wextra tests/test_winmode.cpp -o /tmp/t && /tmp/t
// Decisiones de "ventana sin bordes": exclusiones, tiempos y límites.
#include <cstdio>
#include "../src/winmode_core.h"

static int g_checks = 0, g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        printf("MAL: %s\n", what);
    }
}
using winc::Action;
static winc::Seen Game(bool borders, bool exclusive, uintptr_t window = 1, const wchar_t* exe = L"juego.exe") {
    winc::Seen s;
    s.window = window;
    s.exe = exe;
    s.borders = borders;
    s.exclusive = exclusive;
    s.covers = exclusive;
    return s;
}

int main() {
    Check(winc::ExeName(L"C:\\Juegos\\Mi Juego.EXE") == L"mi juego.exe", "nombre de exe");
    for (const wchar_t* e : {L"steam.exe", L"SteamWebHelper.exe", L"epicgameslauncher.exe", L"discord.exe",
                             L"chrome.exe", L"explorer.exe", L"psmenu.exe", L"youtube music.exe",
                             L"applicationframehost.exe", L""})
        Check(winc::Excluded(e), "excluido");
    Check(!winc::Excluded(L"juego.exe"), "un juego no");

    {  // recordado y con bordes: a los 3 s, ni antes
        winc::Watcher w;
        Check(w.Tick(0, Game(true, false), true, false) == Action::None, "0 s");
        Check(w.Tick(2999, Game(true, false), true, false) == Action::None, "2,9 s");
        Check(w.Tick(3000, Game(true, false), true, false) == Action::Borderless, "3 s");
        Check(w.Tick(3100, Game(false, false), true, false) == Action::None, "ya sin bordes");
        Check(w.Tick(9000, Game(true, false), true, false) == Action::Borderless, "vuelve a poner bordes");
        Check(w.Tick(20000, Game(true, false), true, false) == Action::None, "a la tercera no se pelea");
        Check(w.Tick(40000, Game(true, false), true, false) == Action::None, "ni mas tarde");
    }
    {  // "seguidos": si cambias de ventana, se empieza a contar otra vez
        winc::Watcher w;
        w.Tick(0, Game(true, false), true, false);
        w.Tick(2000, Game(true, false, 2, L"otro.exe"), false, false);
        Check(w.Tick(3500, Game(true, false), true, false) == Action::None, "interrumpido");
        Check(w.Tick(6500, Game(true, false), true, false) == Action::Borderless, "3 s desde que volvio");
    }
    {  // no recordado con bordes: nunca, ni en automatico
        winc::Watcher w;
        w.Tick(0, Game(true, false), false, true);
        Check(w.Tick(60000, Game(true, false), false, true) == Action::None, "ventana normal");
    }
    {  // automatico: 5 s en exclusiva, una vez por ventana
        winc::Watcher w;
        Check(w.Tick(0, Game(false, true), false, true) == Action::None, "0 s");
        Check(w.Tick(4999, Game(false, true), false, true) == Action::None, "4,9 s");
        Check(w.Tick(5000, Game(false, true), false, true) == Action::AltEnter, "5 s");
        Check(w.Tick(20000, Game(false, true), false, true) == Action::None, "solo una vez");
        Check(w.Tick(20001, Game(false, true, 3), false, true) == Action::None, "otra ventana empieza de cero");
        Check(w.Tick(25001, Game(false, true, 3), false, true) == Action::AltEnter, "otra ventana");
    }
    {  // la exclusiva tambien tiene que ser seguida
        winc::Watcher w;
        w.Tick(0, Game(false, true), false, true);
        w.Tick(3000, Game(false, false), false, true);
        w.Tick(4000, Game(false, true), false, true);
        Check(w.Tick(6000, Game(false, true), false, true) == Action::None, "exclusiva interrumpida");
        Check(w.Tick(9000, Game(false, true), false, true) == Action::AltEnter, "5 s seguidos");
    }
    {  // "solo los que elija": sin recordar no se hace nada
        winc::Watcher w;
        w.Tick(0, Game(false, true), false, false);
        Check(w.Tick(60000, Game(false, true), false, false) == Action::None, "no automatico");
        winc::Watcher r;
        r.Tick(0, Game(false, true), true, false);
        Check(r.Tick(3000, Game(false, true), true, false) == Action::AltEnter, "recordado en exclusiva");
    }
    {  // no se dejo: no se insiste en toda la sesion
        winc::Watcher w;
        w.Refused(L"juego.exe");
        w.Tick(0, Game(false, true, 9), false, true);
        Check(w.Tick(9000, Game(false, true, 9), false, true) == Action::None, "rechazado");
        w.Forgive(L"juego.exe");
        Check(w.Tick(9100, Game(false, true, 9), false, true) == Action::AltEnter, "lo pides otra vez");
    }
    {  // excluidos, aunque esten "recordados"
        winc::Watcher w;
        w.Tick(0, Game(true, true, 4, L"chrome.exe"), true, true);
        Check(w.Tick(60000, Game(true, true, 4, L"chrome.exe"), true, true) == Action::None, "navegador");
        Check(w.Tick(60000, winc::Seen(), true, true) == Action::None, "sin ventana");
    }
    {  // lo aplicado tras Alt+Intro cuenta para el tope
        winc::Watcher w;
        w.Applied(1);
        w.Applied(1);
        w.Tick(0, Game(true, false), true, false);
        Check(w.Tick(5000, Game(true, false), true, false) == Action::None, "tope con lo ya aplicado");
        w.Drop(1);
        w.Tick(6000, Game(true, false), true, false);
        Check(w.Tick(9000, Game(true, false), true, false) == Action::Borderless, "olvidado");
    }
    printf("%d comprobaciones, %d fallos\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
