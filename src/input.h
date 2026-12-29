// Lectura del mando para PS Menu: DualSense directo (cable o Bluetooth)
// y mando Xbox virtual (DS4Windows, DSX...). Todo junto en una máscara de botones.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "dualsense.h"

namespace input {

enum Button : uint32_t {
    PS = 1u << 0,
    Cross = 1u << 1,
    Circle = 1u << 2,
    Square = 1u << 3,
    Triangle = 1u << 4,
    Up = 1u << 5,
    Down = 1u << 6,
    Left = 1u << 7,
    Right = 1u << 8,
    Touchpad = 1u << 9,
    L1 = 1u << 10,
    R1 = 1u << 11,
};

// Para el registro de diagnóstico (puede llamarse desde otros hilos).
void SetLogger(void (*log)(const std::wstring&));

// Se llama en el hilo del mando con cada mensaje completo (para el mando virtual).
void SetPadListener(void (*listener)(const ds::PadState&));

void Init();      // una vez al empezar
void Refresh();
// Cierra y vuelve a abrir los mandos (al despertar el PC).
void Reopen();   // buscar mandos nuevos / quitar los desconectados (cada ~1,5 s)
uint32_t Poll();  // botones pulsados ahora mismo (todos los mandos juntos)
bool AnyConnected();
bool DualSenseConnected();  // uno de verdad, no el mando Xbox virtual
// Batería del DualSense (false si no se sabe: modo Bluetooth simple o sin mando).
bool Battery(int& percent, bool& charging, bool& full);
std::wstring StatusText();  // "Mando por Bluetooth", "Sin mando"...
void Shutdown();

// Identificadores de dispositivo de los DualSense conectados (para HidHide).
std::vector<std::wstring> DualSenseInstanceIds();

// Pide al mando por Bluetooth el modo completo (batería y vibración).
// Solo conviene con el bloqueo activo: algunos juegos antiguos solo entienden el modo simple.
void SetFullMode(bool on);

// Vibración del DualSense (0-255 cada motor).
void SetRumble(uint8_t large, uint8_t small);

// Ranura XInput que hay que ignorar (la del mando virtual de PS Menu); -1 = ninguna.
void IgnoreXInputSlot(int slot);

}  // namespace input
