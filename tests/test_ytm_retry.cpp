// Abrir Música con YouTube Music todavía cargando: se insiste sin enseñar error.
// g++ -std=c++17 -Wall -Wextra tests/test_ytm_retry.cpp src/ytm.cpp src/lang.cpp -o /tmp/t && /tmp/t
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "../src/ytm.h"

static int failures = 0, passed = 0;
#define CHECK(x) \
    do { if (!(x)) { printf("FALLO linea %d: %s\n", __LINE__, #x); ++failures; } else ++passed; } while (0)

struct Fake {
    ytm::Client c;
    std::vector<std::string> out;
    uint64_t t = 1000;
    int asked = 0;
    enum { Loading, Good, Silent } mode = Loading;
    Fake() {
        c.Connect([this](const std::string& m) { return Answer(m); }, "x");
    }
    bool Answer(const std::string& m) {
        const std::string id = std::to_string(atoi(m.c_str() + 6));
        std::string r;
        if (m.find("Target.getTargets") != std::string::npos)
            r = R"({"targetInfos":[{"type":"page","url":"https://music.youtube.com/","targetId":"t"}]})";
        else if (m.find("attachToTarget") != std::string::npos)
            r = R"({"sessionId":"s"})";
        else if (m.find(".state()") != std::string::npos)
            r = R"({"result":{"value":{"ready":true,"logged":true,"playing":false}}})";
        else if (m.find(".home()") != std::string::npos) {
            ++asked;
            if (mode == Silent) return true;
            r = mode == Good ? R"({"result":{"value":{"sections":[{"title":"A","items":[{"t":"x","v":"y"}]}]}}})"
                             : R"({"result":{"value":{"err":"cargando"}}})";
        } else
            r = R"({"result":{"value":{"ok":true}}})";
        out.push_back("{\"id\":" + id + ",\"result\":" + r + "}");
        return true;
    }
    void Run(uint64_t ms) {
        for (const uint64_t end = t + ms; t < end;) {
            t += 100;
            c.Tick(t);
            auto q = out;
            out.clear();
            for (auto& s : q) c.Feed(s.c_str(), s.size() + 1);
        }
    }
};

int main() {
    {  // tarda 5 s: nunca hay error y al final llega, sin que nadie lo vuelva a pedir
        Fake f;
        f.Run(3000);
        CHECK(f.c.status() == ytm::Status::Ready);
        f.c.Load("home");
        bool error = false;
        for (int i = 0; i < 50; ++i) {
            f.Run(100);
            error = error || !f.c.Get("home")->error.empty();
        }
        CHECK(!error && f.asked > 3 && f.asked < 12 && f.c.Get("home")->sections.empty());
        f.mode = Fake::Good;
        f.Run(1500);
        CHECK(f.c.Get("home")->sections.size() == 1 && f.c.Get("home")->error.empty() && f.c.Get("home")->at);
        const int asked = f.asked;
        f.Run(20000);
        CHECK(f.asked == asked);  // ya no se insiste
    }
    {  // no carga nunca: a los 30 s sí se dice, y Reintentar vuelve a insistir
        Fake f;
        f.Run(3000);
        f.c.Load("home");
        f.Run(29000);
        CHECK(f.c.Get("home")->error.empty());
        f.Run(3000);
        CHECK(!f.c.Get("home")->error.empty() && f.c.Get("home")->at);
        f.mode = Fake::Good;
        f.c.Reload("home");
        f.Run(1000);
        CHECK(f.c.Get("home")->sections.size() == 1 && f.c.Get("home")->error.empty());
    }
    {  // no contesta: acaba en error, no se queda cargando para siempre
        Fake f;
        f.Run(3000);
        f.mode = Fake::Silent;
        f.c.Load("home");
        f.Run(70000);
        CHECK(!f.c.Get("home")->error.empty());
    }
    printf("%d bien, %d fallos\n", passed, failures);
    return failures ? 1 : 0;
}
