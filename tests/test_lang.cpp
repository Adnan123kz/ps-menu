// g++ -std=c++17 -Wall -Wextra tests/test_lang.cpp src/lang.cpp -o /tmp/t && /tmp/t
// Los cuatro idiomas: completos, con los mismos huecos, sin copias del español.
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include "../src/lang.h"
#include "../src/theme.h"

static int g_checks = 0, g_fails = 0;
static void Check(bool ok, const std::string& what) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        printf("MAL: %s\n", what.c_str());
    }
}

static const char* const kNames[] = {
#define X(key, es, de, en, ca) #key,
#include "../src/lang_table.inc"
#undef X
};

static std::multiset<std::string> Marks(const std::string& s) {
    std::multiset<std::string> m;
    for (size_t i = 0; i + 2 < s.size(); ++i)
        if (s[i] == '{' && s[i + 2] == '}' && s[i + 1] >= '0' && s[i + 1] <= '9') m.insert(s.substr(i, 3));
    return m;
}

int main() {
    using namespace lang;
    // Iguales que en español porque así se dicen.
    const std::set<std::string> same = {"S_PARTY", "S_DESKTOP", "S_LANGUAGE", "S_SECONDS", "S_TAB_PLAYLISTS",
                                        "S_THEME_12", "S_CHAT"};
    for (int k = 0; k < kKeys; ++k) {
        const std::string name = kNames[k];
        const std::string es = Utf8In(ES, static_cast<K>(k));
        for (int l = 0; l < kLanguages; ++l) {
            const std::string s = Utf8In(l, static_cast<K>(k));
            const std::string where = name + " " + std::to_string(l);
            Check(!s.empty(), where + " vacio");
            Check(!s.empty() && s.front() != ' ' && s.back() != ' ', where + " con espacios en las puntas");
            Check(Marks(s) == Marks(es), where + " huecos distintos");
            if (l == DE || l == EN) Check(s != es || same.count(name), where + " igual que el espanol: " + s);
        }
    }
    for (int i = 0; i < theme::kCount; ++i)
        Check(Wide(Utf8In(ES, static_cast<K>(S_THEME_0 + i))) == theme::kThemes[i].name,
              "nombre del color " + std::to_string(i));

    Check(Detect({L"ca-ES"}) == CA && Detect({L"es-MX"}) == ES && Detect({L"de-AT"}) == DE, "ca, es, de");
    Check(Detect({L"en-GB"}) == EN && Detect({L"fr-FR"}) == EN && Detect({}) == EN, "en y los demas");
    Check(Detect({L"fr-FR", L"ca-ES"}) == CA, "el primero que tengamos");
    Check(FromCode(L"es") == ES && FromCode(L"auto") == -1 && FromCode(L"xx") == -1 && FromCode(L"") == -1,
          "codigo desconocido = automatico");
    Check(FirstChoice(true, L"de") == L"es" && FirstChoice(false, L"de") == L"de", "primera vez");
    Check(FirstChoice(false, L"") == L"auto" && FirstChoice(false, L"xx") == L"auto", "sin instalador");

    Set(ES);
    Check(T(S_CLOSE_APP, {L"Juego {1}"}) == L"Cerrar Juego {1}", "el dato no se toca");
    Set(DE);
    Check(T(S_CLOSE_APP, {L"X"}) == L"Schlie\u00DFen: X", "cada idioma pone su frase");
    // Si no caben, se parten en dos líneas: el texto largo empieza por el corto.
    for (Language l : {ES, DE, EN, CA}) {
        Set(l);
        const std::pair<std::wstring, std::wstring> starts[] = {
            {T(S_SAVE_LAST_SPAN, {L"30 s"}), T(S_SAVE_LAST)},
            {T(S_GAME_BAR_LONG), T(S_GAME_BAR)},
            {T(S_CLOSE_APP, {L"X"}), T(S_CLOSE)}};
        for (const auto& p : starts)
            Check(p.first.compare(0, p.second.size(), p.second) == 0, "no empieza por el corto, idioma " + std::to_string(static_cast<int>(l)));
    }
    Set(ES);
    Check(ForLog(T(S_SETUP_DONE)) == Wide(Utf8In(ES, S_SETUP_DONE)) && ForLog(L"otra cosa") == L"otra cosa",
          "registro en espanol");
    Set(99);
    Check(Current() == EN, "idioma fuera de rango");
    printf("%d textos, %d comprobaciones, %d fallos\n", static_cast<int>(kKeys), g_checks, g_fails);
    return g_fails ? 1 : 0;
}
