// g++ -std=c++17 -Wall -Wextra tests/test_theme.cpp -o /tmp/t && /tmp/t
// Colores del menú: el clásico sigue igual y todos los demás se leen.
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include "../src/theme.h"

static int g_checks = 0, g_fails = 0;
static void Check(bool ok, const std::string& what) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        printf("MAL: %s\n", what.c_str());
    }
}
static bool Same(theme::Paint p, int a, int r, int g, int b) { return p.a == a && p.r == r && p.g == g && p.b == b; }
static int Dist(theme::Rgb a, theme::Rgb b) { return std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b); }

int main(int argc, char**) {
    using theme::Color;
    using theme::Contrast;
    // El clásico, byte a byte.
    const theme::Palette c = theme::Make(theme::kThemes[0]);
    Check(Same(c.bg, 250, 3, 33, 106), "fondo");
    Check(Same(c.line, 255, 49, 77, 151), "raya");
    Check(Same(c.footLine, 255, 57, 84, 153), "raya del pie");
    Check(Same(c.edge, 255, 1, 25, 86), "borde");
    Check(Same(c.text, 255, 235, 240, 255), "letra");
    Check(Same(c.dim, 105, 235, 240, 255), "apagada");
    Check(Same(c.frame, 255, 225, 235, 255), "marco");
    Check(Same(c.tile, 255, 0, 68, 160), "casilla");
    Check(Same(c.sub, 255, 133, 143, 184), "secundario");
    Check(Same(c.track, 255, 36, 64, 140), "carril");
    Check(Same(c.green, 255, 90, 214, 150), "verde");
    Check(Same(c.red, 255, 240, 96, 96), "rojo");
    Check(Same(c.amber, 255, 245, 190, 90), "ambar");
    Check(Same(c.toastBg, 255, 18, 52, 136), "aviso");
    Check(Same(c.toastLine, 255, 64, 104, 190), "borde del aviso");
    Check(Same(c.avatar, 255, 32, 96, 200), "avatar");
    Check(Same(c.sep, 255, 51, 82, 147), "separador");
    Check(Same(c.held, 26, 255, 255, 255), "marca de columna");
    Check(Same(c.hole, 255, 30, 58, 134), "hueco");
    Check(Same(c.skeleton, 150, 30, 58, 134), "hueco cargando");
    Check(Same(c.gray, 255, 140, 148, 163), "gris");
    Check(Same(c.fill, 255, 235, 240, 255) && Same(c.onTile, 255, 235, 240, 255) &&
              Same(c.onAvatar, 255, 235, 240, 255) && Same(c.onThumb, 255, 235, 240, 255),
          "relleno y letras sobre casillas");

    Check(theme::kCount == 20, "son 20");
    std::set<std::string> keys;
    std::set<std::wstring> names;
    for (const auto& t : theme::kThemes) {
        keys.insert(t.key);
        names.insert(t.name);
    }
    Check(static_cast<int>(keys.size()) == theme::kCount, "claves unicas");
    Check(static_cast<int>(names.size()) == theme::kCount, "nombres unicos");
    for (int i = 0; i < theme::kCount; ++i) Check(theme::Find(theme::kThemes[i].key) == i, "buscar por clave");
    Check(theme::Find("no_existe") == 0, "clave desconocida");
    Check(theme::Find("") == 0, "clave vacia");
    Check(theme::Find(static_cast<const char*>(nullptr)) == 0, "sin clave");
    Check(theme::Find(std::wstring(L"dorado")) == 7, "clave ancha");
    Check(theme::Clamp(-1) == 0 && theme::Clamp(theme::kCount) == 0 && theme::Clamp(3) == 3, "fuera de rango");

    for (int i = 0; i < theme::kCount; ++i) {
        const theme::Theme& t = theme::kThemes[i];
        const theme::Palette p = theme::Make(t);
        const std::string n = t.key;
        const theme::Rgb bg = Color(p.bg);
        const double min = t.light && theme::Luminance(bg) < 0.6 ? 4.5 : 7.0;  // claros medios: 4,5
        const double text = Contrast(Color(p.text), bg), sub = Contrast(Color(p.sub), bg),
                     frame = Contrast(Color(p.frame), bg), green = Contrast(Color(p.green), bg),
                     red = Contrast(Color(p.red), bg), amber = Contrast(Color(p.amber), bg);
        if (argc > 1)
            printf("%-15s letra %5.2f  sec %5.2f  marco %5.2f  verde %5.2f rojo %5.2f ambar %5.2f casilla %5.2f\n",
                   t.key, text, sub, frame, green, red, amber, Contrast(Color(p.onTile), Color(p.tile)));
        Check(text >= min, n + ": letra");
        if (i) Check(sub >= 4.5, n + ": secundario");
        Check(frame >= 3.0, n + ": marco");
        Check(green >= 3.0 && red >= 3.0 && amber >= 3.0, n + ": verde, rojo y ambar");
        Check(Contrast(Color(p.onTile), Color(p.tile)) >= 4.5 || !i, n + ": letra sobre casilla");
        Check(Contrast(Color(p.onAvatar), Color(p.avatar)) >= 4.5 || !i, n + ": letra sobre avatar");
        Check(Contrast(Color(p.onThumb), Color(p.track)) >= 4.5 || !i, n + ": dibujo sobre la casilla del juego");
        Check(Contrast(Color(p.text), Color(p.toastBg)) >= 4.5, n + ": letra del aviso");
        Check(Contrast(Color(p.fill), Color(p.track)) >= 1.8, n + ": relleno sobre carril");
        for (int j = 0; j < i; ++j) {
            const theme::Theme& o = theme::kThemes[j];
            const bool other = Dist(t.base, o.base) >= 16 || t.hasAccent != o.hasAccent ||
                               (t.hasAccent && Dist(t.accent, o.accent) >= 60);
            Check(other, n + ": se parece demasiado a " + o.key);
        }
    }
    printf("%d comprobaciones, %d fallos\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
