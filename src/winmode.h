// Poner un juego en ventana sin bordes, solo con funciones normales de ventanas: no se
// inyecta, engancha ni lee nada del juego. Las decisiones están en winmode_core.h.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <string>

#include "winmode_core.h"

namespace winmode {

using LogFn = void (*)(const std::wstring&);
void SetLogger(LogFn log);

// ¿Es una ventana que se puede tocar? Devuelve su exe en minúsculas, o "".
std::wstring GameExe(HWND window);
winc::Seen Inspect(HWND window);
bool MakeBorderless(HWND window);  // false = Windows no dejó
bool IsBorderless(HWND window);    // sin bordes y tapando su monitor
void Restore(HWND window);         // como estaba antes de MakeBorderless

// Juegos recordados (sección [Ventana] de ajustes.ini).
bool Remembered(const std::wstring& exe);
void Remember(const std::wstring& exe, bool on);

// Solo para las pruebas: decide quién dice que hay pantalla completa exclusiva.
void SetExclusiveProbe(bool (*probe)(HWND));

enum class Event { None, Done, Failed };

// Lleva la cuenta sin parar nunca el programa: se llama muchas veces por segundo.
class Controller {
   public:
    // "asked" = lo que se acaba de terminar lo pediste tú (merece un aviso).
    Event Tick(uint64_t now, bool automatic, bool menuVisible, bool& asked);
    Event Enable(HWND window, uint64_t now);  // interruptor encendido
    void Disable(HWND window);                // interruptor apagado: como estaba y se olvida
    bool Busy() const { return pending_.window != nullptr; }

   private:
    struct Pending {
        HWND window = nullptr;
        std::wstring exe;
        bool altEnter = false;  // esperando a que salga de la pantalla exclusiva
        bool asked = false, retried = false;
        uint64_t deadline = 0, out = 0;
    };
    Event Begin(HWND window, const std::wstring& exe, bool altEnter, bool asked, uint64_t now);
    Event Finish(bool ok, bool& asked);
    Event Fail();
    winc::Watcher watcher_;
    Pending pending_;
    uint64_t last_ = 0, looked_ = 0;
};

}  // namespace winmode
