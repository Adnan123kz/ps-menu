// Pruebas de la caché de portadas (nombres y qué borrar). Sin Windows.
#include <cstdio>
#include <set>

#include "../src/cover_core.h"

static int fails = 0, checks = 0;
#define CHECK(c) \
    do { ++checks; if (!(c)) { ++fails; printf("FALLO linea %d: %s\n", __LINE__, #c); } } while (0)

int main() {
    using namespace covercore;
    CHECK(Hash("") == 1469598103934665603ull);
    CHECK(Hash("a") != Hash("b"));
    const std::string n = FileName("https://i.ytimg.com/vi/abc/1.jpg");
    CHECK(n.size() == 20 && n.substr(16) == ".img");
    CHECK(n == FileName("https://i.ytimg.com/vi/abc/1.jpg"));
    CHECK(n.find_first_not_of("0123456789abcdef") == 16);
    std::set<std::string> names;
    for (int i = 0; i < 20000; ++i) names.insert(FileName("https://lh3.googleusercontent.com/x" + std::to_string(i)));
    CHECK(names.size() == 20000);

    std::vector<File> files;
    for (int i = 0; i < 10; ++i) files.push_back(File{std::to_wstring(i), 10, static_cast<uint64_t>(100 - i)});
    CHECK(PlanEviction(files, 100, 90).empty());  // justo en el tope: no se toca
    auto out = PlanEviction(files, 99, 70);
    CHECK(out.size() == 3 && out[0] == L"9" && out[1] == L"8" && out[2] == L"7");  // los más viejos
    CHECK(PlanEviction(files, 0, 0).size() == 10);
    CHECK(PlanEviction({}, 0, 0).empty());

    printf("%d comprobaciones, %d fallos\n", checks, fails);
    return fails ? 1 : 0;
}
