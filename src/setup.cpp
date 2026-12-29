#include "setup.h"

#include <bcrypt.h>
#include <sddl.h>
#include <winhttp.h>

#include <cstdio>
#include <vector>

#include "system.h"
#include "ytm_win.h"

namespace setup {
namespace {

}  // namespace
bool ServiceExists(const wchar_t* service);
namespace {

using setupc::Piece;

constexpr ULONGLONG kMaxBytes = 60ull * 1024 * 1024;
constexpr ULONGLONG kMaxDownloadMs = 10 * 60 * 1000;
constexpr DWORD kMaxInstallMs = 10 * 60 * 1000;

void Note(const std::wstring& text) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t stamp[40];
    swprintf(stamp, 40, L"%04d-%02d-%02d %02d:%02d:%02d  ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    const std::wstring line = stamp + text + L"\r\n";
    const int n = WideCharToMultiByte(CP_UTF8, 0, line.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return;
    std::string utf8(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, line.c_str(), -1, &utf8[0], n, nullptr, nullptr);
    HANDLE f = CreateFileW((sys::DataDir() + L"\\PSMenu-instalacion.txt").c_str(), FILE_APPEND_DATA,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD w = 0;
    WriteFile(f, utf8.data(), static_cast<DWORD>(utf8.size()), &w, nullptr);
    CloseHandle(f);
}

bool Elevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION e = {};
    DWORD n = 0;
    const bool ok = GetTokenInformation(token, TokenElevation, &e, sizeof(e), &n) && e.TokenIsElevated;
    CloseHandle(token);
    return ok;
}

// HidHide solo existe para x64 y Windows 10 o más nuevo.
bool SupportsHidHide() {
    using VersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    auto version = reinterpret_cast<VersionFn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")));
    OSVERSIONINFOW v = {};
    v.dwOSVersionInfoSize = sizeof(v);
    if (version && version(&v) == 0 && v.dwMajorVersion < 10) return false;
    using Wow2Fn = BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*);
    auto wow2 = reinterpret_cast<Wow2Fn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2")));
    USHORT process = 0, native = 0;
    if (wow2 && wow2(GetCurrentProcess(), &process, &native) && native != IMAGE_FILE_MACHINE_AMD64) return false;
    return true;
}

// Carpeta nueva con nombre al azar. Con permisos de administrador, solo los
// administradores pueden escribir en ella (desde que se crea).
std::wstring NewFolder(bool everyoneReads) {
    unsigned char random[12];
    if (BCryptGenRandom(nullptr, random, sizeof(random), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return L"";
    wchar_t temp[MAX_PATH];
    const DWORD n = GetTempPathW(MAX_PATH, temp);
    if (!n || n >= MAX_PATH) return L"";
    std::wstring dir = temp;
    dir += L"PSMenu-";
    for (unsigned char b : random) {
        const wchar_t* hex = L"0123456789abcdef";
        dir += hex[b >> 4];
        dir += hex[b & 15];
    }
    SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, FALSE};
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (Elevated()) {
        const wchar_t* sddl = everyoneReads ? L"D:P(A;OICI;FA;;;BA)(A;OICI;FA;;;SY)(A;OICI;GRGX;;;BU)"
                                            : L"D:P(A;OICI;FA;;;BA)(A;OICI;FA;;;SY)";
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sd, nullptr)) return L"";
        sa.lpSecurityDescriptor = sd;
    }
    const bool ok = CreateDirectoryW(dir.c_str(), &sa) != FALSE;  // si ya existía, no vale
    if (sd) LocalFree(sd);
    return ok ? dir : std::wstring();
}

struct Http {
    HINTERNET h = nullptr;
    ~Http() {
        if (h) WinHttpCloseHandle(h);
    }
};

// Baja "url" a "path". Solo https; las redirecciones nunca pasan a http.
bool DownloadOnce(const std::wstring& url, const std::wstring& path, ULONGLONG& size, bool plainAllowed) {
    size = 0;
    if (!setupc::IsHttps(url) && !plainAllowed) return false;
    URL_COMPONENTS parts = {};
    parts.dwStructSize = sizeof(parts);
    wchar_t host[256] = L"", object[2048] = L"", extra[2048] = L"";
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    parts.lpszUrlPath = object;
    parts.dwUrlPathLength = 2048;
    parts.lpszExtraInfo = extra;
    parts.dwExtraInfoLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) return false;
    const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    Http session, connection, request;
    session.h = WinHttpOpen(L"PSMenu", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!session.h) return false;
    WinHttpSetTimeouts(session.h, 15000, 15000, 30000, 30000);
    connection.h = WinHttpConnect(session.h, host, parts.nPort, 0);
    if (!connection.h) return false;
    request.h = WinHttpOpenRequest(connection.h, L"GET", (std::wstring(object) + extra).c_str(), nullptr, nullptr,
                                   nullptr, secure ? WINHTTP_FLAG_SECURE : 0);
    if (!request.h) return false;
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
    if (!WinHttpSendRequest(request.h, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(request.h, nullptr))
        return false;
    DWORD status = 0, len = sizeof(status);
    if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &len,
                             nullptr) ||
        status != 200)
        return false;
    if (!plainAllowed) {  // por si acaso: la dirección final también tiene que ser https
        wchar_t last[4096] = L"";
        DWORD bytes = sizeof(last);
        // Si no se puede saber, se sigue: las redirecciones a http ya están prohibidas arriba
        // y la huella decide si el archivo es el bueno.
        if (WinHttpQueryOption(request.h, WINHTTP_OPTION_URL, last, &bytes) && !setupc::IsHttps(last)) return false;
    }
    DWORD expected = 0;
    len = sizeof(expected);
    if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &expected,
                             &len, nullptr))
        expected = 0;
    if (expected > kMaxBytes) return false;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    std::vector<char> buf(65536);
    const ULONGLONG start = GetTickCount64();
    bool ok = false;
    for (;;) {
        DWORD got = 0, written = 0;
        if (!WinHttpReadData(request.h, buf.data(), static_cast<DWORD>(buf.size()), &got)) break;
        if (!got) {
            ok = size > 0 && (!expected || size == expected);
            break;
        }
        size += got;
        if (size > kMaxBytes || GetTickCount64() - start > kMaxDownloadMs) break;
        if (!WriteFile(file, buf.data(), got, &written, nullptr) || written != got) break;
    }
    CloseHandle(file);
    return ok;
}

// Instaladores que no piden administrador: si somos administrador, se lanzan como tú
// (con el escritorio), para que se instalen en tu cuenta.
bool StartAsDesktopUser(const std::wstring& path, std::wstring command, PROCESS_INFORMATION& pi) {
    const HWND shell = GetShellWindow();
    DWORD pid = 0;
    if (!shell || !GetWindowThreadProcessId(shell, &pid)) return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    HANDLE token = nullptr, copy = nullptr;
    bool ok = OpenProcessToken(process, TOKEN_DUPLICATE, &token) &&
              DuplicateTokenEx(token, TOKEN_ALL_ACCESS, nullptr, SecurityImpersonation, TokenPrimary, &copy);
    if (ok) {
        STARTUPINFOW si = {};
        si.cb = sizeof(si);
        ok = CreateProcessWithTokenW(copy, LOGON_WITH_PROFILE, path.c_str(), &command[0], 0, nullptr, nullptr, &si,
                                     &pi) != FALSE;
    }
    if (copy) CloseHandle(copy);
    if (token) CloseHandle(token);
    CloseHandle(process);
    return ok;
}

int Execute(const Piece& piece, const std::wstring& path) {
    std::wstring command = L"\"" + path + L"\" " + piece.args;
    PROCESS_INFORMATION pi = {};
    bool started = false;
    if (!piece.admin && Elevated()) started = StartAsDesktopUser(path, command, pi);
    if (!started) {
        STARTUPINFOW si = {};
        si.cb = sizeof(si);
        std::wstring copy = command;
        if (!CreateProcessW(path.c_str(), &copy[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            const DWORD error = GetLastError();
            Note(std::wstring(piece.id) + L": no se pudo ejecutar, error " + std::to_wstring(error));
            return error == ERROR_ELEVATION_REQUIRED || error == ERROR_ACCESS_DENIED ? setupc::kNoRights
                                                                                    : setupc::kInstallerFailed;
        }
    }
    DWORD exit = 1;
    const bool done = WaitForSingleObject(pi.hProcess, kMaxInstallMs) == WAIT_OBJECT_0;
    if (done) GetExitCodeProcess(pi.hProcess, &exit);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (!done) {
        Note(std::wstring(piece.id) + L": el instalador no termino en 10 minutos");
        return setupc::kInstallerFailed;
    }
    Note(std::wstring(piece.id) + L": el instalador devolvio " + std::to_wstring(exit));
    const int code = setupc::FromInstaller(piece.id, exit);
    const int real = setupc::WithService(code, piece.service && ServiceExists(piece.service));
    if (real != code) Note(std::wstring(piece.id) + L": dio error pero ya esta puesto; hay que reiniciar");
    return real;
}

int Install(const Piece& piece, const std::wstring& configuredPear) {
    const std::wstring id = piece.id;
    // Si ya está, no se descarga ni se actualiza nada.
    if (piece.service ? ServiceExists(piece.service) : !ytmwin::FindPear(configuredPear).empty()) {
        Note(id + L": ya estaba instalado");
        return setupc::kAlready;
    }
    if (id == L"hidhide" && !SupportsHidHide()) {
        Note(id + L": este Windows no es compatible (hace falta x64 y Windows 10)");
        return setupc::kUnsupported;
    }
    if (piece.admin && !Elevated()) {
        Note(id + L": faltan permisos de administrador");
        return setupc::kNoRights;
    }
    std::wstring url = piece.url;
    std::string hash = piece.sha256;
    bool plain = false;
#ifdef PSMENU_TEST_SETUP  // solo en la compilación de pruebas
    {
        wchar_t v[1024];
        DWORD n = GetEnvironmentVariableW(L"PSMENU_TEST_URL", v, 1024);
        if (n && n < 1024) url = v, plain = true;
        n = GetEnvironmentVariableW(L"PSMENU_TEST_SHA", v, 1024);
        if (n && n < 1024) hash.assign(v, v + n);
    }
#endif
    const std::wstring dir = NewFolder(!piece.admin);
    if (dir.empty()) {
        Note(id + L": no se pudo crear la carpeta temporal");
        return setupc::kInstallerFailed;
    }
    const std::wstring path = dir + L"\\" + piece.file;
    int code = setupc::kNoDownload;
    ULONGLONG size = 0;
    bool got = false;
    for (int attempt = 1; attempt <= 3 && !got; ++attempt) {
        Note(id + L": descargando, intento " + std::to_wstring(attempt));
        got = DownloadOnce(url, path, size, plain);
        if (!got && attempt < 3) Sleep(2000);
    }
    if (got) {
        // Abierto sin permitir escritura desde antes de mirar la huella hasta que acabe.
        HANDLE lock = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        const std::string real = lock == INVALID_HANDLE_VALUE ? std::string() : Sha256(lock);
        const bool good = setupc::SameHash(real, hash);
        Note(id + L": " + std::to_wstring(size) + L" bytes, huella " + (good ? L"bien" : L"MAL"));
        code = good ? Execute(piece, path) : setupc::kBadHash;
        if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock);
    } else {
        Note(id + L": la descarga fallo");
    }
    for (int i = 0; i < 10 && !DeleteFileW(path.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND; ++i) Sleep(500);
    RemoveDirectoryW(dir.c_str());
    return code;
}

}  // namespace

bool ServiceExists(const wchar_t* service) {
    HKEY key = nullptr;
    const std::wstring path = std::wstring(L"SYSTEM\\CurrentControlSet\\Services\\") + service;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
        return false;
    RegCloseKey(key);
    return true;
}

bool DriversInstalled() { return ServiceExists(L"HidHide") && ServiceExists(L"ViGEmBus"); }

std::string Sha256(HANDLE file) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::string out;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
        BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        LARGE_INTEGER zero = {};
        SetFilePointerEx(file, zero, nullptr, FILE_BEGIN);
        std::vector<unsigned char> buf(65536);
        DWORD got = 0;
        bool ok = true;
        for (;;) {
            if (!ReadFile(file, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr)) {
                ok = false;
                break;
            }
            if (!got) break;
            if (BCryptHashData(hash, buf.data(), got, 0) != 0) {
                ok = false;
                break;
            }
        }
        unsigned char digest[32];
        if (ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0)
            for (unsigned char b : digest) {
                out += "0123456789ABCDEF"[b >> 4];
                out += "0123456789ABCDEF"[b & 15];
            }
    }
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    return out;
}

int Run(const std::wstring& what, const std::wstring& configuredPear) {
    Note(L"--- preparar " + what);
    int code = setupc::kInstallerFailed;
    if (what == L"drivers") {
        const int a = Install(*setupc::Find(L"hidhide"), configuredPear);
        const int b = Install(*setupc::Find(L"vigem"), configuredPear);
        code = setupc::Combine(a, b);
    } else if (const Piece* piece = setupc::Find(what)) {
        code = Install(*piece, configuredPear);
    }
    Note(what + L": codigo " + std::to_wstring(code));
    return code;
}

}  // namespace setup
