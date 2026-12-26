// Caché de portadas en disco: nombre de cada archivo y cuáles borrar cuando se
// llena. No usa Windows: se puede probar en Linux.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace covercore {

constexpr uint64_t kDiskCap = 100ull * 1024 * 1024;  // tope en disco
constexpr uint64_t kDiskTrim = 90ull * 1024 * 1024;  // al pasarse, se baja hasta aquí

// FNV-1a de 64 bits de la dirección.
inline uint64_t Hash(const std::string& url) {
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : url) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

inline std::string FileName(const std::string& url) {
    static const char* const hex = "0123456789abcdef";
    uint64_t h = Hash(url);
    std::string name(16, '0');
    for (int i = 15; i >= 0; --i, h >>= 4) name[i] = hex[h & 15];
    return name + ".img";
}

struct File {
    std::wstring name;
    uint64_t size = 0;
    uint64_t time = 0;  // última escritura
};

// Qué borrar (los más viejos primero) si el total pasa de "cap".
inline std::vector<std::wstring> PlanEviction(std::vector<File> files, uint64_t cap, uint64_t trimTo) {
    std::vector<std::wstring> out;
    uint64_t total = 0;
    for (const auto& f : files) total += f.size;
    if (total <= cap) return out;
    std::sort(files.begin(), files.end(),
              [](const File& a, const File& b) { return a.time != b.time ? a.time < b.time : a.name < b.name; });
    for (const auto& f : files) {
        if (total <= trimTo) break;
        out.push_back(f.name);
        total -= f.size;
    }
    return out;
}

}  // namespace covercore
