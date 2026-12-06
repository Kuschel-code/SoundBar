#pragma once
// COM port ↔ VBAN serial bridge (architecture.md 7.5): bytes read from the port go out as VBAN serial
// packets; received packets are written to the port. Windows only (other systems: open() fails).
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <thread>

namespace sb::engine {

class SerialBridge {
public:
    using Reader = std::function<void(std::string_view bytes)>;
    ~SerialBridge() { close(); }
    // port: "COM3"; returns an error text or "".
    std::string open(const std::string& port, int baud, Reader on_read);
    void close();
    bool write(std::string_view bytes);
    bool is_open() const { return handle_ != 0; }

private:
    std::intptr_t handle_ = 0;
    std::atomic<bool> running_{false};
    std::thread thread_;
};

// Splits a byte stream into complete MIDI messages (running status is expanded); SysEx is skipped.
class MidiParser {
public:
    template <class Fn>
    void feed(std::string_view bytes, Fn&& emit) {
        for (unsigned char b : bytes) {
            if (b >= 0xF8) continue;  // real-time
            if (b & 0x80) {
                if (b >= 0xF0) {
                    status_ = 0;
                    continue;  // system common / SysEx: ignored
                }
                status_ = b;
                n_ = 0;
                continue;
            }
            if (status_ == 0) continue;
            data_[n_++] = b;
            const int need = (status_ & 0xF0) == 0xC0 || (status_ & 0xF0) == 0xD0 ? 1 : 2;
            if (n_ == need) {
                emit(status_, data_[0], need == 2 ? data_[1] : static_cast<unsigned char>(0));
                n_ = 0;
            }
        }
    }

private:
    unsigned char status_ = 0, data_[2] = {0, 0};
    int n_ = 0;
};

}  // namespace sb::engine
