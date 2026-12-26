// ===========================================================================
// Portadas por adelantado (se incluye desde app_main.cpp)
// Con el motor listo: Inicio, Playlists y Top con todas sus portadas, y luego
// lo de tus playlists, una a una y sin prisa.
// ===========================================================================
struct Preload {
    int step = 0;  // 0..2 = páginas, 3 = tus playlists, 4 = hecho
    bool asked = false, logged = false;
    ULONGLONG start = 0, askedAt = 0;
    std::vector<std::string> lists;
    size_t next = 0;
    std::set<std::string> want;  // portadas pedidas que aún no han llegado
    std::set<std::string> seen;  // para contarlas una sola vez
    int pages = 0, covers = 0, failed = 0;
    uint64_t at[3] = {0, 0, 0};  // versión de cada página ya pedida
    std::string video, queueSig;
    uint64_t queueAt = 0;
    ULONGLONG queueNext = 0;
};
static Preload g_pre;
static const char* const kPreKeys[3] = {"home", "library", "charts"};
constexpr ULONGLONG kListEvery = 700;  // entre una playlist y la siguiente
constexpr size_t kMaxLists = 30, kListMemory = 12;
constexpr uint64_t kPageOld = 10 * 60 * 1000;  // pasado esto se vuelve a pedir

static void PreCover(const std::string& url, bool memory, bool low) {
    if (url.empty()) return;
    if (memory && g_coverCache.count(url)) return;
    if (low) g_coverLow.insert(url);
    else g_coverLow.erase(url);
    if (!g_covers.Request(url, ytmwin::Priority::Background, !memory)) return;
    if (!g_pre.logged && g_pre.seen.insert(url).second) g_pre.want.insert(url);
}

static void PreloadCoverDone(const std::string& url, bool ok) {
    if (!g_pre.want.erase(url)) return;
    if (ok) ++g_pre.covers;
    else ++g_pre.failed;
}

static void PrePage(const ytm::Page& page) {
    for (const auto& section : page.sections)
        for (const auto& item : section.items) PreCover(item.img, true, false);
}

static void PreloadLists(const ytm::Page& library) {
    g_pre.lists.clear();
    g_pre.next = 0;
    g_pre.lists.push_back("VLLM");  // las que te gustan
    for (const auto& section : library.sections)
        for (const auto& item : section.items) {
            if (g_pre.lists.size() >= kMaxLists) return;
            if (item.browse.rfind("VL", 0) == 0 &&
                std::find(g_pre.lists.begin(), g_pre.lists.end(), item.browse) == g_pre.lists.end())
                g_pre.lists.push_back(item.browse);
        }
}

static void PreloadPages(ULONGLONG now) {
    static ULONGLONG last = 0;
    if (!g_pear.Started() || g_ytm.status() != ytm::Status::Ready || !g_ytm.state().logged) {
        if (g_pre.start) g_pre = Preload();  // motor nuevo: se empieza otra vez
        return;
    }
    if (now - last < 100) return;
    last = now;
    if (!g_pre.start) g_pre.start = now;

    if (g_pre.step < 3) {
        const char* key = kPreKeys[g_pre.step];
        const ytm::Page* page = g_ytm.Get(key);
        if (!page) g_pre.asked = false;
        if (!g_pre.asked) {
            g_ytm.Load(key);
            g_pre.asked = true;
            g_pre.askedAt = now;
        } else if (page && !page->loading && page->at) {
            if (!page->sections.empty()) {
                PrePage(*page);
                ++g_pre.pages;
                g_pre.at[g_pre.step] = page->at;
                if (g_pre.step == 1) PreloadLists(*page);
                ++g_pre.step;
                g_pre.asked = false;
            } else if (now - g_pre.askedAt > 12000) {  // no hay forma: se sigue
                ++g_pre.step;
                g_pre.asked = false;
            } else {
                g_ytm.Load(key);  // la propia caché decide si toca repetir
            }
        }
    } else if (g_pre.step == 3) {
        if (g_pre.next >= g_pre.lists.size()) {
            g_pre.step = 4;
        } else if (!g_pre.asked) {
            if (now - g_pre.askedAt >= kListEvery) {
                g_ytm.Load(g_pre.lists[g_pre.next]);
                g_pre.asked = true;
                g_pre.askedAt = now;
            }
        } else {
            const ytm::Page* page = g_ytm.Get(g_pre.lists[g_pre.next]);
            const bool done = page && !page->loading && page->at;
            if (done || now - g_pre.askedAt > 25000) {
                if (done && !page->sections.empty()) {
                    size_t n = 0;
                    for (const auto& section : page->sections)
                        for (const auto& item : section.items) {
                            const bool memory = n++ < kListMemory;
                            PreCover(item.img, memory, true);
                        }
                    ++g_pre.pages;
                }
                ++g_pre.next;
                g_pre.asked = false;
            }
        }
    } else if (!g_pre.logged && g_pre.want.empty()) {
        g_pre.logged = true;
        Logf(L"Musica: precarga terminada: %d paginas, %d portadas (%d fallidas) en %.1f s", g_pre.pages, g_pre.covers,
             g_pre.failed, (now - g_pre.start) / 1000.0);
        g_pre.seen.clear();
    }

    // Refresco en segundo plano de las tres páginas.
    for (int i = 0; i < 3 && i < g_pre.step; ++i) {
        const ytm::Page* page = g_ytm.Get(kPreKeys[i]);
        if (!page || page->loading || !page->at) continue;
        if (now - page->at > kPageOld) g_ytm.Load(kPreKeys[i]);
        else if (page->at != g_pre.at[i]) {
            g_pre.at[i] = page->at;
            PrePage(*page);
        }
    }

    // La cola: se pide al cambiar de canción (y de vez en cuando) y se traen sus portadas.
    const ytm::State& s = g_ytm.state();
    if (s.video != g_pre.video) {
        g_pre.video = s.video;
        g_pre.queueNext = now + 1500;
    }
    if (g_pre.queueNext && now >= g_pre.queueNext) {
        g_ytm.Load("queue");
        g_pre.queueNext = now + 30000;
    }
    const ytm::Page* queue = g_ytm.Get("queue");
    if (queue && !queue->loading && queue->at && queue->at != g_pre.queueAt) {
        g_pre.queueAt = queue->at;
        std::string sig;
        for (const auto& section : queue->sections)
            for (const auto& item : section.items) sig += item.img + ";";
        if (sig != g_pre.queueSig) {
            g_pre.queueSig = sig;
            PrePage(*queue);
        }
    }
}

// Lo que se está viendo no se saca nunca de la memoria.
static bool CoverPinned(const std::string& url) {
    return g_coverPinned.count(url) || url == g_last.img || url == g_ytm.state().img;
}
