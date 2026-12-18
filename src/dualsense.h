// Mensajes ("reports") del mando DualSense: lectura completa y vibración.
// Sin dependencias de Windows, para poder probarlo en cualquier sistema.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ds {

constexpr uint16_t kSonyVendorId = 0x054C;
constexpr uint16_t kDualSenseId = 0x0CE6;
constexpr uint16_t kDualSenseEdgeId = 0x0DF2;

inline bool IsDualSense(uint16_t vendor, uint16_t product) {
    return vendor == kSonyVendorId &&
           (product == kDualSenseId || product == kDualSenseEdgeId);
}

enum class Link : int {
    Unknown = 0,
    Usb = 1,             // cable
    BluetoothFull = 2,   // Bluetooth, modo completo (report 0x31)
    BluetoothSimple = 3  // Bluetooth, modo simple (report 0x01 corto)
};

struct PadState {
    bool valid = false;
    Link link = Link::Unknown;
    // Palancas (0-255, 128 = centro; en el eje Y, 0 = arriba) y gatillos (0-255)
    uint8_t lx = 128, ly = 128, rx = 128, ry = 128;
    uint8_t l2 = 0, r2 = 0;
    bool ps = false;
    bool cross = false;
    bool circle = false;
    bool square = false;
    bool triangle = false;
    bool touchpad = false;
    bool mute = false;
    bool l1 = false, r1 = false, l2Button = false, r2Button = false;
    bool l3 = false, r3 = false;
    bool create = false, options = false;
    bool up = false;
    bool down = false;
    bool left = false;
    bool right = false;
    int hat = 8;            // cruceta tal cual: 0 = arriba ... 7 = arriba-izquierda, 8 = suelta
    int battery = -1;       // 0-100, o -1 si este tipo de mensaje no la trae
    bool charging = false;  // cargando
    bool full = false;      // carga completa
};

// bluetooth: true si el mando está conectado por Bluetooth.
inline PadState ParseReport(const uint8_t* d, size_t len, bool bluetooth) {
    PadState s;
    if (d == nullptr || len == 0) return s;

    int b0 = -1, b1 = 0, b2 = -1;
    int status = -1;  // batería (solo en los mensajes completos)
    const uint8_t* axes = nullptr;  // lx, ly, rx, ry
    int l2 = 0, r2 = 0;

    if (d[0] == 0x01 && !bluetooth && len >= 11) {
        s.link = Link::Usb;
        axes = d + 1;
        l2 = d[5];
        r2 = d[6];
        b0 = d[8];
        b1 = d[9];
        b2 = d[10];
        if (len >= 54) status = d[53];
    } else if (d[0] == 0x31 && len >= 12) {
        s.link = Link::BluetoothFull;
        axes = d + 2;
        l2 = d[6];
        r2 = d[7];
        b0 = d[9];
        b1 = d[10];
        b2 = d[11];
        if (len >= 55) status = d[54];
    } else if (d[0] == 0x01 && bluetooth && len >= 10) {
        s.link = Link::BluetoothSimple;
        axes = d + 1;
        b0 = d[5];
        b1 = d[6];
        b2 = d[7];
        l2 = d[8];
        r2 = d[9];
    } else {
        return s;
    }

    s.valid = true;
    s.lx = axes[0];
    s.ly = axes[1];
    s.rx = axes[2];
    s.ry = axes[3];
    s.l2 = static_cast<uint8_t>(l2);
    s.r2 = static_cast<uint8_t>(r2);

    s.square = (b0 & 0x10) != 0;
    s.cross = (b0 & 0x20) != 0;
    s.circle = (b0 & 0x40) != 0;
    s.triangle = (b0 & 0x80) != 0;
    // Cruceta: 0 = arriba, sentido horario de 45 en 45 grados; 8 = suelta.
    int hat = b0 & 0x0F;
    s.hat = hat <= 7 ? hat : 8;
    s.up = hat == 0 || hat == 1 || hat == 7;
    s.right = hat == 1 || hat == 2 || hat == 3;
    s.down = hat == 3 || hat == 4 || hat == 5;
    s.left = hat == 5 || hat == 6 || hat == 7;

    s.l1 = (b1 & 0x01) != 0;
    s.r1 = (b1 & 0x02) != 0;
    s.l2Button = (b1 & 0x04) != 0;
    s.r2Button = (b1 & 0x08) != 0;
    s.create = (b1 & 0x10) != 0;
    s.options = (b1 & 0x20) != 0;
    s.l3 = (b1 & 0x40) != 0;
    s.r3 = (b1 & 0x80) != 0;

    s.ps = (b2 & 0x01) != 0;
    s.touchpad = (b2 & 0x02) != 0;
    s.mute = (b2 & 0x04) != 0;

    // Batería: nivel 0-10 en los 4 bits bajos; estado de carga en los 4 altos
    // (0 = descargando, 1 = cargando, 2 = completa; otros valores = error).
    if (status >= 0) {
        int level = status & 0x0F;
        int state = (status >> 4) & 0x0F;
        if (state <= 2) {
            s.battery = level * 10 + 5;
            if (s.battery > 100) s.battery = 100;
            s.charging = (state == 1);
            s.full = (state == 2);
            if (s.full) s.battery = 100;
        }
    }
    return s;
}

// --------------------------------------------------------------------------
// Vibración
// --------------------------------------------------------------------------

// CRC-32 estándar (el mismo que zip/zlib).
inline uint32_t Crc32Update(uint32_t crc, const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return crc;
}

inline uint32_t Crc32(const uint8_t* data, size_t len) {
    return ~Crc32Update(0xFFFFFFFFu, data, len);
}

constexpr size_t kUsbOutputSize = 48;  // report 0x02 (47 bytes + identificador)
constexpr size_t kBtOutputSize = 78;   // report 0x31, con CRC al final

// Prepara un mensaje de vibración "compatible" (como los dos motores de un
// mando clásico). Solo toca la vibración: ni luces ni gatillos.
// out debe tener al menos kUsbOutputSize (cable) o kBtOutputSize (Bluetooth) bytes.
// Devuelve el número de bytes útiles.
inline size_t BuildRumbleReport(uint8_t* out, size_t cap, bool bluetooth, uint8_t seq,
                                uint8_t large, uint8_t small) {
    size_t need = bluetooth ? kBtOutputSize : kUsbOutputSize;
    if (out == nullptr || cap < need) return 0;
    std::memset(out, 0, cap);
    uint8_t* common;
    if (bluetooth) {
        out[0] = 0x31;
        out[1] = static_cast<uint8_t>((seq & 0x0F) << 4);
        out[2] = 0x10;  // etiqueta obligatoria
        common = out + 3;
    } else {
        out[0] = 0x02;
        common = out + 1;
    }
    common[0] = 0x01 | 0x02;  // vibración compatible + elegir hápticos
    common[1] = 0x00;
    common[2] = small;  // motor derecho (pequeño, rápido)
    common[3] = large;  // motor izquierdo (grande)

    if (bluetooth) {
        // CRC de: 0xA2 (cabecera de salida Bluetooth) + los primeros 74 bytes.
        uint8_t seed = 0xA2;
        uint32_t crc = Crc32Update(0xFFFFFFFFu, &seed, 1);
        crc = ~Crc32Update(crc, out, 74);
        out[74] = static_cast<uint8_t>(crc);
        out[75] = static_cast<uint8_t>(crc >> 8);
        out[76] = static_cast<uint8_t>(crc >> 16);
        out[77] = static_cast<uint8_t>(crc >> 24);
    }
    return need;
}

}  // namespace ds
