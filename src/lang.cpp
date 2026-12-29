#include "lang.h"

namespace lang {
namespace {

const char* const kTable[kKeys][kLanguages] = {
#define X(key, es, de, en, ca) {es, de, en, ca},
#include "lang_table.inc"
#undef X
};

int g_language = ES;

const wchar_t* const kCodes[kLanguages] = {L"es", L"de", L"en", L"ca"};

}  // namespace

void Set(int language) { g_language = language >= 0 && language < kLanguages ? language : EN; }
int Current() { return g_language; }

const char* Utf8In(int language, K key) {
    if (key < 0 || key >= kKeys || language < 0 || language >= kLanguages) return "";
    return kTable[key][language];
}

const char* Utf8(K key) { return Utf8In(g_language, key); }

std::wstring Wide(const char* utf8) {
    std::wstring out;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8);
    while (*p) {
        unsigned c = *p++;
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more) c &= 0x3F >> more;
        for (; more && (*p & 0xC0) == 0x80; --more) c = (c << 6) | (*p++ & 0x3F);
        if (c > 0xFFFF && sizeof(wchar_t) == 2) {
            c -= 0x10000;
            out += static_cast<wchar_t>(0xD800 | (c >> 10));
            out += static_cast<wchar_t>(0xDC00 | (c & 0x3FF));
        } else {
            out += static_cast<wchar_t>(c);
        }
    }
    return out;
}

std::wstring Fill(std::wstring text, std::initializer_list<std::wstring> parts) {
    // De una pasada: lo que venga dentro de un dato (un nombre con "{1}") no se toca.
    std::wstring out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'{' && i + 2 < text.size() && text[i + 2] == L'}' && text[i + 1] >= L'0' &&
            static_cast<size_t>(text[i + 1] - L'0') < parts.size()) {
            out += *(parts.begin() + (text[i + 1] - L'0'));
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

const wchar_t* Code(int language) { return language >= 0 && language < kLanguages ? kCodes[language] : L"auto"; }

int FromCode(const std::wstring& code) {
    for (int i = 0; i < kLanguages; ++i)
        if (code == kCodes[i]) return i;
    return -1;
}

int FromTag(const std::wstring& tag) {
    std::wstring head = tag.substr(0, tag.find_first_of(L"-_"));
    for (auto& c : head)
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    return FromCode(head);
}

int Detect(const std::vector<std::wstring>& tags) {
    for (const auto& t : tags) {
        const int l = FromTag(t);
        if (l >= 0) return l;
    }
    return EN;
}

std::wstring ForLog(const std::wstring& text) {
    const size_t cut = text.find(L"  \u00B7  ");  // dos textos juntos: cada uno por su lado
    if (cut != std::wstring::npos) return ForLog(text.substr(0, cut)) + text.substr(cut, 5) + ForLog(text.substr(cut + 5));
    for (int k = 0; k < kKeys; ++k)
        if (Wide(kTable[k][g_language]) == text) return Wide(kTable[k][ES]);
    return text;
}

std::wstring FirstChoice(bool hadSettings, const std::wstring& fromInstaller) {
    if (hadSettings) return L"es";
    return FromCode(fromInstaller) >= 0 ? fromInstaller : std::wstring(L"auto");
}

}  // namespace lang
