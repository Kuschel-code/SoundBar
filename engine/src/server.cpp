#include "sb/engine/server.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using sock_t = SOCKET;
constexpr sock_t kBadSock = INVALID_SOCKET;
#define SB_CLOSESOCK closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
using sock_t = int;
constexpr sock_t kBadSock = -1;
#define SB_CLOSESOCK ::close
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>

#include "sb/platform.hpp"
#include "sb/websocket.hpp"

namespace sb::engine {

struct Server::Connection {
    sock_t s = kBadSock;
    enum class Kind { pending, ws, line } kind = Kind::pending;
    std::mutex write_mutex;
    ControlClient client;
    std::atomic<bool> open{true};
};

namespace {

std::atomic<int> g_active{0};

#ifdef _WIN32
struct WsaInit {
    WsaInit() {
        WSADATA d;
        WSAStartup(MAKEWORD(2, 2), &d);
    }
    ~WsaInit() { WSACleanup(); }
};
WsaInit& wsa() {
    static WsaInit w;
    return w;
}
#endif

bool send_all(sock_t s, const std::string& data) {
    std::size_t off = 0;
    while (off < data.size()) {
#ifdef _WIN32
        const int n = ::send(s, data.data() + off, static_cast<int>(data.size() - off), 0);
#else
        const auto n = ::send(s, data.data() + off, data.size() - off, MSG_NOSIGNAL);
#endif
        if (n <= 0) return false;
        off += static_cast<std::size_t>(n);
    }
    return true;
}

long recv_some(sock_t s, char* buf, std::size_t size) {
#ifdef _WIN32
    return ::recv(s, buf, static_cast<int>(size), 0);
#else
    return static_cast<long>(::recv(s, buf, size, 0));
#endif
}

void set_timeouts(sock_t s) {
#ifdef _WIN32
    DWORD ms = 3000;
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&ms), sizeof ms);
#else
    timeval tv{3, 0};
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof one);
}

bool equal_ct(const std::string& a, const std::string& b) {
    if (a.size() != b.size() || a.empty()) return false;
    unsigned char d = 0;
    for (std::size_t i = 0; i < a.size(); ++i) d |= static_cast<unsigned char>(a[i] ^ b[i]);
    return d == 0;
}

std::string content_type(const std::filesystem::path& p) {
    const std::string e = p.extension().string();
    if (e == ".html") return "text/html; charset=utf-8";
    if (e == ".js" || e == ".mjs") return "text/javascript; charset=utf-8";
    if (e == ".css") return "text/css; charset=utf-8";
    if (e == ".json") return "application/json";
    if (e == ".svg") return "image/svg+xml";
    if (e == ".png") return "image/png";
    if (e == ".woff2") return "font/woff2";
    if (e == ".ico") return "image/x-icon";
    return "application/octet-stream";
}

std::string http_response(int code, const std::string& reason, const std::string& type, const std::string& body) {
    std::string r = "HTTP/1.1 " + std::to_string(code) + " " + reason + "\r\n";
    r += "Content-Type: " + type + "\r\n";
    r += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    r += "Cache-Control: no-cache\r\nX-Content-Type-Options: nosniff\r\n";
    r += "Content-Security-Policy: default-src 'self'; connect-src 'self' ws: wss:; img-src 'self' data:; style-src 'self' 'unsafe-inline'\r\n";
    r += "Connection: close\r\n\r\n";
    return r + body;
}

}  // namespace

std::string make_token() {
    unsigned char b[32];
    if (!secure_random(b, sizeof b)) {
        const auto t = static_cast<unsigned long long>(std::chrono::steady_clock::now().time_since_epoch().count());
        for (std::size_t i = 0; i < sizeof b; ++i) b[i] = static_cast<unsigned char>(t >> ((i % 8) * 8));
    }
    static const char* hex = "0123456789abcdef";
    std::string s;
    for (unsigned char c : b) {
        s += hex[c >> 4];
        s += hex[c & 15];
    }
    return s;
}

Server::Server(Engine& engine, ServerOptions opt) : engine_(engine), opt_(std::move(opt)) {}

Server::~Server() { stop(); }

bool Server::start(std::string& error) {
#ifdef _WIN32
    wsa();
#endif
    sock_t s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == kBadSock) {
        error = "socket() failed";
        return false;
    }
#ifndef _WIN32
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#else
    BOOL excl = TRUE;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&excl), sizeof excl);
#endif
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<unsigned short>(opt_.port));
    addr.sin_addr.s_addr = htonl(opt_.lan ? INADDR_ANY : INADDR_LOOPBACK);
    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 || ::listen(s, 16) != 0) {
        SB_CLOSESOCK(s);
        error = "port " + std::to_string(opt_.port) + " is not available";
        return false;
    }
    socklen_t len = sizeof addr;
    getsockname(s, reinterpret_cast<sockaddr*>(&addr), &len);
    port_ = ntohs(addr.sin_port);
    listen_ = static_cast<std::intptr_t>(s);
    running_.store(true);
    engine_.on_change([this](const std::string& key, const nlohmann::json& v, const std::string& src) { broadcast(key, v, src); });
    accept_ = std::thread([this] { accept_loop(); });
    return true;
}

void Server::stop() {
    if (!running_.exchange(false)) return;
    if (listen_ != -1) {
        const auto s = static_cast<sock_t>(listen_);
#ifdef _WIN32
        ::shutdown(s, SD_BOTH);
#else
        ::shutdown(s, SHUT_RDWR);
#endif
        SB_CLOSESOCK(s);
        listen_ = -1;
    }
    if (accept_.joinable()) accept_.join();
    {
        std::lock_guard<std::mutex> lk(conn_mutex_);
        for (auto& c : conns_) {
            c->open.store(false);
#ifdef _WIN32
            ::shutdown(c->s, SD_BOTH);
#else
            ::shutdown(c->s, SHUT_RDWR);
#endif
        }
    }
    for (int i = 0; i < 300 && g_active.load() > 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
}

void Server::accept_loop() {
    const auto ls = static_cast<sock_t>(listen_);
    while (running_.load()) {
        sockaddr_in peer{};
        socklen_t len = sizeof peer;
        const sock_t s = ::accept(ls, reinterpret_cast<sockaddr*>(&peer), &len);
        if (s == kBadSock) {
            if (!running_.load()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            continue;
        }
        set_timeouts(s);
        auto c = std::make_shared<Connection>();
        c->s = s;
        {
            std::lock_guard<std::mutex> lk(conn_mutex_);
            conns_.push_back(c);
        }
        g_active.fetch_add(1);
        std::thread([this, c] {
            serve(c);
            {
                std::lock_guard<std::mutex> lk(conn_mutex_);
                conns_.erase(std::remove(conns_.begin(), conns_.end(), c), conns_.end());
            }
            SB_CLOSESOCK(c->s);
            g_active.fetch_sub(1);
        }).detach();
    }
}

void Server::broadcast(const std::string& key, const nlohmann::json& value, const std::string& source) {
    std::vector<std::shared_ptr<Connection>> targets;
    {
        std::lock_guard<std::mutex> lk(conn_mutex_);
        targets = conns_;
    }
    for (auto& c : targets) {
        if (!c->open.load() || c->kind == Connection::Kind::pending || !c->client.hello) continue;
        const nlohmann::json ev = Control::event_for(c->client, key, value, source);
        if (ev.is_null()) continue;
        const std::string text = ev.dump();
        std::lock_guard<std::mutex> lk(c->write_mutex);
        if (!send_all(c->s, c->kind == Connection::Kind::ws ? websocket_frame(WsOpcode::text, text) : text + "\n")) c->open.store(false);
    }
}

void Server::serve(std::shared_ptr<Connection> c) {
    std::string buf;
    char chunk[8192];
    // Read the first line / request head.
    for (;;) {
        if (buf.rfind("SBCP/1 ", 0) == 0 && buf.find('\n') != std::string::npos) break;
        if (buf.find("\r\n\r\n") != std::string::npos) break;
        if (buf.size() > 16384) return;
        const long n = recv_some(c->s, chunk, sizeof chunk);
        if (n <= 0) return;
        buf.append(chunk, static_cast<std::size_t>(n));
    }

    auto send_line = [&](const nlohmann::json& j) {
        std::lock_guard<std::mutex> lk(c->write_mutex);
        return send_all(c->s, j.dump() + "\n");
    };

    if (buf.rfind("SBCP/1 ", 0) == 0) {
        const std::size_t nl = buf.find('\n');
        std::string token = buf.substr(7, nl - 7);
        if (!token.empty() && token.back() == '\r') token.pop_back();
        buf.erase(0, nl + 1);
        if (!equal_ct(token, opt_.token)) {
            send_line({{"ok", false}, {"error", "invalid token"}});
            return;
        }
        c->client.name = "sbcp";
        c->kind = Connection::Kind::line;
        send_line({{"ok", true}, {"op", "welcome"}, {"protocol", kControlProtocol}});
        for (;;) {
            std::size_t pos;
            while ((pos = buf.find('\n')) != std::string::npos) {
                std::string line = buf.substr(0, pos);
                buf.erase(0, pos + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty()) continue;
                nlohmann::json req;
                try {
                    req = nlohmann::json::parse(line);
                } catch (const nlohmann::json::exception&) {
                    send_line({{"ok", false}, {"error", "invalid JSON"}});
                    continue;
                }
                c->client.hello = true;  // line clients may skip hello
                if (!send_line(engine_.handle(req, c->client))) return;
            }
            if (!c->open.load()) return;
            const long n = recv_some(c->s, chunk, sizeof chunk);
            if (n <= 0) return;
            buf.append(chunk, static_cast<std::size_t>(n));
        }
    }

    const std::size_t head_end = buf.find("\r\n\r\n") + 4;
    const auto req = parse_http_request(std::string_view(buf).substr(0, head_end));
    if (!req) {
        std::lock_guard<std::mutex> lk(c->write_mutex);
        send_all(c->s, http_response(400, "Bad Request", "text/plain", "bad request\n"));
        return;
    }
    buf.erase(0, head_end);

    if (req->path == "/ws") {
        const std::string origin = req->header("origin");
        const std::string port_suffix = ":" + std::to_string(port_);
        const bool origin_ok = origin.empty() || (origin.size() > port_suffix.size() &&
                                                  origin.compare(origin.size() - port_suffix.size(), port_suffix.size(), port_suffix) == 0);
        const std::string key = req->header("sec-websocket-key");
        if (!equal_ct(req->query_param("token"), opt_.token) || !origin_ok || key.empty()) {
            std::lock_guard<std::mutex> lk(c->write_mutex);
            send_all(c->s, http_response(403, "Forbidden", "text/plain", "forbidden\n"));
            return;
        }
        {
            std::lock_guard<std::mutex> lk(c->write_mutex);
            if (!send_all(c->s, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " +
                                    websocket_accept(key) + "\r\n\r\n"))
                return;
        }
        c->client.name = "ws";
        c->kind = Connection::Kind::ws;
        WsDecoder dec;
        auto send_ws = [&](WsOpcode op, const std::string& text) {
            std::lock_guard<std::mutex> lk(c->write_mutex);
            return send_all(c->s, websocket_frame(op, text));
        };
        std::string pending = buf;
        for (;;) {
            for (auto& m : dec.feed(pending)) {
                if (m.op == WsOpcode::close) {
                    send_ws(WsOpcode::close, "");
                    return;
                }
                if (m.op == WsOpcode::ping) {
                    send_ws(WsOpcode::pong, m.payload);
                    continue;
                }
                if (m.op != WsOpcode::text) continue;
                nlohmann::json reply;
                try {
                    reply = engine_.handle(nlohmann::json::parse(m.payload), c->client);
                } catch (const nlohmann::json::exception&) {
                    reply = {{"ok", false}, {"error", "invalid JSON"}};
                }
                if (!send_ws(WsOpcode::text, reply.dump())) return;
            }
            if (!dec.error().empty() || !c->open.load()) return;
            const long n = recv_some(c->s, chunk, sizeof chunk);
            if (n <= 0) return;
            pending.assign(chunk, static_cast<std::size_t>(n));
        }
    }

    // Static files of the web UI.
    std::string body, type = "text/plain";
    int code = 404;
    std::string reason = "Not Found";
    if (req->method == "GET" && !opt_.ui_dir.empty() && req->path.find("..") == std::string::npos) {
        std::string rel = req->path == "/" ? "/index.html" : req->path;
        const std::filesystem::path file = opt_.ui_dir / std::filesystem::path(rel.substr(1)).lexically_normal();
        std::error_code ec;
        if (std::filesystem::is_regular_file(file, ec)) {
            std::ifstream in(file, std::ios::binary);
            body.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            type = content_type(file);
            code = 200;
            reason = "OK";
        }
    }
    if (code == 404) body = "not found\n";
    std::lock_guard<std::mutex> lk(c->write_mutex);
    send_all(c->s, http_response(code, reason, type, body));
}

}  // namespace sb::engine
