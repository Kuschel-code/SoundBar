#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "sb/engine/mqtt_client.hpp"
#include "sb/mqtt.hpp"

namespace {
#ifdef _WIN32
using sock_t = SOCKET;
void close_sock(sock_t s) { closesocket(s); }
#else
using sock_t = int;
void close_sock(sock_t s) { ::close(s); }
#endif

void net_init() {
#ifdef _WIN32
    static const bool ok = [] {
        WSADATA d;
        return WSAStartup(MAKEWORD(2, 2), &d) == 0;
    }();
    (void)ok;
#endif
}

void set_timeout(sock_t s, int ms) {
#ifdef _WIN32
    DWORD v = static_cast<DWORD>(ms);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&v), sizeof v);
#else
    timeval tv{ms / 1000, (ms % 1000) * 1000};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#endif
}

// Broker side packets (only what the test needs).
std::string connack(int code) { return std::string("\x20\x02\x00", 3) + static_cast<char>(code); }

// Decodes the client's packets: topic + payload of PUBLISH, CONNECT/SUBSCRIBE by type.
struct Seen {
    std::vector<int> types;
    std::vector<std::pair<std::string, std::string>> published;
    std::string connect_body;
};

Seen parse_client(const std::string& data) {
    Seen out;
    std::size_t i = 0;
    while (i + 2 <= data.size()) {
        const auto h = static_cast<unsigned char>(data[i]);
        std::size_t len = 0, mult = 1, j = i + 1;
        for (;;) {
            const auto b = static_cast<unsigned char>(data[j++]);
            len += (b & 0x7F) * mult;
            mult *= 128;
            if ((b & 0x80) == 0) break;
        }
        if (j + len > data.size()) break;
        const std::string body = data.substr(j, len);
        out.types.push_back(h >> 4);
        if ((h >> 4) == 1) out.connect_body = body;
        if ((h >> 4) == 3) {
            const std::size_t tl = (static_cast<unsigned char>(body[0]) << 8) | static_cast<unsigned char>(body[1]);
            out.published.emplace_back(body.substr(2, tl), body.substr(2 + tl));
        }
        i = j + len;
    }
    return out;
}
}  // namespace

TEST_CASE("MQTT packets") {
    // PUBLISH QoS 0, retained
    CHECK(sb::mqtt::publish("a/b", "1", true) == std::string("\x31\x06\x00\x03" "a/b1", 8));
    CHECK(sb::mqtt::pingreq() == std::string("\xC0\x00", 2));
    CHECK(sb::mqtt::disconnect() == std::string("\xE0\x00", 2));
    // SUBSCRIBE id 1, one topic at QoS 0
    CHECK(sb::mqtt::subscribe(1, {"x/#"}) == std::string("\x82\x08\x00\x01\x00\x03x/#\x00", 10));

    // CONNECT: protocol name, level 4, flags (clean + will retained + user + password), keepalive 60
    const std::string c = sb::mqtt::connect("id", 60, "u", "p", "s", "off");
    CHECK(static_cast<unsigned char>(c[0]) == 0x10);
    CHECK(c.substr(2, 6) == std::string("\x00\x04MQTT", 6));
    CHECK(c[8] == 4);
    CHECK(static_cast<unsigned char>(c[9]) == (0x02 | 0x04 | 0x20 | 0x80 | 0x40));
    CHECK(c.substr(10, 2) == std::string("\x00\x3C", 2));

    // Remaining length over 127 bytes uses two bytes.
    const std::string big = sb::mqtt::publish("t", std::string(200, 'x'), false);
    CHECK(static_cast<unsigned char>(big[1]) == (0x80 | (203 % 128)));
    CHECK(static_cast<unsigned char>(big[2]) == 203 / 128);

    // Decoder: split across feeds, several packets in one feed.
    sb::mqtt::Decoder d;
    const std::string stream = connack(0) + sb::mqtt::publish("soundbar/set/strip[0].mute", "true", false) + std::string("\xD0\x00", 2);
    std::vector<sb::mqtt::Packet> got;
    for (std::size_t i = 0; i < stream.size(); i += 3) {
        auto part = d.feed(stream.data() + i, std::min<std::size_t>(3, stream.size() - i));
        got.insert(got.end(), part.begin(), part.end());
    }
    REQUIRE(got.size() == 3);
    CHECK(got[0].type == 2);
    CHECK(got[0].connack_code == 0);
    CHECK(got[1].type == 3);
    CHECK(got[1].topic == "soundbar/set/strip[0].mute");
    CHECK(got[1].payload == "true");
    CHECK(got[2].type == 13);
    CHECK_FALSE(d.error());

    // QoS 1 publish carries a packet id after the topic.
    sb::mqtt::Decoder q;
    const auto qp = q.feed("\x32\x07\x00\x01t\x00\x05hi", 9);
    REQUIRE(qp.size() == 1);
    CHECK(qp[0].payload == "hi");
}

TEST_CASE("MQTT topic filters") {
    using sb::mqtt::topic_matches;
    CHECK(topic_matches("soundbar/set/#", "soundbar/set/strip[0].gain"));
    CHECK(topic_matches("a/+/c", "a/b/c"));
    CHECK_FALSE(topic_matches("a/+/c", "a/b/d"));
    CHECK_FALSE(topic_matches("a/b", "a/b/c"));
    CHECK(topic_matches("a/b", "a/b"));
    CHECK(topic_matches("#", "x"));
}

TEST_CASE("MQTT client against a local test broker") {
    net_init();
    sock_t l = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    REQUIRE(l != static_cast<sock_t>(-1));
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = 0;
    REQUIRE(::bind(l, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0);
    REQUIRE(::listen(l, 1) == 0);
    socklen_t al = sizeof a;
    REQUIRE(::getsockname(l, reinterpret_cast<sockaddr*>(&a), &al) == 0);
    const int port = ntohs(a.sin_port);

    std::mutex m;
    std::vector<std::pair<std::string, nlohmann::json>> sets;

    sb::engine::MqttConfig cfg;
    cfg.host = "127.0.0.1";
    cfg.port = port;
    cfg.user = "user";
    cfg.password = "secret";
    cfg.prefix = "sbtest";
    cfg.strips = 2;
    cfg.buses = 1;
    sb::engine::MqttClient client;
    client.start(
        cfg,
        [&](const std::string& k, const nlohmann::json& v) {
            std::lock_guard<std::mutex> lk(m);
            sets.emplace_back(k, v);
        },
        [] {
            return std::vector<std::pair<std::string, nlohmann::json>>{{"strip[0].gain", -6.0}, {"strip[0].mute", true}};
        });

    sock_t c = ::accept(l, nullptr, nullptr);
    REQUIRE(c != static_cast<sock_t>(-1));
    set_timeout(c, 300);
    std::string in;
    char buf[8192];
    Seen s;
    // Reads until `done` holds for what arrived so far (or 8 s pass): CI machines can be slow.
    auto pump_until = [&](const std::function<bool()>& done) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(8);
        while (std::chrono::steady_clock::now() < until) {
            s = parse_client(in);
            if (done()) return;
            const auto n = ::recv(c, buf, static_cast<int>(sizeof buf), 0);
            if (n > 0) in.append(buf, static_cast<std::size_t>(n));
            if (n == 0) break;
        }
        s = parse_client(in);
    };
    auto has = [&](const std::string& topic, const std::string& payload) {
        for (const auto& [t, p] : s.published)
            if (t == topic && (payload.empty() || p == payload)) return true;
        return false;
    };
    pump_until([&] { return !s.types.empty(); });
    REQUIRE_FALSE(s.types.empty());
    CHECK(s.types[0] == 1);
    CHECK(s.connect_body.find("sbtest/status") != std::string::npos);
    CHECK(s.connect_body.find("secret") != std::string::npos);

    const std::string ack = connack(0);
    ::send(c, ack.data(), static_cast<int>(ack.size()), 0);
    pump_until([&] { return has("sbtest/state/strip[0].mute", "true"); });
    CHECK(has("sbtest/status", "online"));
    CHECK(has("sbtest/state/strip[0].gain", "-6.0"));
    CHECK(has("sbtest/state/strip[0].mute", "true"));
    CHECK(has("homeassistant/number/soundbar_sbtest/strip_0__gain/config", ""));
    CHECK(has("homeassistant/switch/soundbar_sbtest/bus_0__mute/config", ""));
    bool subscribed = false;
    for (int t : s.types) subscribed = subscribed || t == 8;
    CHECK(subscribed);
    CHECK(client.connected());

    // Command from the broker → set handler; JSON payload and plain text.
    const std::string cmd = sb::mqtt::publish("sbtest/set/strip[1].gain", "-12.5", false) + sb::mqtt::publish("sbtest/set/strip[1].label", "Mic", false);
    ::send(c, cmd.data(), static_cast<int>(cmd.size()), 0);
    for (int i = 0; i < 40; ++i) {
        {
            std::lock_guard<std::mutex> lk(m);
            if (sets.size() >= 2) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    {
        std::lock_guard<std::mutex> lk(m);
        REQUIRE(sets.size() == 2);
        CHECK(sets[0].first == "strip[1].gain");
        CHECK(sets[0].second.get<double>() == doctest::Approx(-12.5));
        CHECK(sets[1].second == "Mic");
    }

    // State changes go out as retained publishes.
    in.clear();
    client.publish_state("bus[0].mute", true);
    pump_until([&] { return has("sbtest/state/bus[0].mute", "true"); });
    CHECK(has("sbtest/state/bus[0].mute", "true"));

    // Clean stop: offline status and DISCONNECT.
    in.clear();
    std::thread stopper([&] { client.stop(); });
    pump_until([&] { return has("sbtest/status", "offline"); });
    stopper.join();
    CHECK(has("sbtest/status", "offline"));
    CHECK_FALSE(client.connected());
    close_sock(c);
    close_sock(l);
}
