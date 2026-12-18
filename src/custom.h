// Personalización: sonidos e iconos propios que el usuario pone en una carpeta.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace custom {

// --- Sin Windows (se prueban en Linux) ---
// Convierte audio PCM de 16 bits (cualquier frecuencia y número de canales) a
// estéreo 48 kHz. Corta en maxSeconds.
std::vector<short> ToStereo48k(const std::vector<short>& in, int channels, int rate, double maxSeconds);
// Lee un WAV sencillo (PCM 8/16/24/32 bits o float de 32 bits). Devuelve false si no sabe leerlo.
bool ParseWav(const std::vector<uint8_t>& file, std::vector<short>& samples, int& channels, int& rate,
              std::string& why);

// --- Windows ---
std::wstring Folder();        // ...\AppData\Local\PSMenu\Personalizar
std::wstring SoundsFolder();  // ...\Personalizar\Sonidos
std::wstring IconsFolder();   // ...\Personalizar\Iconos
void EnsureFolders();         // crea las carpetas y el LEEME.txt
// Lee cualquier audio que entienda Windows (wav, mp3, m4a, wma, flac...) y lo deja
// en estéreo 48 kHz. Si Windows no tiene Media Foundation, solo entiende WAV.
bool DecodeAudio(const std::wstring& path, std::vector<short>& out, std::wstring& why);

}  // namespace custom
