// Capturas: envía los atajos de Windows (Xbox Game Bar) o de NVIDIA, lee (solo
// lee) los ajustes de Windows y comprueba en otro hilo que el archivo aparece.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <string>
#include <vector>

#include "capture_core.h"

namespace capture {

using LogFn = void (*)(const std::wstring&);
void SetLogger(LogFn log);

capc::Settings ReadSettings();

std::wstring CapturesFolder();  // donde guarda Windows
std::wstring VideosFolder();    // donde guarda NVIDIA (en subcarpetas)

// ¿El juego corre con más permisos que PS Menu? Entonces Windows ignora el atajo.
bool Elevated(HWND game);

// Envía el atajo y vigila el resultado, todo en otro hilo. El menú ya tiene que
// estar cerrado y el juego delante.
struct Request {
    capc::Tool tool = capc::Tool::Windows;
    capc::Action action = capc::Action::Shot;
    capc::Settings settings;
    bool elevated = false;
    int restoredMs = -1;  // cuánto tardó el juego en volver delante (para el registro)
};
void Run(const Request& r);
// El juego no volvió delante: no se envía nada.
void Abandon(const Request& r);

bool Pending();           // hay una comprobación en marcha
bool Recording();         // grabación de Windows comprobada (el archivo crece)
int RecordingSeconds();

struct Result {
    std::wstring text;
    bool ok = false;
};
bool Poll(Result& out);  // de uno en uno

void Stop();  // al salir

}  // namespace capture
