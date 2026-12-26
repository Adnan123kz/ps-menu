// Música: la última canción escuchada y qué portadas sacar de la memoria.
// No usa Windows: se puede probar en Linux.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../third_party/json/json.hpp"

namespace musiccore {

struct LastSong {
    std::string title, artist, img, video, playlist;  // UTF-8
    bool empty() const { return video.empty(); }
};

inline std::string ToJson(const LastSong& s) {
    nlohmann::json j = {{"title", s.title},       {"artist", s.artist}, {"img", s.img},
                        {"video", s.video},       {"playlist", s.playlist}};
    return j.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
}

// false si el archivo está roto o no trae canción.
inline bool FromJson(const std::string& text, LastSong& out) {
    if (text.size() > 16384) return false;
    const nlohmann::json j = nlohmann::json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return false;
    auto str = [&](const char* k) {
        auto it = j.find(k);
        return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
    };
    LastSong s{str("title"), str("artist"), str("img"), str("video"), str("playlist")};
    if (s.video.empty() || s.title.empty()) return false;
    out = s;
    return true;
}

constexpr size_t kCoverMemoryCap = 90u * 1024 * 1024;  // portadas ya decodificadas

struct CachedCover {
    std::string key;
    size_t bytes = 0;
    uint64_t used = 0;    // más pequeño = hace más que no se usa
    bool pinned = false;  // se está viendo: no se toca
};

// Qué sacar de la memoria (lo que hace más que no se usa) si se pasa del tope.
inline std::vector<std::string> PlanCoverEviction(std::vector<CachedCover> items, size_t cap) {
    std::vector<std::string> out;
    size_t total = 0;
    for (const auto& i : items) total += i.bytes;
    if (total <= cap) return out;
    std::sort(items.begin(), items.end(), [](const CachedCover& a, const CachedCover& b) {
        return a.used != b.used ? a.used < b.used : a.key < b.key;
    });
    for (const auto& i : items) {
        if (total <= cap) break;
        if (i.pinned) continue;
        out.push_back(i.key);
        total -= i.bytes;
    }
    return out;
}

}  // namespace musiccore
