#include "sb/engine/server.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using sock_t = SOCKET;
constexpr sock_t kBadSock = INVALID_SOCKET;
#define SB_CLOSESOCK closesocket
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
using sock_t = int;
constexpr sock_t kBadSock = -1;
#define SB_CLOSESOCK ::close
#endif

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <system_error>

#include "sb/platform.hpp"
#include "sb/sha256.hpp"
#include "sb/utf8.hpp"
#include "sb/websocket.hpp"

namespace sb::engine {

struct Server::Connection {
    sock_t s = kBadSock;
    bool local = false;
    bool master = false;  // desktop UI/sbtool (control.json token) – may pair devices
    enum class Kind { pending, ws, line } kind = Kind::pending;
    std::mutex write_mutex;
    ControlClient client;       // owned by the connection worker
    ControlClient subscribed;   // snapshot used by broadcast under write_mutex
    std::atomic<bool> open{true};
};

namespace {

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

bool send_all(sock_t s, std::string_view data) {
    std::size_t off = 0;
    while (off < data.size()) {
#ifdef _WIN32
        const int n = ::send(s, data.data() + off, static_cast<int>(data.size() - off), 0);
#elif defined(MSG_NOSIGNAL)
        const auto n = ::send(s, data.data() + off, data.size() - off, MSG_NOSIGNAL);
#else
        const auto n = ::send(s, data.data() + off, data.size() - off, 0);
#endif
        if (n <= 0) return false;
        off += static_cast<std::size_t>(n);
    }
    return true;
}

bool set_nonblocking(sock_t socket, bool enabled) {
#ifdef _WIN32
    u_long mode = enabled ? 1 : 0;
    return ioctlsocket(socket, FIONBIO, &mode) == 0;
#else
    const int flags = fcntl(socket, F_GETFL);
    return flags >= 0 && fcntl(socket, F_SETFL, enabled ? flags | O_NONBLOCK : flags & ~O_NONBLOCK) == 0;
#endif
}

int wait_for_read(sock_t socket) {
#ifdef _WIN32
    fd_set readers;
    FD_ZERO(&readers);
    FD_SET(socket, &readers);
    timeval wait{0, 200000};
    return ::select(0, &readers, nullptr, nullptr, &wait);
#else
    pollfd listener{socket, POLLIN, 0};
    return ::poll(&listener, 1, 200);
#endif
}

long recv_some(const Server::Connection& connection, char* buf, std::size_t size) {
    // Keep an idle peer from holding up shutdown while it waits on a blocking receive.
    while (connection.open.load()) {
        const int ready = wait_for_read(connection.s);
        if (ready < 0 || !connection.open.load()) break;
        if (ready == 0) continue;
#ifdef _WIN32
        return ::recv(connection.s, buf, static_cast<int>(size), 0);
#else
        return static_cast<long>(::recv(connection.s, buf, size, 0));
#endif
    }
    return 0;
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
#ifdef SO_NOSIGPIPE
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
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
    r += "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n";
    r += "Content-Security-Policy: default-src 'self'; connect-src 'self' ws: wss:; img-src 'self' data:; style-src 'self' 'unsafe-inline'\r\n";
    r += "Connection: close\r\n\r\n";
    return r + body;
}

struct ByteRange { std::uint64_t first, last; };

std::optional<ByteRange> byte_range(const std::string& header, std::uint64_t size) {
    if (size == 0) return std::nullopt;
    if (header.empty()) return ByteRange{0, size - 1};
    if (!header.starts_with("bytes=")) return std::nullopt;
    const std::string_view value = std::string_view(header).substr(6);
    const auto dash = value.find('-');
    if (dash == std::string_view::npos) return std::nullopt;
    const auto number = [](std::string_view s, std::uint64_t& n) {
        if (s.empty()) return false;
        const auto result = std::from_chars(s.data(), s.data() + s.size(), n);
        return result.ec == std::errc{} && result.ptr == s.data() + s.size();
    };
    const auto tail = value.substr(dash + 1);
    if (dash == 0) {
        std::uint64_t length;
        if (!number(tail, length) || length == 0) return std::nullopt;
        return ByteRange{size - std::min(length, size), size - 1};
    }
    std::uint64_t first, last = size - 1;
    if (!number(value.substr(0, dash), first) || first >= size || (!tail.empty() && !number(tail, last)) || last < first)
        return std::nullopt;
    return ByteRange{first, std::min(last, size - 1)};
}

void send_preview(sock_t socket, const HttpRequest& req, const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    const auto end = input.tellg();
    if (!input || end <= 0) {
        send_all(socket, http_response(404, "Not Found", "text/plain", "recording preview unavailable\n"));
        return;
    }
    const auto size = static_cast<std::uint64_t>(static_cast<std::streamoff>(end));
    const auto range_header = req.header("range");
    const auto range = byte_range(range_header, size);
    if (!range) {
        send_all(socket, "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */" + std::to_string(size) +
                             "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        return;
    }
    const bool partial = !range_header.empty();
    std::uint64_t left = range->last - range->first + 1;
    std::string response = partial ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
    response += "Content-Type: audio/wav\r\nAccept-Ranges: bytes\r\nCache-Control: no-store\r\n"
                "Cross-Origin-Resource-Policy: same-origin\r\nX-Content-Type-Options: nosniff\r\n"
                "Content-Length: " + std::to_string(left) + "\r\n";
    if (partial) response += "Content-Range: bytes " + std::to_string(range->first) + "-" + std::to_string(range->last) + "/" + std::to_string(size) + "\r\n";
    if (!send_all(socket, response + "Connection: close\r\n\r\n") || req.method == "HEAD") return;
    input.seekg(static_cast<std::streamoff>(range->first));
    char buffer[32768];
    while (left > 0) {
        input.read(buffer, static_cast<std::streamsize>(std::min<std::uint64_t>(left, sizeof buffer)));
        const auto count = input.gcount();
        if (count <= 0 || !send_all(socket, std::string_view(buffer, static_cast<std::size_t>(count)))) return;
        left -= static_cast<std::uint64_t>(count);
    }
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
    if (!set_nonblocking(s, true)) {
        SB_CLOSESOCK(s);
        error = "could not set the control listener to nonblocking mode";
        return false;
    }
    socklen_t len = sizeof addr;
    getsockname(s, reinterpret_cast<sockaddr*>(&addr), &len);
    port_ = ntohs(addr.sin_port);
    listen_ = static_cast<std::intptr_t>(s);
    load_devices();
    running_.store(true);
    change_listener_ = engine_.on_change([this](const std::string& key, const nlohmann::json& v, const std::string& src) {
        broadcast(key, v, src);
    });
    accept_ = std::thread([this, listener = listen_] { accept_loop(listener); });
    return true;
}

void Server::stop() {
    if (!running_.exchange(false)) return;
    // Let accept finish before closing the listener. Winsock does not support a concurrent closesocket.
    if (accept_.joinable()) accept_.join();
    if (listen_ != -1) {
        SB_CLOSESOCK(static_cast<sock_t>(listen_));
        listen_ = -1;
    }
    {
        std::unique_lock<std::mutex> lk(conn_mutex_);
        for (auto& c : conns_) {
            c->open.store(false);
#ifdef _WIN32
            ::shutdown(c->s, SD_BOTH);
#else
            ::shutdown(c->s, SHUT_RDWR);
#endif
        }
        conn_idle_.wait(lk, [this] { return conns_.empty(); });
    }
    engine_.off_change(change_listener_);
    change_listener_ = 0;
}

void Server::accept_loop(std::intptr_t listener) {
    const auto ls = static_cast<sock_t>(listener);
    while (running_.load()) {
        if (wait_for_read(ls) <= 0 || !running_.load()) continue;
        sockaddr_in peer{};
        socklen_t len = sizeof peer;
        const sock_t s = ::accept(ls, reinterpret_cast<sockaddr*>(&peer), &len);
        if (s == kBadSock) continue;
        if (!set_nonblocking(s, false)) { SB_CLOSESOCK(s); continue; }
        set_timeouts(s);
        auto c = std::make_shared<Connection>();
        c->s = s;
        c->local = (ntohl(peer.sin_addr.s_addr) >> 24) == 127u;
        {
            std::lock_guard<std::mutex> lk(conn_mutex_);
            conns_.push_back(c);
        }
        try {
            std::thread([this, c] {
                try { serve(c); } catch (const std::exception&) { /* Close this client after a failed request. */ }
                close_connection(c);
            }).detach();
        } catch (const std::system_error&) {
            close_connection(c);
        }
    }
}

void Server::close_connection(const std::shared_ptr<Connection>& c) {
    std::lock_guard<std::mutex> lk(conn_mutex_);
    {
        std::lock_guard<std::mutex> writer(c->write_mutex);
        c->open.store(false);
        SB_CLOSESOCK(c->s);
    }
    std::erase(conns_, c);
    conn_idle_.notify_all();
}

void Server::broadcast(const std::string& key, const nlohmann::json& value, const std::string& source) {
    if (!running_.load()) return;
    std::vector<std::shared_ptr<Connection>> targets;
    {
        std::lock_guard<std::mutex> lk(conn_mutex_);
        targets = conns_;
    }
    for (auto& c : targets) {
        std::lock_guard<std::mutex> lk(c->write_mutex);
        if (!c->open.load() || c->kind == Connection::Kind::pending) continue;
        const nlohmann::json ev = Control::event_for(c->subscribed, key, value, source);
        if (ev.is_null()) continue;
        const std::string text = ev.dump();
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
        const long n = recv_some(*c, chunk, sizeof chunk);
        if (n <= 0) return;
        buf.append(chunk, static_cast<std::size_t>(n));
    }

    auto send_line = [&](const nlohmann::json& j) {
        std::lock_guard<std::mutex> lk(c->write_mutex);
        return send_all(c->s, j.dump() + "\n");
    };
    auto handle = [&](const nlohmann::json& req, const std::string& op) {
        const bool opens_folder = op == "recorder" && req.value("action", std::string()) == "open_folder";
        if (((opens_folder || op == "dj" || op == "soundboard_import") && (!c->local || !c->master)) || (op == "track_edit" && !c->master)) {
            nlohmann::json reply = {{"ok", false}, {"error", "not allowed from a remote device"}};
            if (req.contains("id")) reply["id"] = req["id"];
            return reply;
        }
        auto reply = engine_.handle(req, c->client);
        if (op == "subscribe") {
            std::lock_guard<std::mutex> lk(c->write_mutex);
            c->subscribed = c->client;
        }
        if (!c->master && op == "recorder") { reply.erase("preview"); reply.erase("waveform"); reply.erase("files"); }
        if (op == "meters") {
            if (!c->master && reply.contains("recorder")) reply["recorder"].erase("preview");
            if (!c->local || !c->master) reply.erase("dj");
        }
        return reply;
    };

    if (buf.rfind("SBCP/1 ", 0) == 0) {
        const std::size_t nl = buf.find('\n');
        std::string token = buf.substr(7, nl - 7);
        if (!token.empty() && token.back() == '\r') token.pop_back();
        buf.erase(0, nl + 1);
        bool master = false;
        if (!token_valid(token, master)) {
            send_line({{"ok", false}, {"error", "invalid token"}});
            return;
        }
        c->master = master;
        c->client.name = "sbcp";
        {
            std::lock_guard<std::mutex> lk(c->write_mutex);
            c->kind = Connection::Kind::line;
        }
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
                const std::string lop = req.is_object() ? req.value("op", std::string()) : std::string();
                if (lop.rfind("pair_", 0) == 0) {
                    nlohmann::json pr = c->master ? pairing(req) : nlohmann::json{{"ok", false}, {"error", "only the SoundBar window can pair devices"}};
                    if (req.contains("id")) pr["id"] = req["id"];
                    if (!send_line(pr)) return;
                    continue;
                }
                if (!c->master && lop == "app_icon") {
                    nlohmann::json reply = {{"ok", false}, {"error", "not allowed from a remote device"}};
                    if (req.contains("id")) reply["id"] = req["id"];
                    if (!send_line(reply)) return;
                } else if (!send_line(handle(req, lop))) return;
            }
            if (!c->open.load()) return;
            const long n = recv_some(*c, chunk, sizeof chunk);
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
        bool master = false;
        if (!token_valid(req->query_param("token"), master) || !origin_ok || key.empty()) {
            std::lock_guard<std::mutex> lk(c->write_mutex);
            send_all(c->s, http_response(403, "Forbidden", "text/plain", "forbidden\n"));
            return;
        }
        {
            std::lock_guard<std::mutex> lk(c->write_mutex);
            if (!send_all(c->s, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " +
                                    websocket_accept(key) + "\r\n\r\n"))
                return;
            c->kind = Connection::Kind::ws;
        }
        c->client.name = master ? "ui" : "remote";
        c->master = master;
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
                    const auto wreq = nlohmann::json::parse(m.payload);
                    const std::string wop = wreq.is_object() ? wreq.value("op", std::string()) : std::string();
                    if (wop.rfind("pair_", 0) == 0) {
                        reply = c->master ? pairing(wreq) : nlohmann::json{{"ok", false}, {"error", "only the SoundBar window can pair devices"}};
                        if (wreq.contains("id")) reply["id"] = wreq["id"];
                    } else if (!c->master && (wop.rfind("app", 0) == 0 || wop == "command" || wop == "track_add")) {
                        // Paired devices may not install apps or run engine commands (docs/apps.md 6).
                        reply = {{"ok", false}, {"error", "not allowed from a remote device"}};
                        if (wreq.contains("id")) reply["id"] = wreq["id"];
                    } else {
                        reply = handle(wreq, wop);
                    }
                } catch (const nlohmann::json::exception&) {
                    reply = {{"ok", false}, {"error", "invalid JSON"}};
                }
                if (!send_ws(WsOpcode::text, reply.dump())) return;
            }
            if (!dec.error().empty() || !c->open.load()) return;
            const long n = recv_some(*c, chunk, sizeof chunk);
            if (n <= 0) return;
            pending.assign(chunk, static_cast<std::size_t>(n));
        }
    }

    // Pairing a phone: GET /pair?pin=123456&name=Phone → {"token": "…"} (PIN from the SoundBar window).
    if (req->path == "/pair") {
        const std::string tok = pair_with_pin(req->query_param("pin"), req->query_param("name"));
        std::lock_guard<std::mutex> lk(c->write_mutex);
        if (tok.empty())
            send_all(c->s, http_response(403, "Forbidden", "application/json", R"({"ok":false,"error":"wrong or expired PIN"})"));
        else
            send_all(c->s, http_response(200, "OK", "application/json", nlohmann::json({{"ok", true}, {"token", tok}}).dump()));
        return;
    }

    if (req->path == "/recording-preview") {
        if (!equal_ct(req->query_param("token"), opt_.token)) {
            send_all(c->s, http_response(403, "Forbidden", "text/plain", "forbidden\n"));
        } else if (req->method != "GET" && req->method != "HEAD") {
            send_all(c->s, http_response(405, "Method Not Allowed", "text/plain", "method not allowed\n"));
        } else if (const auto preview = engine_.recording_preview(req->query_param("id"))) {
            send_preview(c->s, *req, preview->file);
        } else {
            send_all(c->s, http_response(404, "Not Found", "text/plain", "recording preview unavailable\n"));
        }
        return;
    }

    if (req->path == "/soundboard-preview") {
        if (!c->local || !equal_ct(req->query_param("token"), opt_.token)) {
            send_all(c->s, http_response(403, "Forbidden", "text/plain", "forbidden\n"));
        } else if (req->method != "GET" && req->method != "HEAD") {
            send_all(c->s, http_response(405, "Method Not Allowed", "text/plain", "method not allowed\n"));
        } else {
            const auto param = req->query_param("pad");
            int pad = -1;
            const auto parsed = std::from_chars(param.data(), param.data() + param.size(), pad);
            const auto file = parsed.ec == std::errc{} && parsed.ptr == param.data() + param.size()
                ? engine_.soundboard_preview(pad) : std::nullopt;
            if (file) send_preview(c->s, *req, *file);
            else send_all(c->s, http_response(404, "Not Found", "text/plain", "sound preview unavailable\n"));
        }
        return;
    }

    if (req->path == "/dj-addon.js") {
        if (!c->local || !equal_ct(req->query_param("token"), opt_.token)) {
            send_all(c->s, http_response(403, "Forbidden", "text/plain", "forbidden\n"));
        } else if (req->method != "GET") {
            send_all(c->s, http_response(405, "Method Not Allowed", "text/plain", "method not allowed\n"));
        } else if (const auto script = engine_.dj_view()) {
            send_all(c->s, http_response(200, "OK", "text/javascript; charset=utf-8", *script));
        } else {
            send_all(c->s, http_response(404, "Not Found", "text/plain", "DJ add-on unavailable\n"));
        }
        return;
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

bool Server::token_valid(const std::string& token, bool& master) {
    master = false;
    if (equal_ct(token, opt_.token)) {
        master = true;
        return true;
    }
    if (token.size() != 64) return false;
    const std::string h = sha256_hex(token);
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    std::lock_guard<std::mutex> lk(pair_mutex_);
    for (const auto& d : devices_)
        if (equal_ct(d.value("token_sha256", std::string()), h) && d.value("expires", 0LL) > now) return true;
    return false;
}

std::string Server::pair_with_pin(const std::string& pin, const std::string& name) {
    std::lock_guard<std::mutex> lk(pair_mutex_);
    if (opt_.devices_file.empty() || pin_.empty() || std::chrono::steady_clock::now() > pin_until_) return {};
    if (++pin_attempts_ > 5) {
        pin_.clear();  // too many attempts: the PIN is burned
        return {};
    }
    if (!equal_ct(pin, pin_)) return {};
    pin_.clear();
    const std::string token = make_token();
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    devices_.push_back({{"id", token.substr(0, 8)}, {"name", name.empty() ? std::string("Device") : name.substr(0, 40)},
                        {"token_sha256", sha256_hex(token)}, {"paired", now}, {"expires", now + 86400LL * opt_.token_days}});
    save_devices();
    return token;
}

nlohmann::json Server::pairing(const nlohmann::json& req) {
    const std::string op = req.value("op", std::string());
    std::lock_guard<std::mutex> lk(pair_mutex_);
    if (opt_.devices_file.empty()) return {{"ok", false}, {"error", "the web remote is off"}};
    if (op == "pair_start") {
        unsigned char b[4];
        secure_random(b, sizeof b);
        const unsigned v = (unsigned(b[0]) << 24 | unsigned(b[1]) << 16 | unsigned(b[2]) << 8 | b[3]) % 1000000u;
        char pin[8];
        std::snprintf(pin, sizeof pin, "%06u", v);
        pin_ = pin;
        pin_attempts_ = 0;
        pin_until_ = std::chrono::steady_clock::now() + std::chrono::minutes(2);
        return {{"ok", true}, {"pin", pin_}, {"valid_s", 120}, {"port", port_}, {"lan", opt_.lan}};
    }
    if (op == "pair_devices") {
        nlohmann::json list = nlohmann::json::array();
        for (const auto& d : devices_) list.push_back({{"id", d["id"]}, {"name", d["name"]}, {"expires", d["expires"]}});
        return {{"ok", true}, {"devices", list}};
    }
    if (op == "pair_revoke") {
        const std::string id = req.value("device", std::string());
        devices_.erase(std::remove_if(devices_.begin(), devices_.end(), [&](const nlohmann::json& d) { return d.value("id", std::string()) == id; }),
                       devices_.end());
        save_devices();
        return {{"ok", true}};
    }
    return {{"ok", false}, {"error", "unknown op: " + op}};
}

void Server::load_devices() {
    if (opt_.devices_file.empty()) return;
    std::ifstream in(opt_.devices_file, std::ios::binary);
    if (!in) return;
    try {
        const auto j = nlohmann::json::parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
        if (j.is_object() && j.contains("devices") && j["devices"].is_array()) devices_ = j["devices"];
    } catch (...) {
    }
}

void Server::save_devices() {
    if (opt_.devices_file.empty()) return;
    std::ofstream out(opt_.devices_file, std::ios::binary | std::ios::trunc);
    out << nlohmann::json({{"format", 1}, {"devices", devices_}}).dump(1) << "\n";
}

}  // namespace sb::engine
