// Preparar el PC: las tres piezas que PS Menu sabe instalar y cómo se leen los
// resultados. Sin nada de Windows, para poder probarlo en Linux.
// Las direcciones y huellas son fijas: ni ajustes, ni argumentos, ni variables las cambian.
#pragma once
#include <cstring>
#include <cwchar>
#include <string>

namespace setupc {

// Códigos de salida de "PSMenu.exe --preparar".
enum Code {
    kInstalled = 0,
    kAlready = 1,
    kNoDownload = 2,
    kBadHash = 3,
    kInstallerFailed = 4,
    kNoRights = 5,
    kUnsupported = 6,
    kReboot = 10,
};

struct Piece {
    const wchar_t* id;
    const wchar_t* url;
    const char* sha256;      // en hexadecimal
    const wchar_t* args;     // instalación sin preguntas
    bool admin;              // necesita permisos de administrador
    const wchar_t* file;     // nombre con el que se guarda
    const wchar_t* service;  // clave del servicio que dice que ya está (o nullptr)
};

inline constexpr Piece kPieces[] = {
    {L"hidhide", L"https://github.com/nefarius/HidHide/releases/download/v1.5.230.0/HidHide_1.5.230_x64.exe",
     "F4BBBCB82E6258641B887C74BC81C4C5F66E4AA811808DFC304347687B7605F6", L"/exenoui /qn /norestart", true,
     L"HidHide.exe", L"HidHide"},
    {L"vigem", L"https://github.com/nefarius/ViGEmBus/releases/download/v1.22.0/ViGEmBus_1.22.0_x64_x86_arm64.exe",
     "89220A7865076B342892F98865F3499FB7C4CFD673159E89D352C360FD014C6A", L"/exenoui /qn /norestart", true,
     L"ViGEmBus.exe", L"ViGEmBus"},
    {L"musica", L"https://github.com/pear-devs/pear-desktop/releases/download/v3.12.0/YouTube-Music-Web-Setup-3.12.0.exe",
     "B8EDD18BEC9791AA9068C6A2BAA74346437FA1EB7587393325A6473C00442C71", L"/S", false, L"Pear.exe", nullptr},
};

inline const Piece* Find(const std::wstring& id) {
    for (const Piece& p : kPieces)
        if (id == p.id) return &p;
    return nullptr;
}

// Solo se baja por https (también tras las redirecciones).
inline bool IsHttps(const std::wstring& url) { return url.size() > 8 && url.compare(0, 8, L"https://") == 0; }

inline bool SameHash(const std::string& a, const std::string& b) {
    if (a.size() != 64 || b.size() != 64) return false;
    auto up = [](char c) { return c >= 'a' && c <= 'f' ? static_cast<char>(c - 'a' + 'A') : c; };
    for (size_t i = 0; i < 64; ++i)
        if (up(a[i]) != up(b[i])) return false;
    return true;
}

// Lo que devuelve el instalador -> nuestro código.
inline int FromInstaller(const std::wstring& id, unsigned long exit) {
    if (exit == 3010 || exit == 1641) return kReboot;
    if (exit != 0) return kInstallerFailed;
    return id == L"hidhide" ? kReboot : kInstalled;  // HidHide recién puesto pide reiniciar
}

// Algunos instaladores de drivers dan error aunque lo han dejado puesto: si el servicio
// ya está, no ha fallado; falta reiniciar.
inline int WithService(int code, bool serviceExists) {
    return code == kInstallerFailed && serviceExists ? kReboot : code;
}

inline bool Failed(int code) { return code >= kNoDownload && code <= kUnsupported; }

// Resultado de instalar dos cosas: manda el fallo; si no, reiniciar; si no, algo nuevo.
inline int Combine(int a, int b) {
    if (Failed(a)) return a;
    if (Failed(b)) return b;
    if (a == kReboot || b == kReboot) return kReboot;
    if (a == kInstalled || b == kInstalled) return kInstalled;
    return kAlready;
}

// "--preparar X" en la línea de órdenes; "" si no se pidió.
inline std::wstring Request(const wchar_t* commandLine) {
    const wchar_t* at = commandLine ? std::wcsstr(commandLine, L"--preparar") : nullptr;
    if (!at) return L"";
    at += 10;
    while (*at == L' ') ++at;
    std::wstring what;
    while (*at && *at != L' ') what += *at++;
    return what.empty() ? L"?" : what;
}

}  // namespace setupc
