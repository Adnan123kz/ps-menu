// ===========================================================================
// Preparar el PC desde el menú: se lanza este mismo programa con --preparar
// (se incluye desde app_main.cpp; el trabajo está en setup.cpp)
// ===========================================================================
enum class PearSetup { Idle, Running, Failed, Done };
static HANDLE g_driverSetup = nullptr;  // "--preparar drivers" en marcha
static HANDLE g_musicSetup = nullptr;   // "--preparar musica" en marcha
static PearSetup g_pearSetup = PearSetup::Idle;
static lang::K g_pearSetupWhy = lang::S_SETUP_FAILED;  // por qué falló

static void ForgetPearPath();  // en app_music.inc

// nullptr si no se pudo lanzar (GetLastError dice por qué).
static HANDLE LaunchSetup(const wchar_t* what, bool asAdmin) {
    wchar_t self[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (!n || n >= MAX_PATH) return nullptr;
    const std::wstring args = std::wstring(L"--preparar ") + what;
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = asAdmin ? L"runas" : L"open";
    info.lpFile = self;
    info.lpParameters = args.c_str();
    info.nShow = SW_HIDE;
    return ShellExecuteExW(&info) ? info.hProcess : nullptr;
}

// Las claves de los dos servicios están pero alguno no contesta: falta reiniciar.
static bool DriversWaitReboot() {
    return setup::DriversInstalled() && !blocker::DriversRespond();
}

static void InstallDrivers() {
    if (g_driverSetup) return;
    AfterClose([] {
        g_driverSetup = LaunchSetup(L"drivers", true);
        if (g_driverSetup) {
            LogLine(L"Preparar: instalando drivers");
            return;
        }
        const DWORD error = GetLastError();
        LogLine(L"Preparar: no se pudo lanzar, error " + std::to_wstring(error));
        ErrorToast(error == ERROR_CANCELLED ? T(lang::S_SETUP_DENIED)
                                            : T(lang::S_SETUP_FAILED),
                   4000);
    });
}

static void InstallPear() {
    if (g_musicSetup) return;
    g_musicSetup = LaunchSetup(L"musica", false);
    g_pearSetup = g_musicSetup ? PearSetup::Running : PearSetup::Failed;
    g_pearSetupWhy = lang::S_SETUP_FAILED;
    LogLine(g_musicSetup ? L"Preparar: instalando YouTube Music" : L"Preparar: no se pudo lanzar la instalacion");
    if (MenuVisible()) Rebuild();
}

// true una sola vez, cuando termina; deja el código en "code".
static bool SetupEnded(HANDLE& process, int& code) {
    if (!process || WaitForSingleObject(process, 0) != WAIT_OBJECT_0) return false;
    DWORD exit = setupc::kInstallerFailed;
    GetExitCodeProcess(process, &exit);
    CloseHandle(process);
    process = nullptr;
    code = static_cast<int>(exit);
    LogLine(L"Preparar: termino con codigo " + std::to_wstring(code));
    return true;
}

static void TickSetup() {
    int code = 0;
    if (SetupEnded(g_driverSetup, code)) {
        g_driverText = blocker::DriverReport();
        LogLine(L"Drivers: " + lang::ForLog(g_driverText));
        g_blockMessage.clear();
        if (code == setupc::kReboot) Toast(T(lang::S_RESTART_TO_FINISH), 5000);
        else if (code == setupc::kInstalled || code == setupc::kAlready) Toast(T(lang::S_SETUP_DONE), 3000);
        else if (code == setupc::kNoDownload) ErrorToast(T(lang::S_SETUP_NO_DOWNLOAD), 5000);
        else if (code == setupc::kUnsupported) ErrorToast(T(lang::S_SETUP_UNSUPPORTED), 5000);
        else ErrorToast(T(lang::S_SETUP_FAILED), 5000);
        if (MenuVisible()) Rebuild();
    }
    if (SetupEnded(g_musicSetup, code)) {
        const bool ok = !setupc::Failed(code);
        ForgetPearPath();
        g_pearSetup = ok ? PearSetup::Done : PearSetup::Failed;
        g_pearSetupWhy = code == setupc::kNoDownload ? lang::S_SETUP_NO_DOWNLOAD : lang::S_SETUP_FAILED;
        if (MenuVisible()) Rebuild();
    }
}
