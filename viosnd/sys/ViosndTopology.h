#pragma once

#define VIOSND_TOPOOUT_NAME L"QcAqsticAudioRenderTopoA"
#define VIOSND_TOPOIN_NAME  L"QcAqsticAudioCaptureTopoA"

enum {
    VIOSND_TOPO_PIN_SOURCE = 0,
    VIOSND_TOPO_PIN_BRIDGE = 1
};

NTSTATUS
ViosndCreateTopologyMiniport(
    _In_ BOOLEAN Capture,
    _Outptr_ PMINIPORT *Miniport);
