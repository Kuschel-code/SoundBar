#pragma once
// MQTT bridge of the engine (architecture.md 7.4): state under <prefix>/state/<key> (retained), commands from
// <prefix>/set/<key>, availability under <prefix>/status, optional Home Assistant discovery.

#include <atomic>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace sb::engine {

struct MqttConfig {
    std::string host;
    int port = 1883;
    std::string user, password;
    std::string prefix = "soundbar";
    bool ha_discovery = true;
    int strips = 8, buses = 8;
    std::vector<std::string> strip_names, bus_names;
};

class MqttClient {
public:
    using SetHandler = std::function<void(const std::string& key, const nlohmann::json& value)>;
    using Snapshot = std::function<std::vector<std::pair<std::string, nlohmann::json>>()>;

    ~MqttClient() { stop(); }
    void start(MqttConfig cfg, SetHandler on_set, Snapshot snapshot);
    void stop();
    void publish_state(const std::string& key, const nlohmann::json& value);
    bool connected() const { return connected_.load(); }
    std::string last_error() const;

private:
    void run();
    std::string discovery_payloads(std::vector<std::pair<std::string, std::string>>& out) const;

    MqttConfig cfg_;
    SetHandler on_set_;
    Snapshot snapshot_;
    std::atomic<bool> running_{false}, connected_{false};
    std::thread thread_;
    mutable std::mutex mutex_;
    std::deque<std::pair<std::string, std::string>> outbox_;
    std::string error_;
};

}  // namespace sb::engine
