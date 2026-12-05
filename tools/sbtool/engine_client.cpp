// sbtool commands that talk to a running soundbar-engine through its line protocol (SBCP/1).

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "sb/engine/engine.hpp"
#include "sb/error.hpp"
#include "sb/utf8.hpp"

namespace {

#ifdef _WIN32
using sock_t = SOCKET;
constexpr sock_t kBad = INVALID_SOCKET;
void close_sock(sock_t s) { closesocket(s); }
#else
using sock_t = int;
constexpr sock_t kBad = -1;
void close_sock(sock_t s) { ::close(s); }
#endif

class Connection {
public:
    Connection(int port, const std::string& token) {
#ifdef _WIN32
        WSADATA d;
        WSAStartup(MAKEWORD(2, 2), &d);
#endif
        s_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s_ == kBad) throw sb::Error("socket() failed");
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(static_cast<unsigned short>(port));
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (::connect(s_, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0)
            throw sb::Error("engine not reachable on port " + std::to_string(port) + " – is soundbar-engine running?");
        send("SBCP/1 " + token + "\n");
        const auto w = line();
        if (w.value("ok", false) != true) throw sb::Error("engine refused the connection: " + w.value("error", std::string("?")));
    }
    ~Connection() { close_sock(s_); }

    nlohmann::json request(const nlohmann::json& j) {
        send(j.dump() + "\n");
        for (;;) {
            auto r = line();
            if (!r.contains("ev")) return r;
        }
    }
    nlohmann::json line() {
        char chunk[4096];
        std::size_t p;
        while ((p = buf_.find('\n')) == std::string::npos) {
            const auto n = ::recv(s_, chunk, static_cast<int>(sizeof chunk), 0);
            if (n <= 0) throw sb::Error("connection closed by the engine");
            buf_.append(chunk, static_cast<std::size_t>(n));
        }
        const std::string l = buf_.substr(0, p);
        buf_.erase(0, p + 1);
        return nlohmann::json::parse(l);
    }

private:
    void send(const std::string& t) {
        std::size_t off = 0;
        while (off < t.size()) {
            const auto n = ::send(s_, t.data() + off, static_cast<int>(t.size() - off), 0);
            if (n <= 0) throw sb::Error("sending failed");
            off += static_cast<std::size_t>(n);
        }
    }
    sock_t s_ = kBad;
    std::string buf_;
};

}  // namespace

// cmd: send | script | status | meters | devices | watch
int engine_command(const std::string& cmd, const std::vector<std::string>& pos, const std::optional<std::string>& port_opt,
                   const std::optional<std::string>& token_opt, const std::optional<std::string>& state_dir_opt) {
    int port = 0;
    std::string token;
    if (port_opt) port = std::stoi(*port_opt);
    if (token_opt) token = *token_opt;
    if (port == 0 || token.empty()) {
        const auto dir = state_dir_opt ? sb::path_from_utf8(*state_dir_opt) : sb::engine::default_state_dir();
        std::ifstream in(dir / "control.json", std::ios::binary);
        if (!in) throw sb::Error("no running engine found (" + sb::path_to_utf8(dir / "control.json") + " is missing)");
        const auto info = nlohmann::json::parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
        if (port == 0) port = info.value("port", 0);
        if (token.empty()) token = info.value("token", std::string());
    }
    Connection c(port, token);
    nlohmann::json req;
    if (cmd == "send") {
        if (pos.empty()) throw sb::Error("JSON request is missing");
        req = nlohmann::json::parse(pos[0]);
    } else if (cmd == "script") {
        if (pos.empty()) throw sb::Error("script text is missing");
        std::string text;
        for (const auto& p : pos) text += p + "\n";
        req = {{"op", "script"}, {"text", text}};
    } else if (cmd == "watch") {
        c.request({{"op", "subscribe"}, {"paths", pos.empty() ? std::vector<std::string>{"strip[*]", "bus[*]"} : pos}});
        for (;;) std::cout << c.line().dump() << std::endl;
    } else {
        req = {{"op", cmd}};
    }
    const auto r = c.request(req);
    std::cout << r.dump(2) << "\n";
    return r.value("ok", false) ? 0 : 1;
}
