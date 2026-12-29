// Idiomas: español, alemán, inglés y catalán. Cada texto que se ve tiene una clave
// y su fila en lang_table.inc. Sin nada de Windows, para probarlo en Linux.
#pragma once
#include <initializer_list>
#include <string>
#include <vector>

namespace lang {

enum Language { ES, DE, EN, CA, kLanguages };

enum K : int {
#define X(key, es, de, en, ca) key,
#include "lang_table.inc"
#undef X
    kKeys,
    kNone = -1,
};

void Set(int language);
int Current();
const char* Utf8(K key);                   // en el idioma puesto
const char* Utf8In(int language, K key);
std::wstring Wide(const char* utf8);
std::wstring Fill(std::wstring text, std::initializer_list<std::wstring> parts);  // {0}, {1}

const wchar_t* Code(int language);          // "es", "de", "en", "ca"
int FromCode(const std::wstring& code);     // -1 = automático (o desconocido)
int FromTag(const std::wstring& tag);       // "es-MX" -> ES; -1 si no lo tenemos
int Detect(const std::vector<std::wstring>& tags);  // el primero que tengamos; si no, inglés

// Para el registro, que va en español: si "text" es una fila tal cual, la española.
std::wstring ForLog(const std::wstring& text);

// Qué guardar en "Idioma" cuando todavía no hay nada: quien ya tenía ajustes sigue en
// español; recién instalado, el del instalador; si no, automático.
std::wstring FirstChoice(bool hadSettings, const std::wstring& fromInstaller);

}  // namespace lang

inline std::wstring T(lang::K key) { return lang::Wide(lang::Utf8(key)); }
inline std::wstring T(lang::K key, std::initializer_list<std::wstring> parts) { return lang::Fill(T(key), parts); }
