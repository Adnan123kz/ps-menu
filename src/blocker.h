// Bloqueo del mando: los juegos dejan de ver el DualSense real y ven un mando
// "copia" (Xbox o PS4) que PS Menu controla. Con el menú abierto, la copia se
// queda quieta, así el juego no recibe los botones del menú.
//
// Usa dos drivers gratuitos: HidHide (esconde el mando real) y ViGEmBus (crea
// el mando copia). Con HidHide 1.7 o más nuevo el mando se esconde "mientras PS Menu
// esté abierto" y vuelve solo pase lo que pase. Con versiones anteriores (la 1.5.230 es
// la que pone el instalador) se usa su lista permanente: se limpia al cerrar, si PS Menu
// falla, al volver a abrirlo, al entrar en Windows (RunOnce) y al desinstalar.
#pragma once
#include <string>

#include "dualsense.h"

namespace blocker {

enum class PadType { Xbox = 0, PS4 = 1 };

// Texto con qué drivers están instalados (para el registro y Ajustes).
std::wstring DriverReport();
bool DriversRespond();  // HidHide y ViGEmBus contestan

void SetLogger(void (*log)(const std::wstring&));

// Al arrancar: deshace lo que hubiera dejado una versión anterior que se cerrara mal.
void CleanupLeftovers();

// Activa el bloqueo. Si falla, message explica por qué (en español, corto).
bool Enable(PadType type, std::wstring& message);
void Disable();
// Solo para cuando el programa está fallando: devuelve el mando sin esperar a nadie.
void EmergencyRestore();
bool Enabled();

// Avisar cuando el menú se abre o se cierra.
void SetMenuOpen(bool open);

// Llamar tras buscar mandos: esconde también los que se acaban de conectar.
void Refresh();

// Recibe cada mensaje del mando real (se registra en input::SetPadListener).
void OnPadState(const ds::PadState& s);

std::wstring StatusText();  // "" si está apagado

}  // namespace blocker
