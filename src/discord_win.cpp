#include "discord_win.h"

#include <bcrypt.h>
#include <wincrypt.h>
#include <winhttp.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>

namespace dcwin {

struct Link::State {
    std::mutex lock;
    std::condition_variable http_wake, done;
    HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);  // para el hilo de la tubería
    std::atomic<bool> stop{false};
    bool wanted = false, close = false, restart = false, open = false;
    int alive = 0;
    dc::Backoff backoff;
    std::deque<std::string> out;
    std::vector<Message> in;
    std::deque<dc::HttpRequest> requests;
    ~State() {
        if (wake) CloseHandle(wake);
    }
};

bool AllowedServer(const std::wstring& exeName) {
    for (const wchar_t* ok : {L"Discord.exe", L"DiscordPTB.exe", L"DiscordCanary.exe"})
        if (lstrcmpiW(exeName.c_str(), ok) == 0) return true;
#ifdef PSMENU_PRUEBA_TUBERIA
    // Solo en la prueba con el servidor de mentira; la versión normal no lleva esto.
    if (lstrcmpiW(exeName.c_str(), L"fake_discord.exe") == 0) return true;
#endif
    return false;
}

namespace {

// ¿Quién está al otro lado? Sin estar seguro no se le manda nada.
bool ServerIsDiscord(HANDLE pipe) {
    ULONG pid = 0;
    if (!GetNamedPipeServerProcessId(pipe, &pid) || !pid) return false;
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return false;
    wchar_t path[1024];
    DWORD size = 1024;
    const bool ok = QueryFullProcessImageNameW(proc, 0, path, &size) != FALSE;
    CloseHandle(proc);
    if (!ok) return false;
    std::wstring name(path, size);
    const size_t cut = name.find_last_of(L"\\/");
    if (cut != std::wstring::npos) name = name.substr(cut + 1);
    return AllowedServer(name);
}

HANDLE OpenDiscordPipe() {
    for (int i = 0; i < 10; ++i) {
        const std::wstring name = L"\\\\.\\pipe\\discord-ipc-" + std::to_wstring(i);
        // SECURITY_IDENTIFICATION: el otro lado no puede hacerse pasar por ti.
        HANDLE h = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                               FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        if (ServerIsDiscord(h)) return h;
        CloseHandle(h);
    }
    return INVALID_HANDLE_VALUE;
}

std::string HttpCall(HINTERNET session, const dc::HttpRequest& r, int& status) {
    status = 0;
    std::string out;
    HINTERNET conn = WinHttpConnect(session, L"discord.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!conn) return out;
    const std::wstring path(r.path.begin(), r.path.end());
    const bool get = !r.bearer.empty();
    HINTERNET req = WinHttpOpenRequest(conn, get ? L"GET" : L"POST", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (req) {
        DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
        DWORD code = 0, size = sizeof(code);
        std::wstring headers = L"Content-Type: application/x-www-form-urlencoded\r\n";
        if (get) headers = L"Authorization: Bearer " + std::wstring(r.bearer.begin(), r.bearer.end()) + L"\r\n";
        if (WinHttpSendRequest(req, headers.c_str(), static_cast<DWORD>(-1),
                               get ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(r.body.data()),
                               get ? 0 : static_cast<DWORD>(r.body.size()),
                               get ? 0 : static_cast<DWORD>(r.body.size()), 0) &&
            WinHttpReceiveResponse(req, nullptr) &&
            WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &size,
                                nullptr)) {
            status = static_cast<int>(code);
            char buf[4096];
            DWORD n = 0;
            while (WinHttpReadData(req, buf, sizeof(buf), &n) && n && out.size() < 4u * 1024 * 1024) out.append(buf, n);
        }
        WinHttpCloseHandle(req);
    }
    WinHttpCloseHandle(conn);
    return out;
}

}  // namespace

void Link::PipeThread(std::shared_ptr<State> s) {
    HANDLE readEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE writeEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    auto push = [&](Message::Type type, const std::string& data) {
        std::lock_guard<std::mutex> g(s->lock);
        Message m;
        m.type = type;
        m.data = data;
        s->in.push_back(std::move(m));
    };
    ULONGLONG next = 0;  // cuándo volver a intentarlo
    while (!s->stop) {
        bool wanted;
        {
            std::lock_guard<std::mutex> g(s->lock);
            wanted = s->wanted;
            if (s->restart) next = 0;
            s->restart = s->close = false;
            s->out.clear();
        }
        const ULONGLONG now = GetTickCount64();
        if (!wanted || now < next) {
            WaitForSingleObject(s->wake, wanted ? static_cast<DWORD>(next - now) : INFINITE);
            continue;
        }
        HANDLE pipe = OpenDiscordPipe();
        if (pipe == INVALID_HANDLE_VALUE) {
            std::lock_guard<std::mutex> g(s->lock);
            next = now + s->backoff.Next() * 1000ull;
            continue;
        }
        {
            std::lock_guard<std::mutex> g(s->lock);
            s->open = true;
        }
        push(Message::Opened, "");

        char buf[16384];
        OVERLAPPED ro = {};
        ro.hEvent = readEvent;
        bool reading = false, alive = true;
        while (alive && !s->stop) {
            std::deque<std::string> out;
            {
                std::lock_guard<std::mutex> g(s->lock);
                if (s->close || s->restart || !s->wanted) break;
                out.swap(s->out);
            }
            for (const std::string& data : out) {
                OVERLAPPED wo = {};
                wo.hEvent = writeEvent;
                ResetEvent(writeEvent);
                DWORD n = 0;
                BOOL ok = WriteFile(pipe, data.data(), static_cast<DWORD>(data.size()), nullptr, &wo);
                if (!ok && GetLastError() != ERROR_IO_PENDING) {
                    alive = false;
                    break;
                }
                if (WaitForSingleObject(writeEvent, 5000) != WAIT_OBJECT_0) {
                    CancelIoEx(pipe, &wo);
                    alive = false;
                }
                if (!GetOverlappedResult(pipe, &wo, &n, TRUE) || n != data.size()) alive = false;
                if (!alive) break;
            }
            if (!alive) break;
            if (!reading) {
                ResetEvent(readEvent);
                if (!ReadFile(pipe, buf, sizeof(buf), nullptr, &ro) && GetLastError() != ERROR_IO_PENDING) break;
                reading = true;
            }
            const HANDLE wait[2] = {readEvent, s->wake};
            const DWORD r = WaitForMultipleObjects(2, wait, FALSE, INFINITE);
            if (r == WAIT_OBJECT_0) {
                DWORD n = 0;
                reading = false;
                if (!GetOverlappedResult(pipe, &ro, &n, FALSE) || !n) break;
                push(Message::Data, std::string(buf, n));
            } else if (r != WAIT_OBJECT_0 + 1) {
                break;
            }
        }
        if (reading) {
            DWORD n = 0;
            CancelIoEx(pipe, &ro);
            GetOverlappedResult(pipe, &ro, &n, TRUE);
        }
        CloseHandle(pipe);
        {
            std::lock_guard<std::mutex> g(s->lock);
            s->open = false;
            next = s->restart ? 0 : GetTickCount64() + s->backoff.Next() * 1000ull;
            s->restart = false;
        }
        push(Message::Closed, "");
    }
    CloseHandle(readEvent);
    CloseHandle(writeEvent);
    std::lock_guard<std::mutex> g(s->lock);
    --s->alive;
    s->done.notify_all();
}

void Link::HttpThread(std::shared_ptr<State> s) {
    HINTERNET session =
        WinHttpOpen(L"PSMenu", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session) WinHttpSetTimeouts(session, 5000, 5000, 5000, 8000);
    std::unique_lock<std::mutex> g(s->lock);
    for (;;) {
        s->http_wake.wait(g, [&] { return s->stop || !s->requests.empty(); });
        if (s->requests.empty()) break;  // al salir se terminan las que queden
        const dc::HttpRequest r = s->requests.front();
        s->requests.pop_front();
        g.unlock();
        Message m;
        m.type = Message::Http;
        m.id = r.id;
        if (session) m.data = HttpCall(session, r, m.status);
        g.lock();
        s->in.push_back(std::move(m));
    }
    g.unlock();
    if (session) WinHttpCloseHandle(session);
    g.lock();
    --s->alive;
    s->done.notify_all();
}

void Link::Ensure() {
    if (state_) return;
    state_ = std::make_shared<State>();
    state_->alive = 2;
    threads_.emplace_back(&Link::PipeThread, state_);
    threads_.emplace_back(&Link::HttpThread, state_);
}

void Link::SetWanted(bool wanted) {
    if (!wanted && !state_) return;
    Ensure();
    std::lock_guard<std::mutex> g(state_->lock);
    state_->wanted = wanted;
    SetEvent(state_->wake);
}

void Link::Restart() {
    if (!state_) return;
    std::lock_guard<std::mutex> g(state_->lock);
    state_->restart = true;
    state_->backoff.Reset();
    SetEvent(state_->wake);
}

void Link::ResetBackoff() {
    if (!state_) return;
    std::lock_guard<std::mutex> g(state_->lock);
    state_->backoff.Reset();
}

bool Link::Write(const std::string& bytes) {
    if (!state_) return false;
    std::lock_guard<std::mutex> g(state_->lock);
    if (!state_->open || state_->out.size() > 500) return false;
    state_->out.push_back(bytes);
    SetEvent(state_->wake);
    return true;
}

void Link::Close() {
    if (!state_) return;
    std::lock_guard<std::mutex> g(state_->lock);
    if (!state_->open) return;
    state_->close = true;
    SetEvent(state_->wake);
}

void Link::Post(const dc::HttpRequest& request) {
    Ensure();
    std::lock_guard<std::mutex> g(state_->lock);
    state_->requests.push_back(request);
    state_->http_wake.notify_all();
}

std::vector<Message> Link::Take() {
    std::vector<Message> out;
    if (!state_) return out;
    std::lock_guard<std::mutex> g(state_->lock);
    out.swap(state_->in);
    return out;
}

void Link::Stop() {
    if (!state_) return;
    bool all;
    {
        std::unique_lock<std::mutex> g(state_->lock);
        state_->stop = true;
        SetEvent(state_->wake);
        state_->http_wake.notify_all();
        all = state_->done.wait_for(g, std::chrono::milliseconds(2000), [this] { return state_->alive == 0; });
    }
    for (auto& t : threads_) {
        if (all) t.join();
        else t.detach();  // atascado en la red: se irá solo
    }
    threads_.clear();
    state_.reset();
}

bool SaveSecret(const std::wstring& path, const std::string& data) {
    DATA_BLOB in = {static_cast<DWORD>(data.size()), reinterpret_cast<BYTE*>(const_cast<char*>(data.data()))};
    DATA_BLOB out = {};
    if (!CryptProtectData(&in, L"PSMenu", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
    const std::wstring tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    bool ok = f != INVALID_HANDLE_VALUE;
    if (ok) {
        DWORD n = 0;
        ok = WriteFile(f, out.pbData, out.cbData, &n, nullptr) && n == out.cbData;
        CloseHandle(f);
        ok = ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
        if (!ok) DeleteFileW(tmp.c_str());
    }
    LocalFree(out.pbData);
    return ok;
}

bool LoadSecret(const std::wstring& path, std::string& data) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    std::vector<BYTE> buf(256 * 1024);  // la lista de chats puede ser larga
    DWORD n = 0;
    const bool read = ReadFile(f, buf.data(), static_cast<DWORD>(buf.size()), &n, nullptr) && n > 0 && n < buf.size();
    CloseHandle(f);
    if (!read) return false;
    DATA_BLOB in = {n, buf.data()}, out = {};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
    data.assign(reinterpret_cast<char*>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return true;
}

std::string RandomBytes(size_t count) {
    std::string out(count, '\0');
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&out[0]), static_cast<ULONG>(count),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        out.clear();
    return out;
}

}  // namespace dcwin
