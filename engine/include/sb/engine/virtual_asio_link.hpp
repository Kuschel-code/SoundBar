#pragma once
// Engine side of the virtual ASIO driver (sdk/include/soundbar/sb_asio_shm.h). Windows only; elsewhere a no-op.
struct SbAsioShm;  // sdk/include/soundbar/sb_asio_shm.h

namespace sb::engine {

class VirtualAsioLink {
public:
    ~VirtualAsioLink() { close(); }
    bool open(int sample_rate);
    void close();
    bool is_open() const { return shm_ != nullptr; }
    bool daw_active() const;
    // Mix thread, once per block: the bus for the DAW's inputs, and the DAW's outputs added into `strip`.
    void write(const float* interleaved, int frames, int channels);
    void read_add(float* interleaved, int frames, int channels);

private:
    void* map_ = nullptr;
    void* tick_ = nullptr;
    ::SbAsioShm* shm_ = nullptr;
    long long read_pos_ = 0;
    bool synced_ = false;
};

}  // namespace sb::engine
