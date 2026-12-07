#pragma once
// Control protocol (architecture.md 7.1/7.2): JSON messages from the UI, the phone, sbtool or the remote
// DLL, and the script language ("Strip(0).Gain = -6; Bus(2).Mute = 1;"). Transport-independent: the
// engine feeds messages from its named pipe / WebSocket, tests feed them directly.

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "sb/param_store.hpp"

namespace sb {

inline constexpr int kControlProtocol = 1;

struct ScriptStatement {
    std::string target;     // parameter name as written
    char op = '=';          // '=', '+' (+=), '-' (-=)
    nlohmann::json value;
};

struct ScriptResult {
    int applied = 0;
    std::vector<std::string> errors;  // one per failed statement, "line N: …"
};

// Parses a script; syntax errors are reported per statement, the rest still parses.
std::vector<ScriptStatement> parse_script(std::string_view text, std::vector<std::string>& errors);

// One connected client (UI, phone, sbtool …). Holds its subscriptions.
struct ControlClient {
    std::string name = "client";
    std::vector<std::string> subscriptions;  // patterns ("strip[*]", "bus[*].mute"); empty = nothing
    double max_rate_hz = 60;
    bool hello = false;
};

bool pattern_matches(std::string_view pattern, std::string_view key);

class Control {
public:
    // Called for every value that changed: key, new value, source client name.
    using ChangeListener = std::function<void(const std::string& key, const nlohmann::json& value, const std::string& source)>;
    using ListenerId = std::size_t;
    // Commands ("restart", "save", "load" …) are handled by the engine; returns an error text or "".
    using CommandHandler = std::function<std::string(const std::string& command, const nlohmann::json& args)>;
    // Extra ops ("meters", "devices", "status" …): returns true if it handled the request and filled the reply.
    using OpHandler = std::function<bool(const nlohmann::json& request, nlohmann::json& reply, ControlClient& client)>;

    explicit Control(ParamStore& store) : store_(store) {}

    ListenerId on_change(ChangeListener listener);
    void off_change(ListenerId id);
    void on_command(CommandHandler h) { command_ = std::move(h); }
    void on_op(OpHandler h) { ops_.push_back(std::move(h)); }
    void set_server_info(nlohmann::json info) { server_info_ = std::move(info); }

    // Handles one request and returns the reply (always an object with "ok"; "id" is echoed).
    nlohmann::json handle(const nlohmann::json& request, ControlClient& client);
    nlohmann::json handle_text(std::string_view text, ControlClient& client);

    ScriptResult run_script(std::string_view text, const std::string& source);
    SetResult set(std::string_view name, const nlohmann::json& value, const std::string& source);

    // Event message for a change, or null if the client did not subscribe to it.
    static nlohmann::json event_for(const ControlClient& client, const std::string& key, const nlohmann::json& value, const std::string& source);

    ParamStore& store() { return store_; }

private:
    void notify(const std::string& key, const nlohmann::json& value, const std::string& source);

    ParamStore& store_;
    std::map<ListenerId, ChangeListener> listeners_;
    ListenerId next_listener_ = 1;
    CommandHandler command_;
    std::vector<OpHandler> ops_;
    nlohmann::json server_info_ = nlohmann::json::object();
};

}  // namespace sb
