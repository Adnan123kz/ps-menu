// Pruebas del motor de animación (mismo código que usa el menú). Sin Windows.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "../src/anim.h"

static int fails = 0, checks = 0;
#define CHECK(c) \
    do { ++checks; if (!(c)) { ++fails; printf("FALLO linea %d: %s\n", __LINE__, #c); } } while (0)

// Lo máximo que puede avanzar en un fotograma hacia su destino.
static bool Bounded(float before, float after, float target, float dt, float tau, float eps = 0.0016f) {
    return std::fabs(after - before) <= std::fabs(target - before) * anim::Factor(dt, tau) + eps;
}

// Abre o cierra el panel y da la vuelta al llegar a "at" (parte del recorrido).
static void Reverse(float at, bool closingFirst) {
    anim::Value v;
    v.Snap(closingFirst ? 1.0f : 0.0f);
    v.target = closingFirst ? 0.0f : 1.0f;
    const float tau = closingFirst ? anim::kPanelCloseTau : anim::kPanelOpenTau;
    while (std::fabs(v.v - (closingFirst ? 1.0f : 0.0f)) < at) v.Step(16, tau, 0.0015f);
    const float turn = v.v;
    v.target = closingFirst ? 1.0f : 0.0f;
    CHECK(v.v == turn);  // cambiar el destino no mueve nada
    const float back = closingFirst ? anim::kPanelOpenTau : anim::kPanelCloseTau;
    float prev = v.v;
    for (int i = 0; i < 100 && v.Moving(); ++i) {
        v.Step(16, back, 0.0015f);
        CHECK(Bounded(prev, v.v, v.target, 16, back));
        CHECK(closingFirst ? v.v >= prev : v.v <= prev);  // va hacia donde toca, sin pasarse
        CHECK(v.v >= 0 && v.v <= 1);
        prev = v.v;
    }
    CHECK(!v.Moving() && v.v == v.target);
}

int main() {
    // Ayudantes
    CHECK(anim::ClampDt(-5) == 0 && anim::ClampDt(500) == anim::kMaxDtMs && anim::ClampDt(16) == 16);
    CHECK(anim::Factor(0, 40) == 0 && anim::Factor(16, 0) == 1);

    // Reloj: primer fotograma normal, tirones acotados, reinicio tras parar
    anim::Clock c;
    CHECK(c.Tick(1000) == anim::kFirstDtMs);
    CHECK(std::fabs(c.Tick(1010) - 10) < 0.01f);
    CHECK(c.Tick(1510) == anim::kMaxDtMs);
    c.Reset();
    CHECK(c.Tick(99999) == anim::kFirstDtMs);

    // Dar la vuelta al 30 % y al 70 %, abriendo y cerrando
    for (float at : {0.3f, 0.7f}) {
        Reverse(at, false);
        Reverse(at, true);
    }

    // Cinco cambios en un segundo: acaba como diga el último
    {
        anim::Value v;
        float prev = 0;
        for (int frame = 0; frame < 160; ++frame) {
            if (frame < 60 && frame % 12 == 0) v.target = (frame / 12) % 2 == 0 ? 1.0f : 0.0f;
            const float tau = v.target > 0.5f ? anim::kPanelOpenTau : anim::kPanelCloseTau;
            v.Step(16.7f, tau, 0.0015f);
            CHECK(Bounded(prev, v.v, v.target, 16.7f, tau));
            prev = v.v;
        }
        CHECK(v.v == 1.0f);
    }

    // Cinco pulsaciones rápidas: el marco sigue sin reiniciarse ni quedarse atrás
    {
        anim::Value y;
        float prev = 0, prevStep = 0;
        for (int frame = 0; frame < 80; ++frame) {
            if (frame < 30 && frame % 6 == 0) y.target += 84;
            y.Step(16, anim::kMoveTau, 0.4f);
            CHECK(y.v >= prev);  // nunca retrocede
            CHECK(Bounded(prev, y.v, y.target, 16, anim::kMoveTau, 0.4f));
            if (frame > 0 && frame < 30) CHECK(y.v - prev > 0.5f || prevStep > 0);
            prevStep = y.v - prev;
            prev = y.v;
            if (frame == 36) CHECK(420 - y.v < 25);  // 100 ms después de la última casi está
        }
        CHECK(y.v == 420);
    }

    // Un tirón de 500 ms cuenta como 33 ms
    {
        anim::Value v{0, 100}, w{0, 100};
        v.Step(500, 40, 0.1f);
        w.Step(anim::kMaxDtMs, 40, 0.1f);
        CHECK(v.v == w.v && v.v < 60);
    }

    // 30, 60 y 144 fps dan lo mismo en el mismo tiempo
    {
        std::vector<float> at;
        for (float fps : {30.0f, 60.0f, 144.0f}) {
            anim::Value v{0, 1000};
            float t = 0;
            const float dt = 1000.0f / fps;
            while (t + dt <= 100.001f) {
                v.Step(dt, anim::kPanelOpenTau, 0.0001f);
                t += dt;
            }
            v.Step(100.0f - t, anim::kPanelOpenTau, 0.0001f);
            at.push_back(v.v);
        }
        const float lo = *std::min_element(at.begin(), at.end()), hi = *std::max_element(at.begin(), at.end());
        CHECK(hi - lo < 10);  // menos del 1 % (a 30 fps el dt se recorta de 33,3 a 33)
        printf("tras 100 ms: 30 fps %.1f, 60 fps %.1f, 144 fps %.1f (de 1000)\n", at[0], at[1], at[2]);
    }

    // El panel abre más despacio de lo que cierra
    {
        auto ms = [](float tau, float eps) {
            anim::Value v{0, 1};
            float t = 0;
            while (v.Moving()) v.Step(1, tau, eps), t += 1;
            return t;
        };
        const float open = ms(anim::kPanelOpenTau, 0.011f), close = ms(anim::kPanelCloseTau, 0.011f);
        printf("panel al 99 %%: abre %.0f ms, cierra %.0f ms\n", open, close);
        CHECK(open > 250 && open < 350 && close > 150 && close < 210);
    }

    // Parado no cuesta nada
    {
        anim::Value v{5, 5};
        CHECK(!v.Moving() && !v.Step(16, 40, 0.1f));
    }

    printf("%d comprobaciones, %d fallos\n", checks, fails);
    return fails ? 1 : 0;
}
