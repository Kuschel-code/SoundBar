#include "sb/engine/mqtt_client.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using sock_t = SOCKET;
constexpr sock_t kBad = INVALID_SOCKET;
#define SB_CLOSESOCK closesocket
#else
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
using sock_t = int;
constexpr sock_t kBad = -1;
#define SB_CLOSESOCK ::close
#endif

#include <cctype>
#include <chrono>

#include "sb/mqtt.hpp"

namespace sb::engine {
namespace {

sock_t dial(const std::string& host, int port) {
#ifdef _WIN32
    static const bool wsa = [] {
        WSADATA d;
        return WSAStartup(MAKEWORD(2, 2), &d) == 0;
    }();
    (void)wsa;
#endif
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0) return kBad;
    sock_t s = kBad;
    for (addrinfo* a = res; a != nullptr; a = a->ai_next) {
        s = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s == kBad) continue;
        if (::connect(s, a->ai_addr, static_cast<int>(a->ai_addrlen)) == 0) break;
        SB_CLOSESOCK(s);
        s = kBad;
    }
    freeaddrinfo(res);
    if (s != kBad) {
#ifdef _WIN32
        DWORD ms = 500;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof ms);
#else
        timeval tv{0, 500000};
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#endif
    }
    return s;
}

bool send_all(sock_t s, const std::string& d) {
    std::size_t off = 0;
    while (off < d.size()) {
        const auto n = ::send(s, d.data() + off, static_cast<int>(d.size() - off), 0);
        if (n <= 0) return false;
        off += static_cast<std::size_t>(n);
    }
    return true;
}

std::string id_of(const std::string& key) {
    std::string out;
    for (char c : key) out += (std::isalnum(static_cast<unsigned char>(c)) != 0) ? c : '_';
    return out;
}

}  // namespace

void MqttClient::start(MqttConfig cfg, SetHandler on_set, Snapshot snapshot) {
    stop();
    cfg_ = std::move(cfg);
    on_set_ = std::move(on_set);
    snapshot_ = std::move(snapshot);
    running_.store(true);
    thread_ = std::thread([this] { run(); });
}

void MqttClient::stop() {
    running_.store(false);
    if (thread_.joinable()) thread_.join();
}

std::string MqttClient::last_error() const {
    std::lock_guard<std::mutex> lk(mutex_);
    return error_;
}

void MqttClient::publish_state(const std::string& key, const nlohmann::json& value) {
    if (!running_.load()) return;
    std::lock_guard<std::mutex> lk(mutex_);
    if (outbox_.size() > 10000) outbox_.pop_front();
    outbox_.emplace_back(cfg_.prefix + "/state/" + key, value.dump());
}

std::string MqttClient::discovery_payloads(std::vector<std::pair<std::string, std::string>>& out) const {
    const nlohmann::json device = {{"identifiers", {"soundbar-" + cfg_.prefix}}, {"name", "SoundBar"}, {"manufacturer", "SoundBar"}};
    auto add = [&](const std::string& kind, const std::string& key, const std::string& name, nlohmann::json extra) {
        nlohmann::json c = {{"name", name}, {"unique_id", "soundbar_" + id_of(cfg_.prefix + "_" + key)},
                            {"state_topic", cfg_.prefix + "/state/" + key}, {"command_topic", cfg_.prefix + "/set/" + key},
                            {"availability_topic", cfg_.prefix + "/status"}, {"device", device}};
        for (auto it = extra.begin(); it != extra.end(); ++it) c[it.key()] = it.value();
        out.emplace_back("homeassistant/" + kind + "/soundbar_" + id_of(cfg_.prefix) + "/" + id_of(key) + "/config", c.dump());
    };
    const nlohmann::json gain = {{"min", -60}, {"max", 12}, {"step", 0.5}, {"unit_of_measurement", "dB"}, {"mode", "slider"}};
    const nlohmann::json sw = {{"payload_on", "true"}, {"payload_off", "false"}, {"state_on", "true"}, {"state_off", "false"}};
    for (int s = 0; s < cfg_.strips; ++s) {
        const std::string n = s < static_cast<int>(cfg_.strip_names.size()) ? cfg_.strip_names[static_cast<std::size_t>(s)] : "Input " + std::to_string(s + 1);
        add("number", "strip[" + std::to_string(s) + "].gain", n + " fader", gain);
        add("switch", "strip[" + std::to_string(s) + "].mute", n + " mute", sw);
    }
    for (int b = 0; b < cfg_.buses; ++b) {
        const std::string n = b < static_cast<int>(cfg_.bus_names.size()) ? cfg_.bus_names[static_cast<std::size_t>(b)] : "Bus " + std::to_string(b + 1);
        add("number", "bus[" + std::to_string(b) + "].gain", n + " fader", gain);
        add("switch", "bus[" + std::to_string(b) + "].mute", n + " mute", sw);
    }
    return {};
}

void MqttClient::run() {
    using clock = std::chrono::steady_clock;
    while (running_.load()) {
        sock_t s = dial(cfg_.host, cfg_.port);
        if (s == kBad) {
            {
                std::lock_guard<std::mutex> lk(mutex_);
                error_ = "broker " + cfg_.host + ":" + std::to_string(cfg_.port) + " not reachable";
            }
            for (int i = 0; i < 50 && running_.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        const std::string status = cfg_.prefix + "/status";
        send_all(s, mqtt::connect("soundbar-" + id_of(cfg_.prefix), 60, cfg_.user, cfg_.password, status, "offline"));
        mqtt::Decoder dec;
        bool ok = false;
        char buf[4096];
        const auto deadline = clock::now() + std::chrono::seconds(5);
        while (!ok && clock::now() < deadline && running_.load()) {
            const auto n = ::recv(s, buf, static_cast<int>(sizeof buf), 0);
            if (n > 0)
                for (const auto& p : dec.feed(buf, static_cast<std::size_t>(n)))
                    if (p.type == 2) ok = p.connack_code == 0;
            if (n == 0) break;
        }
        if (!ok) {
            {
                std::lock_guard<std::mutex> lk(mutex_);
                error_ = "broker refused the connection";
            }
            SB_CLOSESOCK(s);
            for (int i = 0; i < 50 && running_.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        connected_.store(true);
        {
            std::lock_guard<std::mutex> lk(mutex_);
            error_.clear();
        }
        send_all(s, mqtt::publish(status, "online", true));
        send_all(s, mqtt::subscribe(1, {cfg_.prefix + "/set/#"}));
        if (cfg_.ha_discovery) {
            std::vector<std::pair<std::string, std::string>> disc;
            discovery_payloads(disc);
            for (const auto& [t, p] : disc) send_all(s, mqtt::publish(t, p, true));
        }
        if (snapshot_)
            for (const auto& [k, v] : snapshot_()) send_all(s, mqtt::publish(cfg_.prefix + "/state/" + k, v.dump(), true));
        auto last_ping = clock::now();
        bool alive = true;
        while (alive && running_.load()) {
            const auto n = ::recv(s, buf, static_cast<int>(sizeof buf), 0);
            if (n == 0) break;
            if (n > 0) {
                for (const auto& p : dec.feed(buf, static_cast<std::size_t>(n))) {
                    if (p.type != 3) continue;
                    const std::string pre = cfg_.prefix + "/set/";
                    if (p.topic.rfind(pre, 0) != 0 || !on_set_) continue;
                    nlohmann::json v;
                    try {
                        v = nlohmann::json::parse(p.payload);
                    } catch (...) {
                        v = p.payload;  // plain text, e.g. an enum key
                    }
                    on_set_(p.topic.substr(pre.size()), v);
                }
                if (dec.error()) break;
            }
            std::deque<std::pair<std::string, std::string>> out;
            {
                std::lock_guard<std::mutex> lk(mutex_);
                out.swap(outbox_);
            }
            for (const auto& [t, p] : out)
                if (!send_all(s, mqtt::publish(t, p, true))) alive = false;
            if (clock::now() - last_ping > std::chrono::seconds(30)) {
                alive = alive && send_all(s, mqtt::pingreq());
                last_ping = clock::now();
            }
        }
        if (running_.load() == false) {
            send_all(s, mqtt::publish(status, "offline", true));
            send_all(s, mqtt::disconnect());
        }
        connected_.store(false);
        SB_CLOSESOCK(s);
    }
}

}  // namespace sb::engine
