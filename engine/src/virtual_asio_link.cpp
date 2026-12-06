#include "sb/engine/virtual_asio_link.hpp"

#ifdef _WIN32
#include <windows.h>

#include <algorithm>
#include <cstring>

#include "soundbar/sb_asio_shm.h"

namespace sb::engine {

bool VirtualAsioLink::open(int sample_rate) {
    close();
    HANDLE m = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(sizeof(SbAsioShm)), SB_ASIO_SHM_NAME);
    if (m == nullptr) return false;
    auto* s = static_cast<SbAsioShm*>(MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SbAsioShm)));
    if (s == nullptr) {
        CloseHandle(m);
        return false;
    }
    std::memset(s, 0, sizeof(SbAsioShm));
    s->version = SB_ASIO_VERSION;
    s->sample_rate = static_cast<uint32_t>(sample_rate);
    s->channels = SB_ASIO_CH;
    MemoryBarrier();
    s->magic = SB_ASIO_MAGIC;
    map_ = m;
    shm_ = s;
    tick_ = CreateEventW(nullptr, FALSE, FALSE, SB_ASIO_TICK_NAME);
    synced_ = false;
    return true;
}

void VirtualAsioLink::close() {
    if (shm_ != nullptr) {
        shm_->magic = 0;
        UnmapViewOfFile(shm_);
    }
    if (map_ != nullptr) CloseHandle(static_cast<HANDLE>(map_));
    if (tick_ != nullptr) CloseHandle(static_cast<HANDLE>(tick_));
    shm_ = nullptr;
    map_ = tick_ = nullptr;
}

bool VirtualAsioLink::daw_active() const { return shm_ != nullptr && shm_->daw_active != 0; }

void VirtualAsioLink::write(const float* x, int frames, int channels) {
    if (shm_ == nullptr) return;
    const long long pos = shm_->engine_pos;
    for (int i = 0; i < frames; ++i) {
        const auto slot = static_cast<std::size_t>((pos + i) % SB_ASIO_RING);
        for (int c = 0; c < SB_ASIO_CH; ++c) shm_->to_daw[c][slot] = c < channels ? x[i * channels + c] : 0.0f;
    }
    MemoryBarrier();
    InterlockedExchange64(&shm_->engine_pos, pos + frames);
    if (tick_ != nullptr) SetEvent(static_cast<HANDLE>(tick_));
}

void VirtualAsioLink::read_add(float* x, int frames, int channels) {
    if (shm_ == nullptr || shm_->daw_active == 0) {
        synced_ = false;
        return;
    }
    const long long avail_end = shm_->daw_pos;
    // Start (or restart after a gap) two blocks behind the DAW so it never waits for us.
    if (!synced_ || read_pos_ > avail_end || avail_end - read_pos_ > SB_ASIO_RING / 2) {
        read_pos_ = std::max(0LL, avail_end - 2LL * frames);
        synced_ = true;
    }
    MemoryBarrier();
    const int n = static_cast<int>(std::min<long long>(frames, avail_end - read_pos_));
    for (int i = 0; i < n; ++i) {
        const auto slot = static_cast<std::size_t>((read_pos_ + i) % SB_ASIO_RING);
        for (int c = 0; c < channels && c < SB_ASIO_CH; ++c) x[i * channels + c] += shm_->from_daw[c][slot];
    }
    read_pos_ += n;
}

}  // namespace sb::engine
#else
namespace sb::engine {
bool VirtualAsioLink::open(int) { return false; }
void VirtualAsioLink::close() {}
bool VirtualAsioLink::daw_active() const { return false; }
void VirtualAsioLink::write(const float*, int, int) {}
void VirtualAsioLink::read_add(float*, int, int) {}
}  // namespace sb::engine
#endif
