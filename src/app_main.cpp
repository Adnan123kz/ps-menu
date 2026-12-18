// PS Menu - Fase 6: menú rápido estilo PS4 con desplegable, animaciones y sonidos propios.
// Mantén PS para abrirlo. Cruceta para moverte (el desplegable de la derecha se abre solo),
// ✕ o ▶ para entrar en él, ○ para volver, ◀▶ para ajustar, □ para la acción secundaria.

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define SECURITY_WIN32
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objbase.h>
#include <objidl.h>
#include <security.h>
#include <sddl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "audio.h"
#include "blocker.h"
#include "custom.h"
#include "input.h"
#include "sounds.h"
#include "system.h"

namespace G = Gdiplus;

static const wchar_t* kVersionText = L"Fase 6";
#ifndef PSMENU_VISTAS
#define PSMENU_VISTAS 0  // 1 = guarda imágenes del panel (solo para revisar el diseño)
#endif
static const bool kSaveViews = PSMENU_VISTAS != 0;

// ===========================================================================
// Ajustes
// ===========================================================================
static ULONGLONG g_holdMs = 450;  // cuánto hay que mantener PS
static sys::CaptureTool g_captureTool = sys::CaptureTool::Nvidia;
static bool g_blockOn = false;
static blocker::PadType g_padType = blocker::PadType::Xbox;
static std::wstring g_blockMessage;
static std::wstring g_driverText;

static int g_sizeIdx = 2;  // tamaño del panel
static const float kSizeFactor[3] = {0.72f, 0.85f, 1.0f};
static const wchar_t* kSizeName[3] = {L"Pequeño", L"Mediano", L"Como PS4"};
static int g_soundIdx = 2;  // volumen de los sonidos del menú
static const float kSoundVol[4] = {0.0f, 0.35f, 0.65f, 1.0f};
static const wchar_t* kSoundName[4] = {L"Sin sonido", L"Bajos", L"Medios", L"Altos"};

static const ULONGLONG kOpenMs = 300, kCloseMs = 190;  // el panel entra / sale deslizándose
static const ULONGLONG kRowDelay = 32, kRowMs = 230;    // las opciones aparecen una detrás de otra
static const ULONGLONG kFlyMs = 180;                    // el desplegable se abre
static const ULONGLONG kSelMs = 120;                   // el marco se desliza a la nueva opción
static const ULONGLONG kTransMs = 190;                 // entrar / salir de una pantalla
static const ULONGLONG kPopMs = 150;                   // "rebote" al pulsar ✕
static const ULONGLONG kPulseMs = 1800;                // el marco "respira"
static const ULONGLONG kRepeatDelay = 380;             // cruceta mantenida: espera antes de repetir
static const ULONGLONG kRepeatEvery = 90;              // y luego cada...

enum : UINT { WM_APP_TRAY = WM_APP + 10 };
enum : UINT_PTR { TimerTick = 1, TimerRefresh = 2 };
enum : UINT { CmdToggle = 1, CmdQuit = 2 };

// ===========================================================================
// Registro de diagnóstico (PSMenu-registro.txt al lado del programa)
// ===========================================================================
static std::mutex g_logMutex;
static std::wstring g_logPath;
static std::wstring g_exeDir;

static void LogLine(const std::wstring& text) {
    if (g_logPath.empty()) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t stamp[32];
    swprintf(stamp, 32, L"%02d:%02d:%02d.%03d  ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    std::wstring line = stamp + text + L"\r\n";
    int bytes = WideCharToMultiByte(CP_UTF8, 0, line.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (bytes <= 1) return;
    std::string utf8(static_cast<size_t>(bytes - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, line.c_str(), -1, &utf8[0], bytes, nullptr, nullptr);
    std::lock_guard<std::mutex> lock(g_logMutex);
    HANDLE f = CreateFileW(g_logPath.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(f, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
    CloseHandle(f);
}

static void Logf(const wchar_t* fmt, ...) {
    wchar_t buf[512];
    va_list ap;
    va_start(ap, fmt);
    vswprintf(buf, 512, fmt, ap);
    va_end(ap);
    LogLine(buf);
}

static void StartLog() {
    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    std::wstring dir(exe);
    size_t slash = dir.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return;
    g_exeDir = dir.substr(0, slash);
    g_logPath = g_exeDir + L"\\PSMenu-registro.txt";
    HANDLE f = CreateFileW(g_logPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        const unsigned char bom[] = {0xEF, 0xBB, 0xBF};
        DWORD w = 0;
        WriteFile(f, bom, sizeof(bom), &w, nullptr);
        CloseHandle(f);
    }
}

// ===========================================================================
// Modelo del menú
// ===========================================================================
enum class Kind {
    Action,   // ✕ hace algo
    Submenu,  // ✕ entra en otra pantalla
    Slider,   // ◀▶ ajusta; ✕ silencia
    Toggle,   // ✕ marca / desmarca
    Radio,    // ✕ elige esta opción
    Choice,   // ◀▶ o ✕ cambia entre opciones (texto a la derecha)
    Info,     // texto, no se puede elegir
};

struct Entry {
    Kind kind = Kind::Action;
    std::wstring icon;    // glifo de la fuente de iconos de Windows
    std::wstring label;
    std::wstring detail;  // texto pequeño (debajo, o a la derecha en Choice)
    float value = 0.0f;   // deslizador 0..1
    bool on = false;      // marcado / elegido / silenciado
    int col = 0;          // columna en el menú principal (0 o 1)
    bool thumb = false;   // dibuja el icono del juego en vez del glifo
    int sound = -1;       // sonido especial al pulsar ✕ (-1 = el normal)
    bool confirm = false;
    std::wstring confirmText;
    bool squareConfirm = false;
    std::wstring squareText;
    std::wstring squareConfirmText;
    std::function<void()> press;      // ✕
    std::function<void(int)> adjust;  // ◀▶
    std::function<void()> square;     // □
    std::function<std::vector<Entry>()> flyout;  // menú principal: lo que sale en el desplegable
};

struct Screen {
    std::wstring title;
    std::function<std::vector<Entry>()> build;
    std::vector<Entry> entries;
    int sel = 0;
    float scroll = 0;
    bool live = false;  // se vuelve a construir cada segundo (volúmenes, apps...)
    bool main = false;  // menú principal: lista a la izquierda + desplegable a la derecha
    int focus = 0;      // menú principal: 0 = lista de la izquierda, 1 = desplegable
    std::vector<Entry> fly;
    int fsel = 0;
    float fscroll = 0;
};

static std::vector<Screen> g_stack;

// ===========================================================================
// Estado general
// ===========================================================================
enum class Anim { Hidden, Opening, Shown, Closing };

static HINSTANCE g_inst = nullptr;
static HWND g_host = nullptr;
static HWND g_overlay = nullptr;
static UINT g_taskbarCreated = 0;
static NOTIFYICONDATAW g_nid = {};
static ULONG_PTR g_gdiplusToken = 0;

static Anim g_anim = Anim::Hidden;
static ULONGLONG g_animStart = 0;
static ULONGLONG g_hiddenAt = 0;
static uint32_t g_prevMask = 0;
static ULONGLONG g_psDownAt = 0;
static bool g_psHandled = false;
static std::wstring g_toast;
static ULONGLONG g_toastUntil = 0;
static ULONGLONG g_lastTopmost = 0;
static ULONGLONG g_lastTimed = 0;  // último repintado por la hora / batería / listas vivas

static uint32_t g_repeatButton = 0;
static ULONGLONG g_repeatNext = 0;

static std::wstring g_pendingKey;
static ULONGLONG g_pendingUntil = 0;

static sys::WindowInfo g_game;  // lo que había delante al abrir el menú

static std::function<void()> g_afterClose;
static ULONGLONG g_afterCloseAt = 0;

// Superficie de la ventana (lo que se ve) y capas guardadas
static HDC g_memDC = nullptr;
static HBITMAP g_dib = nullptr;
static HGDIOBJ g_oldBmp = nullptr;
static uint32_t* g_bits = nullptr;
static int g_w = 0, g_h = 0;
static RECT g_monitor = {};
static HMONITOR g_mon = nullptr;
static std::vector<uint32_t> g_cache;  // el panel sin el marco de selección
static std::vector<uint32_t> g_prev;   // la pantalla anterior (para la transición)

// Medidas: todo se diseña en "unidades" (1 unidad = 1 píxel de una pantalla 1080p a
// tamaño PS4) y se multiplica por g_k.
static float g_k = 1.0f;
static float g_Hu = 1080.0f;  // alto de la pantalla en unidades
static float U(float v) { return v * g_k; }
static const float kPanelU = 1046.0f;  // ancho del panel (como en la PS4: media pantalla)
static const float kShadowU = 34.0f;   // sombra a la derecha
static const float kListTopU = 122.0f;
static float FooterLineU() { return g_Hu - 93.0f; }
static float ListBottomU() { return g_Hu - 213.0f; }

// Animaciones
static bool g_dirty = true;       // hay que volver a dibujar el panel
static bool g_snapSel = true;     // el marco salta (sin deslizarse) la próxima vez
static bool g_transPending = false, g_trans = false;
static int g_transDir = 1;
static ULONGLONG g_transAt = 0;
static G::RectF g_selFrom, g_selTo;
static ULONGLONG g_selAt = 0;
static bool g_selHave = false;
static RECT g_outlineRc = {0, 0, 0, 0};
static ULONGLONG g_popAt = 0, g_pulseT0 = 0, g_lastFrame = 0;

// Usuario e icono del juego
static std::wstring g_userName;
static std::unique_ptr<G::Bitmap> g_avatar;
static std::unique_ptr<G::Bitmap> g_gameIcon;
static std::wstring g_gameIconPath;

// Imágenes de prueba del panel
static int g_viewCount = 0;
static std::vector<std::wstring> g_viewsDone;

static void MarkDirty() { g_dirty = true; }

static void Toast(const std::wstring& text, ULONGLONG ms = 2200) {
    g_toast = text;
    g_toastUntil = GetTickCount64() + ms;
    MarkDirty();
}

static std::wstring Percent(float v) {
    int p = static_cast<int>(v * 100.0f + 0.5f);
    return std::to_wstring(p);
}

static float Step(float v, int dir) {
    float r = v + dir * 0.05f;
    r = static_cast<float>(static_cast<int>(r * 20.0f + 0.5f)) / 20.0f;  // múltiplos de 5 %
    return std::max(0.0f, std::min(1.0f, r));
}

static float EaseOut(float t) { return 1 - (1 - t) * (1 - t) * (1 - t); }
static float EaseIn(float t) { return t * t * t; }

// ===========================================================================
// Abrir / cerrar el menú (declaraciones)
// ===========================================================================
static bool MenuVisible() { return g_anim == Anim::Opening || g_anim == Anim::Shown; }
static void OpenMenu();
static void CloseMenu(bool sound = true);
static void ApplyGeometry();

// Cierra el menú y, cuando ya no se ve, hace la acción (para que no salga en
// las capturas y para que la app elegida pueda ponerse delante).
static void AfterClose(std::function<void()> fn) {
    g_afterClose = std::move(fn);
    g_afterCloseAt = 0;
    CloseMenu(false);
}

// ===========================================================================
// Pantallas
// ===========================================================================
static void Push(const std::wstring& title, std::function<std::vector<Entry>()> build,
                 bool live = false);

static Entry Info(const std::wstring& text) {
    Entry e;
    e.kind = Kind::Info;
    e.label = text;
    return e;
}

static std::vector<Entry> BuildMusic() {
    std::vector<Entry> v;
    Entry e;
    e.icon = L"\uE768";
    e.label = L"Reproducir / pausar";
    e.press = [] {
        sys::MediaPlayPause();
        LogLine(L"Musica: reproducir/pausar");
        Toast(L"Reproducir / pausar enviado");
    };
    v.push_back(e);
    e = Entry();
    e.icon = L"\uE893";
    e.label = L"Siguiente canción";
    e.press = [] {
        sys::MediaNext();
        LogLine(L"Musica: siguiente");
        Toast(L"Siguiente canción");
    };
    v.push_back(e);
    e = Entry();
    e.icon = L"\uE892";
    e.label = L"Canción anterior";
    e.press = [] {
        sys::MediaPrevious();
        LogLine(L"Musica: anterior");
        Toast(L"Canción anterior");
    };
    v.push_back(e);
    v.push_back(Info(L"Funciona con YouTube Music (app o navegador)."));
    v.push_back(Info(L"Portada, Top y tus playlists: en una próxima fase."));
    return v;
}

static std::vector<Entry> BuildAppVolumes() {
    std::vector<Entry> v;
    auto apps = audio::ListApps();
    if (apps.empty()) v.push_back(Info(L"Ninguna app está usando el sonido ahora."));
    for (const auto& a : apps) {
        Entry e;
        e.kind = Kind::Slider;
        e.icon = a.key == L"system" ? L"\uE7F3" : L"\uE8D6";
        e.label = a.name;
        e.value = a.volume;
        e.on = a.muted;
        std::wstring key = a.key;
        float cur = a.volume;
        e.adjust = [key, cur](int dir) { audio::SetAppVolume(key, Step(cur, dir)); };
        e.press = [key] { audio::ToggleAppMute(key); };
        v.push_back(e);
    }
    return v;
}

static std::vector<Entry> BuildOutputs() {
    std::vector<Entry> v;
    auto devs = audio::ListOutputs();
    if (devs.empty()) v.push_back(Info(L"No hay salidas de audio."));
    for (const auto& d : devs) {
        Entry e;
        e.kind = Kind::Radio;
        e.icon = L"\uE7F5";
        e.label = d.name;
        e.on = d.isDefault;
        std::wstring id = d.id, name = d.name;
        e.press = [id, name] {
            if (audio::SetDefaultDevice(id)) {
                snd::DeviceChanged();
                Toast(L"Ahora suena por: " + name);
                LogLine(L"Salida cambiada a: " + name);
            } else {
                Toast(L"Windows no dejó cambiar la salida");
                LogLine(L"ERROR al cambiar la salida a: " + name);
            }
        };
        v.push_back(e);
    }
    return v;
}

static std::vector<Entry> BuildMic() {
    std::vector<Entry> v;
    float vol = 0;
    bool muted = false;
    if (audio::GetMic(vol, muted)) {
        Entry e;
        e.kind = Kind::Slider;
        e.icon = L"\uE720";
        e.label = L"Volumen del micrófono";
        e.value = vol;
        e.on = muted;
        e.adjust = [vol](int dir) { audio::SetMicVolume(Step(vol, dir)); };
        e.press = [] { audio::ToggleMicMute(); };
        v.push_back(e);
    }
    auto devs = audio::ListInputs();
    v.push_back(Info(devs.empty() ? L"No hay micrófonos conectados." : L"Elige el micrófono:"));
    for (const auto& d : devs) {
        Entry e;
        e.kind = Kind::Radio;
        e.icon = L"\uE720";
        e.label = d.name;
        e.on = d.isDefault;
        std::wstring id = d.id, name = d.name;
        e.press = [id, name] {
            if (audio::SetDefaultDevice(id)) {
                Toast(L"Micrófono: " + name);
                LogLine(L"Microfono cambiado a: " + name);
            } else {
                Toast(L"Windows no dejó cambiar el micrófono");
                LogLine(L"ERROR al cambiar el microfono a: " + name);
            }
        };
        v.push_back(e);
    }
    return v;
}

static std::wstring BatteryText();
static std::vector<Entry> BuildController();

static std::vector<Entry> BuildSound() {
    std::vector<Entry> v;
    float vol = 0;
    bool muted = false;
    if (audio::GetMaster(vol, muted)) {
        Entry e;
        e.kind = Kind::Slider;
        e.icon = L"\uE767";
        e.label = L"Volumen general";
        e.value = vol;
        e.on = muted;
        e.adjust = [vol](int dir) { audio::SetMasterVolume(Step(vol, dir)); };
        e.press = [] { audio::ToggleMasterMute(); };
        v.push_back(e);
    }
    Entry apps;
    apps.kind = Kind::Submenu;
    apps.icon = L"\uE8D6";
    apps.label = L"Volumen de cada app";
    apps.press = [] { Push(L"Volumen de cada app", BuildAppVolumes, true); };
    v.push_back(apps);

    std::wstring outName = L"—", micName = L"—";
    for (const auto& d : audio::ListOutputs())
        if (d.isDefault) outName = d.name;
    for (const auto& d : audio::ListInputs())
        if (d.isDefault) micName = d.name;

    Entry out;
    out.kind = Kind::Submenu;
    out.icon = L"\uE7F5";
    out.label = L"Salida de audio";
    out.detail = outName;
    out.press = [] { Push(L"Salida de audio", BuildOutputs, true); };
    v.push_back(out);

    Entry mic;
    mic.kind = Kind::Submenu;
    mic.icon = L"\uE720";
    mic.label = L"Micrófono";
    mic.detail = micName;
    mic.press = [] { Push(L"Micrófono", BuildMic, true); };
    v.push_back(mic);

    Entry pad;
    pad.kind = Kind::Submenu;
    pad.icon = L"\uE7FC";
    pad.label = L"Mando";
    std::wstring bat = BatteryText();
    pad.detail = bat.empty() ? input::StatusText() : bat;
    pad.press = [] { Push(L"Mando", BuildController, true); };
    v.push_back(pad);
    return v;
}

static std::vector<Entry> BuildDiscord() {
    std::vector<Entry> v;
    v.push_back(Info(L"Llega en la próxima fase:"));
    v.push_back(Info(L"·  Silenciar el micro y ensordecer"));
    v.push_back(Info(L"·  Llamar a tus amigos favoritos"));
    v.push_back(Info(L"·  Entrar a canales de voz"));
    return v;
}

static std::vector<Entry> BuildCapture() {
    std::vector<Entry> v;
    bool nv = g_captureTool == sys::CaptureTool::Nvidia;
    Entry e;
    e.icon = L"\uE722";
    e.label = L"Captura de pantalla";
    e.press = [] {
        LogLine(L"Captura de pantalla pedida");
        AfterClose([] { sys::Screenshot(g_captureTool); });
    };
    v.push_back(e);

    e = Entry();
    e.icon = L"\uE714";
    e.label = L"Guardar los últimos segundos";
    e.detail = nv ? L"Repetición instantánea de NVIDIA" : L"Grabación en segundo plano de Windows";
    e.press = [] {
        LogLine(L"Guardar repeticion pedida");
        AfterClose([] { sys::SaveReplay(g_captureTool); });
    };
    v.push_back(e);

    e = Entry();
    e.icon = L"\uE7C8";
    e.label = L"Empezar / parar grabación";
    e.press = [] {
        LogLine(L"Grabar/parar pedido");
        AfterClose([] { sys::ToggleRecording(g_captureTool); });
    };
    v.push_back(e);

    if (nv) {
        e = Entry();
        e.icon = L"\uE7E8";
        e.label = L"Encender / apagar la repetición";
        e.detail = L"Tiene que estar encendida para guardar";
        e.press = [] {
            LogLine(L"Encender/apagar repeticion pedido");
            AfterClose([] { sys::ToggleInstantReplay(); });
        };
        v.push_back(e);
    }
    v.push_back(Info(nv ? L"Usa la app de NVIDIA (cámbialo en Ajustes)."
                        : L"Usa la Xbox Game Bar (cámbialo en Ajustes)."));
    return v;
}

static std::vector<Entry> BuildPower() {
    std::vector<Entry> v;
    Entry e;
    e.icon = L"\uE708";
    e.label = L"Suspender";
    e.confirm = true;
    e.confirmText = L"Pulsa ✕ otra vez para suspender el PC";
    e.press = [] {
        LogLine(L"Suspender");
        AfterClose([] {
            if (!sys::Sleep()) LogLine(L"ERROR: no se pudo suspender");
        });
    };
    v.push_back(e);

    e = Entry();
    e.icon = L"\uE72C";
    e.label = L"Reiniciar";
    e.confirm = true;
    e.confirmText = L"Pulsa ✕ otra vez para reiniciar el PC";
    e.press = [] {
        LogLine(L"Reiniciar");
        AfterClose([] {
            if (!sys::Restart()) LogLine(L"ERROR: no se pudo reiniciar");
        });
    };
    v.push_back(e);

    e = Entry();
    e.icon = L"\uE7E8";
    e.label = L"Apagar";
    e.confirm = true;
    e.confirmText = L"Pulsa ✕ otra vez para apagar el PC";
    e.press = [] {
        LogLine(L"Apagar");
        AfterClose([] {
            if (!sys::Shutdown()) LogLine(L"ERROR: no se pudo apagar");
        });
    };
    v.push_back(e);
    v.push_back(Info(L"Guarda la partida antes de apagar o reiniciar."));
    return v;
}

static std::wstring BatteryText() {
    int pct = 0;
    bool charging = false, full = false;
    if (!input::Battery(pct, charging, full)) return L"";
    if (full) return L"Batería llena";
    return L"Batería " + std::to_wstring(pct) + L" %" + (charging ? L" (cargando)" : L"");
}

static std::vector<Entry> BuildController() {
    std::vector<Entry> v;
    std::wstring status = input::StatusText();
    std::wstring bat = BatteryText();
    v.push_back(Info(bat.empty() ? status : status + L"  ·  " + bat));

    Entry e;
    e.kind = Kind::Toggle;
    e.icon = L"\uE72E";
    e.label = L"Bloquear el mando al juego";
    e.detail = L"El juego no recibe lo que pulsas en el menú";
    e.on = blocker::Enabled();
    e.press = [] {
        if (blocker::Enabled()) {
            blocker::Disable();
            g_blockOn = false;
            g_blockMessage = L"";
            sys::SetSetting(L"Bloqueo", 0);
            Toast(L"Bloqueo apagado: el juego vuelve a ver tu mando");
            return;
        }
        std::wstring msg;
        bool ok = blocker::Enable(g_padType, msg);
        g_blockOn = ok;
        g_blockMessage = ok ? L"" : msg;
        sys::SetSetting(L"Bloqueo", ok ? 1 : 0);
        Toast(msg, 4000);
        LogLine(L"Bloqueo: " + msg);
        g_driverText = blocker::DriverReport();
    };
    v.push_back(e);
    if (!g_blockMessage.empty()) v.push_back(Info(g_blockMessage));
    if (!g_driverText.empty() && !blocker::Enabled()) v.push_back(Info(g_driverText));

    e = Entry();
    e.kind = Kind::Choice;
    e.icon = L"\uE7FC";
    e.label = L"Mando que ven los juegos";
    e.detail = g_padType == blocker::PadType::Xbox ? L"Xbox" : L"PS4";
    auto cyclePad = [](int) {
        g_padType = g_padType == blocker::PadType::Xbox ? blocker::PadType::PS4 : blocker::PadType::Xbox;
        sys::SetSetting(L"TipoMando", static_cast<int>(g_padType));
        if (blocker::Enabled()) {  // cambiar en caliente: quitar y volver a poner
            blocker::Disable();
            std::wstring msg;
            bool ok = blocker::Enable(g_padType, msg);
            g_blockOn = ok;
            g_blockMessage = ok ? L"" : msg;
            Toast(ok ? L"Ahora los juegos ven un mando " +
                           std::wstring(g_padType == blocker::PadType::Xbox ? L"Xbox" : L"PS4")
                     : msg,
                  3500);
        }
    };
    e.adjust = cyclePad;
    e.press = [cyclePad] { cyclePad(1); };
    v.push_back(e);
    v.push_back(Info(L"Con el bloqueo, la vibración funciona pero no la háptica."));
    return v;
}

static std::vector<Entry> BuildSettings() {
    std::vector<Entry> v;
    Entry e;
    e.kind = Kind::Toggle;
    e.icon = L"\uE7E8";
    e.label = L"Arrancar con Windows";
    e.on = sys::AutostartEnabled();
    bool cur = e.on;
    e.press = [cur] {
        std::wstring err;
        if (sys::SetAutostart(!cur, err)) {
            Toast(!cur ? L"PS Menu arrancará solo con Windows" : L"Ya no arrancará con Windows");
            Logf(L"Arranque con Windows: %ls", !cur ? L"si" : L"no");
        } else {
            Toast(err);
            LogLine(L"ERROR arranque con Windows: " + err);
        }
    };
    v.push_back(e);

    e = Entry();
    e.kind = Kind::Choice;
    e.icon = L"\uE740";
    e.label = L"Tamaño del menú";
    e.detail = kSizeName[g_sizeIdx];
    auto cycleSize = [](int dir) {
        g_sizeIdx = (g_sizeIdx + dir + 3) % 3;
        sys::SetSetting(L"Tamano", g_sizeIdx);
        ApplyGeometry();
    };
    e.adjust = cycleSize;
    e.press = [cycleSize] { cycleSize(1); };
    v.push_back(e);

    e = Entry();
    e.kind = Kind::Choice;
    e.icon = L"\uE767";
    e.label = L"Sonidos del menú";
    e.detail = kSoundName[g_soundIdx];
    auto cycleSound = [](int dir) {
        g_soundIdx = (g_soundIdx + dir + 4) % 4;
        sys::SetSetting(L"Sonidos", g_soundIdx);
        snd::SetVolume(kSoundVol[g_soundIdx]);
    };
    e.adjust = cycleSound;
    e.press = [cycleSound] { cycleSound(1); };
    v.push_back(e);

    e = Entry();
    e.kind = Kind::Choice;
    e.icon = L"\uE916";
    e.label = L"Mantener PS para abrir";
    {
        // 450 -> "0,45 s"; 700 -> "0,7 s"; 1000 -> "1 s"
        wchar_t buf[16];
        swprintf(buf, 16, L"%.2f", g_holdMs / 1000.0);
        std::wstring s = buf;
        while (!s.empty() && s.back() == L'0') s.pop_back();
        if (!s.empty() && s.back() == L'.') s.pop_back();
        std::replace(s.begin(), s.end(), L'.', L',');
        e.detail = s + L" s";
    }
    auto cycleHold = [](int dir) {
        const ULONGLONG opts[] = {300, 450, 700, 1000};
        int idx = 1;
        for (int i = 0; i < 4; ++i)
            if (opts[i] == g_holdMs) idx = i;
        idx = (idx + dir + 4) % 4;
        g_holdMs = opts[idx];
        sys::SetSetting(L"MantenerPS_ms", static_cast<int>(g_holdMs));
    };
    e.adjust = cycleHold;
    e.press = [cycleHold] { cycleHold(1); };
    v.push_back(e);

    e = Entry();
    e.kind = Kind::Choice;
    e.icon = L"\uE722";
    e.label = L"Capturas con";
    e.detail = g_captureTool == sys::CaptureTool::Nvidia ? L"NVIDIA" : L"Windows";
    auto cycleTool = [](int) {
        g_captureTool = g_captureTool == sys::CaptureTool::Nvidia ? sys::CaptureTool::Windows
                                                                  : sys::CaptureTool::Nvidia;
        sys::SetSetting(L"Capturas", static_cast<int>(g_captureTool));
    };
    e.adjust = cycleTool;
    e.press = [cycleTool] { cycleTool(1); };
    v.push_back(e);

    e = Entry();
    e.icon = L"\uE8B7";
    e.label = L"Sonidos e iconos propios";
    e.detail = L"Abre la carpeta para poner tus archivos";
    e.press = [] {
        LogLine(L"Abrir carpeta de personalizar");
        AfterClose([] {
            custom::EnsureFolders();
            ShellExecuteW(nullptr, L"open", custom::Folder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        });
    };
    v.push_back(e);

    v.push_back(Info(std::wstring(L"PS Menu · ") + kVersionText));
    return v;
}

static bool HasGame() { return g_game.hwnd && IsWindow(g_game.hwnd) && !sys::IsShellWindow(g_game.hwnd); }

// Desplegable de "Cerrar aplicación"
static std::vector<Entry> BuildCloseFly() {
    std::vector<Entry> v;
    if (!HasGame()) {
        v.push_back(Info(L"No hay ninguna app delante."));
        return v;
    }
    sys::WindowInfo game = g_game;
    Entry e;
    e.icon = L"\uE711";
    e.label = L"Cerrar " + game.app;
    e.confirm = true;
    e.confirmText = L"Pulsa ✕ otra vez para cerrar " + game.app;
    e.press = [game] {
        LogLine(L"Cerrar app: " + game.app);
        AfterClose([game] { sys::CloseApp(game.hwnd); });
    };
    v.push_back(e);

    e = Entry();
    e.icon = L"\uE7BA";
    e.label = L"Forzar cierre";
    e.detail = L"Si no responde";
    e.confirm = true;
    e.confirmText = L"Pulsa ✕ otra vez para forzar el cierre de " + game.app;
    e.press = [game] {
        LogLine(L"Forzar cierre: " + game.app);
        bool ok = sys::ForceClose(game.pid);
        Toast(ok ? L"Cerrado a la fuerza" : L"Windows no dejó forzar el cierre");
    };
    v.push_back(e);
    v.push_back(Info(L"Guarda la partida antes de cerrar."));
    return v;
}

// Desplegable de la casilla del juego: volver y cambiar a otras apps.
static std::vector<Entry> BuildGameFly() {
    std::vector<Entry> v;
    Entry back;
    back.icon = L"\uE768";
    back.label = HasGame() ? L"Volver al juego" : L"Volver al escritorio";
    back.sound = snd::Close;
    back.press = [] { CloseMenu(false); };
    v.push_back(back);

    auto wins = sys::ListWindows();
    std::vector<sys::WindowInfo> others;
    for (const auto& w : wins)
        if (w.hwnd != g_game.hwnd) others.push_back(w);
    v.push_back(Info(others.empty() ? L"No hay otras apps abiertas." : L"Otras apps abiertas:"));
    for (const auto& w : others) {
        Entry e;
        e.icon = L"\uE737";
        e.label = w.app;
        if (w.title != w.app) e.detail = w.title;
        HWND h = w.hwnd;
        std::wstring name = w.app;
        e.press = [h, name] {
            LogLine(L"Cambiar a: " + name);
            AfterClose([h, name] {
                bool ok = sys::SwitchTo(h);
                Logf(L"Cambio de ventana: %ls", ok ? L"ok" : L"Windows no dejo");
            });
        };
        e.squareText = L"Cerrar";
        e.squareConfirm = true;
        e.squareConfirmText = L"Pulsa □ otra vez para cerrar " + w.app;
        e.square = [h, name] {
            LogLine(L"Cerrar ventana: " + name);
            sys::CloseApp(h);
            Toast(L"Cerrando " + name);
        };
        v.push_back(e);
    }
    return v;
}

// Menú principal: todo en la columna izquierda. Lo de cada opción sale en el
// desplegable de la derecha en cuanto te pones encima.
static std::vector<Entry> BuildMain() {
    std::vector<Entry> v;
    auto item = [&](const wchar_t* icon, const std::wstring& label, std::function<std::vector<Entry>()> fly) {
        Entry e;
        e.kind = Kind::Submenu;
        e.icon = icon;
        e.label = label;
        e.flyout = std::move(fly);
        v.push_back(e);
    };
    if (HasGame()) item(L"\uE711", L"Cerrar aplicación", BuildCloseFly);
    item(L"\uE767", L"Sonido/Dispositivos", BuildSound);
    {
        Entry t;
        t.kind = Kind::Submenu;
        t.thumb = true;
        t.label = HasGame() ? g_game.app : L"Escritorio";
        t.detail = HasGame() ? L"Jugando ahora" : L"Nada abierto delante";
        t.flyout = BuildGameFly;
        v.push_back(t);
    }
    item(L"\uE8D6", L"Música", BuildMusic);
    item(L"\uE716", L"Discord", BuildDiscord);
    item(L"\uE722", L"Capturas", BuildCapture);
    item(L"\uE7E8", L"Alimentación", BuildPower);
    item(L"\uE713", L"Ajustes", BuildSettings);
    return v;
}

// ===========================================================================
// Navegación y colocación
// ===========================================================================
struct Slot {
    float x = 0, y = 0, w = 0, h = 0;  // en unidades, ya con el desplazamiento aplicado
};
static std::vector<Slot> g_slots;   // opciones de la pantalla (o de la lista izquierda)
static std::vector<Slot> g_fslots;  // opciones del desplegable
static bool g_moreAbove = false, g_moreBelow = false, g_fMoreAbove = false, g_fMoreBelow = false;
static Slot g_flyBox;               // caja del desplegable
static float g_flyPointY = 0;       // altura de la flechita que apunta a la opción
static const float kRowX = 46.0f, kRowW = 969.0f, kGap = 4.0f;
static const float kLeftX = 46.0f, kLeftW = 464.0f;      // lista izquierda del menú principal
static const float kFlyX = 534.0f, kFlyW = 496.0f;       // caja del desplegable
static const float kFlyPad = 12.0f;

static bool Selectable(const Entry& e) { return e.kind != Kind::Info; }

static int InfoLines(const Entry& e, float width) {
    float perLine = width / 12.0f;  // letra de 25 unidades: ~12 unidades por carácter
    int lines = static_cast<int>(std::ceil(e.label.size() / std::max(1.0f, perLine)));
    return std::max(1, std::min(3, lines));
}

static float RowH(const Entry& e, bool narrow, float width) {
    if (e.kind == Kind::Info) return narrow ? 22.0f + 32.0f * InfoLines(e, width - 40) : 58.0f;
    if (e.kind == Kind::Slider) return 116;
    if (narrow && e.kind == Kind::Choice) return 102;
    if (e.thumb || (!e.detail.empty() && e.kind != Kind::Choice)) return 102;
    return 85;
}

// Pone las filas una debajo de otra y mueve la lista para que la elegida se vea.
static void PlaceList(std::vector<Entry>& entries, int sel, float& scroll, std::vector<Slot>& slots, float x, float w,
                      float top, float bottom, bool narrow, bool& above, bool& below) {
    size_t n = entries.size();
    slots.assign(n, Slot());
    float y = 0;
    for (size_t i = 0; i < n; ++i) {
        float h = RowH(entries[i], narrow, w);
        slots[i].x = x;
        slots[i].y = y;
        slots[i].w = w;
        slots[i].h = h;
        y += h + kGap;
    }
    float total = n ? y - kGap : 0;
    float avail = bottom - top;
    if (sel >= 0 && sel < static_cast<int>(n)) {
        bool firstSelectable = true;
        for (int i = 0; i < sel; ++i)
            if (Selectable(entries[i])) firstSelectable = false;
        const Slot& sl = slots[sel];
        if (firstSelectable) scroll = 0;  // así se ven los textos de arriba
        if (sl.y < scroll) scroll = sl.y;
        if (sl.y + sl.h > scroll + avail) scroll = sl.y + sl.h - avail;
    }
    scroll = std::max(0.0f, std::min(scroll, std::max(0.0f, total - avail)));
    for (auto& sl : slots) sl.y += top - scroll;
    above = scroll > 0.5f;
    below = total - scroll > avail + 0.5f;
}

static float ListHeight(const std::vector<Entry>& entries, bool narrow, float w) {
    float y = 0;
    for (const auto& e : entries) y += RowH(e, narrow, w) + kGap;
    return entries.empty() ? 0 : y - kGap;
}

static void Layout(Screen& s) {
    g_fslots.clear();
    g_fMoreAbove = g_fMoreBelow = false;
    if (!s.main) {
        PlaceList(s.entries, s.sel, s.scroll, g_slots, kRowX, kRowW, kListTopU, ListBottomU(), false, g_moreAbove,
                  g_moreBelow);
        return;
    }
    PlaceList(s.entries, s.sel, s.scroll, g_slots, kLeftX, kLeftW, kListTopU, ListBottomU(), false, g_moreAbove,
              g_moreBelow);
    // Caja del desplegable: empieza a la altura de la opción elegida (si cabe).
    const float innerW = kFlyW - 2 * kFlyPad;
    float content = ListHeight(s.fly, true, innerW);
    float maxH = ListBottomU() - kListTopU + 2 * kFlyPad;
    float boxH = std::min(content + 2 * kFlyPad, maxH);
    if (s.fly.empty()) boxH = 0;
    float itemTop = kListTopU, itemCy = kListTopU + 40;
    if (s.sel >= 0 && s.sel < static_cast<int>(g_slots.size())) {
        itemTop = g_slots[s.sel].y;
        itemCy = itemTop + g_slots[s.sel].h / 2;
    }
    float top = itemTop - kFlyPad;
    top = std::min(top, ListBottomU() + kFlyPad - boxH);
    top = std::max(top, kListTopU - kFlyPad);
    g_flyBox.x = kFlyX;
    g_flyBox.y = top;
    g_flyBox.w = kFlyW;
    g_flyBox.h = boxH;
    g_flyPointY = std::max(top + 24, std::min(itemCy, top + boxH - 24));
    PlaceList(s.fly, s.focus == 1 ? s.fsel : -1, s.fscroll, g_fslots, kFlyX + kFlyPad, innerW, top + kFlyPad,
              top + boxH - kFlyPad, true, g_fMoreAbove, g_fMoreBelow);
}

static void ClampList(std::vector<Entry>& entries, int& sel) {
    int n = static_cast<int>(entries.size());
    if (n == 0) {
        sel = 0;
        return;
    }
    if (sel >= n) sel = n - 1;
    if (sel < 0) sel = 0;
    if (!Selectable(entries[sel])) {
        for (int i = sel; i < n; ++i)
            if (Selectable(entries[i])) {
                sel = i;
                return;
            }
        for (int i = sel; i >= 0; --i)
            if (Selectable(entries[i])) {
                sel = i;
                return;
            }
    }
}

static bool HasSelectable(const std::vector<Entry>& entries) {
    for (const auto& e : entries)
        if (Selectable(e)) return true;
    return false;
}

static std::wstring g_flyKey;        // de qué opción es el desplegable que se ve
static bool g_flyChanged = false;    // hay que animar el desplegable nuevo

// Vuelve a construir el desplegable de la opción elegida a la izquierda.
static void RebuildFly(Screen& s) {
    if (!s.main) return;
    std::wstring key;
    s.fly.clear();
    if (s.sel >= 0 && s.sel < static_cast<int>(s.entries.size()) && s.entries[s.sel].flyout) {
        key = s.entries[s.sel].label;
        s.fly = s.entries[s.sel].flyout();
    }
    if (key != g_flyKey) {
        g_flyKey = key;
        g_flyChanged = true;
        s.fsel = 0;
        s.fscroll = 0;
        s.focus = 0;
    }
    ClampList(s.fly, s.fsel);
    if (s.focus == 1 && !HasSelectable(s.fly)) s.focus = 0;
}

static void Rebuild() {
    if (g_stack.empty()) return;
    Screen& s = g_stack.back();
    s.entries = s.build();
    ClampList(s.entries, s.sel);
    RebuildFly(s);
    MarkDirty();
}

// Prepara la transición entre pantallas (la pantalla de ahora se guarda).
static void BeginTransition(int dir) {
    if (g_anim != Anim::Shown || g_cache.empty()) return;
    g_prev = g_cache;
    g_transPending = true;
    g_transDir = dir;
}

static void Push(const std::wstring& title, std::function<std::vector<Entry>()> build, bool live) {
    BeginTransition(1);
    Screen s;
    s.title = title;
    s.build = std::move(build);
    s.live = live;
    s.main = g_stack.empty();
    g_stack.push_back(std::move(s));
    g_pendingKey.clear();
    if (g_stack.back().main) g_flyKey.clear();
    Rebuild();
    g_stack.back().sel = 0;
    ClampList(g_stack.back().entries, g_stack.back().sel);
    LogLine(L"Pantalla: " + title);
}

static void Pop() {
    if (g_stack.size() > 1) {
        BeginTransition(-1);
        g_stack.pop_back();
        g_pendingKey.clear();
        Rebuild();
    }
}

// Lista que manda ahora (la de la pantalla, o el desplegable si estás dentro).
static std::vector<Entry>& ActiveList(Screen& s) { return s.main && s.focus == 1 ? s.fly : s.entries; }
static int& ActiveSel(Screen& s) { return s.main && s.focus == 1 ? s.fsel : s.sel; }

// Arriba / abajo, sin dar la vuelta.
static bool MoveVertical(int dir) {
    if (g_stack.empty()) return false;
    Screen& s = g_stack.back();
    auto& list = ActiveList(s);
    int& sel = ActiveSel(s);
    int n = static_cast<int>(list.size());
    if (n == 0 || sel < 0 || sel >= n) return false;
    for (int i = sel + dir; i >= 0 && i < n; i += dir) {
        if (!Selectable(list[i])) continue;
        sel = i;
        g_pendingKey.clear();
        if (s.main && s.focus == 0) RebuildFly(s);  // otra opción: otro desplegable
        return true;
    }
    return false;
}

// Entrar en el desplegable / volver a la lista izquierda.
static bool EnterFly() {
    if (g_stack.empty()) return false;
    Screen& s = g_stack.back();
    if (!s.main || s.focus == 1 || !HasSelectable(s.fly)) return false;
    s.focus = 1;
    s.fsel = 0;
    ClampList(s.fly, s.fsel);
    g_pendingKey.clear();
    return true;
}

static bool LeaveFly() {
    if (g_stack.empty()) return false;
    Screen& s = g_stack.back();
    if (!s.main || s.focus == 0) return false;
    s.focus = 0;
    g_pendingKey.clear();
    return true;
}

// ===========================================================================
// Dibujo: colores y letras
// ===========================================================================
static const G::Color kBg(250, 6, 31, 98);           // el azul del menú rápido de la PS4
static const G::Color kLine(255, 31, 56, 120);       // líneas separadoras
static const G::Color kEdge(255, 16, 22, 52);        // borde derecho del panel
static const G::Color kText(255, 242, 245, 252);
static const G::Color kSub(255, 133, 143, 184);
static const G::Color kTrack(255, 36, 64, 140);
static const G::Color kGreen(255, 90, 214, 150);
static const G::Color kRed(255, 240, 96, 96);
static const G::Color kAmber(255, 245, 190, 90);
static const G::Color kToastBg(255, 18, 52, 136);
static const G::Color kToastLine(255, 64, 104, 190);
static const G::Color kAvatarBg(255, 32, 96, 200);
static const G::Color kFlyBg(255, 11, 42, 120);      // caja del desplegable
static const G::Color kFlyLine(255, 46, 82, 164);
static const G::Color kHeld(30, 255, 255, 255);      // opción de la izquierda cuyo desplegable usas

static const wchar_t* kFontLight = L"Segoe UI Semilight";
static const wchar_t* kFontText = L"Segoe UI";
static const wchar_t* kFontSym = L"Segoe UI Symbol";
static std::wstring g_iconFont = L"Segoe MDL2 Assets";

static std::map<std::wstring, std::unique_ptr<G::FontFamily>> g_families;
static std::map<std::pair<std::wstring, int>, std::unique_ptr<G::Font>> g_fonts;

static G::FontFamily* Family(const std::wstring& name) {
    auto it = g_families.find(name);
    if (it != g_families.end()) return it->second.get();
    auto f = std::make_unique<G::FontFamily>(name.c_str());
    if (f->GetLastStatus() != G::Ok) {
        LogLine(L"Aviso: no está la letra " + name + L", uso Segoe UI");
        f = std::make_unique<G::FontFamily>(L"Segoe UI");
    }
    G::FontFamily* raw = f.get();
    g_families[name] = std::move(f);
    return raw;
}

static G::Font* FontU(const std::wstring& fam, float sizeU, int style) {
    int q = static_cast<int>(std::lround(U(sizeU) * 4.0f));
    if (q < 8) q = 8;
    auto key = std::make_pair(fam, q * 8 + style);
    auto it = g_fonts.find(key);
    if (it != g_fonts.end()) return it->second.get();
    auto f = std::make_unique<G::Font>(Family(fam), q / 4.0f, style, G::UnitPixel);
    G::Font* raw = f.get();
    g_fonts[key] = std::move(f);
    return raw;
}

static void Txt(G::Graphics& g, const std::wstring& s, const std::wstring& fam, float sizeU, int style,
                const G::Color& c, float x, float y, float w, float h,
                G::StringAlignment align = G::StringAlignmentNear) {
    if (s.empty() || w <= 0) return;
    G::SolidBrush br(c);
    G::StringFormat fmt;
    fmt.SetAlignment(align);
    fmt.SetLineAlignment(G::StringAlignmentCenter);
    fmt.SetFormatFlags(G::StringFormatFlagsNoWrap);
    fmt.SetTrimming(G::StringTrimmingEllipsisCharacter);
    g.DrawString(s.c_str(), -1, FontU(fam, sizeU, style), G::RectF(U(x), U(y), U(w), U(h)), &fmt, &br);
}

static float MeasureU(G::Graphics& g, const std::wstring& s, const std::wstring& fam, float sizeU,
                      int style) {
    if (s.empty()) return 0;
    G::RectF bounds;
    G::StringFormat fmt;
    g.MeasureString(s.c_str(), -1, FontU(fam, sizeU, style), G::PointF(0, 0), &fmt, &bounds);
    return bounds.Width / g_k;
}

static void RoundPath(G::GraphicsPath& p, float x, float y, float w, float h, float r) {
    float d = std::min(r * 2, std::min(w, h));
    if (d <= 0.5f) {
        p.AddRectangle(G::RectF(x, y, w, h));
        return;
    }
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
}

static void FillRoundU(G::Graphics& g, float x, float y, float w, float h, float r, const G::Color& c) {
    G::GraphicsPath path;
    RoundPath(path, U(x), U(y), U(w), U(h), U(r));
    G::SolidBrush b(c);
    g.FillPath(&b, &path);
}

// ===========================================================================
// Iconos propios (carpeta Personalizar\Iconos)
// ===========================================================================
struct CustomIcon {
    ULONGLONG stamp = 0;
    std::unique_ptr<G::Bitmap> bmp;
};
static std::map<std::wstring, CustomIcon> g_customIcons;

static const wchar_t* IconName(const std::wstring& glyph) {
    if (glyph.size() != 1) return nullptr;
    switch (glyph[0]) {
        case 0xE711: return L"cerrar";
        case 0xE7BA: return L"forzar";
        case 0xE767: return L"sonido";
        case 0xE8D6: return L"musica";
        case 0xE716: return L"discord";
        case 0xE722: return L"capturas";
        case 0xE7E8: return L"alimentacion";
        case 0xE713: return L"ajustes";
        case 0xE7FC: return L"mando";
        case 0xE71D: return L"aplicaciones";
        case 0xE737: return L"ventana";
        case 0xE720: return L"microfono";
        case 0xE7F5: return L"altavoz";
        case 0xE708: return L"suspender";
        case 0xE72C: return L"reiniciar";
        case 0xE768: return L"reproducir";
        case 0xE893: return L"siguiente";
        case 0xE892: return L"anterior";
        case 0xE714: return L"video";
        case 0xE7C8: return L"grabar";
        case 0xE72E: return L"candado";
        case 0xE740: return L"tamano";
        case 0xE916: return L"tiempo";
        case 0xE7F3: return L"sistema";
        case 0xE8B7: return L"carpeta";
    }
    return nullptr;
}

static std::unique_ptr<G::Bitmap> CopyBitmap(G::Bitmap* src, int size);

// Lee (solo si han cambiado) las imágenes de la carpeta de iconos.
static void LoadCustomIcons() {
    const wchar_t* names[] = {L"cerrar", L"forzar", L"sonido", L"musica", L"discord", L"capturas", L"alimentacion",
                              L"ajustes", L"mando", L"aplicaciones", L"ventana", L"microfono", L"altavoz",
                              L"suspender", L"reiniciar", L"reproducir", L"siguiente", L"anterior", L"video",
                              L"grabar", L"candado", L"tamano", L"tiempo", L"sistema", L"carpeta"};
    const wchar_t* exts[] = {L".png", L".jpg", L".jpeg", L".bmp", L".gif"};
    std::wstring dir = custom::IconsFolder();
    int loaded = 0;
    for (const wchar_t* n : names) {
        std::wstring found;
        ULONGLONG stamp = 0;
        for (const wchar_t* ext : exts) {
            std::wstring path = dir + L"\\" + n + ext;
            WIN32_FILE_ATTRIBUTE_DATA fa;
            if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa) &&
                !(fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                found = path;
                stamp = (static_cast<ULONGLONG>(fa.ftLastWriteTime.dwHighDateTime) << 32) | fa.ftLastWriteTime.dwLowDateTime;
                break;
            }
        }
        CustomIcon& ci = g_customIcons[n];
        if (found.empty()) {
            ci.bmp.reset();
            ci.stamp = 0;
            continue;
        }
        if (ci.bmp && ci.stamp == stamp) {
            ++loaded;
            continue;
        }
        std::unique_ptr<G::Bitmap> src(G::Bitmap::FromFile(found.c_str()));
        ci.bmp = CopyBitmap(src.get(), 128);
        ci.stamp = stamp;
        if (ci.bmp) ++loaded;
        else LogLine(L"Aviso: no se pudo leer el icono " + found);
    }
    static int lastLoaded = -1;
    if (loaded != lastLoaded) Logf(L"Iconos propios: %d", loaded);
    lastLoaded = loaded;
}

// Icono de una opción: el tuyo si lo has puesto, si no el glifo de Windows.
static void DrawIcon(G::Graphics& g, const std::wstring& glyph, float x, float y, float w, float h, float sizeU) {
    const wchar_t* name = IconName(glyph);
    if (name) {
        auto it = g_customIcons.find(name);
        if (it != g_customIcons.end() && it->second.bmp) {
            float side = sizeU * 1.15f;
            g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
            g.DrawImage(it->second.bmp.get(), G::RectF(U(x + (w - side) / 2), U(y + (h - side) / 2), U(side), U(side)));
            return;
        }
    }
    Txt(g, glyph, g_iconFont, sizeU, G::FontStyleRegular, kText, x, y, w, h, G::StringAlignmentCenter);
}

// ===========================================================================
// Dibujo: opciones
// ===========================================================================
static void TxtWrap(G::Graphics& g, const std::wstring& s, const std::wstring& fam, float sizeU, const G::Color& c,
                    float x, float y, float w, float h) {
    if (s.empty() || w <= 0) return;
    G::SolidBrush br(c);
    G::StringFormat fmt;
    fmt.SetLineAlignment(G::StringAlignmentCenter);
    fmt.SetTrimming(G::StringTrimmingEllipsisWord);
    g.DrawString(s.c_str(), -1, FontU(fam, sizeU, G::FontStyleRegular), G::RectF(U(x), U(y), U(w), U(h)), &fmt, &br);
}

static void DrawThumb(G::Graphics& g, float x, float cy) {
    float s = 67;
    if (g_gameIcon) {
        g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
        g.DrawImage(g_gameIcon.get(), G::RectF(U(x), U(cy - s / 2), U(s), U(s)));
        return;
    }
    FillRoundU(g, x, cy - s / 2, s, s, 8, kTrack);
    Txt(g, HasGame() ? L"\uE7FC" : L"\uE7F4", g_iconFont, 30, G::FontStyleRegular, kText, x, cy - s / 2, s, s,
        G::StringAlignmentCenter);
}

static void DrawCheckbox(G::Graphics& g, float x, float cy, bool on) {
    float s = 32;
    G::GraphicsPath p;
    RoundPath(p, U(x), U(cy - s / 2), U(s), U(s), U(4));
    if (on) {
        G::SolidBrush fill(kText);
        g.FillPath(&fill, &p);
        Txt(g, L"\uE73E", g_iconFont, 21, G::FontStyleRegular, G::Color(255, 6, 31, 98), x, cy - s / 2, s, s,
            G::StringAlignmentCenter);
    } else {
        G::Pen pen(kText, U(3));
        g.DrawPath(&pen, &p);
    }
}

static void DrawRadio(G::Graphics& g, float x, float cy, bool on) {
    float s = 32;
    G::Pen pen(kText, U(3));
    g.DrawEllipse(&pen, U(x + 1.5f), U(cy - s / 2 + 1.5f), U(s - 3), U(s - 3));
    if (on) {
        G::SolidBrush dot(kText);
        g.FillEllipse(&dot, U(x + 9), U(cy - s / 2 + 9), U(s - 18), U(s - 18));
    }
}

// narrow = dentro del desplegable (más estrecho: letras e iconos un poco más pequeños).
static void DrawEntry(G::Graphics& g, const Entry& e, const Slot& sl, bool narrow) {
    const float x = sl.x, y = sl.y, w = sl.w, h = sl.h;
    const float cy = y + h / 2;
    const float labelSz = narrow ? 32.0f : 36.0f, detailSz = narrow ? 22.0f : 24.0f, valueSz = narrow ? 28.0f : 32.0f;
    if (e.kind == Kind::Info) {
        if (narrow) TxtWrap(g, e.label, kFontText, 24, kSub, x + 16, y, w - 32, h);
        else Txt(g, e.label, kFontText, 25, G::FontStyleRegular, kSub, x + 24, y, w - 48, h);
        return;
    }
    // Icono
    if (e.thumb) DrawThumb(g, x + 17, cy);
    else if (narrow) DrawIcon(g, e.icon, x + 8, y, 50, h, 32);
    else DrawIcon(g, e.icon, x + 24, y, 54, h, 40);

    const float lx = x + (narrow ? 70.0f : 108.0f);
    const float right = x + w - (narrow ? 16.0f : 26.0f);  // borde derecho para textos y controles

    switch (e.kind) {
        case Kind::Slider: {
            std::wstring val = e.on ? L"Silenciado" : Percent(e.value);
            float vw = MeasureU(g, val, kFontLight, valueSz, G::FontStyleRegular) + 6;
            Txt(g, e.label, kFontLight, labelSz, G::FontStyleRegular, kText, lx, cy - 46, right - lx - vw - 12, 56);
            Txt(g, val, kFontLight, valueSz, G::FontStyleRegular, e.on ? kAmber : kText, right - vw, cy - 46, vw, 56,
                G::StringAlignmentFar);
            float tx = lx, tw = right - lx - 6, ty = cy + 26;
            FillRoundU(g, tx, ty - 3, tw, 6, 3, kTrack);
            float v = std::max(0.0f, std::min(1.0f, e.value));
            if (v > 0.001f) FillRoundU(g, tx, ty - 3, tw * v, 6, 3, e.on ? kSub : kText);
            G::SolidBrush knob(e.on ? kSub : kText);
            g.FillEllipse(&knob, U(tx + tw * v - 11), U(ty - 11), U(22), U(22));
            break;
        }
        case Kind::Toggle:
        case Kind::Radio: {
            float textW = right - lx - 32 - 18;
            if (!e.detail.empty()) {
                Txt(g, e.label, kFontLight, labelSz, G::FontStyleRegular, kText, lx, cy - 44, textW, 54);
                Txt(g, e.detail, kFontText, detailSz, G::FontStyleRegular, kSub, lx, cy + 2, textW, 40);
            } else {
                Txt(g, e.label, kFontLight, labelSz, G::FontStyleRegular, kText, lx, y, textW, h);
            }
            if (e.kind == Kind::Toggle) DrawCheckbox(g, right - 32, cy, e.on);
            else DrawRadio(g, right - 32, cy, e.on);
            break;
        }
        case Kind::Choice: {
            float vw = MeasureU(g, e.detail, kFontLight, valueSz, G::FontStyleRegular) + 6;
            const float aw = 24;  // flechitas
            if (narrow) {  // en dos líneas: nombre arriba, "‹ valor ›" abajo
                Txt(g, e.label, kFontLight, labelSz, G::FontStyleRegular, kText, lx, cy - 44, right - lx, 54);
                Txt(g, L"\uE76B", g_iconFont, 16, G::FontStyleRegular, kSub, lx - 4, cy + 2, aw, 40,
                    G::StringAlignmentCenter);
                Txt(g, e.detail, kFontLight, valueSz, G::FontStyleRegular, kText, lx + aw, cy + 2, vw, 40,
                    G::StringAlignmentCenter);
                Txt(g, L"\uE76C", g_iconFont, 16, G::FontStyleRegular, kSub, lx + aw + vw, cy + 2, aw, 40,
                    G::StringAlignmentCenter);
            } else {
                Txt(g, e.label, kFontLight, labelSz, G::FontStyleRegular, kText, lx, y, right - lx - vw - 2 * aw - 24, h);
                Txt(g, L"\uE76B", g_iconFont, 18, G::FontStyleRegular, kSub, right - vw - 2 * aw, y, aw, h,
                    G::StringAlignmentCenter);
                Txt(g, e.detail, kFontLight, valueSz, G::FontStyleRegular, kText, right - vw - aw, y, vw, h,
                    G::StringAlignmentCenter);
                Txt(g, L"\uE76C", g_iconFont, 18, G::FontStyleRegular, kSub, right - aw, y, aw, h,
                    G::StringAlignmentCenter);
            }
            break;
        }
        case Kind::Submenu:
        case Kind::Action:
        default: {
            float textW = right - lx;
            if (!e.detail.empty()) {
                Txt(g, e.label, kFontLight, labelSz, G::FontStyleRegular, kText, lx, cy - 44, textW, 54);
                Txt(g, e.detail, kFontText, detailSz, G::FontStyleRegular, kSub, lx, cy + 2, textW, 40);
            } else {
                Txt(g, e.label, kFontLight, labelSz, G::FontStyleRegular, kText, lx, y, textW, h);
            }
            break;
        }
    }
}

// ===========================================================================
// Dibujo: pie (usuario, mando, batería, hora) y botones
// ===========================================================================
static void DrawAvatar(G::Graphics& g, float x, float cy, float s) {
    G::GraphicsPath circle;
    circle.AddEllipse(U(x), U(cy - s / 2), U(s), U(s));
    if (g_avatar) {
        G::Region old;
        g.GetClip(&old);
        g.SetClip(&circle, G::CombineModeIntersect);
        g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
        g.DrawImage(g_avatar.get(), G::RectF(U(x), U(cy - s / 2), U(s), U(s)));
        g.SetClip(&old);
        return;
    }
    G::SolidBrush b(kAvatarBg);
    g.FillPath(&b, &circle);
    std::wstring initial = g_userName.empty() ? L"?" : g_userName.substr(0, 1);
    CharUpperBuffW(&initial[0], 1);
    Txt(g, initial, kFontText, 24, G::FontStyleBold, kText, x, cy - s / 2, s, s, G::StringAlignmentCenter);
}

// Pila estilo PS4: tres rayitas.
static float DrawBatteryIcon(G::Graphics& g, float right, float cy) {
    int pct = 0;
    bool charging = false, full = false;
    if (!input::Battery(pct, charging, full)) return right;
    int bars = full || pct > 66 ? 3 : (pct > 33 ? 2 : (pct > 10 ? 1 : 0));
    G::Color col = charging || full ? kGreen : (bars == 0 ? kRed : kText);
    float bw = 36, bh = 18, x = right - bw - 4;
    G::Pen pen(col, U(2.2f));
    g.DrawRectangle(&pen, U(x), U(cy - bh / 2), U(bw), U(bh));
    G::SolidBrush b(col);
    g.FillRectangle(&b, U(x + bw), U(cy - 4), U(4), U(8));
    for (int i = 0; i < bars; ++i) g.FillRectangle(&b, U(x + 4 + i * 10.5f), U(cy - bh / 2 + 4), U(8.5f), U(bh - 8));
    return x - 14;
}

static void DrawFooter(G::Graphics& g) {
    const float line = FooterLineU();
    G::SolidBrush lb(kLine);
    g.FillRectangle(&lb, U(21), U(line), U(991), U(2));
    const float cy = g_Hu - 64;

    DrawAvatar(g, 46, cy, 46);
    Txt(g, g_userName, kFontText, 27, G::FontStyleRegular, kText, 108, cy - 24, 420, 48);

    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t clock[16];
    swprintf(clock, 16, L"%02d:%02d", t.wHour, t.wMinute);
    float cw = MeasureU(g, clock, kFontText, 27, G::FontStyleRegular) + 6;
    Txt(g, clock, kFontText, 27, G::FontStyleRegular, kText, 1012 - cw, cy - 24, cw, 48, G::StringAlignmentFar);

    float x = 1012 - cw - 22;
    x = DrawBatteryIcon(g, x, cy);
    if (input::AnyConnected()) {
        Txt(g, L"\uE7FC", g_iconFont, 30, G::FontStyleRegular, kText, x - 40, cy - 24, 40, 48,
            G::StringAlignmentCenter);
        x -= 52;
    } else {
        std::wstring s = L"Sin mando";
        float sw = MeasureU(g, s, kFontText, 24, G::FontStyleRegular) + 6;
        Txt(g, s, kFontText, 24, G::FontStyleRegular, kSub, x - sw, cy - 24, sw, 48, G::StringAlignmentFar);
        x -= sw + 12;
    }
    if (blocker::Enabled())
        Txt(g, L"\uE72E", g_iconFont, 24, G::FontStyleRegular, kSub, x - 34, cy - 24, 34, 48,
            G::StringAlignmentCenter);
}

// Botones que valen aquí, alineados a la derecha encima del pie.
static void DrawHints(G::Graphics& g, Screen& s) {
    std::vector<std::pair<std::wstring, std::wstring>> hints;
    bool root = g_stack.size() == 1;
    if (s.main && s.focus == 0) {
        if (HasSelectable(s.fly)) hints.push_back({L"\u2715", L"Entrar"});
        hints.push_back({L"\u25CB", L"Cerrar"});
    } else {
        auto& list = ActiveList(s);
        int sel = ActiveSel(s);
        const Entry* cur = (sel >= 0 && sel < static_cast<int>(list.size()) && Selectable(list[sel])) ? &list[sel] : nullptr;
        if (cur) {
            if (cur->kind == Kind::Slider) {
                hints.push_back({L"\u25C0\u25B6", L"Ajustar"});
                hints.push_back({L"\u2715", cur->on ? L"Activar" : L"Silenciar"});
            } else if (cur->kind == Kind::Choice) {
                hints.push_back({L"\u25C0\u25B6", L"Cambiar"});
            } else {
                hints.push_back({L"\u2715", L"Elegir"});
            }
            if (cur->square) hints.push_back({L"\u25A1", cur->squareText});
        }
        hints.push_back({L"\u25CB", root && !s.main ? L"Cerrar" : L"Atrás"});
    }

    const float size = 24, cy = FooterLineU() - 40;
    float total = 0;
    std::vector<std::pair<float, float>> widths;
    for (const auto& h : hints) {
        float sw = MeasureU(g, h.first, kFontSym, size, G::FontStyleRegular);
        float ww = MeasureU(g, h.second, kFontText, size, G::FontStyleRegular);
        widths.push_back({sw, ww});
        total += sw + 2 + ww + 26;
    }
    float x = 1012 - total + 26;
    for (size_t i = 0; i < hints.size(); ++i) {
        Txt(g, hints[i].first, kFontSym, size, G::FontStyleRegular, kText, x, cy - 20, widths[i].first + 4, 40);
        x += widths[i].first + 2;
        Txt(g, hints[i].second, kFontText, size, G::FontStyleRegular, kSub, x, cy - 20, widths[i].second + 6, 40);
        x += widths[i].second + 26;
    }
}

// ===========================================================================
// Dibujo del panel completo (sin el marco de selección)
//   g_base:  todo menos el desplegable (sirve para animarlo)
//   g_cache: todo
// ===========================================================================
static std::vector<uint32_t> g_base;

static void Setup(G::Graphics& g) {
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
    g.SetTextRenderingHint(G::TextRenderingHintAntiAliasGridFit);
}

// Caja del desplegable con su flechita apuntando a la opción de la izquierda.
static void DrawFlyout(G::Graphics& g, Screen& s) {
    if (g_flyBox.h <= 0) return;
    const float x = g_flyBox.x, y = g_flyBox.y, w = g_flyBox.w, h = g_flyBox.h, py = g_flyPointY;
    G::GraphicsPath box;
    RoundPath(box, U(x), U(y), U(w), U(h), U(12));
    G::SolidBrush fill(kFlyBg);
    g.FillPath(&fill, &box);
    G::Pen border(kFlyLine, U(2));
    g.DrawPath(&border, &box);
    // Flechita
    G::PointF tri[3] = {G::PointF(U(x + 1.5f), U(py - 15)), G::PointF(U(x - 14), U(py)), G::PointF(U(x + 1.5f), U(py + 15))};
    g.FillPolygon(&fill, tri, 3);
    g.DrawLine(&border, tri[0], tri[1]);
    g.DrawLine(&border, tri[1], tri[2]);
    G::Pen cover(kFlyBg, U(3));
    g.DrawLine(&cover, G::PointF(U(x + 1), U(py - 13)), G::PointF(U(x + 1), U(py + 13)));

    G::Region old;
    g.GetClip(&old);
    g.SetClip(G::RectF(U(x + 2), U(y + 2), U(w - 4), U(h - 4)));
    for (size_t i = 0; i < s.fly.size() && i < g_fslots.size(); ++i) {
        const Slot& sl = g_fslots[i];
        if (sl.y + sl.h < y || sl.y > y + h) continue;
        DrawEntry(g, s.fly[i], sl, true);
    }
    g.SetClip(&old);
    if (g_fMoreAbove)
        Txt(g, L"\uE70E", g_iconFont, 18, G::FontStyleRegular, kSub, x + w / 2 - 20, y + 2, 40, 16, G::StringAlignmentCenter);
    if (g_fMoreBelow)
        Txt(g, L"\uE70D", g_iconFont, 18, G::FontStyleRegular, kSub, x + w / 2 - 20, y + h - 18, 40, 16,
            G::StringAlignmentCenter);
}

static void RenderContent() {
    if (g_stack.empty() || g_w <= 0 || g_h <= 0) return;
    const size_t px = static_cast<size_t>(g_w) * g_h;
    if (g_cache.size() != px) g_cache.assign(px, 0);
    if (g_base.size() != px) g_base.assign(px, 0);
    Screen& s = g_stack.back();
    {
        G::Bitmap bmp(g_w, g_h, g_w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(g_base.data()));
        G::Graphics g(&bmp);
        Setup(g);
        g.Clear(G::Color(0, 0, 0, 0));

        // Fondo azul, borde oscuro y sombra suave hacia el juego
        G::SolidBrush bg(kBg);
        g.FillRectangle(&bg, 0.0f, 0.0f, U(kPanelU), static_cast<float>(g_h));
        G::SolidBrush edge(kEdge);
        g.FillRectangle(&edge, U(kPanelU - 3), 0.0f, U(3), static_cast<float>(g_h));
        // El degradado es un poco más largo que la zona pintada y "en espejo":
        // así el último píxel no vuelve a empezar oscuro (eso hacía una línea).
        G::LinearGradientBrush shadow(G::PointF(U(kPanelU) - 1, 0), G::PointF(U(kPanelU + kShadowU) + 2, 0),
                                      G::Color(120, 0, 0, 0), G::Color(0, 0, 0, 0));
        shadow.SetWrapMode(G::WrapModeTileFlipXY);
        g.FillRectangle(&shadow, U(kPanelU), 0.0f, U(kShadowU), static_cast<float>(g_h));

        float before = s.scroll, fbefore = s.fscroll;
        Layout(s);
        if (std::fabs(before - s.scroll) > 0.5f || std::fabs(fbefore - s.fscroll) > 0.5f) g_snapSel = true;

        // Título (y de dónde vienes, si estás más adentro)
        Txt(g, s.title, kFontLight, 54, G::FontStyleRegular, kText, 52, 28, 640, 74);
        if (g_stack.size() > 2) {
            std::wstring crumb;
            for (size_t i = 0; i + 1 < g_stack.size(); ++i) crumb += (i ? L"  ›  " : L"") + g_stack[i].title;
            Txt(g, crumb, kFontText, 23, G::FontStyleRegular, kSub, 640, 28, 372, 74, G::StringAlignmentFar);
        }
        G::SolidBrush lb(kLine);
        g.FillRectangle(&lb, U(21), U(106), U(991), U(2));

        // Opciones
        G::Region old;
        g.GetClip(&old);
        g.SetClip(G::RectF(0, U(kListTopU - 6), U(kPanelU), U(ListBottomU() - kListTopU + 12)));
        if (s.main && s.focus == 1 && s.sel >= 0 && s.sel < static_cast<int>(g_slots.size())) {
            const Slot& sl = g_slots[s.sel];  // la opción cuyo desplegable estás usando
            FillRoundU(g, sl.x, sl.y, sl.w, sl.h, 9, kHeld);
        }
        for (size_t i = 0; i < s.entries.size() && i < g_slots.size(); ++i) {
            const Slot& sl = g_slots[i];
            if (sl.y + sl.h < kListTopU - 8 || sl.y > ListBottomU() + 8) continue;
            DrawEntry(g, s.entries[i], sl, false);
        }
        g.SetClip(&old);
        float arrowX = s.main ? kLeftX + kLeftW / 2 : kPanelU / 2;
        if (g_moreAbove)
            Txt(g, L"\uE70E", g_iconFont, 20, G::FontStyleRegular, kSub, arrowX - 20, kListTopU - 20, 40, 18,
                G::StringAlignmentCenter);
        if (g_moreBelow)
            Txt(g, L"\uE70D", g_iconFont, 20, G::FontStyleRegular, kSub, arrowX - 20, ListBottomU() + 4, 40, 18,
                G::StringAlignmentCenter);

        // Aviso temporal o botones
        if (!g_toast.empty() && GetTickCount64() < g_toastUntil) {
            float ty = ListBottomU() + 26, th = FooterLineU() - 20 - ty;
            G::GraphicsPath p;
            RoundPath(p, U(46), U(ty), U(969), U(th), U(10));
            G::SolidBrush tb(kToastBg);
            g.FillPath(&tb, &p);
            G::Pen tp(kToastLine, U(2));
            g.DrawPath(&tp, &p);
            Txt(g, g_toast, kFontText, 27, G::FontStyleRegular, kText, 74, ty, 913, th);
        } else {
            DrawHints(g, s);
        }
        DrawFooter(g);
        G::Status st = g.GetLastStatus();
        if (st != G::Ok) Logf(L"Aviso: GDI+ devolvio el estado %d al dibujar", static_cast<int>(st));
    }
    memcpy(g_cache.data(), g_base.data(), px * 4);
    if (s.main) {
        G::Bitmap bmp(g_w, g_h, g_w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(g_cache.data()));
        G::Graphics g(&bmp);
        Setup(g);
        DrawFlyout(g, s);
    }
}

// Zona del desplegable en píxeles (con la flechita), para animarlo.
static RECT FlyRectPx() {
    RECT r = {0, 0, 0, 0};
    if (g_flyBox.h <= 0) return r;
    r.left = std::max(0, static_cast<int>(U(g_flyBox.x - 18)));
    r.top = std::max(0, static_cast<int>(U(g_flyBox.y - 2)));
    r.right = std::min(g_w, static_cast<int>(std::ceil(U(g_flyBox.x + g_flyBox.w + 3))));
    r.bottom = std::min(g_h, static_cast<int>(std::ceil(U(g_flyBox.y + g_flyBox.h + 3))));
    return r;
}

// ===========================================================================
// Marco de selección (se dibuja aparte para poder animarlo barato)
// ===========================================================================
static G::RectF SelTargetPx() {
    if (g_stack.empty()) return G::RectF(0, 0, 0, 0);
    Screen& s = g_stack.back();
    bool fly = s.main && s.focus == 1;
    const auto& list = fly ? s.fly : s.entries;
    const auto& slots = fly ? g_fslots : g_slots;
    int sel = fly ? s.fsel : s.sel;
    if (sel < 0 || sel >= static_cast<int>(slots.size()) || sel >= static_cast<int>(list.size()) ||
        !Selectable(list[sel]))
        return G::RectF(0, 0, 0, 0);
    const Slot& sl = slots[sel];
    return G::RectF(U(sl.x), U(sl.y), U(sl.w), U(sl.h));
}

static G::RectF CurrentSel(ULONGLONG now) {
    if (!g_selAt) return g_selTo;
    float t = static_cast<float>(now - g_selAt) / kSelMs;
    if (t >= 1) {
        g_selAt = 0;
        return g_selTo;
    }
    float e = EaseOut(t);
    return G::RectF(g_selFrom.X + (g_selTo.X - g_selFrom.X) * e, g_selFrom.Y + (g_selTo.Y - g_selFrom.Y) * e,
                    g_selFrom.Width + (g_selTo.Width - g_selFrom.Width) * e,
                    g_selFrom.Height + (g_selTo.Height - g_selFrom.Height) * e);
}

static void UpdateSelTarget(bool snap, ULONGLONG now) {
    G::RectF t = SelTargetPx();
    if (snap || !g_selHave || g_selTo.Width <= 0 || t.Width <= 0) {
        g_selFrom = g_selTo = t;
        g_selAt = 0;
        g_selHave = true;
        return;
    }
    if (t.Equals(g_selTo)) return;
    g_selFrom = CurrentSel(now);
    g_selTo = t;
    g_selAt = now;
}

static RECT OutlineBounds(const G::RectF& r) {
    RECT rc = {0, 0, 0, 0};
    if (r.Width <= 0) return rc;
    float m = U(11) + 3;
    rc.left = std::max(0, static_cast<int>(std::floor(r.X - m)));
    rc.top = std::max(0, static_cast<int>(std::floor(r.Y - m)));
    rc.right = std::min(g_w, static_cast<int>(std::ceil(r.X + r.Width + m)));
    rc.bottom = std::min(g_h, static_cast<int>(std::ceil(r.Y + r.Height + m)));
    return rc;
}

// Marco blanco con brillo que "respira"; alphaMul sirve para la transición.
static RECT DrawOutline(G::Graphics& g, G::RectF r, float alphaMul, ULONGLONG now) {
    RECT bounds = OutlineBounds(r);
    if (r.Width <= 0 || alphaMul <= 0.01f) return bounds;
    float pulse = 0.5f + 0.5f * std::sin(6.2831853f * static_cast<float>((now - g_pulseT0) % kPulseMs) / kPulseMs);
    if (g_popAt && now - g_popAt < kPopMs) {
        float p = static_cast<float>(now - g_popAt) / kPopMs;
        float sh = 0.035f * std::sin(3.1415926f * p);
        r.Inflate(-r.Width * sh / 2, -r.Height * sh / 2);
    }
    const float radius = U(9);
    const int glowAlpha[3] = {64, 30, 12};
    for (int i = 3; i >= 1; --i) {
        G::RectF gr = r;
        gr.Inflate(U(2.6f * i), U(2.6f * i));
        G::GraphicsPath p;
        RoundPath(p, gr.X, gr.Y, gr.Width, gr.Height, radius + U(2.6f * i));
        int a = static_cast<int>(glowAlpha[i - 1] * (0.45f + 0.55f * pulse) * alphaMul);
        G::Pen pen(G::Color(static_cast<BYTE>(std::min(255, a)), 225, 235, 255), U(2.6f));
        g.DrawPath(&pen, &p);
    }
    float sw = U(4.5f);
    G::RectF sr = r;
    sr.Inflate(-sw / 2, -sw / 2);
    G::GraphicsPath p;
    RoundPath(p, sr.X, sr.Y, sr.Width, sr.Height, radius - sw / 2);
    int a = static_cast<int>(255 * (0.84f + 0.16f * pulse) * alphaMul);
    G::Pen pen(G::Color(static_cast<BYTE>(std::min(255, a)), 255, 255, 255), sw);
    g.DrawPath(&pen, &p);
    return bounds;
}

// ===========================================================================
// Superficie, composición y ventana del panel
// ===========================================================================
static void EnsureSurface(int w, int h) {
    if (g_memDC && w == g_w && h == g_h) return;
    if (g_memDC) {
        SelectObject(g_memDC, g_oldBmp);
        DeleteObject(g_dib);
        DeleteDC(g_memDC);
        g_memDC = nullptr;
    }
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    g_memDC = CreateCompatibleDC(nullptr);
    void* bits = nullptr;
    g_dib = CreateDIBSection(g_memDC, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!g_dib) Logf(L"ERROR: no se pudo crear la imagen del panel (%dx%d)", w, h);
    g_bits = static_cast<uint32_t*>(bits);
    g_oldBmp = SelectObject(g_memDC, g_dib);
    g_w = w;
    g_h = h;
    g_cache.assign(static_cast<size_t>(w) * h, 0);
    g_prev.clear();
    g_outlineRc = RECT{0, 0, 0, 0};
}

static void ReleaseSurface() {
    if (!g_memDC) return;
    SelectObject(g_memDC, g_oldBmp);
    DeleteObject(g_dib);
    DeleteDC(g_memDC);
    g_memDC = nullptr;
    g_bits = nullptr;
}

static int g_presentFailures = 0;

static void Present(BYTE alpha, int offsetX) {
    if (!g_memDC || !g_overlay) return;
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
    POINT dst = {g_monitor.left + offsetX, g_monitor.top};
    SIZE size = {g_w, g_h};
    POINT src = {0, 0};
    if (!UpdateLayeredWindow(g_overlay, nullptr, &dst, &size, g_memDC, &src, 0, &bf, ULW_ALPHA)) {
        if (g_presentFailures++ < 5)
            Logf(L"ERROR: Windows no dejo dibujar el panel (error %lu)", GetLastError());
    }
}

// Solo actualiza un trozo (el marco): mucho más barato que todo el panel.
static void PresentDirty(const RECT& r) {
    if (!g_memDC || !g_overlay) return;
    if (r.right <= r.left || r.bottom <= r.top) return;
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    SIZE size = {g_w, g_h};
    POINT src = {0, 0};
    UPDATELAYEREDWINDOWINFO info = {};
    info.cbSize = sizeof(info);
    info.hdcSrc = g_memDC;
    info.pptSrc = &src;
    info.psize = &size;
    info.pblend = &bf;
    info.dwFlags = ULW_ALPHA;
    info.prcDirty = &r;
    if (!UpdateLayeredWindowIndirect(g_overlay, &info)) Present(255, 0);
}

static inline uint32_t Mix(uint32_t a, uint32_t b, uint32_t t);

// Un trozo del panel que aparece deslizándose desde la izquierda (opciones al abrir,
// el desplegable al cambiar de opción).
struct Band {
    RECT rc;
    ULONGLONG start, dur;
    float dxU;
    bool fly;  // es el desplegable (si sale otro, el anterior se quita)
};
static std::vector<Band> g_bands;
static ULONGLONG g_outlineFrom = 0, g_outlineDur = 0;  // el marco aparece poco a poco al abrir

static bool BandsActive(ULONGLONG now) {
    for (const auto& b : g_bands)
        if (now < b.start + b.dur) return true;
    return false;
}

static void AddBand(RECT rc, ULONGLONG start, ULONGLONG dur, float dxU, bool fly = false) {
    if (fly)
        g_bands.erase(std::remove_if(g_bands.begin(), g_bands.end(), [](const Band& b) { return b.fly; }),
                      g_bands.end());
    rc.left = std::max(0L, rc.left);
    rc.top = std::max(0L, rc.top);
    rc.right = std::min(static_cast<LONG>(g_w), rc.right);
    rc.bottom = std::min(static_cast<LONG>(g_h), rc.bottom);
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    g_bands.push_back(Band{rc, start, dur, dxU, fly});
}

static RECT SlotRectPx(const Slot& sl, float padU) {
    RECT r;
    r.left = static_cast<LONG>(std::floor(U(sl.x - padU)));
    r.top = static_cast<LONG>(std::floor(U(sl.y - padU)));
    r.right = static_cast<LONG>(std::ceil(U(sl.x + sl.w + padU)));
    r.bottom = static_cast<LONG>(std::ceil(U(sl.y + sl.h + padU)));
    return r;
}

static void ApplyBands(ULONGLONG now) {
    if (g_base.size() != g_cache.size()) return;
    for (const auto& b : g_bands) {
        float p = now <= b.start ? 0.0f : std::min(1.0f, static_cast<float>(now - b.start) / b.dur);
        if (p >= 1) continue;
        float e = EaseOut(p);
        uint32_t a = static_cast<uint32_t>(e * 256);
        int dx = static_cast<int>(std::lround((1 - e) * U(b.dxU)));  // empieza más a la izquierda
        for (int y = b.rc.top; y < b.rc.bottom; ++y) {
            const uint32_t* base = g_base.data() + static_cast<size_t>(y) * g_w;
            const uint32_t* full = g_cache.data() + static_cast<size_t>(y) * g_w;
            uint32_t* out = g_bits + static_cast<size_t>(y) * g_w;
            for (int x = b.rc.left; x < b.rc.right; ++x) {
                int xs = x + dx;
                uint32_t c = xs < b.rc.right ? full[xs] : base[x];
                out[x] = Mix(base[x], c, a);
            }
        }
    }
}

static float OutlineAlpha(ULONGLONG now) {
    if (!g_outlineDur) return 1.0f;
    if (now <= g_outlineFrom) return 0.0f;
    float t = static_cast<float>(now - g_outlineFrom) / g_outlineDur;
    if (t >= 1) {
        g_outlineDur = 0;
        return 1.0f;
    }
    return EaseOut(t);
}

// Monta la imagen completa. shiftPx > 0 = todo el panel corrido a la izquierda
// (para que entre y salga deslizándose sin mover la ventana).
static void ComposeFull(ULONGLONG now, int shiftPx = 0) {
    if (!g_bits || g_cache.empty()) return;
    memcpy(g_bits, g_cache.data(), g_cache.size() * 4);
    ApplyBands(now);
    {
        G::Bitmap bmp(g_w, g_h, g_w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(g_bits));
        G::Graphics g(&bmp);
        g.SetSmoothingMode(G::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
        g_outlineRc = DrawOutline(g, CurrentSel(now), OutlineAlpha(now), now);
    }
    if (shiftPx > 0) {
        shiftPx = std::min(shiftPx, g_w);
        for (int y = 0; y < g_h; ++y) {
            uint32_t* row = g_bits + static_cast<size_t>(y) * g_w;
            memmove(row, row + shiftPx, static_cast<size_t>(g_w - shiftPx) * 4);
            memset(row + (g_w - shiftPx), 0, static_cast<size_t>(shiftPx) * 4);
        }
    }
}

static void RestoreRect(const RECT& r) {
    for (int y = r.top; y < r.bottom; ++y)
        memcpy(g_bits + static_cast<size_t>(y) * g_w + r.left, g_cache.data() + static_cast<size_t>(y) * g_w + r.left,
               static_cast<size_t>(r.right - r.left) * 4);
}

static float OutlineAlpha(ULONGLONG now);

static RECT ComposeSel(ULONGLONG now) {
    RECT dirty = {0, 0, 0, 0};
    if (!g_bits || g_cache.empty()) return dirty;
    G::RectF cur = CurrentSel(now);
    RECT nr = OutlineBounds(cur);
    RECT old = g_outlineRc;
    UnionRect(&dirty, &old, &nr);
    if (IsRectEmpty(&dirty)) return dirty;
    RestoreRect(dirty);
    G::Bitmap bmp(g_w, g_h, g_w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(g_bits));
    G::Graphics g(&bmp);
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
    g.SetClip(G::Rect(dirty.left, dirty.top, dirty.right - dirty.left, dirty.bottom - dirty.top));
    g_outlineRc = DrawOutline(g, cur, OutlineAlpha(now), now);
    return dirty;
}

inline uint32_t Mix(uint32_t a, uint32_t b, uint32_t t) {  // t de 0 a 256
    uint32_t it = 256 - t;
    uint32_t rb = ((((a & 0x00FF00FFu) * it) + ((b & 0x00FF00FFu) * t)) >> 8) & 0x00FF00FFu;
    uint32_t ag = (((((a >> 8) & 0x00FF00FFu) * it) + (((b >> 8) & 0x00FF00FFu) * t)) >> 8) & 0x00FF00FFu;
    return rb | (ag << 8);
}

static uint32_t BgPixel() {  // el azul del fondo, ya premultiplicado
    uint32_t a = kBg.GetA();
    uint32_t r = (kBg.GetR() * a + 127) / 255, gg = (kBg.GetG() * a + 127) / 255, b = (kBg.GetB() * a + 127) / 255;
    return (a << 24) | (r << 16) | (gg << 8) | b;
}

// Una imagen de la transición: la pantalla vieja se va y la nueva entra deslizándose.
static void BlendFrame(float t, ULONGLONG now) {
    if (!g_bits || g_prev.size() != g_cache.size()) return;
    float e = EaseOut(t);
    int dx = static_cast<int>(U(56));
    int offOld = static_cast<int>(std::lround(-g_transDir * dx * e));
    int offNew = static_cast<int>(std::lround(g_transDir * dx * (1 - e)));
    uint32_t a = static_cast<uint32_t>(e * 256);
    int contentRight = std::min(g_w, static_cast<int>(U(kPanelU - 4)));
    int footerTop = std::min(g_h, static_cast<int>(U(FooterLineU() - 4)));
    uint32_t bg = BgPixel();
    for (int y = 0; y < g_h; ++y) {
        const uint32_t* po = g_prev.data() + static_cast<size_t>(y) * g_w;
        const uint32_t* pn = g_cache.data() + static_cast<size_t>(y) * g_w;
        uint32_t* out = g_bits + static_cast<size_t>(y) * g_w;
        if (y < footerTop) {
            for (int x = 0; x < contentRight; ++x) {
                int xo = x - offOld, xn = x - offNew;
                uint32_t o = (xo >= 0 && xo < contentRight) ? po[xo] : bg;
                uint32_t n = (xn >= 0 && xn < contentRight) ? pn[xn] : bg;
                out[x] = Mix(o, n, a);
            }
        } else {
            for (int x = 0; x < contentRight; ++x) out[x] = Mix(po[x], pn[x], a);
        }
        if (contentRight < g_w) memcpy(out + contentRight, pn + contentRight, static_cast<size_t>(g_w - contentRight) * 4);
    }
    G::Bitmap bmp(g_w, g_h, g_w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(g_bits));
    G::Graphics g(&bmp);
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
    G::RectF r = g_selTo;
    r.X += static_cast<float>(offNew);
    g_outlineRc = DrawOutline(g, r, e, now);
}

// ===========================================================================
// Imágenes de prueba del panel (para revisar el diseño)
// ===========================================================================
static bool PngEncoder(CLSID* out) {
    UINT num = 0, size = 0;
    if (G::GetImageEncodersSize(&num, &size) != G::Ok || size == 0) return false;
    std::vector<BYTE> buf(size);
    auto* info = reinterpret_cast<G::ImageCodecInfo*>(buf.data());
    if (G::GetImageEncoders(num, size, info) != G::Ok) return false;
    for (UINT i = 0; i < num; ++i)
        if (wcscmp(info[i].MimeType, L"image/png") == 0) {
            *out = info[i].Clsid;
            return true;
        }
    return false;
}

static void MaybeSaveView() {
    if (!kSaveViews || g_stack.empty() || !g_bits || g_viewCount >= 20 || g_exeDir.empty()) return;
    const Screen& cur = g_stack.back();
    std::wstring title = cur.title;
    if (cur.main) title += L" > " + g_flyKey + (cur.focus ? L" (dentro)" : L"");
    if (std::find(g_viewsDone.begin(), g_viewsDone.end(), title) != g_viewsDone.end()) return;
    g_viewsDone.push_back(title);
    CLSID png;
    if (!PngEncoder(&png)) return;
    wchar_t name[64];
    swprintf(name, 64, L"PSMenu-vista-%02d.png", ++g_viewCount);
    std::wstring path = g_exeDir + L"\\" + name;
    G::Bitmap bmp(g_w, g_h, g_w * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(g_bits));
    G::Status st = bmp.Save(path.c_str(), &png, nullptr);
    LogLine(std::wstring(L"Vista guardada: ") + name + L" = " + title + (st == G::Ok ? L"" : L" (FALLO)"));
}

// ===========================================================================
// Usuario de Windows (nombre y foto) e icono del juego
// ===========================================================================
static std::unique_ptr<G::Bitmap> CopyBitmap(G::Bitmap* src, int size) {
    if (!src || src->GetLastStatus() != G::Ok || src->GetWidth() == 0) return nullptr;
    auto out = std::make_unique<G::Bitmap>(size, size, PixelFormat32bppPARGB);
    G::Graphics g(out.get());
    g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
    g.Clear(G::Color(0, 0, 0, 0));
    g.DrawImage(src, G::Rect(0, 0, size, size));
    return out;
}

static void LoadUserInfo() {
    wchar_t buf[256];
    ULONG n = 256;
    if (GetUserNameExW(NameDisplay, buf, &n) && buf[0]) g_userName = buf;
    if (g_userName.empty()) {
        DWORD m = 256;
        if (GetUserNameW(buf, &m)) g_userName = buf;
        if (!g_userName.empty()) CharUpperBuffW(&g_userName[0], 1);
    }

    // Foto de la cuenta: Windows guarda su ruta en el registro, bajo el SID del usuario.
    HANDLE token = nullptr;
    std::wstring sid;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        DWORD len = 0;
        GetTokenInformation(token, TokenUser, nullptr, 0, &len);
        std::vector<BYTE> tu(len ? len : 1);
        if (len && GetTokenInformation(token, TokenUser, tu.data(), len, &len)) {
            LPWSTR s = nullptr;
            if (ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(tu.data())->User.Sid, &s) && s) {
                sid = s;
                LocalFree(s);
            }
        }
        CloseHandle(token);
    }
    if (!sid.empty()) {
        std::wstring key = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AccountPicture\\Users\\" + sid;
        const wchar_t* values[] = {L"Image192", L"Image208", L"Image240", L"Image96", L"Image448"};
        for (const wchar_t* v : values) {
            wchar_t path[MAX_PATH] = L"";
            DWORD bytes = sizeof(path);
            if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), v, RRF_RT_REG_SZ, nullptr, path, &bytes) != ERROR_SUCCESS)
                continue;
            if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) continue;
            std::unique_ptr<G::Bitmap> src(G::Bitmap::FromFile(path));
            g_avatar = CopyBitmap(src.get(), 128);
            if (g_avatar) break;
        }
    }
    LogLine(L"Usuario: " + g_userName + (g_avatar ? L" (con foto)" : L" (sin foto)"));
}

static std::unique_ptr<G::Bitmap> IconToBitmap(HICON icon) {
    ICONINFO ii = {};
    if (!GetIconInfo(icon, &ii)) return nullptr;
    std::unique_ptr<G::Bitmap> out;
    if (ii.hbmColor) {
        BITMAP bm = {};
        GetObject(ii.hbmColor, sizeof(bm), &bm);
        int w = bm.bmWidth, h = bm.bmHeight;
        if (w > 0 && h > 0 && w <= 512 && h <= 512) {
            std::vector<uint32_t> px(static_cast<size_t>(w) * h), mask(static_cast<size_t>(w) * h);
            BITMAPINFO bi = {};
            bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
            bi.bmiHeader.biWidth = w;
            bi.bmiHeader.biHeight = -h;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            HDC dc = GetDC(nullptr);
            bool ok = GetDIBits(dc, ii.hbmColor, 0, h, px.data(), &bi, DIB_RGB_COLORS) == h;
            bool hasAlpha = false;
            for (uint32_t p : px)
                if (p >> 24) {
                    hasAlpha = true;
                    break;
                }
            if (ok && !hasAlpha && ii.hbmMask && GetDIBits(dc, ii.hbmMask, 0, h, mask.data(), &bi, DIB_RGB_COLORS) == h) {
                for (size_t i = 0; i < px.size(); ++i) px[i] = (px[i] & 0x00FFFFFFu) | ((mask[i] & 0xFFFFFFu) ? 0 : 0xFF000000u);
            }
            ReleaseDC(nullptr, dc);
            if (ok) {
                out = std::make_unique<G::Bitmap>(w, h, PixelFormat32bppARGB);
                G::BitmapData d;
                G::Rect r(0, 0, w, h);
                if (out->LockBits(&r, G::ImageLockModeWrite, PixelFormat32bppARGB, &d) == G::Ok) {
                    for (int y = 0; y < h; ++y)
                        memcpy(static_cast<BYTE*>(d.Scan0) + static_cast<size_t>(y) * d.Stride,
                               px.data() + static_cast<size_t>(y) * w, static_cast<size_t>(w) * 4);
                    out->UnlockBits(&d);
                } else {
                    out.reset();
                }
            }
        }
        DeleteObject(ii.hbmColor);
    }
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    return out;
}

static void LoadGameIcon() {
    std::wstring path = HasGame() ? g_game.exePath : L"";
    if (path == g_gameIconPath) return;
    g_gameIconPath = path;
    g_gameIcon.reset();
    if (path.empty()) return;
    HICON big = nullptr;
    if (SHDefExtractIconW(path.c_str(), 0, 0, &big, nullptr, 128) == S_OK && big) {
        g_gameIcon = IconToBitmap(big);
        DestroyIcon(big);
    }
    if (!g_gameIcon) LogLine(L"Aviso: no se pudo sacar el icono de " + g_game.app);
}

// ===========================================================================
// Tamaño del panel según la pantalla y el ajuste de tamaño
// ===========================================================================
static void ApplyGeometry() {
    if (!g_mon) g_mon = MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(g_mon, &mi);
    g_monitor = mi.rcMonitor;
    int hpx = g_monitor.bottom - g_monitor.top;
    if (hpx <= 0) hpx = 1080;
    float k = hpx / 1080.0f * kSizeFactor[g_sizeIdx];
    if (std::fabs(k - g_k) > 0.0001f) {
        g_k = k;
        g_fonts.clear();
    }
    g_Hu = hpx / g_k;
    int w = static_cast<int>(std::ceil(U(kPanelU + kShadowU)));
    w = std::min(w, static_cast<int>(g_monitor.right - g_monitor.left));
    EnsureSurface(w, hpx);
    g_snapSel = true;
    g_transPending = g_trans = false;
    g_bands.clear();
    MarkDirty();
}

// ===========================================================================
// Abrir y cerrar
// ===========================================================================
static int PanelPx() { return std::min(g_w, static_cast<int>(std::ceil(U(kPanelU + kShadowU)))); }

// Al abrir: las opciones aparecen una detrás de otra, y luego el desplegable.
static void StartOpenBands(ULONGLONG now) {
    g_bands.clear();
    if (g_stack.empty()) return;
    Screen& s = g_stack.back();
    AddBand(RECT{0, static_cast<LONG>(U(20)), static_cast<LONG>(U(kPanelU - 4)), static_cast<LONG>(U(110))}, now + 40,
            kRowMs, 36);
    int row = 0;
    ULONGLONG selStart = now + 90;
    for (size_t i = 0; i < g_slots.size(); ++i) {
        const Slot& sl = g_slots[i];
        if (sl.y + sl.h < kListTopU - 8 || sl.y > ListBottomU() + 8) continue;
        ULONGLONG st = now + 90 + row * kRowDelay;
        if (static_cast<int>(i) == s.sel) selStart = st;
        AddBand(SlotRectPx(sl, 12), st, kRowMs, 44);
        ++row;
    }
    AddBand(FlyRectPx(), selStart + 90, kFlyMs + 60, 30, true);
    g_outlineFrom = selStart + 60;
    g_outlineDur = 220;
}

static void OpenMenu() {
    if (MenuVisible()) return;
    HWND fg = GetForegroundWindow();
    g_game = sys::Describe(fg);
    if (g_game.pid == GetCurrentProcessId()) g_game = sys::WindowInfo();
    g_mon = MonitorFromWindow(fg, MONITOR_DEFAULTTOPRIMARY);
    ApplyGeometry();
    LoadGameIcon();
    LoadCustomIcons();
    std::wstring report = snd::ReloadCustom(custom::SoundsFolder());
    if (!report.empty()) LogLine(L"Sonidos:" + report);

    g_stack.clear();
    Push(L"Menú rápido", BuildMain);
    // Como en la PS4: el cursor empieza en la casilla del juego.
    {
        Screen& s = g_stack.back();
        for (size_t i = 0; i < s.entries.size(); ++i)
            if (s.entries[i].thumb) s.sel = static_cast<int>(i);
        RebuildFly(s);
    }
    g_toast.clear();
    g_pendingKey.clear();
    g_afterClose = nullptr;

    ULONGLONG now = GetTickCount64();
    g_pulseT0 = now;
    g_popAt = 0;
    g_lastTimed = now;
    RenderContent();
    g_dirty = false;
    g_flyChanged = false;
    UpdateSelTarget(true, now);
    g_snapSel = false;
    StartOpenBands(now);
    ComposeFull(now, PanelPx());
    Logf(L"Menu abierto. Pantalla %ldx%ld, tamaño %ls. Delante: %ls", g_monitor.right - g_monitor.left,
         g_monitor.bottom - g_monitor.top, kSizeName[g_sizeIdx], g_game.app.c_str());

    blocker::SetMenuOpen(true);
    snd::Play(snd::Open);
    Present(255, 0);
    SetWindowPos(g_overlay, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    g_anim = Anim::Opening;
    g_animStart = now;
    g_lastFrame = now;
}

static void CloseMenu(bool sound) {
    if (!MenuVisible()) return;
    LogLine(L"Cerrando menu");
    blocker::SetMenuOpen(false);
    if (sound) snd::Play(snd::Close);
    g_anim = Anim::Closing;
    g_animStart = GetTickCount64();
    g_trans = g_transPending = false;
}

static bool g_bandsWere = false;
static ULONGLONG g_lastFlySound = 0;

static void TickAnimation(ULONGLONG now) {
    if (g_anim == Anim::Opening || g_anim == Anim::Closing) {
        bool opening = g_anim == Anim::Opening;
        float t = static_cast<float>(now - g_animStart) / (opening ? kOpenMs : kCloseMs);
        if (t >= 1) {
            if (opening) {
                g_anim = Anim::Shown;
                ComposeFull(now);
                Present(255, 0);
                g_lastFrame = now;
            } else {
                g_anim = Anim::Hidden;
                ShowWindow(g_overlay, SW_HIDE);
                g_bands.clear();
                g_hiddenAt = now;
                if (g_afterClose) g_afterCloseAt = now + 180;  // un respiro para que desaparezca del todo
            }
        } else {
            // El panel entra (o sale) deslizándose desde el borde izquierdo de la pantalla.
            float hidden = opening ? 1 - EaseOut(t) : EaseIn(t);
            ComposeFull(now, static_cast<int>(hidden * PanelPx()));
            BYTE alpha = opening ? 255 : static_cast<BYTE>(255 * std::min(1.0f, (1 - t) / 0.35f));
            Present(alpha, 0);
        }
    } else if (g_anim == Anim::Shown) {
        if (now - g_lastTopmost > 500) {
            g_lastTopmost = now;
            SetWindowPos(g_overlay, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        if (now - g_lastTimed > 1000) {  // hora, batería y listas que cambian solas
            g_lastTimed = now;
            if (!g_stack.empty() && !g_trans) {
                Screen& s = g_stack.back();
                if (s.live) Rebuild();
                else if (s.main) RebuildFly(s);  // el desplegable también se actualiza (volúmenes, apps...)
            }
            MarkDirty();
        }
        if (!g_toast.empty() && now >= g_toastUntil) {
            g_toast.clear();
            MarkDirty();
        }
        if (g_dirty && !g_trans) {
            bool trans = g_transPending;
            RenderContent();
            g_dirty = false;
            UpdateSelTarget(g_snapSel || trans, now);
            g_snapSel = false;
            if (g_flyChanged && !trans) {  // otra opción: el desplegable nuevo sale deslizándose
                AddBand(FlyRectPx(), now, kFlyMs, 30, true);
                if (now - g_lastFlySound > 140 && g_flyBox.h > 0) {
                    snd::Play(snd::Fly);
                    g_lastFlySound = now;
                }
            }
            g_flyChanged = false;
            if (trans) {
                g_transPending = false;
                g_trans = true;
                g_transAt = now;
                g_bands.clear();
            } else {
                ComposeFull(now);
                Present(255, 0);
                if (!BandsActive(now)) MaybeSaveView();
            }
            g_lastFrame = now;
        }
        if (g_trans) {
            float t = static_cast<float>(now - g_transAt) / kTransMs;
            if (t >= 1) {
                g_trans = false;
                ComposeFull(now);
                MaybeSaveView();
            } else {
                BlendFrame(t, now);
            }
            Present(255, 0);
            g_lastFrame = now;
        } else if (BandsActive(now)) {
            g_bandsWere = true;
            ComposeFull(now);
            Present(255, 0);
            g_lastFrame = now;
        } else if (g_bandsWere) {  // la última imagen, ya sin nada a medias
            g_bandsWere = false;
            g_bands.clear();
            ComposeFull(now);
            Present(255, 0);
            MaybeSaveView();
            g_lastFrame = now;
        } else {
            bool moving = g_selAt != 0 || g_outlineDur != 0 || (g_popAt && now - g_popAt < kPopMs + 20);
            if (moving || now - g_lastFrame >= 33) {  // marco: deslizándose, rebotando o respirando
                RECT d = ComposeSel(now);
                PresentDirty(d);
                g_lastFrame = now;
            }
        }
    }

    if (g_anim == Anim::Hidden) {
        if (g_afterClose && g_afterCloseAt && now >= g_afterCloseAt) {
            auto fn = std::move(g_afterClose);
            g_afterClose = nullptr;
            g_afterCloseAt = 0;
            fn();
        }
        if (g_hiddenAt && now - g_hiddenAt > 2000) {  // apagar el audio del menú
            snd::Sleep();
            g_hiddenAt = 0;
        }
    }
}

// ===========================================================================
// Botones
// ===========================================================================
static Entry* CurrentEntry() {
    if (g_stack.empty()) return nullptr;
    Screen& s = g_stack.back();
    auto& list = ActiveList(s);
    int sel = ActiveSel(s);
    if (sel < 0 || sel >= static_cast<int>(list.size())) return nullptr;
    Entry& e = list[sel];
    return Selectable(e) ? &e : nullptr;
}

static bool InMainLeft() { return !g_stack.empty() && g_stack.back().main && g_stack.back().focus == 0; }

// Después de una acción: el menú principal solo rehace el desplegable.
static void Refresh() {
    if (g_stack.empty()) return;
    Screen& s = g_stack.back();
    if (s.main) {
        RebuildFly(s);
        MarkDirty();
    } else {
        Rebuild();
    }
}

static void OnCross() {
    ULONGLONG now = GetTickCount64();
    if (InMainLeft()) {  // ✕ en la lista izquierda = entrar en el desplegable
        g_popAt = now;
        if (EnterFly()) {
            snd::Play(snd::Select);
            MarkDirty();
        } else {
            snd::Play(snd::Bump);
        }
        return;
    }
    Entry* cur = CurrentEntry();
    if (!cur || !cur->press) return;
    Entry e = *cur;  // copia: la acción puede reconstruir la pantalla
    g_popAt = now;
    if (e.confirm) {
        std::wstring key = L"x:" + g_stack.back().title + L":" + e.label;
        if (g_pendingKey != key || now > g_pendingUntil) {
            g_pendingKey = key;
            g_pendingUntil = now + 3000;
            Toast(e.confirmText.empty() ? L"Pulsa ✕ otra vez para confirmar" : e.confirmText, 3000);
            snd::Play(snd::Toggle);
            return;
        }
        g_pendingKey.clear();
    }
    if (e.sound >= 0) snd::Play(static_cast<snd::Sound>(e.sound));
    else snd::Play(e.kind == Kind::Toggle ? snd::Toggle : snd::Select);
    size_t depth = g_stack.size();
    e.press();
    if (MenuVisible() && g_stack.size() == depth) Refresh();
}

static void OnSquare() {
    if (InMainLeft()) return;
    Entry* cur = CurrentEntry();
    if (!cur || !cur->square) return;
    Entry e = *cur;
    ULONGLONG now = GetTickCount64();
    g_popAt = now;
    if (e.squareConfirm) {
        std::wstring key = L"sq:" + g_stack.back().title + L":" + e.label;
        if (g_pendingKey != key || now > g_pendingUntil) {
            g_pendingKey = key;
            g_pendingUntil = now + 3000;
            Toast(e.squareConfirmText.empty() ? L"Pulsa □ otra vez para confirmar" : e.squareConfirmText, 3000);
            snd::Play(snd::Toggle);
            return;
        }
        g_pendingKey.clear();
    }
    snd::Play(snd::Select);
    e.square();
    if (MenuVisible()) Refresh();
}

static void OnHorizontal(int dir, bool repeat) {
    if (InMainLeft()) {  // ▶ en la lista izquierda = entrar en el desplegable
        if (dir > 0 && !repeat && EnterFly()) {
            snd::Play(snd::Move);
            MarkDirty();
        } else if (!repeat) {
            snd::Play(snd::Bump);
        }
        return;
    }
    Entry* cur = CurrentEntry();
    if (cur && cur->adjust) {
        Entry e = *cur;
        e.adjust(dir);
        snd::Play(e.kind == Kind::Slider ? snd::Move : snd::Toggle);
        g_pendingKey.clear();
        if (MenuVisible()) Refresh();
        return;
    }
    if (dir < 0 && !repeat && LeaveFly()) {  // ◀ dentro del desplegable = volver a la lista
        snd::Play(snd::Back);
        MarkDirty();
        return;
    }
    if (!repeat) snd::Play(snd::Bump);
}

static void OnVertical(int dir, bool repeat) {
    if (MoveVertical(dir)) {
        snd::Play(snd::Move);
        MarkDirty();
    } else if (!repeat) {
        snd::Play(snd::Bump);
    }
}

static void OnCircle() {
    if (LeaveFly()) {
        snd::Play(snd::Back);
        MarkDirty();
    } else if (g_stack.size() > 1) {
        snd::Play(snd::Back);
        Pop();
    } else {
        CloseMenu();
    }
}

static void OnTick() {
    ULONGLONG now = GetTickCount64();
    uint32_t mask = input::Poll();
    uint32_t pressed = mask & ~g_prevMask;
    uint32_t released = ~mask & g_prevMask;
    g_prevMask = mask;

    // PS: mantener para abrir; pulsar para cerrar
    if (pressed & input::PS) {
        g_psDownAt = now;
        g_psHandled = false;
        if (MenuVisible()) {
            CloseMenu();
            g_psHandled = true;
        }
    }
    if ((mask & input::PS) && g_psDownAt && !g_psHandled && now - g_psDownAt >= g_holdMs) {
        LogLine(L"PS mantenido: abrir menu");
        OpenMenu();
        g_psHandled = true;
    }
    if (released & input::PS) g_psDownAt = 0;

    if (MenuVisible()) {
        // Cruceta con repetición al mantener
        const uint32_t dirs[] = {input::Up, input::Down, input::Left, input::Right};
        uint32_t fire = 0;
        for (uint32_t d : dirs) {
            if (pressed & d) {
                fire |= d;
                g_repeatButton = d;
                g_repeatNext = now + kRepeatDelay;
            }
        }
        if (g_repeatButton && !(mask & g_repeatButton)) g_repeatButton = 0;
        bool repeat = false;
        if (g_repeatButton && !(pressed & g_repeatButton) && now >= g_repeatNext) {
            fire |= g_repeatButton;
            g_repeatNext = now + kRepeatEvery;
            repeat = true;
        }
        if (fire & input::Up) OnVertical(-1, repeat);
        if (fire & input::Down) OnVertical(1, repeat);
        if (fire & input::Left) OnHorizontal(-1, repeat);
        if (fire & input::Right) OnHorizontal(1, repeat);
        if (pressed & input::Cross) OnCross();
        if (pressed & input::Square) OnSquare();
        if (pressed & input::Circle) OnCircle();
    } else {
        g_repeatButton = 0;
    }

    TickAnimation(now);
}

// ===========================================================================
// Icono junto al reloj
// ===========================================================================
static void AddTrayIcon(bool balloon) {
    g_nid = {};
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_host;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_APP_TRAY;
    g_nid.hIcon = static_cast<HICON>(LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    wcsncpy(g_nid.szTip, L"PS Menu: mantén PS para abrir", 127);
    BOOL added = Shell_NotifyIconW(NIM_ADD, &g_nid);
    Logf(L"Icono junto al reloj: %ls", added ? L"puesto" : L"FALLO");
    if (balloon) {
        g_nid.uFlags = NIF_INFO;
        wcsncpy(g_nid.szInfoTitle, L"PS Menu está activo", 63);
        wcsncpy(g_nid.szInfo, L"Mantén pulsado PS para abrir el menú. Para salir: clic derecho en este icono.", 255);
        g_nid.dwInfoFlags = NIIF_INFO;
        Shell_NotifyIconW(NIM_MODIFY, &g_nid);
    }
}

static void ShowTrayMenu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, CmdToggle, MenuVisible() ? L"Cerrar el menú" : L"Abrir el menú (sin mando)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, CmdQuit, L"Salir de PS Menu");
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(g_host);
    UINT cmd = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, g_host, nullptr);
    PostMessageW(g_host, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (cmd == CmdToggle) {
        LogLine(L"Menu pedido desde el icono");
        if (MenuVisible()) CloseMenu();
        else OpenMenu();
    } else if (cmd == CmdQuit) {
        DestroyWindow(g_host);
    }
}

// ===========================================================================
// Ventanas
// ===========================================================================
static LRESULT CALLBACK OverlayProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_NCHITTEST: return HTTRANSPARENT;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g_taskbarCreated && g_taskbarCreated != 0) {
        AddTrayIcon(false);
        return 0;
    }
    switch (msg) {
        case WM_TIMER:
            if (wp == TimerTick) {
                OnTick();
            } else if (wp == TimerRefresh) {
                input::Refresh();
                blocker::Refresh();
                static std::wstring last;
                std::wstring now = input::StatusText();
                if (now != last) {
                    LogLine(L"Estado del mando: " + now);
                    last = now;
                }
            }
            return 0;
        case WM_DEVICECHANGE:
            input::Refresh();
            return TRUE;
        case WM_APP_TRAY:
            if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) ShowTrayMenu();
            else if (lp == WM_LBUTTONDBLCLK) {
                if (MenuVisible()) CloseMenu();
                else OpenMenu();
            }
            return 0;
        case WM_DESTROY:
            LogLine(L"Programa cerrado");
            KillTimer(hwnd, TimerTick);
            KillTimer(hwnd, TimerRefresh);
            Shell_NotifyIconW(NIM_DELETE, &g_nid);
            if (g_overlay) DestroyWindow(g_overlay);
            blocker::Disable();
            input::Shutdown();
            snd::Shutdown();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// Cierra versiones anteriores que sigan abiertas.
static void CloseOldCopies() {
    for (int tries = 0; tries < 30; ++tries) {
        HWND old = FindWindowW(L"PSMenuHost", nullptr);
        if (!old) return;
        if (tries == 0) LogLine(L"Habia otra copia de PS Menu abierta: le pido que se cierre");
        PostMessageW(old, WM_CLOSE, 0, 0);
        ::Sleep(100);
    }
    LogLine(L"Aviso: la otra copia no se cerro");
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    g_inst = inst;
    bool quietStart = cmdLine && wcsstr(cmdLine, L"--inicio") != nullptr;

    StartLog();
    LogLine(std::wstring(L"PS Menu ") + kVersionText + L" abierto");

    CloseOldCopies();
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"PSMenu.App.Instance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        LogLine(L"Ya habia otra copia de esta version abierta; salgo");
        if (!quietStart)
            MessageBoxW(nullptr, L"PS Menu ya está abierto. Busca su icono junto al reloj.", L"PS Menu",
                        MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    typedef BOOL(WINAPI * SetCtxFn)(HANDLE);
    auto setCtx = reinterpret_cast<SetCtxFn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext")));
    if (setCtx) setCtx(reinterpret_cast<HANDLE>(static_cast<LONG_PTR>(-4)));
    else SetProcessDPIAware();

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    G::GdiplusStartupInput gsi;
    G::Status gs = G::GdiplusStartup(&g_gdiplusToken, &gsi, nullptr);
    Logf(L"GDI+: %ls", gs == G::Ok ? L"ok" : L"FALLO");
    {
        G::FontFamily fluent(L"Segoe Fluent Icons");
        if (fluent.GetLastStatus() == G::Ok) g_iconFont = L"Segoe Fluent Icons";
        LogLine(L"Iconos: " + g_iconFont);
    }

    g_holdMs = static_cast<ULONGLONG>(sys::GetSetting(L"MantenerPS_ms", 450));
    if (g_holdMs < 200 || g_holdMs > 2000) g_holdMs = 450;
    g_captureTool = sys::GetSetting(L"Capturas", 0) == 1 ? sys::CaptureTool::Windows : sys::CaptureTool::Nvidia;
    g_blockOn = sys::GetSetting(L"Bloqueo", 0) == 1;
    g_padType = sys::GetSetting(L"TipoMando", 0) == 1 ? blocker::PadType::PS4 : blocker::PadType::Xbox;
    g_sizeIdx = std::max(0, std::min(2, sys::GetSetting(L"Tamano", 2)));
    g_soundIdx = std::max(0, std::min(3, sys::GetSetting(L"Sonidos", 2)));

    // Si "Arrancar con Windows" está activado, que la copia instalada sea esta versión.
    if (sys::AutostartEnabled()) {
        std::wstring err;
        bool ok = false;
        for (int i = 0; i < 10 && !ok; ++i) {  // la copia vieja puede tardar un poco en cerrarse
            ok = sys::SetAutostart(true, err);
            if (!ok) ::Sleep(300);
        }
        LogLine(ok ? L"Copia de arranque con Windows actualizada" : L"Aviso: " + err);
    }

    snd::SetLogger(LogLine);
    snd::Init();
    custom::EnsureFolders();
    {
        std::wstring report = snd::ReloadCustom(custom::SoundsFolder());
        LogLine(L"Carpeta para personalizar: " + custom::Folder());
        if (!report.empty()) LogLine(L"Sonidos:" + report);
    }
    snd::SetVolume(kSoundVol[g_soundIdx]);
    snd::Wake();  // prepara el audio ya, para que el primer sonido no tarde...
    snd::Sleep();  // ...y lo deja apagado hasta que se abra el menú
    LoadUserInfo();

    input::SetLogger(LogLine);
    blocker::SetLogger(LogLine);
    blocker::CleanupLeftovers();
    input::SetPadListener(&blocker::OnPadState);
    g_driverText = blocker::DriverReport();
    LogLine(L"Drivers: " + g_driverText);
    input::Init();
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW host = {};
    host.cbSize = sizeof(host);
    host.lpfnWndProc = HostProc;
    host.hInstance = inst;
    host.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    host.lpszClassName = L"PSMenuHost";
    RegisterClassExW(&host);

    WNDCLASSEXW ov = {};
    ov.cbSize = sizeof(ov);
    ov.lpfnWndProc = OverlayProc;
    ov.hInstance = inst;
    ov.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    ov.lpszClassName = L"PSMenuOverlay";
    RegisterClassExW(&ov);

    g_host = CreateWindowExW(0, host.lpszClassName, L"PS Menu", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, inst,
                             nullptr);
    g_overlay = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                ov.lpszClassName, L"PS Menu", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    if (!g_host || !g_overlay) {
        Logf(L"ERROR: no se pudieron crear las ventanas (error %lu)", GetLastError());
        return 1;
    }

    input::Refresh();
    if (g_blockOn) {
        std::wstring msg;
        bool ok = blocker::Enable(g_padType, msg);
        g_blockMessage = ok ? L"" : msg;
        LogLine(L"Bloqueo al arrancar: " + msg);
    }
    AddTrayIcon(!quietStart);
    SetTimer(g_host, TimerTick, 15, nullptr);
    SetTimer(g_host, TimerRefresh, 1500, nullptr);
    LogLine(L"Listo");

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }

    ReleaseSurface();
    // Todo lo de GDI+ tiene que soltarse antes de apagarlo.
    g_fonts.clear();
    g_families.clear();
    g_avatar.reset();
    g_gameIcon.reset();
    G::GdiplusShutdown(g_gdiplusToken);
    CoUninitialize();
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    return 0;
}
