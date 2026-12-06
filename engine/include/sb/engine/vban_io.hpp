#pragma once
// VBAN network I/O of the engine (architecture.md 7.5): outgoing streams from buses, incoming streams to
// input strips (jitter buffer + adaptive resampler through InputPort), VBAN text as remote commands.
// Networking runs in its own threads; the mix thread only touches lock-free rings.

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "sb/engine/ports.hpp"
#include "sb/vban.hpp"
#include "sb/recorder.hpp"

namespace sb::engine {

struct VbanOutConfig {
    std::string name, host;
    int port = 6980;
    int sample_rate = 48000;
    int channels = 2;
    SampleFormat format = SampleFormat::pcm16;
    int bus = 0;
};

struct VbanInConfig {
    std::string name, ip;  // ip empty = any source
    int port = 6980;
    int strip = 0;
    int channels = 2;      // channels of the target strip
};

struct VbanTextConfig {
    bool on = false;
    std::string stream = "Command1";
    std::vector<std::string> allowed_ips;  // empty = none
};

class VbanIo {
public:
    using TextHandler = std::function<void(const std::string& text, const std::string& from)>;
    // Serial packets (MIDI or COM bridge): stream name, payload bytes, MIDI flag. Called on the receive thread.
    using SerialHandler = std::function<void(const std::string& stream, const std::string& bytes, bool midi)>;
    void set_serial_handler(SerialHandler h) { on_serial_ = std::move(h); }
    // Complete FRAME buffers (VBAN video images): stream, data, sender IP. Called on the receive thread.
    using FrameHandler = std::function<void(const std::string& stream, std::string data, const std::string& from)>;
    void set_frame_handler(FrameHandler h) { on_frame_ = std::move(h); }
    // Sends one frame (split into FRAME packets) to host:port.
    bool send_frame(const std::string& stream, const std::string& host, std::string_view data, int port = 6980);
    // Sends raw serial/MIDI bytes to host:port (any thread).
    bool send_serial(const std::string& stream, const std::string& host, std::string_view bytes, int baud, bool midi, int port = 6980);

    ~VbanIo() { stop(); }
    bool start(int engine_rate, int max_block, std::vector<VbanOutConfig> outs, std::vector<VbanInConfig> ins,
               VbanTextConfig text, TextHandler on_text, std::string& error);
    void stop();
    bool running() const { return running_.load(); }

    // Mix thread: offers the audio of a bus to every outgoing stream that uses it.
    void push_bus(int bus, const float* data, int frames, int channels);
    // Ports of the incoming streams (index as in the configuration), for the strips.
    InputPort* in_port(std::size_t i) { return i < ins_.size() ? ins_[i]->port.get() : nullptr; }
    std::size_t in_count() const { return ins_.size(); }
    int in_strip(std::size_t i) const { return i < ins_.size() ? ins_[i]->cfg.strip : -1; }
    std::uint64_t packets_in() const { return packets_in_.load(); }
    std::uint64_t packets_out() const { return packets_out_.load(); }

private:
    struct Out {
        VbanOutConfig cfg;
        std::unique_ptr<OutputPort> port;
        std::uint32_t frame = 0;
        std::vector<float> buf;
        unsigned long addr = 0;  // IPv4, network order
    };
    struct In {
        VbanInConfig cfg;
        std::unique_ptr<InputPort> port;
        int rate = 0;
    };
    void send_loop();
    void recv_loop(std::intptr_t sock, int port);

    std::vector<std::unique_ptr<Out>> outs_;
    std::vector<std::unique_ptr<In>> ins_;
    VbanTextConfig text_;
    TextHandler on_text_;
    SerialHandler on_serial_;
    FrameHandler on_frame_;
    vban::FrameAssembler frames_in_;
    std::mutex frames_mutex_;
    std::uint32_t frame_out_ = 0;
    std::mutex serial_mutex_;
    std::intptr_t serial_sock_ = -1;
    std::uint32_t serial_frame_ = 0;
    int engine_rate_ = 48000, max_block_ = 4096;
    std::intptr_t send_sock_ = -1;
    std::vector<std::intptr_t> recv_socks_;
    std::vector<std::thread> threads_;
    std::atomic<bool> running_{false};
    std::atomic<std::uint64_t> packets_in_{0}, packets_out_{0};
};

}  // namespace sb::engine
