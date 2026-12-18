// Partes de la personalización que no dependen de Windows.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "custom.h"

namespace custom {

std::vector<short> ToStereo48k(const std::vector<short>& in, int channels, int rate, double maxSeconds) {
    std::vector<short> out;
    if (channels <= 0 || rate <= 0 || in.empty()) return out;
    size_t framesIn = in.size() / static_cast<size_t>(channels);
    if (framesIn == 0) return out;
    const double outRate = 48000.0;
    double ratio = rate / outRate;  // cuántas muestras de entrada avanza cada muestra de salida
    size_t framesOut = static_cast<size_t>(framesIn / ratio);
    size_t maxFrames = static_cast<size_t>(maxSeconds * outRate);
    if (framesOut > maxFrames) framesOut = maxFrames;
    out.resize(framesOut * 2);
    for (size_t i = 0; i < framesOut; ++i) {
        double pos = i * ratio;
        size_t i0 = static_cast<size_t>(pos);
        if (i0 >= framesIn) i0 = framesIn - 1;
        size_t i1 = i0 + 1 < framesIn ? i0 + 1 : i0;
        double frac = pos - static_cast<double>(i0);
        for (int c = 0; c < 2; ++c) {
            int src = c < channels ? c : channels - 1;  // mono: el mismo canal a los dos lados
            double a = in[i0 * channels + src], b = in[i1 * channels + src];
            double v = a + (b - a) * frac;
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            out[i * 2 + c] = static_cast<short>(std::lround(v));
        }
    }
    // Entrada y salida suaves (2 ms) para que no haga "clic".
    size_t fade = std::min<size_t>(96, framesOut / 2);
    for (size_t i = 0; i < fade; ++i) {
        double g = static_cast<double>(i) / fade;
        for (int c = 0; c < 2; ++c) {
            out[i * 2 + c] = static_cast<short>(out[i * 2 + c] * g);
            size_t j = framesOut - 1 - i;
            out[j * 2 + c] = static_cast<short>(out[j * 2 + c] * g);
        }
    }
    return out;
}

static uint32_t Le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24); }
static uint16_t Le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

bool ParseWav(const std::vector<uint8_t>& f, std::vector<short>& samples, int& channels, int& rate,
              std::string& why) {
    samples.clear();
    if (f.size() < 12 || std::memcmp(f.data(), "RIFF", 4) != 0 || std::memcmp(f.data() + 8, "WAVE", 4) != 0) {
        why = "no es un WAV";
        return false;
    }
    int format = 0, bits = 0;
    channels = rate = 0;
    const uint8_t* data = nullptr;
    size_t dataLen = 0;
    size_t pos = 12;
    while (pos + 8 <= f.size()) {
        uint32_t len = Le32(f.data() + pos + 4);
        const uint8_t* body = f.data() + pos + 8;
        size_t avail = f.size() - (pos + 8);
        if (std::memcmp(f.data() + pos, "fmt ", 4) == 0 && len >= 16 && avail >= 16) {
            format = Le16(body);
            channels = Le16(body + 2);
            rate = static_cast<int>(Le32(body + 4));
            bits = Le16(body + 14);
            if (format == 0xFFFE && len >= 26 && avail >= 26) format = Le16(body + 24);  // WAVE_FORMAT_EXTENSIBLE
        } else if (std::memcmp(f.data() + pos, "data", 4) == 0) {
            data = body;
            dataLen = len < avail ? len : avail;
            break;
        }
        pos += 8 + len + (len & 1);
    }
    if (!data || channels <= 0 || rate <= 0) {
        why = "WAV incompleto";
        return false;
    }
    if (format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) {
        size_t step = bits / 8;
        size_t n = dataLen / step;
        samples.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const uint8_t* p = data + i * step;
            int v;
            if (bits == 8) v = (static_cast<int>(p[0]) - 128) << 8;
            else if (bits == 16) v = static_cast<int16_t>(Le16(p));
            else if (bits == 24) v = static_cast<int32_t>((p[0] << 8) | (p[1] << 16) | (static_cast<uint32_t>(p[2]) << 24)) >> 16;
            else v = static_cast<int32_t>(Le32(p)) >> 16;
            samples[i] = static_cast<short>(v);
        }
        return true;
    }
    if (format == 3 && bits == 32) {
        size_t n = dataLen / 4;
        samples.resize(n);
        for (size_t i = 0; i < n; ++i) {
            uint32_t u = Le32(data + i * 4);
            float v;
            std::memcpy(&v, &u, 4);
            if (!(v == v)) v = 0;  // NaN
            if (v > 1) v = 1;
            if (v < -1) v = -1;
            samples[i] = static_cast<short>(std::lround(v * 32767.0f));
        }
        return true;
    }
    why = "formato de WAV no soportado";
    return false;
}

}  // namespace custom
