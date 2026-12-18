// Pruebas de la lectura de WAV y el cambio a estéreo 48 kHz.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "../src/custom.h"

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { printf("FALLO linea %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

static void Put16(std::vector<uint8_t>& v, int x) { v.push_back(x & 255); v.push_back((x >> 8) & 255); }
static void Put32(std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back((x >> (8 * i)) & 255); }

static std::vector<uint8_t> MakeWav(int format, int ch, int rate, int bits, const std::vector<uint8_t>& data, bool extraChunk) {
    std::vector<uint8_t> v;
    v.insert(v.end(), {'R','I','F','F'}); Put32(v, 0);
    v.insert(v.end(), {'W','A','V','E'});
    if (extraChunk) { v.insert(v.end(), {'L','I','S','T'}); Put32(v, 3); v.insert(v.end(), {1,2,3,0}); }  // impar + relleno
    v.insert(v.end(), {'f','m','t',' '}); Put32(v, 16);
    Put16(v, format); Put16(v, ch); Put32(v, rate); Put32(v, rate * ch * bits / 8); Put16(v, ch * bits / 8); Put16(v, bits);
    v.insert(v.end(), {'d','a','t','a'}); Put32(v, data.size());
    v.insert(v.end(), data.begin(), data.end());
    return v;
}

int main() {
    // WAV 16 bits mono 24 kHz con un trozo extra antes de "fmt "
    std::vector<uint8_t> d;
    for (int i = 0; i < 2400; ++i) Put16(d, (int)(10000 * std::sin(i * 0.1)));
    std::vector<short> s; int ch = 0, rate = 0; std::string why;
    CHECK(custom::ParseWav(MakeWav(1, 1, 24000, 16, d, true), s, ch, rate, why));
    CHECK(ch == 1 && rate == 24000 && s.size() == 2400);
    CHECK(std::abs(s[10] - (int)(10000 * std::sin(1.0))) <= 1);

    // A estéreo 48 kHz: el doble de muestras por canal, mismo valor a izquierda y derecha
    auto out = custom::ToStereo48k(s, ch, rate, 10.0);
    CHECK(out.size() == 4800 * 2);
    CHECK(out[200 * 2] == out[200 * 2 + 1]);
    CHECK(std::abs(out[200 * 2] - s[100]) <= 2);          // mismo instante
    CHECK(std::abs(out[201 * 2] - (s[100] + s[101]) / 2) <= 2);  // punto intermedio
    CHECK(out[0] == 0 && out[1] == 0);                    // empieza suave

    // Estéreo 44,1 kHz: los canales no se mezclan
    std::vector<short> st;
    for (int i = 0; i < 4410; ++i) { st.push_back(1000); st.push_back(-1000); }
    auto o2 = custom::ToStereo48k(st, 2, 44100, 10.0);
    CHECK(o2.size() == 4800 * 2);
    CHECK(o2[2000 * 2] == 1000 && o2[2000 * 2 + 1] == -1000);

    // Corte a los 10 segundos
    std::vector<short> longv(48000 * 12, 5);
    CHECK(custom::ToStereo48k(longv, 1, 48000, 10.0).size() == 48000 * 10 * 2);

    // 8, 24 bits y float
    std::vector<uint8_t> d8 = {128, 255, 0};
    CHECK(custom::ParseWav(MakeWav(1, 1, 8000, 8, d8, false), s, ch, rate, why));
    CHECK(s.size() == 3 && s[0] == 0 && s[1] == 127 * 256 && s[2] == -128 * 256);
    std::vector<uint8_t> d24 = {0x00, 0x00, 0x40, 0x00, 0x00, 0xC0};
    CHECK(custom::ParseWav(MakeWav(1, 1, 8000, 24, d24, false), s, ch, rate, why));
    CHECK(s.size() == 2 && s[0] == 0x4000 && s[1] == -0x4000);
    std::vector<uint8_t> df; float half = 0.5f, neg = -1.0f; uint32_t u;
    std::memcpy(&u, &half, 4); Put32(df, u); std::memcpy(&u, &neg, 4); Put32(df, u);
    CHECK(custom::ParseWav(MakeWav(3, 1, 8000, 32, df, false), s, ch, rate, why));
    CHECK(s.size() == 2 && std::abs(s[0] - 16384) <= 1 && s[1] == -32767);

    // Cosas que no son WAV
    std::vector<uint8_t> junk = {'I','D','3',4,0,0,0,0,0,0,0,0,0,0};
    CHECK(!custom::ParseWav(junk, s, ch, rate, why));
    CHECK(!custom::ParseWav(std::vector<uint8_t>(), s, ch, rate, why));
    CHECK(custom::ToStereo48k(std::vector<short>(), 2, 48000, 10).empty());

    printf(g_fail ? "FALLO: %d pruebas\n" : "OK: personalizacion correcta\n", g_fail);
    return g_fail;
}
