// Parte de Windows para Discord: su tubería local, las peticiones a discord.com
// y el archivo cifrado. Todo va en otros hilos: el menú nunca espera.
#pragma once
#include <windows.h>

#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "discord.h"

namespace dcwin {

struct Message {
    enum Type { Opened, Data, Closed, Http };
    Type type = Data;
    std::string data;  // bytes de la tubería o respuesta de discord.com
    int id = 0, status = 0;
};

class Link {
public:
    ~Link() { Stop(); }
    void SetWanted(bool wanted);  // conectar (y seguir intentándolo) o no
    void Restart();               // cerrar y volver a conectar ya
    void ResetBackoff();          // ha ido bien: la próxima espera empieza en 5 s
    bool Write(const std::string& bytes);
    void Close();                 // cerrar la tubería (se reintenta con su espera)
    void Post(const dc::HttpRequest& request);
    std::vector<Message> Take();
    void Stop();

private:
    struct State;
    static void PipeThread(std::shared_ptr<State> s);
    static void HttpThread(std::shared_ptr<State> s);
    void Ensure();
    std::shared_ptr<State> state_;
    std::vector<std::thread> threads_;
};

// ¿Es un programa de Discord? (solo el nombre del archivo, sin carpeta)
bool AllowedServer(const std::wstring& exeName);

// Cifrado con tu usuario de Windows (DPAPI). Escritura "de golpe".
bool SaveSecret(const std::wstring& path, const std::string& data);
bool LoadSecret(const std::wstring& path, std::string& data);
std::string RandomBytes(size_t count);

}  // namespace dcwin
