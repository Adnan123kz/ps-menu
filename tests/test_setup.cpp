// g++ -std=c++17 -Wall -Wextra tests/test_setup.cpp -o /tmp/t && /tmp/t
// Preparar el PC: la tabla fija, los códigos y las direcciones que se admiten.
#include <cstdio>
#include <cstring>
#include "../src/setup_core.h"

static int g_checks = 0, g_fails = 0;
static void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        printf("MAL: %s\n", what);
    }
}

int main() {
    using namespace setupc;
    Check(sizeof(kPieces) / sizeof(kPieces[0]) == 3, "tres piezas");
    for (const Piece& p : kPieces) {
        Check(IsHttps(p.url), "https");
        Check(std::wcsncmp(p.url, L"https://github.com/", 19) == 0, "de github");
        Check(std::strlen(p.sha256) == 64, "64 letras");
        Check(std::strspn(p.sha256, "0123456789ABCDEF") == 64, "hexadecimal");
        Check(SameHash(p.sha256, p.sha256), "huella igual a si misma");
    }
    Check(Find(L"hidhide") && Find(L"vigem") && Find(L"musica") && !Find(L"otra"), "buscar");
    Check(Find(L"hidhide")->admin && Find(L"vigem")->admin && !Find(L"musica")->admin, "permisos");
    Check(!IsHttps(L"http://github.com/x") && !IsHttps(L"ftp://x") && !IsHttps(L"") && !IsHttps(L"https://"),
          "sin https no (tampoco una redireccion a http)");
    const std::string h = kPieces[0].sha256;
    std::string low = h;
    for (char& c : low) c = static_cast<char>(c >= 'A' && c <= 'F' ? c + 32 : c);
    std::string other = h;
    other[10] = other[10] == '0' ? '1' : '0';
    Check(SameHash(h, low), "minusculas valen");
    Check(!SameHash(h, other) && !SameHash("", "") && !SameHash(h, h.substr(0, 63)), "distinta");

    Check(WithService(kInstallerFailed, true) == kReboot, "error con el servicio puesto = reiniciar");
    Check(WithService(kInstallerFailed, false) == kInstallerFailed, "error sin servicio = fallo");
    Check(WithService(kInstalled, true) == kInstalled && WithService(kNoRights, true) == kNoRights &&
              WithService(kBadHash, true) == kBadHash, "lo demas no cambia");
    Check(FromInstaller(L"vigem", 0) == kInstalled, "0");
    Check(FromInstaller(L"hidhide", 0) == kReboot, "hidhide pide reiniciar");
    Check(FromInstaller(L"vigem", 3010) == kReboot && FromInstaller(L"musica", 1641) == kReboot, "3010 y 1641");
    Check(FromInstaller(L"vigem", 7) == kInstallerFailed && FromInstaller(L"hidhide", 1603) == kInstallerFailed,
          "otro codigo");
    Check(Combine(kReboot, kAlready) == kReboot, "reinicio");
    Check(Combine(kAlready, kAlready) == kAlready, "ya estaban");
    Check(Combine(kInstalled, kAlready) == kInstalled, "uno nuevo");
    Check(Combine(kReboot, kNoDownload) == kNoDownload && Combine(kBadHash, kReboot) == kBadHash, "manda el fallo");
    Check(Failed(kNoDownload) && Failed(kUnsupported) && !Failed(kReboot) && !Failed(kAlready), "que es fallo");

    Check(Request(L"--preparar drivers") == L"drivers", "pedido");
    Check(Request(L"--preparar  musica --otra") == L"musica", "pedido con mas cosas");
    Check(Request(L"--inicio").empty() && Request(nullptr).empty() && Request(L"").empty(), "sin pedido");
    Check(Request(L"--preparar") == L"?", "sin nombre");
    printf("%d comprobaciones, %d fallos\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
