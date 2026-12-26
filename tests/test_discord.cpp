// Pruebas del cliente de Discord contra un Discord de mentira (no usa Windows).
// g++ -std=c++17 -Wall -Wextra tests/test_discord.cpp src/discord.cpp -o /tmp/t && /tmp/t
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "../src/discord.h"
#include "../src/music_core.h"
#include "../third_party/json/json.hpp"

using json = nlohmann::json;

static int failures = 0, passed = 0;
#define CHECK(x) \
    do { if (!(x)) { printf("FALLO linea %d: %s\n", __LINE__, #x); ++failures; } else ++passed; } while (0)

static const char* const kApp = "123456789012345678";
static const std::string kVerifier = "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk";
static const char* const kRoom = "200000000000000001";
static const char* const kDm = "300000000000000001";

struct Sent {
    int op;
    json body;
};

// Discord de mentira: guarda lo que le mandan y contesta lo que la prueba diga.
struct Fake {
    dc::Client c;
    dc::Framer rx;
    std::vector<Sent> all;
    size_t read = 0;
    uint64_t now = 1000;
    int64_t unix = 1700000000;

    void Open() {
        rx.Reset();
        c.Connect([this](const std::string& b) {
            rx.Feed(b.data(), b.size());
            int op;
            std::string p;
            while (rx.Next(op, p)) all.push_back({op, json::parse(p, nullptr, false)});
            return true;
        });
    }
    void Give(int op, const json& j) {
        const std::string s = dc::Pack(op, j.dump());
        c.Feed(s.data(), s.size());
    }
    void Tick(uint64_t ms = 100) {
        now += ms;
        c.Tick(now, unix);
    }
    void Ready() { Give(1, {{"cmd", "DISPATCH"}, {"evt", "READY"}, {"data", json::object()}}); }
    void Event(const char* evt, const json& data) { Give(1, {{"cmd", "DISPATCH"}, {"evt", evt}, {"data", data}}); }
    // El último mandato "cmd" enviado.
    json Last(const std::string& cmd) {
        for (size_t i = all.size(); i-- > 0;)
            if (all[i].op == 1 && all[i].body.value("cmd", "") == cmd) return all[i].body;
        return json();
    }
    int Count(const std::string& cmd) {
        int n = 0;
        for (const auto& s : all)
            if (s.op == 1 && s.body.value("cmd", "") == cmd) ++n;
        return n;
    }
    bool Subscribed(const char* evt) {
        for (const auto& s : all)
            if (s.op == 1 && s.body.value("cmd", "") == "SUBSCRIBE" && s.body.value("evt", "") == evt) return true;
        return false;
    }
    void Reply(const std::string& cmd, const json& data, bool error = false) {
        const json q = Last(cmd);
        CHECK(!q.is_null());
        if (q.is_null()) return;
        json r = {{"cmd", cmd}, {"nonce", q["nonce"]}, {"data", data}};
        if (error) r["evt"] = "ERROR";
        Give(1, r);
    }
    std::vector<dc::Event> events() {  // sin las notas para el registro
        std::vector<dc::Event> out;
        for (auto& e : c.TakeEvents())
            if (e.type != dc::Event::Note) out.push_back(e);
        return out;
    }
    std::vector<dc::Event> errors() {
        std::vector<dc::Event> out;
        for (auto& e : c.TakeEvents())
            if (e.type == dc::Event::Error) out.push_back(e);
        return out;
    }
    void Start() {
        c.SetClientId(kApp);
        Tick();
        Open();
        Ready();
    }
    // Permiso aceptado y canje hecho; se queda esperando AUTHENTICATE.
    void Grant() {
        c.Authorize(kVerifier);
        Reply("AUTHORIZE", {{"code", "el-codigo"}});
        auto http = c.TakeHttp();
        CHECK(http.size() == 1);
        c.HttpDone(http[0].id, 200, R"({"access_token":"acc1","refresh_token":"ref1","expires_in":604800})");
    }
    void Login() {
        Start();
        Grant();
        Reply("AUTHENTICATE", {{"user", {{"id", "yo"}}},
                               {"scopes", {"rpc", "rpc.voice.read", "rpc.voice.write", "rpc.notifications.read"}}});
        Reply("GET_VOICE_SETTINGS", {{"mute", false}, {"deaf", false}});
        Reply("GET_SELECTED_VOICE_CHANNEL", nullptr);
        c.TakeEvents();
    }
};

static bool Has(const json& list, const char* what) {
    for (const auto& x : list)
        if (x == what) return true;
    return false;
}

static json Friendly(const std::string& id, const std::string& name, const char* status, int type = 1) {
    return {{"type", type}, {"user", {{"id", id}, {"username", name}}}, {"presence", {{"status", status}}}};
}
static std::string Uid(int n) { return std::to_string(400000000000000000ull + n); }

static const json kAll = {"rpc",          "rpc.voice.read",     "rpc.voice.write", "rpc.notifications.read",
                          "identify",     "relationships.read", "dm_channels.read"};

// Entra con todos los permisos, con la lista de amigos pedida.
static void Social(Fake& f, const json& scopes = kAll) {
    f.Start();
    f.Grant();
    f.Reply("AUTHENTICATE", {{"user", {{"id", "yo"}}}, {"scopes", scopes}});
}

static std::vector<dc::HttpRequest> Gets(Fake& f) {
    std::vector<dc::HttpRequest> out;
    for (auto& r : f.c.TakeHttp())
        if (!r.bearer.empty()) out.push_back(r);
    return out;
}

static void Friends() {
    // Lectura de la lista: datos raros
    {
        std::vector<dc::Friend> l;
        CHECK(!dc::ParseRelationships("{roto", l) && !dc::ParseRelationships("{\"message\":\"401\"}", l));
        CHECK(dc::ParseRelationships("[]", l) && l.empty());
        const json odd = json::array(
            {json(nullptr), 7, "x", json::object(), {{"type", 1}}, {{"type", 1}, {"user", nullptr}},
             {{"type", "1"}, {"user", {{"id", 400000000000000001ull}, {"username", "num"}}}},  // todo al revés
             {{"type", 1}, {"id", Uid(2)}, {"user", {{"global_name", "Dos"}, {"username", "d"}}}, {"presence", 5}},
             {{"type", 2}, {"user", {{"id", Uid(3)}, {"username", "bloqueado"}}}},
             {{"type", 1}, {"user", {{"id", "abc"}, {"username", "malo"}}}},
             {{"type", 1}, {"user", {{"id", Uid(4)}, {"username", 9}, {"avatar", "../x"}}}},
             {{"type", 1},
              {"user", {{"id", Uid(5)}, {"global_name", nullptr}, {"username", "cinco"}, {"avatar", "a_1f"}}},
              {"presence", {{"status", "dnd"}, {"activities", {{{"type", 4}, {"name", "Custom"}},
                                                               {{"type", 0}, {"name", "Juego"}}}}}}},
             {{"type", 1}, {"user", {{"id", Uid(5)}, {"username", "repetido"}}}}});
        CHECK(dc::ParseRelationships(odd.dump(), l) && l.size() == 3);
        CHECK(l.size() == 3 && l[0].id == Uid(1) && l[1].name == "Dos" && l[1].presence == dc::Presence::Unknown);
        CHECK(l.size() == 3 && l[2].name == "cinco" && l[2].avatar == "a_1f" && l[2].activity == "Juego" &&
              l[2].presence == dc::Presence::Dnd);
        std::map<std::string, std::string> dm;
        const json chats = json::array({{{"type", 1}, {"id", kDm}, {"recipients", {{{"id", Uid(1)}}}}},
                                        {{"type", 3}, {"id", kRoom}, {"recipients", {{{"id", Uid(2)}}}}},
                                        {{"type", 1}, {"id", "../x"}, {"recipients", {{{"id", Uid(2)}}}}},
                                        {{"type", 1}, {"id", kDm}, {"recipients", json::array()}},
                                        5});
        CHECK(dc::ParseDmChannels(chats.dump(), dm) && dm.size() == 1 && dm[Uid(1)] == kDm);
    }
    // Enlaces: solo con identificadores buenos
    {
        CHECK(dc::ValidId(kDm) && !dc::ValidId("1234567890123456") && !dc::ValidId("123456789012345678901"));
        CHECK(!dc::ValidId("30000000000000000a") && !dc::ValidId("../../30000000000000"));
        CHECK(dc::ChatUrl(kDm, Uid(1)) == std::string("discord://-/channels/@me/") + kDm);
        CHECK(dc::ChatUrl("", Uid(1)) == "discord://-/users/" + Uid(1));
        CHECK(dc::ChatUrl("x\" & calc", "y").empty());
        CHECK(dc::AvatarUrl(Uid(1), "a_0f") == "https://cdn.discordapp.com/avatars/" + Uid(1) + "/a_0f.png?size=128");
        CHECK(dc::AvatarUrl(Uid(1), "").empty() && dc::AvatarUrl(Uid(1), "a/b").empty() && dc::AvatarUrl("1", "a").empty());
    }
    // 300 amigos, cambios de estado, chats y refresco
    {
        Fake f;
        Social(f);
        CHECK(f.c.friendScope() && f.c.dmScope() && f.c.friendsState() == dc::Friends::Loading);
        CHECK(f.Count("GET_RELATIONSHIPS") == 1 && f.Subscribed("RELATIONSHIP_UPDATE"));
        auto http = Gets(f);
        CHECK(http.size() == 1 && http[0].path == "/api/v10/users/@me/channels" && http[0].bearer == "acc1");
        f.c.HttpDone(http.at(0).id, 200,
                     json::array({{{"type", 1}, {"id", kDm}, {"recipients", {{{"id", Uid(7)}}}}}}).dump());
        CHECK(f.c.DmFor(Uid(7)) == kDm && f.c.DmFor(Uid(8)).empty());
        json list = json::array();
        for (int i = 0; i < 300; ++i)
            list.push_back(Friendly(Uid(i), "amigo" + std::to_string(i), i < 40 ? "online" : "offline"));
        f.Reply("GET_RELATIONSHIPS", {{"relationships", list}});
        CHECK(f.c.friendsState() == dc::Friends::Ready && f.c.friends().size() == 300 && f.c.onlineFriends() == 40);
        const uint32_t rev = f.c.revision();
        f.Event("RELATIONSHIP_UPDATE", Friendly(Uid(200), "amigo200", "idle"));
        CHECK(f.c.onlineFriends() == 41 && f.c.revision() != rev);
        f.Event("RELATIONSHIP_UPDATE", {{"type", 1}, {"user", {{"id", Uid(200)}}}});  // sin presencia
        CHECK(f.c.onlineFriends() == 41);
        f.Event("RELATIONSHIP_UPDATE", {{"type", 0}, {"id", Uid(200)}});
        CHECK(f.c.friends().size() == 299 && f.c.onlineFriends() == 40);
        f.Event("RELATIONSHIP_UPDATE", Friendly(Uid(900), "nuevo", "online"));
        CHECK(f.c.friends().size() == 300);
        f.c.RefreshFriends();
        CHECK(f.Count("GET_RELATIONSHIPS") == 1);  // hace menos de 15 s
        f.Tick(16000);
        f.c.RefreshFriends();
        CHECK(f.Count("GET_RELATIONSHIPS") == 2);
        CHECK(f.Count("SET_VOICE_SETTINGS") == 0 && f.Count("SET_USER_VOICE_SETTINGS") == 0);
    }
    // Sin el mandato: se prueba la otra vía una vez; si falla, se dice
    {
        Fake f;
        Social(f);
        Gets(f);
        f.Reply("GET_RELATIONSHIPS", {{"code", 4002}, {"message", "Invalid command"}}, true);
        auto http = Gets(f);
        CHECK(http.size() == 1 && http[0].path == "/api/v10/users/@me/relationships");
        f.c.HttpDone(http.at(0).id, 401, R"({"message":"401: Unauthorized"})");
        CHECK(f.c.friendsState() == dc::Friends::Failed && Gets(f).empty());

        Fake g;
        Social(g);
        Gets(g);
        g.Reply("GET_RELATIONSHIPS", {{"code", 4002}}, true);
        http = Gets(g);
        g.c.HttpDone(http.at(0).id, 200,
                     json::array({{{"type", 1}, {"user", {{"id", Uid(1)}, {"username", "uno"}}}}}).dump());
        CHECK(g.c.friendsState() == dc::Friends::Ready && g.c.friends().size() == 1);
    }
    // Sin permiso de amigos: no se pide nada
    {
        Fake f;
        f.Login();
        CHECK(!f.c.friendScope() && f.Count("GET_RELATIONSHIPS") == 0 && Gets(f).empty());
        f.c.RefreshFriends();
        CHECK(f.Count("GET_RELATIONSHIPS") == 0);
    }
    // "Ver mis amigos": la sesión vieja sigue hasta que la nueva funciona
    {
        const auto old = [](Fake& f) {
            f.Login();
            f.c.Upgrade(kVerifier);
            CHECK(f.c.upgrading());
            f.c.Disconnect();  // la aplicación vuelve a abrir la tubería
            f.Open();
            f.Ready();
            CHECK(Has(f.Last("AUTHORIZE")["args"]["scopes"], "relationships.read"));
            CHECK(f.c.tokens().access == "acc1");
        };
        const auto back = [](Fake& f) {  // entra otra vez con el permiso de antes
            CHECK(!f.c.upgrading() && f.Last("AUTHENTICATE")["args"]["access_token"] == "acc1");
            CHECK(f.c.tokens().access == "acc1" && f.c.tokens().refresh == "ref1");
            f.Reply("AUTHENTICATE", {{"user", {{"id", "yo"}}}});
            CHECK(f.c.status() == dc::Status::Ready);
            for (auto& e : f.c.TakeEvents()) CHECK(e.type != dc::Event::SaveTokens);
        };
        {
            Fake f;  // dices que no
            old(f);
            f.Reply("AUTHORIZE", {{"code", 5000}, {"message", "access_denied"}}, true);
            back(f);
        }
        {
            Fake f;  // no admite ningún permiso de amigos: 3 intentos y se deja
            old(f);
            for (int i = 0; i < 3; ++i) f.Reply("AUTHORIZE", {{"code", 4006}, {"message", "invalid_scope"}}, true);
            CHECK(f.Count("AUTHORIZE") == 4);  // 1 de entrar + 3 de ahora
            bool none = false;
            for (auto& e : f.c.TakeEvents()) none |= e.type == dc::Event::NoFriends;
            CHECK(none);
            back(f);
        }
        {
            Fake f;  // falla el canje
            old(f);
            f.Reply("AUTHORIZE", {{"code", "c2"}});
            auto http = f.c.TakeHttp();
            f.c.HttpDone(http.at(0).id, 400, R"({"error":"invalid_grant"})");
            back(f);
        }
        {
            Fake f;  // el permiso nuevo no deja entrar
            old(f);
            f.Reply("AUTHORIZE", {{"code", "c2"}});
            auto http = f.c.TakeHttp();
            f.c.HttpDone(http.at(0).id, 200, R"({"access_token":"acc2","refresh_token":"ref2","expires_in":100})");
            CHECK(f.c.tokens().access == "acc1");
            f.Reply("AUTHENTICATE", {{"code", 4009}}, true);
            back(f);
        }
        {
            Fake f;  // Discord se cierra a medias
            old(f);
            f.c.Disconnect();
            CHECK(!f.c.upgrading() && f.c.tokens().access == "acc1");
        }
        {
            Fake f;  // nadie contesta al aviso
            old(f);
            f.Tick(121000);
            back(f);
        }
        {
            Fake f;  // sale bien
            old(f);
            f.Reply("AUTHORIZE", {{"code", "c2"}});
            auto http = f.c.TakeHttp();
            f.c.HttpDone(http.at(0).id, 200, R"({"access_token":"acc2","refresh_token":"ref2","expires_in":100})");
            CHECK(f.Last("AUTHENTICATE")["args"]["access_token"] == "acc2");
            f.Reply("AUTHENTICATE", {{"user", {{"id", "yo"}}}, {"scopes", kAll}});
            CHECK(f.c.tokens().access == "acc2" && f.c.tokens().rung == 0 && f.c.friendScope() && !f.c.upgrading());
            bool saved = false;
            for (auto& e : f.c.TakeEvents()) saved |= e.type == dc::Event::SaveTokens;
            CHECK(saved);
        }
    }
    // Llamar a un amigo: éxito, ya estás en otro canal y fallo
    {
        Fake f;
        Social(f);
        f.c.Join(kDm, false, true);
        CHECK(f.Last("SELECT_VOICE_CHANNEL")["args"] == json({{"channel_id", kDm}, {"timeout", 5}}));
        f.c.TakeEvents();
        f.Reply("SELECT_VOICE_CHANNEL", json::object());
        auto ev = f.events();
        CHECK(ev.size() == 1 && ev[0].type == dc::Event::CallOk && ev[0].arg == kDm);
        f.c.Join(kDm, false, true);
        f.Reply("SELECT_VOICE_CHANNEL", {{"code", 5003}}, true);
        ev = f.events();
        CHECK(ev.size() == 1 && ev[0].type == dc::Event::AlreadyIn && ev[0].isFriend);
        f.c.Join(kDm, true, true);
        f.Reply("SELECT_VOICE_CHANNEL", {{"code", 4005}}, true);
        ev = f.events();
        CHECK(ev.size() == 1 && ev[0].type == dc::Event::FriendFailed && ev[0].code == 4005);
        f.c.Join(kDm, false, true);
        f.Tick(20000);  // nadie contesta
        ev = f.events();
        CHECK(ev.size() == 1 && ev[0].type == dc::Event::FriendFailed);
    }
}

static json Person(const char* id, const char* name, bool mute = false) {
    return {{"user", {{"id", id}, {"username", name}}}, {"nick", name}, {"volume", 100},
            {"mute", false}, {"voice_state", {{"mute", false}, {"deaf", false}, {"self_mute", mute}}}};
}

int main() {
    // PKCE: el ejemplo de la RFC 7636
    CHECK(dc::Challenge(kVerifier) == "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM");

    // Trozos: de uno en uno, dos juntos, tamaño imposible y basura
    {
        dc::Framer f;
        const std::string two = dc::Pack(1, "{\"a\":1}") + dc::Pack(3, "x");
        int op = 0, got = 0;
        std::string p;
        for (char ch : two) {
            f.Feed(&ch, 1);
            while (f.Next(op, p)) ++got;
        }
        CHECK(got == 2 && op == 3 && p == "x");
        std::string huge = dc::Pack(1, "");
        huge[7] = 0x7F;
        f.Feed(huge.data(), huge.size());
        CHECK(!f.Next(op, p) && f.broken());
    }
    // Lo pegado
    {
        std::string id;
        CHECK(dc::ParseAppId("  1585801807244959938\r\n", id) && id == "1585801807244959938");
        CHECK(!dc::ParseAppId("1234", id));
        CHECK(!dc::ParseAppId("123456789012345678901", id));
        CHECK(!dc::ParseAppId("el id es 123456789012345678", id));
        CHECK(dc::ParseDmLink("https://discord.com/channels/@me/300000000000000001", id) && id == kDm);
        CHECK(dc::ParseDmLink("300000000000000001", id));
        CHECK(!dc::ParseDmLink("https://example.com/channels/@me/300000000000000001", id));
        CHECK(!dc::ParseDmLink("https://discord.com/channels/123456789012345678/300000000000000001", id));
    }
    // Saludo y ping
    {
        Fake f;
        f.c.SetClientId(kApp);
        f.Tick();
        f.Open();
        CHECK(f.all.size() == 1 && f.all[0].op == 0 && f.all[0].body["v"] == 1 && f.all[0].body["client_id"] == kApp);
        f.Give(3, {{"n", 7}});
        CHECK(f.all.back().op == 4 && f.all.back().body["n"] == 7);
        f.Ready();
        CHECK(f.c.status() == dc::Status::NeedAuth);
        CHECK(f.Count("AUTHORIZE") == 0);  // nunca solo
    }
    // Permiso, canje (PKCE, sin secreto) y entrada
    {
        Fake f;
        f.Start();
        f.c.Authorize(kVerifier);
        const json a = f.Last("AUTHORIZE");
        CHECK(a["args"]["code_challenge"] == "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM");
        CHECK(a["args"]["code_challenge_method"] == "S256");
        CHECK(a["args"]["scopes"].size() == 7);
        CHECK(!a["args"].contains("client_secret"));
        f.Reply("AUTHORIZE", {{"code", "el-codigo"}});
        auto http = f.c.TakeHttp();
        CHECK(http.size() == 1 && http[0].path == "/api/oauth2/token");
        CHECK(http[0].body.find("grant_type=authorization_code") != std::string::npos);
        CHECK(http[0].body.find("redirect_uri=http%3A%2F%2F127.0.0.1") != std::string::npos);
        CHECK(http[0].body.find("code_verifier=" + kVerifier) != std::string::npos);
        CHECK(http[0].body.find("secret") == std::string::npos);
        f.c.HttpDone(http[0].id, 200, R"({"access_token":"acc1","refresh_token":"ref1","expires_in":604800})");
        CHECK(f.Last("AUTHENTICATE")["args"]["access_token"] == "acc1");
        f.Reply("AUTHENTICATE", {{"user", {{"id", "yo"}}}});
        CHECK(f.c.status() == dc::Status::Ready);
        CHECK(f.Subscribed("VOICE_SETTINGS_UPDATE") && f.Subscribed("VOICE_CHANNEL_SELECT"));
        CHECK(f.Subscribed("NOTIFICATION_CREATE"));
        dc::Tokens back;
        CHECK(dc::Tokens::FromJson(f.c.tokens().ToJson(), back) && back.refresh == "ref1" && back.clientId == kApp);
    }
    // Errores del permiso
    {
        Fake f;
        f.Start();
        f.c.Authorize(kVerifier);
        f.Reply("AUTHORIZE", {{"code", 5000}, {"message", "OAuth2 Error: access_denied"}}, true);
        auto e = f.errors();
        CHECK(e.size() == 1 && e[0].err == dc::Err::Denied && f.c.status() == dc::Status::NeedAuth);
    }
    {
        Fake f;  // permisos que Discord no admite: escalera completa, sin bucles
        f.Start();
        f.c.Authorize(kVerifier);
        const bool want[5][3] = {{1, 1, 1}, {1, 1, 0}, {1, 0, 1}, {1, 0, 0}, {0, 0, 0}};  // avisos, amigos, chats
        for (int i = 0; i < 5; ++i) {
            CHECK(f.Count("AUTHORIZE") == i + 1);
            const json s = f.Last("AUTHORIZE")["args"]["scopes"];
            CHECK(Has(s, "rpc") && Has(s, "identify") && Has(s, "rpc.voice.write"));
            CHECK(Has(s, "rpc.notifications.read") == want[i][0]);
            CHECK(Has(s, "relationships.read") == want[i][1]);
            CHECK(Has(s, "dm_channels.read") == want[i][2]);
            f.Reply("AUTHORIZE", {{"code", i % 2 ? 4006 : 5000}, {"message", i % 2 ? "Not allowed" : "Invalid scope"}},
                    true);
        }
        auto e = f.errors();
        CHECK(f.Count("AUTHORIZE") == 5 && e.size() == 1 && e[0].err == dc::Err::NotAllowed);
    }
    {
        // Error genérico: al instante es por los permisos; tras un rato, no.
        Fake f;
        f.Start();
        f.c.Authorize(kVerifier);
        f.Tick(200);
        f.Reply("AUTHORIZE", {{"code", 5000}, {"message", "Unknown error"}}, true);
        CHECK(f.Count("AUTHORIZE") == 2 && f.errors().empty());
        f.Tick(8000);
        f.Reply("AUTHORIZE", {{"code", 5000}, {"message", "Unknown error"}}, true);
        CHECK(f.Count("AUTHORIZE") == 2 && f.errors().size() == 1);
    }
    {
        // Si dices que no, se para (aunque sea al instante)
        Fake f;
        f.Start();
        f.c.Authorize(kVerifier);
        f.Reply("AUTHORIZE", {{"code", 4006}, {"message", "scope"}}, true);
        f.Reply("AUTHORIZE", {{"code", 5000}, {"message", "access_denied"}}, true);
        auto e = f.errors();
        CHECK(f.Count("AUTHORIZE") == 2 && e.size() == 1 && e[0].err == dc::Err::Denied);
    }
    {
        // Se recuerda el juego de permisos que funcionó
        Fake f;
        f.c.SetStartRung(3);
        f.Start();
        f.Grant();
        CHECK(!Has(f.Last("AUTHORIZE")["args"]["scopes"], "relationships.read") && f.c.tokens().rung == 3);
        dc::Tokens back;
        CHECK(dc::Tokens::FromJson(f.c.tokens().ToJson(), back) && back.rung == 3);
    }
    {
        Fake f;
        f.Start();
        f.c.Authorize(kVerifier);
        f.Tick(121000);  // nadie contesta
        auto e = f.errors();
        CHECK(e.size() == 1 && e[0].err == dc::Err::Timeout);
    }
    // Errores del canje
    {
        const struct {
            int status;
            const char* body;
            dc::Err want;
        } cases[] = {
            {401, R"({"error":"invalid_client"})", dc::Err::PublicClient},
            {400, R"({"error":"unauthorized_client"})", dc::Err::PublicClient},
            {400, R"({"error":"invalid_request","error_description":"Invalid \"redirect_uri\""})", dc::Err::Redirect},
            {0, "", dc::Err::Timeout},
            {200, "<html>", dc::Err::Generic},
        };
        for (const auto& k : cases) {
            Fake f;
            f.Start();
            f.c.Authorize(kVerifier);
            f.Reply("AUTHORIZE", {{"code", "x"}});
            auto http = f.c.TakeHttp();
            f.c.HttpDone(http.at(0).id, k.status, k.body);
            auto e = f.errors();
            CHECK(e.size() == 1 && e[0].err == k.want && f.c.status() == dc::Status::NeedAuth);
        }
    }
    // Renovar un permiso caducado, y permiso que ya no vale
    {
        Fake f;
        dc::Tokens t;
        t.access = "viejo";
        t.refresh = "ref0";
        t.clientId = kApp;
        t.expires = 1000;
        f.c.SetTokens(t);
        f.Start();
        auto http = f.c.TakeHttp();
        CHECK(http.size() == 1 && http[0].body.find("grant_type=refresh_token&refresh_token=ref0") == 0);
        CHECK(http[0].body.find("secret") == std::string::npos);
        f.c.HttpDone(http.at(0).id, 200, R"({"access_token":"nuevo","refresh_token":"ref2","expires_in":100})");
        CHECK(f.Last("AUTHENTICATE")["args"]["access_token"] == "nuevo");

        Fake g;
        g.c.SetTokens(t);
        g.Start();
        http = g.c.TakeHttp();
        g.c.HttpDone(http.at(0).id, 400, R"({"error":"invalid_grant"})");
        CHECK(g.c.tokens().empty() && g.c.status() == dc::Status::NeedAuth);
    }
    // ID que Discord no conoce
    {
        Fake f;
        f.c.SetClientId(kApp);
        f.Tick();
        f.Open();
        f.Give(2, {{"code", 4000}, {"message", "Invalid Client ID"}});
        auto e = f.errors();
        CHECK(f.c.wantsClose() && f.c.rejected() && e.size() == 1 && e[0].err == dc::Err::NotAllowed);
    }
    // Micrófono y sonido: solo el campo cambiado, y vuelta atrás si falla
    {
        Fake f;
        f.Login();
        f.c.ToggleMic();
        CHECK(f.c.mute() && f.Last("SET_VOICE_SETTINGS")["args"] == json({{"mute", true}}));
        f.Reply("SET_VOICE_SETTINGS", {{"code", 4000}}, true);
        CHECK(!f.c.mute() && f.errors().size() == 1);
        f.c.ToggleSound();
        CHECK(f.c.deaf() && f.Last("SET_VOICE_SETTINGS")["args"] == json({{"deaf", true}}));
        f.Event("VOICE_SETTINGS_UPDATE", {{"mute", true}, {"deaf", true}});
        CHECK(f.c.mute() && f.c.deaf());
    }
    // Entrar, 5003, salir y eventos del canal
    {
        Fake f;
        f.Login();
        f.c.Join(kRoom, false, false);
        CHECK(!f.Last("SELECT_VOICE_CHANNEL")["args"].contains("force"));
        f.Reply("SELECT_VOICE_CHANNEL", {{"code", 5003}}, true);
        auto ev = f.events();
        CHECK(ev.size() == 1 && ev[0].type == dc::Event::AlreadyIn && ev[0].arg == kRoom);
        CHECK(f.Count("SELECT_VOICE_CHANNEL") == 1);  // no se fuerza solo
        f.c.Join(kRoom, true, false);
        CHECK(f.Last("SELECT_VOICE_CHANNEL")["args"]["force"] == true);
        f.Reply("SELECT_VOICE_CHANNEL", json::object());
        f.Event("VOICE_CHANNEL_SELECT", {{"channel_id", kRoom}});
        f.Reply("GET_SELECTED_VOICE_CHANNEL",
                {{"id", kRoom}, {"name", "Sala"}, {"voice_states", {Person("yo", "Yo"), Person("p2", "Dos")}}});
        CHECK(f.c.InCall() && f.c.channelName() == "Sala" && f.c.members().size() == 2 && f.c.members()[0].self);
        CHECK(f.Subscribed("SPEAKING_START") && f.Subscribed("VOICE_STATE_DELETE"));
        f.Event("VOICE_STATE_CREATE", Person("p3", "Tres", true));
        CHECK(f.c.members().size() == 3 && f.c.members()[2].mute);
        f.Event("SPEAKING_START", {{"user_id", "p2"}});
        CHECK(f.c.members()[1].speaking);
        f.Event("VOICE_STATE_UPDATE", Person("p2", "Dos", true));
        CHECK(f.c.members()[1].speaking && f.c.members()[1].mute);
        f.Event("SPEAKING_STOP", {{"user_id", "p2"}});
        CHECK(!f.c.members()[1].speaking);
        f.Event("VOICE_STATE_DELETE", Person("p3", "Tres"));
        CHECK(f.c.members().size() == 2);
        f.c.SetUserVolume("p2", 500);
        CHECK(f.Last("SET_USER_VOICE_SETTINGS")["args"] == json({{"user_id", "p2"}, {"volume", 200}}));
        f.c.ToggleUserMute("p2");
        CHECK(f.Last("SET_USER_VOICE_SETTINGS")["args"] == json({{"user_id", "p2"}, {"mute", true}}));
        f.c.Leave();
        CHECK(f.Last("SELECT_VOICE_CHANNEL")["args"]["channel_id"].is_null());
        f.Event("VOICE_CHANNEL_SELECT", {{"channel_id", nullptr}});
        CHECK(!f.c.InCall() && f.c.members().empty() && f.Count("UNSUBSCRIBE") == 5);
    }
    // Amigo al que no se puede llamar
    {
        Fake f;
        f.Login();
        f.c.Join(kDm, false, true);
        f.Reply("SELECT_VOICE_CHANNEL", {{"code", 4005}}, true);
        auto ev = f.events();
        CHECK(ev.size() == 1 && ev[0].type == dc::Event::FriendFailed && ev[0].arg == kDm);
    }
    // Servidores, canales y nombre de un amigo
    {
        Fake f;
        f.Login();
        f.c.LoadGuilds();
        f.Reply("GET_GUILDS", {{"guilds", {{{"id", "g1"}, {"name", "Uno"}}}}});
        CHECK(f.c.guilds().size() == 1 && !f.c.guildsLoading());
        f.c.LoadChannels("g1");
        f.Reply("GET_CHANNELS", {{"channels", {{{"id", "a"}, {"name", "texto"}, {"type", 0}},
                                               {{"id", "b"}, {"name", "voz"}, {"type", 2}},
                                               {{"id", "d"}, {"name", "escenario"}, {"type", 13}}}}});
        CHECK(f.c.channels("g1") && f.c.channels("g1")->size() == 2);
        f.Reply("GET_CHANNEL", {{"voice_states", {Person("p2", "Dos")}}});
        CHECK((*f.c.channels("g1"))[1].people == 1);
        f.c.FetchFriendName(kDm);
        f.Reply("GET_CHANNEL", {{"recipients", {{{"id", "p2"}, {"username", "Dos"}}}}});
        auto ev = f.events();
        CHECK(ev.size() == 1 && ev[0].type == dc::Event::FriendName && ev[0].name == "Dos");
    }
    // Mensajes: solo se cuentan
    {
        Fake f;
        f.Login();
        f.Event("NOTIFICATION_CREATE", {{"body", "secreto"}, {"title", "alguien"}});
        f.Event("NOTIFICATION_CREATE", {{"body", "otro"}});
        auto ev = f.events();
        CHECK(f.c.unread() == 2 && ev.size() == 2 && ev[0].arg.empty() && ev[0].name.empty());
        f.c.ClearUnread();
        CHECK(f.c.unread() == 0);
    }
    // Basura, tamaño imposible y corte a la mitad
    {
        Fake f;
        f.Login();
        const std::string junk = dc::Pack(1, "{esto no es json") + dc::Pack(1, "[1,2]") + dc::Pack(1, "{\"cmd\":5}");
        f.c.Feed(junk.data(), junk.size());
        CHECK(f.c.status() == dc::Status::Ready && !f.c.wantsClose());
        std::string huge = dc::Pack(1, "");
        huge[7] = 0x40;
        f.c.Feed(huge.data(), huge.size());
        CHECK(f.c.wantsClose());

        Fake g;
        g.Login();
        const std::string half = dc::Pack(1, "{\"cmd\":\"DISPATCH\"}").substr(0, 11);
        g.c.Feed(half.data(), half.size());
        g.c.Disconnect();
        CHECK(g.c.status() == dc::Status::Off && !g.c.InCall());
        g.c.ToggleMic();
        g.c.Join(kRoom, false, false);
        CHECK(g.Count("SET_VOICE_SETTINGS") == 0 && g.Count("SELECT_VOICE_CHANNEL") == 0);
        g.Open();  // la media trama vieja no estorba
        g.Ready();
        CHECK(g.Count("AUTHENTICATE") == 2);
    }
    // Saludo sin respuesta
    {
        Fake f;
        f.c.SetClientId(kApp);
        f.Tick();
        f.Open();
        f.Tick(11000);
        CHECK(f.c.wantsClose());
        const auto ev = f.c.TakeEvents();  // no es un error: Discord está cerrado
        CHECK(ev.size() == 1 && ev[0].type == dc::Event::Note && ev[0].stage == "cerrado");
    }
    // Desconectar: borra y anula
    {
        Fake f;
        f.Login();
        f.c.Logout();
        auto http = f.c.TakeHttp();
        CHECK(http.size() == 1 && http[0].path == "/api/oauth2/token/revoke" && f.c.tokens().empty());
        auto ev = f.events();
        CHECK(ev.size() == 1 && ev[0].type == dc::Event::SaveTokens);
    }
    // Una sesión entera NO toca tu micrófono ni tu sonido si no pulsas nada
    {
        Fake f;
        f.Login();
        f.c.Join(kRoom, false, false);
        f.Reply("SELECT_VOICE_CHANNEL", json::object());
        f.Event("VOICE_CHANNEL_SELECT", {{"channel_id", kRoom}});
        f.Reply("GET_SELECTED_VOICE_CHANNEL",
                {{"id", kRoom}, {"name", "Sala"}, {"voice_states", {Person("yo", "Yo"), Person("p2", "Dos")}}});
        f.Event("VOICE_SETTINGS_UPDATE", {{"mute", true}, {"deaf", false}});
        f.Event("NOTIFICATION_CREATE", json::object());
        f.c.Leave();
        f.Event("VOICE_CHANNEL_SELECT", {{"channel_id", nullptr}});
        f.c.Disconnect();  // Discord se cierra...
        f.Open();          // ...y vuelve, con el micrófono como él quiera
        f.Ready();
        f.Reply("AUTHENTICATE", {{"user", {{"id", "yo"}}}});
        f.Reply("GET_VOICE_SETTINGS", {{"mute", false}, {"deaf", false}});
        CHECK(!f.c.mute() && !f.c.deaf());  // se enseña lo que dice Discord
        for (int i = 0; i < 50; ++i) f.Tick(1000);
        f.c.Disconnect();
        CHECK(f.Count("SET_VOICE_SETTINGS") == 0);
        CHECK(f.Count("SET_USER_VOICE_SETTINGS") == 0);
    }
    // Reintentos
    {
        dc::Backoff b;
        const uint32_t a = b.Next(), c = b.Next(), d = b.Next(), e = b.Next(), g = b.Next(), h = b.Next();
        CHECK(a == 5 && c == 10 && d == 20 && e == 40 && g == 60 && h == 60);
    }
    // Música: última canción y memoria de portadas
    {
        musiccore::LastSong s{"Canción ñ \"x\"", "Artista é", "https://x/i", "v1", "PL1"}, t;
        CHECK(musiccore::FromJson(musiccore::ToJson(s), t) && t.title == s.title && t.artist == s.artist &&
              t.playlist == "PL1" && t.img == s.img);
        CHECK(!musiccore::FromJson("{roto", t) && !musiccore::FromJson("{}", t) && !musiccore::FromJson("", t));
        auto out = musiccore::PlanCoverEviction({{"a", 40, 1, true}, {"b", 40, 2, false}, {"c", 40, 3, false}}, 80);
        CHECK(out.size() == 1 && out[0] == "b");
        CHECK(musiccore::PlanCoverEviction({{"a", 40, 1, false}}, 80).empty());
    }
    Friends();
    printf(failures ? "FALLO: %d de %d\n" : "OK: discord (%d fallos, %d comprobaciones)\n", failures, passed);
    return failures ? 1 : 0;
}
