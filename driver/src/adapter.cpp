// Adapter: driver entry, device start, one wave + topology filter pair per cable side.
#include <initguid.h>  // storage for the GUIDs below and the PortCls interface IDs (selectany)

#include "sbaudio.h"
#include "names.h"

namespace {

PDRIVER_UNLOAD g_portclsUnload = nullptr;

NTSTATUS InstallSide(PDEVICE_OBJECT device, PIRP irp, PRESOURCELIST resources, ULONG cable, BOOLEAN capture) {
    WCHAR waveName[32], topoName[32];
    RtlStringCchPrintfW(waveName, 32, capture ? L"WaveCapture%u" : L"WaveRender%u", cable);
    RtlStringCchPrintfW(topoName, 32, capture ? L"TopoCapture%u" : L"TopoRender%u", cable);

    PPORT topoPort = nullptr, wavePort = nullptr;
    PUNKNOWN topoMiniport = nullptr, waveMiniport = nullptr;
    NTSTATUS s = PcNewPort(&topoPort, CLSID_PortTopology);
    if (NT_SUCCESS(s)) s = CreateMiniportTopology(&topoMiniport, cable, capture);
    if (NT_SUCCESS(s)) s = topoPort->Init(device, irp, topoMiniport, nullptr, resources);
    if (NT_SUCCESS(s)) s = PcRegisterSubdevice(device, topoName, topoPort);
    if (NT_SUCCESS(s)) s = PcNewPort(&wavePort, CLSID_PortWaveRT);
    if (NT_SUCCESS(s)) s = CreateMiniportWaveRT(&waveMiniport, cable, capture);
    if (NT_SUCCESS(s)) s = wavePort->Init(device, irp, waveMiniport, nullptr, resources);
    if (NT_SUCCESS(s)) s = PcRegisterSubdevice(device, waveName, wavePort);
    if (NT_SUCCESS(s)) {
        // Render: wave bridge (1) → topology in (0). Capture: topology out (1) → wave bridge (0).
        s = capture ? PcRegisterPhysicalConnection(device, topoPort, 1, wavePort, 0)
                    : PcRegisterPhysicalConnection(device, wavePort, 1, topoPort, 0);
    }
    if (waveMiniport != nullptr) waveMiniport->Release();
    if (topoMiniport != nullptr) topoMiniport->Release();
    if (wavePort != nullptr) wavePort->Release();
    if (topoPort != nullptr) topoPort->Release();
    return s;
}

NTSTATUS StartDevice(PDEVICE_OBJECT device, PIRP irp, PRESOURCELIST resources) {
    for (ULONG c = 0; c < kCableCount; ++c) {
        NTSTATUS s = InstallSide(device, irp, resources, c, FALSE);
        if (NT_SUCCESS(s)) s = InstallSide(device, irp, resources, c, TRUE);
        if (!NT_SUCCESS(s)) return s;
    }
    return STATUS_SUCCESS;
}

NTSTATUS AddDevice(PDRIVER_OBJECT driver, PDEVICE_OBJECT pdo) {
    return PcAddAdapterDevice(driver, pdo, PCPFNSTARTDEVICE(StartDevice), 4 * kCableCount, 0);
}

VOID DriverUnload(PDRIVER_OBJECT driver) {
    if (g_portclsUnload != nullptr) g_portclsUnload(driver);
    CablesFree();
}

}  // namespace

const GUID* PinNameGuid(ULONG cable, BOOLEAN capture) {
    if (cable >= kCableCount) return nullptr;
    return capture ? kCaptureNames[cable] : kRenderNames[cable];
}

extern "C" DRIVER_INITIALIZE DriverEntry;

extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registryPath) {
    NTSTATUS s = CablesInit();
    if (!NT_SUCCESS(s)) return s;
    s = PcInitializeAdapterDriver(driver, registryPath, reinterpret_cast<PDRIVER_ADD_DEVICE>(AddDevice));
    if (!NT_SUCCESS(s)) {
        CablesFree();
        return s;
    }
    g_portclsUnload = driver->DriverUnload;
    driver->DriverUnload = DriverUnload;
    return STATUS_SUCCESS;
}
