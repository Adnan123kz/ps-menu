// ===========================================================================
// Mini YouTube Music dentro del panel (se incluye desde app_main.cpp)
// Cabecera con pestañas, filas de portadas y barra de "sonando ahora".
// La navegación (filas, columnas, desplazamiento) está en ytm_view.cpp.
// ===========================================================================
enum class Mini { Content, Connecting, Loading, Error, SignIn, SigningIn, NotInstalled, Empty };
static const wchar_t* const kMiniName[] = {L"contenido",  L"conectando",     L"cargando",      L"error",
                                           L"sin sesion", L"iniciando sesion", L"no instalado", L"vacio"};
static std::wstring TabName(int i) {
    static const lang::K names[ytmview::kTabs] = {lang::S_TAB_HOME, lang::S_TAB_TOP, lang::S_TAB_PLAYLISTS, lang::S_TAB_QUEUE};
    return T(names[i]);
}

// Un sitio de la pantalla: una pestaña o el contenido de una playlist, álbum o artista.
struct Place {
    std::string key;    // "home", "charts", "library", "queue" o el identificador
    std::string title;  // solo en los detalles
    std::string img;
    ytmview::Focus focus;
    ytmview::Anchor anchor;  // lo elegido, para no perderlo al llegar datos nuevos
    std::vector<float> rowScroll;
    float scroll = 0;
    bool placed = false;  // en la cola: ya se ha ido a la canción que suena
};

static ytmview::Tab g_tab = ytmview::Tab::Home;
static Place g_tabPlace[ytmview::kTabs] = {{"home", "", "", {}, {}, {}, 0, false},
                                           {"charts", "", "", {}, {}, {}, 0, false},
                                           {"library", "", "", {}, {}, {}, 0, false},
                                           {"queue", "", "", {}, {}, {}, 0, false}};
static std::vector<Place> g_details;
static std::vector<ytmview::Row> g_rows;  // copia propia: nunca apunta a los datos del cliente
static Mini g_mini = Mini::Connecting;
static std::wstring g_miniText;
static float g_rowsOffset = 0;  // hueco encima de las filas (para los mensajes)
// Cada sitio se enseña de golpe, cuando sus portadas a la vista están listas.
static std::string g_gateFor;  // sitio del que se está esperando
static double g_gateStart = 0;
static bool g_gateOpen = false, g_gated = false;
constexpr double kGateMs = 1200;
static void PreloadCoverDone(const std::string& url, bool ok);  // en app_preload.inc
static std::string PlaceId();
static void PlayerTransition(int dir, bool slide);
static void ViewCovers(std::vector<std::string>& visible, std::vector<std::string>& soon);
static bool g_miniBar = false;  // la barra de abajo se puede usar
static std::string g_miniSig;
static std::map<std::string, uint64_t> g_pageLogged;

static const float kMiniTopU = 116.0f;
static float MiniBarTopU() { return g_Hu - 322.0f; }
static const float kBarX = 490.0f, kBarStep = 68.0f;  // botones de la barra de abajo
static float MiniBottomU() { return MiniBarTopU() - 8.0f; }

static Place& CurPlace() { return g_details.empty() ? g_tabPlace[static_cast<int>(g_tab)] : g_details.back(); }
static bool PlayerOnTop() { return !g_stack.empty() && g_stack.back().player; }

static ytmview::Row ButtonRow(const wchar_t* code, const char* label) {
    ytmview::Row r;
    r.type = ytmview::RowType::Button;
    ytm::Item item;
    item.title = label;
    item.video.assign(code, code + std::wcslen(code));  // qué hace el botón
    r.items.push_back(item);
    return r;
}

static void PlayerState(Mini state, const std::wstring& text) {
    g_mini = state;
    g_miniText = text;
    g_rowsOffset = 190;
}

// Decide qué se ve y monta las filas del sitio actual.
static void PlayerFill(std::vector<ytmview::Row>& rows, ULONGLONG now) {
    Place& p = CurPlace();
    g_mini = Mini::Content;
    g_miniText.clear();
    g_rowsOffset = 0;
    g_miniBar = false;
    if (!g_pear.Started() && PearPath().empty()) {
        if (g_pearSetup == PearSetup::Running) {
            PlayerState(Mini::NotInstalled, T(lang::S_INSTALLING_YTM));
            return;
        }
        PlayerState(Mini::NotInstalled, g_pearSetup == PearSetup::Failed
                                            ? T(g_pearSetupWhy)
                                            : std::wstring(T(lang::S_NEED_PEAR)));
        rows.push_back(ButtonRow(L"install", lang::Utf8(lang::S_INSTALL_YTM)));
        if (g_pearSetup == PearSetup::Failed) rows.push_back(ButtonRow(L"download", lang::Utf8(lang::S_OPEN_PAGE)));
        return;
    }
    // Recién instalado desde aquí: lo siguiente es iniciar sesión.
    if (g_pearSetup == PearSetup::Done && !g_pear.Started() && !g_startAt && g_engineError.empty() &&
        sys::GetSetting(L"YtmSesion", 0) != 1) {
        PlayerState(Mini::SignIn, T(lang::S_NOT_SIGNED));
        rows.push_back(ButtonRow(L"signin", lang::Utf8(lang::S_SIGN_IN)));
        return;
    }
    if (g_signIn) {
        PlayerState(Mini::SigningIn, T(lang::S_SIGN_IN_WINDOW));
        rows.push_back(ButtonRow(L"signin", lang::Utf8(lang::S_SEE_WINDOW)));
        return;
    }
    if (!g_pear.Started()) {
        if (g_startAt) {
            PlayerState(Mini::Connecting, T(lang::S_CONNECTING_YTM));
            return;
        }
        PlayerState(Mini::Error, g_engineError.empty() ? T(lang::S_YTM_CLOSED) : g_engineError);
        rows.push_back(ButtonRow(L"retry", lang::Utf8(lang::S_RETRY)));
        return;
    }
    if (g_ytm.status() != ytm::Status::Ready) {
        if (g_waitingSince && now - g_waitingSince > 45000) {
            PlayerState(Mini::Error, T(lang::S_NO_CONNECT));
            rows.push_back(ButtonRow(L"retry", lang::Utf8(lang::S_RETRY)));
            rows.push_back(ButtonRow(L"signin", lang::Utf8(lang::S_SIGN_IN)));
        } else {
            PlayerState(Mini::Connecting, T(lang::S_CONNECTING_YTM));
        }
        return;
    }
    g_miniBar = true;
    if (!g_ytm.state().logged) {
        // Mientras la página carga puede decir "sin sesión" un momento: se espera un poco.
        if (g_notLoggedSince && now - g_notLoggedSince > 5000) {
            PlayerState(Mini::SignIn, T(lang::S_NOT_SIGNED));
            rows.push_back(ButtonRow(L"signin", lang::Utf8(lang::S_SIGN_IN)));
        } else {
            PlayerState(Mini::Connecting, T(lang::S_CONNECTING_YTM));
        }
        return;
    }
    const bool detail = !g_details.empty();
    if (detail) {
        ytmview::Row head;
        head.type = ytmview::RowType::DetailHead;
        head.title = p.title;
        ytm::Item item;
        item.title = p.title;
        item.img = p.img;
        item.video = "playall";
        if (p.key.rfind("VL", 0) == 0) head.items.push_back(item);  // lang::Utf8(lang::S_PLAY_ALL)
        rows.push_back(head);
    }
    const ytm::Page* page = g_ytm.Get(p.key);
    if (!page || (page->sections.empty() && (page->loading || !page->at))) {
        g_mini = Mini::Loading;
        return;
    }
    if (!page->error.empty() && page->sections.empty()) {
        g_mini = Mini::Error;
        g_miniText = Wide(page->error);
        if (!detail) g_rowsOffset = 190;
        rows.push_back(ButtonRow(L"reload", lang::Utf8(lang::S_RETRY)));
        return;
    }
    std::vector<ytmview::Row> body;
    if (detail) {
        body = ytmview::Detail(page->sections);
    } else if (g_tab == ytmview::Tab::Home || g_tab == ytmview::Tab::Top) {
        body = ytmview::Carousels(page->sections);
    } else if (g_tab == ytmview::Tab::Playlists) {
        ytm::Item liked;
        liked.title = lang::Utf8(lang::S_LIKED_SONGS);
        liked.sub = lang::Utf8(lang::S_AUTO_PLAYLIST);
        liked.browse = "VLLM";
        body = ytmview::PlaylistGrid(page->sections, liked);
    } else {
        body = ytmview::Songs(page->sections);
    }
    if (body.empty()) {
        g_mini = Mini::Empty;
        g_miniText = g_tab == ytmview::Tab::Queue && !detail ? T(lang::S_QUEUE_EMPTY)
                                                             : T(lang::S_NOTHING_HERE);
        if (!detail) g_rowsOffset = 190;
        rows.push_back(ButtonRow(L"reload", lang::Utf8(lang::S_RELOAD)));
        return;
    }
    for (auto& r : body) rows.push_back(std::move(r));
}

// Deja a la vista lo elegido.
static void PlayerScroll() {
    Place& p = CurPlace();
    if (!g_rows.empty()) p.rowScroll.resize(g_rows.size(), 0.0f);  // vacío: se recuerda lo que había
    const float before = p.scroll;
    bool moved = false;
    for (size_t i = 0; i < g_rows.size(); ++i) {
        float s = std::max(0.0f, std::min(p.rowScroll[i], ytmview::MaxRowScroll(g_rows[i])));
        if (!p.focus.bar && static_cast<int>(i) == p.focus.row) s = ytmview::ScrollRow(g_rows[i], p.focus.col, s);
        if (std::fabs(s - p.rowScroll[i]) > 0.5f) moved = true;
        p.rowScroll[i] = s;
    }
    const float view = MiniBottomU() - kMiniTopU - g_rowsOffset;
    if (!g_rows.empty()) p.scroll = ytmview::ScrollList(g_rows, p.focus.bar ? -1 : p.focus.row, p.scroll, view);
    if (moved || std::fabs(before - p.scroll) > 0.5f) g_snapSel = true;
}

static void PlayerRemember() {
    Place& p = CurPlace();
    if (g_mini != Mini::Content || p.focus.bar) return;
    ytmview::Anchor a = ytmview::MakeAnchor(g_rows, p.focus);
    if (!a.key.empty()) p.anchor = a;
}

// Todo lo que se ve, en una cadena: si no cambia, no se vuelve a dibujar.
static std::string PlayerSignature() {
    std::string s = std::to_string(static_cast<int>(g_mini)) + (g_miniBar ? "b" : "-");
    for (wchar_t c : g_miniText) s += std::to_string(static_cast<int>(c)) + ",";
    for (const auto& r : g_rows) {
        s += "|" + std::to_string(static_cast<int>(r.type)) + r.title;
        for (const auto& i : r.items)
            s += ";" + ytmview::ItemKey(i) + i.title + i.sub + i.img + (i.selected ? "*" : "");
    }
    const ytm::State& st = g_ytm.state();
    // El segundo actual no entra: la barra de progreso se repinta sola, sin redibujar nada más.
    s += "#" + st.video + st.title + st.artist + st.img + st.like + st.repeat + (st.playing ? "p" : "") +
         (st.muted ? "m" : "") + (st.playing ? "" : "@" + std::to_string(st.time)) + "/" + std::to_string(st.dur) + "v" +
         std::to_string(st.volume);
    return s;
}

// Qué hay en las filas (para saber si un refresco ha cambiado algo).
static std::string RowsKey(const std::vector<ytmview::Row>& rows) {
    std::string s;
    for (const auto& r : rows) {
        s += "|" + r.title;
        for (const auto& i : r.items) s += ";" + ytmview::ItemKey(i);
    }
    return s;
}

static void PlayerRefresh(ULONGLONG now) {
    Place& p = CurPlace();
    std::vector<ytmview::Row> rows;
    const Mini before = g_mini;
    PlayerFill(rows, now);
    const std::string place = PlaceId();
    if (place != g_gateFor) {
        g_gateFor = place;
        g_gateStart = NowMs();
        g_gateOpen = g_gated = false;
    }
    // Refresco con cambios de algo que ya se ve: lo elegido no se mueve de su sitio.
    const bool refreshed = g_gateOpen && before == Mini::Content && g_mini == Mini::Content && p.key != "queue" &&
                           !p.focus.bar && RowsKey(rows) != RowsKey(g_rows);
    float onScreen = 0;
    std::map<std::string, float> sideScroll;
    if (refreshed) {
        onScreen = ytmview::RowTop(g_rows, p.focus.row) - p.scroll;
        for (size_t i = 0; i < g_rows.size() && i < p.rowScroll.size(); ++i) sideScroll[g_rows[i].title] = p.rowScroll[i];
    }
    g_rows = std::move(rows);
    if (g_mini == Mini::Content) {
        ytmview::Restore(g_rows, p.anchor, p.focus);
        if (!p.placed && p.key == "queue") {  // la cola empieza en la canción que suena
            for (size_t i = 0; i < g_rows.size(); ++i)
                if (!g_rows[i].items.empty() && g_rows[i].items[0].selected) p.focus.row = static_cast<int>(i);
        }
        p.placed = true;
    }
    ytmview::Clamp(g_rows, p.focus, g_miniBar);
    PlayerRemember();
    if (refreshed) {
        p.rowScroll.assign(g_rows.size(), 0.0f);
        for (size_t i = 0; i < g_rows.size(); ++i) p.rowScroll[i] = sideScroll[g_rows[i].title];
        p.scroll = std::max(0.0f, ytmview::RowTop(g_rows, p.focus.row) - onScreen);
        PlayerTransition(0, false);  // un fundido, sin saltos
    }
    if (g_mini == Mini::Content && !g_gateOpen) {
        PlayerScroll();
        std::vector<std::string> visible, soon;
        ViewCovers(visible, soon);
        bool ready = true;
        for (const auto& url : visible)
            if (ytmwin::Downloader::Allowed(url) && !g_coverCache.count(url) && !g_coverFailed.count(url)) ready = false;
        if (!ready && NowMs() - g_gateStart < kGateMs) {  // aún no: huecos tranquilos
            for (const auto& url : visible) CoverFind(url, ytmwin::Priority::Visible);
            for (const auto& url : soon) CoverFind(url, ytmwin::Priority::Near);
            g_gated = true;
            g_mini = Mini::Loading;
            g_rows.clear();
        } else {
            if (g_gated) {  // todo junto, con un solo fundido
                PlayerTransition(0, false);
                for (const auto& url : visible) {
                    g_coverFade.erase(url);
                    g_coverWaiting.erase(url);
                }
            }
            g_gateOpen = true;
            g_gated = false;
        }
    }
    const std::string sig = PlayerSignature();
    if (sig != g_miniSig) {
        g_miniSig = sig;
        PlayerScroll();
        MarkDirty();
    }
    if (before != g_mini) LogLine(std::wstring(L"Musica: pantalla: ") + kMiniName[static_cast<int>(g_mini)]);
}

static void NoteTime();

// Nombre corto de una página para el registro (sin títulos ni datos de la cuenta).
static std::wstring PageKind(const std::string& key) {
    if (key == "home") return T(lang::S_TAB_HOME);
    if (key == "charts") return T(lang::S_TAB_TOP);
    if (key == "library") return T(lang::S_TAB_PLAYLISTS);
    if (key == "queue") return T(lang::S_TAB_QUEUE);
    if (key.rfind("VL", 0) == 0) return L"de una playlist";
    if (key.rfind("MPRE", 0) == 0) return L"de un album";
    return L"de un artista u otra";
}

static void PlayerTick(ULONGLONG now) {
    if (!MenuVisible() || !PlayerOnTop()) return;
    NoteTime();
    const std::string key = CurPlace().key;
    if (g_pear.Started() && g_ytm.status() == ytm::Status::Ready && g_ytm.state().logged) {
        g_ytm.Load(key);
        const ytm::Page* page = g_ytm.Get(key);
        if (page && page->at && !page->loading && g_pageLogged[key] != page->at) {
            const bool first = !g_pageLogged[key];
            g_pageLogged[key] = page->at;
            size_t items = 0;
            for (const auto& s : page->sections) items += s.items.size();
            if (!page->error.empty())
                LogLine(L"Musica: ERROR en la pagina " + lang::ForLog(PageKind(key)) + L": " + lang::ForLog(Wide(page->error)));
            else if (first || key != "queue")  // la cola se pide cada poco: solo la primera vez
                Logf(L"Musica: pagina %ls cargada: %d apartados, %d elementos", lang::ForLog(PageKind(key)).c_str(),
                     static_cast<int>(page->sections.size()), static_cast<int>(items));
        }
    }
    static ULONGLONG last = 0;
    static uint64_t seen = 0;
    if (g_ytm.revision() != seen || now - last >= 500 || g_gated) {
        seen = g_ytm.revision();
        last = now;
        PlayerRefresh(now);
    }
}

static void PushPlayer() {
    Push(L"YouTube Music", [] { return std::vector<Entry>(); }, false);
    if (g_stack.empty()) return;
    g_stack.back().player = true;
    g_miniSig.clear();
    PlayerRefresh(GetTickCount64());
    PlayerScroll();
}

// ---------------------------------------------------------------------------
// Dibujo
// ---------------------------------------------------------------------------
// Zona (en unidades) de lo elegido; false si no hay nada.
static bool PlayerSelU(float& x, float& y, float& w, float& h) {
    const Place& p = CurPlace();
    if (p.focus.bar) {
        const float top = MiniBarTopU();
        if (p.focus.adjust) {
            x = 34, y = top + 104, w = 935, h = 46;
        } else {
            x = kBarX + p.focus.button * kBarStep, y = top + 22, w = 64, h = 64;
        }
        return true;
    }
    const int r = p.focus.row;
    if (r < 0 || r >= static_cast<int>(g_rows.size()) || p.focus.col < 0 ||
        p.focus.col >= ytmview::CellCount(g_rows[r]))
        return false;
    const float scroll = r < static_cast<int>(p.rowScroll.size()) ? p.rowScroll[r] : 0.0f;
    const ytmview::Rect c = ytmview::Cell(g_rows[r], p.focus.col, scroll);
    x = c.x, w = c.w, h = c.h;
    y = kMiniTopU + g_rowsOffset + ytmview::RowTop(g_rows, r) - p.scroll + c.y;
    if (g_rows[r].type == ytmview::RowType::Carousel || g_rows[r].type == ytmview::RowType::Grid) {
        x -= 9, y -= 9, w += 18, h += 12;
    } else if (g_rows[r].type == ytmview::RowType::Song) {
        x -= 6, y += 2, w += 12, h -= 4;
    }
    return true;
}

static G::RectF PlayerSelPx() {
    float x, y, w, h;
    if (!PlayerSelU(x, y, w, h)) return G::RectF(0, 0, 0, 0);
    return G::RectF(U(x), U(y), U(w), U(h));
}

// ---------------------------------------------------------------------------
// Movimiento de la mini pantalla (todo interrumpible; ver anim.h)
// ---------------------------------------------------------------------------
constexpr float kGrow = 1.05f;  // la portada elegida crece un poco

static std::vector<anim::Value> g_rowAnim;  // desplazamiento lateral de cada fila
static anim::Value g_vAnim;                 // desplazamiento vertical
static std::map<int, anim::Value> g_tileScale;
static anim::Value g_tabX, g_tabW;          // raya de la pestaña
static anim::Value g_barMix;                // cambio de canción en la barra
static anim::Value g_playMix;               // 0 = icono de play, 1 = de pausa
static anim::Value g_playPop, g_likePop;    // rebotes de los botones
static std::string g_shownPlace;

struct BarSong {
    std::string video, img, like;
    std::wstring title, artist;
};
static BarSong g_songNow, g_songOld;
static int g_timeBase = 0, g_timeSeen = -1;  // segundo que dijo el motor...
static ULONGLONG g_timeAt = 0;               // ...y cuándo, para avanzar suave entre medias

static void NoteTime() {
    const ytm::State& s = g_ytm.state();
    if (s.time != g_timeSeen) {
        g_timeSeen = g_timeBase = s.time;
        g_timeAt = GetTickCount64();
    }
}

static float ShownTime() {
    const ytm::State& s = g_ytm.state();
    float t = static_cast<float>(g_timeBase);
    if (s.playing) t += std::min(1.5f, (GetTickCount64() - g_timeAt) / 1000.0f);
    return std::min(t, static_cast<float>(s.dur));
}

static std::string PlaceId() {
    return std::to_string(static_cast<int>(g_tab)) + "/" + std::to_string(g_details.size()) + "/" + CurPlace().key;
}

static void TabLayout(float x[ytmview::kTabs], float w[ytmview::kTabs]) {
    float total = 0;
    for (int i = 0; i < ytmview::kTabs; ++i) {
        w[i] = MeasureU(Measurer(), TabName(i), kFontText, 29, G::FontStyleBold) + 6;
        total += w[i];
    }
    const float left = 388, right = 910;
    const float gap = (right - left - total) / (ytmview::kTabs - 1);
    float at = left;
    for (int i = 0; i < ytmview::kTabs; ++i) {
        x[i] = at;
        at += w[i] + gap;
    }
}

// --- Cuánto tardan las portadas de cada página (una línea en el registro) ---
struct CoverStat {
    std::string id;
    std::wstring page;
    std::set<std::string> want;
    int memory = 0, disk = 0, net = 0, failed = 0;
    double start = 0;
    bool logged = true;
};
static CoverStat g_stat;

static void StatLog() {
    if (g_stat.logged || !g_stat.want.empty()) return;
    g_stat.logged = true;
    Logf(L"Musica: portadas de %ls: %d en memoria, %d de disco, %d de internet, %d fallidas; visibles listas en %d ms",
         g_stat.page.c_str(), g_stat.memory, g_stat.disk, g_stat.net, g_stat.failed,
         static_cast<int>(NowMs() - g_stat.start));
}

static void StatCover(const std::string& url, ytmwin::Source source) {
    if (!g_stat.want.erase(url)) return;
    if (source == ytmwin::Source::Disk) ++g_stat.disk;
    else if (source == ytmwin::Source::Network) ++g_stat.net;
    else ++g_stat.failed;
    StatLog();
}

// Las portadas que se ven y las que se van a ver enseguida.
static void ViewCovers(std::vector<std::string>& visible, std::vector<std::string>& soon) {
    const Place& p = CurPlace();
    const float view = MiniBottomU() - kMiniTopU - g_rowsOffset;
    int after = 0;  // filas por debajo de la vista
    for (size_t i = 0; i < g_rows.size(); ++i) {
        const ytmview::Row& r = g_rows[i];
        const float y = ytmview::RowTop(g_rows, static_cast<int>(i)) - p.scroll;
        const bool above = y + ytmview::RowHeight(r) < 0;
        if (above && y + ytmview::RowHeight(r) < -view) continue;
        const bool below = y > view;
        if (below && ++after > 6) break;
        const float scroll = i < p.rowScroll.size() ? p.rowScroll[i] : 0.0f;
        const bool songs = r.type == ytmview::RowType::Song;
        for (int c = 0; c < static_cast<int>(r.items.size()); ++c) {
            const ytmview::Rect cell = ytmview::Cell(r, songs ? 0 : c, scroll);
            const bool shown = cell.x + cell.w >= 30 && cell.x <= 975;
            const int ahead = static_cast<int>(i) == p.focus.row ? p.focus.col + 7 : 0;
            if (!below && !above && shown) visible.push_back(r.items[c].img);
            else if ((shown || c < ahead || (cell.x > 975 && cell.x < 975 + 6 * 218)) && cell.x + cell.w >= 30)
                soon.push_back(r.items[c].img);
        }
    }
    if (g_details.size() && !p.img.empty()) visible.push_back(p.img);
}

// Pide las portadas que se ven (primero) y las que se van a ver enseguida.
static void PlayerPrefetch() {
    if (g_mini != Mini::Content) return;
    const Place& p = CurPlace();
    std::vector<std::string> visible, soon;
    ViewCovers(visible, soon);
    g_coverPinned = std::set<std::string>(visible.begin(), visible.end());
    const std::string id = PlaceId();
    if (g_stat.id != id && !visible.empty()) {
        g_stat = CoverStat();
        g_stat.id = id;
        g_stat.page = PageKind(p.key);
        g_stat.start = NowMs();
        g_stat.logged = false;
        for (const auto& url : visible) {
            if (!ytmwin::Downloader::Allowed(url)) continue;
            if (g_coverCache.count(url)) ++g_stat.memory;
            else g_stat.want.insert(url);
        }
        StatLog();
    }
    for (const auto& url : visible) CoverFind(url, ytmwin::Priority::Visible);
    for (const auto& url : soon) CoverFind(url, ytmwin::Priority::Near);
}

// Destinos nuevos de la mini pantalla.
static void PlayerTargets(bool snap) {
    PlayerScroll();
    NoteTime();
    Place& p = CurPlace();
    const std::string id = PlaceId();
    const bool newPlace = snap || id != g_shownPlace;
    g_shownPlace = id;
    if (newPlace) g_tileScale.clear();
    const size_t had = newPlace ? 0 : g_rowAnim.size();
    g_rowAnim.resize(g_rows.size());
    for (size_t i = 0; i < g_rows.size(); ++i) {
        const float t = i < p.rowScroll.size() ? p.rowScroll[i] : 0.0f;
        if (i >= had) g_rowAnim[i].Snap(t);
        else g_rowAnim[i].target = t;
    }
    if (newPlace || had == 0) g_vAnim.Snap(p.scroll);
    else g_vAnim.target = p.scroll;

    // La elegida crece; las demás vuelven a su tamaño.
    for (auto& t : g_tileScale) t.second.target = 1.0f;
    const int r = p.focus.row;
    if (g_mini == Mini::Content && !p.focus.bar && r >= 0 && r < static_cast<int>(g_rows.size()) &&
        (g_rows[r].type == ytmview::RowType::Carousel || g_rows[r].type == ytmview::RowType::Grid)) {
        auto it = g_tileScale.emplace(r * 4096 + p.focus.col, anim::Value{1.0f, 1.0f}).first;
        it->second.target = kGrow;
        if (newPlace) it->second.Snap(kGrow);
    }

    float tx[ytmview::kTabs], tw[ytmview::kTabs];
    TabLayout(tx, tw);
    const int tab = static_cast<int>(g_tab);
    g_tabX.target = tx[tab];
    g_tabW.target = tw[tab] - 4;
    if (snap || g_tabW.v <= 0) {
        g_tabX.Snap(g_tabX.target);
        g_tabW.Snap(g_tabW.target);
    }

    const ytm::State& s = g_ytm.state();
    const bool song = g_miniBar && !s.video.empty();
    BarSong now;
    if (song) now = BarSong{s.video, s.img, s.like, Wide(s.title), Wide(s.artist)};
    else now.title = T(lang::S_NOTHING_PLAYING);
    const float playing = s.playing ? 1.0f : 0.0f;
    if (now.video != g_songNow.video || now.title != g_songNow.title) {
        g_songOld = g_songNow;
        g_barMix.v = 0;
        g_barMix.target = 1;
        if (snap || g_songOld.title.empty()) g_barMix.Snap(1);
        g_timeSeen = -1;
        NoteTime();
    } else if (now.like == "LIKE" && g_songNow.like != "LIKE") {
        g_likePop.v = 1;
        g_likePop.target = 0;
    }
    g_songNow = now;
    g_playMix.target = playing;
    if (snap) {
        g_playMix.Snap(playing);
        g_barMix.Snap(1);
    }
    PlayerPrefetch();
}

static bool PlayerMoving() {
    if (!PlayerOnTop()) return false;
    for (const auto& r : g_rowAnim)
        if (r.Moving()) return true;
    for (const auto& t : g_tileScale)
        if (t.second.Moving()) return true;
    return g_vAnim.Moving() || g_tabX.Moving() || g_tabW.Moving() || g_barMix.Moving() || g_playMix.Moving() ||
           g_playPop.Moving() || g_likePop.Moving();
}

static bool PlayerStep(float dt) {
    if (!PlayerOnTop()) return false;
    const float tau = g_reduced ? 0.0f : anim::kMoveTau;
    bool a = false;
    for (auto& r : g_rowAnim) a |= r.Step(dt, tau, 0.4f);
    for (auto it = g_tileScale.begin(); it != g_tileScale.end();) {
        a |= it->second.Step(dt, tau, 0.002f);
        const bool done = !it->second.Moving() && it->second.v == 1.0f;
        it = done ? g_tileScale.erase(it) : std::next(it);
    }
    a |= g_vAnim.Step(dt, tau, 0.4f);
    a |= g_tabX.Step(dt, tau, 0.4f);
    a |= g_tabW.Step(dt, tau, 0.4f);
    a |= g_barMix.Step(dt, anim::kCoverTau, 0.03f);
    a |= g_playMix.Step(dt, anim::kFadeTau, 0.03f);
    a |= g_playPop.Step(dt, g_reduced ? 0.0f : anim::kPopTau, 0.03f);
    a |= g_likePop.Step(dt, g_reduced ? 0.0f : anim::kPopTau, 0.03f);
    return a;
}

// ---------------------------------------------------------------------------
// Dibujo: lo fijo (GDI+) y lo que se mueve (juntando trozos)
// ---------------------------------------------------------------------------
static void DrawButtonBox(G::Graphics& g, const std::wstring& label, float x, float y, float w, float h) {
    FillRoundU(g, x, y, w, h, 9, kToastBg);
    Txt(g, label, kFontLight, 30, G::FontStyleRegular, kText, x, y, w, h, G::StringAlignmentCenter);
}

static const Sprite& LikedSprite(float s) {
    return Cached(L"liked" + std::to_wstring(static_cast<int>(s)), s, s, [&](G::Graphics& g) {
        FillRoundU(g, 0, 0, s, s, 6, kAvatarBg);
        DrawIcon(g, L"\uEB52", s / 2, s / 2, s * 0.4f, kOnAvatar);
    });
}

// Tres barritas que bailan en lo que está sonando (quietas si está en pausa).
static void DrawEq(const Canvas& out, float x, float cy, bool moving, const Clip& clip) {
    const float t = (GetTickCount64() % 100000) / 1000.0f;
    for (int i = 0; i < 3; ++i) {
        const float h = moving ? 6 + 16 * std::fabs(std::sin(t * (5.1f + i * 1.7f) + i * 2.0f)) : 6 + (i == 1 ? 6 : 0);
        FillAA(out, U(x + i * 7), U(cy + 11 - h), U(4), U(h), kGreen, 1, clip);
    }
}

static void DrawRow(const Canvas& out, const ytmview::Row& row, int index, float y, float rowScroll, bool queue,
                    const Clip& clip) {
    using ytmview::RowType;
    if (row.type == RowType::Carousel || row.type == RowType::Grid) {
        BlitU(out, TextSprite(Wide(row.title), kFontText, 27, G::FontStyleBold, kText, ytmview::kWidth, 36),
              ytmview::kLeft, y, clip);
        for (int c = 0; c < ytmview::CellCount(row); ++c) {
            const ytmview::Rect r = ytmview::Cell(row, c, rowScroll);
            if (r.x + r.w < 30 || r.x > 975) continue;  // fuera de la vista
            const ytm::Item& item = row.items[c];
            const auto it = g_tileScale.find(index * 4096 + c);
            const float grow = it == g_tileScale.end() ? 1.0f : it->second.v;
            const float cy = y + r.y;
            if (item.browse == "VLLM" && item.img.empty()) {
                const Sprite& sp = LikedSprite(r.w);
                const float gs = U(r.w) * grow, d = (gs - U(r.w)) / 2;
                BlitScaled(out, sp.px.data(), sp.w, sp.h, U(r.x) - d, U(cy) - d, gs, gs, clip);
            } else {
                ComposeCover(out, item.img, U(r.x), U(cy), U(r.w), clip, 1.0f, grow);
            }
            BlitU(out, TextSprite(Wide(item.title), kFontText, 23, G::FontStyleRegular, kText, r.w + 4, 30), r.x - 2,
                  cy + r.w + 8, clip);
            BlitU(out, TextSprite(Wide(item.sub), kFontText, 19, G::FontStyleRegular, kSub, r.w + 4, 26), r.x - 2,
                  cy + r.w + 36, clip);
        }
    } else if (row.type == RowType::Song) {
        const ytm::Item& it = row.items[0];
        const bool playing = queue && it.selected;
        ComposeCover(out, it.img, U(ytmview::kLeft + 8), U(y + 8), U(70), clip);
        BlitU(out,
              TextSprite(Wide(it.title), kFontLight, 29, G::FontStyleRegular, playing ? kGreen : kText,
                         ytmview::kWidth - 160, 40),
              ytmview::kLeft + 98, y + 8, clip);
        BlitU(out, TextSprite(Wide(it.sub), kFontText, 21, G::FontStyleRegular, kSub, ytmview::kWidth - 160, 32),
              ytmview::kLeft + 98, y + 46, clip);
        if (playing) DrawEq(out, ytmview::kLeft + ytmview::kWidth - 46, y + 43, g_ytm.state().playing, clip);
    } else if (row.type == RowType::DetailHead) {
        if (CurPlace().key == "VLLM" && CurPlace().img.empty())
            BlitU(out, LikedSprite(226), ytmview::kLeft, y + 8, clip);
        else
            ComposeCover(out, CurPlace().img, U(ytmview::kLeft), U(y + 8), U(226), clip);
        const bool button = !row.items.empty();
        const std::wstring title = Wide(row.title);
        BlitU(out, Cached((button ? L"headb|" : L"head|") + title, ytmview::kWidth - 250, 244, [&](G::Graphics& g) {
                  TxtWrap(g, title, kFontLight, 38, kText, 0, 20, ytmview::kWidth - 250, 118);
                  if (button) {
                      const ytmview::Rect r = ytmview::Cell(row, 0, 0);
                      DrawButtonBox(g, T(lang::S_PLAY_ALL), r.x - ytmview::kLeft - 250, r.y, r.w, r.h);
                  }
              }),
              ytmview::kLeft + 250, y, clip);
    } else if (row.type == RowType::Button) {
        const ytmview::Rect r = ytmview::Cell(row, 0, 0);
        const std::wstring label = Wide(row.items[0].title);
        BlitU(out, Cached(L"btn|" + label, r.w, r.h, [&](G::Graphics& g) { DrawButtonBox(g, label, 0, 0, r.w, r.h); }),
              r.x, y + r.y, clip);
    } else {
        BlitU(out, TextSprite(Wide(row.title), kFontText, 27, G::FontStyleBold, kText, ytmview::kWidth, 46),
              ytmview::kLeft, y, clip);
    }
}

// Mensaje centrado (puede ocupar varias líneas).
static void DrawMessage(G::Graphics& g, const std::wstring& s, float size, const G::Color& c, float y, float h) {
    G::SolidBrush br(c);
    G::StringFormat fmt;
    fmt.SetAlignment(G::StringAlignmentCenter);
    fmt.SetLineAlignment(G::StringAlignmentCenter);
    g.DrawString(s.c_str(), -1, FontU(kFontText, size, G::FontStyleRegular), G::RectF(U(93), U(y), U(806), U(h)), &fmt,
                 &br);
}

static void DrawMiniHeader(G::Graphics& g) {
    PathText(g, L"YouTube Music", kFontTitle, 36, kText, 40, 77, 276);
    auto badge = [&](const wchar_t* name, float x) {
        FillRoundU(g, x, 50, 46, 30, 7, kTrack);
        Txt(g, name, kFontText, 19, G::FontStyleBold, kText, x, 50, 46, 30, G::StringAlignmentCenter);
    };
    badge(L"L1", 322);
    badge(L"R1", 923);
    float x[ytmview::kTabs], w[ytmview::kTabs];
    TabLayout(x, w);
    for (int i = 0; i < ytmview::kTabs; ++i) {
        const bool active = i == static_cast<int>(g_tab);
        Txt(g, TabName(i), kFontText, 29, active ? G::FontStyleBold : G::FontStyleRegular, active ? kText : kSub, x[i],
            40, w[i], 50);
    }
    FillU(g, 0, 106, 969, 2, kLine);
}

static std::wstring Clock(int seconds) {
    wchar_t buf[24];
    if (seconds >= 3600)
        swprintf(buf, 24, L"%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else
        swprintf(buf, 24, L"%d:%02d", seconds / 60, seconds % 60);
    return buf;
}

static void DrawProgress(const Canvas& out) {
    const ytm::State& s = g_ytm.state();
    const bool song = g_miniBar && !s.video.empty();
    const float y = MiniBarTopU() + 127, t = song ? ShownTime() : 0.0f;
    const Clip clip = FullClip(out);
    BlitU(out, TextSprite(Clock(static_cast<int>(t)), kFontText, 21, G::FontStyleRegular, kSub, 100, 36), 40, y - 18,
          clip);
    BlitU(out,
          TextSprite(Clock(song ? s.dur : 0), kFontText, 21, G::FontStyleRegular, kSub, 100, 36, G::StringAlignmentFar),
          869, y - 18, clip);
    FillAA(out, U(130), U(y - 3), U(746), U(6), kTrack, 1, clip);
    if (song && s.dur > 0)
        FillAA(out, U(130), U(y - 3), U(746 * std::max(0.0f, std::min(1.0f, t / s.dur))), U(6), kFill, 1, clip);
}

static const float kEqX = 462.0f;

// Barra de "sonando ahora": portada, canción, botones y progreso.
static void ComposeNowBar(const Canvas& out) {
    const ytm::State& s = g_ytm.state();
    const float top = MiniBarTopU();
    const Clip clip = FullClip(out);
    auto song = [&](const BarSong& b, float alpha) {
        ComposeCover(out, b.img, U(40), U(top + 14), U(84), clip, alpha);
        BlitU(out, TextSprite(b.title, kFontText, 27, G::FontStyleRegular, kText, 316, 40), 138, top + 18, clip, alpha);
        BlitU(out, TextSprite(b.artist, kFontText, 21, G::FontStyleRegular, kSub, 316, 32), 138, top + 58, clip, alpha);
    };
    if (g_barMix.v < 1) song(g_songOld, 1 - g_barMix.v);
    song(g_songNow, g_barMix.v);
    if (g_miniBar && s.playing && !s.video.empty()) DrawEq(out, kEqX, top + 38, true, clip);

    auto icon = [&](const wchar_t* glyph, int i, bool off, float alpha, float scale) {
        const float x = kBarX + i * kBarStep;
        const Sprite* sp = &Cached(std::wstring(L"bar") + glyph + (off ? L"-" : L"+"), 64, 64, [&](G::Graphics& g) {
            DrawIcon(g, glyph, 32, 32, 34, off ? kSub : kText);
        });
        if (std::fabs(scale - 1) < 0.005f) {
            BlitU(out, *sp, x, top + 22, clip, alpha);
        } else {
            const float side = U(64) * scale, d = (side - U(64)) / 2;
            BlitScaled(out, sp->px.data(), sp->w, sp->h, U(x) - d, U(top + 22) - d, side, side, clip, alpha);
        }
    };
    const bool off = !g_miniBar;
    const float dip = 1 - 0.18f * g_playPop.v, like = 1 + 0.28f * g_likePop.v;
    icon(L"\uE892", 0, off, 1, 1);
    if (g_playMix.v < 1) icon(L"\uE768", 1, off, 1 - g_playMix.v, dip);
    if (g_playMix.v > 0) icon(L"\uE769", 1, off, g_playMix.v, dip);
    icon(L"\uE893", 2, off, 1, 1);
    icon(s.like == "LIKE" ? L"\uEB52" : L"\uEB51", 3, off, 1, like);
    icon(L"\uE8B1", 4, off, 1, 1);
    icon(s.repeat == "ONE" ? L"\uE8ED" : L"\uE8EE", 5, off || s.repeat.empty() || s.repeat == "NONE", 1, 1);
    icon(s.muted ? L"\uE74F" : L"\uE767", 6, off, 1, 1);
    if (!(CurPlace().focus.bar && CurPlace().focus.adjust)) DrawProgress(out);
}

static Clip MiniClip() {
    return Clip{static_cast<int>(U(22)), static_cast<int>(U(kMiniTopU - 6)), static_cast<int>(U(985)),
                static_cast<int>(std::ceil(U(MiniBottomU() + 2)))};
}

static bool QueueShown() { return g_details.empty() && g_tab == ytmview::Tab::Queue; }

static void ComposePlayerContent(const Canvas& out) {
    const Place& p = CurPlace();
    FillAA(out, U(g_tabX.v), U(92), U(g_tabW.v), U(6), kFill, 1, FullClip(out));
    const float top = kMiniTopU, bottom = MiniBottomU();
    const Clip clip = MiniClip();
    const float base = top + g_rowsOffset - g_vAnim.v;
    for (size_t i = 0; i < g_rows.size(); ++i) {
        const float y = base + ytmview::RowTop(g_rows, static_cast<int>(i));
        if (y + ytmview::RowHeight(g_rows[i]) < top - 6 || y > bottom) continue;
        DrawRow(out, g_rows[i], static_cast<int>(i), y, i < g_rowAnim.size() ? g_rowAnim[i].v : 0.0f, QueueShown(),
                clip);
    }
    auto arrow = [&](bool up, float y) {
        const std::wstring key = up ? L"flecha-arriba" : L"flecha-abajo";
        const Sprite* sp = &Cached(key, 40, 14, [&](G::Graphics& g) {
            G::Pen pen(kSub, U(2.5f));
            pen.SetLineJoin(G::LineJoinRound);
            const float a = up ? 10.0f : 4.0f, b = up ? 4.0f : 10.0f;
            const G::PointF t[3] = {{U(11), U(a)}, {U(20), U(b)}, {U(29), U(a)}};
            g.DrawLines(&pen, t, 3);
        });
        BlitU(out, *sp, kPanelU / 2 - 20, y, FullClip(out));
    };
    if (p.scroll > 0.5f) arrow(true, 108);
    if (ytmview::TotalHeight(g_rows) + g_rowsOffset - p.scroll > bottom - top + 1) arrow(false, bottom - 2);
    ComposeNowBar(out);
}

// Lo que se anima solo mientras suena algo: progreso y barritas. Repinta solo esos trozos.
static std::vector<RECT> PlayerLive() {
    std::vector<RECT> rects;
    const ytm::State& s = g_ytm.state();
    if (!PlayerOnTop() || !g_miniBar || !s.playing || s.video.empty() || g_chrome.size() != g_flat.size() || g_transOn)
        return rects;
    const Canvas out{g_flat.data(), g_w, g_h};
    auto box = [&](float x, float y, float w, float h) {
        RECT r = {std::max(0L, static_cast<LONG>(U(x))), std::max(0L, static_cast<LONG>(U(y))),
                  std::min(static_cast<LONG>(g_w), static_cast<LONG>(std::ceil(U(x + w)))),
                  std::min(static_cast<LONG>(g_h), static_cast<LONG>(std::ceil(U(y + h))))};
        if (r.right <= r.left || r.bottom <= r.top) return RECT{0, 0, 0, 0};
        for (int yy = r.top; yy < r.bottom; ++yy)  // primero el fondo, limpio
            memcpy(g_flat.data() + static_cast<size_t>(yy) * g_w + r.left,
                   g_chrome.data() + static_cast<size_t>(yy) * g_w + r.left, static_cast<size_t>(r.right - r.left) * 4);
        return r;
    };
    const float top = MiniBarTopU();
    if (!(CurPlace().focus.bar && CurPlace().focus.adjust)) {
        rects.push_back(box(34, top + 106, 940, 42));
        DrawProgress(out);
    }
    rects.push_back(box(kEqX - 2, top + 24, 26, 28));
    DrawEq(out, kEqX, top + 38, true, FullClip(out));
    if (QueueShown() && g_mini == Mini::Content && !g_vAnim.Moving()) {
        for (size_t i = 0; i < g_rows.size(); ++i) {
            if (g_rows[i].type != ytmview::RowType::Song || !g_rows[i].items[0].selected) continue;
            const float y = kMiniTopU + g_rowsOffset - g_vAnim.v + ytmview::RowTop(g_rows, static_cast<int>(i));
            if (y < kMiniTopU - 6 || y + 56 > MiniBottomU()) continue;
            const float x = ytmview::kLeft + ytmview::kWidth - 46;
            rects.push_back(box(x - 2, y + 30, 26, 28));
            DrawEq(out, x, y + 43, true, MiniClip());
        }
    }
    return rects;
}

static std::vector<std::pair<std::wstring, std::wstring>> PlayerHints() {
    const Place& p = CurPlace();
    std::vector<std::pair<std::wstring, std::wstring>> hints;
    if (p.focus.bar && p.focus.adjust) {
        hints.push_back({L"\u25C0\u25B6", T(lang::S_VOLUME)});
        hints.push_back({L"\u2715", T(lang::S_DONE)});
    } else {
        float x, y, w, h;
        if (PlayerSelU(x, y, w, h)) {
            std::wstring cross = T(lang::S_CHOOSE);
            if (p.focus.bar) cross = p.focus.button == ytmview::kVolumeButton ? T(lang::S_CHANGE_VOLUME) : T(lang::S_PRESS);
            else if (g_mini == Mini::Content) {
                const ytmview::Row& r = g_rows[p.focus.row];
                const ytm::Item& it = r.items[p.focus.col];
                cross = r.type == ytmview::RowType::DetailHead || !it.video.empty() || it.browse.empty() ? T(lang::S_PLAY)
                                                                                                       : T(lang::S_OPEN);
            }
            hints.push_back({L"\u2715", cross});
        }
        if (g_miniBar) hints.push_back({L"\u25A1", g_ytm.state().playing ? T(lang::S_PAUSE) : T(lang::S_RESUME)});
        hints.push_back({L"L1 R1", T(lang::S_TABS)});
    }
    hints.push_back({L"\u25CB", T(lang::S_BACK)});
    return hints;
}

// Lo fijo de la mini pantalla: si esta cadena no cambia, no se redibuja.
static std::wstring PlayerChromeSig() {
    PlayerScroll();
    const Place& p = CurPlace();
    std::wstring s = L"P" + std::to_wstring(static_cast<int>(g_tab)) + L"," + std::to_wstring(static_cast<int>(g_mini)) +
                     L"," + g_miniText + L"," + std::to_wstring(g_details.size()) + (g_rows.empty() ? L"e" : L"") +
                     std::to_wstring(g_rowsOffset);
    for (const auto& h : PlayerHints()) s += L"/" + h.first + h.second;
    if (p.focus.bar && p.focus.adjust) s += L"v" + std::to_wstring(g_ytm.state().volume);
    return s;
}

static std::wstring PlayerContentSig() {
    const Place& p = CurPlace();
    const std::string id = PlaceId() + "," + std::to_string(p.focus.row) + "," + std::to_string(p.focus.col) + "," +
                           std::to_string(p.focus.bar) + std::to_string(p.focus.button) + "#" + g_miniSig;
    return std::wstring(id.begin(), id.end()) + std::to_wstring(g_coverStamp);
}

static void RenderPlayer(G::Graphics& g) {
    const Place& p = CurPlace();
    DrawMiniHeader(g);
    const float top = kMiniTopU, bottom = MiniBottomU();
    G::Region old;
    g.GetClip(&old);
    g.SetClip(G::RectF(U(22), U(top - 6), U(963), U(bottom - top + 8)));
    if (!g_miniText.empty() && (g_rowsOffset > 0 || g_rows.empty()))
        DrawMessage(g, g_miniText, 29, kText, top + 40, 130);
    else if (!g_miniText.empty())  // debajo de la portada grande
        DrawMessage(g, g_miniText, 27, kSub, top + 360, 90);
    if (g_mini == Mini::Loading) {  // huecos mientras llega la lista
        const float y = top + (g_details.empty() ? 30.0f : 280.0f);
        Txt(g, T(lang::S_LOADING), kFontText, 27, G::FontStyleRegular, kSub, ytmview::kLeft, y, 400, 40);
        G::SolidBrush hole(kSkeleton);
        for (int i = 0; i < 4; ++i)
            g.FillRectangle(&hole, U(ytmview::kLeft + i * 224.0f), U(y + 56), U(196), U(196));
    }
    g.SetClip(&old);

    const float barTop = MiniBarTopU();
    FillU(g, 0, barTop, 969, 2, kLine);
    if (p.focus.bar && p.focus.adjust) {
        const ytm::State& s = g_ytm.state();
        const float y = barTop + 127;
        FillRoundU(g, 34, barTop + 104, 935, 46, 9, kToastBg);
        Txt(g, T(lang::S_VOLUME), kFontText, 24, G::FontStyleRegular, kText, 54, y - 20, 120, 40);
        DrawChevron(g, 198, y, -1, kText);
        const float v = std::max(0.0f, std::min(1.0f, s.volume / 100.0f));
        FillRoundU(g, 228, y - 4, 634, 8, 4, kTrack);
        if (v > 0.001f) FillRoundU(g, 228, y - 4, 634 * v, 8, 4, kFill);
        DrawChevron(g, 890, y, 1, kText);
        Txt(g, std::to_wstring(s.volume), kFontText, 24, G::FontStyleRegular, kText, 900, y - 20, 58, 40,
            G::StringAlignmentFar);
    }
    DrawHintList(g, PlayerHints());
}

// Nombre de la imagen de prueba (sin títulos de tus listas).
#if PSMENU_VISTAS
static std::wstring PlayerViewName() {
    std::wstring name = std::wstring(L"YouTube Music / ") + TabName(static_cast<int>(g_tab));
    if (!g_details.empty()) name += L" / detalle";
    name += std::wstring(L" [") + kMiniName[static_cast<int>(g_mini)] + L"]";
    if (CurPlace().focus.bar) name += CurPlace().focus.adjust ? L" (volumen)" : L" (barra)";
    return name;
}
#endif

// ---------------------------------------------------------------------------
// Botones
// ---------------------------------------------------------------------------
static void DipPlay() {
    g_playPop.v = 1;
    g_playPop.target = 0;
}

// Cambia de sitio con la animación de entrar / salir.
// Entre pestañas solo hay fundido; al abrir o volver de una lista, un pequeño desliz.
static void PlayerTransition(int dir, bool slide) {
    BeginTransition(dir, 108, MiniBarTopU() - 4, slide ? 2 : 0);  // la barra de abajo se queda quieta
}

static void PlayerChanged() {
    g_miniSig.clear();
    PlayerRefresh(GetTickCount64());
    PlayerScroll();
    MarkDirty();
}

static void PlayerMoved() {
    PlayerScroll();
    PlayerRemember();
    MarkDirty();
}

static void PlayerVertical(int dir, bool) {
    Place& p = CurPlace();
    if (ytmview::MoveVertical(g_rows, p.rowScroll, p.focus, dir, g_miniBar)) {
        snd::Play(snd::Move);
        g_bumped = false;
        PlayerMoved();
    } else {
        BumpSound();
    }
}

static void PlayerHorizontal(int dir, bool) {
    Place& p = CurPlace();
    if (p.focus.bar && p.focus.adjust) {
        const int volume = g_ytm.state().volume;
        g_ytm.SetVolume(volume + dir * 5);
        if (dir > 0 ? volume >= 100 : volume <= 0) BumpSound();
        else snd::Play(snd::SideMove);
        MarkDirty();
        return;
    }
    if (ytmview::MoveHorizontal(g_rows, p.focus, dir)) {
        snd::Play(snd::SideMove);
        g_bumped = false;
        PlayerMoved();
    } else {
        BumpSound();
    }
}

static void PlayToast(const std::string& title, const wchar_t* what) {
    g_userAskedMusic = true;
    Toast(T(lang::S_PLAYING, {Wide(title)}));
    LogLine(std::wstring(L"Musica: pedido reproducir ") + what);
}

static void BarPress(int button) {
    g_userAskedMusic = true;
    switch (button) {
        case 0: g_ytm.Previous(); LogLine(L"Musica: pedido anterior"); break;
        case 1: PlayPauseMusic(); break;
        case 2: g_ytm.Next(); LogLine(L"Musica: pedido siguiente"); break;
        case 3: g_ytm.Like(); LogLine(L"Musica: pedido me gusta"); break;
        case 4:
            g_ytm.Shuffle();
            Toast(T(lang::S_QUEUE_SHUFFLED));
            LogLine(L"Musica: pedido mezclar");
            break;
        case 5: g_ytm.Repeat(); LogLine(L"Musica: pedido repetir"); break;
        default: CurPlace().focus.adjust = !CurPlace().focus.adjust; break;
    }
}

static void PlayerCross() {
    Place& p = CurPlace();
    if (p.focus.bar) {
        snd::Play(snd::Select);
        PressDip();
        if (p.focus.button == 1) DipPlay();
        BarPress(p.focus.button);
        MarkDirty();
        return;
    }
    const int r = p.focus.row;
    if (r < 0 || r >= static_cast<int>(g_rows.size()) || p.focus.col < 0 ||
        p.focus.col >= ytmview::CellCount(g_rows[r]))
        return;
    // Copias: al actualizarse la pantalla las filas cambian.
    const ytmview::RowType type = g_rows[r].type;
    const ytm::Item item = g_rows[r].items[p.focus.col];
    const std::string key = p.key;
    const size_t depth = g_stack.size(), pages = g_details.size();
    g_soundLater = false;
    PressDip();
    if (type == ytmview::RowType::Button) {
        if (item.video == "install") InstallPear();
        else if (item.video == "download") DownloadPear();
        else if (item.video == "retry") RetryEngine();
        else if (item.video == "signin") SignIn();
        else {
            LogLine(L"Musica: volver a cargar la pagina " + lang::ForLog(PageKind(key)));
            g_ytm.Reload(key);
        }
        if (MenuVisible()) PlayerChanged();
    } else if (type == ytmview::RowType::DetailHead) {
        g_ytm.Play("", key.substr(2));
        PlayToast(item.title, L"una playlist");
    } else if (g_details.empty() && key == "queue") {
        g_ytm.Jump(item.index);
        PlayToast(item.title, L"de la cola");
    } else if (!item.video.empty()) {
        // Dentro de una playlist, al acabar la canción sigue con la lista.
        const std::string list = item.playlist.empty() && key.rfind("VL", 0) == 0 ? key.substr(2) : item.playlist;
        g_ytm.Play(item.video, list);
        PlayToast(item.title, L"una cancion");
    } else if (!item.browse.empty()) {
        PlayerTransition(1, true);
        Place detail;
        detail.key = item.browse;
        detail.title = item.title;
        detail.img = item.img;
        g_details.push_back(detail);
        LogLine(L"Musica: abrir pagina " + lang::ForLog(PageKind(item.browse)));
        PlayerChanged();
    } else {
        g_ytm.Play("", item.playlist);
        PlayToast(item.title, L"una lista");
    }
    if (g_details.size() > pages) snd::Play(snd::Menu);
    else PressSound(depth, snd::Select);
}

static void PlayerSquare() {
    if (!g_miniBar) {
        snd::Play(snd::Error);
        return;
    }
    snd::Play(snd::Select);
    DipPlay();
    PlayPauseMusic();
    MarkDirty();
}

static void PlayerCircle() {
    Place& p = CurPlace();
    snd::Play(p.focus.bar && p.focus.adjust ? snd::Select : snd::Menu);
    if (p.focus.bar && p.focus.adjust) {
        p.focus.adjust = false;
        MarkDirty();
    } else if (!g_details.empty()) {
        PlayerTransition(-1, true);
        g_details.pop_back();
        PlayerChanged();
    } else {
        Pop();
    }
}

static void PlayerTab(int dir) {
    snd::Press press;
    ytmview::Tab next = g_tab;
    if (!ytmview::ChangeTab(next, dir)) {
        snd::Play(snd::Bump);
        return;
    }
    PlayerTransition(dir, false);
    const ytmview::Focus was = CurPlace().focus;
    CurPlace().focus.bar = CurPlace().focus.adjust = false;
    g_details.clear();
    g_tab = next;
    CurPlace().focus.bar = was.bar;  // si estabas en la barra, sigues en ella
    CurPlace().focus.button = was.button;
    if (g_tab == ytmview::Tab::Queue) {  // la cola siempre vuelve a la canción que suena
        g_tabPlace[3].placed = false;
        g_tabPlace[3].anchor = ytmview::Anchor();
    }
    LogLine(L"Musica: pestaña " + std::to_wstring(static_cast<int>(g_tab)));
    snd::Play(snd::Section);
    PlayerChanged();
}

// Portadas que han terminado de llegar.
static void TakeCovers() {
    std::vector<ytmwin::Cover> ready = g_covers.TakeReady();
    if (ready.empty()) return;
    for (auto& c : ready) {
        const bool ok = c.source != ytmwin::Source::Failed;
        if (ok) g_coverFailed.erase(c.url);
        else {
            g_coverFailed.insert(c.url);
            ++g_coverStamp;  // para que se cambie el hueco por la nota
        }
        if (!c.pixels.empty()) CoverStore(c.url, std::move(c.pixels));
        if (!c.diskOnly) StatCover(c.url, c.source);
        PreloadCoverDone(c.url, ok);
    }
    CoverTrim();
    if (!MenuVisible()) {
        g_coverFade.clear();
        g_coverWaiting.clear();
        return;
    }
    g_compose = true;
    if (!PlayerOnTop()) MarkDirty();  // la portada del menú principal
}
