// ===========================================================================
// Tutorial de la primera vez (se incluye desde app_main.cpp; las reglas están en
// tour_core.h). Es el menú principal de verdad: el marco va de opción en opción y
// en la columna derecha, en vez de las opciones, va una tarjeta.
// ===========================================================================

// Qué señala cada paso (el primero, nada), su título y su texto.
static const lang::K kTourItem[tour::kSteps] = {lang::kNone,      lang::S_CLOSE_APPLICATION, lang::S_SOUND_DEVICES,
                                                lang::S_MUSIC,    lang::S_DESKTOP,           lang::S_PARTY,
                                                lang::S_CAPTURES, lang::S_POWER,             lang::S_CUSTOMIZE};
static const lang::K kTourTitle[tour::kSteps] = {lang::S_TOUR_HELLO, lang::S_CLOSE_APPLICATION, lang::S_SOUND_DEVICES,
                                                 lang::S_MUSIC,      lang::S_TOUR_GAME,         lang::S_PARTY,
                                                 lang::S_CAPTURES,   lang::S_POWER,             lang::S_CUSTOMIZE};
static const lang::K kTourText[tour::kSteps] = {lang::S_TOUR_1, lang::S_TOUR_2, lang::S_TOUR_3,
                                                lang::S_TOUR_4, lang::S_TOUR_5, lang::S_TOUR_6,
                                                lang::S_TOUR_7, lang::S_TOUR_8, lang::S_TOUR_9};
static const float kTourDimInk = 0.45f;  // lo que no se señala

static bool TourSeen() { return sys::GetSetting(L"TutorialVisto", 0) == 1; }

// La fila de la izquierda con esa opción (-1 = ninguna).
static int TourRow(const Screen& s, lang::K id) {
    for (size_t i = 0; i < s.entries.size(); ++i)
        if (s.entries[i].id == id) return static_cast<int>(i);
    return -1;
}

// Pone la selección en la opción del paso y hace entrar la tarjeta.
static void TourSelect() {
    if (g_stack.empty() || !g_stack.back().main) return;
    Screen& s = g_stack.back();
    const int row = TourRow(s, kTourItem[g_tour.step]);
    if (row >= 0) s.sel = row;
    s.focus = 0;
    RebuildFly(s);
    g_colFade.v = std::min(g_colFade.v, 0.35f);
    MarkDirty();
}

// "Ver el tutorial", desde Personalizar.
static void TourStart() {
    if (g_stack.size() != 1) return;
    tour::Start(g_tour);
    g_stack.back().entries = g_stack.back().build();
    g_pendingKey.clear();
    g_toast.clear();
    TourSelect();
    LogLine(L"Tutorial: se ensena otra vez");
}

// El menú de siempre, con el cursor en la casilla del juego.
static void TourLeave() {
    if (g_stack.empty() || !g_stack.back().main) return;
    Screen& s = g_stack.back();
    s.entries = s.build();
    const int row = TourRow(s, lang::S_DESKTOP);
    if (row >= 0) s.sel = row;
    s.focus = 0;
    RebuildFly(s);
    MarkDirty();
}

static void TourPress(tour::Press press) {
    snd::Press one;
    const tour::Out out = tour::Apply(g_tour, press);
    // Con PS, el estado ya se ha quitado antes de llegar aquí si el menú se cerró.
    if (tour::CountsAsSeen(out)) {
        sys::SetSetting(L"TutorialVisto", 1);
        g_tourAuto.done = true;
        LogLine(out == tour::Out::Finished ? L"Tutorial: terminado" : L"Tutorial: saltado");
    }
    switch (out) {
        case tour::Out::Moved:
            snd::Play(snd::Move);
            g_bumped = false;
            TourSelect();
            break;
        case tour::Out::Bumped: BumpSound(); break;
        case tour::Out::Finished:
            PressDip();
            snd::Play(snd::Section);
            TourLeave();
            break;
        case tour::Out::Skipped:
            snd::Play(snd::Menu);
            TourLeave();
            break;
        case tour::Out::SkippedClose:  // el menú ya se está cerrando: no se redibuja
        case tour::Out::None: break;
    }
}

static void TourButtons(uint32_t pressed) {
    g_bumped = false;
    // De uno en uno: con dos botones a la vez no se salta nada sin querer.
    if (pressed & input::Circle) TourPress(tour::Press::Skip);
    else if (pressed & input::Cross) TourPress(tour::Press::Confirm);
    else if (pressed & (input::Right | input::Down)) TourPress(tour::Press::Next);
    else if (pressed & (input::Left | input::Up)) TourPress(tour::Press::Prev);
}

// Se reabre a medio cerrar y ya se había saltado con PS: fuera la tarjeta.
static void TourReopened() {
    if (g_tour.on || g_stack.size() != 1) return;
    const Screen& s = g_stack.back();
    if (s.fly.empty() && s.sel >= 0 && s.sel < static_cast<int>(s.entries.size()) && s.entries[s.sel].flyout)
        TourLeave();
}

// ¿Lo de delante tapa su monitor entero? (un juego o un vídeo: no se interrumpe)
static bool FrontIsFullscreen(HWND front) {
    if (!front) return true;  // no se sabe qué hay: mejor esperar
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&state)) &&
        (state == QUNS_BUSY || state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_PRESENTATION_MODE))
        return true;
    if (sys::IsShellWindow(front) || front == GetDesktopWindow()) return false;
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    RECT r;
    if (!GetWindowRect(front, &r) || !GetMonitorInfoW(MonitorFromWindow(front, MONITOR_DEFAULTTONEAREST), &mi))
        return false;
    return r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top && r.right >= mi.rcMonitor.right &&
           r.bottom >= mi.rcMonitor.bottom;
}

// Una vez por arranque, sin haberlo visto y con un DualSense puesto: se abre solo.
static void TickAutoTour(ULONGLONG now) {
    if (g_tourAuto.done || g_anim != Anim::Hidden || g_afterClose) return;
    if (!tour::Due(g_tourAuto, now, input::DualSenseConnected())) return;
    const HWND front = GetForegroundWindow();
    wchar_t cls[16] = L"";
    if (front) GetClassNameW(front, cls, 16);
    tour::Around around;
    around.installing = g_driverSetup || g_musicSetup;
    around.installerInFront = wcscmp(cls, L"#32770") == 0;
    around.fullscreen = FrontIsFullscreen(front);
    if (!tour::MayOpen(around)) return;
    around.rebootPending = DriversWaitReboot();  // lo último: pregunta a los drivers
    if (!tour::MayOpen(around)) return;
    LogLine(L"Tutorial: el menu se abre solo");
    OpenMenu();
}

// ---------------------------------------------------------------------------
// Dibujo
// ---------------------------------------------------------------------------
static std::vector<std::pair<std::wstring, std::wstring>> TourHints() {
    if (tour::Last(g_tour)) return {{L"\u2715", T(lang::S_TOUR_START)}};
    return {{L"\u2715", T(lang::S_TOUR_NEXT)}, {L"\u25CB", T(lang::S_TOUR_SKIP)}};
}

static std::wstring TourSig() {
    return L"tour" + std::to_wstring(g_tour.step) + L"," + std::to_wstring(lang::Current()) + L"," +
           std::to_wstring(g_k);
}

// Parte un texto en líneas que caben en "w" (los botones ✕ ○ cuentan con su hueco).
static std::vector<std::wstring> WrapLines(const std::wstring& text, const wchar_t* fam, float size, float w) {
    std::vector<std::wstring> lines;
    std::wstring line;
    size_t from = 0;
    while (from < text.size()) {
        size_t end = text.find(L' ', from);
        if (end == std::wstring::npos) end = text.size();
        const std::wstring word = text.substr(from, end - from);
        from = end + 1;
        const std::wstring both = line.empty() ? word : line + L" " + word;
        if (!line.empty() && TextW(SymbolSpaced(both), fam, size) > w) {
            lines.push_back(line);
            line = word;
        } else {
            line = both;
        }
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

// La tarjeta: contador, título, texto y los nueve puntos. Siempre a la misma altura.
static void RenderTourCard(Sprite& card) {
    const float pad = kLayerPad, x = pad + 16, w = kRightW - 16;
    const float kTitle = 34, kBody = 26, kTitleLine = 44, kBodyLine = 37;
    const std::vector<std::wstring> title = WrapLines(T(kTourTitle[g_tour.step]), kFontLight, kTitle, w - 6);
    const std::vector<std::wstring> body = WrapLines(T(kTourText[g_tour.step]), kFontText, kBody, w - 6);
#ifdef PSMENU_TEST_FIT
    if (title.size() > 2 || body.size() > 5) FitCut(T(kTourText[g_tour.step]));
#endif
    const float height = 640;
    g_layRIsCard = true;
    card = MakeSprite(static_cast<int>(std::ceil(U(kRightW + 2 * pad))), static_cast<int>(std::ceil(U(height))),
                      [&](G::Graphics& g) {
        float y = pad + 8;
        Txt(g, T(lang::S_TOUR_COUNT, {std::to_wstring(g_tour.step + 1), std::to_wstring(tour::kSteps)}), kFontText, 22,
            G::FontStyleRegular, kSub, x, y, w, 32);
        y += 42;
        for (size_t i = 0; i < title.size() && i < 2; ++i, y += kTitleLine)
            TxtWrap(g, title[i], kFontLight, kTitle, kText, x, y, w + 8, kTitleLine + 6);
        y += 14;
        for (size_t i = 0; i < body.size() && i < 5; ++i, y += kBodyLine)
            TxtWrap(g, body[i], kFontText, kBody, kText, x, y, w + 8, kBodyLine + 4);
        // Los puntos, debajo de cinco líneas: no bailan de un paso a otro.
        const float dy = std::max(y + 30, pad + 8 + 42 + kTitleLine + 14 + 5 * kBodyLine + 30);
        G::SolidBrush full(kFill);
        G::Pen ring(kSub, U(2));
        for (int i = 0; i < tour::kSteps; ++i) {
            const float dx = x + 8 + i * 28.0f;
            if (i == g_tour.step) g.FillEllipse(&full, U(dx - 7), U(dy - 7), U(14), U(14));
            else g.DrawEllipse(&ring, U(dx - 5), U(dy - 5), U(10), U(10));
        }
    });
}

// Tinta de cada fila de la izquierda: entera la señalada, apagadas las demás.
// g_tourDim: 0 = entera, 1 = apagada.
static void TourInkTargets(bool snap) {
    for (int i = 0; i < 16; ++i) {
        const bool picked = !g_stack.empty() && g_tour.step > 0 && i == g_stack.back().sel;
        const float to = g_tour.on && !picked ? 1.0f : 0.0f;
        if (snap) g_tourDim[i].Snap(to);
        else g_tourDim[i].target = to;
    }
}
static bool TourInkMoving() {
    for (const anim::Value& dim : g_tourDim)
        if (dim.Moving()) return true;
    return false;
}
static bool TourInkDimmed() {
    for (const anim::Value& dim : g_tourDim)
        if (dim.v > 0.001f) return true;
    return false;
}

// La columna izquierda, fila a fila, cada una con su tinta.
static void BlitTourRows(const Canvas& out, const Screen& s, float x, float y, const Clip& clip) {
    const size_t n = std::min<size_t>(g_slots.size(), 16);
    for (size_t i = 0; i < n; ++i) {
        Clip row = clip;
        const float move = s.scroll - g_scrollL.v;
        if (i > 0) row.t = std::max(clip.t, static_cast<int>(std::lround(U(g_slots[i].y - kFrameGrow + move))));
        if (i + 1 < n)
            row.b = std::min(clip.b, static_cast<int>(std::lround(U(g_slots[i + 1].y - kFrameGrow + move))));
        BlitU(out, g_layL, x, y, row, 1.0f - (1.0f - kTourDimInk) * g_tourDim[i].v);
    }
}
