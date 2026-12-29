// El registro se puede mandar a otra persona: aquí se le quita a cada línea lo que
// pueda decir quién eres. Sin nada de Windows, para probarlo en Linux.
#pragma once
#include <string>

namespace logc {

inline wchar_t Low(wchar_t c) {
    if (c == L'/') return L'\\';
    return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c - L'A' + L'a') : c;
}

inline size_t FindPath(const std::wstring& text, const std::wstring& what, size_t from) {
    if (what.empty() || text.size() < what.size()) return std::wstring::npos;
    for (size_t i = from; i + what.size() <= text.size(); ++i) {
        size_t n = 0;
        while (n < what.size() && Low(text[i + n]) == Low(what[n])) ++n;
        if (n == what.size()) return i;
    }
    return std::wstring::npos;
}

// profile = %USERPROFILE% de verdad ("C:\Users\Nombre"); puede ir vacío.
inline std::wstring Clean(std::wstring line, const std::wstring& profile) {
    // 0. Las primeras versiones apuntaban tu nombre: esa línea se va entera.
    if (line.find(L"  Usuario: ") != std::wstring::npos) return L"";
    // 1. Tu carpeta.
    if (profile.size() > 3)
        for (size_t at = FindPath(line, profile, 0); at != std::wstring::npos; at = FindPath(line, profile, at))
            line.replace(at, profile.size(), L"%USERPROFILE%"), at += 13;
    // 2. La carpeta de cualquier otro usuario (o la tuya escrita de otra forma).
    for (size_t at = FindPath(line, L"\\Users\\", 0); at != std::wstring::npos; at = FindPath(line, L"\\Users\\", at)) {
        at += 7;
        size_t end = at;
        while (end < line.size() && line[end] != L'\\' && line[end] != L'/' && line[end] != L'"') ++end;
        if (end > at) line.replace(at, end - at, L"%USERNAME%");
    }
    // 3. Lo que va detrás de "?" en una dirección.
    for (size_t at = line.find(L"://"); at != std::wstring::npos; at = line.find(L"://", at + 3)) {
        size_t q = at + 3;
        while (q < line.size() && line[q] != L'?' && line[q] != L'#' && line[q] != L' ') ++q;
        if (q >= line.size() || line[q] == L' ') continue;
        size_t end = q;
        while (end < line.size() && line[end] != L' ') ++end;
        line.replace(q, end - q, L"?...");
    }
    // 4. Números largos: los identificadores de Discord tienen 17 cifras o más.
    for (size_t i = 0; i < line.size();) {
        if (line[i] < L'0' || line[i] > L'9') {
            ++i;
            continue;
        }
        size_t end = i;
        while (end < line.size() && line[end] >= L'0' && line[end] <= L'9') ++end;
        if (end - i >= 17) {
            line.replace(i, end - i, L"<id>");
            i += 4;
        } else {
            i = end;
        }
    }
    return line;
}

}  // namespace logc
