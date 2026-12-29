// g++ -std=c++17 -Wall -Wextra tests/test_tour.cpp -o /tmp/t && /tmp/t
// El tutorial (pasos, botones, cuándo se abre solo), el cierre sin mando y lo que se
// quita del registro.
#include <cstdio>
#include <string>
#include "../src/log_core.h"
#include "../src/tour_core.h"

static int g_checks = 0, g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        printf("MAL: %s\n", what);
    }
}

int main() {
    using namespace tour;
    State s;
    Check(Apply(s, Press::Confirm) == Out::None, "apagado no hace nada");
    Start(s);
    Check(s.on && s.step == 0, "empieza en el primero");
    Check(Apply(s, Press::Prev) == Out::Bumped && s.step == 0, "tope arriba");
    Check(Apply(s, Press::Other) == Out::None && s.step == 0, "cuadrado, L1 y R1 nada");
    Check(Apply(s, Press::Confirm) == Out::Moved && s.step == 1, "cruz siguiente");
    Check(Apply(s, Press::Next) == Out::Moved && s.step == 2, "derecha siguiente");
    Check(Apply(s, Press::Prev) == Out::Moved && s.step == 1, "anterior");
    while (!Last(s)) Apply(s, Press::Next);
    Check(s.step == kSteps - 1 && kSteps == 9, "nueve pasos");
    Check(Apply(s, Press::Next) == Out::Bumped && s.on, "en el ultimo, derecha es tope");
    Check(Apply(s, Press::Confirm) == Out::Finished && !s.on, "cruz termina");
    Start(s);
    Check(Apply(s, Press::Skip) == Out::Skipped && !s.on, "circulo salta");
    Start(s);
    Check(Apply(s, Press::Home) == Out::SkippedClose && !s.on, "PS salta y cierra");
    Check(CountsAsSeen(Out::Finished) && CountsAsSeen(Out::Skipped) && CountsAsSeen(Out::SkippedClose), "vistos");
    Check(!CountsAsSeen(Out::Moved) && !CountsAsSeen(Out::Bumped) && !CountsAsSeen(Out::None), "no vistos");

    Auto a;
    a.start = 100000;
    Check(!Due(a, 100000, false), "sin mando no");
    Check(!Due(a, 101000, true), "recien conectado no");
    Check(!Due(a, 102400, true), "1,4 s no");
    Check(Due(a, 102500, true), "1,5 s si");
    Check(!Due(a, 102600, true) && !Due(a, 103400, true), "no mas de una vez por segundo");
    Check(Due(a, 103500, true), "al segundo, otra vez");
    Check(!Due(a, 103600, false) && !Due(a, 104000, true) && Due(a, 105500, true), "si se va el mando, vuelve a contar");
    Check(!Due(a, 100000 + kAutoLimit + 1, true) && a.done, "a los 10 minutos se deja");
    Check(!Due(a, 110000, true), "y ya no");
    a = Auto();
    a.done = true;
    Check(!Due(a, 5000, true), "ya visto no");

    Around x;
    Check(MayOpen(x), "nada lo impide");
    x.installing = true;
    Check(!MayOpen(x), "instalando no");
    x = Around();
    x.rebootPending = true;
    Check(!MayOpen(x), "reinicio pendiente no");
    x = Around();
    x.fullscreen = true;
    Check(!MayOpen(x), "pantalla completa no");
    x = Around();
    x.installerInFront = true;
    Check(!MayOpen(x), "instalador delante no");

    PadWatch w;
    w.Opened(false);
    Check(!w.Tick(0, false) && !w.Tick(60000, false), "abierto sin mando: no se cierra");
    Check(!w.Tick(61000, true) && !w.Tick(70000, false) && !w.Tick(90000, false), "ni si luego se enchufa y se va");
    w.Opened(true);
    Check(!w.Tick(0, false) && !w.Tick(3999, false), "aun no");
    Check(w.Tick(4000, false), "a los 4 s si");
    w.Opened(true);
    Check(!w.Tick(1000, false) && !w.Tick(3000, true) && !w.Tick(4000, false) && !w.Tick(7900, false), "volvio: cuenta de cero");
    Check(w.Tick(8000, false), "y se cierra");

    const std::wstring me = L"C:\\Users\\Ana Lopez";
    using logc::Clean;
    Check(Clean(L"Aviso: C:\\Users\\Ana Lopez\\AppData\\x.wav", me) == L"Aviso: %USERPROFILE%\\AppData\\x.wav", "perfil");
    Check(Clean(L"c:/users/ana lopez/x C:\\USERS\\ANA LOPEZ", me) == L"%USERPROFILE%/x %USERPROFILE%", "otras formas");
    Check(Clean(L"D:\\Users\\otra\\y", me) == L"D:\\Users\\%USERNAME%\\y", "otra carpeta");
    Check(Clean(L"en C:\\Users\\Ana Lopez\\a", L"") == L"en C:\\Users\\%USERNAME%\\a", "sin variable");
    Check(Clean(L"ver https://a.com/p?token=abc&x=1 fin", me) == L"ver https://a.com/p?... fin", "direccion");
    Check(Clean(L"https://a.com/p sin nada ?", me) == L"https://a.com/p sin nada ?", "direccion sin datos");
    Check(Clean(L"chat 300000000000000001 mal", me) == L"chat <id> mal", "identificador");
    Check(Clean(L"error 1223, 12,5 MB, 20261229", me) == L"error 1223, 12,5 MB, 20261229", "numeros normales");

    printf("%d comprobaciones, %d fallos\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
