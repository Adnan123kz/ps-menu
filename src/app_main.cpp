// PS Menu - menú rápido estilo PS4 con desplegable, animaciones y sonidos propios.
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
#include <shlwapi.h>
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
#include <ctime>
#include <cwchar>
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "anim.h"
#include "audio.h"
#include "blocker.h"
#include "custom.h"
#include "discord.h"
#include "discord_win.h"
#include "input.h"
#include "music_core.h"
#include "sounds.h"
#include "ytm.h"
#include "ytm_view.h"
#include "ytm_win.h"
#include "system.h"

namespace G = Gdiplus;

static const wchar_t* kVersionText = L"0.9.0";
#ifndef PSMENU_VISTAS
#define PSMENU_VISTAS 0  // 1 = guarda imágenes del panel (solo para revisar el diseño)
#endif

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

static const ULONGLONG kRepeatDelay = 380;             // cruceta mantenida: espera antes de repetir
static const ULONGLONG kRepeatEvery = 90;              // y luego cada...

enum : UINT { WM_APP_TRAY = WM_APP + 10 };
enum : UINT_PTR { TimerTick = 1, TimerRefresh = 2 };
enum : UINT { CmdToggle = 1, CmdQuit = 2 };

// ===========================================================================
// Registro de diagnóstico, en la carpeta de datos (con un archivo anterior como
// mucho). Sin datos personales: ni nombres, ni ventanas, ni canciones, ni cuentas.
// ===========================================================================
static std::mutex g_logMutex;
static std::wstring g_logPath, g_logOldPath;
static std::wstring g_exeDir;
constexpr LONGLONG kLogMax = 512 * 1024;

static HANDLE OpenLog() {
    HANDLE f = CreateFileW(g_logPath.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    LARGE_INTEGER size;
    if (f != INVALID_HANDLE_VALUE && GetFileSizeEx(f, &size) && !size.QuadPart) {
        const unsigned char bom[] = {0xEF, 0xBB, 0xBF};
        DWORD w = 0;
        WriteFile(f, bom, sizeof(bom), &w, nullptr);
    }
    return f;
}

static void LogLine(const std::wstring& text) {
    if (g_logPath.empty()) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t stamp[32];
    swprintf(stamp, 32, L"%02d-%02d %02d:%02d:%02d.%03d  ", t.wDay, t.wMonth, t.wHour, t.wMinute, t.wSecond,
             t.wMilliseconds);
    std::wstring line = stamp + text + L"\r\n";
    int bytes = WideCharToMultiByte(CP_UTF8, 0, line.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (bytes <= 1) return;
    std::string utf8(static_cast<size_t>(bytes - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, line.c_str(), -1, &utf8[0], bytes, nullptr, nullptr);
    std::lock_guard<std::mutex> lock(g_logMutex);
    HANDLE f = OpenLog();
    if (f == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size;
    if (GetFileSizeEx(f, &size) && size.QuadPart + static_cast<LONGLONG>(utf8.size()) > kLogMax) {
        CloseHandle(f);
        MoveFileExW(g_logPath.c_str(), g_logOldPath.c_str(), MOVEFILE_REPLACE_EXISTING);
        f = OpenLog();
        if (f == INVALID_HANDLE_VALUE) return;
    }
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
    const std::wstring data = sys::DataDir();
    CreateDirectoryW(data.c_str(), nullptr);
    g_logPath = data + L"\\PSMenu-registro.txt";
    g_logOldPath = data + L"\\PSMenu-registro-anterior.txt";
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
    bool cover = false;   // dibuja una portada en vez del glifo
    std::string image;    // dirección de la portada
    bool header = false;  // título de una sección
    bool sep = false;     // raya separadora debajo (entre grupos)
    bool dim = false;     // apagada (no se puede usar ahora, pero no cambia de sitio)
    bool tile = false;    // casilla cuadrada azul (Música)
    bool twoLines = false;  // el detalle siempre debajo, no a la derecha
    bool lit = false;       // resaltada (quien está hablando)
    int badges = 0;         // 1 = micrófono apagado, 2 = sin sonido
    std::wstring valueText;  // deslizador: texto en vez del porcentaje
    bool oneLine = false;    // el nombre nunca se parte: si no cabe, acaba en "…"
    std::wstring initial;    // casilla con esta letra mientras no haya foto
    int dot = -1;            // puntito de estado: 0 verde, 1 amarillo, 2 rojo, 3 gris
    std::string key;         // para seguir en la misma fila aunque cambie el orden
    std::wstring appIcon;    // programa cuyo icono se dibuja (si ya está)
    std::wstring shortLabel;  // si el nombre no cabe: esto arriba y el resto debajo
};

struct Screen {
    std::wstring title;
    std::function<std::vector<Entry>()> build;
    std::vector<Entry> entries;
    int sel = 0;
    float scroll = 0;
    bool live = false;  // se vuelve a construir cada segundo (volúmenes, apps...)
    bool main = false;  // menú principal: lista a la izquierda + desplegable a la derecha
    bool player = false;  // mini YouTube Music (se dibuja y se maneja aparte)
    bool priv = false;  // pantalla de Discord: sin imágenes de prueba ni nombres en el registro
    int focus = 0;      // menú principal: 0 = lista de la izquierda, 1 = desplegable
    std::vector<Entry> fly;
    int fsel = 0;
    float fscroll = 0;
};

static std::vector<Screen> g_stack;
static std::wstring g_flyKey;  // de qué opción es el desplegable que se ve
static void Rebuild();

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
static anim::Value g_panel;       // 0 = fuera de la pantalla, 1 = dentro
static anim::Clock g_clock;       // reloj de las animaciones
static bool g_reduced = false;    // Windows tiene las animaciones apagadas: solo fundidos
static ULONGLONG g_hiddenAt = 0;
static ULONGLONG g_soundOffAt = 0;  // apagar el audio tras un sonido con el menú cerrado
static bool g_pushPrivate = false;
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
static std::vector<uint32_t> g_chrome;  // lo que no se mueve: fondo, título, pie, botones
static std::vector<uint32_t> g_flat;    // el panel entero sin el marco de selección
static std::vector<uint32_t> g_prev;    // la pantalla anterior (para la transición)

// Medidas: todo se diseña en "unidades" (1 unidad = 1 píxel de una pantalla 1080p a
// tamaño PS4) y se multiplica por g_k.
static float g_k = 1.0f;
static float g_Hu = 1080.0f;  // alto de la pantalla en unidades
static float U(float v) { return v * g_k; }
static const float kPanelU = 993.0f;  // ancho del panel (medido en la foto de la PS4)
static const float kShadowU = 34.0f;   // sombra a la derecha
static const float kHeaderLineU = 135.0f;  // raya bajo el título
static const float kListTopU = 149.0f;     // primera fila: centro en 191
static float FooterLineU() { return g_Hu - 109.0f; }
static float ListBottomU() { return g_Hu - 149.0f; }

// Animaciones: cada valor persigue su destino (ver anim.h); nada se reinicia.
static bool g_dirty = true;       // hay que volver a dibujar las capas
static bool g_compose = true;     // hay que volver a juntar las capas
static bool g_snapSel = true;     // el marco salta (sin deslizarse) la próxima vez
static bool g_snapScene = true;   // lo mismo para todo lo demás (al abrir)
static anim::Value g_selX, g_selY, g_selW, g_selH, g_selA;  // marco blanco (píxeles)
static anim::Value g_pop;         // rebote al pulsar ✕
static anim::Value g_scrollL, g_scrollR;  // desplazamiento de las dos columnas (unidades)
static anim::Value g_colFade;     // columna derecha: aparece
static anim::Value g_held;        // marca de la opción cuya columna usas
static anim::Value g_trans;       // cambio de pantalla (0 -> 1)
static bool g_transOn = false;
static int g_transDir = 1;        // -1, 0 (solo fundido) o 1
static float g_transTopU = 0, g_transBottomU = 0;
static RECT g_outlineRc = {0, 0, 0, 0};

// Usuario e icono del juego
static std::wstring g_userName;
static std::unique_ptr<G::Bitmap> g_avatar;
static std::unique_ptr<G::Bitmap> g_gameIcon;
static std::wstring g_gameIconPath;
static std::map<std::wstring, std::unique_ptr<G::Bitmap>> g_appIcons;  // vacío = aún no, o no tiene

#if PSMENU_VISTAS
// Imágenes de prueba del panel
static int g_viewCount = 0;
static std::vector<std::wstring> g_viewsDone;
#endif

static void MarkDirty() { g_dirty = true; }

static void Toast(const std::wstring& text, ULONGLONG ms = 2200) {
    g_toast = text;
    g_toastUntil = GetTickCount64() + ms;
    MarkDirty();
}

// Aviso de algo que no ha salido bien: con su sonido.
static void ErrorToast(const std::wstring& text, ULONGLONG ms = 3000) {
    Toast(text, ms);
    if (g_anim != Anim::Hidden && g_anim != Anim::Closing) snd::Play(snd::Error);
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

static double NowMs() {
    static LARGE_INTEGER freq = {};
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart * 1000.0 / freq.QuadPart;
}

// ===========================================================================
// Abrir / cerrar el menú (declaraciones)
// ===========================================================================
static bool MenuVisible() { return g_anim == Anim::Opening || g_anim == Anim::Shown; }
static void OpenMenu();
static void CloseMenu(bool sound = true);
static void ApplyGeometry();

static bool g_bumped = false;  // el tope ya sonó mientras mantienes pulsado
static void BumpSound() {
    if (!g_bumped) snd::Play(snd::Bump);
    g_bumped = true;
}

static void PressDip() {  // rebote al pulsar
    g_pop.v = 1;
    g_pop.target = 0;
}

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

static std::vector<Entry> BuildMusic();
static void ExportLog();
static void RequestAppIcon(const std::wstring& path);
static void TickMusic(ULONGLONG now);
static void StopPear();
static void LoadDiscord();
static void ScheduleEngine();
static void Pop();
static void BeginTransition(int dir, float topU = 0, float bottomU = 0, int slide = 2);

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

// "Altavoces (Tarjeta)": el nombre arriba y la tarjeta debajo, sin partir palabras.
static void DeviceName(Entry& e, const std::wstring& name) {
    e.oneLine = true;
    e.label = name;
    const size_t cut = name.find(L" (");
    if (cut != std::wstring::npos && cut > 0 && name.back() == L')') {
        e.label = name.substr(0, cut);
        e.detail = name.substr(cut + 2, name.size() - cut - 3);
        e.twoLines = true;
    }
}

static std::vector<Entry> BuildOutputs() {
    std::vector<Entry> v;
    auto devs = audio::ListOutputs();
    if (devs.empty()) v.push_back(Info(L"No hay salidas de audio."));
    for (const auto& d : devs) {
        Entry e;
        e.kind = Kind::Radio;
        e.icon = L"\uE7F5";
        DeviceName(e, d.name);
        e.on = d.isDefault;
        std::wstring id = d.id, name = d.name;
        e.press = [id, name] {
            if (audio::SetDefaultDevice(id)) {
                snd::DeviceChanged();
                Toast(L"Ahora suena por: " + name);
                LogLine(L"Salida de sonido cambiada");
            } else {
                ErrorToast(L"Windows no dejó cambiar la salida. Prueba con otra.");
                LogLine(L"ERROR al cambiar la salida de sonido");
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
        DeviceName(e, d.name);
        e.on = d.isDefault;
        std::wstring id = d.id, name = d.name;
        e.press = [id, name] {
            if (audio::SetDefaultDevice(id)) {
                Toast(L"Micrófono: " + name);
                LogLine(L"Microfono cambiado");
            } else {
                ErrorToast(L"Windows no dejó cambiar el micrófono. Prueba con otro.");
                LogLine(L"ERROR al cambiar el microfono");
            }
        };
        v.push_back(e);
    }
    return v;
}

static std::wstring BatteryText();
static std::vector<Entry> BuildController();

static std::vector<Entry> BuildSound() {
    std::vector<Entry> v = BuildOutputs();  // primero, por dónde suena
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
    apps.label = L"Volumen por app";
    apps.press = [] { Push(L"Volumen de cada app", BuildAppVolumes, true); };
    v.push_back(apps);

    std::wstring micName = L"—";
    for (const auto& d : audio::ListInputs())
        if (d.isDefault) micName = d.name;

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

// Abre Discord. Si no está instalado, lo dice sin cerrar el menú.
static void OpenDiscord() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, L"discord", 0, KEY_READ, &key) != ERROR_SUCCESS) {
        ErrorToast(L"No encuentro Discord en este PC. Instálalo y prueba otra vez.", 4000);
        LogLine(L"Party: Discord no esta instalado");
        return;
    }
    RegCloseKey(key);
    AfterClose([] {
        const auto r = reinterpret_cast<INT_PTR>(
            ShellExecuteW(nullptr, L"open", L"discord://", nullptr, nullptr, SW_SHOWNORMAL));
        if (r > 32) {
            LogLine(L"Party: Discord abierto");
            return;
        }
        Logf(L"Party: ERROR al abrir Discord (%d)", static_cast<int>(r));
        snd::Press press;  // que no suenen "abrir" y "error" a la vez
        OpenMenu();
        ErrorToast(L"No se pudo abrir Discord. Ábrelo desde el escritorio.", 4000);
    });
}

static std::vector<Entry> BuildParty();  // en app_discord.inc
static std::wstring PartyBadge();
static void TickDiscord(ULONGLONG now);

// Archivos de texto pequeños (UTF-8) en la carpeta de datos, escritos "de golpe".
static std::string ReadTextFile(const std::wstring& path) {
    std::string out;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return out;
    char buf[4096];
    DWORD n = 0;
    while (out.size() < 65536 && ReadFile(f, buf, sizeof(buf), &n, nullptr) && n) out.append(buf, n);
    CloseHandle(f);
    return out;
}

static bool WriteTextFile(const std::wstring& path, const std::string& text) {
    const std::wstring tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    bool ok = WriteFile(f, text.data(), static_cast<DWORD>(text.size()), &n, nullptr) && n == text.size();
    CloseHandle(f);
    ok = ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    if (!ok) DeleteFileW(tmp.c_str());
    return ok;
}

#include "app_music.inc"
#include "app_discord.inc"

static std::vector<Entry> BuildCapture() {
    std::vector<Entry> v;
    bool nv = g_captureTool == sys::CaptureTool::Nvidia;
    Entry e;
    e.icon = L"\uE722";
    e.label = L"Capturar pantalla";
    e.press = [] {
        LogLine(L"Captura de pantalla pedida");
        AfterClose([] { sys::Screenshot(g_captureTool); });
    };
    v.push_back(e);

    e = Entry();
    e.icon = L"\uE714";
    e.label = L"Guardar repetición";
    e.detail = nv ? L"Repetición de NVIDIA" : L"Grabación de Windows";
    e.press = [] {
        LogLine(L"Guardar repeticion pedida");
        AfterClose([] { sys::SaveReplay(g_captureTool); });
    };
    v.push_back(e);

    e = Entry();
    e.icon = L"\uE7C8";
    e.label = L"Grabar / parar";
    e.press = [] {
        LogLine(L"Grabar/parar pedido");
        AfterClose([] { sys::ToggleRecording(g_captureTool); });
    };
    v.push_back(e);

    if (nv) {
        e = Entry();
        e.icon = L"\uE7E8";
        e.label = L"Repetición sí / no";
        e.detail = L"Debe estar encendida";
        e.press = [] {
            LogLine(L"Encender/apagar repeticion pedido");
            AfterClose([] { sys::ToggleInstantReplay(); });
        };
        v.push_back(e);
    }
    v.push_back(Info(nv ? L"Usa la app de NVIDIA (cámbialo en Personalizar)."
                        : L"Usa la Xbox Game Bar (cámbialo en Personalizar)."));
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
        if (ok) Toast(msg, 4000);
        else ErrorToast(msg, 4000);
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
            if (ok)
                Toast(L"Ahora los juegos ven un mando " +
                          std::wstring(g_padType == blocker::PadType::Xbox ? L"Xbox" : L"PS4"),
                      3500);
            else
                ErrorToast(msg, 3500);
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
    e.label = L"Abrir al iniciar";
    e.on = sys::AutostartEnabled();
    bool cur = e.on;
    e.press = [cur] {
        std::wstring err;
        if (sys::SetAutostart(!cur, err)) {
            Toast(!cur ? L"PS Menu arrancará solo con Windows" : L"Ya no arrancará con Windows");
            Logf(L"Arranque con Windows: %ls", !cur ? L"si" : L"no");
        } else {
            ErrorToast(err + L". Prueba otra vez.");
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
    e.label = L"Mantener PS";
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
    e.label = L"Iconos y sonidos";
    e.detail = L"Tus propios archivos";
    e.press = [] {
        LogLine(L"Abrir carpeta de personalizar");
        AfterClose([] {
            custom::EnsureFolders();
            ShellExecuteW(nullptr, L"open", custom::Folder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        });
    };
    v.push_back(e);

    e = Entry();
    e.icon = L"\uE8A7";
    e.label = L"Registro para fallos";
    e.detail = L"Copiarlo para enviarlo";
    e.twoLines = true;
    e.press = [] { ExportLog(); };
    v.push_back(e);

    v.push_back(Info(std::wstring(L"PS Menu ") + kVersionText));
    return v;
}

static bool HasGame() { return g_game.hwnd && IsWindow(g_game.hwnd) && !sys::IsShellWindow(g_game.hwnd); }

// Desplegable de "Cerrar aplicación"
static std::vector<Entry> BuildCloseFly() {
    std::vector<Entry> v;
    if (!HasGame()) {
        v.push_back(Info(L"No hay ningún juego abierto"));
        return v;
    }
    sys::WindowInfo game = g_game;
    Entry e;
    e.icon = L"\uE711";
    e.label = L"Cerrar " + game.app;
    e.oneLine = true;
    e.shortLabel = L"Cerrar";  // si no cabe: "Cerrar" arriba y la app debajo
    e.confirm = true;
    e.confirmText = L"Pulsa ✕ otra vez para cerrar " + game.app;
    e.press = [game] {
        LogLine(L"Cerrar aplicacion pedido");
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
        LogLine(L"Forzar cierre pedido");
        bool ok = sys::ForceClose(game.pid);
        if (ok) Toast(L"Cerrado a la fuerza");
        else ErrorToast(L"Windows no dejó forzar el cierre. Ciérrala desde el Administrador de tareas.", 4000);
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
    v.push_back(Info(others.empty() ? L"No hay otras apps abiertas." : L"Otras apps (□ la cierra):"));
    for (const auto& w : others) {
        Entry e;
        e.icon = L"\uE737";
        e.label = w.app;
        e.oneLine = e.twoLines = true;
        if (w.title != w.app) e.detail = w.title;
        // Las apps de la Tienda van dentro de una ventana de Windows sin su icono.
        const size_t cut = w.exePath.find_last_of(L"\\/");
        if (cut != std::wstring::npos && lstrcmpiW(w.exePath.c_str() + cut + 1, L"ApplicationFrameHost.exe") != 0) {
            e.appIcon = w.exePath;
            RequestAppIcon(w.exePath);
        }
        HWND h = w.hwnd;
        std::wstring name = w.app;
        e.press = [h] {
            LogLine(L"Cambiar de ventana pedido");
            AfterClose([h] {
                bool ok = sys::SwitchTo(h);
                Logf(L"Cambio de ventana: %ls", ok ? L"ok" : L"Windows no dejo");
            });
        };
        e.squareText = L"Cerrar";
        e.squareConfirm = true;
        e.squareConfirmText = L"Pulsa □ otra vez para cerrar " + w.app;
        e.square = [h, name] {
            LogLine(L"Cerrar ventana pedido");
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
    // Siempre en el mismo orden y sitio (como en la PS4).
    item(L"\uE711", L"Cerrar aplicación", BuildCloseFly);
    v.back().dim = !HasGame();
    item(L"\uF001", L"Sonido/Dispositivos", BuildSound);
    item(L"\uE8D6", L"Música", BuildMusic);
    v.back().tile = true;
    {
        Entry t;
        t.kind = Kind::Submenu;
        t.thumb = true;
        t.label = HasGame() ? g_game.app : L"Escritorio";
        t.flyout = BuildGameFly;
        v.push_back(t);
    }
    item(L"\uF004", L"Party", BuildParty);
    v.back().detail = PartyBadge();
    v.back().sep = true;
    item(L"\uE722", L"Capturas", BuildCapture);
    item(L"\uF002", L"Energía", BuildPower);
    item(L"\uF003", L"Personalizar", BuildSettings);
    return v;
}

// ===========================================================================
// Navegación y colocación
// ===========================================================================
struct Slot {
    float x = 0, y = 0, w = 0, h = 0;  // en unidades, ya con el desplazamiento aplicado
};
static std::vector<Slot> g_slots;   // opciones de la pantalla (o de la lista izquierda)
static std::vector<Slot> g_fslots;  // opciones de la columna derecha
static bool g_moreAbove = false, g_moreBelow = false, g_fMoreAbove = false, g_fMoreBelow = false;
static float g_totalL = 0, g_totalR = 0;  // alto de cada lista entera
static float g_cutL = 0, g_cutR = 0;      // hasta dónde se ven filas enteras
static const float kRowX = 99.0f, kRowW = 874.0f;      // pantallas de más adentro
static const float kLeftX = 99.0f, kLeftW = 438.0f;    // columna izquierda del menú principal
static const float kRightX = 573.0f, kRightW = 400.0f;  // columna derecha
static const float kPitch = 84.0f;                      // de una fila a la siguiente
static const float kSepExtra = 21.0f;                   // hueco de más en la raya
static const float kFrameGrow = 4.0f;                   // el marco sobresale de la fila (mide 92)
static const float kIconBox = 43.0f, kTileU = 65.0f;
static bool Selectable(const Entry& e) { return e.kind != Kind::Info; }

static const float kCtlSpace = 48.0f;  // sitio de la casilla o el botón redondo
// Dónde van el icono, el texto y el borde derecho, según la columna.
static bool RightColumn(float x) { return x > 400.0f; }
static float IconCx(float x) { return x + (RightColumn(x) ? 45.0f : 45.5f); }
static float TextX(float x) { return x + 100.0f; }
static float RightEdge(float x, float w) {
    if (RightColumn(x)) return x + w - 8.0f;  // sin tocar el marco
    return w < 500.0f ? x + w - 16.0f : x + w - 18.0f;  // 521 / 955
}

static const wchar_t* kFontTitle = L"Segoe UI Light";
static const wchar_t* kFontLight = L"Segoe UI Semilight";
static const wchar_t* kFontText = L"Segoe UI";
static const wchar_t* kFontSym = L"Segoe UI Symbol";
static std::wstring g_iconFont = L"Segoe MDL2 Assets";

// Para medir textos sin estar dibujando.
static std::unique_ptr<G::Bitmap> g_measureBmp;
static std::unique_ptr<G::Graphics> g_measure;
static float MeasureU(G::Graphics& g, const std::wstring& s, const std::wstring& fam, float sizeU, int style);
static float TextW(const std::wstring& s, const wchar_t* fam, float size);
static float WrapH(const std::wstring& s, const wchar_t* fam, float size, float w);
static float InkW(const std::wstring& s, const wchar_t* fam, float em);

// Tamaños de letra, calculados al arrancar con la letra real para que las
// palabras midan lo mismo que en la foto.
struct TypeSizes {
    float title, label, name, small;          // tamaño de letra (unidades)
    float capTitle, capLabel, capName, capSmall;  // alto de las mayúsculas
};
static const TypeSizes& Type();

// Reparto de una fila: el nombre, lo que va en la línea pequeña y el alto.
struct RowPlan {
    std::wstring line1, line2;
    bool side = false;  // texto corto a la derecha, como "2/8"
    float h = kPitch;
};

static std::wstring SymbolSpaced(const std::wstring& s);

static RowPlan PlanRow(const Entry& e, float x, float w) {
    RowPlan p;
    const float right = RightEdge(x, w);
    if (e.kind == Kind::Info) {
        const float th = WrapH(SymbolSpaced(e.label), kFontText, 23, right - (IconCx(x) - 21));
        p.h = std::max(48.0f, th + 20);
        return p;
    }
    const float em = Type().label;
    const float ctl = (e.kind == Kind::Toggle || e.kind == Kind::Radio) ? kCtlSpace : 0.0f;
    const float avail = right - TextX(x) - ctl - (e.badges & 1 ? 34.0f : 0.0f) - (e.badges & 2 ? 34.0f : 0.0f);
    p.line1 = e.label;
    const bool fits = InkW(e.label, kFontLight, em) <= avail + 0.5f;
    if (!fits && !e.shortLabel.empty() && e.label.size() > e.shortLabel.size() + 1) {
        p.line1 = e.shortLabel;
        p.line2 = e.label.substr(e.shortLabel.size() + 1);
    } else if (!fits && !e.thumb && !e.twoLines && !e.oneLine && e.kind != Kind::Slider) {  // el resto, en la línea pequeña
        size_t cut = e.label.find(L" (");
        std::wstring rest;
        if (cut != std::wstring::npos && cut > 0) {
            rest = e.label.substr(cut + 2);
            if (!rest.empty() && rest.back() == L')') rest.pop_back();
        } else {
            cut = e.label.rfind(L' ');
            while (cut != std::wstring::npos && cut > 0 && InkW(e.label.substr(0, cut), kFontLight, em) > avail)
                cut = e.label.rfind(L' ', cut - 1);
            if (cut != std::wstring::npos && cut > 0) rest = e.label.substr(cut + 1);
        }
        if (!rest.empty()) {
            p.line1 = e.label.substr(0, cut);
            p.line2 = rest;
        }
    }
    if (!e.detail.empty() && e.kind != Kind::Slider && e.kind != Kind::Choice) {
        const float dw = InkW(e.detail, kFontLight, Type().small);
        if (!e.twoLines && p.line2.empty() && (e.kind == Kind::Submenu || e.kind == Kind::Action) && dw <= 90 &&
            InkW(e.label, kFontLight, em) + dw + 16 <= avail)
            p.side = true;
        else
            p.line2 = p.line2.empty() ? e.detail : p.line2 + L" · " + e.detail;
    }
    return p;
}

// Pone las filas una debajo de otra y mueve la lista para que la elegida se vea.
// Devuelve el alto de la lista entera.
static float PlaceList(std::vector<Entry>& entries, int sel, float& scroll, std::vector<Slot>& slots, float x, float w,
                       float top, float bottom, bool& above, bool& below, float& cut) {
    size_t n = entries.size();
    slots.assign(n, Slot());
    float y = 0, total = 0;
    for (size_t i = 0; i < n; ++i) {
        const float h = PlanRow(entries[i], x, w).h;
        slots[i].x = x;
        slots[i].y = y;
        slots[i].w = w;
        slots[i].h = h;
        total = y + h;
        y += h + (entries[i].sep ? kSepExtra : 0);
    }
    const float avail = bottom - top;
    if (sel >= 0 && sel < static_cast<int>(n)) {
        bool firstSelectable = true;
        for (int i = 0; i < sel; ++i)
            if (Selectable(entries[i])) firstSelectable = false;
        const Slot& sl = slots[sel];
        if (firstSelectable) scroll = 0;  // así se ven los textos de arriba
        float first = sl.y;  // con el título de su sección, si lo tiene justo encima
        if (sel > 0 && entries[sel - 1].header) first = slots[sel - 1].y;
        if (first < scroll) scroll = first;
        if (sl.y + sl.h > scroll + avail) scroll = sl.y + sl.h - avail;
    }
    scroll = std::max(0.0f, std::min(scroll, std::max(0.0f, total - avail)));
    if (scroll > 0.5f)  // arriba siempre empieza una fila entera
        for (const auto& sl : slots)
            if (sl.y >= scroll - 0.5f) {
                scroll = sl.y;
                break;
            }
    cut = 0;
    for (const auto& sl : slots)
        if (sl.y + sl.h - scroll <= avail + 0.5f) cut = std::max(cut, sl.y + sl.h - scroll);
    cut += top;
    for (auto& sl : slots) sl.y += top - scroll;
    above = scroll > 0.5f;
    below = total - scroll > avail + 0.5f;
    return total;
}

static void Layout(Screen& s) {
    g_fslots.clear();
    g_fMoreAbove = g_fMoreBelow = false;
    g_totalR = 0;
    g_totalL = PlaceList(s.entries, s.sel, s.scroll, g_slots, s.main ? kLeftX : kRowX, s.main ? kLeftW : kRowW,
                         kListTopU, ListBottomU(), g_moreAbove, g_moreBelow, g_cutL);
    // La columna derecha empieza siempre a la altura de la primera opción.
    if (s.main)
        g_totalR = PlaceList(s.fly, s.focus == 1 ? s.fsel : -1, s.fscroll, g_fslots, kRightX, kRightW, kListTopU,
                             ListBottomU(), g_fMoreAbove, g_fMoreBelow, g_cutR);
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
    const std::string key =
        s.sel >= 0 && s.sel < static_cast<int>(s.entries.size()) ? s.entries[s.sel].key : std::string();
    s.entries = s.build();
    if (!key.empty())
        for (size_t i = 0; i < s.entries.size(); ++i)
            if (s.entries[i].key == key) s.sel = static_cast<int>(i);
    ClampList(s.entries, s.sel);
    RebuildFly(s);
    MarkDirty();
}

// Prepara la transición entre pantallas: lo que se ve ahora (aunque sea a medio
// cambiar) se guarda y se funde con lo nuevo. slide = 2: desliza según dir.
static void BeginTransition(int dir, float topU, float bottomU, int slide) {
    if (!MenuVisible() || g_flat.empty()) return;
    g_prev = g_flat;
    g_transOn = true;
    g_trans.v = 0;
    g_trans.target = 1;
    g_transDir = slide == 2 ? dir : slide;
    g_transTopU = topU;
    g_transBottomU = bottomU > 0 ? bottomU : FooterLineU() - 4;
    MarkDirty();
}

static void Push(const std::wstring& title, std::function<std::vector<Entry>()> build, bool live) {
    BeginTransition(1);
    Screen s;
    s.title = title;
    s.build = std::move(build);
    s.live = live;
    s.main = g_stack.empty();
    s.priv = g_pushPrivate;
    g_stack.push_back(std::move(s));
    g_pendingKey.clear();
    if (g_stack.back().main) g_flyKey.clear();
    Rebuild();
    g_stack.back().sel = 0;
    ClampList(g_stack.back().entries, g_stack.back().sel);
    LogLine(L"Pantalla: " + (g_stack.back().priv ? std::wstring(L"Discord") : title));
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
static const G::Color kBg(250, 3, 33, 106);          // el azul del menú rápido de la PS4
static const G::Color kLine(255, 49, 77, 151);       // raya de arriba
static const G::Color kFootLine(255, 57, 84, 153);   // raya del pie
static const G::Color kEdge(255, 1, 25, 86);         // borde derecho del panel
static const G::Color kText(255, 235, 240, 255);
static const G::Color kDim(105, 235, 240, 255);      // opción apagada
static const G::Color kFrame(255, 225, 235, 255);    // marco de selección
static const G::Color kTileBlue(255, 0, 68, 160);
static const G::Color kSub(255, 133, 143, 184);
static const G::Color kTrack(255, 36, 64, 140);
static const G::Color kGreen(255, 90, 214, 150);
static const G::Color kRed(255, 240, 96, 96);
static const G::Color kAmber(255, 245, 190, 90);
static const G::Color kToastBg(255, 18, 52, 136);
static const G::Color kToastLine(255, 64, 104, 190);
static const G::Color kAvatarBg(255, 32, 96, 200);
static const G::Color kSep(255, 51, 82, 147);        // raya entre grupos
static const G::Color kHeld(26, 255, 255, 255);      // opción de la izquierda cuya columna usas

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

static G::Graphics& Measurer() {
    if (!g_measure) {
        g_measureBmp = std::make_unique<G::Bitmap>(1, 1, PixelFormat32bppPARGB);
        g_measure = std::make_unique<G::Graphics>(g_measureBmp.get());
        g_measure->SetTextRenderingHint(G::TextRenderingHintAntiAliasGridFit);
    }
    return *g_measure;
}
static float TextW(const std::wstring& s, const wchar_t* fam, float size) {
    return MeasureU(Measurer(), s, fam, size, G::FontStyleRegular);
}
static float WrapH(const std::wstring& s, const wchar_t* fam, float size, float w) {
    if (s.empty()) return 0;
    G::RectF box;
    G::StringFormat fmt;
    Measurer().MeasureString(s.c_str(), -1, FontU(fam, size, G::FontStyleRegular), G::RectF(0, 0, U(w), U(600)), &fmt,
                             &box);
    return box.Height / g_k;
}

// ---------------------------------------------------------------------------
// Texto colocado al milímetro: se dibuja con el contorno de las letras, así mide
// lo mismo que se calcula. x = borde izquierdo de la tinta, base = línea base.
// ---------------------------------------------------------------------------
static bool ComplexText(const std::wstring& s) {  // chino, japonés, emojis...
    for (wchar_t c : s)
        if (c >= 0x2E80) return true;
    return false;
}

static std::map<std::pair<std::wstring, std::wstring>, G::RectF> g_inkCache;

// Caja de la tinta con letra de tamaño 1000.
static G::RectF InkEm(const wchar_t* fam, const std::wstring& s) {
    if (s.empty()) return G::RectF(0, 0, 0, 0);
    const auto key = std::make_pair(std::wstring(fam), s);
    const auto it = g_inkCache.find(key);
    if (it != g_inkCache.end()) return it->second;
    G::RectF r(0, 0, 0, 0);
    if (ComplexText(s)) {
        G::Font font(Family(fam), 100.0f, G::FontStyleRegular, G::UnitPixel);
        Measurer().MeasureString(s.c_str(), -1, &font, G::PointF(0, 0), G::StringFormat::GenericTypographic(), &r);
        r = G::RectF(0, 0, r.Width * 10, r.Height * 10);
    } else {
        G::GraphicsPath p;
        p.AddString(s.c_str(), -1, Family(fam), G::FontStyleRegular, 1000.0f, G::PointF(0, 0),
                    G::StringFormat::GenericTypographic());
        p.GetBounds(&r);
    }
    if (g_inkCache.size() > 1500) g_inkCache.clear();
    g_inkCache[key] = r;
    return r;
}

static float InkW(const std::wstring& s, const wchar_t* fam, float em) { return InkEm(fam, s).Width * em / 1000.0f; }

static const TypeSizes& Type() {
    static TypeSizes t;
    static bool done = false;
    if (done) return t;
    done = true;
    auto size = [](const wchar_t* fam, const wchar_t* sample, float width, float fallback) {
        const float w = InkEm(fam, sample).Width;
        const float em = w > 0 ? width * 1000.0f / w : fallback;
        return std::max(fallback * 0.8f, std::min(fallback * 1.2f, em));
    };
    auto cap = [](const wchar_t* fam, float em) { return InkEm(fam, L"H").Height * em / 1000.0f; };
    t.title = size(kFontTitle, L"Quick Menu", 315.0f, 63.3f);
    t.label = size(kFontLight, L"Close Application", 253.0f, 34.4f);
    t.name = size(kFontLight, L"Jonathan", 118.0f, 30.0f);
    t.capTitle = cap(kFontTitle, t.title);
    t.capLabel = cap(kFontLight, t.label);
    t.capName = cap(kFontLight, t.name);
    t.small = 17.0f * t.label / t.capLabel;
    t.capSmall = 17.0f;
    Logf(L"Letras: titulo %.2f (may. %.1f), opciones %.2f (may. %.1f), nombre %.2f", t.title, t.capTitle, t.label,
         t.capLabel, t.name);
    return t;
}

// Devuelve el ancho dibujado. Si no cabe en maxW, se corta con "…".
static float PathText(G::Graphics& g, std::wstring s, const wchar_t* fam, float em, const G::Color& c, float x,
                      float base, float maxW = 2000.0f, bool alignRight = false) {
    if (s.empty() || maxW <= 0) return 0;
    if (InkW(s, fam, em) > maxW + 0.5f) {
        size_t lo = 0, hi = s.size();
        while (lo < hi) {
            const size_t mid = (lo + hi + 1) / 2;
            if (InkW(s.substr(0, mid) + L"…", fam, em) <= maxW) lo = mid;
            else hi = mid - 1;
        }
        if (lo > 0 && s[lo - 1] >= 0xD800 && s[lo - 1] < 0xDC00) --lo;  // no partir un emoji
        while (lo > 0 && s[lo - 1] == L' ') --lo;
        s = s.substr(0, lo) + L"…";
    }
    const G::RectF ink = InkEm(fam, s);
    const float w = ink.Width * em / 1000.0f;
    const float ox = alignRight ? x - (ink.X + ink.Width) * em / 1000.0f : x - ink.X * em / 1000.0f;
    const G::RectF h = InkEm(fam, L"H");
    const float oy = base - (h.Y + h.Height) * em / 1000.0f;
    G::SolidBrush br(c);
    if (ComplexText(s)) {  // letras de otros idiomas: Windows busca la fuente que las tenga
        g.DrawString(s.c_str(), -1, FontU(fam, em, G::FontStyleRegular), G::PointF(U(ox), U(oy)),
                     G::StringFormat::GenericTypographic(), &br);
        return w;
    }
    G::GraphicsPath p;
    p.AddString(s.c_str(), -1, Family(fam), G::FontStyleRegular, 1000.0f, G::PointF(0, 0),
                G::StringFormat::GenericTypographic());
    G::Matrix m(U(em) / 1000.0f, 0, 0, U(em) / 1000.0f, U(ox), U(oy));
    p.Transform(&m);
    g.FillPath(&br, &p);
    return w;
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
        case 0xF001: return L"dispositivos";
        case 0xF002: return L"energia";
        case 0xF003: return L"personalizar";
        case 0xF004: return L"party";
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
        case 0xE769: return L"pausa";
        case 0xE893: return L"siguiente";
        case 0xE892: return L"anterior";
        case 0xE714: return L"video";
        case 0xE7C8: return L"grabar";
        case 0xE72E: return L"candado";
        case 0xE740: return L"tamano";
        case 0xE916: return L"tiempo";
        case 0xE7F3: return L"sistema";
        case 0xE7F4: return L"pantalla";
        case 0xE8B7: return L"carpeta";
        case 0xE896: return L"descargar";
        case 0xE8A7: return L"abrir";
        case 0xEB51: return L"corazon";
        case 0xEB52: return L"corazonlleno";
        case 0xE8B1: return L"mezclar";
        case 0xE8EE: return L"repetir";
        case 0xE8ED: return L"repetir1";
        case 0xE74F: return L"silencio";
    }
    return nullptr;
}

// Nombres antiguos (o parecidos) que también valen para un icono propio.
static const wchar_t* IconAlias(const std::wstring& name) {
    if (name == L"dispositivos") return L"sonido";
    if (name == L"energia") return L"alimentacion";
    if (name == L"personalizar") return L"ajustes";
    if (name == L"party") return L"discord";
    return nullptr;
}
// Cómo se dibujan los nombres antiguos.
static const wchar_t* IconDrawing(const std::wstring& name) {
    if (name == L"alimentacion") return L"energia";
    if (name == L"ajustes") return L"personalizar";
    if (name == L"discord") return L"party";
    return nullptr;
}

static std::unique_ptr<G::Bitmap> CopyBitmap(G::Bitmap* src, int size);

// Lee (solo si han cambiado) las imágenes de la carpeta de iconos.
static void LoadCustomIcons() {
    const wchar_t* names[] = {L"cerrar", L"forzar", L"sonido", L"musica", L"discord", L"capturas", L"alimentacion",
                              L"ajustes", L"mando", L"aplicaciones", L"ventana", L"microfono", L"altavoz",
                              L"suspender", L"reiniciar", L"reproducir", L"siguiente", L"anterior", L"video",
                              L"grabar", L"candado", L"tamano", L"tiempo", L"sistema", L"carpeta",
                              L"dispositivos", L"energia", L"personalizar", L"party", L"pausa", L"silencio",
                              L"pantalla", L"descargar", L"abrir", L"corazon", L"corazonlleno", L"mezclar",
                              L"repetir", L"repetir1"};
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
        else LogLine(L"Aviso: no se pudo leer tu icono " + std::wstring(n));
    }
    static int lastLoaded = -1;
    if (loaded != lastLoaded) Logf(L"Iconos propios: %d", loaded);
    lastLoaded = loaded;
}

#include "app_icons.inc"

static G::Bitmap* CustomFor(const wchar_t* name) {
    if (!name) return nullptr;
    auto it = g_customIcons.find(name);
    if (it != g_customIcons.end() && it->second.bmp) return it->second.bmp.get();
    const wchar_t* alias = IconAlias(name);
    return alias ? CustomFor(alias) : nullptr;
}

// Icono de una opción, centrado en (cx, cy): el tuyo si lo has puesto, si no el nuestro.
static void DrawIcon(G::Graphics& g, const std::wstring& glyph, float cx, float cy, float size, const G::Color& c) {
    const wchar_t* name = IconName(glyph);
    if (G::Bitmap* bmp = CustomFor(name)) {
        const float side = size * 1.15f;
        g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
        G::ImageAttributes att;
        G::ColorMatrix m = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, c.GetA() / 255.0f, 0},
                             {0, 0, 0, 0, 1}}};
        att.SetColorMatrix(&m);
        g.DrawImage(bmp, G::RectF(U(cx - side / 2), U(cy - side / 2), U(side), U(side)), 0.0f, 0.0f,
                    static_cast<float>(bmp->GetWidth()), static_cast<float>(bmp->GetHeight()), G::UnitPixel, &att);
        return;
    }
    if (name) {
        const G::GraphicsState st = g.Save();
        g.TranslateTransform(U(cx), U(cy));
        const float k = U(size) / kIconBox;
        g.ScaleTransform(k, k);
        const wchar_t* drawing = IconDrawing(name);
        const bool ok = VectorIcon(g, drawing ? drawing : name, c);
        g.Restore(st);
        if (ok) return;
    }
    Txt(g, glyph, g_iconFont, size * 0.8f, G::FontStyleRegular, c, cx - size, cy - size, 2 * size, 2 * size,
        G::StringAlignmentCenter);
}

// ===========================================================================
// Dibujo: opciones
// ===========================================================================
// Los símbolos de los botones dentro de un texto los dibujamos nosotros: los de la
// letra salen diminutos. Se deja un hueco del mismo ancho y se pintan encima.
static bool IsButton(wchar_t c) { return c == 0x2715 || c == 0x25A1 || c == 0x25CB; }  // ✕ □ ○

static std::wstring SymbolSpaced(const std::wstring& s) {
    std::wstring out;
    for (wchar_t c : s)
        if (IsButton(c)) out += L"\u2007\u2007";
        else out += c;
    return out;
}

static void DrawButtonSymbol(G::Graphics& g, wchar_t c, float cx, float cy, float side, const G::Color& color) {
    G::Pen pen(color, std::max(1.0f, U(side * 0.13f)));
    pen.SetLineJoin(G::LineJoinRound);
    const float h = side / 2;
    if (c == 0x25A1) {
        g.DrawRectangle(&pen, U(cx - h), U(cy - h), U(side), U(side));
    } else if (c == 0x25CB) {
        g.DrawEllipse(&pen, U(cx - h * 1.08f), U(cy - h * 1.08f), U(side * 1.08f), U(side * 1.08f));
    } else {
        g.DrawLine(&pen, U(cx - h), U(cy - h), U(cx + h), U(cy + h));
        g.DrawLine(&pen, U(cx - h), U(cy + h), U(cx + h), U(cy - h));
    }
}

static void TxtWrap(G::Graphics& g, const std::wstring& s, const std::wstring& fam, float sizeU, const G::Color& c,
                    float x, float y, float w, float h) {
    if (s.empty() || w <= 0) return;
    G::SolidBrush br(c);
    G::StringFormat fmt;
    fmt.SetLineAlignment(G::StringAlignmentCenter);
    fmt.SetTrimming(G::StringTrimmingEllipsisWord);
    const std::wstring text = SymbolSpaced(s);
    G::Font* font = FontU(fam, sizeU, G::FontStyleRegular);
    G::RectF box(U(x), U(y), U(w), U(h));
    if (text.size() != s.size()) {  // con símbolos: se centra a mano, para saber dónde queda cada línea
        fmt.SetLineAlignment(G::StringAlignmentNear);
        G::RectF used;
        if (g.MeasureString(text.c_str(), -1, font, box, &fmt, &used) == G::Ok && used.Height < box.Height) {
            box.Y += (box.Height - used.Height) / 2;
            box.Height = used.Height + 1;
        }
    }
    g.DrawString(text.c_str(), -1, font, box, &fmt, &br);
    const G::RectF cap = InkEm(fam.c_str(), L"H");  // centro de las mayúsculas desde arriba de la línea
    const float middle = (cap.Y + cap.Height / 2) * sizeU / 1000.0f;
    int at = 0;  // posición en el texto ya con huecos
    for (wchar_t ch : s) {
        if (!IsButton(ch)) {
            ++at;
            continue;
        }
        // El hueco da la posición a lo ancho; la altura, la letra de al lado
        // (un espacio no dice bien por dónde va la línea).
        int side = at + 2;
        while (side < static_cast<int>(text.size()) && (text[side] == L' ' || text[side] == 0x2007)) ++side;
        if (side >= static_cast<int>(text.size())) {
            side = at - 1;
            while (side > 0 && (text[side] == L' ' || text[side] == 0x2007)) --side;
        }
        const G::CharacterRange ranges[2] = {G::CharacterRange(at, 2), G::CharacterRange(std::max(0, side), 1)};
        fmt.SetMeasurableCharacterRanges(2, ranges);
        G::Region regions[2];
        G::RectF r, line;
        if (g.MeasureCharacterRanges(text.c_str(), -1, font, box, &fmt, 2, regions) == G::Ok &&
            regions[0].GetBounds(&r, &g) == G::Ok && regions[1].GetBounds(&line, &g) == G::Ok && r.Width > 0 &&
            line.Height > 0)
            DrawButtonSymbol(g, ch, (r.X + r.Width / 2) / U(1), line.Y / U(1) + middle,
                             sizeU * 0.66f, c);
        at += 2;
    }
}

static void FillU(G::Graphics& g, float x, float y, float w, float h, const G::Color& c) {
    G::SolidBrush b(c);
    g.FillRectangle(&b, U(x), U(y), U(w), U(h));
}

// Casilla del juego: cuadrada, con su icono.
static void DrawThumb(G::Graphics& g, float cx, float cy) {
    const float s = kTileU, x = cx - s / 2, y = cy - s / 2;
    FillU(g, x, y, s, s, kTrack);
    if (g_gameIcon) {
        g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
        g.DrawImage(g_gameIcon.get(), G::RectF(U(x), U(y), U(s), U(s)));
        return;
    }
    DrawIcon(g, HasGame() ? L"\uE7FC" : L"\uE7F4", cx, cy, 40, kText);
}

#include "app_compose.inc"

// ¿Todavía puede llegar? Si no, se pone una casilla tranquila con nuestra nota.
static bool CoverLoading(const std::string& url) {
    return !url.empty() && ytmwin::Downloader::Allowed(url) && !g_coverFailed.count(url);
}

// Portada dentro de una capa dibujada con GDI+ (menú principal).
static void DrawCover(G::Graphics& g, const std::string& url, float x, float cy, float s) {
    if (CoverEntry* e = CoverFind(url)) {
        G::Bitmap bmp(ytmwin::kCoverSide, ytmwin::kCoverSide, ytmwin::kCoverSide * 4, PixelFormat32bppPARGB,
                      reinterpret_cast<BYTE*>(e->px.data()));
        g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
        g.DrawImage(&bmp, G::RectF(U(x), U(cy - s / 2), U(s), U(s)));
        return;
    }
    G::SolidBrush hole(kHole);
    g.FillRectangle(&hole, U(x), U(cy - s / 2), U(s), U(s));
    if (!CoverLoading(url)) DrawIcon(g, L"\uE8D6", x + s / 2, cy, s * 0.55f, kSub);
}

// Portada de lo que suena ahora ("" = nada).
static std::string MusicCover() {
    if (!g_pear.Started() || g_ytm.status() != ytm::Status::Ready || g_signIn) return std::string();
    const ytm::State& s = g_ytm.state();
    return s.ready && s.playing && !s.video.empty() ? s.img : std::string();
}

// Casilla de Música: azul con una nota, o la portada si suena algo.
static void DrawMusicTile(G::Graphics& g, float cx, float cy) {
    const float s = kTileU;
    FillU(g, cx - s / 2, cy - s / 2, s, s, kTileBlue);
    const std::string url = MusicCover();
    if (!url.empty() && CoverFind(url)) DrawCover(g, url, cx - s / 2, cy, s);
    else DrawIcon(g, L"\uE8D6", cx, cy, 40, kText);
}

static const float kCtl = 30.0f;  // casilla de marcar y botón redondo

static void DrawCheckbox(G::Graphics& g, float x, float cy, bool on) {
    const float s = kCtl;
    G::GraphicsPath p;
    RoundPath(p, U(x), U(cy - s / 2), U(s), U(s), U(4));
    if (on) {
        G::SolidBrush fill(kText);
        g.FillPath(&fill, &p);
        G::Pen tick(kBg, U(4));
        tick.SetLineJoin(G::LineJoinRound);
        const G::PointF t[3] = {{U(x + 7), U(cy)}, {U(x + 13), U(cy + 6)}, {U(x + 23), U(cy - 6)}};
        g.DrawLines(&tick, t, 3);
    } else {
        G::Pen pen(kText, U(3));
        g.DrawPath(&pen, &p);
    }
}

static void DrawRadio(G::Graphics& g, float x, float cy, bool on) {
    const float s = kCtl;
    G::Pen pen(kText, U(3));
    g.DrawEllipse(&pen, U(x + 1.5f), U(cy - s / 2 + 1.5f), U(s - 3), U(s - 3));
    if (on) {
        G::SolidBrush dot(kText);
        g.FillEllipse(&dot, U(x + 8), U(cy - s / 2 + 8), U(s - 16), U(s - 16));
    }
}

static void DrawChevron(G::Graphics& g, float cx, float cy, float dir, const G::Color& c) {
    G::Pen pen(c, U(3));
    pen.SetLineJoin(G::LineJoinRound);
    const G::PointF t[3] = {{U(cx - 3 * dir), U(cy - 7)}, {U(cx + 4 * dir), U(cy)}, {U(cx - 3 * dir), U(cy + 7)}};
    g.DrawLines(&pen, t, 3);
}

// El icono de una app; mientras no llega, la ventana de siempre.
static void DrawAppIcon(G::Graphics& g, const Entry& e, float cx, float cy, const G::Color& color) {
    auto it = g_appIcons.find(e.appIcon);
    if (it == g_appIcons.end() || !it->second) {
        DrawIcon(g, e.icon, cx, cy, kIconBox, color);
        return;
    }
    const float s = 44;
    g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
    g.DrawImage(it->second.get(), G::RectF(U(cx - s / 2), U(cy - s / 2), U(s), U(s)));
}

// Foto de un amigo (o su inicial) con el puntito de estado dibujado encima.
static void DrawPerson(G::Graphics& g, const Entry& e, float cx, float cy) {
    const float s = 56, x = cx - s / 2;
    if (!e.image.empty() && CoverFind(e.image)) {
        DrawCover(g, e.image, x, cy, s);
    } else {
        FillU(g, x, cy - s / 2, s, s, kTileBlue);
        Txt(g, e.initial, kFontText, 28, G::FontStyleBold, kText, x, cy - s / 2, s, s, G::StringAlignmentCenter);
    }
    if (e.dot < 0) return;
    const G::Color dot = e.dot == 0 ? kGreen : e.dot == 1 ? kAmber : e.dot == 2 ? kRed : G::Color(255, 140, 148, 163);
    const float dx = x + s - 4, dy = cy + s / 2 - 4;
    G::SolidBrush ring(G::Color(255, kBg.GetR(), kBg.GetG(), kBg.GetB())), fill(dot);
    g.FillEllipse(&ring, U(dx - 11), U(dy - 11), U(22), U(22));
    g.FillEllipse(&fill, U(dx - 7.5f), U(dy - 7.5f), U(15), U(15));
}

// Una opción, igual en las dos columnas y en las pantallas de más adentro.
static void DrawEntry(G::Graphics& g, const Entry& e, const Slot& sl) {
    const float x = sl.x, y = sl.y, w = sl.w, h = sl.h;
    const float cy = y + h / 2;
    if (e.sep) FillU(g, x + 14, y + h + 10, w - 27, 2, kSep);
    const float right = RightEdge(x, w);
    if (e.kind == Kind::Info) {
        const float ix = IconCx(x) - 21;
        TxtWrap(g, e.label, kFontText, 23, kSub, ix, y, right - ix, h);
        return;
    }
    const TypeSizes& t = Type();
    const RowPlan p = PlanRow(e, x, w);
    const G::Color color = e.dim ? kDim : (e.lit ? kGreen : kText);
    const float icx = IconCx(x);
    if (e.thumb) DrawThumb(g, icx, cy);
    else if (e.tile) DrawMusicTile(g, icx, cy);
    else if (!e.appIcon.empty()) DrawAppIcon(g, e, icx, cy, color);
    else if (!e.initial.empty()) DrawPerson(g, e, icx, cy);
    else if (e.cover) DrawCover(g, e.image, icx - 28, cy, 56);
    else DrawIcon(g, e.icon, icx, cy, kIconBox, color);

    const float lx = TextX(x);
    const float ctl = (e.kind == Kind::Toggle || e.kind == Kind::Radio) ? kCtlSpace : 0.0f;
    const bool choice = e.kind == Kind::Choice;
    const bool two = !p.line2.empty() || choice;
    const float base = e.kind == Kind::Slider ? cy - 5 : (two ? cy - 1 : cy + t.capLabel / 2 - 1);
    const float second = cy + 28;
    float side = 0;
    if (p.side) side = PathText(g, e.detail, kFontLight, t.small, color, right, cy + t.capSmall / 2, 96, true) + 14;
    float marks = 0;  // micrófono apagado / sin sonido, a la derecha del nombre
    for (int bit : {2, 1}) {
        if (!(e.badges & bit)) continue;
        const float bx = right - marks - 14, by = base - t.capLabel / 2;
        DrawIcon(g, bit == 1 ? L"\uE720" : L"\uE74F", bx, by, 28, kAmber);
        if (bit == 1) {
            G::Pen slash(kAmber, U(2.5f));
            g.DrawLine(&slash, U(bx - 11), U(by - 11), U(bx + 11), U(by + 11));
        }
        marks += 34;
    }
    PathText(g, p.line1, kFontLight, t.label, color, lx, base, right - lx - ctl - side - marks);

    if (e.kind == Kind::Slider) {
        const std::wstring val = e.on ? L"Silenciado" : (e.valueText.empty() ? Percent(e.value) : e.valueText);
        const float ty = cy + 22;
        const float vw = InkW(e.on ? val : std::wstring(e.valueText.empty() ? L"100" : L"200 %"), kFontLight, t.small);
        PathText(g, val, kFontLight, t.small, e.on ? kAmber : color, right, ty + t.capSmall / 2, 200, true);
        const float tx = lx + 2, tw = right - vw - 18 - tx;
        FillRoundU(g, tx, ty - 2.5f, tw, 5, 2.5f, kTrack);
        const float v = std::max(0.0f, std::min(1.0f, e.value));
        if (v > 0.001f) FillRoundU(g, tx, ty - 2.5f, tw * v, 5, 2.5f, e.on ? kSub : kText);
        G::SolidBrush knob(e.on ? kSub : kText);
        g.FillEllipse(&knob, U(tx + tw * v - 9), U(ty - 9), U(18), U(18));
    } else if (choice) {
        const float scy = second - t.capSmall / 2;
        DrawChevron(g, lx + 5, scy, -1, kSub);
        const float vw = PathText(g, e.detail, kFontLight, t.small, color, lx + 24, second, right - lx - 48);
        DrawChevron(g, lx + 24 + vw + 17, scy, 1, kSub);
    } else {
        if (two) PathText(g, p.line2, kFontLight, t.small, kSub, lx, second, right - lx - ctl);
        if (e.kind == Kind::Toggle) DrawCheckbox(g, right - kCtl - 6, cy, e.on);
        else if (e.kind == Kind::Radio) DrawRadio(g, right - kCtl - 6, cy, e.on);
    }
}


// ===========================================================================
// Dibujo: pie (usuario, mando, batería, hora) y botones
// ===========================================================================
static void DrawAvatar(G::Graphics& g, float x, float cy, float s) {
    if (g_avatar) {
        g.SetInterpolationMode(G::InterpolationModeHighQualityBicubic);
        g.DrawImage(g_avatar.get(), G::RectF(U(x), U(cy - s / 2), U(s), U(s)));
        return;
    }
    FillU(g, x, cy - s / 2, s, s, kAvatarBg);
    std::wstring initial = g_userName.empty() ? L"?" : g_userName.substr(0, 1);
    CharUpperBuffW(&initial[0], 1);
    Txt(g, initial, kFontText, 26, G::FontStyleBold, kText, x, cy - s / 2, s, s, G::StringAlignmentCenter);
}

// Pila como la de la PS4: el borne a la izquierda y tres rayas que se llenan desde la derecha.
static void DrawBatteryIcon(G::Graphics& g, float cy) {
    int pct = 0;
    bool charging = false, full = false;
    if (!input::Battery(pct, charging, full)) return;
    const int bars = full || pct > 66 ? 3 : (pct > 33 ? 2 : 1);
    const bool low = !full && !charging && pct <= 10;
    const G::Color col = charging || full ? kGreen : (low ? kRed : kText);
    const float x = 475.0f, w = 40.0f, h = 26.0f, y = cy - h / 2;
    G::Pen pen(col, U(2.3f));
    g.DrawRectangle(&pen, U(x + 1.5f), U(y + 1.5f), U(w - 3), U(h - 3));
    FillU(g, x - 4, cy - 5, 4, 10, col);
    const float bw = (w - 12 - 6) / 3;  // dentro: 3 de trazo y 3 de hueco a cada lado
    for (int i = 0; i < bars; ++i) FillU(g, x + w - 6 - bw - i * (bw + 3), y + 6, bw, h - 12, col);
}

static std::wstring ClockText() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t clock[16];
    swprintf(clock, 16, L"%02d:%02d", t.wHour, t.wMinute);
    return clock;
}
static const float kClockEm = 25.0f;
// Borde izquierdo de lo que hay a la derecha del pie (reloj y candado).
static float FooterRightU() {
    float x = 969.0f - InkW(ClockText(), kFontLight, kClockEm);
    if (blocker::Enabled()) x -= 34.0f;
    return x;
}

static void DrawFooter(G::Graphics& g) {
    FillU(g, 0, FooterLineU(), 969, 2, kFootLine);
    const float cy = g_Hu - 79;  // 1001 a 1080
    const TypeSizes& t = Type();

    DrawAvatar(g, 96, cy, 48);
    PathText(g, g_userName, kFontLight, t.name, kText, 154, cy + t.capName / 2, 420 - 154 - 6);

    if (input::AnyConnected()) {
        PadShape(g, kText, U(445), U(cy + 0.75f), U(28), U(18.5f), U(2.3f));
        DrawBatteryIcon(g, cy);
    } else {
        PathText(g, L"Sin mando", kFontLight, 23, kSub, 431, cy + 8);
    }

    const std::wstring clock = ClockText();
    const float cw = PathText(g, clock, kFontLight, kClockEm, kText, 969, cy + 9, 200, true);
    if (blocker::Enabled()) DrawIcon(g, L"\uE72E", 969 - cw - 22, cy, 22, kSub);
}

// Botones: en el pie, entre x 540 y el reloj; si no caben, justo encima de la raya.
// (En el menú principal no se ponen.)
static void DrawHintList(G::Graphics& g, const std::vector<std::pair<std::wstring, std::wstring>>& hints) {
    if (hints.empty()) return;
    const float size = 22;
    float total = 0;
    std::vector<std::pair<float, float>> widths;
    for (const auto& h : hints) {
        float sw = h.first.size() == 1 && IsButton(h.first[0]) ? size * 0.9f
                                                               : MeasureU(g, h.first, kFontSym, size, G::FontStyleRegular);
        float ww = MeasureU(g, h.second, kFontText, size, G::FontStyleRegular);
        widths.push_back({sw, ww});
        total += sw + 7 + ww + 14;
    }
    total -= 14;
    float right = FooterRightU() - 22, cy = g_Hu - 79;
    if (total > right - 540) {
        right = 969;
        cy = FooterLineU() - 19;
    }
    float x = right - total;
    for (size_t i = 0; i < hints.size(); ++i) {
        if (hints[i].first.size() == 1 && IsButton(hints[i].first[0]))
            DrawButtonSymbol(g, hints[i].first[0], x + widths[i].first / 2, cy + 1, size * 0.7f, kText);
        else
            Txt(g, hints[i].first, kFontSym, size, G::FontStyleRegular, kText, x, cy - 18, widths[i].first + 4, 36);
        x += widths[i].first + 7;
        Txt(g, hints[i].second, kFontText, size, G::FontStyleRegular, kSub, x, cy - 18, widths[i].second + 6, 36);
        x += widths[i].second + 14;
    }
}

#include "app_player.inc"

#include "app_preload.inc"

#include "app_scene.inc"

#if PSMENU_VISTAS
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
    if (g_stack.empty() || !g_bits || g_viewCount >= 32 || g_exeDir.empty()) return;
    const Screen& cur = g_stack.back();
    std::wstring title = cur.title;
    if (g_panel.v < 1) return;
    if (cur.priv || (cur.main && g_flyKey == L"Party" && g_dc.status() == dc::Status::Ready)) return;
    if (cur.main) title += L" > " + g_flyKey + (cur.focus ? L" (dentro)" : L"");
    if (cur.player) title = PlayerViewName();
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
#else
static void MaybeSaveView() {}
#endif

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
    LogLine(g_avatar ? L"Usuario de Windows: con foto" : L"Usuario de Windows: sin foto");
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

// Iconos de las otras apps abiertas: se sacan en otro hilo para no frenar el menú.
static std::mutex g_iconMutex;
static std::condition_variable g_iconWake;
static std::deque<std::wstring> g_iconQueue;
static std::vector<std::pair<std::wstring, HICON>> g_iconDone;
static std::thread g_iconThread;
static bool g_iconStop = false;

static void IconWorker() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::unique_lock<std::mutex> lock(g_iconMutex);
    for (;;) {
        g_iconWake.wait(lock, [] { return g_iconStop || !g_iconQueue.empty(); });
        if (g_iconStop) break;
        const std::wstring path = g_iconQueue.front();
        g_iconQueue.pop_front();
        lock.unlock();
        HICON icon = nullptr;
        if (SHDefExtractIconW(path.c_str(), 0, 0, &icon, nullptr, 64) != S_OK) icon = nullptr;
        lock.lock();
        if (icon) g_iconDone.push_back({path, icon});
    }
    lock.unlock();
    CoUninitialize();
}

static void RequestAppIcon(const std::wstring& path) {
    if (g_appIcons.count(path)) return;
    g_appIcons[path] = nullptr;
    std::lock_guard<std::mutex> lock(g_iconMutex);
    g_iconQueue.push_back(path);
    if (!g_iconThread.joinable()) g_iconThread = std::thread(IconWorker);
    g_iconWake.notify_one();
}

static void TakeAppIcons() {
    std::vector<std::pair<std::wstring, HICON>> done;
    {
        std::lock_guard<std::mutex> lock(g_iconMutex);
        done.swap(g_iconDone);
    }
    for (auto& d : done) {
        g_appIcons[d.first] = IconToBitmap(d.second);
        DestroyIcon(d.second);
    }
    if (!done.empty()) MarkDirty();
}

static void StopAppIcons() {
    {
        std::lock_guard<std::mutex> lock(g_iconMutex);
        g_iconStop = true;
        g_iconWake.notify_one();
    }
    if (g_iconThread.joinable()) g_iconThread.join();
    for (auto& d : g_iconDone) DestroyIcon(d.second);
    g_iconDone.clear();
    g_appIcons.clear();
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
    if (!g_gameIcon) LogLine(L"Aviso: no se pudo sacar el icono del juego");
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
        g_sprites.clear();
        g_back.clear();
        for (auto& c : g_coverCache) c.second.scaled.clear();
    }
    g_Hu = hpx / g_k;
    int w = static_cast<int>(std::ceil(U(kPanelU + kShadowU)));
    w = std::min(w, static_cast<int>(g_monitor.right - g_monitor.left));
    EnsureSurface(w, hpx);
    g_snapSel = g_snapScene = true;
    g_transOn = false;
    MarkDirty();
}

// ===========================================================================
// Abrir y cerrar
// ===========================================================================
// Estadística de los fotogramas (para el registro al cerrar).
static int g_frames = 0;
static double g_frameSum = 0, g_frameMax = 0;

// La carpeta de sonidos que puede ir junto al programa.
static std::wstring ExtraSounds() { return g_exeDir.empty() ? std::wstring() : g_exeDir + L"\\PSMenu-Sonidos"; }

static void OpenMenu() {
    if (MenuVisible()) return;
    ReadMotionSetting();
    ULONGLONG now = GetTickCount64();
    // Si aún se estaba cerrando, se da la vuelta desde donde va (con lo mismo).
    if (g_anim == Anim::Closing && !g_stack.empty() && g_panel.v > 0) {
        if (g_afterClose) LogLine(L"Menu reabierto a medias: se cancela lo pendiente");
        g_afterClose = nullptr;
        g_afterCloseAt = 0;
        g_panel.target = 1;
        g_anim = Anim::Opening;
        blocker::SetMenuOpen(true);
        snd::Play(snd::Open);
        MarkDirty();
        return;
    }
    HWND fg = GetForegroundWindow();
    g_game = sys::Describe(fg);
    if (g_game.pid == GetCurrentProcessId()) g_game = sys::WindowInfo();
    g_mon = MonitorFromWindow(fg, MONITOR_DEFAULTTOPRIMARY);
    ApplyGeometry();
    LoadGameIcon();
    LoadCustomIcons();
    sys::SyncSounds();  // la copia instalada coge tus sonidos nuevos
    std::wstring report = snd::ReloadCustom(custom::SoundsFolder(), ExtraSounds());
    if (!report.empty()) LogLine(L"Sonidos:" + report);
    g_sprites.clear();
    g_sigChrome.clear();
    g_sigL.clear();
    g_sigR.clear();
    g_coverFade.clear();
    g_coverWaiting.clear();

    g_stack.clear();
    g_transOn = false;
    g_anim = Anim::Hidden;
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

    g_lastTimed = now;
    g_pop.Snap(0);
    g_snapSel = g_snapScene = true;
    g_panel.v = 0;
    g_panel.target = 1;
    g_clock.Reset();
    g_frames = 0;
    g_frameSum = g_frameMax = 0;
    RenderContent();
    g_dirty = false;
    UpdateTargets();
    ComposeScene();
    g_compose = false;
    ComposeBits();
    Logf(L"Menu abierto. Pantalla %ldx%ld, tamaño %ls%ls", g_monitor.right - g_monitor.left,
         g_monitor.bottom - g_monitor.top, kSizeName[g_sizeIdx],
         g_reduced ? L" (animaciones de Windows apagadas)" : L"");

    blocker::SetMenuOpen(true);
    snd::Play(snd::Open);
    Present(PanelAlpha(), 0);
    SetWindowPos(g_overlay, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    g_anim = Anim::Opening;
}

static void CloseMenu(bool sound) {
    if (!MenuVisible()) return;
    LogLine(L"Cerrando menu");
    blocker::SetMenuOpen(false);
    if (sound) snd::Play(snd::Close);
    g_anim = Anim::Closing;
    g_panel.target = 0;
}

static double g_lastLive = 0;

// Un fotograma: mueve lo que tenga que moverse y repinta lo justo. Parado no hace nada.
static void TickAnimation(ULONGLONG now) {
    if (g_soundOffAt && now >= g_soundOffAt) {
        if (g_anim == Anim::Hidden) snd::Sleep();
        g_soundOffAt = 0;
    }
    if (g_anim == Anim::Hidden) {
        g_clock.Reset();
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
        return;
    }
    if (g_anim != Anim::Closing) {
        if (now - g_lastTopmost > 500) {
            g_lastTopmost = now;
            SetWindowPos(g_overlay, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        if (now - g_lastTimed > 1000) {  // hora, batería y listas que cambian solas
            g_lastTimed = now;
            if (!g_stack.empty()) {
                Screen& s = g_stack.back();
                if (s.live) Rebuild();
                else if (s.main) RebuildFly(s);  // la columna derecha también se actualiza
            }
            MarkDirty();
        }
        if (!g_toast.empty() && now >= g_toastUntil) {
            g_toast.clear();
            MarkDirty();
        }
    }
    const double t0 = NowMs();
    if (g_dirty && g_anim != Anim::Closing) {
        g_dirty = false;
        RenderContent();
        UpdateTargets();
    }

    const bool moving = AnyMoving();
    if (!moving) g_clock.Reset();
    const float dt = moving ? g_clock.Tick(t0) : 0.0f;

    bool panel = false;
    if (g_panel.Moving()) {
        const bool opening = g_panel.target > 0.5f;
        g_panel.Step(dt, opening ? anim::kPanelOpenTau : anim::kPanelCloseTau, opening ? 0.0015f : 0.006f);
        panel = true;
        if (!g_panel.Moving()) {
            if (opening) {
                g_anim = Anim::Shown;
            } else {
                g_anim = Anim::Hidden;
                ShowWindow(g_overlay, SW_HIDE);
                g_hiddenAt = now;
                g_transOn = false;
                g_coverFade.clear();
                if (g_afterClose) g_afterCloseAt = now + 180;  // un respiro para que desaparezca del todo
                if (g_frames)
                    Logf(L"Animacion: %d fotogramas, media %.1f ms, maximo %.1f ms", g_frames, g_frameSum / g_frames,
                         g_frameMax);
                return;
            }
        }
    }
    const bool content = StepScene(dt) || g_compose;
    const bool outline = StepOutline(dt) | g_pop.Step(dt, anim::kPopTau, 0.03f);

    if (content || panel) {
        if (content) ComposeScene();
        g_compose = false;
        ComposeBits();
        Present(PanelAlpha(), 0);
        const double ms = NowMs() - t0;
        ++g_frames;
        g_frameSum += ms;
        g_frameMax = std::max(g_frameMax, ms);
    } else if (outline) {
        const RECT old = g_outlineRc;
        const RECT nw = OutlineBounds(CurrentSel());
        RECT d = {0, 0, 0, 0};
        UnionRect(&d, &old, &nw);
        RefreshRect(d);
        g_outlineRc = nw;
        PresentDirty(d);
    } else if (g_anim == Anim::Shown && t0 - g_lastLive >= 80) {  // progreso y barritas de sonido
        g_lastLive = t0;
        for (const RECT& r : PlayerLive()) {
            RefreshRect(r);
            g_outlineRc = OutlineBounds(CurrentSel());
            PresentDirty(r);
        }
    }
    if (g_anim == Anim::Shown && !AnyMoving()) MaybeSaveView();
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
    snd::Press press;
    if (PlayerOnTop()) return PlayerCross();
    ULONGLONG now = GetTickCount64();
    if (InMainLeft()) {  // ✕ en la lista izquierda = entrar en la columna derecha
        PressDip();
        if (EnterFly()) {
            snd::Play(snd::Section);
            MarkDirty();
        } else {
            snd::Play(snd::Bump);
        }
        return;
    }
    Entry* cur = CurrentEntry();
    if (!cur || !cur->press) return;
    Entry e = *cur;  // copia: la acción puede reconstruir la pantalla
    PressDip();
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
    snd::Press press;
    if (PlayerOnTop()) return PlayerSquare();
    if (InMainLeft()) return;
    Entry* cur = CurrentEntry();
    if (!cur || !cur->square) return;
    Entry e = *cur;
    ULONGLONG now = GetTickCount64();
    PressDip();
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
    snd::Press press;
    if (!repeat) g_bumped = false;
    if (PlayerOnTop()) return PlayerHorizontal(dir, repeat);
    if (InMainLeft()) {  // ▶ en la lista izquierda = entrar en el desplegable
        if (dir > 0 && !repeat && EnterFly()) {
            snd::Play(snd::Section);
            MarkDirty();
        } else if (!repeat) {
            BumpSound();
        }
        return;
    }
    Entry* cur = CurrentEntry();
    if (cur && cur->adjust) {
        Entry e = *cur;
        const bool end = e.kind == Kind::Slider && (dir > 0 ? e.value >= 0.999f : e.value <= 0.001f);
        e.adjust(dir);
        if (end) {
            BumpSound();
        } else {
            snd::Play(snd::SideMove);
            g_bumped = false;
        }
        g_pendingKey.clear();
        if (MenuVisible()) Refresh();
        return;
    }
    if (dir < 0 && !repeat && LeaveFly()) {  // ◀ dentro del desplegable = volver a la lista
        snd::Play(snd::Section);
        MarkDirty();
        return;
    }
    if (!repeat) BumpSound();
}

static void OnVertical(int dir, bool repeat) {
    snd::Press press;
    if (!repeat) g_bumped = false;
    if (PlayerOnTop()) return PlayerVertical(dir, repeat);
    if (MoveVertical(dir)) {
        snd::Play(snd::Move);
        g_bumped = false;
        MarkDirty();
    } else {
        BumpSound();
    }
}

static void OnCircle() {
    snd::Press press;
    if (PlayerOnTop()) return PlayerCircle();
    if (LeaveFly()) {
        snd::Play(snd::Section);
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
    TickMusic(now);
    TickDiscord(now);
    TakeAppIcons();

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
        if ((pressed & input::L1) && PlayerOnTop()) PlayerTab(-1);
        if ((pressed & input::R1) && PlayerOnTop()) PlayerTab(1);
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

// Copia el registro (el anterior y el actual) junto al programa o en Descargas.
static std::string ReadWholeFile(const std::wstring& path) {
    std::string out;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return out;
    char buf[16384];
    DWORD n = 0;
    while (ReadFile(f, buf, sizeof(buf), &n, nullptr) && n && out.size() < 4 * kLogMax) out.append(buf, n);
    CloseHandle(f);
    return out;
}

static bool WriteCopy(const std::wstring& dir, const std::string& text) {
    if (dir.empty() || lstrcmpiW(dir.c_str(), sys::DataDir().c_str()) == 0) return false;  // ahí está el original
    HANDLE f = CreateFileW((dir + L"\\PSMenu-registro.txt").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD w = 0;
    const bool ok = WriteFile(f, text.data(), static_cast<DWORD>(text.size()), &w, nullptr) && w == text.size();
    CloseHandle(f);
    return ok;
}

static void ExportLog() {
    LogLine(L"Registro: copiar pedido");
    std::string text = ReadWholeFile(g_logOldPath), now = ReadWholeFile(g_logPath);
    if (!text.empty() && now.rfind("\xEF\xBB\xBF", 0) == 0) now.erase(0, 3);
    text += now;
    if (WriteCopy(g_exeDir, text)) {
        Toast(L"Copiado: PSMenu-registro.txt, junto a PS Menu", 4500);
        return;
    }
    wchar_t* base = nullptr;
    std::wstring downloads;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &base)) && base) downloads = base;
    CoTaskMemFree(base);
    if (WriteCopy(downloads, text)) Toast(L"Copiado: PSMenu-registro.txt, en Descargas", 4500);
    else ErrorToast(L"No se pudo copiar el registro.");
}

// Todo lo que no puede quedarse a medias al salir: primero el mando, luego la música.
static void ShutdownAll(HWND hwnd) {
    static bool done = false;
    if (done) return;
    done = true;
    KillTimer(hwnd, TimerTick);
    KillTimer(hwnd, TimerRefresh);
    blocker::Disable();
    StopPear();  // Pear Desktop se cierra con PS Menu
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    g_dcLink.Stop();
    input::Shutdown();
    snd::Shutdown();
}

// El PC ha despertado: se vuelve a conectar todo sin que tengas que hacer nada.
static void ResumeFromSleep() {
    LogLine(L"El PC ha despertado: reconectando");
    g_prevMask = 0;
    g_psDownAt = 0;
    g_psHandled = false;
    g_repeatButton = 0;
    input::Reopen();
    blocker::Refresh();
    snd::DeviceChanged();
    g_autoRetries = 0;
    if (!g_pear.Started() && !g_startAt && sys::GetSetting(L"YtmSesion", 0) == 1 && !PearPath().empty()) {
        g_engineError.clear();
        g_startAt = GetTickCount64() + 5000;
    }
    if (g_dc.status() == dc::Status::Off) g_dcLink.Restart();
}

// Si el programa falla, lo último que hace es devolver el mando a los juegos.
static LONG WINAPI OnCrash(EXCEPTION_POINTERS*) {
    blocker::EmergencyRestore();
    return EXCEPTION_CONTINUE_SEARCH;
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
            if (g_overlay) DestroyWindow(g_overlay);
            ShutdownAll(hwnd);
            PostQuitMessage(0);
            return 0;
        case WM_QUERYENDSESSION:
            return TRUE;
        case WM_ENDSESSION:
            if (wp) {  // Windows se apaga o se cierra la sesión
                LogLine(L"Windows se cierra: deshaciendo el bloqueo");
                ShutdownAll(hwnd);
            }
            return 0;
        case WM_POWERBROADCAST:
            if (wp == PBT_APMRESUMEAUTOMATIC) ResumeFromSleep();
            return TRUE;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// Cierra versiones anteriores que sigan abiertas, esperando a que terminen del todo.
// false = hay una que no se deja cerrar.
static bool CloseOldCopies() {
    for (int copies = 0; copies < 4; ++copies) {
        HWND old = FindWindowW(L"PSMenuHost", nullptr);
        if (!old) return true;
        LogLine(L"Habia otra copia de PS Menu abierta: le pido que se cierre");
        DWORD pid = 0;
        GetWindowThreadProcessId(old, &pid);
        HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
        PostMessageW(old, WM_CLOSE, 0, 0);
        bool gone = false;
        if (process) {
            gone = WaitForSingleObject(process, 8000) == WAIT_OBJECT_0;
            CloseHandle(process);
        } else {
            for (int i = 0; i < 80 && IsWindow(old); ++i) ::Sleep(100);
            gone = !IsWindow(old);
        }
        if (!gone) break;
    }
    if (!FindWindowW(L"PSMenuHost", nullptr)) return true;
    LogLine(L"Aviso: la otra copia no se cerro");
    return false;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    g_inst = inst;
    bool quietStart = cmdLine && wcsstr(cmdLine, L"--inicio") != nullptr;

    StartLog();
    LogLine(std::wstring(L"PS Menu ") + kVersionText + L" abierto");

    SetUnhandledExceptionFilter(OnCrash);
    std::set_terminate([] {
        blocker::EmergencyRestore();
        abort();
    });

    if (!CloseOldCopies()) {
        if (!quietStart)
            MessageBoxW(nullptr,
                        L"Hay otra versión de PS Menu abierta y no se deja cerrar.\n\n"
                        L"Ciérrala desde su icono junto al reloj (clic derecho, Salir) o reinicia el PC, "
                        L"y vuelve a abrir esta.",
                        L"PS Menu", MB_OK | MB_ICONWARNING);
        return 0;
    }
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"PSMenu.App.Instance");
    bool taken = GetLastError() == ERROR_ALREADY_EXISTS;
    // Una copia anterior puede estar arrancando y no tener ventana todavía: se le da
    // un rato para que aparezca y se le pide que se cierre.
    for (int i = 0; i < 40 && taken; ++i) {
        if (mutex) CloseHandle(mutex);
        ::Sleep(500);
        CloseOldCopies();
        mutex = CreateMutexW(nullptr, TRUE, L"PSMenu.App.Instance");
        taken = GetLastError() == ERROR_ALREADY_EXISTS;
    }
    if (taken) {
        LogLine(L"Ya habia otra copia de esta version abierta; salgo");
        if (!quietStart)
            MessageBoxW(nullptr, L"PS Menu ya está abierto. Busca su icono junto al reloj.\n\nSi no lo ves, reinicia el PC y vuelve a abrirlo.", L"PS Menu",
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
    g_covers.SetCacheDir(sys::DataDir() + L"\\Portadas");
    ReadMotionSetting();
    {
        sys::SyncSounds();  // la copia instalada coge tus sonidos nuevos
        std::wstring report = snd::ReloadCustom(custom::SoundsFolder(), ExtraSounds());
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
    ScheduleEngine();
    LoadDiscord();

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
    g_covers.Stop();  // los hilos de las portadas, antes de apagar GDI+
    StopAppIcons();
    g_coverCache.clear();
    g_sprites.clear();
    g_layL = g_layR = Sprite();
    g_measure.reset();
    g_measureBmp.reset();
    G::GdiplusShutdown(g_gdiplusToken);
    CoUninitialize();
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    return 0;
}
