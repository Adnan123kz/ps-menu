#include <cstdio>
#include <cmath>
#include <vector>
#include "../src/sounds.h"
namespace snd { namespace synth { std::vector<short> Make(Sound s); } }
int main() {
    const char* names[] = {"mover","elegir","abrir","cerrar","interruptor","tope","lado","seccion","error","mensaje","menu","mover_lado"};
    static_assert(sizeof(names) / sizeof(names[0]) == snd::kCount, "falta un nombre");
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
        char fn[64]; snprintf(fn, 64, "/tmp/snd_%s.wav", names[i]);
        FILE* f = fopen(fn, "wb");
        int dataBytes = v.size()*2, rate = 48000, br = rate*2; short ch=1, ba=2, bits=16, fmt=1; int sz=36+dataBytes, sub=16;
        fwrite("RIFF",1,4,f); fwrite(&sz,4,1,f); fwrite("WAVEfmt ",1,8,f); fwrite(&sub,4,1,f); fwrite(&fmt,2,1,f); fwrite(&ch,2,1,f);
        fwrite(&rate,4,1,f); fwrite(&br,4,1,f); fwrite(&ba,2,1,f); fwrite(&bits,2,1,f); fwrite("data",1,4,f); fwrite(&dataBytes,4,1,f);
        fwrite(v.data(),2,v.size(),f); fclose(f);
    }
    // Un sonido que vuelve a empezar: corta el anterior con un fundido de 5 ms, sin amontonarse.
    {
        std::vector<short> old(4800, 10000), fresh(1000, -2000);
        auto m = snd::Restart(old, 100, fresh);
        const bool ok = m.size() == fresh.size() && m[0] > 7000 && m[snd::kFadeFrames * 2] == -2000 && m.back() == -2000 &&
                        snd::Restart(old, old.size() / 2, fresh) == fresh &&
                        snd::Restart(std::vector<short>(300, 32767), 0, std::vector<short>(10, 32767)).size() >= snd::kFadeFrames;
        printf("reinicio con fundido: %s\n", ok ? "bien" : "MAL");
        if (!ok) bad++;
    }
    // Qué suena en cada aviso
    {
        using namespace snd;
        const auto bit = [](Sound s) { return 1u << s; };
        bool ok = true;
        for (int i = 0; i < kCount; ++i) ok &= Resolve(Sound(i), 0) == kSynth;  // sin nada tuyo: los de PS Menu
        // Los cinco archivos del usuario: ningún aviso vuelve a los de PS Menu.
        // "mover_lado" (SwapFile) solo gana al pasar de menú, nunca al ir a los lados.
        const unsigned five = bit(Move) | bit(SwapFile) | bit(Section) | bit(Error) | bit(Message);
        const int want[kCount] = {Move, Move, Section, Section, Move, Error, Move, Section, Error, Message,
                                  SwapFile, SwapFile};
        for (int i = 0; i < kCount; ++i) ok &= Resolve(Sound(i), five) == want[i];
        ok &= Resolve(SideMove, bit(SwapFile)) == kSilent && Resolve(Menu, bit(Menu) | bit(SwapFile)) == Menu &&
              Resolve(Menu, bit(Section)) == Section && Resolve(SideMove, bit(SideMove) | bit(Move)) == SideMove;
        // Sin nada tuyo, los generados se agrupan igual.
        ok &= synth::Make(SideMove) == synth::Make(Move) && synth::Make(Select) == synth::Make(Move) &&
              synth::Make(Toggle) == synth::Make(Move) && synth::Make(Open) == synth::Make(Section) &&
              synth::Make(Close) == synth::Make(Section) && synth::Make(Bump) == synth::Make(Error) &&
              synth::Make(Menu) != synth::Make(Move) && synth::Make(Menu) != synth::Make(Section);
        // Con cualquier mezcla de archivos: nunca los de PS Menu, y el propio manda.
        for (unsigned have = 1; have < (1u << kCount); ++have)
            for (int i = 0; i < kCount; ++i) {
                const int r = Resolve(Sound(i), have);
                ok &= r != kSynth && (r == kSilent || (have & (1u << r))) && (!(have & (1u << i)) || r == i);
            }
        ok &= Resolve(Open, bit(Move)) == kSilent && Resolve(Message, bit(Move)) == kSilent;
        printf("sustitutos: %s\n", ok ? "bien" : "MAL");
        if (!ok) bad++;
        PressGate g;
        bool gate = g.Allow(Move) && g.Allow(Move);  // fuera de una pulsación no se filtra
        g.Begin();
        gate &= g.Allow(Select);
        g.Begin();  // pantalla que se abre desde la misma pulsación
        gate &= !g.Allow(Open) && !g.Allow(Menu) && !g.Allow(Close) && g.Allow(Error);
        g.End();
        gate &= !g.Allow(Section);
        g.End();
        g.Begin();
        gate &= g.Allow(Close);
        g.End();
        printf("una pulsacion, un sonido: %s\n", gate ? "bien" : "MAL");
        if (!gate) bad++;
    }
    printf(bad ? "FALLO: %d sonidos raros\n" : "OK: sonidos correctos\n", bad);
    return bad;
}
