// Loopback rings of the cables. Called at DISPATCH_LEVEL from the stream timers (non-paged code).
#include "sbaudio.h"

namespace {
Cable g_cables[kCableCount];
}

void* __cdecl operator new(size_t size, POOL_FLAGS flags, ULONG tag) noexcept {
    return ExAllocatePool2(flags, size, tag);  // zeroed
}
// operator delete(void*) comes from stdunk.lib (CUnknown::Release uses it).
void __cdecl operator delete(void* p, size_t) noexcept {
    if (p != nullptr) ExFreePoolWithTag(p, SB_POOLTAG);
}
void __cdecl operator delete[](void* p) noexcept {
    if (p != nullptr) ExFreePoolWithTag(p, SB_POOLTAG);
}

NTSTATUS CablesInit() {
    for (ULONG i = 0; i < kCableCount; ++i) {
        Cable& c = g_cables[i];
        KeInitializeSpinLock(&c.lock);
        c.channels = i == kHifiCable ? kMaxCableChannels : 2;
        c.frames = i == kHifiCable ? kHifiRingFrames : kRingFrames;
        c.ring = static_cast<LONG*>(ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(LONG) * c.channels * c.frames, SB_POOLTAG));
        if (c.ring == nullptr) {
            CablesFree();
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        c.written = 0;
        c.writerRate = 0;
        c.readerSynced = FALSE;
        c.readPos = 0;
    }
    return STATUS_SUCCESS;
}

void CablesFree() {
    for (ULONG i = 0; i < kCableCount; ++i) {
        if (g_cables[i].ring != nullptr) ExFreePoolWithTag(g_cables[i].ring, SB_POOLTAG);
        g_cables[i].ring = nullptr;
    }
}

Cable* CableGet(ULONG index) { return index < kCableCount ? &g_cables[index] : nullptr; }

void CableWrite(Cable* c, const LONG* frames, ULONG count, ULONG rate) {
    KIRQL irql;
    KeAcquireSpinLock(&c->lock, &irql);
    c->writerRate = rate;
    const ULONG ch = c->channels;
    for (ULONG i = 0; i < count; ++i) {
        const ULONG slot = static_cast<ULONG>((c->written + i) % c->frames) * ch;
        for (ULONG k = 0; k < ch; ++k) c->ring[slot + k] = frames[ch * i + k];
    }
    c->written += count;
    KeReleaseSpinLock(&c->lock, irql);
}

void CableWriterStop(Cable* c) {
    KIRQL irql;
    KeAcquireSpinLock(&c->lock, &irql);
    c->writerRate = 0;
    c->readerSynced = FALSE;
    KeReleaseSpinLock(&c->lock, irql);
}

void CableReaderReset(Cable* c) {
    KIRQL irql;
    KeAcquireSpinLock(&c->lock, &irql);
    c->readerSynced = FALSE;
    KeReleaseSpinLock(&c->lock, irql);
}

void CableRead(Cable* c, LONG* out, ULONG count, ULONG rate) {
    KIRQL irql;
    KeAcquireSpinLock(&c->lock, &irql);
    const ULONGLONG latency = static_cast<ULONGLONG>(rate) * kReaderLatencyMs / 1000;
    if (c->writerRate == 0) {
        // Nobody plays into the cable: silence, and resync when a writer starts.
        RtlZeroMemory(out, sizeof(LONG) * c->channels * count);
        c->readerSynced = FALSE;
        KeReleaseSpinLock(&c->lock, irql);
        return;
    }
    if (!c->readerSynced || c->readPos > c->written || c->written - c->readPos + count + 2 * latency > c->frames) {
        c->readPos = c->written > latency ? c->written - latency : 0;
        c->readerSynced = TRUE;
    }
    const ULONG ch = c->channels;
    for (ULONG i = 0; i < count; ++i) {
        if (c->readPos < c->written) {
            const ULONG slot = static_cast<ULONG>(c->readPos % c->frames) * ch;
            for (ULONG k = 0; k < ch; ++k) out[ch * i + k] = c->ring[slot + k];
            ++c->readPos;
        } else {
            for (ULONG k = 0; k < ch; ++k) out[ch * i + k] = 0;  // writer behind: silence, keep position
        }
    }
    KeReleaseSpinLock(&c->lock, irql);
}
