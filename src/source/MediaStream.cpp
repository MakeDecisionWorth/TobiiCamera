// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#include "MediaStream.h"
#include "MediaSource.h"

#include <mferror.h>
#include <string.h>

using winrt::com_ptr;
using winrt::check_hresult;

namespace tobiicam {

MediaStream::MediaStream(MediaSource* owner, IMFStreamDescriptor* descriptor)
    : m_owner(owner) {
    m_descriptor.copy_from(descriptor);
    check_hresult(MFCreateEventQueue(m_eventQueue.put()));

    m_duration = 10000000LL * kFrameRateDenominator / kFrameRateNumerator;

    // Near-black rather than uninitialised, so a consumer that opens the camera
    // before the producer connects still sees a valid picture.
    m_frame.assign(kFrameBytes, 0x80);
    memset(m_frame.data(), 0x10, kYPlaneBytes);

    m_wake.attach(CreateEventW(nullptr, FALSE, FALSE, nullptr));
}

HRESULT MediaStream::CheckShutdown() const {
    return m_shutdown ? MF_E_SHUTDOWN : S_OK;
}

HRESULT MediaStream::Start() try {
    std::lock_guard<std::mutex> guard(m_lock);
    check_hresult(CheckShutdown());
    if (m_state == MF_STREAM_STATE_RUNNING) return S_OK;

    m_ring.Create();
    m_ring.SetConsumerActive(true);

    if (!m_workerRunning.exchange(true))
        m_worker = std::thread([self = get_strong()] { self->WorkerLoop(); });

    m_state = MF_STREAM_STATE_RUNNING;
    check_hresult(m_eventQueue->QueueEventParamVar(MEStreamStarted, GUID_NULL, S_OK, nullptr));
    return S_OK;
} catch (...) { return winrt::to_hresult(); }

HRESULT MediaStream::Stop() try {
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (m_state == MF_STREAM_STATE_STOPPED) return S_OK;
        m_state = MF_STREAM_STATE_STOPPED;
        m_ring.SetConsumerActive(false);
    }
    {
        std::lock_guard<std::mutex> guard(m_tokenLock);
        m_tokens.clear();
    }
    return m_eventQueue->QueueEventParamVar(MEStreamStopped, GUID_NULL, S_OK, nullptr);
} catch (...) { return winrt::to_hresult(); }

HRESULT MediaStream::Shutdown() {
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (m_shutdown) return S_OK;
        m_shutdown = true;
        m_state = MF_STREAM_STATE_STOPPED;
    }

    m_workerRunning = false;
    SetEvent(m_wake.get());
    if (m_worker.joinable()) m_worker.join();

    m_ring.Close();
    if (m_eventQueue) { m_eventQueue->Shutdown(); m_eventQueue = nullptr; }
    m_descriptor = nullptr;
    m_owner = nullptr;
    return S_OK;
}

// --- IMFMediaEventGenerator -------------------------------------------------

IFACEMETHODIMP MediaStream::BeginGetEvent(IMFAsyncCallback* callback, IUnknown* state) noexcept {
    std::lock_guard<std::mutex> guard(m_lock);
    if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
    return m_eventQueue->BeginGetEvent(callback, state);
}

IFACEMETHODIMP MediaStream::EndGetEvent(IMFAsyncResult* result, IMFMediaEvent** event) noexcept {
    std::lock_guard<std::mutex> guard(m_lock);
    if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
    return m_eventQueue->EndGetEvent(result, event);
}

IFACEMETHODIMP MediaStream::GetEvent(DWORD flags, IMFMediaEvent** event) noexcept {
    com_ptr<IMFMediaEventQueue> queue;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
        queue = m_eventQueue;
    }
    // Called outside the lock: GetEvent blocks until an event arrives.
    return queue->GetEvent(flags, event);
}

IFACEMETHODIMP MediaStream::QueueEvent(MediaEventType type, REFGUID extendedType,
                                       HRESULT status, const PROPVARIANT* value) noexcept {
    std::lock_guard<std::mutex> guard(m_lock);
    if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
    return m_eventQueue->QueueEventParamVar(type, extendedType, status, value);
}

// --- IMFMediaStream ---------------------------------------------------------

IFACEMETHODIMP MediaStream::GetMediaSource(IMFMediaSource** source) noexcept {
    if (!source) return E_POINTER;
    *source = nullptr;
    std::lock_guard<std::mutex> guard(m_lock);
    if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
    return m_owner->QueryInterface(IID_PPV_ARGS(source));
}

IFACEMETHODIMP MediaStream::GetStreamDescriptor(IMFStreamDescriptor** descriptor) noexcept {
    if (!descriptor) return E_POINTER;
    *descriptor = nullptr;
    std::lock_guard<std::mutex> guard(m_lock);
    if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
    m_descriptor.copy_to(descriptor);
    return S_OK;
}

IFACEMETHODIMP MediaStream::RequestSample(IUnknown* token) noexcept {
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
        if (m_state != MF_STREAM_STATE_RUNNING) return MF_E_INVALIDREQUEST;
    }
    {
        std::lock_guard<std::mutex> guard(m_tokenLock);
        com_ptr<IUnknown> held;
        held.copy_from(token);
        m_tokens.push_back(std::move(held));
    }
    SetEvent(m_wake.get());
    return S_OK;
}

// --- IMFMediaStream2 --------------------------------------------------------

IFACEMETHODIMP MediaStream::SetStreamState(MF_STREAM_STATE state) noexcept {
    switch (state) {
    case MF_STREAM_STATE_PAUSED:
    case MF_STREAM_STATE_RUNNING: return Start();
    case MF_STREAM_STATE_STOPPED: return Stop();
    default: return MF_E_INVALID_STATE_TRANSITION;
    }
}

IFACEMETHODIMP MediaStream::GetStreamState(MF_STREAM_STATE* state) noexcept {
    if (!state) return E_POINTER;
    std::lock_guard<std::mutex> guard(m_lock);
    if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
    *state = m_state;
    return S_OK;
}

// --- frame delivery ---------------------------------------------------------

void MediaStream::WorkerLoop() {
    // The pipeline pulls; we answer one request per iteration and let the wait
    // on the producer's frame event provide the pacing.
    while (m_workerRunning) {
        com_ptr<IUnknown> token;
        bool have = false;
        {
            std::lock_guard<std::mutex> guard(m_tokenLock);
            if (!m_tokens.empty()) {
                token = std::move(m_tokens.front());
                m_tokens.pop_front();
                have = true;
            }
        }

        if (!have) {
            WaitForSingleObject(m_wake.get(), 100);
            continue;
        }

        // On timeout m_frame still holds the previous picture, which is then
        // re-sent. That keeps consumers alive across producer hiccups.
        const DWORD timeout = static_cast<DWORD>(m_duration / 10000) * 2;
        m_ring.WaitForFrame(m_frame.data(), timeout);

        DeliverOne(token.get());
    }
}

HRESULT MediaStream::DeliverOne(IUnknown* token) {
    com_ptr<IMFSample> sample;
    HRESULT hr = BuildSample(token, sample.put());

    std::lock_guard<std::mutex> guard(m_lock);
    if (m_shutdown || m_state != MF_STREAM_STATE_RUNNING || !m_eventQueue) return S_OK;
    if (FAILED(hr)) return m_eventQueue->QueueEventParamVar(MEError, GUID_NULL, hr, nullptr);
    return m_eventQueue->QueueEventParamUnk(MEMediaSample, GUID_NULL, S_OK, sample.get());
}

HRESULT MediaStream::BuildSample(IUnknown* token, IMFSample** result) try {
    // A plain buffer, not MFCreate2DMediaBuffer: the 2D allocator pads the
    // height to a 64-row boundary, so GetTotalLength no longer matches the
    // MF_MT_SAMPLE_SIZE we advertise. 560 is already 16-aligned in both
    // dimensions, so a packed buffer needs no padding of its own.
    com_ptr<IMFMediaBuffer> buffer;
    check_hresult(MFCreateMemoryBuffer(kFrameBytes, buffer.put()));

    BYTE* dst = nullptr; DWORD capacity = 0;
    check_hresult(buffer->Lock(&dst, &capacity, nullptr));
    memcpy(dst, m_frame.data(), kFrameBytes);
    check_hresult(buffer->Unlock());
    check_hresult(buffer->SetCurrentLength(kFrameBytes));

    com_ptr<IMFSample> sample;
    check_hresult(MFCreateSample(sample.put()));
    check_hresult(sample->AddBuffer(buffer.get()));

    check_hresult(sample->SetSampleTime(MFGetSystemTime()));
    check_hresult(sample->SetSampleDuration(m_duration));
    if (token) check_hresult(sample->SetUnknown(MFSampleExtension_Token, token));

    *result = sample.detach();
    return S_OK;
} catch (...) { return winrt::to_hresult(); }

} // namespace tobiicam
