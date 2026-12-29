// Preparar el PC: descarga con comprobación de huella e instalación sin preguntas.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <string>

#include "setup_core.h"

namespace setup {

bool ServiceExists(const wchar_t* service);
bool DriversInstalled();  // HidHide y ViGEmBus

// "hidhide", "vigem", "musica" o "drivers". configuredPear = ruta de Pear puesta a mano.
// Devuelve un código de setupc. Cada paso queda en PSMenu-instalacion.txt.
int Run(const std::wstring& what, const std::wstring& configuredPear);

// Huella SHA-256 de un archivo abierto, en hexadecimal ("" si no se pudo).
std::string Sha256(HANDLE file);

}  // namespace setup
