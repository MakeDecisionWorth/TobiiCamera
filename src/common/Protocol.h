// TobiiCamera - shared contract between TobiiCamera.exe (producer) and
// TobiiCameraSource.dll (consumer, hosted by the Windows Camera Frame Server).
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
// WIN32_LEAN_AND_MEAN drops the COM headers, and C++/WinRT refuses to implement
// classic COM interfaces unless unknwn.h was seen first.
#include <unknwn.h>
#include <stdint.h>

namespace tobiicam {

// {C3DEF3B6-F887-44A9-BFEE-979E6EABB3E6}
// COM class id of the virtual camera media source, registered under
// HKLM\SOFTWARE\Classes\CLSID by install\install.ps1.
inline constexpr GUID kSourceClsid =
    { 0xc3def3b6, 0xf887, 0x44a9, { 0xbf, 0xee, 0x97, 0x9e, 0x6e, 0xab, 0xb3, 0xe6 } };

inline constexpr wchar_t kSourceClsidString[] = L"{C3DEF3B6-F887-44A9-BFEE-979E6EABB3E6}";
inline constexpr wchar_t kVirtualCameraName[] = L"Tobii Camera";

// The output contract is fixed. The Tobii Hello camera's colour pin is YUY2
// 640x480 @8fps; the producer scales and pads whatever the selected device
// delivers into that. Fixing it removes any need to negotiate a format across
// the process boundary before the frame server has activated the source.
//
// The same device also exposes an infrared pin, but the two share one sensor
// and the infrared image is only lit while the eye tracker's own illuminators
// fire, so it is black most of the time. The colour pin is the usable one.
inline constexpr uint32_t kFrameWidth  = 640;
inline constexpr uint32_t kFrameHeight = 480;
inline constexpr uint32_t kFrameRateNumerator   = 8;
inline constexpr uint32_t kFrameRateDenominator = 1;

// NV12: full-res Y plane followed by a half-res interleaved UV plane.
inline constexpr uint32_t kFrameStride = kFrameWidth;
inline constexpr uint32_t kYPlaneBytes = kFrameWidth * kFrameHeight;
inline constexpr uint32_t kFrameBytes  = kYPlaneBytes * 3 / 2;

inline constexpr uint32_t kMagic     = 0x4d434254; // 'TBCM'
inline constexpr uint32_t kVersion   = 3; // 2: colour NV12 640x480. 3: consumer heartbeat.

// How long the producer keeps trusting consumerActive without the heartbeat
// moving. A consumer that dies without shutting the source down - a frame
// server restart, say - leaves the flag set forever otherwise.
inline constexpr uint32_t kConsumerTimeoutMs = 2000;
inline constexpr uint32_t kSlotCount = 4;

// The frame server hosts the source as LOCAL SERVICE in session 0, so these
// objects must live in the global namespace. Creating there needs
// SeCreateGlobalPrivilege, which an interactive user does not hold - hence the
// DLL always creates and the app always opens.
inline constexpr wchar_t kMappingName[]     = L"Global\\TobiiCamera.Frames.v1";
inline constexpr wchar_t kFrameEventName[]  = L"Global\\TobiiCamera.NewFrame.v1";
inline constexpr wchar_t kDemandEventName[] = L"Global\\TobiiCamera.Demand.v1";

// Grants the interactive user (the producer) plus SYSTEM/LOCAL SERVICE (the
// frame server) full access to the objects the DLL creates.
inline constexpr wchar_t kObjectSddl[] =
    L"D:(A;;GA;;;SY)(A;;GA;;;LS)(A;;GA;;;BA)(A;;GA;;;IU)";

#pragma pack(push, 8)

struct SlotHeader {
    // Seqlock: odd while a write is in flight, even and incremented once it
    // has completed. Readers retry while it is odd or changed mid-copy.
    volatile LONG sequence;
    LONG          reserved;
    LONGLONG      timestamp100ns;
};

struct SharedHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t width;
    uint32_t height;
    uint32_t frameBytes;
    uint32_t slotCount;
    volatile LONG writeIndex;     // total frames published; slot = index % slotCount
    volatile LONG producerTick;   // producer heartbeat, bumped on every publish
    volatile LONG consumerActive; // non-zero while a client is streaming
    volatile LONG consumerTick;   // bumped by the DLL on every sample it asks for
    LONG     reserved[12];
};

#pragma pack(pop)

inline constexpr uint32_t kHeaderStride = (sizeof(SharedHeader) + 63u) & ~63u;
inline constexpr uint32_t kSlotStride   = ((sizeof(SlotHeader) + kFrameBytes) + 63u) & ~63u;
inline constexpr uint32_t kMappingBytes = kHeaderStride + kSlotStride * kSlotCount;

inline SlotHeader* SlotAt(void* base, uint32_t index) {
    auto bytes = static_cast<uint8_t*>(base) + kHeaderStride;
    return reinterpret_cast<SlotHeader*>(bytes + kSlotStride * (index % kSlotCount));
}

inline uint8_t* SlotPixels(SlotHeader* slot) {
    return reinterpret_cast<uint8_t*>(slot) + sizeof(SlotHeader);
}

} // namespace tobiicam
