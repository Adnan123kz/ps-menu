// Colores del menú: la lista de colores y cómo sale cada paleta. Sin nada de Windows,
// para poder probarlo en Linux. El primero da exactamente los colores de siempre; los
// demás se calculan mezclando el color de fondo con tinta clara (u oscura si es claro).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <string>

namespace theme {

struct Rgb {
    uint8_t r, g, b;
};

struct Theme {
    const char* key;      // lo que se guarda en ajustes.ini
    const wchar_t* name;  // lo que se lee en pantalla
    Rgb base;             // fondo
    Rgb accent;           // marco, deslizadores, pestaña y casillas (si hasAccent)
    bool hasAccent;
    bool light;           // fondo claro: tinta oscura
    uint8_t alpha;        // transparencia del fondo
};

// Un color con su transparencia.
struct Paint {
    uint8_t a, r, g, b;
};

struct Palette {
    Paint bg, line, footLine, edge, text, dim, frame, tile, sub, track, green, red, amber, toastBg, toastLine,
        avatar, sep, held, hole, skeleton, gray;
    Paint fill;      // relleno de deslizadores y raya de la pestaña
    Paint onTile;    // dibujo y letra sobre una casilla
    Paint onAvatar;  // letra sobre el avatar
    Paint onThumb;   // dibujo sobre la casilla del juego
};

inline constexpr Theme kThemes[] = {
    {"clasico", L"Azul clásico", {3, 33, 106}, {0, 0, 0}, false, false, 250},
    {"negro_jet", L"Negro jet", {18, 19, 21}, {0, 0, 0}, false, false, 250},
    {"rojo_magma", L"Rojo magma", {142, 27, 34}, {0, 0, 0}, false, false, 250},
    {"azul_ola", L"Azul ola", {27, 76, 156}, {0, 0, 0}, false, false, 250},
    {"blanco_glaciar", L"Blanco glaciar", {230, 233, 237}, {0, 0, 0}, false, true, 250},
    {"camuflaje", L"Camuflaje urbano", {71, 76, 68}, {0, 0, 0}, false, false, 250},
    {"gris_original", L"Gris original", {78, 82, 88}, {0, 0, 0}, false, false, 250},
    {"dorado", L"Dorado", {198, 165, 101}, {0, 0, 0}, false, true, 250},
    {"plata", L"Plata", {194, 198, 204}, {0, 0, 0}, false, true, 250},
    {"negro_acero", L"Negro acero", {38, 45, 57}, {0, 0, 0}, false, false, 250},
    {"cristal", L"Cristal", {22, 42, 50}, {0, 0, 0}, false, false, 205},
    {"verde", L"Verde", {44, 74, 48}, {0, 0, 0}, false, false, 250},
    {"rosa", L"Rosa", {236, 160, 186}, {0, 0, 0}, false, true, 250},
    {"metal_azulado", L"Metal azulado", {56, 80, 107}, {0, 0, 0}, false, false, 250},
    {"rojo_negro", L"Negro y rojo", {26, 15, 18}, {210, 65, 74}, true, false, 250},
    {"rojo_bionico", L"Rojo y oro", {110, 21, 24}, {217, 164, 65}, true, false, 250},
    {"gris_acero", L"Gris acero", {58, 63, 71}, {0, 0, 0}, false, false, 250},
    {"blanco_oro", L"Blanco y oro", {242, 241, 236}, {154, 122, 50}, true, true, 250},
    {"negro_carmesi", L"Negro y carmesí", {11, 11, 13}, {224, 49, 59}, true, false, 250},
    {"gris_azulado", L"Gris azulado", {65, 86, 106}, {0, 0, 0}, false, false, 250},
};
inline constexpr int kCount = static_cast<int>(sizeof(kThemes) / sizeof(kThemes[0]));

// Fuera de rango o clave desconocida = el clásico.
inline int Clamp(int i) { return i >= 0 && i < kCount ? i : 0; }
inline int Find(const char* key) {
    for (int i = 0; key && i < kCount; ++i)
        if (std::strcmp(kThemes[i].key, key) == 0) return i;
    return 0;
}
inline int Find(const std::wstring& key) {
    std::string narrow;
    for (wchar_t c : key) narrow += c < 128 ? static_cast<char>(c) : '?';
    return Find(narrow.c_str());
}

// --- Contraste (WCAG)
inline double Channel(uint8_t v) {
    const double c = v / 255.0;
    return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}
inline double Luminance(Rgb c) { return 0.2126 * Channel(c.r) + 0.7152 * Channel(c.g) + 0.0722 * Channel(c.b); }
inline double Contrast(Rgb a, Rgb b) {
    const double x = Luminance(a), y = Luminance(b);
    return x > y ? (x + 0.05) / (y + 0.05) : (y + 0.05) / (x + 0.05);
}
inline Rgb Mix(Rgb a, Rgb b, double t) {
    auto one = [t](uint8_t x, uint8_t y) { return static_cast<uint8_t>(x + (y - x) * t + 0.5); };
    return Rgb{one(a.r, b.r), one(a.g, b.g), one(a.b, b.b)};
}
// Acerca "c" a "toward" hasta que se lea sobre "back".
inline Rgb Readable(Rgb c, Rgb back, double min, Rgb toward) {
    for (int i = 0; i <= 20; ++i) {
        const Rgb m = Mix(c, toward, i / 20.0);
        if (Contrast(m, back) >= min) return m;
    }
    return toward;
}
// La letra normal si se lee; si no, blanco o casi negro (lo que más se vea).
inline Rgb Over(Rgb back, Rgb text) {
    if (Contrast(text, back) >= 4.5) return text;
    const Rgb white{255, 255, 255}, black{0, 0, 0};
    return Contrast(white, back) >= Contrast(black, back) ? white : black;
}
inline Paint Solid(Rgb c, uint8_t a = 255) { return Paint{a, c.r, c.g, c.b}; }
inline Rgb Color(Paint p) { return Rgb{p.r, p.g, p.b}; }

inline Palette Make(const Theme& t) {
    Palette p{};
    if (std::strcmp(t.key, "clasico") == 0) {  // los colores de siempre, tal cual
        p.bg = {250, 3, 33, 106};
        p.line = {255, 49, 77, 151};
        p.footLine = {255, 57, 84, 153};
        p.edge = {255, 1, 25, 86};
        p.text = {255, 235, 240, 255};
        p.dim = {105, 235, 240, 255};
        p.frame = {255, 225, 235, 255};
        p.tile = {255, 0, 68, 160};
        p.sub = {255, 133, 143, 184};
        p.track = {255, 36, 64, 140};
        p.green = {255, 90, 214, 150};
        p.red = {255, 240, 96, 96};
        p.amber = {255, 245, 190, 90};
        p.toastBg = {255, 18, 52, 136};
        p.toastLine = {255, 64, 104, 190};
        p.avatar = {255, 32, 96, 200};
        p.sep = {255, 51, 82, 147};
        p.held = {26, 255, 255, 255};
        p.hole = {255, 30, 58, 134};
        p.skeleton = {150, 30, 58, 134};
        p.gray = {255, 140, 148, 163};
        p.fill = p.text;
        p.onTile = p.onAvatar = p.onThumb = p.text;
        return p;
    }
    const Rgb white{255, 255, 255}, black{0, 0, 0};
    const Rgb base = t.base;
    const Rgb ink = t.light ? Rgb{16, 18, 24} : white;
    const Rgb text = t.light ? Rgb{20, 22, 28} : Rgb{245, 247, 250};
    const Rgb frame = t.hasAccent ? t.accent : (t.light ? Rgb{28, 30, 38} : Rgb{238, 240, 246});
    const Rgb tile = t.hasAccent ? t.accent : Mix(base, ink, t.light ? 0.14 : 0.17);
    const Rgb avatar = Mix(base, ink, t.light ? 0.30 : 0.28);
    const Rgb track = Mix(base, ink, t.light ? 0.22 : 0.20);
    const Rgb toast = Mix(base, t.light ? white : ink, t.light ? 0.45 : 0.10);
    const Rgb hole = Mix(base, ink, 0.11);
    p.bg = Solid(base, t.alpha);
    p.line = Solid(Mix(base, ink, 0.20));
    p.footLine = Solid(Mix(base, ink, 0.24));
    p.edge = Solid(Mix(base, black, t.light ? 0.16 : 0.28));
    p.text = Solid(text);
    p.dim = Solid(text, t.light ? 115 : 105);
    p.frame = Solid(frame);
    p.tile = Solid(tile);
    p.sub = Solid(Readable(Mix(base, text, 0.62), base, 4.6, text));
    p.track = Solid(track);
    p.green = Solid(Readable(t.light ? Rgb{18, 112, 66} : Rgb{90, 214, 150}, base, 3.1, text));
    p.red = Solid(Readable(t.light ? Rgb{170, 30, 34} : Rgb{255, 112, 112}, base, 3.1, text));
    p.amber = Solid(Readable(t.light ? Rgb{128, 82, 0} : Rgb{245, 190, 90}, base, 3.1, text));
    p.toastBg = Solid(toast);
    p.toastLine = Solid(Mix(base, ink, 0.34));
    p.avatar = Solid(avatar);
    p.sep = Solid(Mix(base, ink, 0.19));
    p.held = Solid(ink, t.light ? 22 : 26);
    p.hole = Solid(hole);
    p.skeleton = Solid(hole, 150);
    p.gray = Solid(Mix(base, text, 0.55));
    p.fill = Solid(t.hasAccent ? t.accent : text);
    p.onTile = Solid(Over(tile, text));
    p.onAvatar = Solid(Over(avatar, text));
    p.onThumb = Solid(Over(track, text));
    return p;
}

}  // namespace theme
