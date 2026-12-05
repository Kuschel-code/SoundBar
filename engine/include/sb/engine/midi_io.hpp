#pragma once
// MIDI ports of the engine (WinMM on Windows; none elsewhere). Input messages go through a lock-free queue
// to a handler thread; output is used for controller feedback.

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "sb/midi.hpp"
#include "sb/rt.hpp"

namespace sb::engine {

class MidiIo {
public:
    using Handler = std::function<void(const MidiMessage&)>;
    MidiIo();
    ~MidiIo();
    static std::vector<std::string> inputs();
    static std::vector<std::string> outputs();
    // Opens the devices by name (empty = none). Errors are returned as text, the rest keeps working.
    std::string open(const std::string& in_name, const std::string& out_name, Handler on_message);
    void close();
    void send(const MidiMessage& m);
    bool input_open() const;

    // Called by the driver callback (any thread).
    void push(const MidiMessage& m) { queue_.push(m); }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    SpscQueue<MidiMessage> queue_{1024};
    Handler handler_;
    std::atomic<bool> running_{false};
    std::thread thread_;
};

}  // namespace sb::engine
