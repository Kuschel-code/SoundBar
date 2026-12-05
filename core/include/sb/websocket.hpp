#pragma once
// Minimal HTTP/1.1 + WebSocket (RFC 6455) pieces for the engine's local control server
// (architecture.md 7.2/7.4). Transport-free so they can be unit-tested.

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sb {

std::array<std::uint8_t, 20> sha1(const void* data, std::size_t size);
// Sec-WebSocket-Accept value for a Sec-WebSocket-Key.
std::string websocket_accept(std::string_view key);

struct HttpRequest {
    std::string method, target, path, query, version;
    std::map<std::string, std::string> headers;  // lower-case names
    std::string header(const std::string& name) const;
    std::string query_param(const std::string& name) const;
};

// Parses the request head (up to and including the blank line). nullopt if incomplete or invalid.
std::optional<HttpRequest> parse_http_request(std::string_view head);

enum class WsOpcode : std::uint8_t { continuation = 0, text = 1, binary = 2, close = 8, ping = 9, pong = 10 };

// Server → client frame (never masked).
std::string websocket_frame(WsOpcode op, std::string_view payload);

struct WsMessage {
    WsOpcode op = WsOpcode::text;
    std::string payload;
};

// Collects client → server frames (must be masked); reassembles fragmented messages.
class WsDecoder {
public:
    explicit WsDecoder(std::size_t max_message = 1 << 20) : max_(max_message) {}
    // Feeds bytes; returns complete messages. Sets error() on protocol violations.
    std::vector<WsMessage> feed(std::string_view bytes);
    const std::string& error() const { return error_; }

private:
    std::string buf_;
    std::string partial_;
    WsOpcode partial_op_ = WsOpcode::text;
    bool in_fragment_ = false;
    std::size_t max_;
    std::string error_;
};

// Client → server frame (masked), for sbtool and tests.
std::string websocket_client_frame(WsOpcode op, std::string_view payload, std::uint32_t mask_key);

}  // namespace sb
