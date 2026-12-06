// sbaudio.sys – SoundBar virtual audio driver (architecture.md section 6, decision E3).
// One root-enumerated PortCls adapter with WaveRT miniports. Every "cable" is a pair of endpoints:
// what an app plays into the render endpoint comes out of the capture endpoint. The engine uses the
// pairs as its virtual inputs (apps play into "SoundBar Input", the engine records its capture side) and
// virtual outputs (the engine plays into "… Output (feed)", apps record from "SoundBar Output").
// Own code; the structure follows Microsoft's public WaveRT documentation and samples.
#pragma once

#define _NEW_DELETE_OPERATORS_  // our own operators below (pool flags, not deprecated pool types)
#include <portcls.h>
#include <stdunk.h>
#include <ksdebug.h>
#include <ntstrsafe.h>

#define SB_POOLTAG 'aBoS'

// ─── Cables ──────────────────────────────────────────────────────────────────
// The table defines the endpoints; names come from the INF (pin name GUIDs, driver/make_inf.py).
constexpr ULONG kCableCount = 9;         // 8 standard cables + the Hi-Fi cable
constexpr ULONG kHifiCable = 8;
constexpr ULONG kRingFrames = 32768;     // standard cables: stereo int32 (≈ 0.68 s at 48 kHz)
constexpr ULONG kHifiRingFrames = 65536; // Hi-Fi cable: 8 channels (≈ 0.17 s at 384 kHz)
constexpr ULONG kMaxCableChannels = 8;
constexpr ULONG kReaderLatencyMs = 10;   // capture side starts this far behind the writer
constexpr ULONG kTimerPeriodUs = 1000;   // position/copy timer (high resolution)

struct Cable {
    KSPIN_LOCK lock;
    LONG* ring;           // frames × channels samples, left-justified 32 bit
    ULONG channels;       // 2, or 8 for the Hi-Fi cable
    ULONG frames;         // ring capacity in frames
    ULONGLONG written;    // frames written in total (writer clock)
    ULONG writerRate;     // Hz of the active writer, 0 = none
    BOOLEAN readerSynced;
    ULONGLONG readPos;    // frames read in total
};

NTSTATUS CablesInit();
void CablesFree();
Cable* CableGet(ULONG index);
// Writer side: `count` frames with the cable's channel count (int32) at `rate`.
void CableWrite(Cable* c, const LONG* frames, ULONG count, ULONG rate);
// Reader side: fills `out` (cable channels, int32) with `count` frames; silence where the writer is behind.
void CableRead(Cable* c, LONG* out, ULONG count, ULONG rate);
void CableWriterStop(Cable* c);
void CableReaderReset(Cable* c);

// ─── Factories ───────────────────────────────────────────────────────────────
NTSTATUS CreateMiniportWaveRT(PUNKNOWN* unknown, ULONG cable, BOOLEAN capture);
NTSTATUS CreateMiniportTopology(PUNKNOWN* unknown, ULONG cable, BOOLEAN capture);

// Pin name GUIDs (MediaCategories\{guid}\Name in the INF): render endpoints, then capture endpoints.
const GUID* PinNameGuid(ULONG cable, BOOLEAN capture);

// ─── Memory ──────────────────────────────────────────────────────────────────
void* __cdecl operator new(size_t size, POOL_FLAGS flags, ULONG tag) noexcept;  // noexcept: new-expressions check for null
void __cdecl operator delete(void* p, size_t) noexcept;
void __cdecl operator delete[](void* p) noexcept;
