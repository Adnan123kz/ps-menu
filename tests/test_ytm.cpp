// Prueba de punta a punta en Linux: el cliente de PS Menu habla por tubería con un
// Chrome de verdad que carga una imitación de YouTube Music (tests/mock).
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <thread>

#include "../src/ytm.h"

static uint64_t Now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
static int failures = 0;
#define CHECK(x) \
    do { if (!(x)) { printf("FALLO linea %d: %s\n", __LINE__, #x); ++failures; } else ++passed; } while (0)
static int passed = 0;

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { puts("uso: test_ytm <ytm_bridge.js> <url>"); return 2; }
    std::ifstream f(argv[1]);
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string bridge = ss.str();

    signal(SIGPIPE, SIG_IGN);
    int toChild[2], fromChild[2];
    if (pipe(toChild) || pipe(fromChild)) return 2;
    pid_t pid = fork();
    if (pid == 0) {
        int in = fcntl(toChild[0], F_DUPFD, 10), out = fcntl(fromChild[1], F_DUPFD, 10);
        for (int i = 3; i < 10; ++i) close(i);
        dup2(in, 3);
        dup2(out, 4);
        close(in);
        close(out);
        execlp("google-chrome", "google-chrome", "--headless=new", "--no-sandbox", "--remote-debugging-pipe",
               "--no-proxy-server", "--ignore-certificate-errors", "--host-resolver-rules=MAP music.youtube.com 127.0.0.1",
               "--user-data-dir=/tmp/ytm-test-profile", "--no-first-run", argv[2], static_cast<char*>(nullptr));
        _exit(127);
    }
    close(toChild[0]);
    close(fromChild[1]);

    ytm::Client c;
    const bool trace = getenv("YTM_TRACE") != nullptr;
    c.Connect([&](const std::string& m) {
        if (trace) printf(">> %.300s\n", m.c_str());
        std::string framed = m;
        framed.push_back('\0');
        return write(toChild[1], framed.data(), framed.size()) == static_cast<ssize_t>(framed.size());
    }, bridge);

    auto pump = [&](int ms, const std::function<bool()>& until) {
        const uint64_t end = Now() + ms;
        while (Now() < end) {
            pollfd p{fromChild[0], POLLIN, 0};
            if (poll(&p, 1, 20) > 0) {
                char buf[777];  // trozos pequeños a propósito
                ssize_t n = read(fromChild[0], buf, sizeof(buf));
                if (n > 0) c.Feed(buf, static_cast<size_t>(n));
                if (n > 0 && trace) printf("<< %.*s\n", static_cast<int>(std::min<ssize_t>(n, 300)), buf);
                if (n == 0) return false;
            }
            c.Tick(Now());
            if (until()) return true;
        }
        return false;
    };
    auto loaded = [&](const char* key) {
        c.Load(key);
        return pump(15000, [&] { const ytm::Page* p = c.Get(key); return p && !p->loading; });
    };

    CHECK(pump(20000, [&] { return c.status() == ytm::Status::Ready && c.state().ready; }));
    CHECK(c.state().logged);
    CHECK(c.state().title == "Canción uno");
    CHECK(c.state().artist == "Artista A");
    CHECK(c.state().img == "https://lh3.googleusercontent.com/a=w226-h226-l90");
    CHECK(c.state().time == 61 && c.state().dur == 200 && c.state().volume == 70 && !c.state().playing);

    c.Toggle();
    CHECK(pump(4000, [&] { return c.state().playing; }));
    c.Next();
    CHECK(pump(4000, [&] { return c.state().video == "vid2"; }));
    CHECK(c.state().title == "Canción dos ñ € 日本");
    c.Previous();
    CHECK(pump(4000, [&] { return c.state().video == "vid1"; }));
    c.Like();
    CHECK(pump(4000, [&] { return c.state().like == "LIKE"; }));
    c.Repeat();
    CHECK(pump(4000, [&] { return c.state().repeat == "ALL"; }));
    c.SetVolume(35);
    CHECK(pump(4000, [&] { return c.state().volume == 35; }));
    c.Play("vid3", "PL123");
    CHECK(pump(4000, [&] { return c.state().video == "vid3"; }));
    CHECK(c.state().title == "Comillas \"raras\" \\ y ñ");
    c.Jump(1);
    CHECK(pump(4000, [&] { return c.state().video == "vid2"; }));

    CHECK(loaded("home"));
    const ytm::Page* home = c.Get("home");
    CHECK(home && home->error.empty() && home->sections.size() == 3);
    if (home && home->sections.size() == 3) {
        CHECK(home->sections[0].title == "Selección rápida" && home->sections[0].items.size() == 3);
        CHECK(home->sections[0].items[0].video == "vid1" && home->sections[0].items[0].sub == "Artista A");
        CHECK(home->sections[0].items[0].img == "https://lh3.googleusercontent.com/a=w226-h226-l90");
        CHECK(home->sections[1].items[0].img == "https://lh3.googleusercontent.com/a=w226-h226-l90");
        CHECK(home->sections[1].items[0].playlist == "RDTMAK" && home->sections[1].items[0].video.empty());
        CHECK(home->sections[1].items[1].browse == "VLPL123");
        CHECK(home->sections[2].title == "Más para ti" && home->sections[2].items[0].browse == "MPREb_1");
    }
    CHECK(loaded("library"));
    const ytm::Page* lib = c.Get("library");
    CHECK(lib && lib->sections.size() == 1 && lib->sections[0].items.size() == 1);
    CHECK(loaded("charts"));
    CHECK(c.Get("charts") && c.Get("charts")->sections.size() == 1);
    CHECK(loaded("VLPL123"));
    CHECK(c.Get("VLPL123") && !c.Get("VLPL123")->sections.empty() && c.Get("VLPL123")->sections[0].items.size() == 3);
    CHECK(loaded("queue"));
    const ytm::Page* q = c.Get("queue");
    CHECK(q && !q->sections.empty() && q->sections[0].items.size() == 3);
    if (q && !q->sections.empty() && q->sections[0].items.size() == 3)
        CHECK(q->sections[0].items[1].selected && q->sections[0].items[2].index == 2);
    if (q && !q->sections.empty() && !q->sections[0].items.empty())
        CHECK(q->sections[0].items[0].img == "https://lh3.googleusercontent.com/a=w120-h120-l90");

    // "Reintentar": vuelve a pedir la página aunque esté reciente
    const uint64_t before = c.Get("charts")->at;
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    c.Reload("charts");
    CHECK(c.Get("charts")->loading);
    CHECK(pump(15000, [&] { const ytm::Page* p = c.Get("charts"); return p && !p->loading; }));
    CHECK(c.Get("charts")->at > before && c.Get("charts")->sections.size() == 1);

    close(toChild[1]);  // al cortar la tubería, el navegador debe cerrarse solo
    int status = 0;
    bool closed = false;
    for (int i = 0; i < 200 && !closed; ++i) {
        closed = waitpid(pid, &status, WNOHANG) == pid;
        char buf[4096];
        pollfd p{fromChild[0], POLLIN, 0};
        if (poll(&p, 1, 0) > 0 && read(fromChild[0], buf, sizeof(buf)) < 0) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(closed);
    if (!closed) kill(pid, SIGKILL);
    printf("%d comprobaciones bien, %d fallos\n", passed, failures);
    return failures ? 1 : 0;
}
