// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#include "FrameRing.h"

#include <sddl.h>
#include <string.h>

namespace tobiicam {
namespace {

// Builds a SECURITY_ATTRIBUTES that lets the interactive user open objects the
// frame server creates in the global namespace.
bool BuildSecurity(SECURITY_ATTRIBUTES& sa, PSECURITY_DESCRIPTOR& sd) {
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            kObjectSddl, SDDL_REVISION_1, &sd, nullptr)) {
        return false;
    }
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = sd;
    sa.bInheritHandle = FALSE;
    return true;
}

} // namespace

FrameRing::~FrameRing() { Close(); }

bool FrameRing::Create() {
    std::lock_guard<std::mutex> guard(m_lock);
    if (m_header) return true;

    PSECURITY_DESCRIPTOR sd = nullptr;
    SECURITY_ATTRIBUTES sa{};
    SECURITY_ATTRIBUTES* psa = BuildSecurity(sa, sd) ? &sa : nullptr;

    m_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, psa, PAGE_READWRITE,
                                   0, kMappingBytes, kMappingName);
    m_newFrame = CreateEventW(psa, FALSE, FALSE, kFrameEventName);
    m_demand   = CreateEventW(psa, TRUE,  FALSE, kDemandEventName);
    if (sd) LocalFree(sd);

    if (!m_mapping || !m_newFrame || !m_demand) { Close(); return false; }

    m_view = MapViewOfFile(m_mapping, FILE_MAP_ALL_ACCESS, 0, 0, kMappingBytes);
    if (!m_view) { Close(); return false; }

    m_header = static_cast<SharedHeader*>(m_view);
    m_header->magic      = kMagic;
    m_header->version    = kVersion;
    m_header->width      = kFrameWidth;
    m_header->height     = kFrameHeight;
    m_header->frameBytes = kFrameBytes;
    m_header->slotCount  = kSlotCount;
    m_lastIndex = m_header->writeIndex;
    return true;
}

void FrameRing::Close() {
    if (m_header) InterlockedExchange(&m_header->consumerActive, 0);
    if (m_view)     { UnmapViewOfFile(m_view); m_view = nullptr; }
    if (m_mapping)  { CloseHandle(m_mapping);  m_mapping = nullptr; }
    if (m_newFrame) { CloseHandle(m_newFrame); m_newFrame = nullptr; }
    if (m_demand)   { CloseHandle(m_demand);   m_demand = nullptr; }
    m_header = nullptr;
}

void FrameRing::SetConsumerActive(bool active) {
    std::lock_guard<std::mutex> guard(m_lock);
    if (!m_header) return;
    InterlockedExchange(&m_header->consumerActive, active ? 1 : 0);
    if (active) SetEvent(m_demand); else ResetEvent(m_demand);
}

void FrameRing::SignalDemand() {
    std::lock_guard<std::mutex> guard(m_lock);
    if (m_demand) SetEvent(m_demand);
}

bool FrameRing::WaitForFrame(uint8_t* dest, DWORD timeoutMs) {
    {
        // Heartbeat, bumped whether or not a frame turns up: it is what tells
        // the producer this consumer is still alive, so a stalled producer must
        // not be able to stall it too.
        std::lock_guard<std::mutex> guard(m_lock);
        if (m_header) InterlockedIncrement(&m_header->consumerTick);
    }

    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    for (;;) {
        {
            std::lock_guard<std::mutex> guard(m_lock);
            if (!m_header) return false;

            const LONG index = m_header->writeIndex;
            if (index != m_lastIndex && index > 0) {
                // Seqlock read: retry while the writer is mid-slot or has
                // lapped us during the copy.
                SlotHeader* slot = SlotAt(m_view, static_cast<uint32_t>(index - 1));
                for (int attempt = 0; attempt < 8; ++attempt) {
                    const LONG before = slot->sequence;
                    if (before & 1) { YieldProcessor(); continue; }
                    memcpy(dest, SlotPixels(slot), kFrameBytes);
                    MemoryBarrier();
                    if (slot->sequence == before) {
                        m_lastIndex = index;
                        return true;
                    }
                }
                // Torn every time - treat as no frame and let the caller repeat.
                m_lastIndex = index;
                return false;
            }
        }

        const ULONGLONG now = GetTickCount64();
        if (now >= deadline) return false;
        if (WaitForSingleObject(m_newFrame, static_cast<DWORD>(deadline - now)) != WAIT_OBJECT_0)
            return false;
    }
}

} // namespace tobiicam
