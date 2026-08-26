// Producer side of the frame ring.
//
// The DLL creates the shared section, so this side only ever opens it, and only
// succeeds once some app has actually started the virtual camera.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#pragma once

#include "../common/Protocol.h"

namespace tobiicam {

class FrameSender {
public:
    ~FrameSender();

    // Returns false while the consumer side does not exist yet; call again later.
    bool Open();
    void Close();
    bool IsOpen() const { return m_header != nullptr; }

    // True while a client is streaming from the virtual camera. Capture only
    // runs in that window, so the Tobii camera stays free the rest of the time.
    // Not const: it tracks the consumer's heartbeat between calls.
    bool ConsumerActive();

    void Publish(const uint8_t* nv12);

private:
    HANDLE        m_mapping  = nullptr;
    HANDLE        m_newFrame = nullptr;
    void*         m_view     = nullptr;
    SharedHeader* m_header   = nullptr;

    LONG          m_lastTick = 0;
    ULONGLONG     m_lastTickChangeMs = 0;
};

} // namespace tobiicam
