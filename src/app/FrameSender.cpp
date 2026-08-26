// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#include "FrameSender.h"

#include <string.h>

namespace tobiicam {

FrameSender::~FrameSender() { Close(); }

bool FrameSender::Open() {
    if (m_header) return true;

    m_mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, kMappingName);
    if (!m_mapping) return false;

    m_newFrame = OpenEventW(EVENT_MODIFY_STATE, FALSE, kFrameEventName);
    if (!m_newFrame) { Close(); return false; }

    m_view = MapViewOfFile(m_mapping, FILE_MAP_ALL_ACCESS, 0, 0, kMappingBytes);
    if (!m_view) { Close(); return false; }

    auto header = static_cast<SharedHeader*>(m_view);
    if (header->magic != kMagic || header->version != kVersion ||
        header->frameBytes != kFrameBytes) {
        Close();
        return false;
    }

    m_header = header;
    return true;
}

void FrameSender::Close() {
    if (m_view)     { UnmapViewOfFile(m_view); m_view = nullptr; }
    if (m_mapping)  { CloseHandle(m_mapping);  m_mapping = nullptr; }
    if (m_newFrame) { CloseHandle(m_newFrame); m_newFrame = nullptr; }
    m_header = nullptr;
}

bool FrameSender::ConsumerActive() {
    if (!m_header) return false;

    if (!m_header->consumerActive) {
        m_lastTickChangeMs = 0;
        return false;
    }

    // The flag alone is not evidence: a consumer killed without shutting the
    // source down leaves it set. Only a moving heartbeat counts.
    const LONG tick = m_header->consumerTick;
    const ULONGLONG now = GetTickCount64();
    if (m_lastTickChangeMs == 0 || tick != m_lastTick) {
        m_lastTick = tick;
        m_lastTickChangeMs = now;
        return true;
    }
    return (now - m_lastTickChangeMs) < kConsumerTimeoutMs;
}

void FrameSender::Publish(const uint8_t* nv12) {
    if (!m_header) return;

    const LONG index = m_header->writeIndex;
    SlotHeader* slot = SlotAt(m_view, static_cast<uint32_t>(index));

    // Seqlock write: odd sequence marks the slot as being rewritten.
    InterlockedIncrement(&slot->sequence);
    MemoryBarrier();
    memcpy(SlotPixels(slot), nv12, kFrameBytes);
    slot->timestamp100ns = 0;
    MemoryBarrier();
    InterlockedIncrement(&slot->sequence);

    InterlockedIncrement(&m_header->writeIndex);
    InterlockedIncrement(&m_header->producerTick);
    SetEvent(m_newFrame);
}

} // namespace tobiicam
