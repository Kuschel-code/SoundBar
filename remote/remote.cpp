// soundbar_remote – C API for other programs (sdk/include/soundbar/sb_remote.h).

#define SB_REMOTE_BUILD
#include "soundbar/sb_remote.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using sock_t = SOCKET;
constexpr sock_t kBad = INVALID_SOCKET;
#define SB_CLOSESOCK closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using sock_t = int;
constexpr sock_t kBad = -1;
#define SB_CLOSESOCK ::close
#endif

#include <atomic>
#include <condition_variable>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "sb/build_info.hpp"
#include "sb/engine/engine.hpp"

namespace {

struct Client {
    std::mutex call;  // one request at a time
    std::mutex m;
    std::condition_variable cv;
    sock_t s = kBad;
    std::thread reader;
    std::atomic<bool> connected{false};
    std::atomic<bool> dirty{true};
    int next_id = 1;
    std::map<int, nlohmann::json> replies;
    nlohmann::json meters;
    ~Client();  // a host that exits without sb_remote_logout must not abort on a joinable reader thread
};

Client& client() {
    static Client c;
    return c;
}

void read_loop(Client* c) {
    std::string buf;
    char chunk[8192];
    for (;;) {
        const auto n = ::recv(c->s, chunk, static_cast<int>(sizeof chunk), 0);
        if (n <= 0) break;
        buf.append(chunk, static_cast<std::size_t>(n));
        std::size_t p;
        while ((p = buf.find('\n')) != std::string::npos) {
            nlohmann::json j;
            try {
                j = nlohmann::json::parse(buf.substr(0, p));
            } catch (...) {
                j = nullptr;
            }
            buf.erase(0, p + 1);
            if (j.is_object() && j.contains("ev")) {
                c->dirty.store(true);
                continue;
            }
            if (j.is_object() && j.contains("id") && j["id"].is_number_integer()) {
                std::lock_guard<std::mutex> lk(c->m);
                c->replies[j["id"].get<int>()] = j;
                c->cv.notify_all();
            }
        }
    }
    c->connected.store(false);
    c->cv.notify_all();
}

bool send_all(sock_t s, const std::string& t) {
    std::size_t off = 0;
    while (off < t.size()) {
        const auto n = ::send(s, t.data() + off, static_cast<int>(t.size() - off), 0);
        if (n <= 0) return false;
        off += static_cast<std::size_t>(n);
    }
    return true;
}

nlohmann::json request(nlohmann::json req) {
    Client& c = client();
    std::lock_guard<std::mutex> call(c.call);
    if (!c.connected.load()) return {{"ok", false}, {"error", "not connected"}};
    int id;
    {
        std::lock_guard<std::mutex> lk(c.m);
        id = c.next_id++;
    }
    req["id"] = id;
    if (!send_all(c.s, req.dump() + "\n")) return {{"ok", false}, {"error", "send failed"}};
    std::unique_lock<std::mutex> lk(c.m);
    c.cv.wait_for(lk, std::chrono::seconds(3), [&] { return c.replies.count(id) != 0 || !c.connected.load(); });
    if (c.replies.count(id) == 0) return {{"ok", false}, {"error", "no reply"}};
    nlohmann::json r = c.replies[id];
    c.replies.erase(id);
    return r;
}

int code_of(const nlohmann::json& r) {
    if (r.value("ok", false)) return SB_REMOTE_OK;
    const std::string e = r.value("error", std::string());
    if (e == "not connected") return SB_REMOTE_NOT_CONNECTED;
    if (e.rfind("unknown parameter", 0) == 0) return SB_REMOTE_UNKNOWN_PARAMETER;
    if (r.contains("unknown") && !r["unknown"].empty()) return SB_REMOTE_UNKNOWN_PARAMETER;  // get with unknown names
    return SB_REMOTE_REFUSED;
}

}  // namespace

extern "C" {

int sb_remote_login(void) {
    Client& c = client();
    if (c.connected.load()) return SB_REMOTE_OK;
#ifdef _WIN32
    WSADATA d;
    WSAStartup(MAKEWORD(2, 2), &d);
#endif
    std::ifstream in(sb::engine::default_state_dir() / "control.json", std::ios::binary);
    if (!in) return SB_REMOTE_NO_ENGINE;
    nlohmann::json info;
    try {
        info = nlohmann::json::parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    } catch (...) {
        return SB_REMOTE_NO_ENGINE;
    }
    c.s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<unsigned short>(info.value("port", 0)));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (c.s == kBad || ::connect(c.s, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
        if (c.s != kBad) SB_CLOSESOCK(c.s);
        c.s = kBad;
        return SB_REMOTE_NO_ENGINE;
    }
    send_all(c.s, "SBCP/1 " + info.value("token", std::string()) + "\n");
    // Welcome line (no id): read it synchronously before starting the reader.
    std::string line;
    char ch;
    while (::recv(c.s, &ch, 1, 0) == 1 && ch != '\n') line += ch;
    if (line.find("\"welcome\"") == std::string::npos) {
        SB_CLOSESOCK(c.s);
        c.s = kBad;
        return SB_REMOTE_REFUSED;
    }
    c.connected.store(true);
    c.reader = std::thread(read_loop, &c);
    request({{"op", "hello"}, {"client", "remote-api"}});
    request({{"op", "subscribe"}, {"paths", {"strip[*]", "bus[*]", "fx", "recorder"}}});
    return SB_REMOTE_OK;
}

int sb_remote_logout(void) {
    Client& c = client();
    if (c.s != kBad) {
#ifdef _WIN32
        ::shutdown(c.s, SD_BOTH);
#else
        ::shutdown(c.s, SHUT_RDWR);
#endif
    }
    if (c.reader.joinable()) c.reader.join();
    if (c.s != kBad) SB_CLOSESOCK(c.s);
    c.s = kBad;
    c.connected.store(false);
    return SB_REMOTE_OK;
}

Client::~Client() { sb_remote_logout(); }

const char* sb_remote_version(void) { return sb::build_info().version; }

int sb_remote_set_float(const char* name, float value) {
    if (name == nullptr) return SB_REMOTE_UNKNOWN_PARAMETER;
    return code_of(request({{"op", "set"}, {"path", name}, {"value", value}}));
}

int sb_remote_get_float(const char* name, float* value) {
    if (name == nullptr || value == nullptr) return SB_REMOTE_UNKNOWN_PARAMETER;
    const auto r = request({{"op", "get"}, {"paths", {name}}});
    if (!r.value("ok", false) || !r.contains("values") || r["values"].empty()) return code_of(r) == SB_REMOTE_OK ? SB_REMOTE_UNKNOWN_PARAMETER : code_of(r);
    const auto& v = r["values"].begin().value();
    if (v.is_boolean()) *value = v.get<bool>() ? 1.0f : 0.0f;
    else if (v.is_number()) *value = v.get<float>();
    else return SB_REMOTE_UNKNOWN_PARAMETER;
    return SB_REMOTE_OK;
}

int sb_remote_set_string(const char* name, const char* value) {
    if (name == nullptr || value == nullptr) return SB_REMOTE_UNKNOWN_PARAMETER;
    return code_of(request({{"op", "set"}, {"path", name}, {"value", value}}));
}

int sb_remote_get_string(const char* name, char* buffer, int size) {
    if (name == nullptr || buffer == nullptr || size <= 0) return SB_REMOTE_UNKNOWN_PARAMETER;
    const auto r = request({{"op", "get"}, {"paths", {name}}});
    if (!r.value("ok", false) || !r.contains("values") || r["values"].empty()) return SB_REMOTE_UNKNOWN_PARAMETER;
    const auto& v = r["values"].begin().value();
    const std::string s = v.is_string() ? v.get<std::string>() : v.dump();
    if (static_cast<int>(s.size()) + 1 > size) return SB_REMOTE_BUFFER_TOO_SMALL;
    std::memcpy(buffer, s.c_str(), s.size() + 1);
    return SB_REMOTE_OK;
}

int sb_remote_script(const char* text) {
    if (text == nullptr) return SB_REMOTE_REFUSED;
    return code_of(request({{"op", "script"}, {"text", text}}));
}

int sb_remote_is_dirty(void) { return client().dirty.exchange(false) ? 1 : 0; }

int sb_remote_get_level(int kind, int index, int channel, float* db) {
    if (db == nullptr) return SB_REMOTE_REFUSED;
    const auto r = request({{"op", "meters"}});
    if (!r.value("ok", false)) return code_of(r);
    const auto& list = r[kind == 0 ? "strips" : "buses"];
    if (index < 0 || channel < 0 || static_cast<std::size_t>(index) >= list.size() ||
        static_cast<std::size_t>(channel) >= list[static_cast<std::size_t>(index)].size())
        return SB_REMOTE_UNKNOWN_PARAMETER;
    *db = list[static_cast<std::size_t>(index)][static_cast<std::size_t>(channel)].get<float>();
    return SB_REMOTE_OK;
}

}  // extern "C"
