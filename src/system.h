// Cosas del sistema: teclas, capturas, apps abiertas, energía, arranque y ajustes.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <string>
#include <vector>

namespace sys {

// --- Teclas multimedia (funcionan con YouTube Music, Spotify, el navegador...)
void MediaPlayPause();
void MediaNext();
void MediaPrevious();

// --- Ventanas abiertas
struct WindowInfo {
    HWND hwnd = nullptr;
    DWORD pid = 0;
    std::wstring exePath;
    std::wstring app;    // nombre bonito
    std::wstring title;  // título de la ventana
};
std::vector<WindowInfo> ListWindows();
WindowInfo Describe(HWND hwnd);
bool IsShellWindow(HWND hwnd);  // escritorio, barra de tareas, explorador...
bool SwitchTo(HWND hwnd);
void CloseApp(HWND hwnd);       // como pulsar la X de la ventana
bool CanForceClose(DWORD pid);  // false: es una pieza de Windows (Explorador, apps de la Tienda)
bool ForceClose(DWORD pid);     // matar el proceso

// --- Energía
bool Sleep();
bool Restart();
bool Shutdown();

// --- Instalado con el instalador (hay un instalado.ini junto al programa)
bool Installed();
// El idioma elegido en el instalador ("" si no está instalado).
std::wstring InstallerLanguage();
// La primera vez que se abre instalado: aplica lo elegido en el instalador sin pisar
// lo que ya tuvieras. No hace nada las demás veces.
void FirstInstalledRun();

// --- Arranque con Windows (instalado: el propio programa; suelto: una copia en
//     %LOCALAPPDATA%\PSMenu)
bool AutostartEnabled();
bool SetAutostart(bool on, std::wstring& error);

// --- Ajustes guardados (%LOCALAPPDATA%\PSMenu\ajustes.ini)
std::wstring DataDir();
// Pone al día los sonidos de la copia que arranca con Windows.
void SyncSounds();
int GetSetting(const wchar_t* key, int def);
std::wstring GetText(const wchar_t* key);  // texto puesto a mano en ajustes.ini
void SetSetting(const wchar_t* key, int value);
void SetText(const wchar_t* key, const std::wstring& value);

}  // namespace sys
