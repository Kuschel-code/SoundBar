#include "sb/engine/vban_io.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using sock_t = SOCKET;
constexpr sock_t kBad = INVALID_SOCKET;
#define SB_CLOSESOCK closesocket
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
using sock_t = int;
constexpr sock_t kBad = -1;
#define SB_CLOSESOCK ::close
#endif

#include <algorithm>
#include <chrono>
#include <set>

#include "sb/vban.hpp"

namespace sb::engine {
namespace {

#ifdef _WIN32
struct Wsa {
    Wsa() {
        WSADATA d;
        WSAStartup(MAKEWORD(2, 2), &d);
    }
};
#endif

bool resolve_ipv4(const std::string& host, unsigned long& out) {
    if (host.empty()) return false;
    in_addr a{};
    if (inet_pton(AF_INET, host.c_str(), &a) == 1) {
        out = a.s_addr;
        return true;
    }
    addrinfo hints{};
    hints.ai_family = AF_INET;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || res == nullptr) return false;
    out = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(res);
    return true;
}

void set_recv_timeout(sock_t s, int ms) {
#ifdef _WIN32
    DWORD t = static_cast<DWORD>(ms);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&t), sizeof t);
#else
    timeval tv{ms / 1000, (ms % 1000) * 1000};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#endif
}

}  // namespace

bool VbanIo::start(int engine_rate, int max_block, std::vector<VbanOutConfig> outs, std::vector<VbanInConfig> ins,
                   VbanTextConfig text, TextHandler on_text, std::string& error) {
    stop();
#ifdef _WIN32
    static Wsa wsa;
#endif
    engine_rate_ = engine_rate;
    max_block_ = max_block;
    text_ = std::move(text);
    on_text_ = std::move(on_text);
    outs_.clear();
    ins_.clear();
    for (auto& c : outs) {
        if (vban::rate_index(c.sample_rate) < 0) c.sample_rate = engine_rate;
        auto o = std::make_unique<Out>();
        o->cfg = c;
        if (!resolve_ipv4(c.host, o->addr)) {
            error += "VBAN out " + c.name + ": unknown host " + c.host + "; ";
            continue;
        }
        o->port = std::make_unique<OutputPort>();
        o->port->prepare(engine_rate, c.sample_rate, c.channels, vban::kMaxSamples);
        o->buf.assign(static_cast<std::size_t>(vban::kMaxSamples * c.channels), 0.0f);
        outs_.push_back(std::move(o));
    }
    for (const auto& c : ins) {
        auto in = std::make_unique<In>();
        in->cfg = c;
        in->port = std::make_unique<InputPort>();
        in->rate = engine_rate;  // re-prepared when the first packet tells the real rate
        in->port->prepare(engine_rate, engine_rate, c.channels, max_block);
        ins_.push_back(std::move(in));
    }
    running_.store(true);
    if (!outs_.empty()) {
        send_sock_ = static_cast<std::intptr_t>(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
        threads_.emplace_back([this] { send_loop(); });
    }
    std::set<int> ports;
    for (const auto& in : ins_) ports.insert(in->cfg.port);
    if (text_.on || on_serial_ || on_frame_) ports.insert(ins_.empty() ? 6980 : ins_.front()->cfg.port);
    for (int port : ports) {
        sock_t s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s == kBad) continue;
        int one = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&one), sizeof one);
        int rcvbuf = 1 << 20;
        setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&rcvbuf), sizeof rcvbuf);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(static_cast<unsigned short>(port));
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        if (::bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
            error += "VBAN: UDP port " + std::to_string(port) + " is not available; ";
            SB_CLOSESOCK(s);
            continue;
        }
        set_recv_timeout(s, 100);
        recv_socks_.push_back(static_cast<std::intptr_t>(s));
        threads_.emplace_back([this, s, port] { recv_loop(static_cast<std::intptr_t>(s), port); });
    }
    return true;
}

void VbanIo::stop() {
    if (!running_.exchange(false)) return;
    for (auto& t : threads_)
        if (t.joinable()) t.join();
    threads_.clear();
    for (auto s : recv_socks_) SB_CLOSESOCK(static_cast<sock_t>(s));
    recv_socks_.clear();
    if (send_sock_ != -1) SB_CLOSESOCK(static_cast<sock_t>(send_sock_));
    send_sock_ = -1;
    std::lock_guard<std::mutex> lk(serial_mutex_);
    if (serial_sock_ != -1) SB_CLOSESOCK(static_cast<sock_t>(serial_sock_));
    serial_sock_ = -1;
}

bool VbanIo::send_frame(const std::string& stream, const std::string& host, std::string_view data, int port) {
    if (!running_.load() || host.empty()) return false;
    unsigned long addr = 0;
    if (!resolve_ipv4(host, addr)) return false;
    std::lock_guard<std::mutex> lk(serial_mutex_);
    if (serial_sock_ == -1) serial_sock_ = static_cast<std::intptr_t>(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    if (serial_sock_ == -1) return false;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<unsigned short>(port));
    a.sin_addr.s_addr = static_cast<decltype(a.sin_addr.s_addr)>(addr);
    for (const auto& pkt : vban::frame_packets(stream, frame_out_++, data)) {
        ::sendto(static_cast<sock_t>(serial_sock_), pkt.data(), static_cast<int>(pkt.size()), 0, reinterpret_cast<sockaddr*>(&a), sizeof a);
        packets_out_.fetch_add(1, std::memory_order_relaxed);
    }
    return true;
}

bool VbanIo::send_serial(const std::string& stream, const std::string& host, std::string_view bytes, int baud, bool midi, int port) {
    if (!running_.load() || host.empty() || bytes.empty()) return false;
    unsigned long addr = 0;
    if (!resolve_ipv4(host, addr)) return false;
    std::lock_guard<std::mutex> lk(serial_mutex_);
    if (serial_sock_ == -1) serial_sock_ = static_cast<std::intptr_t>(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    if (serial_sock_ == -1) return false;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<unsigned short>(port));
    a.sin_addr.s_addr = static_cast<decltype(a.sin_addr.s_addr)>(addr);
    for (std::size_t off = 0; off < bytes.size(); off += vban::kMaxPayload) {
        const std::string pkt = vban::serial_packet(stream, serial_frame_++, bytes.substr(off, vban::kMaxPayload), baud, midi);
        ::sendto(static_cast<sock_t>(serial_sock_), pkt.data(), static_cast<int>(pkt.size()), 0, reinterpret_cast<sockaddr*>(&a), sizeof a);
    }
    packets_out_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void VbanIo::push_bus(int bus, const float* data, int frames, int channels) {
    if (!running_.load(std::memory_order_acquire)) return;
    for (auto& o : outs_)
        if (o->cfg.bus == bus) o->port->push(data, frames, channels);
}

void VbanIo::send_loop() {
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    std::vector<double> sent(outs_.size(), 0.0);
    const auto s = static_cast<sock_t>(send_sock_);
    while (running_.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        const double elapsed = std::chrono::duration<double>(clock::now() - start).count();
        for (std::size_t i = 0; i < outs_.size(); ++i) {
            Out& o = *outs_[i];
            const int per = std::min(vban::max_frames_per_packet(o.cfg.channels, o.cfg.format), vban::kMaxSamples);
            // Pace by the stream's sample rate; the output port resamples and absorbs drift.
            while (elapsed * o.cfg.sample_rate - sent[i] >= per) {
                o.port->pull(o.buf.data(), per);
                const std::string pkt = vban::audio_packet(o.cfg.name, o.cfg.sample_rate, o.cfg.channels, o.cfg.format, o.frame++, o.buf.data(), per);
                sockaddr_in a{};
                a.sin_family = AF_INET;
                a.sin_port = htons(static_cast<unsigned short>(o.cfg.port));
                a.sin_addr.s_addr = static_cast<decltype(a.sin_addr.s_addr)>(o.addr);
                ::sendto(s, pkt.data(), static_cast<int>(pkt.size()), 0, reinterpret_cast<sockaddr*>(&a), sizeof a);
                packets_out_.fetch_add(1, std::memory_order_relaxed);
                sent[i] += per;
            }
        }
    }
}

void VbanIo::recv_loop(std::intptr_t sock, int port) {
    const auto s = static_cast<sock_t>(sock);
    char buf[2048];
    std::vector<float> audio;
    std::string text, serial;
    while (running_.load()) {
        sockaddr_in from{};
        socklen_t len = sizeof from;
        const auto n = ::recvfrom(s, buf, static_cast<int>(sizeof buf), 0, reinterpret_cast<sockaddr*>(&from), &len);
        if (n <= 0) continue;
        char ip[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip);
        audio.clear();
        if (n >= 5 && (static_cast<unsigned char>(buf[4]) & 0xE0) == static_cast<int>(vban::Protocol::frame)) {
            std::string stream, frame;
            bool done = false;
            {
                std::lock_guard<std::mutex> lk(frames_mutex_);
                done = frames_in_.feed(buf, static_cast<std::size_t>(n), stream, frame);
            }
            if (done && on_frame_) on_frame_(stream, std::move(frame), ip);
            packets_in_.fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        const auto h = vban::parse(buf, static_cast<std::size_t>(n), &audio, &text, &serial);
        if (!h) continue;
        packets_in_.fetch_add(1, std::memory_order_relaxed);
        if (h->protocol == vban::Protocol::text) {
            if (text_.on && h->stream == text_.stream && on_text_ &&
                std::find(text_.allowed_ips.begin(), text_.allowed_ips.end(), ip) != text_.allowed_ips.end())
                on_text_(text, ip);
            continue;
        }
        if (h->protocol == vban::Protocol::serial) {
            if (on_serial_) on_serial_(h->stream, serial, (static_cast<unsigned char>(buf[7]) & 0x10) != 0);
            continue;
        }
        if (h->protocol != vban::Protocol::audio) continue;
        for (auto& in : ins_) {
            if (in->cfg.port != port || in->cfg.name != h->stream) continue;
            if (!in->cfg.ip.empty() && in->cfg.ip != ip) continue;
            if (in->rate != h->sample_rate || in->port->channels() != h->channels) {
                // New rate or layout: pause the port, let the mix thread move on, then re-prepare.
                in->port->set_ready(false);
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
                in->port->prepare(h->sample_rate, engine_rate_, h->channels, max_block_);
                in->rate = h->sample_rate;
                in->port->set_ready(true);
            }
            in->port->push(audio.data(), h->samples);
        }
    }
}

}  // namespace sb::engine
