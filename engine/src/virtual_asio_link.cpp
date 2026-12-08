#include "sb/engine/virtual_asio_link.hpp"

#ifdef _WIN32
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <string>

#include "soundbar/sb_asio_shm.h"

namespace sb::engine {

bool VirtualAsioLink::open(int sample_rate, int clients, bool insert) {
    close();
    static_assert(SB_ASIO_CLIENTS == std::tuple_size_v<decltype(slots_)>);
    for (int i = 0; i < std::min(clients, SB_ASIO_CLIENTS); ++i) {
        const auto suffix = std::to_wstring(i);
        const auto name = (insert ? SB_ASIO_INSERT_SHM_PREFIX : SB_ASIO_SHM_PREFIX) + suffix;
        HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
            static_cast<DWORD>(sizeof(SbAsioShm)), name.c_str());
        if (!map) break;
        const bool existing = GetLastError() == ERROR_ALREADY_EXISTS;
        auto* shm = static_cast<SbAsioShm*>(MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SbAsioShm)));
        if (!shm) { CloseHandle(map); break; }
        if (!existing || shm->version != SB_ASIO_VERSION) std::memset(shm, 0, sizeof(SbAsioShm));
        shm->version = SB_ASIO_VERSION;
        shm->sample_rate = static_cast<uint32_t>(sample_rate);
        shm->channels = SB_ASIO_CH;
        MemoryBarrier();
        shm->magic = SB_ASIO_MAGIC;

        const auto tick = (insert ? SB_ASIO_INSERT_TICK_PREFIX : SB_ASIO_TICK_PREFIX) + suffix;
        slots_[static_cast<std::size_t>(i)] = {map, CreateEventW(nullptr, FALSE, FALSE, tick.c_str()), shm};
    }
    return is_open();
}

void VirtualAsioLink::close() {
    for (auto& slot : slots_) {
        if (slot.shm) {
            slot.shm->magic = 0;
            UnmapViewOfFile(slot.shm);
        }
        if (slot.map) CloseHandle(static_cast<HANDLE>(slot.map));
        if (slot.tick) CloseHandle(static_cast<HANDLE>(slot.tick));
        slot = {};
    }
}

int VirtualAsioLink::active_clients() const {
    return static_cast<int>(std::count_if(slots_.begin(), slots_.end(), [](const Slot& slot) {
        return slot.shm && slot.shm->daw_active != 0;
    }));
}

bool VirtualAsioLink::daw_active() const { return active_clients() != 0; }

void VirtualAsioLink::write(const float* x, int frames, int channels) {
    for (auto& slot : slots_) {
        auto* shm = slot.shm;
        if (!shm || shm->daw_active == 0) continue;
        const long long pos = shm->engine_pos;
        for (int i = 0; i < frames; ++i) {
            const auto at = static_cast<std::size_t>((pos + i) % SB_ASIO_RING);
            for (int c = 0; c < SB_ASIO_CH; ++c) shm->to_daw[c][at] = c < channels ? x[i * channels + c] : 0.0f;
        }
        MemoryBarrier();
        InterlockedExchange64(&shm->engine_pos, pos + frames);
        if (slot.tick) SetEvent(static_cast<HANDLE>(slot.tick));
    }
}

int VirtualAsioLink::read_add(float* x, int frames, int channels, bool full_block) {
    int read = 0;
    for (auto& slot : slots_) {
        auto* shm = slot.shm;
        if (!shm || shm->daw_active == 0) {
            slot.synced = false;
            continue;
        }
        const long long end = shm->daw_pos;
        if (!slot.synced || slot.read_pos > end || end - slot.read_pos > SB_ASIO_RING / 2) {
            slot.read_pos = std::max(0LL, end - 2LL * frames);
            slot.synced = true;
        }
        MemoryBarrier();
        const int n = static_cast<int>(std::min<long long>(frames, end - slot.read_pos));
        if (full_block && n < frames) continue;
        for (int i = 0; i < n; ++i) {
            const auto at = static_cast<std::size_t>((slot.read_pos + i) % SB_ASIO_RING);
            for (int c = 0; c < channels && c < SB_ASIO_CH; ++c) x[i * channels + c] += shm->from_daw[c][at];
        }
        slot.read_pos += n;
        read = std::max(read, n);
    }
    return read;
}

}  // namespace sb::engine
#else
namespace sb::engine {
bool VirtualAsioLink::open(int, int, bool) { return false; }
int VirtualAsioLink::active_clients() const { return 0; }
void VirtualAsioLink::close() {}
bool VirtualAsioLink::daw_active() const { return false; }
void VirtualAsioLink::write(const float*, int, int) {}
int VirtualAsioLink::read_add(float*, int, int, bool) { return 0; }
}  // namespace sb::engine
#endif
