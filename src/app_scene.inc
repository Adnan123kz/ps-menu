// ===========================================================================
// Escena: capas guardadas, movimiento (todo con dt, interrumpible), composición
// de cada fotograma y ventana del panel. Se incluye desde app_main.cpp.
//   g_chrome: lo que no se mueve      g_flat: el panel entero sin marco
//   g_bits:   lo que se ve (g_flat + marco, corrido si el panel está entrando)
// ===========================================================================
static void Setup(G::Graphics& g) {
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
    g.SetTextRenderingHint(G::TextRenderingHintAntiAliasGridFit);
}

static std::wstring g_sigChrome, g_sigL, g_sigR;
static std::wstring g_sigToast, g_sigContent;
static G::Color g_frameFrom;      // el marco de antes, para que cambie suave
static std::vector<uint32_t> g_back;  // el fondo azul y la sombra, dibujados una sola vez
static Sprite g_toastSpr;  // el aviso: va por encima de todo
static int g_toastX = 0, g_toastY = 0;

// Lo que se ve en el pie: si no cambia, no hace falta redibujar.
static std::wstring FooterSig() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    int pct = 0;
    bool charging = false, full = false;
    const bool bat = input::Battery(pct, charging, full);
    return std::to_wstring(t.wHour * 60 + t.wMinute) + L"," + std::to_wstring(bat ? pct : -1) +
           (charging ? L"c" : L"") + (full ? L"f" : L"") + (input::AnyConnected() ? L"m" : L"") +
           (blocker::Enabled() ? L"b" : L"") + (g_avatar ? L"a" : L"") + g_userName + std::to_wstring(g_k) + L"," + std::to_wstring(g_h);
}

static std::wstring ToastText() {
    return !g_toast.empty() && GetTickCount64() < g_toastUntil ? g_toast : std::wstring();
}

static std::wstring ListSig(const std::vector<Entry>& entries, const std::vector<Slot>& slots, float total) {
    std::wstring s = std::to_wstring(total) + L"," + std::to_wstring(g_k) + L"," + std::to_wstring(slots.size());
    for (const auto& e : entries) {
        s += L"|" + std::to_wstring(static_cast<int>(e.kind)) + e.icon + e.label + L"\x1" + e.detail + L"\x1" +
             std::to_wstring(e.value) + (e.on ? L"1" : L"0") + (e.thumb ? L"t" + g_gameIconPath : L"") +
             (e.swatch >= 0 ? L"w" + std::to_wstring(e.swatch) : std::wstring()) + (e.header ? L"h" : L"") + (e.sep ? L"s" : L"") + (e.dim ? L"d" : L"") + (e.lit ? L"l" : L"") + (e.phone ? L"p" : L"") +
             std::to_wstring(e.badges) + e.rec + e.valueText + L"\x1" + e.initial + std::to_wstring(e.dot);
        if (!e.appIcon.empty()) {
            auto icon = g_appIcons.find(e.appIcon);
            s += e.appIcon + (icon != g_appIcons.end() && icon->second ? L"I+" : L"I-");
        }
        if (e.tile) {
            const std::string url = MusicCover();
            s.append(url.begin(), url.end());
            s += g_coverCache.count(url) ? L"T+" : L"T-";
        }
        if (e.cover) {
            s.append(e.image.begin(), e.image.end());
            s += g_coverCache.count(e.image) ? L"+" : (CoverLoading(e.image) ? L"-" : L"x");
        }
    }
    return s;
}

// Una columna en su propio trozo transparente. Si es muy larga (cientos de
// amigos) solo se dibuja el tramo cercano a lo que se ve.
static float g_layLBase = 0, g_layRBase = 0;  // dónde empieza cada trozo dentro de la lista

static bool LongList(float total) { return U(total) > 4000.0f; }
static float WindowBase(float total, float scroll) {
    if (!LongList(total)) return 0;
    const float view = ListBottomU() - kListTopU;
    return std::max(0.0f, (std::floor(scroll / view) - 1.0f) * view);
}

static void RenderList(Sprite& layer, float& base, const std::vector<Entry>& entries, const std::vector<Slot>& slots,
                       float total, float scroll) {
    base = 0;
    if (entries.empty() || slots.empty()) {
        layer = Sprite();
        return;
    }
    base = WindowBase(total, scroll);
    const float height = LongList(total) ? std::min(total - base, 4 * (ListBottomU() - kListTopU)) : total;
    const float x = slots[0].x - kLayerPad, w = slots[0].w + 2 * kLayerPad;
    const float shift = kListTopU - scroll - kLayerPad + base;  // de la pantalla al trozo
    const float extra = 2 * kLayerPad + kSepExtra;
    layer = MakeSprite(static_cast<int>(std::ceil(U(w))),
                       static_cast<int>(std::ceil(U(height + extra))), [&](G::Graphics& g) {
                           g.TranslateTransform(-U(x), 0);
                           for (size_t i = 0; i < entries.size() && i < slots.size(); ++i) {
                               Slot sl = slots[i];
                               sl.y -= shift;
                               if (sl.y + sl.h < -kSepExtra || sl.y > height + extra) continue;
                               DrawEntry(g, entries[i], sl);
                           }
                       });
}

static std::vector<std::pair<std::wstring, std::wstring>> MainHints(Screen& s) {
    std::vector<std::pair<std::wstring, std::wstring>> hints;
    bool root = g_stack.size() == 1;
    if (g_tour.on && s.main) return TourHints();  // la única vez que lleva pistas
    if (s.main) return hints;  // el menú principal va limpio, como en la PS4
    {
        auto& list = ActiveList(s);
        int sel = ActiveSel(s);
        const Entry* cur = (sel >= 0 && sel < static_cast<int>(list.size()) && Selectable(list[sel])) ? &list[sel] : nullptr;
        if (cur) {
            if (cur->kind == Kind::Slider) {
                hints.push_back({L"\u25C0\u25B6", T(lang::S_ADJUST)});
                hints.push_back({L"\u2715", cur->on ? T(lang::S_UNMUTE) : T(lang::S_MUTE)});
            } else if (cur->kind == Kind::Choice) {
                hints.push_back({L"\u25C0\u25B6", T(lang::S_CHANGE)});
            } else if (cur->press) {
                hints.push_back({L"\u2715", cur->crossText.empty() ? std::wstring(T(lang::S_CHOOSE)) : cur->crossText});
            }
            if (cur->square) hints.push_back({L"\u25A1", cur->squareText});
        }
        hints.push_back({L"\u25CB", root ? T(lang::S_CLOSE) : T(lang::S_BACK)});
    }
    return hints;
}

// Fondo azul, borde oscuro y sombra suave hacia el juego.
static void DrawPanelBack(G::Graphics& g) {
    g.Clear(G::Color(0, 0, 0, 0));
    // El fondo no lleva nada que suavizar.
    g.SetSmoothingMode(G::SmoothingModeNone);
    G::SolidBrush bg(kBg);
    g.FillRectangle(&bg, 0.0f, 0.0f, U(kPanelU), static_cast<float>(g_h));
    G::SolidBrush edge(kEdge);
    g.FillRectangle(&edge, U(kPanelU - 3), 0.0f, U(3), static_cast<float>(g_h));
    // El degradado es un poco más largo que la zona pintada y "en espejo":
    // así el último píxel no vuelve a empezar oscuro (eso hacía una línea).
    G::LinearGradientBrush shadow(G::PointF(U(kPanelU) - 1, 0), G::PointF(U(kPanelU + kShadowU) + 2, 0),
                                  G::Color(120, 0, 0, 0), G::Color(0, 0, 0, 0));
    shadow.SetWrapMode(G::WrapModeTileFlipXY);
    g.FillRectangle(&shadow, U(kPanelU), 0.0f, U(kShadowU), static_cast<float>(g_h));
}

// El aviso flota justo encima de la raya del pie (puede tapar un momento la última fila).
static void RenderToast() {
    g_toastSpr = Sprite();
    const std::wstring text = ToastText();
    if (text.empty()) return;
    const float w = 874;
    const bool two = TextW(SymbolSpaced(text), kFontText, 27) > w - 50;
    const float h = two ? 90.0f : 58.0f;
    g_toastX = static_cast<int>(std::lround(U(99)));
    g_toastY = static_cast<int>(std::lround(U(FooterLineU() - h - 6)));
    g_toastSpr = MakeSprite(static_cast<int>(std::ceil(U(w))), static_cast<int>(std::ceil(U(h))), [&](G::Graphics& g) {
        G::GraphicsPath p;
        RoundPath(p, U(1), U(1), U(w - 2), U(h - 2), U(8));
        G::SolidBrush tb(kToastBg);
        g.FillPath(&tb, &p);
        G::Pen tp(kToastLine, U(2));
        g.DrawPath(&tp, &p);
        if (two || SymbolSpaced(text) != text) TxtWrap(g, text, kFontText, 27, kText, 24, 4, w - 48, h - 8);
        else Txt(g, text, kFontText, 27, G::FontStyleRegular, kText, 24, 0, w - 40, h);
    });
}

static void DrawToast(const Canvas& c, const Clip& clip) {
    if (!g_toastSpr.px.empty()) Blit(c, g_toastSpr, g_toastX, g_toastY, clip);
}

// Vuelve a dibujar (solo lo que haya cambiado) las capas guardadas.
static void RenderContent() {
    if (g_stack.empty() || g_w <= 0 || g_h <= 0) return;
    const size_t px = static_cast<size_t>(g_w) * g_h;
    Screen& s = g_stack.back();
    const std::wstring theme = std::to_wstring(g_theme);
    const std::wstring toast = ToastText() + L"#" + theme + L"," + std::to_wstring(g_k) + L"," + std::to_wstring(g_h);
    if (toast != g_sigToast) {
        g_sigToast = toast;
        RenderToast();
        g_compose = true;
    }
    std::wstring sig = theme + L"#" + FooterSig() + L"#" + ToastText() + L"#" + std::to_wstring(g_stack.size()) + s.title;
    std::vector<std::pair<std::wstring, std::wstring>> hints;
    if (s.player) {
        sig += PlayerChromeSig();
        // Lo que se mueve: si no cambia, no se vuelve a juntar.
        const std::wstring now = theme + PlayerContentSig();
        if (now != g_sigContent) {
            g_sigContent = now;
            g_compose = true;
        }
    } else {
        Layout(s);
        hints = MainHints(s);
        for (const auto& h : hints) sig += L"/" + h.first + h.second;
        const std::wstring l = theme + ListSig(s.entries, g_slots, g_totalL) +
                               std::to_wstring(WindowBase(g_totalL, s.scroll));
        if (l != g_sigL) {
            g_sigL = l;
            RenderList(g_layL, g_layLBase, s.entries, g_slots, g_totalL, s.scroll);
            g_compose = true;
        }
        const std::wstring r =
            !s.main ? std::wstring()
            : g_tour.on ? theme + TourSig()
                        : theme + ListSig(s.fly, g_fslots, g_totalR) + std::to_wstring(WindowBase(g_totalR, s.fscroll));
        if (r != g_sigR) {
            g_sigR = r;
            if (s.main && g_tour.on) RenderTourCard(g_layR), g_layRBase = 0;
            else if (s.main) g_layRIsCard = false, RenderList(g_layR, g_layRBase, s.fly, g_fslots, g_totalR, s.fscroll);
            else g_layR = Sprite();
            g_compose = true;
        }
    }
    if (sig == g_sigChrome && g_chrome.size() == px) return;
    g_sigChrome = sig;
    g_compose = true;
    if (g_back.size() != px) {
        g_back.assign(px, 0);
        {  // todas las filas son iguales: se dibuja una y se repite (mucho más rápido)
            G::Bitmap back(g_w, 1, g_w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(g_back.data()));
            G::Graphics gb(&back);
            DrawPanelBack(gb);
        }
        for (int y = 1; y < g_h; ++y)
            memcpy(g_back.data() + static_cast<size_t>(y) * g_w, g_back.data(), static_cast<size_t>(g_w) * 4);
    }
    g_chrome = g_back;
    G::Bitmap bmp(g_w, g_h, g_w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(g_chrome.data()));
    G::Graphics g(&bmp);
    Setup(g);
    if (s.player) {
        RenderPlayer(g);
    } else {
        // Título (y de dónde vienes, si estás más adentro)
        const TypeSizes& t = Type();
        const bool deep = g_stack.size() > 2;
        PathText(g, s.title, kFontTitle, t.title, kText, 99, 116, deep ? 520.0f : 870.0f);
        if (deep) {
            std::wstring crumb;
            for (size_t i = 0; i + 1 < g_stack.size(); ++i) crumb += (i ? L"  ›  " : L"") + g_stack[i].title;
            PathText(g, crumb, kFontLight, 23, kSub, 969, 116, 320, true);
        }
        FillU(g, 0, kHeaderLineU, 969, 2, kLine);
        DrawHintList(g, hints);
    }
    DrawFooter(g);
    G::Status st = g.GetLastStatus();
    if (st != G::Ok) Logf(L"Aviso: GDI+ devolvio el estado %d al dibujar", static_cast<int>(st));
}

// ---------------------------------------------------------------------------
// Marco de selección: rectángulo blanco fino, sin brillo (no cuesta casi nada)
// ---------------------------------------------------------------------------
static G::RectF SelTargetPx() {
    if (g_stack.empty()) return G::RectF(0, 0, 0, 0);
    Screen& s = g_stack.back();
    if (s.player) return PlayerSelPx();
    if (g_tour.on && g_tour.step == 0) return G::RectF(0, 0, 0, 0);  // la bienvenida no señala nada
    bool fly = s.main && s.focus == 1;
    const auto& list = fly ? s.fly : s.entries;
    const auto& slots = fly ? g_fslots : g_slots;
    int sel = fly ? s.fsel : s.sel;
    if (sel < 0 || sel >= static_cast<int>(slots.size()) || sel >= static_cast<int>(list.size()) ||
        !Selectable(list[sel]))
        return G::RectF(0, 0, 0, 0);
    const Slot& sl = slots[sel];
    return G::RectF(U(sl.x), U(sl.y - kFrameGrow), U(sl.w), U(sl.h + 2 * kFrameGrow));
}

static G::RectF CurrentSel() {
    G::RectF r(g_selX.v, g_selY.v, g_selW.v, g_selH.v);
    if (g_pop.v > 0 && !g_reduced && r.Width > 0) r.Inflate(-U(7) * g_pop.v, -U(3) * g_pop.v);
    return r;
}

static RECT OutlineBounds(const G::RectF& r) {
    RECT rc = {0, 0, 0, 0};
    if (r.Width <= 0 || g_selA.v <= 0) return rc;
    rc.left = std::max(0, static_cast<int>(std::floor(r.X)) - 1);
    rc.top = std::max(0, static_cast<int>(std::floor(r.Y)) - 1);
    rc.right = std::min(g_w, static_cast<int>(std::ceil(r.X + r.Width)) + 1);
    rc.bottom = std::min(g_h, static_cast<int>(std::ceil(r.Y + r.Height)) + 1);
    return rc;
}

static void DrawOutline(const Canvas& c, const Clip& clip) {
    const G::RectF r = CurrentSel();
    g_outlineRc = OutlineBounds(r);
    if (r.Width <= 0 || g_selA.v <= 0) return;
    const float t = std::max(2.0f, U(4.0f));
    G::Color white = kFrame;
    if (g_transOn && g_transAll) {  // cambiando de color: el marco también se funde
        const float t = std::max(0.0f, std::min(1.0f, g_trans.v));
        auto mix = [t](BYTE from, BYTE to) { return static_cast<BYTE>(from + (to - from) * t + 0.5f); };
        white = G::Color(255, mix(g_frameFrom.GetR(), kFrame.GetR()), mix(g_frameFrom.GetG(), kFrame.GetG()),
                         mix(g_frameFrom.GetB(), kFrame.GetB()));
    }
    const float a = g_selA.v;
    FillAA(c, r.X, r.Y, r.Width, t, white, a, clip);
    FillAA(c, r.X, r.Y + r.Height - t, r.Width, t, white, a, clip);
    FillAA(c, r.X, r.Y + t, t, r.Height - 2 * t, white, a, clip);
    FillAA(c, r.X + r.Width - t, r.Y + t, t, r.Height - 2 * t, white, a, clip);
}

// Destinos nuevos (lo elegido, desplazamientos...). Se llama al cambiar algo.
static void UpdateTargets() {
    if (g_stack.empty()) return;
    Screen& s = g_stack.back();
    static std::wstring lastScreen;
    static lang::K lastFly = lang::kNone;
    const std::wstring screen = std::to_wstring(g_stack.size()) + s.title;
    const bool newScreen = screen != lastScreen;
    lastScreen = screen;
    if (s.player) {
        PlayerTargets(g_snapScene);
    } else {
        g_scrollL.target = s.scroll;
        g_scrollR.target = s.fscroll;
        if (newScreen || g_snapScene) g_scrollL.Snap(s.scroll);
        if (newScreen || g_snapScene || g_flyKey != lastFly) g_scrollR.Snap(s.fscroll);
        // Otra opción: su columna entra enseguida, sin partir de cero (no parpadea).
        if (g_flyKey != lastFly && !newScreen) g_colFade.v = std::min(g_colFade.v, 0.35f);
        g_colFade.target = 1;
        if (g_snapScene || newScreen) g_colFade.Snap(1);
        g_held.target = s.main && s.focus == 1 ? 1.0f : 0.0f;
        if (g_snapScene || newScreen) g_held.Snap(g_held.target);
    }
    TourInkTargets(g_snapScene);
    lastFly = g_flyKey;

    const G::RectF t = SelTargetPx();
    if (t.Width <= 0) {
        g_selA.target = 0;
    } else {
        const bool jump = g_snapSel || g_selW.v <= 0 || g_selA.v <= 0;
        g_selX.target = t.X;
        g_selY.target = t.Y;
        g_selW.target = t.Width;
        g_selH.target = t.Height;
        if (jump) {
            g_selX.Snap(t.X);
            g_selY.Snap(t.Y);
            g_selW.Snap(t.Width);
            g_selH.Snap(t.Height);
        }
        g_selA.target = 1;
        if (g_snapSel) g_selA.Snap(1);
    }
    g_snapSel = g_snapScene = false;
}

// ¿Queda algo por moverse?
static bool AnyMoving() {
    return g_panel.Moving() || g_selX.Moving() || g_selY.Moving() || g_selW.Moving() || g_selH.Moving() ||
           g_selA.Moving() || g_pop.Moving() || g_scrollL.Moving() || g_scrollR.Moving() || g_colFade.Moving() ||
           g_held.Moving() || TourInkMoving() || g_transOn || !g_coverFade.empty() || PlayerMoving();
}

static bool StepOutline(float dt) {
    const float tau = g_reduced ? 0.0f : anim::kMoveTau;
    bool a = g_selX.Step(dt, tau, 0.4f);
    a |= g_selY.Step(dt, tau, 0.4f);
    a |= g_selW.Step(dt, tau, 0.4f);
    a |= g_selH.Step(dt, tau, 0.4f);
    a |= g_selA.Step(dt, anim::kFadeTau, 0.02f);
    return a;
}

// Mueve todo lo que cambia la imagen (no solo el marco).
static bool StepScene(float dt) {
    const float tau = g_reduced ? 0.0f : anim::kMoveTau;
    bool a = g_scrollL.Step(dt, tau, 0.4f);
    a |= g_scrollR.Step(dt, tau, 0.4f);
    a |= g_colFade.Step(dt, anim::kFadeTau, 0.01f);
    a |= g_held.Step(dt, anim::kFadeTau, 0.02f);
    for (anim::Value& dim : g_tourDim) a |= dim.Step(dt, anim::kFadeTau, 0.02f);
    if (g_transOn) {
        g_trans.Step(dt, anim::kFadeTau, 0.015f);
        if (!g_trans.Moving()) g_transOn = false;
        a = true;
    }
    for (auto it = g_coverFade.begin(); it != g_coverFade.end();) {
        a = true;
        it->second.Step(dt, anim::kCoverTau, 0.03f);
        it = it->second.Moving() ? std::next(it) : g_coverFade.erase(it);
    }
    a |= PlayerStep(dt);
    return a;
}

static uint32_t BgPixel() {  // el azul del fondo, ya premultiplicado
    uint32_t a = kBg.GetA();
    uint32_t r = (kBg.GetR() * a + 127) / 255, gg = (kBg.GetG() * a + 127) / 255, b = (kBg.GetB() * a + 127) / 255;
    return (a << 24) | (r << 16) | (gg << 8) | b;
}

// Columnas del menú principal (o la lista de una pantalla de más adentro).
static void ComposeLists(const Canvas& out) {
    Screen& s = g_stack.back();
    const int top = static_cast<int>(U(kListTopU - 6));
    const int right = static_cast<int>(U(kPanelU));
    // Cada columna se corta donde acaban sus filas enteras.
    const Clip clip{0, top, right, static_cast<int>(std::ceil(U(g_cutL + kFrameGrow)))};
    const Clip clipR{0, top, right, static_cast<int>(std::ceil(U(g_cutR + kFrameGrow)))};
    if (s.main && g_held.v > 0 && s.sel >= 0 && s.sel < static_cast<int>(g_slots.size())) {
        const Slot& sl = g_slots[s.sel];  // la opción cuya columna estás usando
        FillAA(out, U(sl.x), U(sl.y - kFrameGrow + s.scroll - g_scrollL.v), U(sl.w), U(sl.h + 2 * kFrameGrow),
               G::Color(255, kHeld.GetR(), kHeld.GetG(), kHeld.GetB()), g_held.v * kHeld.GetA() / 255.0f, clip);
    }
    const float ox = s.main ? kLeftX - kLayerPad : kRowX - kLayerPad;
    const float ly = kListTopU - kLayerPad - g_scrollL.v + g_layLBase;
    if (s.main && g_stack.size() == 1 && TourInkDimmed()) BlitTourRows(out, s, ox, ly, clip);
    else BlitU(out, g_layL, ox, ly, clip);
    if (s.main) {
        const float slide = g_reduced ? 0.0f : (1 - g_colFade.v) * 18.0f;
        const Clip card{0, top, right, static_cast<int>(U(FooterLineU()))};  // la tarjeta no es una lista
        BlitU(out, g_layR, kRightX - kLayerPad - slide, kListTopU - kLayerPad - g_scrollR.v + g_layRBase,
              g_layRIsCard ? card : clipR, g_colFade.v);
    }
    // Flechitas de "hay más": pequeñas, entre la raya y la primera fila, o bajo la última.
    auto arrow = [&](bool up, float cx, float cut) {
        const float y = up ? kHeaderLineU + 3 : cut + 5;
        const float d = up ? -1.0f : 1.0f, mid = y + 3.5f;
        for (int i = -9; i <= 9; ++i)
            FillAA(out, U(cx + i), U(mid + d * (3.0f - std::abs(i) * 0.7f) - 1.0f), U(1), U(2.5f), kSub, 1,
                   FullClip(out));
    };
    const float lc = s.main ? kLeftX + kLeftW / 2 : kPanelU / 2;
    if (g_moreAbove) arrow(true, lc, g_cutL);
    if (g_moreBelow) arrow(false, lc, g_cutL);
    if (s.main && g_fMoreAbove) arrow(true, kRightX + kRightW / 2, g_cutR);
    if (s.main && g_fMoreBelow) arrow(false, kRightX + kRightW / 2, g_cutR);
}

// Fundido (y pequeño desliz) entre la pantalla de antes y la nueva.
static void BlendTransition() {
    if (!g_transOn || g_prev.size() != g_flat.size()) return;
    const float t = g_trans.v;
    const int dx = g_reduced ? 0 : static_cast<int>(U(48));
    const int offOld = static_cast<int>(std::lround(-g_transDir * dx * t));
    const int offNew = static_cast<int>(std::lround(g_transDir * dx * (1 - t)));
    const uint32_t a = Alpha256(t);
    const int right = g_transAll ? g_w : std::min(g_w, static_cast<int>(U(kPanelU - 4)));
    const int y0 = g_transAll ? 0 : std::max(0, static_cast<int>(U(g_transTopU)));
    const int y1 = g_transAll ? g_h : std::min(g_h, static_cast<int>(U(g_transBottomU)));
    const uint32_t bg = BgPixel();
    static std::vector<uint32_t> row;
    row.resize(right);
    for (int y = y0; y < y1; ++y) {
        const uint32_t* po = g_prev.data() + static_cast<size_t>(y) * g_w;
        uint32_t* out = g_flat.data() + static_cast<size_t>(y) * g_w;
        memcpy(row.data(), out, static_cast<size_t>(right) * 4);
        for (int x = 0; x < right; ++x) {
            const int xo = x - offOld, xn = x - offNew;
            const uint32_t o = (xo >= 0 && xo < right) ? po[xo] : bg;
            const uint32_t n = (xn >= 0 && xn < right) ? row[xn] : bg;
            out[x] = o == n ? o : Fade(o, 256 - a) + Fade(n, a);
        }
    }
}

static void ComposeScene() {
    if (g_stack.empty() || g_chrome.size() != static_cast<size_t>(g_w) * g_h) return;
    g_flat = g_chrome;
    const Canvas out{g_flat.data(), g_w, g_h};
    if (g_stack.back().player) ComposePlayerContent(out);
    else ComposeLists(out);
    BlendTransition();
}

// g_flat + marco (y, si el panel está entrando o saliendo, todo corrido a la izquierda).
static void ComposeBits() {
    if (!g_bits || g_flat.size() != static_cast<size_t>(g_w) * g_h) return;
    memcpy(g_bits, g_flat.data(), g_flat.size() * 4);
    const Canvas out{g_bits, g_w, g_h};
    DrawOutline(out, FullClip(out));
    DrawToast(out, FullClip(out));
    const int shift = g_reduced ? 0
                                : std::min(g_w, static_cast<int>((1 - g_panel.v) *
                                                                 std::min<float>(static_cast<float>(g_w),
                                                                                 U(kPanelU + kShadowU))));
    if (shift > 0)
        for (int y = 0; y < g_h; ++y) {
            uint32_t* row = g_bits + static_cast<size_t>(y) * g_w;
            memmove(row, row + shift, static_cast<size_t>(g_w - shift) * 4);
            memset(row + (g_w - shift), 0, static_cast<size_t>(shift) * 4);
        }
}

// Vuelve a copiar un trozo desde g_flat y repinta el marco encima.
static void RefreshRect(const RECT& r) {
    if (r.right <= r.left || r.bottom <= r.top) return;
    for (int y = r.top; y < r.bottom; ++y)
        memcpy(g_bits + static_cast<size_t>(y) * g_w + r.left, g_flat.data() + static_cast<size_t>(y) * g_w + r.left,
               static_cast<size_t>(r.right - r.left) * 4);
    const Canvas out{g_bits, g_w, g_h};
    DrawOutline(out, Clip{r.left, r.top, r.right, r.bottom});
    DrawToast(out, Clip{r.left, r.top, r.right, r.bottom});
}

// ---------------------------------------------------------------------------
// Color del menú
// ---------------------------------------------------------------------------
// Cambia la paleta y tira todo lo que guarda algún color dentro. Si el menú está a
// la vista, se funde desde lo que se ve ahora (aunque sea a medio cambiar).
static void ApplyTheme(int index) {
    index = theme::Clamp(index);
    if (index == g_theme) return;
    const bool smooth = MenuVisible() && !g_reduced && !g_flat.empty();
    const G::Color frameNow = kFrame;
    const float t = g_transOn && g_transAll ? std::max(0.0f, std::min(1.0f, g_trans.v)) : 1.0f;
    auto mix = [t](BYTE from, BYTE to) { return static_cast<BYTE>(from + (to - from) * t + 0.5f); };
    const G::Color seen(255, mix(g_frameFrom.GetR(), frameNow.GetR()), mix(g_frameFrom.GetG(), frameNow.GetG()),
                        mix(g_frameFrom.GetB(), frameNow.GetB()));
    g_theme = index;
    const theme::Palette p = theme::Make(theme::kThemes[index]);
    kBg = C(p.bg), kLine = C(p.line), kFootLine = C(p.footLine), kEdge = C(p.edge), kText = C(p.text);
    kDim = C(p.dim), kFrame = C(p.frame), kTileBlue = C(p.tile), kSub = C(p.sub), kTrack = C(p.track);
    kGreen = C(p.green), kRed = C(p.red), kAmber = C(p.amber), kToastBg = C(p.toastBg), kToastLine = C(p.toastLine);
    kAvatarBg = C(p.avatar), kSep = C(p.sep), kHeld = C(p.held), kHole = C(p.hole), kSkeleton = C(p.skeleton);
    kGray = C(p.gray), kFill = C(p.fill), kOnTile = C(p.onTile), kOnAvatar = C(p.onAvatar), kOnThumb = C(p.onThumb);
    g_back.clear();
    g_sigChrome.clear();
    g_sigL.clear();
    g_sigR.clear();
    g_sigToast.clear();
    g_sigContent.clear();
    g_sprites.clear();
    g_noteTiles.clear();
    if (smooth) {
        BeginTransition(0, 0, g_Hu, 0);  // solo fundido
        g_transAll = true;
        g_frameFrom = seen;
    }
    g_compose = true;
    MarkDirty();
}

// ---------------------------------------------------------------------------
// Superficie y ventana del panel
// ---------------------------------------------------------------------------
static void EnsureSurface(int w, int h) {
    if (g_memDC && w == g_w && h == g_h) return;
    if (g_memDC) {
        SelectObject(g_memDC, g_oldBmp);
        DeleteObject(g_dib);
        DeleteDC(g_memDC);
        g_memDC = nullptr;
    }
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    g_memDC = CreateCompatibleDC(nullptr);
    void* bits = nullptr;
    g_dib = CreateDIBSection(g_memDC, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!g_dib) Logf(L"ERROR: no se pudo crear la imagen del panel (%dx%d)", w, h);
    g_bits = static_cast<uint32_t*>(bits);
    g_oldBmp = SelectObject(g_memDC, g_dib);
    g_w = w;
    g_h = h;
    g_chrome.clear();
    g_flat.assign(static_cast<size_t>(w) * h, 0);
    g_prev.clear();
    g_sigChrome.clear();
    g_outlineRc = RECT{0, 0, 0, 0};
}

static void ReleaseSurface() {
    if (!g_memDC) return;
    SelectObject(g_memDC, g_oldBmp);
    DeleteObject(g_dib);
    DeleteDC(g_memDC);
    g_memDC = nullptr;
    g_bits = nullptr;
}

static int g_presentFailures = 0;

static void Present(BYTE alpha, int offsetX) {
    if (!g_memDC || !g_overlay) return;
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
    POINT dst = {g_monitor.left + offsetX, g_monitor.top};
    SIZE size = {g_w, g_h};
    POINT src = {0, 0};
    if (!UpdateLayeredWindow(g_overlay, nullptr, &dst, &size, g_memDC, &src, 0, &bf, ULW_ALPHA)) {
        if (g_presentFailures++ < 5)
            Logf(L"ERROR: Windows no dejo dibujar el panel (error %lu)", GetLastError());
    }
}

// Solo actualiza un trozo (el marco, el progreso): mucho más barato que todo.
static void PresentDirty(const RECT& r) {
    if (!g_memDC || !g_overlay) return;
    if (r.right <= r.left || r.bottom <= r.top) return;
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    SIZE size = {g_w, g_h};
    POINT src = {0, 0};
    UPDATELAYEREDWINDOWINFO info = {};
    info.cbSize = sizeof(info);
    info.hdcSrc = g_memDC;
    info.pptSrc = &src;
    info.psize = &size;
    info.pblend = &bf;
    info.dwFlags = ULW_ALPHA;
    info.prcDirty = &r;
    if (!UpdateLayeredWindowIndirect(g_overlay, &info)) Present(255, 0);
}

static BYTE PanelAlpha() {
    if (g_reduced) return static_cast<BYTE>(255 * std::max(0.0f, std::min(1.0f, g_panel.v)));
    if (g_panel.target > 0.5f) return 255;
    return static_cast<BYTE>(255 * std::max(0.0f, std::min(1.0f, g_panel.v / 0.35f)));
}

static void ReadMotionSetting() {
    BOOL on = TRUE;
    if (!SystemParametersInfoW(0x1042 /* SPI_GETCLIENTAREAANIMATION */, 0, &on, 0)) on = TRUE;
    g_reduced = !on;
}

