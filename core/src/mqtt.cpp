#include "sb/mqtt.hpp"

namespace sb::mqtt {
namespace {

void put_u16(std::string& s, std::size_t v) {
    s += static_cast<char>((v >> 8) & 0xFF);
    s += static_cast<char>(v & 0xFF);
}
void put_str(std::string& s, const std::string& v) {
    put_u16(s, v.size());
    s += v;
}
std::string remaining_length(std::size_t n) {
    std::string out;
    do {
        unsigned char b = n % 128;
        n /= 128;
        if (n > 0) b |= 0x80;
        out += static_cast<char>(b);
    } while (n > 0);
    return out;
}
std::string packet(unsigned char header, const std::string& body) {
    return std::string(1, static_cast<char>(header)) + remaining_length(body.size()) + body;
}

}  // namespace

std::string connect(const std::string& client_id, int keepalive_s, const std::string& user, const std::string& password,
                    const std::string& will_topic, const std::string& will_payload) {
    std::string v;
    put_str(v, "MQTT");
    v += static_cast<char>(4);  // protocol level 3.1.1
    unsigned char flags = 0x02;  // clean session
    if (!will_topic.empty()) flags |= 0x04 | 0x20;  // will, retained
    if (!user.empty()) flags |= 0x80;
    if (!password.empty()) flags |= 0x40;
    v += static_cast<char>(flags);
    put_u16(v, static_cast<std::size_t>(keepalive_s));
    put_str(v, client_id);
    if (!will_topic.empty()) {
        put_str(v, will_topic);
        put_str(v, will_payload);
    }
    if (!user.empty()) put_str(v, user);
    if (!password.empty()) put_str(v, password);
    return packet(0x10, v);
}

std::string publish(const std::string& topic, const std::string& payload, bool retain) {
    std::string v;
    put_str(v, topic);
    v += payload;
    return packet(static_cast<unsigned char>(0x30 | (retain ? 1 : 0)), v);
}

std::string subscribe(std::uint16_t packet_id, const std::vector<std::string>& topics) {
    std::string v;
    put_u16(v, packet_id);
    for (const auto& t : topics) {
        put_str(v, t);
        v += static_cast<char>(0);  // QoS 0
    }
    return packet(0x82, v);
}

std::string pingreq() { return std::string("\xC0\x00", 2); }
std::string disconnect() { return std::string("\xE0\x00", 2); }

std::vector<Packet> Decoder::feed(const char* data, std::size_t size) {
    std::vector<Packet> out;
    buf_.append(data, size);
    for (;;) {
        if (buf_.size() < 2) break;
        std::size_t len = 0, mult = 1, i = 1;
        bool complete = false;
        while (i < buf_.size() && i <= 4) {
            const auto b = static_cast<unsigned char>(buf_[i]);
            len += (b & 0x7F) * mult;
            mult *= 128;
            ++i;
            if ((b & 0x80) == 0) {
                complete = true;
                break;
            }
        }
        if (!complete) {
            if (i > 4) error_ = true;
            break;
        }
        if (buf_.size() < i + len) break;
        const auto h = static_cast<unsigned char>(buf_[0]);
        const std::string body = buf_.substr(i, len);
        buf_.erase(0, i + len);
        Packet p;
        p.type = h >> 4;
        p.flags = h & 0x0F;
        if (p.type == 2 && body.size() >= 2) {
            p.connack_code = static_cast<unsigned char>(body[1]);
        } else if (p.type == 3 && body.size() >= 2) {
            const std::size_t tl = (static_cast<unsigned char>(body[0]) << 8) | static_cast<unsigned char>(body[1]);
            if (2 + tl > body.size()) {
                error_ = true;
                break;
            }
            p.topic = body.substr(2, tl);
            std::size_t off = 2 + tl;
            if (((p.flags >> 1) & 3) > 0) off += 2;  // packet id for QoS 1/2
            p.payload = off <= body.size() ? body.substr(off) : std::string();
        }
        out.push_back(std::move(p));
    }
    return out;
}

bool topic_matches(const std::string& filter, const std::string& topic) {
    std::size_t f = 0, t = 0;
    while (f < filter.size()) {
        if (filter[f] == '#') return true;
        if (filter[f] == '+') {
            while (t < topic.size() && topic[t] != '/') ++t;
            ++f;
            continue;
        }
        if (t >= topic.size() || filter[f] != topic[t]) return false;
        ++f;
        ++t;
    }
    return t == topic.size();
}

}  // namespace sb::mqtt
