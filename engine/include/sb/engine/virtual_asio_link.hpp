#pragma once
// Engine side of the virtual ASIO driver (sdk/include/soundbar/sb_asio_shm.h). Windows only; elsewhere a no-op.
#include <array>

struct SbAsioShm;  // sdk/include/soundbar/sb_asio_shm.h

namespace sb::engine {

class VirtualAsioLink {
public:
    ~VirtualAsioLink() { close(); }
    bool open(int sample_rate, int clients, bool insert = false);
    void close();
    bool is_open() const { return slots_[0].shm != nullptr; }
    int active_clients() const;
    bool daw_active() const;
    // Mix thread, once per block: the bus for the DAW's inputs, and the DAW's outputs added into `strip`.
    void write(const float* interleaved, int frames, int channels);
    int read_add(float* interleaved, int frames, int channels, bool full_block = false);

private:
    struct Slot {
        void* map = nullptr;
        void* tick = nullptr;
        ::SbAsioShm* shm = nullptr;
        long long read_pos = 0;
        bool synced = false;
    };
    std::array<Slot, 4> slots_;
};

}  // namespace sb::engine
