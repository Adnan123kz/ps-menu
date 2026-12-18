// Sonido de Windows: volumen general, volumen de cada app, salida y micrófono.
// Todas las funciones se llaman desde el hilo de la interfaz (COM ya iniciado).
#pragma once
#include <string>
#include <vector>

namespace audio {

struct Device {
    std::wstring id;
    std::wstring name;
    bool isDefault = false;
};

struct AppVolume {
    std::wstring key;   // nombre del .exe en minúsculas ("system" = sonidos del sistema)
    std::wstring name;  // nombre bonito ("Brave", "Discord"...)
    float volume = 1.0f;
    bool muted = false;
};

// Salida principal (altavoces/cascos)
bool GetMaster(float& volume, bool& muted);
void SetMasterVolume(float volume);
void ToggleMasterMute();

// Micrófono principal
bool GetMic(float& volume, bool& muted);
void SetMicVolume(float volume);
void ToggleMicMute();

// Dispositivos
std::vector<Device> ListOutputs();
std::vector<Device> ListInputs();
bool SetDefaultDevice(const std::wstring& id);  // vale para salidas y micrófonos

// Apps
std::vector<AppVolume> ListApps();
void SetAppVolume(const std::wstring& key, float volume);
void ToggleAppMute(const std::wstring& key);

// Nombre bonito de un programa a partir de su ruta (descripción del .exe).
std::wstring FriendlyExeName(const std::wstring& path);

}  // namespace audio
