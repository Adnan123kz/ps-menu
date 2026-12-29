// Juegos en ventana sin bordes: solo las decisiones (a quién, cuándo y cuántas veces).
// Sin nada de Windows, para poder probarlo en Linux.
#pragma once
#include <cstdint>
#include <cwchar>
#include <map>
#include <set>
#include <string>

namespace winc {

constexpr uint64_t kRememberedMs = 3000;  // juego recordado: tanto seguido delante
constexpr uint64_t kAutoMs = 5000;        // automático: tanto seguido en pantalla completa exclusiva
constexpr int kMaxApplies = 2;            // por ventana: si el juego la cambia, no se pelea

inline std::wstring Lower(std::wstring s) {
    for (auto& c : s)
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    return s;
}

// "C:\...\Juego.exe" -> "juego.exe"
inline std::wstring ExeName(const std::wstring& path) {
    const size_t cut = path.find_last_of(L"\\/");
    return Lower(cut == std::wstring::npos ? path : path.substr(cut + 1));
}

// Lo que no se toca nunca: Windows, PS Menu, la música, Discord, navegadores y lanzadores.
inline bool Excluded(const std::wstring& exe) {
    static const wchar_t* const names[] = {
        // Windows
        L"explorer.exe", L"dwm.exe", L"applicationframehost.exe", L"searchhost.exe", L"searchapp.exe",
        L"startmenuexperiencehost.exe", L"shellexperiencehost.exe", L"textinputhost.exe", L"lockapp.exe",
        L"logonui.exe", L"taskmgr.exe", L"systemsettings.exe", L"csrss.exe", L"winlogon.exe", L"sihost.exe",
        L"consent.exe", L"mstsc.exe", L"snippingtool.exe", L"screenclippinghost.exe", L"gamebar.exe",
        L"cmd.exe", L"powershell.exe", L"windowsterminal.exe", L"conhost.exe",
        // Nosotros, la música y Discord
        L"psmenu.exe", L"youtube music.exe", L"pear desktop.exe", L"pear-desktop.exe", L"youtube-music.exe",
        L"discord.exe", L"discordptb.exe", L"discordcanary.exe",
        // Navegadores
        L"chrome.exe", L"msedge.exe", L"msedgewebview2.exe", L"firefox.exe", L"opera.exe", L"brave.exe",
        L"vivaldi.exe", L"iexplore.exe",
        // Lanzadores
        L"steam.exe", L"steamwebhelper.exe", L"epicgameslauncher.exe", L"battle.net.exe", L"eadesktop.exe",
        L"galaxyclient.exe", L"ubisoftconnect.exe", L"upc.exe", L"riotclientux.exe"};
    const std::wstring low = Lower(exe);
    if (low.empty()) return true;  // sin saber qué es, no se toca
    for (const wchar_t* n : names)
        if (low == n) return true;
    return false;
}

struct Seen {
    uintptr_t window = 0;    // la ventana que está delante (0 = ninguna que valga)
    std::wstring exe;        // en minúsculas
    bool borders = false;    // tiene barra de título o borde
    bool covers = false;     // tapa su monitor entero
    bool exclusive = false;  // pantalla completa exclusiva
};

enum class Action { None, Borderless, AltEnter };

// Lo que se recuerda de cada ventana mientras el programa está abierto.
class Watcher {
   public:
    // Se llama muchas veces por segundo con lo que hay delante.
    Action Tick(uint64_t now, const Seen& s, bool remembered, bool automatic) {
        if (s.window != front_) {
            front_ = s.window;
            since_ = now;
            wasExclusive_ = false;
        }
        if (!s.window || Excluded(s.exe)) return Action::None;
        if (s.exclusive && !wasExclusive_) exclusiveSince_ = now;
        wasExclusive_ = s.exclusive;

        const bool wanted = remembered && now - since_ >= kRememberedMs && (s.borders || s.exclusive);
        const bool found = !remembered && automatic && s.exclusive && now - exclusiveSince_ >= kAutoMs;
        if (!wanted && !found) return Action::None;
        State& w = windows_[s.window];
        if (s.exclusive) {
            if (w.askedAltEnter || refused_.count(s.exe)) return Action::None;
            w.askedAltEnter = true;
            return Action::AltEnter;
        }
        if (w.applies >= kMaxApplies) return Action::None;
        ++w.applies;
        since_ = now;  // otra vez solo si vuelve a pasar un rato con bordes
        return Action::Borderless;
    }

    // El juego no salió de la pantalla exclusiva, o no dejó tocar su ventana.
    void Refused(const std::wstring& exe) { refused_.insert(exe); }
    bool IsRefused(const std::wstring& exe) const { return refused_.count(exe) != 0; }
    void Forgive(const std::wstring& exe) { refused_.erase(exe); }  // lo pides tú otra vez
    // Lo aplicado tras Alt+Intro también cuenta.
    void Applied(uintptr_t window) { ++windows_[window].applies; }
    // Ventana cerrada o ajuste quitado: se olvida lo contado.
    void Drop(uintptr_t window) {
        windows_.erase(window);
        if (front_ == window) front_ = 0;
    }

   private:
    struct State {
        int applies = 0;
        bool askedAltEnter = false;
    };
    std::map<uintptr_t, State> windows_;
    std::set<std::wstring> refused_;
    uintptr_t front_ = 0;
    uint64_t since_ = 0, exclusiveSince_ = 0;
    bool wasExclusive_ = false;
};

}  // namespace winc
