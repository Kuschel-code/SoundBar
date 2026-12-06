// WaveRT miniport and stream of one cable side. Position comes from the performance counter; a
// 1 ms high-resolution timer (and every position query) moves the frames between the cyclic buffer the
// audio engine sees and the cable's ring.
#include "sbaudio.h"

namespace {

// ─── Descriptors ─────────────────────────────────────────────────────────────
KSDATARANGE_AUDIO g_streamRanges[] = {{
    {sizeof(KSDATARANGE_AUDIO), 0, 0, 0, STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO), STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM),
     STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)},
    2,      // max channels
    16,     // min bits
    32,     // max bits
    44100,  // min rate
    96000,  // max rate
}};
PKSDATARANGE g_streamRangePtrs[] = {PKSDATARANGE(&g_streamRanges[0])};
KSDATARANGE_AUDIO g_hifiRanges[] = {{
    {sizeof(KSDATARANGE_AUDIO), 0, 0, 0, STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO), STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM),
     STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)},
    kMaxCableChannels, 16, 32, 8000, 384000,
}};
PKSDATARANGE g_hifiRangePtrs[] = {PKSDATARANGE(&g_hifiRanges[0])};

KSDATARANGE g_bridgeRanges[] = {{
    sizeof(KSDATARANGE), 0, 0, 0, STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO), STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG),
    STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)}};
PKSDATARANGE g_bridgeRangePtrs[] = {&g_bridgeRanges[0]};

// Render: pin 0 = sink from the system (stream), pin 1 = bridge to the topology filter.
PCPIN_DESCRIPTOR g_renderPins[] = {
    {1, 1, 0, nullptr,
     {0, nullptr, 0, nullptr, SIZEOF_ARRAY(g_streamRangePtrs), g_streamRangePtrs, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK,
      &KSCATEGORY_AUDIO, nullptr, 0}},
    {0, 0, 0, nullptr,
     {0, nullptr, 0, nullptr, SIZEOF_ARRAY(g_bridgeRangePtrs), g_bridgeRangePtrs, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE,
      &KSCATEGORY_AUDIO, nullptr, 0}},
};
// Capture: pin 0 = bridge from the topology filter, pin 1 = source to the system (stream).
PCPIN_DESCRIPTOR g_capturePins[] = {
    {0, 0, 0, nullptr,
     {0, nullptr, 0, nullptr, SIZEOF_ARRAY(g_bridgeRangePtrs), g_bridgeRangePtrs, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_NONE,
      &KSCATEGORY_AUDIO, nullptr, 0}},
    {1, 1, 0, nullptr,
     {0, nullptr, 0, nullptr, SIZEOF_ARRAY(g_streamRangePtrs), g_streamRangePtrs, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SINK,
      &PINNAME_CAPTURE, nullptr, 0}},
};

PCPIN_DESCRIPTOR g_hifiRenderPins[] = {
    {1, 1, 0, nullptr,
     {0, nullptr, 0, nullptr, SIZEOF_ARRAY(g_hifiRangePtrs), g_hifiRangePtrs, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK,
      &KSCATEGORY_AUDIO, nullptr, 0}},
    {0, 0, 0, nullptr,
     {0, nullptr, 0, nullptr, SIZEOF_ARRAY(g_bridgeRangePtrs), g_bridgeRangePtrs, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE,
      &KSCATEGORY_AUDIO, nullptr, 0}},
};
PCPIN_DESCRIPTOR g_hifiCapturePins[] = {
    {0, 0, 0, nullptr,
     {0, nullptr, 0, nullptr, SIZEOF_ARRAY(g_bridgeRangePtrs), g_bridgeRangePtrs, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_NONE,
      &KSCATEGORY_AUDIO, nullptr, 0}},
    {1, 1, 0, nullptr,
     {0, nullptr, 0, nullptr, SIZEOF_ARRAY(g_hifiRangePtrs), g_hifiRangePtrs, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SINK,
      &PINNAME_CAPTURE, nullptr, 0}},
};

PCNODE_DESCRIPTOR g_renderNodes[] = {{0, nullptr, &KSNODETYPE_DAC, nullptr}};
PCNODE_DESCRIPTOR g_captureNodes[] = {{0, nullptr, &KSNODETYPE_ADC, nullptr}};

PCCONNECTION_DESCRIPTOR g_renderConnections[] = {
    {PCFILTER_NODE, 0, 0, KSNODEPIN_STANDARD_IN},
    {0, KSNODEPIN_STANDARD_OUT, PCFILTER_NODE, 1},
};
PCCONNECTION_DESCRIPTOR g_captureConnections[] = {
    {PCFILTER_NODE, 0, 0, KSNODEPIN_STANDARD_IN},
    {0, KSNODEPIN_STANDARD_OUT, PCFILTER_NODE, 1},
};

PCFILTER_DESCRIPTOR g_renderFilter = {
    0, nullptr, sizeof(PCPIN_DESCRIPTOR), SIZEOF_ARRAY(g_renderPins), g_renderPins, sizeof(PCNODE_DESCRIPTOR),
    SIZEOF_ARRAY(g_renderNodes), g_renderNodes, SIZEOF_ARRAY(g_renderConnections), g_renderConnections, 0, nullptr};
PCFILTER_DESCRIPTOR g_captureFilter = {
    0, nullptr, sizeof(PCPIN_DESCRIPTOR), SIZEOF_ARRAY(g_capturePins), g_capturePins, sizeof(PCNODE_DESCRIPTOR),
    SIZEOF_ARRAY(g_captureNodes), g_captureNodes, SIZEOF_ARRAY(g_captureConnections), g_captureConnections, 0, nullptr};

PCFILTER_DESCRIPTOR g_hifiRenderFilter = {
    0, nullptr, sizeof(PCPIN_DESCRIPTOR), SIZEOF_ARRAY(g_hifiRenderPins), g_hifiRenderPins, sizeof(PCNODE_DESCRIPTOR),
    SIZEOF_ARRAY(g_renderNodes), g_renderNodes, SIZEOF_ARRAY(g_renderConnections), g_renderConnections, 0, nullptr};
PCFILTER_DESCRIPTOR g_hifiCaptureFilter = {
    0, nullptr, sizeof(PCPIN_DESCRIPTOR), SIZEOF_ARRAY(g_hifiCapturePins), g_hifiCapturePins, sizeof(PCNODE_DESCRIPTOR),
    SIZEOF_ARRAY(g_captureNodes), g_captureNodes, SIZEOF_ARRAY(g_captureConnections), g_captureConnections, 0, nullptr};

constexpr ULONG kRenderStreamPin = 0;
constexpr ULONG kCaptureStreamPin = 1;
constexpr ULONG kChunk = 256;  // frames per conversion step

struct Format {
    ULONG rate = 0, channels = 0, bytes = 0, blockAlign = 0;
};

bool parse_format(PKSDATAFORMAT f, Format& out, bool hifi) {
    if (f == nullptr || f->FormatSize < sizeof(KSDATAFORMAT_WAVEFORMATEX)) return false;
    if (!IsEqualGUIDAligned(f->MajorFormat, KSDATAFORMAT_TYPE_AUDIO) || !IsEqualGUIDAligned(f->Specifier, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX))
        return false;
    const WAVEFORMATEX* w = &reinterpret_cast<PKSDATAFORMAT_WAVEFORMATEX>(f)->WaveFormatEx;
    if (w->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
        if (f->FormatSize < sizeof(KSDATAFORMAT) + sizeof(WAVEFORMATEXTENSIBLE)) return false;
        const auto* x = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(w);
        if (!IsEqualGUIDAligned(x->SubFormat, KSDATAFORMAT_SUBTYPE_PCM)) return false;
    } else if (w->wFormatTag != WAVE_FORMAT_PCM) {
        return false;
    }
    if (w->nChannels < 1 || w->nChannels > (hifi ? kMaxCableChannels : 2u)) return false;
    if (w->wBitsPerSample != 16 && w->wBitsPerSample != 24 && w->wBitsPerSample != 32) return false;
    if (hifi ? (w->nSamplesPerSec < 8000 || w->nSamplesPerSec > 384000) : (w->nSamplesPerSec < 44100 || w->nSamplesPerSec > 96000)) return false;
    if (w->nBlockAlign != w->nChannels * (w->wBitsPerSample / 8)) return false;
    out.rate = w->nSamplesPerSec;
    out.channels = w->nChannels;
    out.bytes = w->wBitsPerSample / 8u;
    out.blockAlign = w->nBlockAlign;
    return true;
}

LONG read_sample(const UCHAR* p, ULONG bytes) {
    switch (bytes) {
        case 2: return static_cast<LONG>(*reinterpret_cast<const SHORT*>(p)) << 16;
        case 3: return static_cast<LONG>((static_cast<ULONG>(p[2]) << 24) | (static_cast<ULONG>(p[1]) << 16) | (static_cast<ULONG>(p[0]) << 8));
        default: return *reinterpret_cast<const LONG*>(p);
    }
}

void write_sample(UCHAR* p, ULONG bytes, LONG v) {
    switch (bytes) {
        case 2: *reinterpret_cast<SHORT*>(p) = static_cast<SHORT>(v >> 16); break;
        case 3:
            p[0] = static_cast<UCHAR>(static_cast<ULONG>(v) >> 8);
            p[1] = static_cast<UCHAR>(static_cast<ULONG>(v) >> 16);
            p[2] = static_cast<UCHAR>(static_cast<ULONG>(v) >> 24);
            break;
        default: *reinterpret_cast<LONG*>(p) = v; break;
    }
}

}  // namespace

// ─── Stream ──────────────────────────────────────────────────────────────────
class CMiniportWaveRTStream : public IMiniportWaveRTStream, public CUnknown {
public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CMiniportWaveRTStream);
    ~CMiniportWaveRTStream();
    IMP_IMiniportWaveRTStream;

    NTSTATUS Init(PPORTWAVERTSTREAM port, ULONG cable, BOOLEAN capture, const Format& format);

private:
    static VOID TimerCallback(PEX_TIMER timer, PVOID context);
    void UpdateLocked();  // m_lock held

    PPORTWAVERTSTREAM m_port;
    Cable* m_cable;
    BOOLEAN m_capture;
    Format m_format;
    KSSTATE m_state;
    PMDL m_mdl;
    UCHAR* m_buffer;
    ULONG m_bufferSize;
    KSPIN_LOCK m_lock;
    PEX_TIMER m_timer;
    LONGLONG m_qpcFreq;
    LONGLONG m_runStart;
    ULONGLONG m_framesBase;  // frames at the last start
    ULONGLONG m_framesDone;  // frames moved so far
    LONG m_scratch[kMaxCableChannels * kChunk];
};

NTSTATUS CMiniportWaveRTStream::Init(PPORTWAVERTSTREAM port, ULONG cable, BOOLEAN capture, const Format& format) {
    m_port = port;
    m_port->AddRef();
    m_cable = CableGet(cable);
    m_capture = capture;
    m_format = format;
    m_state = KSSTATE_STOP;
    KeInitializeSpinLock(&m_lock);
    LARGE_INTEGER f;
    KeQueryPerformanceCounter(&f);
    m_qpcFreq = f.QuadPart;
    m_timer = ExAllocateTimer(TimerCallback, this, EX_TIMER_HIGH_RESOLUTION);
    if (m_cable == nullptr || m_timer == nullptr) return STATUS_INSUFFICIENT_RESOURCES;
    return STATUS_SUCCESS;
}

CMiniportWaveRTStream::~CMiniportWaveRTStream() {
    if (m_timer != nullptr) ExDeleteTimer(m_timer, TRUE, TRUE, nullptr);
    if (m_cable != nullptr) {
        if (m_capture) CableReaderReset(m_cable);
        else CableWriterStop(m_cable);
    }
    if (m_port != nullptr) m_port->Release();
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::NonDelegatingQueryInterface(REFIID iid, PVOID* object) {
    if (IsEqualGUIDAligned(iid, IID_IUnknown)) {
        *object = PVOID(PUNKNOWN(PMINIPORTWAVERTSTREAM(this)));
    } else if (IsEqualGUIDAligned(iid, IID_IMiniportWaveRTStream)) {
        *object = PVOID(PMINIPORTWAVERTSTREAM(this));
    } else {
        *object = nullptr;
        return STATUS_INVALID_PARAMETER;
    }
    PUNKNOWN(*object)->AddRef();
    return STATUS_SUCCESS;
}

VOID CMiniportWaveRTStream::TimerCallback(PEX_TIMER, PVOID context) {
    auto* s = static_cast<CMiniportWaveRTStream*>(context);
    KIRQL irql;
    KeAcquireSpinLock(&s->m_lock, &irql);
    s->UpdateLocked();
    KeReleaseSpinLock(&s->m_lock, irql);
}

void CMiniportWaveRTStream::UpdateLocked() {
    if (m_state != KSSTATE_RUN || m_buffer == nullptr || m_format.blockAlign == 0) return;
    const LONGLONG now = KeQueryPerformanceCounter(nullptr).QuadPart;
    const ULONGLONG elapsed = static_cast<ULONGLONG>(now - m_runStart);
    const ULONGLONG freq = static_cast<ULONGLONG>(m_qpcFreq);
    const ULONGLONG target = m_framesBase + (elapsed / freq) * m_format.rate + ((elapsed % freq) * m_format.rate) / freq;
    if (target <= m_framesDone) return;
    const ULONG bufferFrames = m_bufferSize / m_format.blockAlign;
    ULONGLONG todo = target - m_framesDone;
    if (todo > bufferFrames) {  // far behind (debugger, long stall): skip instead of looping
        m_framesDone = target - bufferFrames;
        todo = bufferFrames;
    }
    while (todo > 0) {
        const ULONG pos = static_cast<ULONG>(m_framesDone % bufferFrames);
        ULONG n = todo < kChunk ? static_cast<ULONG>(todo) : kChunk;
        if (n > bufferFrames - pos) n = bufferFrames - pos;
        UCHAR* p = m_buffer + static_cast<SIZE_T>(pos) * m_format.blockAlign;
        const ULONG ch = m_format.channels, b = m_format.bytes, cc = m_cable->channels;
        if (!m_capture) {
            for (ULONG i = 0; i < n; ++i) {
                const UCHAR* f = p + static_cast<SIZE_T>(i) * m_format.blockAlign;
                LONG* o = m_scratch + cc * i;
                for (ULONG k = 0; k < cc; ++k) o[k] = k < ch ? read_sample(f + k * b, b) : (ch == 1 && k == 1 ? o[0] : 0);
            }
            CableWrite(m_cable, m_scratch, n, m_format.rate);
        } else {
            CableRead(m_cable, m_scratch, n, m_format.rate);
            for (ULONG i = 0; i < n; ++i) {
                UCHAR* f = p + static_cast<SIZE_T>(i) * m_format.blockAlign;
                const LONG* s = m_scratch + cc * i;
                if (ch == 1 && cc >= 2) {
                    write_sample(f, b, (s[0] >> 1) + (s[1] >> 1));
                } else {
                    for (ULONG k = 0; k < ch; ++k) write_sample(f + k * b, b, k < cc ? s[k] : 0);
                }
            }
        }
        m_framesDone += n;
        todo -= n;
    }
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::SetFormat(PKSDATAFORMAT) { return STATUS_NOT_SUPPORTED; }

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::SetState(KSSTATE state) {
    KIRQL irql;
    if (state == KSSTATE_RUN && m_state != KSSTATE_RUN) {
        KeAcquireSpinLock(&m_lock, &irql);
        m_runStart = KeQueryPerformanceCounter(nullptr).QuadPart;
        m_framesBase = m_framesDone;
        m_state = KSSTATE_RUN;
        KeReleaseSpinLock(&m_lock, irql);
        const LONGLONG period = static_cast<LONGLONG>(kTimerPeriodUs) * 10;  // 100 ns units
        ExSetTimer(m_timer, -period, period, nullptr);
        return STATUS_SUCCESS;
    }
    if (state != KSSTATE_RUN && m_state == KSSTATE_RUN) {
        ExCancelTimer(m_timer, nullptr);
        KeAcquireSpinLock(&m_lock, &irql);
        UpdateLocked();
        m_state = state;
        KeReleaseSpinLock(&m_lock, irql);
        if (m_capture) CableReaderReset(m_cable);
        else CableWriterStop(m_cable);
    }
    KeAcquireSpinLock(&m_lock, &irql);
    m_state = state;
    if (state == KSSTATE_STOP) {
        m_framesBase = 0;
        m_framesDone = 0;
    }
    KeReleaseSpinLock(&m_lock, irql);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::GetPosition(PKSAUDIO_POSITION position) {
    if (position == nullptr) return STATUS_INVALID_PARAMETER;
    KIRQL irql;
    KeAcquireSpinLock(&m_lock, &irql);
    UpdateLocked();
    ULONGLONG offset = 0;
    if (m_buffer != nullptr && m_format.blockAlign != 0) {
        const ULONG bufferFrames = m_bufferSize / m_format.blockAlign;
        offset = (m_framesDone % bufferFrames) * m_format.blockAlign;
    }
    KeReleaseSpinLock(&m_lock, irql);
    position->PlayOffset = offset;
    position->WriteOffset = offset;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::AllocateAudioBuffer(ULONG requestedSize, PMDL* mdlOut, ULONG* actualSize, ULONG* offsetFromFirstPage,
                                                                  MEMORY_CACHING_TYPE* cacheType) {
    if (mdlOut == nullptr || actualSize == nullptr || offsetFromFirstPage == nullptr || cacheType == nullptr) return STATUS_INVALID_PARAMETER;
    ULONG size = requestedSize - requestedSize % m_format.blockAlign;
    if (size == 0) size = m_format.blockAlign * (m_format.rate / 100);  // 10 ms
    PHYSICAL_ADDRESS high;
    high.QuadPart = MAXLONGLONG;
    PMDL mdl = m_port->AllocatePagesForMdl(high, size);
    if (mdl == nullptr) return STATUS_INSUFFICIENT_RESOURCES;
    auto* va = static_cast<UCHAR*>(m_port->MapAllocatedPages(mdl, MmCached));
    if (va == nullptr) {
        m_port->FreePagesFromMdl(mdl);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(va, size);
    KIRQL irql;
    KeAcquireSpinLock(&m_lock, &irql);
    m_mdl = mdl;
    m_buffer = va;
    m_bufferSize = size;
    KeReleaseSpinLock(&m_lock, irql);
    *mdlOut = mdl;
    *actualSize = size;
    *offsetFromFirstPage = 0;
    *cacheType = MmCached;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(VOID) CMiniportWaveRTStream::FreeAudioBuffer(PMDL mdl, ULONG) {
    KIRQL irql;
    KeAcquireSpinLock(&m_lock, &irql);
    UCHAR* va = m_buffer;
    m_buffer = nullptr;
    m_bufferSize = 0;
    m_mdl = nullptr;
    KeReleaseSpinLock(&m_lock, irql);
    if (mdl != nullptr) {
        if (va != nullptr) m_port->UnmapAllocatedPages(va, mdl);
        m_port->FreePagesFromMdl(mdl);
    }
}

STDMETHODIMP_(VOID) CMiniportWaveRTStream::GetHWLatency(KSRTAUDIO_HWLATENCY* latency) {
    if (latency == nullptr) return;
    latency->FifoSize = 0;
    latency->ChipsetDelay = 0;
    latency->CodecDelay = 0;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::GetPositionRegister(KSRTAUDIO_HWREGISTER*) { return STATUS_NOT_SUPPORTED; }
STDMETHODIMP_(NTSTATUS) CMiniportWaveRTStream::GetClockRegister(KSRTAUDIO_HWREGISTER*) { return STATUS_NOT_SUPPORTED; }

// ─── Miniport ────────────────────────────────────────────────────────────────
class CMiniportWaveRT : public IMiniportWaveRT, public CUnknown {
public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CMiniportWaveRT);
    ~CMiniportWaveRT();
    IMP_IMiniportWaveRT;

    ULONG m_cable;
    BOOLEAN m_capture;

private:
    PPORTWAVERT m_port;
};

CMiniportWaveRT::~CMiniportWaveRT() {
    if (m_port != nullptr) m_port->Release();
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::NonDelegatingQueryInterface(REFIID iid, PVOID* object) {
    if (IsEqualGUIDAligned(iid, IID_IUnknown)) {
        *object = PVOID(PUNKNOWN(PMINIPORTWAVERT(this)));
    } else if (IsEqualGUIDAligned(iid, IID_IMiniport)) {
        *object = PVOID(PMINIPORT(this));
    } else if (IsEqualGUIDAligned(iid, IID_IMiniportWaveRT)) {
        *object = PVOID(PMINIPORTWAVERT(this));
    } else {
        *object = nullptr;
        return STATUS_INVALID_PARAMETER;
    }
    PUNKNOWN(*object)->AddRef();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::Init(PUNKNOWN, PRESOURCELIST, PPORTWAVERT port) {
    m_port = port;
    m_port->AddRef();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::GetDescription(PPCFILTER_DESCRIPTOR* description) {
    if (m_cable == kHifiCable) *description = m_capture ? &g_hifiCaptureFilter : &g_hifiRenderFilter;
    else *description = m_capture ? &g_captureFilter : &g_renderFilter;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::DataRangeIntersection(ULONG, PKSDATARANGE, PKSDATARANGE, ULONG, PVOID, PULONG) {
    return STATUS_NOT_IMPLEMENTED;  // PortCls' default intersection over the data ranges
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::GetDeviceDescription(PDEVICE_DESCRIPTION description) {
    RtlZeroMemory(description, sizeof(DEVICE_DESCRIPTION));
    description->Master = TRUE;
    description->ScatterGather = TRUE;
    description->Dma32BitAddresses = TRUE;
    description->InterfaceType = PCIBus;
    description->MaximumLength = 0xFFFFFFFF;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportWaveRT::NewStream(PMINIPORTWAVERTSTREAM* outStream, PPORTWAVERTSTREAM portStream, ULONG pin, BOOLEAN capture,
                                                   PKSDATAFORMAT format) {
    *outStream = nullptr;
    if (capture != m_capture || pin != (m_capture ? kCaptureStreamPin : kRenderStreamPin)) return STATUS_INVALID_PARAMETER;
    Format f;
    if (!parse_format(format, f, m_cable == kHifiCable)) return STATUS_NO_MATCH;
    auto* stream = new (POOL_FLAG_NON_PAGED, SB_POOLTAG) CMiniportWaveRTStream(nullptr);
    if (stream == nullptr) return STATUS_INSUFFICIENT_RESOURCES;
    stream->AddRef();
    const NTSTATUS status = stream->Init(portStream, m_cable, m_capture, f);
    if (!NT_SUCCESS(status)) {
        stream->Release();
        return status;
    }
    *outStream = PMINIPORTWAVERTSTREAM(stream);  // our reference goes to the port
    return STATUS_SUCCESS;
}

NTSTATUS CreateMiniportWaveRT(PUNKNOWN* unknown, ULONG cable, BOOLEAN capture) {
    auto* m = new (POOL_FLAG_NON_PAGED, SB_POOLTAG) CMiniportWaveRT(nullptr);
    if (m == nullptr) return STATUS_INSUFFICIENT_RESOURCES;
    m->m_cable = cable;
    m->m_capture = capture;
    m->AddRef();
    *unknown = PUNKNOWN(PMINIPORTWAVERT(m));
    return STATUS_SUCCESS;
}
