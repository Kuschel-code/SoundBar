#pragma once
// Local control server (architecture.md 7.2, 7.4): one TCP port on 127.0.0.1 (LAN only after approval).
//   GET /…            static files of the web UI (ui_dir)
//   GET /ws?token=…   WebSocket with the JSON control protocol (token required, origin checked)
//   "SBCP/1 <token>"  line protocol for sbtool: one JSON request per line, one reply/event per line
// Every request goes through Engine::handle; change events are pushed to subscribed clients.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "sb/engine/engine.hpp"

namespace sb::engine {

struct ServerOptions {
    int port = 41800;
    bool lan = false;                   // bind 0.0.0.0 instead of 127.0.0.1
    std::string token;                  // required for /ws and SBCP
    std::filesystem::path ui_dir;       // static files; empty = no UI
    std::filesystem::path devices_file; // paired phones/tablets (web remote); empty = pairing off
    int token_days = 90;
};

class Server {
public:
    Server(Engine& engine, ServerOptions opt);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    bool start(std::string& error);
    void stop();
    int port() const { return port_; }

    struct Connection;

private:
    void accept_loop(std::intptr_t listener);
    void serve(std::shared_ptr<Connection> c);
    void close_connection(const std::shared_ptr<Connection>& c);
    void broadcast(const std::string& key, const nlohmann::json& value, const std::string& source);
    bool token_valid(const std::string& token, bool& master);
    nlohmann::json pairing(const nlohmann::json& req);   // pair_start, pair_devices, pair_revoke (master only)
    std::string pair_with_pin(const std::string& pin, const std::string& name);
    void load_devices();
    void save_devices();

    std::mutex pair_mutex_;
    std::string pin_;
    std::chrono::steady_clock::time_point pin_until_{};
    int pin_attempts_ = 0;
    nlohmann::json devices_ = nlohmann::json::array();  // [{id, name, token_sha256, expires}]

    Engine& engine_;
    ServerOptions opt_;
    int port_ = 0;
    std::intptr_t listen_ = -1;
    std::atomic<bool> running_{false};
    std::thread accept_;
    Control::ListenerId change_listener_ = 0;
    std::mutex conn_mutex_;
    std::condition_variable conn_idle_;
    std::vector<std::shared_ptr<Connection>> conns_;
};

// Random hex token (32 bytes) for the control server.
std::string make_token();

}  // namespace sb::engine
