#pragma once
// Minimal MQTT 3.1.1 packets (architecture.md 7.4): CONNECT, PUBLISH (QoS 0), SUBSCRIBE, PINGREQ, DISCONNECT
// and a decoder for what a broker sends back. Transport-free for tests.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace sb::mqtt {

std::string connect(const std::string& client_id, int keepalive_s, const std::string& user = {}, const std::string& password = {},
                    const std::string& will_topic = {}, const std::string& will_payload = {});
std::string publish(const std::string& topic, const std::string& payload, bool retain);
std::string subscribe(std::uint16_t packet_id, const std::vector<std::string>& topics);
std::string pingreq();
std::string disconnect();

struct Packet {
    int type = 0;            // 2 CONNACK, 3 PUBLISH, 9 SUBACK, 13 PINGRESP …
    int flags = 0;
    std::string topic;       // PUBLISH
    std::string payload;     // PUBLISH
    int connack_code = -1;   // CONNACK return code (0 = accepted)
};

// Accumulates bytes and returns complete packets.
class Decoder {
public:
    std::vector<Packet> feed(const char* data, std::size_t size);
    bool error() const { return error_; }
private:
    std::string buf_;
    bool error_ = false;
};

// "+" and "#" wildcards.
bool topic_matches(const std::string& filter, const std::string& topic);

}  // namespace sb::mqtt
