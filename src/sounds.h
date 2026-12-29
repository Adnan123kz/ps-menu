// Sonidos del menú: los tuyos; si no has puesto ninguno, unos generados por código
// (no son los de Sony). Se tocan con
// XAudio2 para que suenen al instante. El motor de audio solo está encendido
// mientras el menú se usa, para no tener un sonido "abierto" todo el rato.
#pragma once
#include <string>
#include <vector>

namespace snd {

// SideMove: a los lados dentro de lo mismo. Menu: pasar de un menú a otro.
// SwapFile no se toca nunca por sí mismo: es el archivo "mover_lado", que vale para Menu.
enum Sound { Move = 0, Select, Open, Close, Toggle, Bump, SideMove, Section, Error, Message, Menu, SwapFile, kCount };

void SetLogger(void (*log)(const std::wstring&));
void Init();                 // genera los sonidos (no abre el audio todavía)
void SetVolume(float v);     // 0 = sin sonidos, 1 = máximo
float Volume();
void Play(Sound s);
// Lo que pasa entre Begin y End es una sola pulsación: suena como mucho una cosa
// (la primera; un error la sustituye).
void BeginPress();
void EndPress();
struct Press {
    Press() { BeginPress(); }
    ~Press() { EndPress(); }
    Press(const Press&) = delete;
};
void Wake();                 // enciende el motor (al abrir el menú)
void Sleep();                // lo apaga (un rato después de cerrar el menú)
void DeviceChanged();        // la salida de audio de Windows ha cambiado
void Shutdown();

// Sonidos propios: busca archivos llamados abrir, cerrar, mover... primero en
// "folder" y, si no están, en "second". Solo vuelve a leer los que han cambiado.
// Devuelve un resumen para el registro.
std::wstring ReloadCustom(const std::wstring& folder, const std::wstring& second = std::wstring());
int DurationMs(Sound s);
const wchar_t* FileName(Sound s);  // "abrir", "cerrar"...

// Qué se toca para un aviso. "have" tiene un bit por cada sonido tuyo que existe.
// Devuelve: su propio sonido o el que lo sustituye; kSilent = nada; kSynth = el de
// PS Menu (solo cuando no tienes ninguno).
constexpr int kSilent = -1, kSynth = -2;
int Resolve(Sound event, unsigned have);
// "¿Suena o se calla?" de una pulsación (lo usan BeginPress y EndPress).
struct PressGate {
    int depth = 0;
    bool used = false;
    void Begin() {
        if (depth++ == 0) used = false;
    }
    void End() {
        if (depth > 0) --depth;
    }
    bool Allow(Sound s) {
        if (!depth) return true;
        if (used && s != Error) return false;
        used = true;
        return true;
    }
};

// Para las pruebas en Linux: las muestras generadas (16 bits, 48 kHz, mono).
const std::vector<short>& Samples(Sound s);
int SampleRate();

// Al repetir un sonido que aún suena: la cola del anterior (5 ms bajando a cero)
// mezclada con el principio del nuevo. Muestras en estéreo; "from" es el fotograma
// por el que iba. Con "fresh" vacío solo queda la bajada (para cortarlo).
constexpr size_t kFadeFrames = 240;  // 5 ms a 48 kHz
std::vector<short> Restart(const std::vector<short>& old, size_t from, const std::vector<short>& fresh);

}  // namespace snd
