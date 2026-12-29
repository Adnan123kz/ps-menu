// Cliente del Discord de tu PC (protocolo RPC local): estado, mensajes JSON y
// trozos. No usa Windows: se puede probar en Linux con un servidor de mentira.
// Aquí no se escribe nada en el registro: nunca salen claves, mensajes ni nombres.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace dc {

enum Opcode { kHandshake = 0, kFrame = 1, kClose = 2, kPing = 3, kPong = 4 };
constexpr size_t kMaxFrame = 4u * 1024 * 1024;

std::string Pack(int opcode, const std::string& payload);  // int32 LE, int32 LE, datos

// Junta los bytes que llegan en trozos cualesquiera.
class Framer {
public:
    void Feed(const char* data, size_t size);
    bool Next(int& opcode, std::string& payload);
    bool broken() const { return broken_; }  // tamaño imposible: hay que cortar
    void Reset();

private:
    std::string buffer_;
    bool broken_ = false;
};

// --- PKCE (RFC 7636, S256): no hace falta ninguna clave secreta ---
std::string Sha256(const std::string& data);  // 32 bytes
std::string Base64Url(const std::string& data);
std::string Challenge(const std::string& verifier);

// --- Lo que pega el usuario ---
bool ParseAppId(const std::string& clipboard, std::string& id);   // 17 a 20 cifras
// El ID que se usa al arrancar: el de ajustes; si no, el del permiso ya guardado; si no, ninguno.
std::string ChooseAppId(const std::string& setting, const std::string& fromTokens);
// La guía para conectar Discord, en el idioma del menú ("es", "de", "en", "ca").
std::string GuideUrl(const std::wstring& language);
bool ParseDmLink(const std::string& clipboard, std::string& id);  // enlace de un chat o su ID

std::string FormBody(const std::vector<std::pair<std::string, std::string>>& fields);

// Espera entre reintentos: 5, 10, 20, 40 y 60 segundos.
struct Backoff {
    uint32_t seconds = 0;
    uint32_t Next() {
        seconds = seconds ? (seconds * 2 > 60 ? 60 : seconds * 2) : 5;
        return seconds;
    }
    void Reset() { seconds = 0; }
};

enum class Status {
    Off,          // sin conexión con Discord (cerrado)
    Connecting,   // saludando o entrando con tu permiso guardado
    NeedAuth,     // conectado, falta que pulses "Conectar Discord"
    Authorizing,  // esperando a que aceptes en Discord
    Ready,
};

enum class Err { None, Denied, NotAllowed, PublicClient, Redirect, Timeout, Generic };
const char* ErrorText(Err e);  // en español, para enseñarlo

struct Tokens {
    std::string access, refresh, clientId;
    int64_t expires = 0;  // segundos desde 1970
    int rung = -1;        // qué juego de permisos funcionó (-1 = no se sabe)
    bool empty() const { return access.empty() && refresh.empty(); }
    std::string ToJson() const;
    static bool FromJson(const std::string& text, Tokens& out);
};

struct HttpRequest {
    int id = 0;
    std::string path;    // en discord.com
    std::string body;    // formulario
    std::string bearer;  // si no está vacío es una petición GET con tu permiso
};

// Juegos de permisos, del más completo al mínimo. Si Discord no admite uno se
// prueba el siguiente (nunca hacia atrás, así no puede repetirse sin fin).
//   0: todo                        3: sin amigos ni chats
//   1: sin chats                   4: además sin avisos de mensajes
//   2: sin amigos
constexpr int kRungs = 5;

enum class Presence { Online, Idle, Dnd, Offline, Unknown };

struct Friend {
    std::string id, name, avatar;  // avatar: código de la imagen ("" = no tiene)
    Presence presence = Presence::Unknown;
    std::string activity;          // a qué juega o qué hace
    int activityType = 0;
};

// Lectura defensiva de las listas que manda Discord (mandato no documentado).
// false = no es una lista.
bool ParseRelationships(const std::string& json, std::vector<Friend>& out);
bool ParseDmChannels(const std::string& json, std::map<std::string, std::string>& userToChannel);

// Identificador de Discord: solo cifras, de 17 a 20.
bool ValidId(const std::string& s);
// Enlace para abrir el chat (o el perfil si no se sabe cuál es). "" si no valen.
std::string ChatUrl(const std::string& dm, const std::string& user);
// Foto de un amigo en el servidor de imágenes de Discord. "" si no tiene o no vale.
std::string AvatarUrl(const std::string& user, const std::string& avatar);

enum class Friends { NoScope, Loading, Ready, Failed };

struct Member {
    std::string id, name;
    bool mute = false, deaf = false, speaking = false, localMute = false, self = false;
    int volume = 100;  // 0..200
};
struct Channel {
    std::string id, name;
    int people = -1;  // -1 = no se sabe
};
struct Guild {
    std::string id, name;
};

struct Event {
    enum Type {
        Error,         // err, stage y code
        Message,       // ha llegado un mensaje (no se guarda cuál)
        AlreadyIn,     // ya estás en otro canal; arg = canal pedido
        FriendFailed,  // no se pudo llamar a un amigo; arg = su chat
        FriendName,    // arg = su chat, name = su nombre
        SaveTokens,    // guardar (o borrar, si están vacíos) tokens()
        CallOk,        // has entrado en la llamada de un amigo; arg = su chat
        NoFriends,     // ningún juego de permisos con amigos ha funcionado
        Note,          // para el registro: stage, code y count (nada personal)
        SaveChats,     // guardar (o borrar, si no queda ninguno) ChatsJson()
        Learned,       // ya se sabe cuál es el chat de un amigo; arg = él, name = su nombre
        DmLookup,      // contestó la búsqueda de LookupDm; arg = el amigo, count 1 = hallado
    };
    Type type = Error;
    Err err = Err::None;
    std::string stage, arg, name;
    int code = 0, count = 0;
    bool isFriend = false;  // AlreadyIn: se estaba llamando a un amigo
};

class Client {
public:
    using Writer = std::function<bool(const std::string&)>;

    void SetClientId(const std::string& id) { clientId_ = id; }
    void SetTokens(const Tokens& t) { tokens_ = t; }
    const Tokens& tokens() const { return tokens_; }
    void SetStartRung(int rung) { startRung_ = rung < 0 || rung >= kRungs ? 0 : rung; }

    void Connect(Writer writer);  // la tubería se acaba de abrir
    void Disconnect();            // la tubería se ha cerrado
    void Feed(const char* data, size_t size);
    void Tick(uint64_t nowMs, int64_t unixSeconds);
    bool wantsClose() const { return wantsClose_; }  // hay que cerrar la tubería

    // Solo cuando pulsas "Conectar Discord". "verifier" es un texto al azar de 43+ letras.
    void Authorize(const std::string& verifier);
    // "Ver mis amigos": pide los permisos nuevos sin perder los de ahora. Después
    // hay que volver a abrir la tubería; si algo falla, se entra como antes.
    void Upgrade(const std::string& verifier);
    void CancelUpgrade();
    bool upgrading() const { return upgrade_ != 0; }

    bool friendScope() const { return relScope_; }
    bool dmScope() const { return dmScope_; }
    Friends friendsState() const { return friendsState_; }
    const std::vector<Friend>& friends() const { return friends_; }
    int onlineFriends() const;
    void RefreshFriends();  // como mucho cada 15 s
    std::string DmFor(const std::string& user) const;
    // Chats que ya se conocen (amigo -> chat): solo identificadores.
    void LoadChats(const std::string& json);
    std::string ChatsJson() const;
    size_t chatCount() const { return dm_.size(); }
    // Pregunta a discord.com cuál es el chat (2,5 s como mucho). false = no se puede.
    bool LookupDm(const std::string& user);
    void OpenChat(const std::string& channel);
    void HttpDone(int id, int status, const std::string& body);
    std::vector<HttpRequest> TakeHttp();
    std::vector<Event> TakeEvents();
    void Logout();  // borra los tokens e intenta anularlos

    Status status() const { return status_; }
    bool rejected() const { return rejected_; }  // Discord no acepta ese ID
    uint64_t revision() const { return revision_; }

    bool mute() const { return mute_; }
    bool deaf() const { return deaf_; }
    const std::string& channelId() const { return channelId_; }
    const std::string& channelName() const { return channelName_; }
    bool InCall() const { return !channelId_.empty(); }
    const std::vector<Member>& members() const { return members_; }
    const std::vector<Guild>& guilds() const { return guilds_; }
    bool guildsLoading() const { return guildsLoading_; }
    const std::vector<Channel>* channels(const std::string& guild) const;
    int unread() const { return unread_; }
    void ClearUnread();

    void ToggleMic();
    void ToggleSound();
    void Join(const std::string& channel, bool force, bool isFriend);
    void Leave();
    void LoadGuilds();
    void LoadChannels(const std::string& guild);
    void SetUserVolume(const std::string& user, int volume);
    void ToggleUserMute(const std::string& user);
    void FetchFriendName(const std::string& channel);

private:
    enum class Req {
        Authorize, Authenticate, VoiceSettings, SetVoice, Selected, Select, Guilds, Channels,
        ChannelPeople, FriendName, UserVoice, Subscribe, Unsubscribe, Relationships, MessageChat, SelectText
    };
    enum class Rest { Relationships, DmChannels, Dm };
    struct RestPending {
        Rest kind;
        uint64_t deadline = 0;
        std::string user;
    };
    struct Pending {
        Req kind;
        std::string arg, arg2;
        bool flag = false;
        uint64_t deadline = 0;
    };
    enum class Grant { None, Code, Refresh };

    void Send(int opcode, const std::string& payload);
    void Command(const char* cmd, const std::string& argsJson, Pending p, const char* evt = nullptr,
                 uint64_t timeoutMs = 10000);
    void Handle(int opcode, const std::string& payload);
    void Response(const Pending& p, bool ok, const void* data);  // data: const json*
    void Dispatch(const std::string& evt, const void* data);
    void Fail(Err e, const char* stage, int code);
    void Change() { ++revision_; }
    void SetStatus(Status s);
    void StartAuthorize(int rung);
    void Authenticate();
    void UpgradeFailed(Err e, const char* stage, int code);
    void Note(const char* stage, int code, int count);
    void RequestFriends();
    void RequestRest(Rest kind);
    void RestDone(const RestPending& r, int status, const std::string& body);
    enum class Way { Call, Message, Link, Api };
    bool Learn(const std::string& user, const std::string& channel, Way way);
    void Forget(const std::string& channel, const std::string& keep, const char* stage, int code);
    void LearnFromCall(const void* data);
    void LearnFromVoice(const std::string& user);
    void SaveChats();
    const Friend* FindFriend(const std::string& user) const;
    void SetFriends(std::vector<Friend>&& list);
    void RelationshipUpdate(const void* data);
    void StartRefresh();
    void ForgetTokens();
    void EnterReady();
    void SetChannel(const std::string& id, const std::string& name);
    void ChannelEvents(const std::string& channel, bool subscribe);
    void ResetSession();

    Writer writer_;
    Framer framer_;
    std::string clientId_, verifier_, selfId_, subscribed_;
    Tokens tokens_;
    Status status_ = Status::Off;
    uint64_t revision_ = 1, now_ = 0;
    int64_t unix_ = 0;
    bool wantsClose_ = false, rejected_ = false, greeted_ = false, refreshTried_ = false;
    bool notifications_ = true, relScope_ = false, dmScope_ = false;
    int startRung_ = 0, rung_ = 0;
    int upgrade_ = 0;  // 0 = no, 1 = esperando a reconectar, 2 = pidiendo permisos
    bool upgradeNotif_ = true;  // ¿tenías avisos al pulsar "Ver mis amigos"?
    Tokens candidate_;  // permiso nuevo, aún sin comprobar
    uint64_t authSentAt_ = 0, friendsAsked_ = 0, dmAsked_ = 0;
    std::vector<Friend> friends_;
    Friends friendsState_ = Friends::NoScope;
    bool rpcFriendsFailed_ = false;
    std::map<std::string, std::string> dm_;  // amigo -> chat directo
    std::string owner_;                      // de qué cuenta son esos chats
    std::string dmCall_;                     // llamada privada en la que estás
    std::set<std::string> notDm_;            // canales con avisos que no son chats privados
    std::set<std::string> apiMiss_;          // amigos cuyo chat no se vuelve a preguntar
    bool apiOff_ = false;                    // discord.com no deja preguntar (hasta cerrar)
    uint64_t apiWait_ = 0;                   // Discord pidió esperar (429)
    std::map<int, RestPending> rest_;
    uint64_t greetDeadline_ = 0;
    int nextNonce_ = 1, nextHttp_ = 1;
    std::map<std::string, Pending> pending_;
    std::vector<HttpRequest> http_;
    std::vector<Event> events_;
    Grant grant_ = Grant::None;
    int grantId_ = 0;
    uint64_t grantDeadline_ = 0;

    bool mute_ = false, deaf_ = false, guildsLoading_ = false;
    std::string channelId_, channelName_;
    std::vector<Member> members_;
    std::vector<Guild> guilds_;
    std::map<std::string, std::vector<Channel>> channels_;
    int unread_ = 0;
};

}  // namespace dc
