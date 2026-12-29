// Prueba de la lógica de capturas (sin Windows):
//   g++ -std=c++17 -Wall -Wextra -O1 tests/test_capture.cpp src/lang.cpp -o /tmp/test_capture && /tmp/test_capture
#include <cstdio>

#include "../src/capture_core.h"

using namespace capc;

static int g_fail = 0, g_total = 0;
#define CHECK(x)                                                  \
    do {                                                          \
        ++g_total;                                                \
        if (!(x)) {                                               \
            ++g_fail;                                             \
            std::printf("FALLO linea %d: %s\n", __LINE__, #x);    \
        }                                                         \
    } while (0)

int main() {
    using V = std::vector<int>;
    // Atajos: primero las teclas de acompañar.
    CHECK(Keys(Tool::Windows, Action::Shot) == (V{kWin, kAlt, kSnapshot}));
    CHECK(Keys(Tool::Windows, Action::Save) == (V{kWin, kAlt, 'G'}));
    CHECK(Keys(Tool::Windows, Action::Record) == (V{kWin, kAlt, 'R'}));
    CHECK(Keys(Tool::Windows, Action::Stop) == (V{kWin, kAlt, 'R'}));
    CHECK(Keys(Tool::Windows, Action::Bar) == (V{kWin, 'G'}));
    CHECK(Keys(Tool::Windows, Action::Replay).empty());
    CHECK(Keys(Tool::Nvidia, Action::Shot) == (V{kAlt, kF1}));
    CHECK(Keys(Tool::Nvidia, Action::Save) == (V{kAlt, kF10}));
    CHECK(Keys(Tool::Nvidia, Action::Record) == (V{kAlt, kF9}));
    CHECK(Keys(Tool::Nvidia, Action::Replay) == (V{kAlt, kShift, kF10}));
    CHECK(Keys(Tool::Nvidia, Action::Bar) == (V{kWin, 'G'}));

    // Orden exacto de cada pulsación (true = soltar).
    using S = std::vector<std::pair<int, bool>>;
    auto order = [](Tool t, Action a) {
        S v;
        for (const Stroke& k : Strokes(Keys(t, a))) v.push_back({k.vk, k.up});
        return v;
    };
    auto three = [](int key) {
        return S{{kWin, false}, {kAlt, false}, {key, false}, {key, true}, {kAlt, true}, {kWin, true}};
    };
    CHECK(order(Tool::Windows, Action::Shot) == three(kSnapshot));
    CHECK(order(Tool::Windows, Action::Save) == three('G'));
    CHECK(order(Tool::Windows, Action::Record) == three('R'));
    CHECK(order(Tool::Windows, Action::Stop) == three('R'));
    CHECK(order(Tool::Windows, Action::Bar) == (S{{kWin, false}, {'G', false}, {'G', true}, {kWin, true}}));
    CHECK(order(Tool::Windows, Action::Replay).empty());
    // Con Windows nunca sale un Alt+F1/F9/F10.
    for (Action a : {Action::Shot, Action::Save, Action::Record, Action::Stop, Action::Bar, Action::Replay}) {
        const std::vector<int> k = Keys(Tool::Windows, a);
        for (int key : k) CHECK(key != kF1 && key != kF9 && key != kF10);
        CHECK(k.empty() || k.front() == kWin);
    }

    // Duración configurada.
    CHECK(BufferSeconds(30, 1) == 30);
    CHECK(BufferSeconds(15, -1) == 15);   // sin unidad: segundos
    CHECK(BufferSeconds(500, 0) == 0);    // megabytes
    CHECK(BufferSeconds(-1, 1) == 0);     // falta el valor
    CHECK(BufferSeconds(99999, 1) == 0);  // disparate
    Settings s;
    CHECK(SaveLabel(Tool::Windows, s) == L"Guardar últimos 30 s");
    s.seconds = 15;
    CHECK(SaveLabel(Tool::Windows, s) == L"Guardar últimos 15 s");
    s.seconds = 60;
    CHECK(SaveLabel(Tool::Windows, s) == L"Guardar últimos 1 min");
    s.seconds = 600;
    CHECK(SaveLabel(Tool::Windows, s) == L"Guardar últimos 10 min");
    CHECK(SaveLabel(Tool::Nvidia, s) == L"Guardar repetición");

    // Decisiones: lo que no se sabe no es "apagado".
    Settings u;
    CHECK(Check(Tool::Windows, Action::Save, u, true) == Block::None);
    u.background = 0;
    CHECK(Check(Tool::Windows, Action::Save, u, true) == Block::Off);
    CHECK(Check(Tool::Windows, Action::Shot, u, true) == Block::None);
    CHECK(Check(Tool::Windows, Action::Record, u, true) == Block::None);
    CHECK(Check(Tool::Nvidia, Action::Save, u, true) == Block::None);
    u = Settings();
    u.appCapture = 0;
    CHECK(Check(Tool::Windows, Action::Save, u, true) == Block::Off);
    u = Settings();
    u.gameDvr = 0;
    CHECK(Check(Tool::Windows, Action::Save, u, true) == Block::Off);
    u = Settings();
    u.bar = 0;
    CHECK(Check(Tool::Windows, Action::Shot, u, true) == Block::NoBar);
    CHECK(Check(Tool::Windows, Action::Bar, u, false) == Block::NoBar);
    CHECK(Check(Tool::Nvidia, Action::Shot, u, true) == Block::None);
    u = Settings();
    CHECK(Check(Tool::Windows, Action::Shot, u, false) == Block::NoApp);
    CHECK(Check(Tool::Windows, Action::Save, u, false) == Block::NoApp);
    CHECK(Check(Tool::Windows, Action::Record, u, false) == Block::NoApp);
    CHECK(Check(Tool::Windows, Action::Stop, u, false) == Block::None);
    CHECK(Check(Tool::Windows, Action::Bar, u, false) == Block::None);
    CHECK(Check(Tool::Nvidia, Action::Shot, u, false) == Block::None);

    CHECK(IsApp(true, false, L"C:\\Juegos\\juego.exe"));
    CHECK(!IsApp(true, false, L"C:\\Windows\\Explorer.EXE"));
    CHECK(!IsApp(true, true, L"C:\\Juegos\\juego.exe"));
    CHECK(!IsApp(false, false, L""));
    CHECK(IsApp(true, false, L""));  // programa que no deja leer su nombre

    // Textos.
    CHECK(Elapsed(0) == L"0:00" && Elapsed(83) == L"1:23" && Elapsed(3723) == L"1:02:03");
    s.seconds = 30;
    CHECK(Success(Tool::Windows, Action::Shot, s, 0) == L"Captura guardada");
    CHECK(Success(Tool::Windows, Action::Save, s, 0) == L"Guardados los últimos 30 s");
    CHECK(Success(Tool::Windows, Action::Stop, s, 83) == L"Grabación guardada (1:23)");
    CHECK(Success(Tool::Nvidia, Action::Record, s, 0) == L"Grabación guardada");
    CHECK(Failure(Tool::Windows, Action::Save, false) ==
          L"Windows no ha guardado nada. Mira que Grabar lo que ha ocurrido esté activado.");
    CHECK(Failure(Tool::Windows, Action::Shot, false).find(L"Win+G") != std::wstring::npos);
    CHECK(Failure(Tool::Windows, Action::Save, true) == T(kElevated));
    CHECK(Failure(Tool::Nvidia, Action::Record, false) == L"Atajo enviado a NVIDIA. No puedo comprobar si ha grabado.");
    CHECK(Failure(Tool::Nvidia, Action::Save, false) == L"Atajo enviado a NVIDIA. No puedo comprobar si ha guardado nada.");

    // Archivos nuevos.
    const std::vector<std::wstring> before = {L"a.mp4", L"b.png"};
    CHECK(FindNew(before, before, Action::Save) == -1);
    CHECK(FindNew(before, {L"a.mp4", L"b.png", L"c.PNG"}, Action::Shot) == 2);
    CHECK(FindNew(before, {L"c.png", L"a.mp4", L"d.MP4"}, Action::Save) == 2);
    CHECK(FindNew(before, {L"nota.txt", L"sinpunto"}, Action::Record) == -1);
    CHECK(Matches(Action::Shot, L"x.jxr") && !Matches(Action::Shot, L"x.mp4") && !Matches(Action::Save, L"x.png"));

    // Crecimiento: aparecer no basta para "grabando".
    Growth g;
    CHECK(!g.Grew() && !g.Done(1000));
    g.Feed(0, 100, true);
    CHECK(!g.Grew());
    g.Feed(500, 100, true);
    CHECK(!g.Grew());
    g.Feed(1000, 5000, true);
    CHECK(g.Grew() && !g.Done(1000));
    g.Feed(9000, 5000, true);
    CHECK(!g.Done(5000));  // quieto pero aún abierto: sigue grabando
    g.Feed(9500, 5000, false);
    CHECK(g.Done(5000));
    g.Reset();
    g.Feed(0, 0, false);
    g.Feed(5000, 0, false);
    CHECK(!g.Done(1000));  // vacío no vale
    g.Feed(5300, 2000, false);
    CHECK(!g.Done(1200));
    g.Feed(6600, 2000, false);
    CHECK(g.Done(1200));

    std::printf("capturas: %d de %d bien\n", g_total - g_fail, g_total);
    return g_fail ? 1 : 0;
}
