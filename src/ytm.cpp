#include "ytm.h"
#include "lang.h"

#include "../third_party/json/json.hpp"

namespace ytm {

using json = nlohmann::json;

namespace {

const std::string kSite = "https://music.youtube.com";
const uint64_t kTimeoutMs = 20000;
const uint64_t kInsistMs = 30000;  // cuánto se insiste con una página que aún no carga
const uint64_t kRetryMs = 700;

// Lectura sin sorpresas: lo que no venga o venga con otro tipo se queda vacío.
std::string Str(const json& o, const char* key) {
    auto it = o.find(key);
    return it != o.end() && it->is_string() ? it->get<std::string>() : std::string();
}
bool Flag(const json& o, const char* key) {
    auto it = o.find(key);
    return it != o.end() && it->is_boolean() && it->get<bool>();
}
int Num(const json& o, const char* key, int fallback = 0) {
    auto it = o.find(key);
    if (it == o.end() || !it->is_number()) return fallback;
    double v = it->get<double>();
    return v > -1e9 && v < 1e9 ? static_cast<int>(v) : fallback;
}

Item ParseItem(const json& o) {
    Item i;
    i.title = Str(o, "t");
    i.sub = Str(o, "s");
    i.img = Str(o, "img");
    i.video = Str(o, "v");
    i.playlist = Str(o, "p");
    i.browse = Str(o, "b");
    i.selected = Flag(o, "sel");
    i.index = Num(o, "i", -1);
    return i;
}

std::vector<Item> ParseItems(const json& list) {
    std::vector<Item> out;
    if (!list.is_array()) return out;
    for (const auto& o : list)
        if (o.is_object()) out.push_back(ParseItem(o));
    return out;
}

// ¿Es la página de YouTube Music? (el servidor exacto, con o sin puerto)
bool OurSite(const std::string& url) {
    return url.rfind(kSite, 0) == 0 && url.size() > kSite.size() && (url[kSite.size()] == '/' || url[kSite.size()] == ':');
}

std::string Quote(const std::string& s) { return json(s).dump(-1, ' ', false, json::error_handler_t::replace); }

bool SameVisible(const State& a, const State& b) {
    return a.ready == b.ready && a.logged == b.logged && a.playing == b.playing && a.muted == b.muted &&
           a.title == b.title && a.artist == b.artist && a.video == b.video && a.img == b.img && a.like == b.like &&
           a.repeat == b.repeat && a.volume == b.volume && a.dur == b.dur;
}

}  // namespace

void Client::Connect(Writer writer, std::string bridgeScript) {
    Disconnect();
    writer_ = std::move(writer);
    bridge_ = std::move(bridgeScript);
    nextTargets_ = 0;
    SetStatus(Status::Waiting);
}

void Client::Disconnect() {
    writer_ = nullptr;
    buffer_.clear();
    ResetPage();
    pages_.clear();
    SetStatus(Status::Off);
}

void Client::ResetPage() {
    session_.clear();
    failedPolls_ = 0;
    pending_.clear();
    attaching_ = polling_ = false;
    state_ = State();
    for (auto& p : pages_) p.second.loading = false;
}

void Client::SetStatus(Status s) {
    if (s == status_) return;
    status_ = s;
    ++revision_;
}

void Client::Send(const std::string& method, const std::string& paramsJson, bool toPage,
                  std::function<void(bool, const void*)> done) {
    if (!writer_) return;
    int id = nextId_++;
    std::string msg = "{\"id\":" + std::to_string(id) + ",\"method\":" + Quote(method);
    if (toPage) msg += ",\"sessionId\":" + Quote(session_);
    msg += ",\"params\":" + paramsJson + "}";
    Pending p;
    p.done = std::move(done);
    p.at = now_;
    pending_[id] = std::move(p);
    if (!writer_(msg)) Disconnect();
}

void Client::Eval(const std::string& call, std::function<void(bool, const void*)> done, bool retry) {
    std::string expression =
        "location.hostname!=='music.youtube.com'?{err:'otra_pagina'}:"
        "window.__psmenu?window.__psmenu." +
        call + ":{err:'sin_puente'}";
    json params = {{"expression", expression}, {"awaitPromise", true}, {"returnByValue", true}};
    Send("Runtime.evaluate", params.dump(), true, [this, call, done, retry](bool ok, const void* raw) {
        const json* value = nullptr;
        if (ok) {
            const json& reply = *static_cast<const json*>(raw);
            auto r = reply.find("result");
            if (!reply.contains("exceptionDetails") && r != reply.end() && r->is_object() && r->contains("value"))
                value = &(*r)["value"];
        }
        if (!value || !value->is_object()) {
            if (done) done(false, nullptr);
            return;
        }
        std::string err = Str(*value, "err");
        if (err == "otra_pagina") {
            SetStatus(Status::Waiting);
            if (state_.ready) {
                state_ = State();
                ++revision_;
            }
        }
        if (err == "sin_puente" && retry) {
            json inject = {{"expression", "location.hostname==='music.youtube.com'&&" + bridge_},
                           {"returnByValue", true}};
            Send("Runtime.evaluate", inject.dump(), true, [this, call, done](bool injected, const void*) {
                if (injected)
                    Eval(call, done, false);
                else if (done)
                    done(false, nullptr);
            });
            return;
        }
        if (done) done(true, value);
    });
}

void Client::Command(const std::string& call) {
    if (session_.empty()) return;
    Eval(call, nullptr);
    nextState_ = now_ + 350;  // mira enseguida cómo ha quedado
}

void Client::SetVolume(int volume) {
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    state_.volume = volume;
    ++revision_;
    Command("volume(" + std::to_string(volume) + ")");
}

void Client::Play(const std::string& video, const std::string& playlist) {
    if (video.empty() && playlist.empty()) return;
    Command("play(" + Quote(video) + "," + Quote(playlist) + ")");
}

void Client::Jump(int index) {
    if (index >= 0) Command("jump(" + std::to_string(index) + ")");
}

const Page* Client::Get(const std::string& key) const {
    auto it = pages_.find(key);
    return it == pages_.end() ? nullptr : &it->second;
}

void Client::Reload(const std::string& key) {
    auto it = pages_.find(key);
    if (it != pages_.end() && !it->second.loading) {
        it->second.at = 0;
        it->second.error.clear();
        it->second.firstTry = it->second.retryAt = 0;
    }
    Load(key);
}

void Client::Load(const std::string& key) {
    if (session_.empty() || status_ != Status::Ready) return;
    Page& page = pages_[key];
    if (page.loading || (page.retryAt && now_ < page.retryAt)) return;
    const uint64_t keep = key == "queue" ? 2500 : (page.error.empty() ? 10 * 60 * 1000 : 10000);
    if (page.at && now_ - page.at < keep) return;
    page.loading = true;
    ++revision_;

    std::string call = key == "home"      ? "home()"
                       : key == "charts"  ? "charts()"
                       : key == "library" ? "library()"
                       : key == "queue"   ? "queue()"
                                          : "open(" + Quote(key) + ")";
    Eval(call, [this, key](bool ok, const void* raw) {
        Page& p = pages_[key];
        p.loading = false;
        p.at = now_ ? now_ : 1;
        ++revision_;
        // Recién abierto, YouTube Music puede tardar en contestar: se insiste antes de dar error.
        const auto failed = [&](lang::K why) {
            if (!p.firstTry) p.firstTry = p.at;
            if (p.sections.empty() && now_ - p.firstTry < kInsistMs) {
                p.at = 0;
                p.retryAt = now_ + kRetryMs;
                return;
            }
            p.firstTry = p.retryAt = 0;
            p.error = lang::Utf8(why);
        };
        if (!ok) return failed(lang::S_YTM_NO_ANSWER);
        const json& v = *static_cast<const json*>(raw);
        if (v.contains("err")) return failed(lang::S_YTM_STILL_LOADING);
        p.firstTry = p.retryAt = 0;
        p.error.clear();
        const std::vector<Section> before = key == "queue" ? std::vector<Section>() : p.sections;
        p.sections.clear();
        if (v.contains("sections") && v["sections"].is_array()) {
            for (const auto& s : v["sections"]) {
                if (!s.is_object() || !s.contains("items")) continue;
                Section section;
                section.title = Str(s, "title");
                section.items = ParseItems(s["items"]);
                p.sections.push_back(std::move(section));
            }
        } else if (v.contains("items")) {
            Section section;
            section.items = ParseItems(v["items"]);
            p.sections.push_back(std::move(section));
        }
        // Al refrescar, si llega vacía se queda lo que había (no desaparece nada de golpe).
        if (p.sections.empty() && !before.empty()) p.sections = before;
    });
}

void Client::Tick(uint64_t now) {
    now_ = now;
    if (!writer_) return;

    // Peticiones que nunca contestaron
    std::vector<std::function<void(bool, const void*)>> expired;
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (now - it->second.at > kTimeoutMs) {
            expired.push_back(std::move(it->second.done));
            it = pending_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto& done : expired)
        if (done) done(false, nullptr);

    // Páginas que se vuelven a pedir solas
    for (auto& entry : pages_)
        if (entry.second.retryAt && now >= entry.second.retryAt && !entry.second.loading) {
            entry.second.retryAt = 0;
            Load(entry.first);
        }

    if (session_.empty()) {
        if (attaching_ || now < nextTargets_) return;
        nextTargets_ = now + 1000;
        attaching_ = true;
        Send("Target.getTargets", "{}", false, [this](bool ok, const void* raw) {
            attaching_ = false;
            if (!ok) return;
            const json& result = *static_cast<const json*>(raw);
            if (!result.contains("targetInfos") || !result["targetInfos"].is_array()) return;
            std::string target;
            for (const auto& t : result["targetInfos"])
                if (t.is_object() && Str(t, "type") == "page" && OurSite(Str(t, "url"))) {
                    target = Str(t, "targetId");
                    break;
                }
            if (target.empty()) return;
            attaching_ = true;
            json params = {{"targetId", target}, {"flatten", true}};
            Send("Target.attachToTarget", params.dump(), false, [this](bool attached, const void* r) {
                attaching_ = false;
                if (!attached) return;
                session_ = Str(*static_cast<const json*>(r), "sessionId");
                nextState_ = 0;
            });
        });
        return;
    }

    if (!polling_ && now >= nextState_) {
        polling_ = true;
        nextState_ = now + (active_ ? 1000 : 4000);
        Eval("state()", [this](bool ok, const void* raw) {
            polling_ = false;
            if (!ok) {
                if (++failedPolls_ >= 3) {  // se vuelve a enganchar a la página
                    ResetPage();
                    SetStatus(Status::Waiting);
                }
                return;
            }
            failedPolls_ = 0;
            const json& v = *static_cast<const json*>(raw);
            if (v.contains("err")) return;
            State s;
            s.ready = Flag(v, "ready");
            s.logged = Flag(v, "logged");
            s.playing = Flag(v, "playing");
            s.muted = Flag(v, "muted");
            s.title = Str(v, "title");
            s.artist = Str(v, "artist");
            s.video = Str(v, "video");
            s.list = Str(v, "list");
            s.img = Str(v, "img");
            s.like = Str(v, "like");
            s.repeat = Str(v, "repeat");
            s.time = Num(v, "time");
            s.dur = Num(v, "dur");
            s.volume = Num(v, "volume");
            SetStatus(Status::Ready);
            // Al iniciar o cerrar sesión las listas guardadas dejan de valer.
            if (s.logged != state_.logged) pages_.clear();
            bool changed = !SameVisible(s, state_) || (s.playing && s.time != state_.time);
            state_ = s;
            if (changed) ++revision_;
        });
    }
}

void Client::Feed(const char* data, size_t size) {
    buffer_.append(data, size);
    size_t start = 0;
    for (;;) {
        size_t end = buffer_.find('\0', start);
        if (end == std::string::npos) break;
        std::string message = buffer_.substr(start, end - start);
        start = end + 1;
        Handle(message);
        if (buffer_.empty()) return;  // nos hemos desconectado mientras tanto
    }
    buffer_.erase(0, start);
    if (buffer_.size() > 32u * 1024 * 1024) buffer_.clear();
}

void Client::Handle(const std::string& message) {
    json m = json::parse(message, nullptr, false);
    if (m.is_discarded() || !m.is_object()) return;
    if (m.contains("id") && m["id"].is_number_integer()) {
        auto it = pending_.find(m["id"].get<int>());
        if (it == pending_.end()) return;
        auto done = std::move(it->second.done);
        pending_.erase(it);
        if (!done) return;
        if (m.contains("result") && m["result"].is_object())
            done(true, &m["result"]);
        else
            done(false, nullptr);
        return;
    }
    if (Str(m, "method") == "Target.detachedFromTarget" && m.contains("params") && m["params"].is_object() &&
        Str(m["params"], "sessionId") == session_) {
        ResetPage();
        SetStatus(Status::Waiting);
    }
}

}  // namespace ytm
