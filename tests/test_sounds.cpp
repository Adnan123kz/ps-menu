#include <cstdio>
#include <cmath>
#include <vector>
#include "../src/sounds.h"
namespace snd { namespace synth { std::vector<short> Make(Sound s); } }
int main() {
    const char* names[] = {"move","select","back","open","close","toggle","bump","fly"};
    int bad = 0;
    for (int i = 0; i < snd::kCount; ++i) {
        auto v = snd::synth::Make((snd::Sound)i);
        int peak = 0; double rms = 0;
        for (short s : v) { peak = std::max(peak, std::abs((int)s)); rms += (double)s*s; }
        rms = std::sqrt(rms / v.size());
        int first = std::abs((int)v.front()), last = std::abs((int)v.back());
        printf("%-7s %5.0f ms  pico %5.1f%%  rms %4.1f%%  inicio %d fin %d\n", names[i], v.size()/48.0, peak/327.67, rms/327.67, first, last);
        if (peak > 32000 || peak < 3000 || last > 50 || v.size() > 48000) bad++;
        // WAV para escuchar/ver
        char fn[64]; snprintf(fn, 64, "build/snd_%s.wav", names[i]);
        FILE* f = fopen(fn, "wb");
        int dataBytes = v.size()*2, rate = 48000, br = rate*2; short ch=1, ba=2, bits=16, fmt=1; int sz=36+dataBytes, sub=16;
        fwrite("RIFF",1,4,f); fwrite(&sz,4,1,f); fwrite("WAVEfmt ",1,8,f); fwrite(&sub,4,1,f); fwrite(&fmt,2,1,f); fwrite(&ch,2,1,f);
        fwrite(&rate,4,1,f); fwrite(&br,4,1,f); fwrite(&ba,2,1,f); fwrite(&bits,2,1,f); fwrite("data",1,4,f); fwrite(&dataBytes,4,1,f);
        fwrite(v.data(),2,v.size(),f); fclose(f);
    }
    printf(bad ? "FALLO: %d sonidos raros\n" : "OK: sonidos correctos\n", bad);
    return bad;
}
