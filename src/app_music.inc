// ===========================================================================
// Música: YouTube Music con Pear Desktop como motor escondido
// (se incluye desde app_main.cpp; la mini pantalla está en app_player.inc)
// ===========================================================================
static ytm::Client g_ytm;
static ytmwin::Player g_pear;
static ytmwin::Downloader g_covers;
static uint64_t g_ytmSeen = 0;             // última revisión dibujada en el desplegable
static bool g_pearRemembered = false;      // ya se ha guardado que iniciaste sesión
static bool g_signIn = false;              // la ventana está a la vista para iniciar sesión
static ULONGLONG g_startAt = 0;            // arranque pendiente (0 = ninguno)
static int g_autoRetries = 0;              // arranques automáticos tras cerrarse solo (máximo 1)
static std::wstring g_engineError;         // por qué no está en marcha
static ULONGLONG g_waitingSince = 0;       // desde cuándo se intenta conectar
static ULONGLONG g_notLoggedSince = 0;     // desde cuándo la página dice que no hay sesión
static ULONGLONG g_playGuardUntil = 0;     // al arrancar escondido no debe sonar nada solo
static ULONGLONG g_showAt = 0;             // poner la ventana delante (inicio de sesión)
static ULONGLONG g_showUntil = 0;          // hasta cuándo se espera a que aparezca
static int g_hideLogs = 0;
static bool g_userAskedMusic = false;
static musiccore::LastSong g_last;    // la última canción escuchada (guardada)
static std::string g_skipSave;        // la que sonó sola al arrancar y se pausó
static ULONGLONG g_resumeUntil = 0;   // falta poner la última canción
static uint64_t g_lastSaves = 0;

static const char kBridgeScript[] =
#include "ytm_bridge_js.h"
    ;

static std::wstring Wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    for (auto& c : w)
        if (c < 32) c = L' ';
    return w;
}

// Buscarlo mira el registro, así que se recuerda unos segundos.
static ULONGLONG g_pearSeenAt = 0;

static void ForgetPearPath() { g_pearSeenAt = 0; }

static std::wstring PearPath() {
    static std::wstring cached;
    ULONGLONG& at = g_pearSeenAt;
    const ULONGLONG now = GetTickCount64();
    if (!at || now - at > 5000) {
        cached = ytmwin::FindPear(sys::GetText(L"PearRuta"));
        at = now;
    }
    return cached;
}

static void StopPear() {
    g_ytm.Disconnect();
    g_pear.Stop();
    g_signIn = false;
    g_startAt = 0;
    g_showAt = 0;
}

// visible = true solo para iniciar sesión.
static bool StartEngine(bool visible) {
    g_startAt = 0;
    g_engineError.clear();
    const std::wstring path = PearPath();
    if (path.empty()) {
        g_engineError = T(lang::S_NO_PEAR);
        return false;
    }
    if (ytmwin::IsRunning(path)) {  // lo has abierto tú: no se toca
        LogLine(L"Musica: Pear Desktop ya estaba abierto, no se toca");
        g_engineError = T(lang::S_CLOSE_YTM_RETRY);
        ErrorToast(T(lang::S_CLOSE_YTM_AGAIN), 5000);
        return false;
    }
    std::wstring error;
    if (!g_pear.Start(path, !visible, error)) {
        LogLine(L"Musica: " + lang::ForLog(error));
        g_engineError = error;
        ErrorToast(T(lang::S_PRESS_AGAIN_AFTER, {error}), 5000);
        return false;
    }
    LogLine(std::wstring(L"Musica: motor arrancado ") + (visible ? L"a la vista (iniciar sesion)" : L"escondido"));
    g_pearRemembered = false;
    g_waitingSince = GetTickCount64();
    g_notLoggedSince = 0;
    g_hideLogs = 0;
    g_userAskedMusic = false;
    g_playGuardUntil = visible ? 0 : g_waitingSince + 30000;
    g_ytm.Connect([](const std::string& m) { return g_pear.Write(m); }, kBridgeScript);
    return true;
}

// Al abrir PS Menu: si ya iniciaste sesión, el motor arranca solo (escondido) a los 3 s.
static void LoadLastSong();
static void ScheduleEngine() {
    LoadLastSong();
    if (!g_last.img.empty()) g_covers.Request(g_last.img, ytmwin::Priority::Near);
    if (sys::GetSetting(L"YtmSesion", 0) != 1 || PearPath().empty()) return;
    g_startAt = GetTickCount64() + 3000;
    LogLine(L"Musica: el motor arrancara escondido en unos segundos");
}

// Cierra el menú y enseña la ventana para iniciar sesión. false = no se puede.
static bool SignIn() {
    const std::wstring path = PearPath();
    if (path.empty()) return false;
    if (!g_pear.Started() && ytmwin::IsRunning(path)) {
        g_engineError = T(lang::S_CLOSE_YTM_RETRY);
        ErrorToast(T(lang::S_CLOSE_YTM_AGAIN), 5000);
        LogLine(L"Musica: Pear Desktop ya estaba abierto, no se toca");
        return false;
    }
    g_autoRetries = 0;
    AfterClose([] {
        if (!g_pear.Started()) {
            if (!StartEngine(true)) return;
        } else {
            g_pear.Show();
        }
        g_signIn = true;
        g_showAt = GetTickCount64() + 250;  // ponerla delante del juego en cuanto exista
        g_showUntil = g_showAt + 20000;
        LogLine(L"Musica: ventana a la vista para iniciar sesion");
    });
    return true;
}

// "Reintentar": se cierra lo que hubiera y se vuelve a arrancar escondido.
static void RetryEngine() {
    LogLine(L"Musica: reintentar");
    StopPear();
    g_engineError.clear();
    g_autoRetries = 0;
    g_startAt = GetTickCount64() + 1500;  // un momento para que se cierre del todo
}

static void DownloadPear() {
    AfterClose([] {
        ShellExecuteW(nullptr, L"open", L"https://github.com/pear-devs/pear-desktop/releases/latest", nullptr, nullptr,
                      SW_SHOWNORMAL);
    });
}

static void PlayPauseMusic() {
    g_userAskedMusic = true;
    LogLine(L"Musica: pedido reproducir/pausar");
    g_ytm.Toggle();
}

static void PushPlayer();  // en app_player.inc

// Abre la mini pantalla. Solo la primera vez (sin sesión) se cierra el menú.
static void OpenMini() {
    if (!PearPath().empty() && !g_pear.Started() && !g_startAt) {
        if (sys::GetSetting(L"YtmSesion", 0) != 1) {
            if (SignIn()) return;
        } else {
            g_autoRetries = 0;
            StartEngine(false);
        }
    }
    PushPlayer();
}

static Entry Action(const wchar_t* icon, const std::wstring& label, std::function<void()> press) {
    Entry e;
    e.icon = icon;
    e.label = label;
    e.press = std::move(press);
    return e;
}

static std::wstring LastSongFile() { return sys::DataDir() + L"\\ultima.json"; }

static void LoadLastSong() {
    musiccore::LastSong s;
    if (musiccore::FromJson(ReadTextFile(LastSongFile()), s)) g_last = s;
}

// Solo cuando una canción suena de verdad, y una vez por canción.
static void RememberSong(const ytm::State& s) {
    if (!s.playing || s.video.empty() || s.title.empty() || s.time < 2 || s.video == g_last.video) return;
    if (!g_userAskedMusic && (s.video == g_skipSave || g_playGuardUntil > GetTickCount64())) return;
    g_last = musiccore::LastSong{s.title, s.artist, s.img, s.video, s.list};
    ++g_lastSaves;
    if (!WriteTextFile(LastSongFile(), musiccore::ToJson(g_last))) LogLine(L"Musica: ERROR al guardar la ultima cancion");
}

static bool MusicLoaded() {
    return g_pear.Started() && g_ytm.status() == ytm::Status::Ready && !g_signIn && g_ytm.state().ready &&
           !g_ytm.state().video.empty();
}

static void PlayLast() {
    g_resumeUntil = 0;
    g_userAskedMusic = true;
    g_ytm.Play(g_last.video, g_last.playlist);
    Toast(T(lang::S_PLAYING, {Wide(g_last.title)}));
    LogLine(L"Musica: pedido reproducir la ultima cancion");
}

// "Reproducir" sin nada cargado: la última canción; si no hay, la mini pantalla.
static void ResumeLast() {
    if (g_last.empty()) {
        OpenMini();
        return;
    }
    if (g_pear.Started() && g_ytm.status() == ytm::Status::Ready && g_ytm.state().logged) {
        PlayLast();
        return;
    }
    if (!g_pear.Started()) {
        if (sys::GetSetting(L"YtmSesion", 0) != 1) {
            OpenMini();  // primero hay que iniciar sesión
            return;
        }
        g_autoRetries = 0;
        if (!StartEngine(false)) return;
    }
    g_resumeUntil = GetTickCount64() + 30000;
    Toast(T(lang::S_CONNECTING_YTM), 4000);
}

// La primera fila: lo que suena, lo último que escuchaste o "Elige qué escuchar".
static Entry NowRow() {
    Entry e;
    e.kind = Kind::Submenu;
    e.icon = L"\uE8D6";
    e.press = [] { OpenMini(); };
    e.twoLines = true;
    if (MusicLoaded()) {
        const ytm::State& s = g_ytm.state();
        e.cover = true;
        e.image = s.img;
        e.label = Wide(s.title);
        e.detail = Wide(s.artist);
    } else if (!g_last.empty()) {
        e.cover = true;
        e.image = g_last.img;
        e.label = Wide(g_last.title);
        e.detail = g_last.artist.empty() ? std::wstring(T(lang::S_LAST_SONG)) : T(lang::S_LAST_SONG_BY, {Wide(g_last.artist)});
    } else {
        e.tile = true;
        e.label = L"YouTube Music";
        e.detail = T(lang::S_PICK_MUSIC);
    }
    return e;
}

// Lo que sale en el desplegable del menú principal.
static std::vector<Entry> BuildMusic() {
    std::vector<Entry> v;
    if (!g_pear.Started() && PearPath().empty()) {
        if (g_pearSetup == PearSetup::Running) {
            v.push_back(Info(T(lang::S_INSTALLING_YTM)));
        } else {
            Entry install = Action(L"\uE896", T(lang::S_INSTALL_MUSIC), [] { InstallPear(); });
            install.detail = L"YouTube Music";
            v.push_back(install);
            if (g_pearSetup == PearSetup::Failed) {
                v.push_back(Info(T(g_pearSetupWhy)));
                v.push_back(Action(L"\uE8A7", T(lang::S_OPEN_PAGE), [] { DownloadPear(); }));
            } else {
                v.push_back(Info(T(lang::S_INSTALL_TO_SEE)));
            }
        }
        // Sin Pear: las teclas multimedia de Windows siguen sirviendo.
        v.push_back(Action(L"\uE768", T(lang::S_PLAY), [] { sys::MediaPlayPause(); }));
        v.push_back(Action(L"\uE893", T(lang::S_NEXT), [] { sys::MediaNext(); }));
        v.push_back(Action(L"\uE892", T(lang::S_PREVIOUS), [] { sys::MediaPrevious(); }));
        return v;
    }
    v.push_back(NowRow());
    if (g_signIn) {
        v.push_back(Info(T(lang::S_SIGN_IN_WINDOW)));
        v.push_back(Action(L"\uE8A7", T(lang::S_SEE_WINDOW), [] { SignIn(); }));
        return v;
    }
    const bool ready = g_pear.Started() && g_ytm.status() == ytm::Status::Ready;
    if (!ready && (g_pear.Started() || g_startAt)) v.push_back(Info(T(lang::S_CONNECTING_YTM)));
    // Lo has abierto tú fuera de PS Menu: se maneja con las teclas multimedia.
    const bool outside = !g_pear.Started() && !g_engineError.empty();
    const bool playing = MusicLoaded() && g_ytm.state().playing;
    v.push_back(Action(playing ? L"\uE769" : L"\uE768", playing ? T(lang::S_PAUSE) : T(lang::S_PLAY), [outside] {
        if (MusicLoaded()) PlayPauseMusic();
        else if (outside) sys::MediaPlayPause();
        else ResumeLast();
    }));
    v.push_back(Action(L"\uE893", T(lang::S_NEXT), [ready] {
        g_userAskedMusic = true;
        if (ready) g_ytm.Next();
        else sys::MediaNext();
    }));
    v.push_back(Action(L"\uE892", T(lang::S_PREVIOUS), [ready] {
        g_userAskedMusic = true;
        if (ready) g_ytm.Previous();
        else sys::MediaPrevious();
    }));
    return v;
}

static void PlayerTick(ULONGLONG now);  // en app_player.inc
static void TakeCovers();                // en app_player.inc
static void PreloadPages(ULONGLONG now);

// Se llama muchas veces por segundo: mueve los datos entre el motor y el menú.
static void TickMusic(ULONGLONG now) {
    TakeCovers();
    if (g_startAt && now >= g_startAt) {
        g_startAt = 0;
        if (!g_pear.Started()) StartEngine(false);
    }
    if (g_pear.Started()) {
        g_pear.Tick(now);
        if (g_pear.TakeHiddenCount() > 0 && g_hideLogs < 5) {
            ++g_hideLogs;
            LogLine(L"Musica: ventana de YouTube Music escondida");
        }
        const std::string data = g_pear.Take();
        if (!data.empty()) g_ytm.Feed(data.data(), data.size());
        if (!g_pear.Connected() || g_ytm.status() == ytm::Status::Off) {
            LogLine(L"Musica: el motor se ha cerrado");
            const bool wasSignIn = g_signIn;
            StopPear();
            // Un solo arranque automático; si se vuelve a cerrar, se espera a que pulses.
            if (!wasSignIn && g_autoRetries < 1 && sys::GetSetting(L"YtmSesion", 0) == 1) {
                ++g_autoRetries;
                g_startAt = now + 5000;
                LogLine(L"Musica: un reintento automatico");
            } else {
                g_engineError = T(lang::S_YTM_CLOSED_ITSELF);
                ErrorToast(T(lang::S_YTM_CLOSED_RETRY));
            }
        } else {
            g_ytm.SetActive(MenuVisible() || g_signIn);
            g_ytm.Tick(now);
        }
    }
    // Tras un minuto funcionando vuelve a haber un reintento automático disponible.
    static ULONGLONG readySince = 0;
    if (!g_pear.Started() || g_ytm.status() != ytm::Status::Ready) readySince = 0;
    else if (!readySince) readySince = now;
    else if (now - readySince > 60000) g_autoRetries = 0;
    if (g_pear.Started() && g_ytm.status() == ytm::Status::Ready) {
        g_waitingSince = now;
        const ytm::State& s = g_ytm.state();
        if (s.logged) {
            g_notLoggedSince = 0;
            if (!g_pearRemembered) {
                sys::SetSetting(L"YtmSesion", 1);
                g_pearRemembered = true;
                LogLine(L"Musica: sesion iniciada");
            }
            if (g_signIn) {  // ya está: se vuelve a esconder
                g_signIn = false;
                g_showAt = 0;
                g_pear.Hide();
                LogLine(L"Musica: ventana escondida tras iniciar sesion");
                Toast(T(lang::S_SIGNED_IN));
            }
        } else if (!g_notLoggedSince) {
            g_notLoggedSince = now;
        }
        if (g_playGuardUntil && now < g_playGuardUntil && !g_userAskedMusic && !g_signIn && s.playing) {
            g_playGuardUntil = 0;
            LogLine(L"Musica: sonaba solo al arrancar, se pausa");
            g_skipSave = s.video;
            g_ytm.Toggle();
        }
    }
    if (g_ytm.status() != ytm::Status::Ready) g_notLoggedSince = 0;
    if (g_pear.Started() && g_ytm.status() == ytm::Status::Ready) RememberSong(g_ytm.state());
    if (g_resumeUntil) {
        if (g_pear.Started() && g_ytm.status() == ytm::Status::Ready && g_ytm.state().logged && !g_signIn) {
            PlayLast();
        } else if (now > g_resumeUntil) {
            g_resumeUntil = 0;
            ErrorToast(T(lang::S_PLAY_FAILED), 4000);
        }
    }
    if (g_signIn && g_showAt && now >= g_showAt) {
        HWND w = g_pear.Window();
        if (w && IsWindowVisible(w)) {
            sys::SwitchTo(w);
            g_showAt = 0;
        } else {
            g_showAt = now < g_showUntil ? now + 250 : 0;
        }
    }
    if (MenuVisible() && !g_stack.empty()) {
        Screen& s = g_stack.back();
        if (s.main && g_flyKey == lang::S_MUSIC) {
            static int lastPhase = -1;
            const int phase = (g_pear.Started() ? 1 : 0) + (g_startAt ? 2 : 0) + (g_signIn ? 4 : 0) +
                              8 * static_cast<int>(g_lastSaves);
            if (g_ytm.revision() != g_ytmSeen || phase != lastPhase) {
                g_ytmSeen = g_ytm.revision();
                lastPhase = phase;
                Rebuild();
            }
        }
    }
    PreloadPages(now);
    PlayerTick(now);
}
