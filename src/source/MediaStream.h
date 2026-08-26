// The single video stream exposed by the virtual camera.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#pragma once

#include "../common/Protocol.h"
#include "FrameRing.h"

#include <winrt/base.h>
#include <mfidl.h>
#include <mfapi.h>

#include <atomic>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace tobiicam {

struct MediaSource;

struct MediaStream : winrt::implements<MediaStream, IMFMediaEventGenerator, IMFMediaStream, IMFMediaStream2> {
    MediaStream(MediaSource* owner, IMFStreamDescriptor* descriptor);

    HRESULT Start();
    HRESULT Stop();
    HRESULT Shutdown();

    // IMFMediaEventGenerator
    IFACEMETHODIMP BeginGetEvent(IMFAsyncCallback* callback, IUnknown* state) noexcept override;
    IFACEMETHODIMP EndGetEvent(IMFAsyncResult* result, IMFMediaEvent** event) noexcept override;
    IFACEMETHODIMP GetEvent(DWORD flags, IMFMediaEvent** event) noexcept override;
    IFACEMETHODIMP QueueEvent(MediaEventType type, REFGUID extendedType, HRESULT status,
                              const PROPVARIANT* value) noexcept override;

    // IMFMediaStream
    IFACEMETHODIMP GetMediaSource(IMFMediaSource** source) noexcept override;
    IFACEMETHODIMP GetStreamDescriptor(IMFStreamDescriptor** descriptor) noexcept override;
    IFACEMETHODIMP RequestSample(IUnknown* token) noexcept override;

    // IMFMediaStream2
    IFACEMETHODIMP SetStreamState(MF_STREAM_STATE state) noexcept override;
    IFACEMETHODIMP GetStreamState(MF_STREAM_STATE* state) noexcept override;

private:
    void WorkerLoop();
    HRESULT DeliverOne(IUnknown* token);
    HRESULT BuildSample(IUnknown* token, IMFSample** sample);
    HRESULT CheckShutdown() const;

    MediaSource*                        m_owner; // weak; the source outlives the stream
    winrt::com_ptr<IMFStreamDescriptor> m_descriptor;
    winrt::com_ptr<IMFMediaEventQueue>  m_eventQueue;

    mutable std::mutex                  m_lock;
    bool                                m_shutdown = false;
    MF_STREAM_STATE                     m_state = MF_STREAM_STATE_STOPPED;

    FrameRing                           m_ring;
    std::vector<uint8_t>                m_frame;   // last good NV12 frame
    LONGLONG                            m_duration = 0;

    std::thread                         m_worker;
    std::atomic<bool>                   m_workerRunning{ false };
    winrt::handle                       m_wake;
    std::mutex                          m_tokenLock;
    std::deque<winrt::com_ptr<IUnknown>> m_tokens;
};

} // namespace tobiicam
