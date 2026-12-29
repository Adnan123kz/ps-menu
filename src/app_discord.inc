// ===========================================================================
// Party: el Discord de tu PC (se incluye desde app_main.cpp)
// El protocolo está en discord.cpp y la parte de Windows en discord_win.cpp.
// Aquí no se escriben en el registro claves, mensajes ni nombres.
// El micrófono y el sonido de Discord solo cambian cuando TÚ pulsas su opción.
// ===========================================================================
static dc::Client g_dc;
static dcwin::Link g_dcLink;
static std::string g_dcAppId;
static bool g_dcSound = true;        // sonido al llegar un mensaje
static ULONGLONG g_dcWantAuth = 0;   // has pulsado "Conectar": hasta cuándo se intenta
static ULONGLONG g_dcOpenAt = 0;     // abrir el chat de un amigo (tras leer el aviso)
static std::string g_dcOpenDm;
static uint64_t g_dcSeen = 0;
static std::wstring g_dcBadge;
static bool g_dcNoFriends = false;       // ya se intentó y Discord no deja ver amigos
static ULONGLONG g_dcUpgradeAt = 0;      // "Ver mis amigos": hasta cuándo se espera a Discord
static std::string g_callDm, g_callUser; // a quién se está llamando
static std::wstring g_callName;
static ULONGLONG g_callCheckAt = 0;      // mirar si sigues solo
static bool g_callAlone = false;         // entraste, pero el otro aún no está
static std::string g_dcOpenUser;         // de quién abrir el perfil (si no hay chat)
static size_t g_dcOpenDepth = 0;         // 0 = abrir siempre; si no, solo si sigues en esa pantalla
static std::string g_lookupUser;         // se está preguntando cuál es su chat
static std::wstring g_lookupName;
static std::wstring g_learnedName;       // para avisar la próxima vez que abras el menú

struct Saved {
    std::string id, name, guild;
};
static std::vector<Saved> g_friends, g_favorites;
constexpr size_t kMaxFriends = 10;

static std::wstring DiscordFile(const wchar_t* name) { return sys::DataDir() + L"\\" + name; }

static void SavePartyLists() {
    nlohmann::json j = {{"friends", nlohmann::json::array()}, {"favorites", nlohmann::json::array()}};
    for (const auto& f : g_friends) j["friends"].push_back({{"id", f.id}, {"name", f.name}});
    for (const auto& f : g_favorites) j["favorites"].push_back({{"id", f.id}, {"name", f.name}, {"guild", f.guild}});
    if (!WriteTextFile(DiscordFile(L"party.json"), j.dump(2, ' ', false, nlohmann::json::error_handler_t::replace)))
        LogLine(L"Discord: ERROR al guardar amigos y favoritos");
}

static void LoadPartyLists() {
    const nlohmann::json j = nlohmann::json::parse(ReadTextFile(DiscordFile(L"party.json")), nullptr, false);
    if (j.is_discarded() || !j.is_object()) return;
    auto read = [&](const char* key, std::vector<Saved>& out, size_t max) {
        out.clear();
        auto it = j.find(key);
        if (it == j.end() || !it->is_array()) return;
        for (const auto& o : *it) {
            if (!o.is_object() || out.size() >= max) continue;
            auto str = [&](const char* k) {
                auto v = o.find(k);
                return v != o.end() && v->is_string() ? v->get<std::string>() : std::string();
            };
            if (!str("id").empty()) out.push_back(Saved{str("id"), str("name"), str("guild")});
        }
    };
    read("friends", g_friends, kMaxFriends);
    read("favorites", g_favorites, 100);
}

static void LoadDiscord() {
    g_dcSound = sys::GetSetting(L"SonidoMensajes", 1) == 1;
    LoadPartyLists();
    std::string secret;
    dc::Tokens tokens;
    const bool saved = dcwin::LoadSecret(DiscordFile(L"discord.bin"), secret) && dc::Tokens::FromJson(secret, tokens);
    // El ID que pusiste; quien ya estaba conectado sin ponerlo sigue con el de su permiso.
    const std::wstring set = sys::GetText(L"DiscordAppId");
    const std::string mine(set.begin(), set.end());
    g_dcAppId = dc::ChooseAppId(mine, saved ? tokens.clientId : std::string());
    if (mine.empty() && !g_dcAppId.empty()) sys::SetText(L"DiscordAppId", std::wstring(g_dcAppId.begin(), g_dcAppId.end()));
    g_dc.SetClientId(g_dcAppId);
    g_dc.SetStartRung(sys::GetSetting(L"DiscordPeldano", 0));
    g_dcNoFriends = sys::GetSetting(L"DiscordSinAmigos", 0) == 1;
    std::string chats;
    if (dcwin::LoadSecret(DiscordFile(L"chats.bin"), chats)) g_dc.LoadChats(chats);
    if (saved) g_dc.SetTokens(tokens);
    if (!g_dcAppId.empty()) g_dcLink.SetWanted(true);  // nunca pide permiso por su cuenta
}

static std::wstring DiscordError(dc::Err e) { return Wide(dc::ErrorText(e)); }

static std::wstring PeopleText(int n) { return T(n == 1 ? lang::S_PEOPLE_ONE : lang::S_PEOPLE_MANY, {std::to_wstring(n)}); }

// El texto pequeño de la fila "Party": gente en la llamada, mensajes sin ver o
// amigos conectados.
static std::wstring PartyBadge() {
    if (g_dc.status() != dc::Status::Ready) return L"";
    if (g_dc.InCall()) return std::to_wstring(g_dc.members().size());
    if (g_dc.unread()) return g_dc.unread() > 99 ? L"99+" : std::to_wstring(g_dc.unread());
    const int online = g_dc.onlineFriends();
    if (online) return T(online == 1 ? lang::S_ONLINE_ONE : lang::S_ONLINE_MANY, {std::to_wstring(online)});
    return L"";
}

static std::string ReadClipboard() {
    std::string out;
    if (!OpenClipboard(g_host)) return out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* p = static_cast<const wchar_t*>(GlobalLock(h))) {
            const size_t max = std::min<size_t>(GlobalSize(h) / sizeof(wchar_t), 300);
            for (size_t i = 0; i < max && p[i]; ++i) out.push_back(p[i] < 128 ? static_cast<char>(p[i]) : '?');
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

static void PasteAppId() {
    std::string id;
    if (!dc::ParseAppId(ReadClipboard(), id)) {
        ErrorToast(T(lang::S_NO_ID), 4500);
        return;
    }
    if (id != g_dcAppId) {
        DeleteFileW(DiscordFile(L"discord.bin").c_str());
        g_dc.SetTokens(dc::Tokens());
    }
    g_dcAppId = id;
    sys::SetText(L"DiscordAppId", std::wstring(id.begin(), id.end()));
    g_dc.SetClientId(id);
    g_dcLink.SetWanted(true);
    g_dcLink.Restart();
    Toast(T(lang::S_ID_SAVED));
    LogLine(L"Discord: ID de la app guardado");
}

static void ConnectDiscord() {
    Toast(T(lang::S_ACCEPT_IN_DISCORD), 6000);
    g_dcWantAuth = GetTickCount64() + 15000;
    g_dc.SetStartRung(sys::GetSetting(L"DiscordPeldano", 0));
    g_dcLink.SetWanted(true);
    if (g_dc.rejected()) g_dcLink.Restart();
    LogLine(L"Discord: pedido conectar");
}

static void DisconnectDiscord() {
    g_dc.Logout();
    DeleteFileW(DiscordFile(L"discord.bin").c_str());
    DeleteFileW(DiscordFile(L"chats.bin").c_str());
    g_learnedName.clear();
    g_lookupUser.clear();
    g_dcOpenAt = 0;
    sys::SetSetting(L"AvisoLlamar", 0);
    sys::SetSetting(L"DiscordPeldano", 0);
    sys::SetSetting(L"DiscordSinAmigos", 0);
    g_dc.SetStartRung(0);
    g_dcNoFriends = false;
    g_callAlone = false;
    g_dcWantAuth = 0;
    g_dcLink.Restart();
    Toast(T(lang::S_DISCORD_DISCONNECTED));
    LogLine(L"Discord: desconectado por ti");
}

static void OpenUrlAfterClose(const std::wstring& url) {
    AfterClose([url] { ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL); });
}

static void PushDiscordScreen(const std::wstring& title, std::function<std::vector<Entry>()> build) {
    g_pushPrivate = true;
    Push(title, std::move(build), false);
    g_pushPrivate = false;
}

static void PushDiscordScreen(lang::K title, std::function<std::vector<Entry>()> build) {
    g_pushPrivate = true;
    Push(title, std::move(build), false);
    g_pushPrivate = false;
}

static void JoinChannel(const std::string& id) {
    Toast(T(lang::S_JOINING));
    g_dc.Join(id, false, false);
}

static bool IsFavorite(const std::string& id) {
    for (const auto& f : g_favorites)
        if (f.id == id) return true;
    return false;
}

static void ToggleFavorite(const std::string& id, const std::string& name, const std::string& guild) {
    for (auto it = g_favorites.begin(); it != g_favorites.end(); ++it)
        if (it->id == id) {
            g_favorites.erase(it);
            SavePartyLists();
            Toast(T(lang::S_FAV_REMOVED));
            return;
        }
    g_favorites.push_back(Saved{id, name, guild});
    SavePartyLists();
    Toast(T(lang::S_FAV_ADDED));
}

static std::vector<Entry> BuildMembers() {
    std::vector<Entry> v;
    if (!g_dc.InCall()) {
        v.push_back(Info(T(lang::S_NOT_IN_CALL)));
        return v;
    }
    for (const dc::Member& m : g_dc.members()) {
        Entry e;
        e.icon = L"\uE716";
        e.label = m.self ? T(lang::S_YOU_SUFFIX, {Wide(m.name)}) : Wide(m.name);
        e.lit = m.speaking;
        e.badges = (m.mute ? 1 : 0) | (m.deaf ? 2 : 0);
        if (!m.self) {
            e.kind = Kind::Slider;
            e.value = m.volume / 200.0f;
            e.valueText = std::to_wstring(m.volume) + L" %";
            e.on = m.localMute;
            const std::string id = m.id;
            const int volume = m.volume;
            e.adjust = [id, volume](int dir) { g_dc.SetUserVolume(id, volume + dir * 10); };
            e.press = [id] { g_dc.ToggleUserMute(id); };
        }
        v.push_back(e);
    }
    return v;
}

static Entry VoiceRow(const std::string& id, const std::string& name, const std::string& guild, int people) {
    const bool favorite = IsFavorite(id);
    Entry e;
    e.icon = favorite ? L"\uEB52" : L"\uE7F5";
    e.label = Wide(name);
    if (people >= 0) e.detail = PeopleText(people);
    e.press = [id] { JoinChannel(id); };
    e.squareText = favorite ? T(lang::S_REMOVE) : T(lang::S_SAVE);
    e.square = [id, name, guild] { ToggleFavorite(id, name, guild); };
    return e;
}

static std::vector<Entry> BuildServer(const std::string& guild) {
    std::vector<Entry> v;
    const std::vector<dc::Channel>* list = g_dc.channels(guild);
    if (!list) {
        v.push_back(Info(T(lang::S_LOADING_CHANNELS)));
        return v;
    }
    if (list->empty()) {
        v.push_back(Info(T(lang::S_NO_VOICE_CHANNELS)));
        return v;
    }
    v.push_back(Info(T(lang::S_SQUARE_SAVES)));
    for (const auto& c : *list) v.push_back(VoiceRow(c.id, c.name, guild, c.people));
    return v;
}

static std::vector<Entry> BuildChannels() {
    std::vector<Entry> v;
    if (!g_favorites.empty()) {
        Entry h = Info(T(lang::S_FAVOURITES));
        h.header = true;
        v.push_back(h);
        for (const auto& f : g_favorites) v.push_back(VoiceRow(f.id, f.name, f.guild, -1));
    }
    Entry h = Info(T(lang::S_SERVERS));
    h.header = true;
    v.push_back(h);
    if (g_dc.guildsLoading()) v.push_back(Info(T(lang::S_LOADING_SERVERS)));
    else if (g_dc.guilds().empty()) v.push_back(Info(T(lang::S_NO_SERVERS)));
    for (const auto& g : g_dc.guilds()) {
        Entry e;
        e.kind = Kind::Submenu;
        e.icon = L"\uE716";
        e.label = Wide(g.name);
        const std::string id = g.id;
        const std::wstring title = e.label;
        e.press = [id, title] {
            g_dc.LoadChannels(id);
            PushDiscordScreen(title, [id] { return BuildServer(id); });
        };
        v.push_back(e);
    }
    return v;
}

// Abre el chat (o el perfil) en la app de Discord, con el menú ya cerrado.
static void OpenDiscordLink(const std::string& dm, const std::string& user) {
    const std::string url = dc::ChatUrl(dm, user);
    if (url.empty()) return;
    const std::wstring wide(url.begin(), url.end());
    if (MenuVisible()) OpenUrlAfterClose(wide);
    else ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static const lang::K kCallFromProfile = lang::S_CALL_FROM_PROFILE;

static void OpenProfile(const std::string& user) {
    OpenDiscordLink(std::string(), user);
}

// No se sabe cuál es vuestro chat: se explica antes de ir a su perfil.
static void UnknownFriend(const std::string& user, const std::wstring& name) {
    LogLine(L"Discord: llamada sin chat conocido, se abre el perfil");
    if (user.empty()) return;
    if (!sys::GetSetting(L"AvisoLlamar", 0)) {  // la primera vez, una pantalla
        sys::SetSetting(L"AvisoLlamar", 1);
        PushDiscordScreen(name, [user] {
            std::vector<Entry> v;
            v.push_back(Info(T(kCallFromProfile)));
            v.push_back(Action(L"\uE8A7", T(lang::S_OPEN_THEIR_PROFILE), [user] { OpenProfile(user); }));
            return v;
        });
        return;
    }
    Toast(T(kCallFromProfile), 4500);
    g_dcOpenDm.clear();
    g_dcOpenUser = user;
    g_dcOpenAt = GetTickCount64() + 4000;
    g_dcOpenDepth = g_stack.size();  // si vuelves atrás o cierras, no se abre
}

// Llamar: si se sabe cuál es vuestro chat se entra en la llamada; si no, se explica.
static void CallFriend(const std::string& dm, const std::string& user, const std::wstring& name) {
    g_callAlone = false;
    g_callCheckAt = 0;
    g_dcOpenAt = 0;
    g_lookupUser.clear();
    g_callUser = user;
    g_callName = name;
    if (!dc::ValidId(dm)) {
        if (g_dc.LookupDm(user)) {  // un momento (2,5 s como mucho)
            g_lookupUser = user;
            g_lookupName = name;
            g_soundLater = true;
            Toast(T(lang::S_ONE_MOMENT), 2600);
            return;
        }
        UnknownFriend(user, name);
        return;
    }
    g_callDm = dm;
    LogLine(L"Discord: llamada pedida");
    Toast(T(lang::S_CALLING));
    g_dc.Join(dm, false, true);
}

static void AddFriend() {
    std::string id;
    if (!dc::ParseDmLink(ReadClipboard(), id)) {
        ErrorToast(T(lang::S_NO_LINK), 4500);
        return;
    }
    for (const auto& f : g_friends)
        if (f.id == id) {
            ErrorToast(T(lang::S_CHAT_EXISTS), 4000);
            return;
        }
    if (g_friends.size() >= kMaxFriends) return;
    g_friends.push_back(Saved{id, "Chat " + std::to_string(g_friends.size() + 1), ""});
    SavePartyLists();
    g_dc.FetchFriendName(id);
    Toast(T(lang::S_CHAT_ADDED));
}

// Los nombres "Chat N" son provisionales: Discord aún no ha dicho quién es.
static std::wstring SavedName(const Saved& f) {
    if (f.name.rfind("Chat ", 0) == 0 && f.name.find_first_not_of("0123456789", 5) == std::string::npos)
        return T(lang::S_SAVED_CHAT, {Wide(f.name.substr(5))});
    return Wide(f.name);
}

static Entry SavedRow(const Saved& f) {
    Entry e;
    e.icon = L"\uF004";
    e.label = SavedName(f);
    e.oneLine = true;
    e.key = f.id;
    const std::string id = f.id;
    const std::wstring name = e.label;
    e.press = [id, name] { CallFriend(id, std::string(), name); };
    e.crossText = T(lang::S_CALL);
    e.squareText = T(lang::S_REMOVE);
    e.square = [id] {
        for (auto it = g_friends.begin(); it != g_friends.end(); ++it)
            if (it->id == id) {
                g_friends.erase(it);
                break;
            }
        SavePartyLists();
        Toast(T(lang::S_CHAT_REMOVED));
    };
    return e;
}

static Entry Header(const std::wstring& text) {
    Entry h = Info(text);
    h.header = true;
    return h;
}

// Si entraste en la llamada y sigues solo.
static void CallHint(std::vector<Entry>& v) {
    if (!g_callAlone) return;
    v.push_back(Info(T(lang::S_IF_NO_RING)));
    v.push_back(Action(L"\uE8A7", T(lang::S_OPEN_CHAT), [] { OpenDiscordLink(g_callDm, g_callUser); }));
}

static void SeeMyFriends() {
    g_dc.Upgrade(dc::Base64Url(dcwin::RandomBytes(32)));
    if (!g_dc.upgrading()) return;
    g_dcUpgradeAt = GetTickCount64() + 20000;
    g_dcLink.SetWanted(true);
    g_dcLink.Restart();  // Discord solo deja pedir permisos al abrir la conexión
    Toast(T(lang::S_ACCEPT_IN_DISCORD), 6000);
    LogLine(L"Discord: pedido ver los amigos");
}

static int StatusRank(dc::Presence p) {
    return p == dc::Presence::Online ? 0 : p == dc::Presence::Idle ? 1 : p == dc::Presence::Dnd ? 2 : 3;
}

static std::wstring StatusLine(const dc::Friend& f) {
    for (const auto& m : g_dc.members())
        if (m.id == f.id) return T(lang::S_IN_CALL);
    if (f.presence == dc::Presence::Unknown) return L"";
    if (f.presence != dc::Presence::Offline && !f.activity.empty()) {
        const lang::K verb = f.activityType == 0   ? lang::S_PLAYING_GAME
                             : f.activityType == 1 ? lang::S_STREAMING
                             : f.activityType == 2 ? lang::S_LISTENING
                             : f.activityType == 3 ? lang::S_WATCHING
                             : f.activityType == 5 ? lang::S_COMPETING
                                                   : lang::kNone;
        return verb == lang::kNone ? Wide(f.activity) : T(verb, {Wide(f.activity)});
    }
    switch (f.presence) {
        case dc::Presence::Online: return T(lang::S_ONLINE);
        case dc::Presence::Idle: return T(lang::S_IDLE);
        case dc::Presence::Dnd: return T(lang::S_DND);
        default: return T(lang::S_OFFLINE);
    }
}

static Entry FriendRow(const dc::Friend& f) {
    Entry e;
    e.icon = L"\uF004";
    e.label = Wide(f.name);
    e.detail = StatusLine(f);
    e.twoLines = e.oneLine = true;
    e.key = f.id;
    e.cover = true;
    e.image = dc::AvatarUrl(f.id, f.avatar);
    e.initial = e.label.substr(0, e.label.size() > 1 && IS_HIGH_SURROGATE(e.label[0]) ? 2 : 1);
    if (!e.initial.empty()) CharUpperBuffW(&e.initial[0], static_cast<DWORD>(e.initial.size()));
    e.dot = f.presence == dc::Presence::Unknown ? -1 : StatusRank(f.presence);
    const std::string user = f.id;
    const std::wstring name = e.label;
    e.press = [user, name] { CallFriend(g_dc.DmFor(user), user, name); };
    const std::string dm = g_dc.DmFor(user);
    e.phone = !dm.empty();
    e.crossText = dm.empty() ? T(lang::S_OPEN_PROFILE) : T(lang::S_CALL);
    if (!dm.empty()) {
        e.squareText = T(lang::S_CHAT);
        e.square = [dm] {
            LogLine(L"Discord: abrir un chat");
            g_dc.OpenChat(dm);
            OpenDiscordLink(dm, std::string());  // cierra el menú y trae Discord delante
        };
    }
    return e;
}

static void SavedSection(std::vector<Entry>& v, bool onlyUnknown) {
    std::vector<const Saved*> show;
    for (const auto& s : g_friends) {
        bool isFriend = false;
        if (onlyUnknown)
            for (const auto& f : g_dc.friends())
                if (g_dc.DmFor(f.id) == s.id) isFriend = true;
        if (!isFriend) show.push_back(&s);
    }
    if (show.empty()) return;
    v.push_back(Header(T(lang::S_SAVED_CHATS)));
    for (const Saved* s : show) v.push_back(SavedRow(*s));
}

static std::vector<Entry> BuildFriends() {
    std::vector<Entry> v;
    CallHint(v);
    const dc::Friends state = g_dc.friendsState();
    if (g_dc.friendScope() && state == dc::Friends::Loading) {
        v.push_back(Info(T(lang::S_LOADING_FRIENDS)));
        SavedSection(v, false);
        return v;
    }
    if (g_dc.friendScope() && state == dc::Friends::Ready) {
        std::vector<std::pair<std::wstring, const dc::Friend*>> list;
        bool anyPresence = false;
        for (const auto& f : g_dc.friends()) {
            list.push_back({Wide(f.name), &f});
            anyPresence |= f.presence != dc::Presence::Unknown;
        }
        std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
            const int ra = StatusRank(a.second->presence), rb = StatusRank(b.second->presence);
            if (ra != rb) return ra < rb;
            const int c = lstrcmpiW(a.first.c_str(), b.first.c_str());
            return c != 0 ? c < 0 : a.second->id < b.second->id;
        });
        if (list.empty()) {
            v.push_back(Info(T(lang::S_NO_FRIENDS)));
        } else if (!anyPresence) {
            v.push_back(Header(T(lang::S_FRIENDS)));
            for (const auto& f : list) v.push_back(FriendRow(*f.second));
        } else {
            v.push_back(Header(T(lang::S_CONNECTED)));
            size_t i = 0;
            for (; i < list.size() && StatusRank(list[i].second->presence) < 3; ++i)
                v.push_back(FriendRow(*list[i].second));
            if (!i) v.push_back(Info(T(lang::S_NOBODY_ONLINE)));
            if (i < list.size()) v.push_back(Header(T(lang::S_DISCONNECTED)));
            for (; i < list.size(); ++i) v.push_back(FriendRow(*list[i].second));
        }
        SavedSection(v, true);
        return v;
    }
    // Sin permiso para ver la lista: los chats que guardes a mano.
    const bool refused = g_dcNoFriends || g_dc.tokens().rung >= 2 || state == dc::Friends::Failed;
    if (refused) {
        v.push_back(Info(T(lang::S_FRIENDS_DENIED)));
        v.push_back(Info(T(lang::S_ASK_SOCIAL_SDK)));
        v.push_back(Action(L"\uE8A7", T(lang::S_HOW_TO_ASK), [] {
            OpenUrlAfterClose(L"https://discord.com/developers/applications/" +
                              std::wstring(g_dcAppId.begin(), g_dcAppId.end()));
        }));
    }
    if (!g_dc.friendScope()) v.push_back(Action(L"\uE716", T(lang::S_SEE_FRIENDS), [] { SeeMyFriends(); }));
    SavedSection(v, false);
    if (g_friends.size() < kMaxFriends) {
        v.push_back(Info(T(lang::S_ADD_CHAT_HELP)));
        v.push_back(Action(L"\uE8A7", T(lang::S_ADD_CHAT), [] { AddFriend(); }));
    } else {
        v.push_back(Info(T(lang::S_CHATS_FULL)));
    }
    return v;
}

static std::vector<Entry> BuildDiscordOptions() {
    std::vector<Entry> v;
    Entry sound;
    sound.kind = Kind::Toggle;
    sound.icon = L"\uE767";
    sound.label = T(lang::S_MESSAGE_SOUND);
    sound.on = g_dcSound;
    sound.press = [] {
        g_dcSound = !g_dcSound;
        sys::SetSetting(L"SonidoMensajes", g_dcSound ? 1 : 0);
    };
    v.push_back(sound);
    v.push_back(Action(L"\uE8B7", T(lang::S_CHANGE_ID), [] { PasteAppId(); }));
    Entry off = Action(L"\uE711", T(lang::S_DISCONNECT_DISCORD), [] {
        DisconnectDiscord();
        Pop();
    });
    off.confirm = true;
    off.confirmText = T(lang::S_CONFIRM_DISCONNECT);
    v.push_back(off);
    return v;
}

static void PushSwitchScreen(const std::string& channel, bool isFriend) {
    PushDiscordScreen(lang::S_ALREADY_ELSEWHERE, [channel, isFriend] {
        std::vector<Entry> v;
        v.push_back(Action(L"\uE7F5", T(lang::S_SWITCH_CHANNEL), [channel, isFriend] {
            g_dc.Join(channel, true, isFriend);
            Pop();
        }));
        v.push_back(Action(L"\uE711", T(lang::S_STAY), [] { Pop(); }));
        return v;
    });
}

static Entry SubScreen(const wchar_t* icon, const std::wstring& label, std::function<void()> press) {
    Entry e = Action(icon, label, std::move(press));
    e.kind = Kind::Submenu;
    return e;
}

// Lo que sale en la columna de la derecha al ponerte sobre "Party".
static std::vector<Entry> BuildParty() {
    std::vector<Entry> v;
    const Entry open = Action(L"\uE8A7", T(lang::S_OPEN_DISCORD), [] { OpenDiscord(); });
    if (g_dcAppId.empty()) {
        v.push_back(Info(T(lang::S_CONNECT_ONCE)));
        v.push_back(Action(L"\uE897", T(lang::S_HOW_TO_GET), [] {
            const std::string url = dc::GuideUrl(lang::Code(lang::Current()));
            OpenUrlAfterClose(std::wstring(url.begin(), url.end()));
        }));
        v.push_back(Action(L"\uE8B7", T(lang::S_PASTE_ID), [] { PasteAppId(); }));
        v.push_back(open);
        return v;
    }
    const dc::Status status = g_dc.status();
    if (status == dc::Status::Off) {
        v.push_back(Info(T(lang::S_DISCORD_CLOSED)));
        v.push_back(open);
        return v;
    }
    if (status == dc::Status::Connecting || status == dc::Status::Authorizing) {
        v.push_back(Info(status == dc::Status::Connecting ? T(lang::S_CONNECTING_DISCORD) : T(lang::S_ACCEPT_IN_DISCORD_LONG)));
        v.push_back(open);
        return v;
    }
    if (status == dc::Status::NeedAuth) {
        v.push_back(Action(L"\uE716", T(lang::S_CONNECT_DISCORD), [] { ConnectDiscord(); }));
        v.push_back(Action(L"\uE8B7", T(lang::S_CHANGE_ID), [] { PasteAppId(); }));
        v.push_back(open);
        return v;
    }
    if (g_dc.InCall()) {
        const std::wstring name = g_dc.channelName().empty() ? T(lang::S_CALL_SECTION) : Wide(g_dc.channelName());
        Entry call = SubScreen(L"\uE7F5", name, [name] { PushDiscordScreen(name, BuildMembers); });
        call.detail = PeopleText(static_cast<int>(g_dc.members().size()));
        call.twoLines = true;
        v.push_back(call);
    }
    Entry mic;
    mic.kind = Kind::Toggle;
    mic.icon = L"\uE720";
    mic.label = T(lang::S_MICROPHONE);
    mic.on = !g_dc.mute();  // lo que dice Discord
    mic.press = [] { g_dc.ToggleMic(); };
    v.push_back(mic);
    Entry sound = mic;
    sound.icon = L"\uE767";
    sound.label = T(lang::S_SOUND);
    sound.on = !g_dc.deaf();
    sound.press = [] { g_dc.ToggleSound(); };
    v.push_back(sound);
    if (g_dc.InCall()) v.push_back(Action(L"\uE711", T(lang::S_LEAVE_CALL), [] { g_dc.Leave(); }));
    v.push_back(SubScreen(L"\uE7F5", T(lang::S_VOICE_CHANNELS), [] {
        g_dc.LoadGuilds();
        PushDiscordScreen(lang::S_VOICE_CHANNELS, BuildChannels);
    }));
    CallHint(v);
    v.push_back(SubScreen(L"\uF004", T(lang::S_FRIENDS), [] {
        g_dc.RefreshFriends();
        PushDiscordScreen(lang::S_FRIENDS, BuildFriends);
    }));
    v.push_back(open);
    v.push_back(SubScreen(L"\uE713", T(lang::S_OPTIONS), [] { PushDiscordScreen(lang::S_OPTIONS, BuildDiscordOptions); }));
    return v;
}

// "Ya puedes llamar a X desde aquí": al abrir el menú (o ya, si está abierto).
static void LearnedToast() {
    if (g_learnedName.empty()) return;
    Toast(T(lang::S_CAN_CALL_NOW, {g_learnedName}), 4000);
    g_learnedName.clear();
}

static void DiscordEvent(const dc::Event& ev, ULONGLONG now) {
    switch (ev.type) {
        case dc::Event::Error:
            Logf(L"Discord: ERROR en %ls (codigo %d)", Wide(ev.stage).c_str(), ev.code);
            g_dcWantAuth = 0;
            ErrorToast(DiscordError(ev.err), 5000);
            break;
        case dc::Event::Message:
            if (g_dcSound) {
                snd::Play(snd::Message);
                if (!MenuVisible()) {  // el audio se enciende solo para esto
                    g_hiddenAt = 0;
                    g_soundOffAt = now + snd::DurationMs(snd::Message) + 500;
                }
            }
            break;
        case dc::Event::AlreadyIn:
            LogLine(L"Discord: ya estabas en otro canal");
            if (MenuVisible()) PushSwitchScreen(ev.arg, ev.isFriend);
            break;
        case dc::Event::CallOk:
            LogLine(L"Discord: llamada conectada");
            Toast(g_callName.empty() ? T(lang::S_CALLING_FRIEND) : T(lang::S_CALLING_NAME, {g_callName}), 3000);
            g_callCheckAt = now + 2000;
            break;
        case dc::Event::NoFriends:
            g_dcNoFriends = true;
            sys::SetSetting(L"DiscordSinAmigos", 1);
            ErrorToast(T(lang::S_FRIENDS_DENIED), 4000);
            break;
        case dc::Event::Note:
            if (ev.stage == "permisos")
                Logf(L"Discord: permisos, juego %d (avisos %d, amigos %d, chats %d)", ev.code, ev.count & 1,
                     (ev.count >> 1) & 1, (ev.count >> 2) & 1);
            else if (ev.stage != "cerrado")  // "cerrado" se anota al cambiar el estado
                Logf(L"Discord: %ls (codigo %d, cuenta %d)", Wide(ev.stage).c_str(), ev.code, ev.count);
            break;
        case dc::Event::FriendFailed:
            Logf(L"Discord: llamada fallida (codigo %d)", ev.code);
            if (ev.code == 4005 && !g_callUser.empty()) {  // chat olvidado: como si no se supiera
                if (MenuVisible()) UnknownFriend(g_callUser, g_callName);
                break;
            }
            Toast(T(lang::S_PRESS_CALL), 3000);
            g_dcOpenDm = ev.arg;
            g_dcOpenUser = g_callUser;
            g_dcOpenDepth = 0;
            g_dcOpenAt = now + 1500;  // un momento para leer el aviso
            break;
        case dc::Event::DmLookup: {
            if (ev.arg != g_lookupUser || g_lookupUser.empty()) break;
            g_lookupUser.clear();
            if (!MenuVisible()) break;  // ya lo has cerrado: no se llama a nadie
            snd::Press press;
            const size_t depth = g_stack.size();
            g_toast.clear();
            MarkDirty();
            if (ev.count) CallFriend(g_dc.DmFor(ev.arg), ev.arg, g_lookupName);
            else UnknownFriend(ev.arg, g_lookupName);
            PressSound(depth, snd::Select);
            break;
        }
        case dc::Event::Learned:
            g_learnedName = Wide(ev.name);
            if (MenuVisible()) LearnedToast();
            break;
        case dc::Event::SaveChats: {
            const std::string chats = g_dc.ChatsJson();
            if (chats.empty()) DeleteFileW(DiscordFile(L"chats.bin").c_str());
            else if (!dcwin::SaveSecret(DiscordFile(L"chats.bin"), chats))
                LogLine(L"Discord: ERROR al guardar los chats");
            break;
        }
        case dc::Event::FriendName:
            for (auto& f : g_friends)
                if (f.id == ev.arg) f.name = ev.name;
            SavePartyLists();
            break;
        case dc::Event::SaveTokens:
            if (!g_dc.tokens().empty() && g_dc.tokens().rung >= 0) {
                sys::SetSetting(L"DiscordPeldano", g_dc.tokens().rung);
                if (g_dc.tokens().rung <= 1) {
                    g_dcNoFriends = false;
                    sys::SetSetting(L"DiscordSinAmigos", 0);
                }
            }
            if (g_dc.tokens().empty()) DeleteFileW(DiscordFile(L"discord.bin").c_str());
            else if (!dcwin::SaveSecret(DiscordFile(L"discord.bin"), g_dc.tokens().ToJson()))
                LogLine(L"Discord: ERROR al guardar el permiso");
            break;
    }
}

// Se llama muchas veces por segundo; nada de aquí se queda esperando.
static void TickDiscord(ULONGLONG now) {
    // Primero la hora: si no, el saludo "caducaba" nada más abrir la conexión.
    g_dc.Tick(now, static_cast<int64_t>(std::time(nullptr)));
    for (const dcwin::Message& m : g_dcLink.Take()) {
        if (m.type == dcwin::Message::Opened)
            g_dc.Connect([](const std::string& bytes) { return g_dcLink.Write(bytes); });
        else if (m.type == dcwin::Message::Data)
            g_dc.Feed(m.data.data(), m.data.size());
        else if (m.type == dcwin::Message::Closed)
            g_dc.Disconnect();
        else
            g_dc.HttpDone(m.id, m.status, m.data);
    }
    if (g_dc.upgrading() && now > g_dcUpgradeAt) g_dc.CancelUpgrade();  // Discord no volvió
    if (g_dcWantAuth) {
        if (g_dc.status() == dc::Status::NeedAuth && !g_dc.rejected()) {
            g_dc.Authorize(dc::Base64Url(dcwin::RandomBytes(32)));
            if (g_dc.status() != dc::Status::NeedAuth) g_dcWantAuth = 0;
        } else if (g_dc.status() == dc::Status::Ready) {
            g_dcWantAuth = 0;
        }
        if (g_dcWantAuth && now > g_dcWantAuth) {
            g_dcWantAuth = 0;
            ErrorToast(g_dc.status() == dc::Status::Off ? T(lang::S_DISCORD_CLOSED_RETRY)
                                                        : DiscordError(dc::Err::Timeout),
                       4500);
        }
    }
    for (const auto& r : g_dc.TakeHttp()) g_dcLink.Post(r);
    for (const auto& ev : g_dc.TakeEvents()) DiscordEvent(ev, now);
    if (g_dc.wantsClose()) g_dcLink.Close();

    static dc::Status was = dc::Status::Off;
    static bool wasRejected = false;
    if (g_dc.status() != was) {
        was = g_dc.status();
        if (was == dc::Status::Ready) {
            g_dcLink.ResetBackoff();
            LogLine(L"Discord: conectado");
            for (const auto& f : g_friends)  // nombres que faltan y de quién es cada chat
                if (f.name.rfind("Chat ", 0) == 0 || (g_dc.friendScope() && !g_dc.dmScope()))
                    g_dc.FetchFriendName(f.id);
        } else if (was == dc::Status::Off && !g_dc.upgrading()) {
            LogLine(L"Discord: cerrado");
        }
    }
    if (g_dc.rejected() && !wasRejected) g_dcLink.SetWanted(false);  // con ese ID no se insiste
    wasRejected = g_dc.rejected();

    if (g_dcOpenAt && now >= g_dcOpenAt) {
        g_dcOpenAt = 0;
        if (!g_dcOpenDepth || (MenuVisible() && g_stack.size() == g_dcOpenDepth)) {
            if (g_dcOpenDm.empty()) OpenProfile(g_dcOpenUser);
            else OpenDiscordLink(g_dcOpenDm, g_dcOpenUser);
        }
    }
    if (g_callCheckAt && now >= g_callCheckAt) {
        g_callCheckAt = 0;
        if (g_dc.InCall() && g_dc.members().size() <= 1) {
            g_callAlone = true;
            Toast(T(lang::S_IF_NO_RING_TOAST), 5000);
            if (MenuVisible()) Rebuild();
        }
    }
    if (g_callAlone && (!g_dc.InCall() || g_dc.members().size() > 1)) {
        g_callAlone = false;
        if (MenuVisible()) Rebuild();
    }

    if (!MenuVisible() || g_stack.empty()) return;
    if (g_stack.back().main && g_flyKey == lang::S_PARTY) g_dc.ClearUnread();
    const std::wstring badge = PartyBadge();
    if (g_dc.revision() != g_dcSeen) {
        g_dcSeen = g_dc.revision();
        Screen& s = g_stack.back();
        if (s.priv || (s.main && (g_flyKey == lang::S_PARTY || badge != g_dcBadge))) Rebuild();
        g_dcBadge = badge;
    }
}
