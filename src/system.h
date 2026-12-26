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

// --- Capturas
enum class CaptureTool { Nvidia = 0, Windows = 1 };
void Screenshot(CaptureTool tool);
void SaveReplay(CaptureTool tool);       // guardar los últimos segundos
void ToggleRecording(CaptureTool tool);  // empezar / parar grabación
void ToggleInstantReplay();              // solo NVIDIA: encender/apagar la repetición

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
bool ForceClose(DWORD pid);     // matar el proceso

// --- Energía
bool Sleep();
bool Restart();
bool Shutdown();

// --- Arranque con Windows (copia el programa a %LOCALAPPDATA%\PSMenu)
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
