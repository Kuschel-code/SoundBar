#include "sb/websocket.hpp"

#include <cctype>
#include <cstring>

#include "sb/base64.hpp"

namespace sb {
namespace {

inline std::uint32_t rol(std::uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string trim(std::string_view s) {
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b;
    return std::string(s.substr(a, b - a));
}

int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string url_decode(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hexval(s[i + 1]) >= 0 && hexval(s[i + 2]) >= 0) {
            out += static_cast<char>(hexval(s[i + 1]) * 16 + hexval(s[i + 2]));
            i += 2;
        } else if (s[i] == '+') {
            out += ' ';
        } else {
            out += s[i];
        }
    }
    return out;
}

}  // namespace

std::array<std::uint8_t, 20> sha1(const void* data, std::size_t size) {
    std::uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    std::vector<std::uint8_t> msg(static_cast<const std::uint8_t*>(data), static_cast<const std::uint8_t*>(data) + size);
    const std::uint64_t bits = static_cast<std::uint64_t>(size) * 8u;
    msg.push_back(0x80);
    while (msg.size() % 64 != 56) msg.push_back(0);
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<std::uint8_t>(bits >> (8 * i)));
    for (std::size_t off = 0; off < msg.size(); off += 64) {
        std::uint32_t w[80];
        for (int i = 0; i < 16; ++i) {
            const std::uint8_t* p = msg.data() + off + static_cast<std::size_t>(4 * i);
            w[i] = (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) | std::uint32_t(p[3]);
        }
        for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            std::uint32_t f, k;
            if (i < 20) {
                f = (b & c) | (~b & d);
                k = 0x5A827999u;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ED9EBA1u;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDCu;
            } else {
                f = b ^ c ^ d;
                k = 0xCA62C1D6u;
            }
            const std::uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rol(b, 30);
            b = a;
            a = t;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
    }
    std::array<std::uint8_t, 20> out{};
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 4; ++j) out[static_cast<std::size_t>(4 * i + j)] = static_cast<std::uint8_t>(h[i] >> (24 - 8 * j));
    return out;
}

std::string websocket_accept(std::string_view key) {
    const std::string s = std::string(key) + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    const auto d = sha1(s.data(), s.size());
    return base64_encode(d.data(), d.size());
}

std::string HttpRequest::header(const std::string& name) const {
    const auto it = headers.find(lower(name));
    return it == headers.end() ? std::string() : it->second;
}

std::string HttpRequest::query_param(const std::string& name) const {
    std::size_t pos = 0;
    while (pos <= query.size()) {
        const std::size_t amp = query.find('&', pos);
        const std::string_view part = std::string_view(query).substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
        const std::size_t eq = part.find('=');
        if (url_decode(part.substr(0, eq)) == name) return eq == std::string_view::npos ? std::string() : url_decode(part.substr(eq + 1));
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return {};
}

std::optional<HttpRequest> parse_http_request(std::string_view head) {
    const std::size_t end = head.find("\r\n\r\n");
    if (end == std::string_view::npos) return std::nullopt;
    HttpRequest r;
    std::size_t line_end = head.find("\r\n");
    const std::string_view first = head.substr(0, line_end);
    const std::size_t s1 = first.find(' ');
    const std::size_t s2 = s1 == std::string_view::npos ? s1 : first.find(' ', s1 + 1);
    if (s1 == std::string_view::npos || s2 == std::string_view::npos) return std::nullopt;
    r.method = std::string(first.substr(0, s1));
    r.target = std::string(first.substr(s1 + 1, s2 - s1 - 1));
    r.version = std::string(first.substr(s2 + 1));
    if (r.version.rfind("HTTP/1.", 0) != 0 || r.target.empty() || r.target[0] != '/') return std::nullopt;
    const std::size_t q = r.target.find('?');
    r.path = url_decode(r.target.substr(0, q));
    r.query = q == std::string::npos ? std::string() : r.target.substr(q + 1);
    std::size_t pos = line_end + 2;
    while (pos < end) {
        line_end = head.find("\r\n", pos);
        const std::string_view line = head.substr(pos, line_end - pos);
        const std::size_t colon = line.find(':');
        if (colon == std::string_view::npos) return std::nullopt;
        r.headers[lower(trim(line.substr(0, colon)))] = trim(line.substr(colon + 1));
        pos = line_end + 2;
    }
    return r;
}

std::string websocket_frame(WsOpcode op, std::string_view payload) {
    std::string f;
    f += static_cast<char>(0x80 | static_cast<std::uint8_t>(op));
    const std::size_t n = payload.size();
    if (n < 126) {
        f += static_cast<char>(n);
    } else if (n <= 0xFFFF) {
        f += static_cast<char>(126);
        f += static_cast<char>((n >> 8) & 0xFF);
        f += static_cast<char>(n & 0xFF);
    } else {
        f += static_cast<char>(127);
        for (int i = 7; i >= 0; --i) f += static_cast<char>((static_cast<std::uint64_t>(n) >> (8 * i)) & 0xFF);
    }
    f.append(payload.data(), payload.size());
    return f;
}

std::string websocket_client_frame(WsOpcode op, std::string_view payload, std::uint32_t mask_key) {
    std::string f;
    f += static_cast<char>(0x80 | static_cast<std::uint8_t>(op));
    const std::size_t n = payload.size();
    if (n < 126) {
        f += static_cast<char>(0x80 | n);
    } else if (n <= 0xFFFF) {
        f += static_cast<char>(0x80 | 126);
        f += static_cast<char>((n >> 8) & 0xFF);
        f += static_cast<char>(n & 0xFF);
    } else {
        f += static_cast<char>(0x80 | 127);
        for (int i = 7; i >= 0; --i) f += static_cast<char>((static_cast<std::uint64_t>(n) >> (8 * i)) & 0xFF);
    }
    const std::uint8_t mask[4] = {static_cast<std::uint8_t>(mask_key >> 24), static_cast<std::uint8_t>(mask_key >> 16),
                                  static_cast<std::uint8_t>(mask_key >> 8), static_cast<std::uint8_t>(mask_key)};
    for (std::uint8_t m : mask) f += static_cast<char>(m);
    for (std::size_t i = 0; i < n; ++i) f += static_cast<char>(static_cast<std::uint8_t>(payload[i]) ^ mask[i % 4]);
    return f;
}

std::vector<WsMessage> WsDecoder::feed(std::string_view bytes) {
    std::vector<WsMessage> out;
    if (!error_.empty()) return out;
    buf_.append(bytes.data(), bytes.size());
    for (;;) {
        if (buf_.size() < 2) break;
        const auto b0 = static_cast<std::uint8_t>(buf_[0]);
        const auto b1 = static_cast<std::uint8_t>(buf_[1]);
        const bool fin = (b0 & 0x80) != 0;
        const auto op = static_cast<WsOpcode>(b0 & 0x0F);
        if ((b0 & 0x70) != 0) {
            error_ = "reserved bits set";
            break;
        }
        if ((b1 & 0x80) == 0) {
            error_ = "client frames must be masked";
            break;
        }
        std::uint64_t len = b1 & 0x7F;
        std::size_t hdr = 2;
        if (len == 126) {
            if (buf_.size() < 4) break;
            len = (std::uint64_t(static_cast<std::uint8_t>(buf_[2])) << 8) | static_cast<std::uint8_t>(buf_[3]);
            hdr = 4;
        } else if (len == 127) {
            if (buf_.size() < 10) break;
            len = 0;
            for (int i = 0; i < 8; ++i) len = (len << 8) | static_cast<std::uint8_t>(buf_[static_cast<std::size_t>(2 + i)]);
            hdr = 10;
        }
        if (len > max_) {
            error_ = "message too large";
            break;
        }
        if (buf_.size() < hdr + 4 + len) break;
        const std::uint8_t* mask = reinterpret_cast<const std::uint8_t*>(buf_.data() + hdr);
        std::string payload(static_cast<std::size_t>(len), '\0');
        for (std::size_t i = 0; i < len; ++i)
            payload[i] = static_cast<char>(static_cast<std::uint8_t>(buf_[hdr + 4 + i]) ^ mask[i % 4]);
        buf_.erase(0, hdr + 4 + static_cast<std::size_t>(len));

        const bool control = (static_cast<std::uint8_t>(op) & 0x08) != 0;
        if (control) {
            if (!fin || len > 125) {
                error_ = "invalid control frame";
                break;
            }
            out.push_back({op, std::move(payload)});
            continue;
        }
        if (op == WsOpcode::continuation) {
            if (!in_fragment_) {
                error_ = "unexpected continuation";
                break;
            }
            partial_ += payload;
        } else {
            if (in_fragment_) {
                error_ = "new message inside a fragmented one";
                break;
            }
            partial_ = std::move(payload);
            partial_op_ = op;
        }
        if (partial_.size() > max_) {
            error_ = "message too large";
            break;
        }
        in_fragment_ = !fin;
        if (fin) {
            out.push_back({partial_op_, std::move(partial_)});
            partial_.clear();
        }
    }
    return out;
}

}  // namespace sb
