// Consumer side of the frame ring. Owned by the media source, which runs
// inside the Windows Camera Frame Server.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#pragma once

#include "../common/Protocol.h"
#include <mutex>

namespace tobiicam {

class FrameRing {
public:
    ~FrameRing();

    // Creates the mapping and events. The DLL is the creator because the frame
    // server holds SeCreateGlobalPrivilege and the interactive producer does not.
    bool Create();
    void Close();

    // Marks the ring as being actively drained, which lets the producer skip
    // conversion work while nothing is listening.
    void SetConsumerActive(bool active);

    // Blocks up to timeoutMs for a frame newer than the last one returned.
    // Copies kFrameBytes of NV12 into dest. Returns false on timeout, in which
    // case the caller should repeat its previous frame.
    bool WaitForFrame(uint8_t* dest, DWORD timeoutMs);

    // Signals the producer that a client wants frames right now.
    void SignalDemand();

private:
    std::mutex    m_lock;
    HANDLE        m_mapping   = nullptr;
    HANDLE        m_newFrame  = nullptr;
    HANDLE        m_demand    = nullptr;
    void*         m_view      = nullptr;
    SharedHeader* m_header    = nullptr;
    LONG          m_lastIndex = 0;
};

} // namespace tobiicam
