// Topology miniport: a bridge between the wave filter and the "physical" side. The physical-side pin
// carries the cable's name GUID, which Windows shows as the endpoint name.
#include "sbaudio.h"

namespace {

KSDATARANGE g_bridgeRanges[] = {{
    sizeof(KSDATARANGE), 0, 0, 0, STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO), STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG),
    STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)}};
PKSDATARANGE g_bridgeRangePtrs[] = {&g_bridgeRanges[0]};

PCCONNECTION_DESCRIPTOR g_connections[] = {{PCFILTER_NODE, 0, PCFILTER_NODE, 1}};

}  // namespace

class CMiniportTopology : public IMiniportTopology, public CUnknown {
public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CMiniportTopology);
    ~CMiniportTopology();
    IMP_IMiniportTopology;

    void Setup(ULONG cable, BOOLEAN capture);

private:
    PPORTTOPOLOGY m_port;
    PCPIN_DESCRIPTOR m_pins[2];
    PCFILTER_DESCRIPTOR m_filter;
};

void CMiniportTopology::Setup(ULONG cable, BOOLEAN capture) {
    // Render:  pin 0 = from the wave filter (in), pin 1 = "speaker" (out, named)
    // Capture: pin 0 = "line in" (in, named),     pin 1 = to the wave filter (out)
    const GUID* name = PinNameGuid(cable, capture);
    for (ULONG i = 0; i < 2; ++i) {
        PCPIN_DESCRIPTOR& p = m_pins[i];
        RtlZeroMemory(&p, sizeof p);
        p.KsPinDescriptor.DataRangesCount = SIZEOF_ARRAY(g_bridgeRangePtrs);
        p.KsPinDescriptor.DataRanges = g_bridgeRangePtrs;
        p.KsPinDescriptor.DataFlow = i == 0 ? KSPIN_DATAFLOW_IN : KSPIN_DATAFLOW_OUT;
        p.KsPinDescriptor.Communication = KSPIN_COMMUNICATION_NONE;
        p.KsPinDescriptor.Category = &KSCATEGORY_AUDIO;
    }
    PCPIN_DESCRIPTOR& physical = capture ? m_pins[0] : m_pins[1];
    physical.KsPinDescriptor.Category = capture ? &KSNODETYPE_LINE_CONNECTOR : &KSNODETYPE_SPEAKER;
    physical.KsPinDescriptor.Name = name;

    RtlZeroMemory(&m_filter, sizeof m_filter);
    m_filter.PinSize = sizeof(PCPIN_DESCRIPTOR);
    m_filter.PinCount = 2;
    m_filter.Pins = m_pins;
    m_filter.NodeSize = sizeof(PCNODE_DESCRIPTOR);
    m_filter.ConnectionCount = SIZEOF_ARRAY(g_connections);
    m_filter.Connections = g_connections;
}

CMiniportTopology::~CMiniportTopology() {
    if (m_port != nullptr) m_port->Release();
}

STDMETHODIMP_(NTSTATUS) CMiniportTopology::NonDelegatingQueryInterface(REFIID iid, PVOID* object) {
    if (IsEqualGUIDAligned(iid, IID_IUnknown)) {
        *object = PVOID(PUNKNOWN(PMINIPORTTOPOLOGY(this)));
    } else if (IsEqualGUIDAligned(iid, IID_IMiniport)) {
        *object = PVOID(PMINIPORT(this));
    } else if (IsEqualGUIDAligned(iid, IID_IMiniportTopology)) {
        *object = PVOID(PMINIPORTTOPOLOGY(this));
    } else {
        *object = nullptr;
        return STATUS_INVALID_PARAMETER;
    }
    PUNKNOWN(*object)->AddRef();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportTopology::Init(PUNKNOWN, PRESOURCELIST, PPORTTOPOLOGY port) {
    m_port = port;
    m_port->AddRef();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportTopology::GetDescription(PPCFILTER_DESCRIPTOR* description) {
    *description = &m_filter;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS) CMiniportTopology::DataRangeIntersection(ULONG, PKSDATARANGE, PKSDATARANGE, ULONG, PVOID, PULONG) {
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS CreateMiniportTopology(PUNKNOWN* unknown, ULONG cable, BOOLEAN capture) {
    auto* m = new (POOL_FLAG_NON_PAGED, SB_POOLTAG) CMiniportTopology(nullptr);
    if (m == nullptr) return STATUS_INSUFFICIENT_RESOURCES;
    m->Setup(cable, capture);
    m->AddRef();
    *unknown = PUNKNOWN(PMINIPORTTOPOLOGY(m));
    return STATUS_SUCCESS;
}
