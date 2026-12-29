#include "discord.h"
#include "lang.h"

#include <algorithm>
#include <cstring>
#include <map>

#include "../third_party/json/json.hpp"

namespace dc {

using json = nlohmann::json;

namespace {

const char* const kRedirect = "http://127.0.0.1";

std::string Str(const json& o, const char* key) {
    if (!o.is_object()) return std::string();
    auto it = o.find(key);
    return it != o.end() && it->is_string() ? it->get<std::string>() : std::string();
}
bool Flag(const json& o, const char* key) {
    if (!o.is_object()) return false;
    auto it = o.find(key);
    return it != o.end() && it->is_boolean() && it->get<bool>();
}
int Num(const json& o, const char* key, int fallback) {
    if (!o.is_object()) return fallback;
    auto it = o.find(key);
    if (it == o.end() || !it->is_number()) return fallback;
    const double v = it->get<double>();
    return v > -1e9 && v < 1e9 ? static_cast<int>(v + (v < 0 ? -0.5 : 0.5)) : fallback;
}
const json& Obj(const json& o, const char* key) {
    static const json empty = json::object();
    if (!o.is_object()) return empty;
    auto it = o.find(key);
    return it != o.end() ? *it : empty;
}
std::string Dump(const json& j) { return j.dump(-1, ' ', false, json::error_handler_t::replace); }

std::string Lower(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}
bool Has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == 0; };
    while (a < b && blank(s[a])) ++a;
    while (b > a && blank(s[b - 1])) --b;
    return s.substr(a, b - a);
}

bool Snowflake(const std::string& s) {
    return s.size() >= 17 && s.size() <= 20 && s.find_first_not_of("0123456789") == std::string::npos;
}

// Un identificador puede venir como texto o como número.
std::string Id(const json& o, const char* key) {
    if (!o.is_object()) return std::string();
    auto it = o.find(key);
    if (it == o.end()) return std::string();
    std::string s;
    if (it->is_string()) s = it->get<std::string>();
    else if (it->is_number_unsigned()) s = std::to_string(it->get<uint64_t>());
    return Snowflake(s) ? s : std::string();
}
// Un número que puede venir como texto.
int Loose(const json& o, const char* key, int fallback) {
    if (!o.is_object()) return fallback;
    auto it = o.find(key);
    if (it != o.end() && it->is_string()) {
        const std::string s = it->get<std::string>();
        if (s.empty() || s.size() > 6 || s.find_first_not_of("0123456789") != std::string::npos) return fallback;
        return std::stoi(s);
    }
    return Num(o, key, fallback);
}

// false = sin datos de presencia (se conserva lo que hubiera).
bool ReadPresence(const json& p, Friend& f) {
    if (!p.is_object()) return false;
    const std::string status = Str(p, "status");
    if (status == "online") f.presence = Presence::Online;
    else if (status == "idle") f.presence = Presence::Idle;
    else if (status == "dnd") f.presence = Presence::Dnd;
    else if (status == "offline" || status == "invisible") f.presence = Presence::Offline;
    else return false;
    f.activity.clear();
    f.activityType = 0;
    const json* a = &Obj(p, "activity");
    if (!a->is_object() || Str(*a, "name").empty()) {
        const json& list = Obj(p, "activities");
        if (list.is_array())
            for (const auto& x : list)
                if (x.is_object() && Loose(x, "type", 0) != 4 && !Str(x, "name").empty()) {
                    a = &x;
                    break;
                }
    }
    if (a->is_object() && Loose(*a, "type", 0) != 4) {  // 4 = estado escrito a mano
        f.activity = Str(*a, "name");
        f.activityType = Loose(*a, "type", 0);
    }
    return true;
}

// Rellena lo que traiga; false = no hay ni identificador.
bool ReadRelationship(const json& r, Friend& f) {
    if (!r.is_object()) return false;
    const json& user = Obj(r, "user");
    f.id = Id(user, "id");
    if (f.id.empty()) f.id = Id(r, "id");
    if (f.id.empty()) return false;
    std::string name = Str(user, "global_name");
    if (name.empty()) name = Str(user, "username");
    if (!name.empty()) f.name = name;
    const std::string avatar = Str(user, "avatar");
    if (!avatar.empty() && avatar.size() <= 64 &&
        avatar.find_first_not_of("0123456789abcdefABCDEF_") == std::string::npos)
        f.avatar = avatar;
    auto presence = r.find("presence");
    if (presence != r.end()) ReadPresence(*presence, f);
    return true;
}

std::vector<Friend> FriendList(const json& list) {
    std::vector<Friend> out;
    std::map<std::string, bool> seen;
    for (const auto& r : list) {
        if (!r.is_object() || Loose(r, "type", -1) != 1) continue;  // solo amigos
        Friend f;
        if (!ReadRelationship(r, f) || f.name.empty() || seen[f.id]) continue;
        seen[f.id] = true;
        out.push_back(std::move(f));
        if (out.size() >= 2000) break;
    }
    return out;
}

bool ParseMember(const json& d, const std::string& selfId, Member& m) {
    const json& user = Obj(d, "user");
    m.id = Str(user, "id");
    if (m.id.empty()) return false;
    m.name = Str(d, "nick");
    if (m.name.empty()) m.name = Str(user, "global_name");
    if (m.name.empty()) m.name = Str(user, "username");
    const json& v = Obj(d, "voice_state");
    m.deaf = Flag(v, "deaf") || Flag(v, "self_deaf");
    m.mute = Flag(v, "mute") || Flag(v, "self_mute") || Flag(v, "suppress");
    m.volume = std::max(0, std::min(200, Num(d, "volume", 100)));
    m.localMute = Flag(d, "mute");
    m.self = m.id == selfId;
    return true;
}

}  // namespace

bool ValidId(const std::string& s) { return Snowflake(s); }

std::string ChatUrl(const std::string& dm, const std::string& user) {
    if (Snowflake(dm)) return "discord://-/channels/@me/" + dm;
    if (Snowflake(user)) return "discord://-/users/" + user;
    return std::string();
}

std::string AvatarUrl(const std::string& user, const std::string& avatar) {
    if (!Snowflake(user) || avatar.empty() || avatar.size() > 64 ||
        avatar.find_first_not_of("0123456789abcdefABCDEF_") != std::string::npos)
        return std::string();
    return "https://cdn.discordapp.com/avatars/" + user + "/" + avatar + ".png?size=128";
}

bool ParseRelationships(const std::string& text, std::vector<Friend>& out) {
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) return false;
    const json& list = j.is_array() ? j : Obj(j, "relationships");
    if (!list.is_array()) return false;
    out = FriendList(list);
    return true;
}

bool ParseDmChannels(const std::string& text, std::map<std::string, std::string>& userToChannel) {
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_array()) return false;
    for (const auto& ch : j) {
        if (!ch.is_object() || Loose(ch, "type", -1) != 1) continue;
        const std::string id = Id(ch, "id");
        const json& r = Obj(ch, "recipients");
        if (id.empty() || !r.is_array() || r.empty()) continue;
        const std::string user = Id(r[0], "id");
        if (!user.empty()) userToChannel[user] = id;
    }
    return true;
}

// ---------------------------------------------------------------- trozos
std::string Pack(int opcode, const std::string& payload) {
    std::string out;
    const uint32_t v[2] = {static_cast<uint32_t>(opcode), static_cast<uint32_t>(payload.size())};
    for (uint32_t n : v)
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((n >> (8 * i)) & 255));
    return out + payload;
}

void Framer::Reset() {
    buffer_.clear();
    broken_ = false;
}

void Framer::Feed(const char* data, size_t size) {
    if (!broken_) buffer_.append(data, size);
}

bool Framer::Next(int& opcode, std::string& payload) {
    if (broken_ || buffer_.size() < 8) return false;
    auto read = [&](size_t at) {
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(static_cast<unsigned char>(buffer_[at + i])) << (8 * i);
        return v;
    };
    const uint32_t op = read(0), len = read(4);
    if (len > kMaxFrame || op > 4) {
        broken_ = true;
        buffer_.clear();
        return false;
    }
    if (buffer_.size() < 8 + static_cast<size_t>(len)) return false;
    opcode = static_cast<int>(op);
    payload = buffer_.substr(8, len);
    buffer_.erase(0, 8 + static_cast<size_t>(len));
    return true;
}

// ---------------------------------------------------------------- PKCE
std::string Sha256(const std::string& data) {
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98,
        0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
        0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8,
        0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
        0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819,
        0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
        0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
        0xc67178f2};
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::string m = data;
    const uint64_t bits = static_cast<uint64_t>(data.size()) * 8;
    m.push_back(static_cast<char>(0x80));
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; --i) m.push_back(static_cast<char>((bits >> (8 * i)) & 255));
    auto rot = [](uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    for (size_t at = 0; at < m.size(); at += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = 0;
            for (int b = 0; b < 4; ++b) w[i] = (w[i] << 8) | static_cast<unsigned char>(m[at + i * 4 + b]);
        }
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rot(w[i - 15], 7) ^ rot(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rot(w[i - 2], 17) ^ rot(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t v[8];
        std::memcpy(v, h, sizeof(v));
        for (int i = 0; i < 64; ++i) {
            const uint32_t S1 = rot(v[4], 6) ^ rot(v[4], 11) ^ rot(v[4], 25);
            const uint32_t ch = (v[4] & v[5]) ^ (~v[4] & v[6]);
            const uint32_t t1 = v[7] + S1 + ch + k[i] + w[i];
            const uint32_t S0 = rot(v[0], 2) ^ rot(v[0], 13) ^ rot(v[0], 22);
            const uint32_t maj = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
            for (int j = 7; j > 0; --j) v[j] = v[j - 1];
            v[4] += t1;
            v[0] = t1 + S0 + maj;
        }
        for (int i = 0; i < 8; ++i) h[i] += v[i];
    }
    std::string out;
    for (uint32_t x : h)
        for (int i = 3; i >= 0; --i) out.push_back(static_cast<char>((x >> (8 * i)) & 255));
    return out;
}

std::string Base64Url(const std::string& data) {
    static const char* const abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    uint32_t acc = 0;
    int bits = 0;
    for (unsigned char c : data) {
        acc = (acc << 8) | c;
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            out.push_back(abc[(acc >> bits) & 63]);
        }
    }
    if (bits) out.push_back(abc[(acc << (6 - bits)) & 63]);
    return out;
}

std::string Challenge(const std::string& verifier) { return Base64Url(Sha256(verifier)); }

// ---------------------------------------------------------------- lo pegado
bool ParseAppId(const std::string& clipboard, std::string& id) {
    const std::string s = Trim(clipboard);
    if (!Snowflake(s)) return false;
    id = s;
    return true;
}

std::string ChooseAppId(const std::string& setting, const std::string& fromTokens) {
    std::string id;
    if (ParseAppId(setting, id) || ParseAppId(fromTokens, id)) return id;
    return "";
}

std::string GuideUrl(const std::wstring& language) {
    const char* file = language == L"de"   ? "README.de.md"
                       : language == L"en" ? "README.en.md"
                       : language == L"ca" ? "README.ca.md"
                                           : "README.md";
    return std::string("https://github.com/Adnan123kz/ps-menu/blob/main/") + file + "#discord";
}

bool ParseDmLink(const std::string& clipboard, std::string& id) {
    std::string s = Trim(clipboard);
    for (const char* host : {"https://discord.com", "https://ptb.discord.com", "https://canary.discord.com",
                             "discord://-", "discord://"}) {
        const std::string prefix = std::string(host) + "/channels/@me/";
        if (s.rfind(prefix, 0) != 0) continue;
        s = s.substr(prefix.size());
        const size_t cut = s.find_first_of("/?#");  // puede llevar detrás un mensaje
        if (cut != std::string::npos) s.resize(cut);
        break;
    }
    if (!Snowflake(s)) return false;
    id = s;
    return true;
}

std::string FormBody(const std::vector<std::pair<std::string, std::string>>& fields) {
    static const char* const hex = "0123456789ABCDEF";
    std::string out;
    for (const auto& f : fields) {
        if (!out.empty()) out.push_back('&');
        out += f.first + "=";
        for (unsigned char c : f.second) {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ||
                c == '_' || c == '~') {
                out.push_back(static_cast<char>(c));
            } else {
                out.push_back('%');
                out.push_back(hex[c >> 4]);
                out.push_back(hex[c & 15]);
            }
        }
    }
    return out;
}

const char* ErrorText(Err e) {
    switch (e) {
        case Err::Denied: return lang::Utf8(lang::S_DC_DENIED);
        case Err::NotAllowed: return lang::Utf8(lang::S_DC_NOT_ALLOWED);
        case Err::PublicClient: return lang::Utf8(lang::S_DC_PUBLIC_CLIENT);
        case Err::Redirect: return lang::Utf8(lang::S_DC_REDIRECT);
        case Err::Timeout: return lang::Utf8(lang::S_DC_TIMEOUT);
        case Err::Generic: return lang::Utf8(lang::S_DC_GENERIC);
        default: return "";
    }
}

std::string Tokens::ToJson() const {
    return Dump(json{{"access", access}, {"refresh", refresh}, {"client_id", clientId}, {"expires", expires},
                     {"rung", rung}});
}

bool Tokens::FromJson(const std::string& text, Tokens& out) {
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return false;
    Tokens t;
    t.access = Str(j, "access");
    t.refresh = Str(j, "refresh");
    t.clientId = Str(j, "client_id");
    auto it = j.find("expires");
    if (it != j.end() && it->is_number_integer()) t.expires = it->get<int64_t>();
    t.rung = Num(j, "rung", -1);
    if (t.empty()) return false;
    out = t;
    return true;
}

// ---------------------------------------------------------------- cliente
void Client::SetStatus(Status s) {
    if (status_ == s) return;
    status_ = s;
    Change();
}

void Client::Fail(Err e, const char* stage, int code) {
    Event ev;
    ev.type = Event::Error;
    ev.err = e;
    ev.stage = stage;
    ev.code = code;
    events_.push_back(ev);
    Change();
}

void Client::ResetSession() {
    framer_.Reset();
    pending_.clear();
    subscribed_.clear();
    channelId_.clear();
    channelName_.clear();
    members_.clear();
    guilds_.clear();
    channels_.clear();
    selfId_.clear();
    mute_ = deaf_ = guildsLoading_ = false;
    greeted_ = refreshTried_ = false;
    relScope_ = dmScope_ = rpcFriendsFailed_ = false;
    friends_.clear();
    friendsState_ = Friends::NoScope;
    friendsAsked_ = dmAsked_ = 0;
    rest_.clear();
    candidate_ = Tokens();
    dmCall_.clear();
}

void Client::Connect(Writer writer) {
    ResetSession();
    writer_ = std::move(writer);
    wantsClose_ = false;
    rejected_ = false;
    greetDeadline_ = now_ + 10000;
    SetStatus(Status::Connecting);
    Change();
    Send(kHandshake, Dump(json{{"v", 1}, {"client_id", clientId_}}));
}

void Client::Disconnect() {
    if (upgrade_ == 2) {  // se cortó a medias: el permiso de antes sigue guardado
        upgrade_ = 0;
        grant_ = Grant::None;
        Note("mejora-cortada", 0, 0);
    }
    ResetSession();
    writer_ = nullptr;
    wantsClose_ = false;
    status_ = rejected_ ? Status::NeedAuth : Status::Off;
    Change();
}

void Client::Send(int opcode, const std::string& payload) {
    if (writer_ && !writer_(Pack(opcode, payload))) wantsClose_ = true;
}

void Client::Command(const char* cmd, const std::string& argsJson, Pending p, const char* evt, uint64_t timeoutMs) {
    if (!writer_) return;
    const std::string nonce = "psm-" + std::to_string(nextNonce_++);
    json msg = {{"cmd", cmd}, {"nonce", nonce}};
    msg["args"] = json::parse(argsJson, nullptr, false);
    if (evt) msg["evt"] = evt;
    p.deadline = now_ + timeoutMs;
    pending_[nonce] = p;
    Send(kFrame, Dump(msg));
}

void Client::Feed(const char* data, size_t size) {
    if (!writer_) return;
    framer_.Feed(data, size);
    int op = 0;
    std::string payload;
    while (writer_ && !wantsClose_ && framer_.Next(op, payload)) Handle(op, payload);
    if (framer_.broken()) wantsClose_ = true;
}

void Client::Handle(int opcode, const std::string& payload) {
    if (opcode == kPing) {
        Send(kPong, payload);
        return;
    }
    if (opcode != kFrame && opcode != kClose) return;
    const json m = json::parse(payload, nullptr, false);
    if (opcode == kClose) {
        const int code = m.is_discarded() ? 0 : Num(m, "code", 0);
        if (code == 4000 || code == 4007) {  // ese ID no vale
            rejected_ = true;
            Fail(Err::NotAllowed, "saludo", code);
        }
        wantsClose_ = true;
        return;
    }
    if (m.is_discarded() || !m.is_object()) return;
    const std::string cmd = Str(m, "cmd"), evt = Str(m, "evt"), nonce = Str(m, "nonce");
    if (cmd == "DISPATCH") {
        if (evt == "READY") {
            if (greeted_) return;
            greeted_ = true;
            if (upgrade_ == 1 && !tokens_.empty()) {  // "Ver mis amigos"
                upgrade_ = 2;
                StartAuthorize(0);
            } else if (tokens_.empty() || (!tokens_.clientId.empty() && tokens_.clientId != clientId_))
                SetStatus(Status::NeedAuth);
            else if (!tokens_.refresh.empty() && tokens_.expires && unix_ >= tokens_.expires - 60)
                StartRefresh();
            else
                Authenticate();
            return;
        }
        Dispatch(evt, &Obj(m, "data"));
        return;
    }
    auto it = pending_.find(nonce);
    if (it == pending_.end()) return;
    const Pending p = it->second;
    pending_.erase(it);
    Response(p, evt != "ERROR", &Obj(m, "data"));
}

void Client::Authorize(const std::string& verifier) {
    if (!writer_ || !greeted_ || status_ == Status::Authorizing || status_ == Status::Ready) return;
    verifier_ = verifier;
    // Si ya había permiso guardado (falló la red), se prueba con él.
    if (!tokens_.empty() && tokens_.clientId == clientId_) {
        refreshTried_ = false;
        Authenticate();
        return;
    }
    StartAuthorize(startRung_);
}

void Client::Upgrade(const std::string& verifier) {
    if (status_ != Status::Ready || upgrade_ || relScope_) return;
    verifier_ = verifier;
    upgradeNotif_ = notifications_;
    upgrade_ = 1;
    Change();
}

void Client::CancelUpgrade() {
    if (upgrade_ != 1) return;
    upgrade_ = 0;
    Change();
}

void Client::StartAuthorize(int rung) {
    rung_ = rung;
    json scopes = {"rpc", "rpc.voice.read", "rpc.voice.write", "identify"};
    // Al mejorar, los avisos se piden solo si ya los tenías.
    if (rung < 4 && (upgrade_ != 2 || upgradeNotif_)) scopes.push_back("rpc.notifications.read");
    if (rung <= 1) scopes.push_back("relationships.read");
    if (rung == 0 || rung == 2) scopes.push_back("dm_channels.read");
    const json args = {{"client_id", clientId_},
                       {"scopes", scopes},
                       {"code_challenge", Challenge(verifier_)},
                       {"code_challenge_method", "S256"}};
    authSentAt_ = now_;
    SetStatus(Status::Authorizing);
    Command("AUTHORIZE", Dump(args), Pending{Req::Authorize, "", "", false, 0}, nullptr, 120000);
}

void Client::UpgradeFailed(Err e, const char* stage, int code) {
    upgrade_ = 0;
    candidate_ = Tokens();
    if (e != Err::None) Fail(e, stage, code);
    refreshTried_ = false;
    if (writer_) Authenticate();  // con el permiso de antes
}

void Client::Note(const char* stage, int code, int count) {
    Event ev;
    ev.type = Event::Note;
    ev.stage = stage;
    ev.code = code;
    ev.count = count;
    events_.push_back(ev);
}

void Client::Authenticate() {
    if (tokens_.access.empty()) {
        StartRefresh();
        return;
    }
    SetStatus(Status::Connecting);
    Command("AUTHENTICATE", Dump(json{{"access_token", tokens_.access}}), Pending{Req::Authenticate, "", "", false, 0});
}

void Client::StartRefresh() {
    if (tokens_.refresh.empty()) {
        ForgetTokens();
        SetStatus(Status::NeedAuth);
        return;
    }
    refreshTried_ = true;
    SetStatus(Status::Connecting);
    grant_ = Grant::Refresh;
    grantId_ = nextHttp_++;
    grantDeadline_ = now_ + 20000;
    http_.push_back(HttpRequest{grantId_, "/api/oauth2/token",
                                FormBody({{"grant_type", "refresh_token"},
                                          {"refresh_token", tokens_.refresh},
                                          {"client_id", clientId_}}), ""});
}

void Client::ForgetTokens() {
    if (tokens_.empty()) return;
    tokens_ = Tokens();
    Event ev;
    ev.type = Event::SaveTokens;
    events_.push_back(ev);
}

void Client::HttpDone(int id, int status, const std::string& body) {
    auto rest = rest_.find(id);
    if (rest != rest_.end()) {
        const RestPending r = rest->second;
        rest_.erase(rest);
        RestDone(r, status, body);
        return;
    }
    if (grant_ == Grant::None || id != grantId_) return;  // anular tokens, o ya no interesa
    const Grant grant = grant_;
    grant_ = Grant::None;
    const char* stage = grant == Grant::Code ? "canje" : "renovar";
    const json j = json::parse(body, nullptr, false);
    const bool parsed = !j.is_discarded() && j.is_object();
    if (status == 200 && parsed && !Str(j, "access_token").empty()) {
        Tokens t = tokens_;
        t.access = Str(j, "access_token");
        const std::string refresh = Str(j, "refresh_token");
        if (!refresh.empty()) t.refresh = refresh;
        t.expires = unix_ + Num(j, "expires_in", 604800);
        t.clientId = clientId_;
        if (grant == Grant::Code) t.rung = rung_;
        if (grant == Grant::Code && upgrade_ == 2) {
            // No se guarda hasta comprobar que Discord deja entrar con él.
            candidate_ = t;
            if (writer_ && greeted_)
                Command("AUTHENTICATE", Dump(json{{"access_token", t.access}}),
                        Pending{Req::Authenticate, "", "", true, 0});
            return;
        }
        tokens_ = t;
        Event ev;
        ev.type = Event::SaveTokens;
        events_.push_back(ev);
        if (writer_ && greeted_) Authenticate();
        return;
    }
    const std::string error = parsed ? Str(j, "error") : std::string();
    const std::string about = parsed ? Lower(Str(j, "error_description")) : std::string();
    Err e = Err::Generic;
    if (error == "invalid_client" || error == "unauthorized_client") e = Err::PublicClient;
    else if (Has(about, "redirect")) e = Err::Redirect;
    else if (status == 0 || status >= 500 || status == 429) e = Err::Timeout;
    else if (error == "invalid_scope") e = Err::NotAllowed;
    if (upgrade_ == 2) {
        UpgradeFailed(e, stage, status);
        return;
    }
    if (grant == Grant::Refresh && error == "invalid_grant") {  // el permiso ya no vale
        ForgetTokens();
        SetStatus(writer_ ? Status::NeedAuth : Status::Off);
        return;
    }
    Fail(e, stage, status);
    if (writer_) SetStatus(Status::NeedAuth);
}

std::vector<HttpRequest> Client::TakeHttp() {
    std::vector<HttpRequest> out;
    out.swap(http_);
    return out;
}
std::vector<Event> Client::TakeEvents() {
    std::vector<Event> out;
    out.swap(events_);
    return out;
}

void Client::Logout() {
    const std::string token = !tokens_.refresh.empty() ? tokens_.refresh : tokens_.access;
    const std::string owner = tokens_.clientId.empty() ? clientId_ : tokens_.clientId;
    if (!token.empty())
        http_.push_back(
            HttpRequest{nextHttp_++, "/api/oauth2/token/revoke", FormBody({{"token", token}, {"client_id", owner}}), ""});
    grant_ = Grant::None;
    upgrade_ = 0;
    if (!dm_.empty()) {
        dm_.clear();
        SaveChats();
    }
    owner_.clear();
    notDm_.clear();
    apiMiss_.clear();
    apiOff_ = false;
    apiWait_ = 0;
    ForgetTokens();
    unread_ = 0;
    if (writer_) wantsClose_ = true;  // sesión nueva sin permiso
    SetStatus(writer_ ? Status::NeedAuth : Status::Off);
    Change();
}

void Client::Tick(uint64_t nowMs, int64_t unixSeconds) {
    now_ = nowMs;
    unix_ = unixSeconds;
    if (writer_ && !greeted_ && greetDeadline_ && now_ > greetDeadline_) {
        greetDeadline_ = 0;
        Note("cerrado", 0, 0);  // Discord no responde: no es un error que haya que enseñar
        wantsClose_ = true;
    }
    if (grant_ != Grant::None && now_ > grantDeadline_) {
        const Grant g = grant_;
        grant_ = Grant::None;
        if (upgrade_ == 2) {
            UpgradeFailed(Err::Timeout, "canje", 0);
        } else {
            Fail(Err::Timeout, g == Grant::Code ? "canje" : "renovar", 0);
            if (writer_) SetStatus(Status::NeedAuth);
        }
    }
    std::vector<RestPending> late;
    for (auto it = rest_.begin(); it != rest_.end();) {
        if (now_ > it->second.deadline) {
            late.push_back(it->second);
            it = rest_.erase(it);
        } else {
            ++it;
        }
    }
    for (const RestPending& r : late) RestDone(r, 0, std::string());
    std::vector<Pending> expired;
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (now_ > it->second.deadline) {
            expired.push_back(it->second);
            it = pending_.erase(it);
        } else {
            ++it;
        }
    }
    const json timeout = {{"code", -1}};
    for (const Pending& p : expired) Response(p, false, &timeout);
}

void Client::Response(const Pending& p, bool ok, const void* raw) {
    const json& d = *static_cast<const json*>(raw);
    const int code = ok ? 0 : Num(d, "code", 0);
    const Err generic = code == -1 || code == 5001 || code == 5002 ? Err::Timeout : Err::Generic;
    switch (p.kind) {
        case Req::Authorize: {
            if (ok && !Str(d, "code").empty()) {
                grant_ = Grant::Code;
                grantId_ = nextHttp_++;
                grantDeadline_ = now_ + 20000;
                http_.push_back(HttpRequest{grantId_, "/api/oauth2/token",
                                            FormBody({{"grant_type", "authorization_code"},
                                                      {"code", Str(d, "code")},
                                                      {"redirect_uri", kRedirect},
                                                      {"client_id", clientId_},
                                                      {"code_verifier", verifier_}}), ""});
                SetStatus(Status::Connecting);
                return;
            }
            const std::string msg = Lower(Str(d, "message"));
            const bool denied = Has(msg, "denied") || Has(msg, "cancel");
            // ¿Es por los permisos? Lo dice el mensaje o el código, o el error llega
            // al instante (sin que hayas podido ver ningún aviso).
            const bool instant = code != -1 && now_ - authSentAt_ <= 1000;
            const bool scope = !denied && !Has(msg, "redirect") &&
                               (Has(msg, "scope") || code == 4006 || code == 4007 || instant);
            if (scope) {
                Note("permiso-no-admitido", code, rung_);
                const int last = upgrade_ == 2 ? 2 : kRungs - 1;  // al mejorar, sin amigos no sirve
                if (rung_ < last) {
                    StartAuthorize(rung_ + 1);
                    return;
                }
            }
            Err e = generic;
            if (denied) e = Err::Denied;
            else if (Has(msg, "redirect")) e = Err::Redirect;
            else if (scope) e = Err::NotAllowed;
            if (upgrade_ == 2) {
                if (scope) {
                    Event ev;
                    ev.type = Event::NoFriends;
                    ev.code = code;
                    events_.push_back(ev);
                    UpgradeFailed(Err::None, "permiso", code);
                } else {
                    UpgradeFailed(e, "permiso", code);
                }
                return;
            }
            SetStatus(Status::NeedAuth);
            Fail(e, "permiso", code);
            return;
        }
        case Req::Authenticate: {
            if (p.flag) {  // el permiso nuevo de "Ver mis amigos"
                if (upgrade_ != 2) return;
                if (!ok) {
                    UpgradeFailed(code == -1 ? Err::Timeout : Err::Generic, "mejora", code);
                    return;
                }
                tokens_ = candidate_;
                candidate_ = Tokens();
                upgrade_ = 0;
                Event ev;
                ev.type = Event::SaveTokens;
                events_.push_back(ev);
            }
            if (ok) {
                selfId_ = Str(Obj(d, "user"), "id");
                if (!selfId_.empty()) {
                    if (!owner_.empty() && owner_ != selfId_) {  // otra cuenta: sus chats no valen
                        dm_.clear();
                        notDm_.clear();
                        apiMiss_.clear();
                        apiOff_ = false;
                        owner_ = selfId_;
                        SaveChats();
                        Note("chats-otra-cuenta", 0, 0);
                    }
                    owner_ = selfId_;
                }
                notifications_ = tokens_.rung != 4;
                relScope_ = tokens_.rung == 0 || tokens_.rung == 1;
                dmScope_ = tokens_.rung == 0 || tokens_.rung == 2;
                const json& scopes = Obj(d, "scopes");
                if (scopes.is_array()) {
                    notifications_ = relScope_ = dmScope_ = false;
                    for (const auto& s : scopes) {
                        if (!s.is_string()) continue;
                        const std::string name = s.get<std::string>();
                        if (name == "rpc.notifications.read") notifications_ = true;
                        if (name == "relationships.read") relScope_ = true;
                        if (name == "dm_channels.read") dmScope_ = true;
                    }
                }
                EnterReady();
                return;
            }
            if (code != -1 && !refreshTried_) {
                StartRefresh();
                return;
            }
            SetStatus(Status::NeedAuth);
            if (code != -1) ForgetTokens();
            Fail(code == -1 ? Err::Timeout : Err::NotAllowed, "entrar", code);
            return;
        }
        case Req::VoiceSettings:
            if (ok) {
                mute_ = Flag(d, "mute");
                deaf_ = Flag(d, "deaf");
                Change();
            }
            return;
        case Req::SetVoice:
            if (!ok) {  // se deja como estaba
                if (p.arg == "mute") mute_ = !p.flag;
                else deaf_ = !p.flag;
                Fail(generic, "voz", code);
            }
            return;
        case Req::Selected: {
            if (!ok) return;
            const std::string id = Str(d, "id");
            SetChannel(id, Str(d, "name"));
            members_.clear();
            const json& list = Obj(d, "voice_states");
            if (list.is_array())
                for (const auto& v : list) {
                    Member m;
                    if (ParseMember(v, selfId_, m)) members_.push_back(m);
                }
            Change();
            LearnFromCall(raw);
            return;
        }
        case Req::Select: {
            if (ok) {
                if (p.flag) {  // era un amigo
                    Event ev;
                    ev.type = Event::CallOk;
                    ev.arg = p.arg;
                    events_.push_back(ev);
                }
                return;
            }
            if (code == 5003 && p.arg2.empty() && !p.arg.empty()) {
                Event ev;
                ev.type = Event::AlreadyIn;
                ev.arg = p.arg;
                ev.isFriend = p.flag;
                events_.push_back(ev);
            } else if (p.flag) {
                if (code == 4005) Forget(p.arg, std::string(), "chat-olvidado", code);  // ese canal ya no vale
                Event ev;
                ev.type = Event::FriendFailed;
                ev.arg = p.arg;
                ev.code = code;
                events_.push_back(ev);
            } else {
                Fail(generic, "canal", code);
            }
            Change();
            return;
        }
        case Req::Guilds: {
            guildsLoading_ = false;
            Change();
            if (!ok) {
                Fail(generic, "servidores", code);
                return;
            }
            guilds_.clear();
            const json& list = Obj(d, "guilds");
            if (list.is_array())
                for (const auto& g : list)
                    if (!Str(g, "id").empty()) guilds_.push_back(Guild{Str(g, "id"), Str(g, "name")});
            return;
        }
        case Req::Channels: {
            Change();
            if (!ok) {
                Fail(generic, "canales", code);
                return;
            }
            std::vector<Channel>& out = channels_[p.arg];
            out.clear();
            const json& list = Obj(d, "channels");
            if (list.is_array())
                for (const auto& c : list) {
                    const int type = Num(c, "type", -1);
                    if ((type == 2 || type == 13) && !Str(c, "id").empty())
                        out.push_back(Channel{Str(c, "id"), Str(c, "name"), -1});
                }
            // Cuánta gente hay en cada uno (los primeros, para no pedir demasiado).
            for (size_t i = 0; i < out.size() && i < 25; ++i)
                Command("GET_CHANNEL", Dump(json{{"channel_id", out[i].id}}),
                        Pending{Req::ChannelPeople, p.arg, out[i].id, false, 0});
            return;
        }
        case Req::ChannelPeople: {
            const json& list = Obj(d, "voice_states");
            if (!ok || !list.is_array()) return;
            for (auto& c : channels_[p.arg])
                if (c.id == p.arg2) c.people = static_cast<int>(list.size());
            Change();
            return;
        }
        case Req::FriendName: {
            const json& list = Obj(d, "recipients");
            if (!ok || !list.is_array()) return;
            for (const auto& u : list) {
                if (Str(u, "id") == selfId_) continue;
                Event ev;
                ev.type = Event::FriendName;
                ev.arg = p.arg;
                ev.name = Str(u, "global_name");
                if (ev.name.empty()) ev.name = Str(u, "username");
                const std::string user = Id(u, "id");
                if (!ev.name.empty()) events_.push_back(ev);
                // De paso se aprende cuál es el chat de esa persona (si es de dos).
                if (list.size() <= 2 && Loose(d, "type", 1) == 1 && Str(d, "guild_id").empty())
                    Learn(user, p.arg, Way::Link);
                break;
            }
            Change();
            return;
        }
        case Req::UserVoice:
            if (!ok) {
                Fail(generic, "persona", code);
                Command("GET_SELECTED_VOICE_CHANNEL", "{}", Pending{Req::Selected, "", "", false, 0});
            }
            return;
        case Req::Relationships: {
            const json& list = Obj(d, "relationships");
            if (ok && list.is_array()) {
                std::vector<Friend> out = FriendList(list);
                Note("amigos", 0, static_cast<int>(out.size()));
                SetFriends(std::move(out));
                return;
            }
            Note("amigos-error", code, 0);
            rpcFriendsFailed_ = true;
            RequestRest(Rest::Relationships);  // otra vía, una vez
            return;
        }
        case Req::MessageChat: {  // ¿el aviso venía de un chat privado? (no se lee nada más)
            if (!ok) return;
            if (Loose(d, "type", -1) != 1 || !Str(d, "guild_id").empty()) {
                if (notDm_.size() < 500) notDm_.insert(p.arg);
                return;
            }
            const json& list = Obj(d, "recipients");
            if (list.is_array() && !list.empty()) {
                bool there = false;
                for (const auto& u : list) there |= Id(u, "id") == p.arg2;
                if (!there) return;
            }
            Learn(p.arg2, p.arg, Way::Message);
            return;
        }
        case Req::SelectText:
            if (!ok) {
                Note("abrir-chat-error", code, 0);
                if (code == 4005) Forget(p.arg, std::string(), "chat-olvidado", code);
            }
            return;
        default:  // suscripciones: si una no se puede, lo demás sigue
            return;
    }
}

void Client::EnterReady() {
    SetStatus(Status::Ready);
    const Pending sub{Req::Subscribe, "", "", false, 0};
    Command("GET_VOICE_SETTINGS", "{}", Pending{Req::VoiceSettings, "", "", false, 0});
    Command("SUBSCRIBE", "{}", sub, "VOICE_SETTINGS_UPDATE");
    Command("SUBSCRIBE", "{}", sub, "VOICE_CHANNEL_SELECT");
    if (notifications_) Command("SUBSCRIBE", "{}", sub, "NOTIFICATION_CREATE");
    Command("GET_SELECTED_VOICE_CHANNEL", "{}", Pending{Req::Selected, "", "", false, 0});
    Note("permisos", tokens_.rung, (notifications_ ? 1 : 0) | (relScope_ ? 2 : 0) | (dmScope_ ? 4 : 0));
    if (relScope_) {
        friendsState_ = Friends::Loading;
        Command("SUBSCRIBE", "{}", sub, "RELATIONSHIP_UPDATE");
        RequestFriends();
    }
    if (dmScope_) {
        dmAsked_ = now_;
        RequestRest(Rest::DmChannels);
    }
}

void Client::RequestFriends() {
    friendsAsked_ = now_;
    if (rpcFriendsFailed_) RequestRest(Rest::Relationships);
    else Command("GET_RELATIONSHIPS", "{}", Pending{Req::Relationships, "", "", false, 0});
}

void Client::RefreshFriends() {
    if (status_ != Status::Ready) return;
    if (relScope_ && now_ - friendsAsked_ >= 15000) RequestFriends();
    if (dmScope_ && now_ - dmAsked_ >= 15000) {
        dmAsked_ = now_;
        RequestRest(Rest::DmChannels);
    }
}

void Client::SaveChats() {
    Event ev;
    ev.type = Event::SaveChats;
    events_.push_back(ev);
}

std::string Client::ChatsJson() const {
    if (dm_.empty()) return std::string();
    json chats = json::object();
    for (const auto& d : dm_) chats[d.first] = d.second;
    return Dump(json{{"owner", owner_}, {"chats", chats}});
}

void Client::LoadChats(const std::string& text) {
    dm_.clear();
    owner_.clear();
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return;
    const json& chats = Obj(j, "chats");
    if (!chats.is_object()) return;
    for (const auto& item : chats.items()) {
        if (!item.value().is_string() || dm_.size() >= 2000) continue;
        const std::string channel = item.value().get<std::string>();
        if (Snowflake(item.key()) && Snowflake(channel)) dm_[item.key()] = channel;
    }
    owner_ = Str(j, "owner");
    Note("chats-guardados", 0, static_cast<int>(dm_.size()));
}

const Friend* Client::FindFriend(const std::string& user) const {
    for (const auto& f : friends_)
        if (f.id == user) return &f;
    return nullptr;
}

bool Client::Learn(const std::string& user, const std::string& channel, Way way) {
    if (!Snowflake(user) || !Snowflake(channel) || user == selfId_) return false;
    auto it = dm_.find(user);
    if (it != dm_.end() && it->second == channel) return false;
    if (it == dm_.end() && dm_.size() >= 2000) return false;
    // Un chat privado es de una sola persona: lo que se creyera antes, fuera.
    for (auto other = dm_.begin(); other != dm_.end();)
        other = other->second == channel && other->first != user ? dm_.erase(other) : std::next(other);
    dm_[user] = channel;
    const char* stage = way == Way::Call      ? "aprendido-llamada"
                        : way == Way::Message ? "aprendido-mensaje"
                        : way == Way::Link    ? "aprendido-enlace"
                                              : "aprendido-web";
    Note(stage, 0, static_cast<int>(dm_.size()));
    SaveChats();
    const Friend* f = FindFriend(user);
    if (way != Way::Api && f) {
        Event ev;
        ev.type = Event::Learned;
        ev.arg = user;
        ev.name = f->name;
        events_.push_back(ev);
    }
    Change();
    return true;
}

void Client::Forget(const std::string& channel, const std::string& keep, const char* stage, int code) {
    bool gone = false;
    for (auto it = dm_.begin(); it != dm_.end();) {
        if (it->second == channel && it->first != keep) {
            if (code) apiMiss_.insert(it->first);  // que no se vuelva a preguntar y repetir
            it = dm_.erase(it);
            gone = true;
        } else {
            ++it;
        }
    }
    if (!gone) return;
    Note(stage, code, static_cast<int>(dm_.size()));
    SaveChats();
    Change();
}

// Estás en una llamada: si es de un chat privado, se apunta de quién es.
void Client::LearnFromCall(const void* raw) {
    const json& d = *static_cast<const json*>(raw);
    dmCall_.clear();
    const std::string channel = Id(d, "id");
    if (channel.empty() || Loose(d, "type", -1) != 1 || !Str(d, "guild_id").empty() || selfId_.empty()) return;
    dmCall_ = channel;
    Note("llamada-privada", 0, static_cast<int>(dm_.size()));
    std::vector<std::string> others;
    const json& recipients = Obj(d, "recipients");
    if (recipients.is_array())
        for (const auto& u : recipients) {
            const std::string id = Id(u, "id");
            if (!id.empty() && id != selfId_) others.push_back(id);
        }
    if (others.empty())
        for (const auto& m : members_)
            if (m.id != selfId_) others.push_back(m.id);
    // Solo se apunta cuando se ve quién es. Si aún no ha contestado, se espera:
    // adivinarlo podría acabar llamando a otra persona.
    if (others.size() == 1) LearnFromVoice(others[0]);
}

// Alguien que está en tu llamada privada: ese chat es suyo.
void Client::LearnFromVoice(const std::string& user) {
    if (dmCall_.empty() || !Snowflake(user) || user == selfId_) return;
    Forget(dmCall_, user, "chat-corregido", 0);
    if (FindFriend(user)) Learn(user, dmCall_, Way::Call);
}

bool Client::LookupDm(const std::string& user) {
    if (status_ != Status::Ready || tokens_.access.empty() || !Snowflake(user)) return false;
    if (apiOff_ || apiMiss_.count(user) || now_ < apiWait_) return false;
    for (const auto& r : rest_)
        if (r.second.kind == Rest::Dm && r.second.user == user) return true;
    HttpRequest req;
    req.id = nextHttp_++;
    req.path = "/api/v10/users/@me/dms/" + user;
    req.bearer = tokens_.access;
    http_.push_back(req);
    rest_[req.id] = RestPending{Rest::Dm, now_ + 2500, user};
    Note("chat-web-intento", 0, static_cast<int>(dm_.size()));
    return true;
}

void Client::OpenChat(const std::string& channel) {
    if (status_ != Status::Ready || !Snowflake(channel)) return;
    Command("SELECT_TEXT_CHANNEL", Dump(json{{"channel_id", channel}}),
            Pending{Req::SelectText, channel, "", false, 0});
}

void Client::RequestRest(Rest kind) {
    if (tokens_.access.empty()) return;
    for (const auto& r : rest_)
        if (r.second.kind == kind) return;
    HttpRequest req;
    req.id = nextHttp_++;
    req.path = kind == Rest::Relationships ? "/api/v10/users/@me/relationships" : "/api/v10/users/@me/channels";
    req.bearer = tokens_.access;
    http_.push_back(req);
    rest_[req.id] = RestPending{kind, now_ + 20000, ""};
}

void Client::RestDone(const RestPending& r, int status, const std::string& body) {
    const Rest kind = r.kind;
    if (kind == Rest::Dm) {
        const json j = json::parse(body, nullptr, false);
        static const json none = json::object();
        const json& d = j.is_discarded() ? none : j;
        bool found = false;
        if (status == 200 && Loose(d, "type", -1) == 1 && !Id(d, "id").empty()) {
            const json& list = Obj(d, "recipients");
            bool theirs = !list.is_array() || list.empty();
            if (list.is_array())
                for (const auto& u : list) theirs |= Id(u, "id") == r.user;
            if (theirs) {
                Learn(r.user, Id(d, "id"), Way::Api);
                found = !DmFor(r.user).empty();
            }
        }
        if (status == 401 || status == 403) apiOff_ = true;
        else if (status == 404) apiMiss_.insert(r.user);
        else if (status == 429) {
            auto wait = d.is_object() ? d.find("retry_after") : d.end();
            double seconds = d.is_object() && wait != d.end() && wait->is_number() ? wait->get<double>() : 60;
            if (!(seconds > 1)) seconds = 1;
            if (seconds > 3600) seconds = 3600;
            apiWait_ = now_ + static_cast<uint64_t>(seconds * 1000);
        }
        Note("chat-web-resultado", status, found ? 1 : 0);
        Event ev;
        ev.type = Event::DmLookup;
        ev.arg = r.user;
        ev.code = status;
        ev.count = found ? 1 : 0;
        events_.push_back(ev);
        return;
    }
    if (kind == Rest::DmChannels) {
        std::map<std::string, std::string> found;
        if (status == 200 && ParseDmChannels(body, found)) {
            bool changed = false;
            for (const auto& d : found) {
                auto old = dm_.find(d.first);
                if (old != dm_.end() && old->second == d.second) continue;
                dm_[d.first] = d.second;
                changed = true;
            }
            if (changed) SaveChats();
            Note("chats", 0, static_cast<int>(found.size()));
        } else {
            Note("chats-error", status, 0);
        }
        return;
    }
    std::vector<Friend> out;
    if (status == 200 && ParseRelationships(body, out)) {
        Note("amigos-web", 0, static_cast<int>(out.size()));
        // Por esta vía no llega quién está conectado: se conserva lo que se sabía.
        for (auto& f : out)
            for (const auto& old : friends_)
                if (old.id == f.id && f.presence == Presence::Unknown) {
                    f.presence = old.presence;
                    f.activity = old.activity;
                    f.activityType = old.activityType;
                }
        SetFriends(std::move(out));
        return;
    }
    Note("amigos-web-error", status, 0);
    if (friendsState_ == Friends::Loading) {
        friendsState_ = Friends::Failed;
        Change();
    }
}

void Client::SetFriends(std::vector<Friend>&& list) {
    friends_ = std::move(list);
    friendsState_ = Friends::Ready;
    Change();
}

void Client::RelationshipUpdate(const void* raw) {
    const json& d = *static_cast<const json*>(raw);
    if (friendsState_ != Friends::Ready || !d.is_object()) return;
    const json& user = Obj(d, "user");
    std::string id = Id(user, "id");
    if (id.empty()) id = Id(d, "id");
    if (id.empty()) return;
    auto it = std::find_if(friends_.begin(), friends_.end(), [&](const Friend& f) { return f.id == id; });
    const int type = Loose(d, "type", -1);
    if (type != -1 && type != 1) {  // ya no es amigo
        if (it == friends_.end()) return;
        friends_.erase(it);
        Change();
        return;
    }
    if (it != friends_.end()) {
        ReadRelationship(d, *it);
        Change();
        return;
    }
    Friend f;
    if (type == 1 && ReadRelationship(d, f) && !f.name.empty() && friends_.size() < 2000) {
        friends_.push_back(f);
        Change();
    }
}

int Client::onlineFriends() const {
    int n = 0;
    for (const auto& f : friends_)
        if (f.presence == Presence::Online || f.presence == Presence::Idle || f.presence == Presence::Dnd) ++n;
    return n;
}

std::string Client::DmFor(const std::string& user) const {
    auto it = dm_.find(user);
    return it == dm_.end() ? std::string() : it->second;
}

void Client::ChannelEvents(const std::string& channel, bool subscribe) {
    for (const char* evt : {"VOICE_STATE_CREATE", "VOICE_STATE_UPDATE", "VOICE_STATE_DELETE", "SPEAKING_START",
                            "SPEAKING_STOP"})
        Command(subscribe ? "SUBSCRIBE" : "UNSUBSCRIBE", Dump(json{{"channel_id", channel}}),
                Pending{subscribe ? Req::Subscribe : Req::Unsubscribe, "", "", false, 0}, evt);
}

void Client::SetChannel(const std::string& id, const std::string& name) {
    channelId_ = id;
    channelName_ = id.empty() ? std::string() : name;
    if (id != dmCall_) dmCall_.clear();
    if (id.empty()) members_.clear();
    if (id != subscribed_) {
        if (!subscribed_.empty()) ChannelEvents(subscribed_, false);
        subscribed_ = id;
        if (!id.empty()) ChannelEvents(id, true);
    }
    Change();
}

void Client::Dispatch(const std::string& evt, const void* raw) {
    if (status_ != Status::Ready) return;
    const json& d = *static_cast<const json*>(raw);
    if (evt == "RELATIONSHIP_UPDATE") {
        if (relScope_) RelationshipUpdate(raw);
        return;
    }
    if (evt == "VOICE_SETTINGS_UPDATE") {
        mute_ = Flag(d, "mute");
        deaf_ = Flag(d, "deaf");
        Change();
    } else if (evt == "VOICE_CHANNEL_SELECT") {
        const std::string id = Str(d, "channel_id");
        if (id.empty()) SetChannel("", "");
        else Command("GET_SELECTED_VOICE_CHANNEL", "{}", Pending{Req::Selected, "", "", false, 0});
    } else if (evt == "VOICE_STATE_CREATE" || evt == "VOICE_STATE_UPDATE") {
        Member m;
        if (channelId_.empty() || !ParseMember(d, selfId_, m)) return;
        if (dmCall_ == channelId_) LearnFromVoice(m.id);
        for (auto& old : members_)
            if (old.id == m.id) {
                m.speaking = old.speaking;
                old = m;
                Change();
                return;
            }
        members_.push_back(m);
        Change();
    } else if (evt == "VOICE_STATE_DELETE") {
        const std::string id = Str(Obj(d, "user"), "id");
        const size_t before = members_.size();
        members_.erase(std::remove_if(members_.begin(), members_.end(), [&](const Member& m) { return m.id == id; }),
                       members_.end());
        if (members_.size() != before) Change();
    } else if (evt == "SPEAKING_START" || evt == "SPEAKING_STOP") {
        const std::string id = Str(d, "user_id");
        for (auto& m : members_)
            if (m.id == id && m.speaking != (evt == "SPEAKING_START")) {
                m.speaking = evt == "SPEAKING_START";
                Change();
            }
    } else if (evt == "NOTIFICATION_CREATE") {
        // Solo se cuenta: ni el texto ni el nombre se guardan.
        if (unread_ < 999) ++unread_;
        Event ev;
        ev.type = Event::Message;
        events_.push_back(ev);
        // Solo dos identificadores: de qué chat es y quién lo escribe.
        const std::string channel = Id(d, "channel_id");
        const std::string author = Id(Obj(Obj(d, "message"), "author"), "id");
        if (!channel.empty() && FindFriend(author) && DmFor(author) != channel && !notDm_.count(channel)) {
            bool asked = false;
            for (const auto& p : pending_) asked |= p.second.kind == Req::MessageChat && p.second.arg == channel;
            if (!asked) {
                Note("aviso-chat-intento", 0, static_cast<int>(dm_.size()));
                Command("GET_CHANNEL", Dump(json{{"channel_id", channel}}),
                        Pending{Req::MessageChat, channel, author, false, 0});
            }
        }
        Change();
    }
}

void Client::ClearUnread() {
    if (!unread_) return;
    unread_ = 0;
    Change();
}

void Client::ToggleMic() {
    if (status_ != Status::Ready) return;
    mute_ = !mute_;
    Change();
    Command("SET_VOICE_SETTINGS", Dump(json{{"mute", mute_}}), Pending{Req::SetVoice, "mute", "", mute_, 0});
}

void Client::ToggleSound() {
    if (status_ != Status::Ready) return;
    deaf_ = !deaf_;
    Change();
    Command("SET_VOICE_SETTINGS", Dump(json{{"deaf", deaf_}}), Pending{Req::SetVoice, "deaf", "", deaf_, 0});
}

void Client::Join(const std::string& channel, bool force, bool isFriend) {
    if (status_ != Status::Ready || channel.empty()) return;
    json args = {{"channel_id", channel}, {"timeout", isFriend ? 5 : 10}};
    if (force) args["force"] = true;
    Command("SELECT_VOICE_CHANNEL", Dump(args), Pending{Req::Select, channel, force ? "force" : "", isFriend, 0},
            nullptr, 15000);
}

void Client::Leave() {
    if (status_ != Status::Ready) return;
    Command("SELECT_VOICE_CHANNEL", Dump(json{{"channel_id", nullptr}, {"timeout", 10}}),
            Pending{Req::Select, "", "", false, 0}, nullptr, 15000);
}

void Client::LoadGuilds() {
    if (status_ != Status::Ready || guildsLoading_) return;
    guildsLoading_ = true;
    Command("GET_GUILDS", "{}", Pending{Req::Guilds, "", "", false, 0});
}

void Client::LoadChannels(const std::string& guild) {
    if (status_ != Status::Ready) return;
    Command("GET_CHANNELS", Dump(json{{"guild_id", guild}}), Pending{Req::Channels, guild, "", false, 0});
}

const std::vector<Channel>* Client::channels(const std::string& guild) const {
    auto it = channels_.find(guild);
    return it == channels_.end() ? nullptr : &it->second;
}

void Client::SetUserVolume(const std::string& user, int volume) {
    if (status_ != Status::Ready) return;
    volume = std::max(0, std::min(200, volume));
    for (auto& m : members_)
        if (m.id == user) m.volume = volume;
    Change();
    Command("SET_USER_VOICE_SETTINGS", Dump(json{{"user_id", user}, {"volume", volume}}),
            Pending{Req::UserVoice, user, "", false, 0});
}

void Client::ToggleUserMute(const std::string& user) {
    if (status_ != Status::Ready) return;
    for (auto& m : members_)
        if (m.id == user) {
            m.localMute = !m.localMute;
            Change();
            Command("SET_USER_VOICE_SETTINGS", Dump(json{{"user_id", user}, {"mute", m.localMute}}),
                    Pending{Req::UserVoice, user, "", false, 0});
            return;
        }
}

void Client::FetchFriendName(const std::string& channel) {
    if (status_ != Status::Ready) return;
    Command("GET_CHANNEL", Dump(json{{"channel_id", channel}}), Pending{Req::FriendName, channel, "", false, 0});
}

}  // namespace dc
