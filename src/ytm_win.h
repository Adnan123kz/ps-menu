// Parte de Windows para YouTube Music: abrir Pear Desktop con la tubería privada
// y bajar las portadas.
#pragma once
#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ytmwin {

// Ruta del Pear Desktop instalado ("" si no se encuentra).
// "configured" es la ruta que hayas puesto a mano en ajustes.ini.
std::wstring FindPear(const std::wstring& configured);

// ¿Hay ya una copia abierta? (con otra abierta no podemos conectarnos)
bool IsRunning(const std::wstring& exePath);

// Pear Desktop abierto por PS Menu. Hablan solo por dos tuberías heredadas:
// no se abre ningún puerto de red. Normalmente va escondido: sin ventana ni botón
// en la barra de tareas. Solo se enseña para iniciar sesión.
class Player {
public:
    ~Player() { Stop(); }
    bool Start(const std::wstring& exePath, bool hidden, std::wstring& error);
    void Stop();  // lo cierra (lo hemos abierto nosotros)
    bool Connected() const { return started_ && !broken_; }
    bool Started() const { return started_; }
    bool Write(const std::string& message);  // añade el separador
    std::string Take();                      // bytes recibidos desde la última vez
    DWORD pid() const { return pid_; }
    HWND Window();  // su ventana principal, aunque esté escondida (o nullptr)
    void Tick(ULONGLONG now);  // vuelve a esconder las ventanas que aparezcan
    bool Hidden() const { return hidden_; }
    HWND Show();   // deja de esconder y enseña la ventana (nullptr si aún no hay)
    void Hide();   // esconde sus ventanas y las que salgan después
    int TakeHiddenCount();  // cuántas ventanas se han escondido (para el registro)

private:
    static void CALLBACK OnShow(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
    void HideOne(HWND w);
    void HideAll();

    HANDLE toChild_ = nullptr, fromChild_ = nullptr, process_ = nullptr;
    HANDLE job_ = nullptr;  // si PS Menu muere de golpe, Windows cierra Pear (no queda escondido)
    HWINEVENTHOOK hook_ = nullptr;
    HWND main_ = nullptr, lastFront_ = nullptr;
    DWORD pid_ = 0;
    std::thread reader_;
    std::mutex lock_;
    std::string inbox_;
    std::atomic<bool> broken_{false}, readerDone_{false};
    bool started_ = false;
    bool hidden_ = true;
    int hiddenCount_ = 0;
    ULONGLONG startedAt_ = 0, nextLook_ = 0;
};

// Portadas: las baja (solo https de los servidores de miniaturas de Google), las
// guarda en disco y las deja ya decodificadas, todo en otros hilos.
constexpr int kCoverSide = 226;

enum class Priority { Visible = 0, Near = 1, Background = 2 };
enum class Source { Disk, Network, Failed };

struct Cover {
    std::string url;
    Source source = Source::Failed;
    std::vector<uint32_t> pixels;  // kCoverSide x kCoverSide, premultiplicado (vacío si falló)
    bool diskOnly = false;         // solo se ha guardado en disco (sin decodificar)
};

class Downloader {
public:
    ~Downloader() { Stop(); }
    static bool Allowed(const std::string& url);
    void SetCacheDir(const std::wstring& dir) { cacheDir_ = dir; }  // antes del primer pedido
    // Pide una portada. Repetir el pedido no hace nada (salvo subirle la prioridad).
    // diskOnly: dejarla guardada en disco sin ocupar memoria.
    // false = no se admite (dirección rara o acaba de fallar): no habrá respuesta.
    bool Request(const std::string& url, Priority priority, bool diskOnly = false);
    std::vector<Cover> TakeReady();  // las terminadas desde la última vez
    void Stop();                     // antes de apagar GDI+; tarda como mucho ~2 s

private:
    struct State;
    static void Run(std::shared_ptr<State> s);
    std::wstring cacheDir_;
    std::shared_ptr<State> state_;
    std::vector<std::thread> workers_;
};

}  // namespace ytmwin
