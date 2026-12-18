// Sonidos del menú: generados por código (no son los de Sony) y tocados con
// XAudio2 para que suenen al instante. El motor de audio solo está encendido
// mientras el menú se usa, para no tener un sonido "abierto" todo el rato.
#pragma once
#include <string>
#include <vector>

namespace snd {

enum Sound { Move = 0, Select, Back, Open, Close, Toggle, Bump, Fly, kCount };

void SetLogger(void (*log)(const std::wstring&));
void Init();                 // genera los sonidos (no abre el audio todavía)
void SetVolume(float v);     // 0 = sin sonidos, 1 = máximo
float Volume();
void Play(Sound s);
void Wake();                 // enciende el motor (al abrir el menú)
void Sleep();                // lo apaga (un rato después de cerrar el menú)
void DeviceChanged();        // la salida de audio de Windows ha cambiado
void Shutdown();

// Sonidos propios: busca en la carpeta archivos llamados abrir, cerrar, mover...
// Solo vuelve a leer los que han cambiado. Devuelve un resumen para el registro.
std::wstring ReloadCustom(const std::wstring& folder);
const wchar_t* FileName(Sound s);  // "abrir", "cerrar"...

// Para las pruebas en Linux: las muestras generadas (16 bits, 48 kHz, mono).
const std::vector<short>& Samples(Sound s);
int SampleRate();

}  // namespace snd
