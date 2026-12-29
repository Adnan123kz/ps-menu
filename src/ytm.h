// YouTube Music a través de Pear Desktop (protocolo de depuración por tubería).
// Esta parte no usa Windows: se puede probar en Linux.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace ytm {

struct Item {
    std::string title, sub, img;          // UTF-8
    std::string video, playlist, browse;  // qué abrir o reproducir
    bool selected = false;
    int index = -1;  // posición en la cola
};

struct Section {
    std::string title;
    std::vector<Item> items;
};

struct State {
    bool ready = false;   // hay reproductor
    bool logged = false;  // con tu cuenta
    bool playing = false;
    bool muted = false;
    std::string title, artist, video, img, like, repeat, list;
    int time = 0, dur = 0, volume = 0;
};

struct Page {
    bool loading = false;
    std::string error;
    std::vector<Section> sections;
    uint64_t at = 0;  // cuándo llegó
    // YouTube Music aún se está cargando: se vuelve a pedir sola un rato, sin enseñar error.
    uint64_t firstTry = 0, retryAt = 0;
};

enum class Status {
    Off,      // Pear Desktop no está conectado
    Waiting,  // conectado, pero aún no está en music.youtube.com (arrancando o iniciando sesión)
    Ready,
};

class Client {
public:
    // Envía un mensaje (la función añade lo que haga falta para separarlo).
    using Writer = std::function<bool(const std::string&)>;

    void Connect(Writer writer, std::string bridgeScript);
    void Disconnect();
    void Feed(const char* data, size_t size);  // bytes recibidos, en trozos cualesquiera
    void Tick(uint64_t now);                   // llamar a menudo
    void SetActive(bool active) {              // con el menú cerrado se mira con menos frecuencia
        if (active && !active_) nextState_ = 0;
        active_ = active;
    }

    Status status() const { return status_; }
    const State& state() const { return state_; }
    uint64_t revision() const { return revision_; }  // cambia cuando hay algo nuevo que dibujar

    // Listas: "home", "charts", "library", "queue" o el identificador de una playlist o álbum.
    void Load(const std::string& key);
    const Page* Get(const std::string& key) const;
    void Reload(const std::string& key);  // "Reintentar": la pide otra vez ya

    void Toggle() { Command("toggle()"); }
    void Next() { Command("next()"); }
    void Previous() { Command("prev()"); }
    void Like() { Command("like()"); }
    void Shuffle() { Command("shuffle()"); }
    void Repeat() { Command("repeat()"); }
    void SetVolume(int volume);
    void Play(const std::string& video, const std::string& playlist);
    void Jump(int index);

private:
    struct Pending {
        std::function<void(bool ok, const void* result)> done;  // result: const json*
        uint64_t at = 0;
    };

    void Send(const std::string& method, const std::string& paramsJson, bool toPage,
              std::function<void(bool, const void*)> done);
    // Ejecuta window.__psmenu.<call> en la página (inyecta el puente si falta).
    void Eval(const std::string& call, std::function<void(bool, const void*)> done, bool retry = true);
    void Command(const std::string& call);
    void Handle(const std::string& message);
    void SetStatus(Status s);
    void ResetPage();

    Writer writer_;
    std::string bridge_;
    std::string buffer_;
    std::string session_;
    int failedPolls_ = 0;  // seguidas; la pestaña puede haberse quedado muerta
    std::map<int, Pending> pending_;
    std::map<std::string, Page> pages_;
    State state_;
    Status status_ = Status::Off;
    uint64_t revision_ = 1;
    uint64_t now_ = 0;
    uint64_t nextTargets_ = 0, nextState_ = 0;
    int nextId_ = 1;
    bool attaching_ = false, polling_ = false, active_ = true;
};

}  // namespace ytm
