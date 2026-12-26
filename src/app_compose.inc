// ===========================================================================
// Composición por capas: el texto se dibuja una vez en trozos guardados y cada
// fotograma solo los junta (copiar píxeles es barato). Se incluye desde app_main.cpp.
// Todo es ARGB premultiplicado.
// ===========================================================================
struct Sprite {
    std::vector<uint32_t> px;
    int w = 0, h = 0;
};
struct Canvas {
    uint32_t* px;
    int w, h;
};
struct Clip {
    int l, t, r, b;
};
static Clip FullClip(const Canvas& c) { return Clip{0, 0, c.w, c.h}; }

static inline uint32_t Fade(uint32_t p, uint32_t a) {  // a de 0 a 256
    return ((((p & 0x00FF00FFu) * a) >> 8) & 0x00FF00FFu) | ((((p >> 8) & 0x00FF00FFu) * a) & 0xFF00FF00u);
}
static inline uint32_t Over(uint32_t d, uint32_t s) { return s + Fade(d, 256 - ((s >> 24) + (s >> 31))); }
static uint32_t Alpha256(float a) { return static_cast<uint32_t>(std::max(0.0f, std::min(1.0f, a)) * 256.0f + 0.5f); }

static void Blit(const Canvas& dst, const Sprite& s, int x, int y, const Clip& c, float alpha = 1.0f) {
    const uint32_t a = Alpha256(alpha);
    if (!a || s.px.empty()) return;
    const int x0 = std::max(std::max(x, c.l), 0), x1 = std::min(std::min(x + s.w, c.r), dst.w);
    const int y0 = std::max(std::max(y, c.t), 0), y1 = std::min(std::min(y + s.h, c.b), dst.h);
    for (int yy = y0; yy < y1; ++yy) {
        const uint32_t* in = s.px.data() + static_cast<size_t>(yy - y) * s.w + (x0 - x);
        uint32_t* out = dst.px + static_cast<size_t>(yy) * dst.w + x0;
        for (int i = 0; i < x1 - x0; ++i) {
            uint32_t p = in[i];
            if (a < 256) p = Fade(p, a);
            if (!p) continue;
            out[i] = (p >> 24) == 255 ? p : Over(out[i], p);
        }
    }
}

// Copia estirada (suavizado bilineal): portadas que crecen e iconos que rebotan.
static void BlitScaled(const Canvas& dst, const uint32_t* src, int sw, int sh, float dx, float dy, float dw, float dh,
                       const Clip& c, float alpha = 1.0f) {
    const uint32_t a = Alpha256(alpha);
    if (!a || dw < 1 || dh < 1 || sw < 2 || sh < 2) return;
    const int x0 = std::max(std::max(static_cast<int>(std::floor(dx)), c.l), 0);
    const int x1 = std::min(std::min(static_cast<int>(std::ceil(dx + dw)), c.r), dst.w);
    const int y0 = std::max(std::max(static_cast<int>(std::floor(dy)), c.t), 0);
    const int y1 = std::min(std::min(static_cast<int>(std::ceil(dy + dh)), c.b), dst.h);
    const float fx = sw / dw, fy = sh / dh;
    for (int y = y0; y < y1; ++y) {
        const float cov = std::max(0.0f, std::min(y + 1.0f, dy + dh) - std::max(static_cast<float>(y), dy));
        float v = std::max(0.0f, std::min((y + 0.5f - dy) * fy - 0.5f, sh - 1.001f));
        const int vy = static_cast<int>(v);
        const uint32_t wy = static_cast<uint32_t>((v - vy) * 256);
        const uint32_t* r0 = src + static_cast<size_t>(vy) * sw;
        const uint32_t* r1 = r0 + sw;
        uint32_t* out = dst.px + static_cast<size_t>(y) * dst.w;
        for (int x = x0; x < x1; ++x) {
            const float covx = std::max(0.0f, std::min(x + 1.0f, dx + dw) - std::max(static_cast<float>(x), dx));
            float u = std::max(0.0f, std::min((x + 0.5f - dx) * fx - 0.5f, sw - 1.001f));
            const int ux = static_cast<int>(u);
            const uint32_t wx = static_cast<uint32_t>((u - ux) * 256);
            const uint32_t top = Fade(r0[ux], 256 - wx) + Fade(r0[ux + 1], wx);
            const uint32_t bot = Fade(r1[ux], 256 - wx) + Fade(r1[ux + 1], wx);
            uint32_t p = Fade(top, 256 - wy) + Fade(bot, wy);
            const uint32_t k = static_cast<uint32_t>(a * std::min(1.0f, cov * covx));
            if (k < 256) p = Fade(p, k);
            if (p) out[x] = Over(out[x], p);
        }
    }
}

// Rectángulo liso con bordes suaves (así se mueve sin dar saltos de un píxel).
static void FillAA(const Canvas& dst, float x, float y, float w, float h, const G::Color& col, float alpha,
                   const Clip& c) {
    if (w <= 0 || h <= 0 || alpha <= 0) return;
    const float ca = col.GetA() / 255.0f * std::min(1.0f, alpha);
    const uint32_t solid = 0xFF000000u | (static_cast<uint32_t>(col.GetR()) << 16) |
                           (static_cast<uint32_t>(col.GetG()) << 8) | col.GetB();
    const int x0 = std::max(std::max(static_cast<int>(std::floor(x)), c.l), 0);
    const int x1 = std::min(std::min(static_cast<int>(std::ceil(x + w)), c.r), dst.w);
    const int y0 = std::max(std::max(static_cast<int>(std::floor(y)), c.t), 0);
    const int y1 = std::min(std::min(static_cast<int>(std::ceil(y + h)), c.b), dst.h);
    for (int yy = y0; yy < y1; ++yy) {
        const float cy = std::min(yy + 1.0f, y + h) - std::max(static_cast<float>(yy), y);
        uint32_t* out = dst.px + static_cast<size_t>(yy) * dst.w;
        for (int xx = x0; xx < x1; ++xx) {
            const float cx = std::min(xx + 1.0f, x + w) - std::max(static_cast<float>(xx), x);
            const uint32_t k = Alpha256(ca * cx * cy);
            if (k) out[xx] = k >= 256 ? solid : Over(out[xx], Fade(solid, k));
        }
    }
}

// Dibuja con GDI+ sobre un trozo transparente nuevo.
static Sprite MakeSprite(int w, int h, const std::function<void(G::Graphics&)>& draw) {
    Sprite s;
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return s;
    s.w = w;
    s.h = h;
    s.px.assign(static_cast<size_t>(w) * h, 0);
    G::Bitmap bmp(w, h, w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(s.px.data()));
    G::Graphics g(&bmp);
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
    g.SetTextRenderingHint(G::TextRenderingHintAntiAliasGridFit);
    draw(g);
    return s;
}

static std::map<std::wstring, Sprite> g_sprites;  // textos e iconos ya dibujados

// Trozo guardado de wU x hU unidades; "draw" dibuja con su esquina en (0, 0).
static const Sprite& Cached(const std::wstring& key, float wU, float hU,
                            const std::function<void(G::Graphics&)>& draw) {
    auto it = g_sprites.find(key);
    if (it != g_sprites.end()) return it->second;
    if (g_sprites.size() > 700) g_sprites.clear();
    return g_sprites[key] = MakeSprite(static_cast<int>(std::ceil(U(wU))), static_cast<int>(std::ceil(U(hU))), draw);
}

static const Sprite& TextSprite(const std::wstring& s, const wchar_t* fam, float size, int style, const G::Color& c,
                                float w, float h, G::StringAlignment align = G::StringAlignmentNear) {
    std::wstring key = L"t" + std::to_wstring(static_cast<int>(size * 10)) + L"," + std::to_wstring(style) + L"," +
                       std::to_wstring(c.GetValue()) + L"," + std::to_wstring(static_cast<int>(w)) + L"," +
                       std::to_wstring(static_cast<int>(h)) + L"," + std::to_wstring(static_cast<int>(align)) + fam +
                       L"|" + s;
    return Cached(key, w, h, [&](G::Graphics& g) { Txt(g, s, fam, size, style, c, 0, 0, w, h, align); });
}

static void BlitU(const Canvas& dst, const Sprite& s, float x, float y, const Clip& c, float alpha = 1.0f) {
    Blit(dst, s, static_cast<int>(std::lround(U(x))), static_cast<int>(std::lround(U(y))), c, alpha);
}

// ---------------------------------------------------------------------------
// Portadas en memoria (llegan ya decodificadas de los hilos de descarga)
// ---------------------------------------------------------------------------
struct CoverEntry {
    std::vector<uint32_t> px;       // kCoverSide x kCoverSide
    std::map<int, Sprite> scaled;   // tamaños ya preparados
    uint64_t used = 0;
};
static std::map<std::string, CoverEntry> g_coverCache;
static std::map<std::string, anim::Value> g_coverFade;  // portadas que están apareciendo
static std::set<std::string> g_coverWaiting;            // se han visto como hueco
static uint64_t g_coverUse = 0;
static uint64_t g_coverStamp = 0;             // cambia con cada portada nueva
static std::set<std::string> g_coverLow;      // traídas por adelantado: las primeras en salir
static std::set<std::string> g_coverPinned;   // las que se están viendo
static std::set<std::string> g_coverFailed;   // no se pudieron bajar
static bool CoverPinned(const std::string& url);  // en app_preload.inc
static const G::Color kHole(255, 30, 58, 134);  // hueco tranquilo mientras llega la portada

static CoverEntry* CoverFind(const std::string& url, ytmwin::Priority priority = ytmwin::Priority::Visible) {
    if (url.empty()) return nullptr;
    auto it = g_coverCache.find(url);
    if (it != g_coverCache.end()) {
        it->second.used = ++g_coverUse;
        return &it->second;
    }
    g_covers.Request(url, priority);
    return nullptr;
}

// Tope de memoria: fuera las que hace más que no se usan (nunca las que se ven).
static void CoverTrim() {
    std::vector<musiccore::CachedCover> items;
    size_t total = 0;
    for (const auto& c : g_coverCache) {
        size_t bytes = c.second.px.size() * 4;
        for (const auto& sp : c.second.scaled) bytes += sp.second.px.size() * 4;
        total += bytes;
        items.push_back(musiccore::CachedCover{c.first, bytes, c.second.used, false});
    }
    if (total <= musiccore::kCoverMemoryCap) return;
    for (auto& i : items) i.pinned = CoverPinned(i.key);
    for (const auto& url : musiccore::PlanCoverEviction(std::move(items), musiccore::kCoverMemoryCap)) {
        g_coverCache.erase(url);
        g_coverFade.erase(url);
    }
}

static void CoverStore(const std::string& url, std::vector<uint32_t>&& px) {
    CoverEntry& e = g_coverCache[url];
    e.px = std::move(px);
    e.scaled.clear();
    e.used = g_coverLow.count(url) && !g_coverWaiting.count(url) ? 1 : ++g_coverUse;
    ++g_coverStamp;
    if (g_coverWaiting.erase(url)) g_coverFade[url] = anim::Value{0.0f, 1.0f};
}

// Portada al tamaño justo, sin GDI+ (así una tanda de portadas nuevas no da tirones).
static const Sprite& CoverSized(CoverEntry& e, int side) {
    auto it = e.scaled.find(side);
    if (it != e.scaled.end()) return it->second;
    constexpr int N = ytmwin::kCoverSide;
    Sprite s;
    s.w = s.h = side;
    s.px.assign(static_cast<size_t>(side) * side, 0);
    if (side * 2 > N) {  // poca diferencia: bilineal
        const Canvas c{s.px.data(), side, side};
        BlitScaled(c, e.px.data(), N, N, 0, 0, static_cast<float>(side), static_cast<float>(side), FullClip(c));
    } else {  // mucho más pequeña: media de cada zona (sin dientes de sierra)
        for (int y = 0; y < side; ++y) {
            const int y0 = y * N / side, y1 = std::max(y0 + 1, (y + 1) * N / side);
            for (int x = 0; x < side; ++x) {
                const int x0 = x * N / side, x1 = std::max(x0 + 1, (x + 1) * N / side);
                uint32_t a = 0, r = 0, g = 0, b = 0;
                for (int v = y0; v < y1; ++v)
                    for (int u = x0; u < x1; ++u) {
                        const uint32_t p = e.px[static_cast<size_t>(v) * N + u];
                        a += p >> 24, r += (p >> 16) & 255, g += (p >> 8) & 255, b += p & 255;
                    }
                const uint32_t n = static_cast<uint32_t>((y1 - y0) * (x1 - x0));
                s.px[static_cast<size_t>(y) * side + x] = (a / n) << 24 | (r / n) << 16 | (g / n) << 8 | (b / n);
            }
        }
    }
    return e.scaled[side] = std::move(s);
}

static bool CoverLoading(const std::string& url);
static void DrawIcon(G::Graphics& g, const std::wstring& glyph, float cx, float cy, float size, const G::Color& c);

// La casilla con nuestra nota, para lo que no tiene portada.
static const Sprite& NoteTile(int side) {
    static std::map<int, Sprite> made;
    auto it = made.find(side);
    if (it != made.end()) return it->second;
    return made[side] = MakeSprite(side, side, [side](G::Graphics& g) {
        G::SolidBrush hole(kHole);
        g.FillRectangle(&hole, 0, 0, side, side);
        const float units = side / U(1);
        DrawIcon(g, L"\uE8D6", units / 2, units / 2, units * 0.55f, kSub);
    });
}

// Portada en la mini pantalla: (x, y, s) en píxeles; "grow" > 1 la agranda desde el centro.
static void ComposeCover(const Canvas& dst, const std::string& url, float x, float y, float s, const Clip& c,
                         float alpha = 1.0f, float grow = 1.0f) {
    const float gs = s * grow, gx = x - (gs - s) / 2, gy = y - (gs - s) / 2;
    CoverEntry* e = CoverFind(url);
    if (!e && !CoverLoading(url)) {
        Blit(dst, NoteTile(std::max(2, static_cast<int>(std::lround(s)))), static_cast<int>(std::lround(x)),
             static_cast<int>(std::lround(y)), c, alpha);
        return;
    }
    auto fade = g_coverFade.find(url);
    const float in = fade == g_coverFade.end() ? 1.0f : fade->second.v;
    if (!e || in < 1.0f) {
        FillAA(dst, gx, gy, gs, gs, kHole, alpha, c);
        if (!e) {
            if (!url.empty()) g_coverWaiting.insert(url);
            return;
        }
    }
    const int side = std::max(2, static_cast<int>(std::lround(s)));
    const Sprite& sp = CoverSized(*e, side);
    if (std::fabs(grow - 1.0f) < 0.002f)
        Blit(dst, sp, static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y)), c, alpha * in);
    else
        BlitScaled(dst, sp.px.data(), sp.w, sp.h, gx, gy, gs, gs, c, alpha * in);
}
