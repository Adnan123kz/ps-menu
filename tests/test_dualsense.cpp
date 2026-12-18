#include "../src/dualsense.h"
#include <cstdio>
#include <cstring>

static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FALLO linea %d: %s\n", __LINE__, #cond);      \
            ++failures;                                                 \
        }                                                               \
    } while (0)

int main() {
    using namespace ds;

    // Cable: report 0x01 de 64 bytes. Cruceta en reposo = 0x08.
    {
        uint8_t r[64] = {0};
        r[0] = 0x01;
        r[1] = r[2] = r[3] = r[4] = 0x80;
        r[8] = 0x08;
        auto s = ParseReport(r, sizeof r, false);
        CHECK(s.valid && s.link == Link::Usb && !s.ps && !s.cross);
        r[10] = 0x01;  // PS
        s = ParseReport(r, sizeof r, false);
        CHECK(s.valid && s.ps && !s.touchpad);
        r[8] = 0x28;   // cruz + cruceta en reposo
        r[10] = 0x02;  // touchpad
        s = ParseReport(r, sizeof r, false);
        CHECK(s.cross && !s.ps && s.touchpad && !s.circle);
    }

    // Bluetooth completo: report 0x31 de 78 bytes, todo desplazado 1 byte.
    {
        uint8_t r[78] = {0};
        r[0] = 0x31;
        r[9] = 0x08;
        auto s = ParseReport(r, sizeof r, true);
        CHECK(s.valid && s.link == Link::BluetoothFull && !s.ps);
        r[11] = 0x01;
        s = ParseReport(r, sizeof r, true);
        CHECK(s.ps);
        r[11] = 0x00;
        r[10] = 0x01;  // byte de L1, no es PS
        s = ParseReport(r, sizeof r, true);
        CHECK(!s.ps);
        r[9] = 0x48;   // círculo
        s = ParseReport(r, sizeof r, true);
        CHECK(s.circle && !s.cross);
    }

    // Bluetooth simple: report 0x01 corto; Windows lo rellena hasta 78 bytes.
    {
        uint8_t r[78] = {0};
        r[0] = 0x01;
        r[5] = 0x08;
        auto s = ParseReport(r, sizeof r, true);
        CHECK(s.valid && s.link == Link::BluetoothSimple && !s.ps);
        r[7] = 0x01 | 0xFC;  // PS + bits de contador arriba
        s = ParseReport(r, sizeof r, true);
        CHECK(s.ps);
        r[7] = 0xFC;  // solo contador
        s = ParseReport(r, sizeof r, true);
        CHECK(!s.ps);
        r[5] = 0x28;
        s = ParseReport(r, sizeof r, true);
        CHECK(s.cross);
    }

    // Cruceta y botones de la cara (Bluetooth completo).
    {
        uint8_t r[78] = {0};
        r[0] = 0x31;
        r[9] = 0x08;  // suelta
        auto s = ParseReport(r, sizeof r, true);
        CHECK(!s.up && !s.down && !s.left && !s.right);
        r[9] = 0x00;  // arriba
        s = ParseReport(r, sizeof r, true);
        CHECK(s.up && !s.down && !s.left && !s.right);
        r[9] = 0x04;  // abajo
        s = ParseReport(r, sizeof r, true);
        CHECK(s.down && !s.up);
        r[9] = 0x03;  // abajo-derecha
        s = ParseReport(r, sizeof r, true);
        CHECK(s.down && s.right && !s.up && !s.left);
        r[9] = 0x07;  // arriba-izquierda
        s = ParseReport(r, sizeof r, true);
        CHECK(s.up && s.left);
        r[9] = 0x98;  // triángulo + cuadrado, cruceta suelta
        s = ParseReport(r, sizeof r, true);
        CHECK(s.triangle && s.square && !s.cross && !s.circle && !s.up);
    }

    // Cruceta por cable y en Bluetooth simple.
    {
        uint8_t usb[64] = {0};
        usb[0] = 0x01;
        usb[8] = 0x04;
        CHECK(ParseReport(usb, sizeof usb, false).down);
        uint8_t simple[78] = {0};
        simple[0] = 0x01;
        simple[5] = 0x00;
        CHECK(ParseReport(simple, sizeof simple, true).up);
    }

    // Batería.
    {
        uint8_t bt[78] = {0};
        bt[0] = 0x31;
        bt[9] = 0x08;
        bt[54] = 0x07;  // nivel 7, descargando
        auto s = ParseReport(bt, sizeof bt, true);
        CHECK(s.battery == 75 && !s.charging && !s.full);
        bt[54] = 0x13;  // nivel 3, cargando
        s = ParseReport(bt, sizeof bt, true);
        CHECK(s.battery == 35 && s.charging);
        bt[54] = 0x2A;  // completa
        s = ParseReport(bt, sizeof bt, true);
        CHECK(s.battery == 100 && s.full && !s.charging);
        bt[54] = 0xF5;  // estado de error: sin dato
        s = ParseReport(bt, sizeof bt, true);
        CHECK(s.battery == -1);

        uint8_t usb[64] = {0};
        usb[0] = 0x01;
        usb[8] = 0x08;
        usb[53] = 0x10;  // nivel 0, cargando
        s = ParseReport(usb, sizeof usb, false);
        CHECK(s.battery == 5 && s.charging);

        uint8_t simple[78] = {0};
        simple[0] = 0x01;
        simple[5] = 0x08;
        simple[53] = 0x07;
        simple[54] = 0x07;
        s = ParseReport(simple, sizeof simple, true);
        CHECK(s.battery == -1);  // el modo simple no trae batería
    }

    // Palancas, gatillos y resto de botones en los tres formatos.
    {
        uint8_t usb[64] = {0};
        usb[0] = 0x01;
        usb[1] = 10; usb[2] = 20; usb[3] = 30; usb[4] = 40; usb[5] = 50; usb[6] = 60;
        usb[8] = 0x08;
        usb[9] = 0x01 | 0x08 | 0x10 | 0x80;  // L1, R2, Create, R3
        usb[10] = 0x04;                      // micro
        auto s = ParseReport(usb, sizeof usb, false);
        CHECK(s.lx == 10 && s.ly == 20 && s.rx == 30 && s.ry == 40 && s.l2 == 50 && s.r2 == 60);
        CHECK(s.l1 && !s.r1 && !s.l2Button && s.r2Button && s.create && !s.options && !s.l3 && s.r3);
        CHECK(s.mute && !s.ps && s.hat == 8);

        uint8_t bt[78] = {0};
        bt[0] = 0x31;
        bt[2] = 11; bt[3] = 22; bt[4] = 33; bt[5] = 44; bt[6] = 55; bt[7] = 66;
        bt[9] = 0x02;                 // derecha
        bt[10] = 0x02 | 0x20 | 0x40;  // R1, Options, L3
        s = ParseReport(bt, sizeof bt, true);
        CHECK(s.lx == 11 && s.ly == 22 && s.rx == 33 && s.ry == 44 && s.l2 == 55 && s.r2 == 66);
        CHECK(s.r1 && s.options && s.l3 && !s.l1 && s.hat == 2 && s.right);

        uint8_t simple[78] = {0};
        simple[0] = 0x01;
        simple[1] = 1; simple[2] = 2; simple[3] = 3; simple[4] = 4;
        simple[5] = 0x06;          // izquierda
        simple[6] = 0x04;          // L2 digital
        simple[7] = 0x01 | 0x80;   // PS + contador
        simple[8] = 200; simple[9] = 100;
        s = ParseReport(simple, sizeof simple, true);
        CHECK(s.lx == 1 && s.ly == 2 && s.rx == 3 && s.ry == 4 && s.l2 == 200 && s.r2 == 100);
        CHECK(s.l2Button && s.ps && s.left && s.hat == 6);
    }

    // CRC-32: valor de comprobación estándar de "123456789".
    {
        const char* t = "123456789";
        CHECK(Crc32(reinterpret_cast<const uint8_t*>(t), 9) == 0xCBF43926u);
    }

    // Mensajes de vibración.
    {
        uint8_t out[80];
        size_t n = BuildRumbleReport(out, sizeof out, false, 0, 200, 50);
        CHECK(n == 48 && out[0] == 0x02 && out[1] == 0x03 && out[3] == 50 && out[4] == 200);
        CHECK(out[2] == 0 && out[5] == 0 && out[40] == 0);

        n = BuildRumbleReport(out, sizeof out, true, 5, 255, 0);
        CHECK(n == 78 && out[0] == 0x31 && out[1] == 0x50 && out[2] == 0x10);
        CHECK(out[3] == 0x03 && out[5] == 0 && out[6] == 255);
        // El CRC guardado tiene que coincidir con el de 0xA2 + los 74 primeros bytes.
        uint8_t buf[75];
        buf[0] = 0xA2;
        memcpy(buf + 1, out, 74);
        uint32_t crc = Crc32(buf, 75);
        uint32_t stored = out[74] | (out[75] << 8) | (out[76] << 16) | (static_cast<uint32_t>(out[77]) << 24);
        CHECK(crc == stored);

        CHECK(BuildRumbleReport(out, 40, true, 0, 1, 1) == 0);  // no cabe
    }

    // Un report 0x31 se entiende aunque no sepamos que es Bluetooth.
    {
        uint8_t r[78] = {0};
        r[0] = 0x31;
        r[11] = 0x01;
        auto s = ParseReport(r, sizeof r, false);
        CHECK(s.valid && s.link == Link::BluetoothFull && s.ps);
    }

    // Mensajes que no son del mando: se ignoran.
    {
        uint8_t r[64] = {0};
        r[0] = 0x05;
        CHECK(!ParseReport(r, sizeof r, false).valid);
        CHECK(!ParseReport(nullptr, 0, false).valid);
        uint8_t shortR[4] = {0x31, 0, 0, 0};
        CHECK(!ParseReport(shortR, sizeof shortR, true).valid);
    }

    CHECK(IsDualSense(0x054C, 0x0CE6));
    CHECK(IsDualSense(0x054C, 0x0DF2));
    CHECK(!IsDualSense(0x054C, 0x09CC));
    CHECK(!IsDualSense(0x045E, 0x0CE6));

    if (failures == 0) std::printf("OK: todas las pruebas pasan\n");
    return failures == 0 ? 0 : 1;
}
