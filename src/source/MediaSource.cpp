// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#include "MediaSource.h"

#include <mferror.h>
#include <ksmedia.h>

using winrt::com_ptr;
using winrt::check_hresult;
using winrt::make_self;

namespace tobiicam {

HRESULT MediaSource::CheckShutdown() const {
    return m_shutdown ? MF_E_SHUTDOWN : S_OK;
}

HRESULT MediaSource::CreateMediaType(IMFMediaType** result) try {
    com_ptr<IMFMediaType> type;
    check_hresult(MFCreateMediaType(type.put()));
    check_hresult(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    check_hresult(type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12));
    check_hresult(MFSetAttributeSize(type.get(), MF_MT_FRAME_SIZE, kFrameWidth, kFrameHeight));
    check_hresult(MFSetAttributeRatio(type.get(), MF_MT_FRAME_RATE,
                                      kFrameRateNumerator, kFrameRateDenominator));
    check_hresult(MFSetAttributeRatio(type.get(), MF_MT_FRAME_RATE_RANGE_MIN,
                                      kFrameRateNumerator, kFrameRateDenominator));
    check_hresult(MFSetAttributeRatio(type.get(), MF_MT_FRAME_RATE_RANGE_MAX,
                                      kFrameRateNumerator, kFrameRateDenominator));
    check_hresult(MFSetAttributeRatio(type.get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
    check_hresult(type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
    check_hresult(type->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE));
    check_hresult(type->SetUINT32(MF_MT_DEFAULT_STRIDE, kFrameStride));
    check_hresult(type->SetUINT32(MF_MT_SAMPLE_SIZE, kFrameBytes));
    check_hresult(type->SetUINT32(MF_MT_FIXED_SIZE_SAMPLES, TRUE));
    *result = type.detach();
    return S_OK;
} catch (...) { return winrt::to_hresult(); }

HRESULT MediaSource::Initialize() try {
    check_hresult(MFCreateEventQueue(m_eventQueue.put()));
    check_hresult(MFCreateAttributes(m_attributes.put(), 4));

    com_ptr<IMFMediaType> type;
    check_hresult(CreateMediaType(type.put()));

    IMFMediaType* types[] = { type.get() };
    check_hresult(MFCreateStreamDescriptor(0, ARRAYSIZE(types), types, m_streamDescriptor.put()));

    com_ptr<IMFMediaTypeHandler> handler;
    check_hresult(m_streamDescriptor->GetMediaTypeHandler(handler.put()));
    check_hresult(handler->SetCurrentMediaType(type.get()));

    // Without these the frame server will not treat the stream as a capture pin.
    check_hresult(m_streamDescriptor->SetUINT32(MF_DEVICESTREAM_STREAM_ID, 0));
    check_hresult(m_streamDescriptor->SetGUID(MF_DEVICESTREAM_STREAM_CATEGORY,
                                              PINNAME_VIDEO_CAPTURE));
    check_hresult(m_streamDescriptor->SetUINT32(MF_DEVICESTREAM_ATTRIBUTE_FRAMESOURCE_TYPES,
                                                MFFrameSourceTypes_Color));

    IMFStreamDescriptor* descriptors[] = { m_streamDescriptor.get() };
    check_hresult(MFCreatePresentationDescriptor(ARRAYSIZE(descriptors), descriptors,
                                                 m_presentationDescriptor.put()));
    check_hresult(m_presentationDescriptor->SelectStream(0));

    auto stream = make_self<MediaStream>(this, m_streamDescriptor.get());
    m_streamImpl = stream.get();
    m_stream = stream.as<IMFMediaStream2>();
    return S_OK;
} catch (...) { return winrt::to_hresult(); }

// --- IMFMediaEventGenerator -------------------------------------------------

IFACEMETHODIMP MediaSource::BeginGetEvent(IMFAsyncCallback* callback, IUnknown* state) noexcept {
    std::lock_guard<std::mutex> guard(m_lock);
    if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
    return m_eventQueue->BeginGetEvent(callback, state);
}

IFACEMETHODIMP MediaSource::EndGetEvent(IMFAsyncResult* result, IMFMediaEvent** event) noexcept {
    std::lock_guard<std::mutex> guard(m_lock);
    if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
    return m_eventQueue->EndGetEvent(result, event);
}

IFACEMETHODIMP MediaSource::GetEvent(DWORD flags, IMFMediaEvent** event) noexcept {
    com_ptr<IMFMediaEventQueue> queue;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
        queue = m_eventQueue;
    }
    // Called outside the lock: GetEvent blocks until an event arrives.
    return queue->GetEvent(flags, event);
}

IFACEMETHODIMP MediaSource::QueueEvent(MediaEventType type, REFGUID extendedType,
                                       HRESULT status, const PROPVARIANT* value) noexcept {
    std::lock_guard<std::mutex> guard(m_lock);
    if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
    return m_eventQueue->QueueEventParamVar(type, extendedType, status, value);
}

// --- IMFMediaSource ---------------------------------------------------------

IFACEMETHODIMP MediaSource::CreatePresentationDescriptor(IMFPresentationDescriptor** descriptor) noexcept {
    if (!descriptor) return E_POINTER;
    *descriptor = nullptr;
    std::lock_guard<std::mutex> guard(m_lock);
    if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
    return m_presentationDescriptor->Clone(descriptor);
}

IFACEMETHODIMP MediaSource::GetCharacteristics(DWORD* characteristics) noexcept {
    if (!characteristics) return E_POINTER;
    std::lock_guard<std::mutex> guard(m_lock);
    if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
    *characteristics = MFMEDIASOURCE_IS_LIVE;
    return S_OK;
}

IFACEMETHODIMP MediaSource::Pause() noexcept {
    return MF_E_INVALID_STATE_TRANSITION; // live source
}

IFACEMETHODIMP MediaSource::Start(IMFPresentationDescriptor* descriptor, const GUID* timeFormat,
                                  const PROPVARIANT* startPosition) noexcept try {
    if (!descriptor) return E_INVALIDARG;
    if (timeFormat && *timeFormat != GUID_NULL) return MF_E_UNSUPPORTED_TIME_FORMAT;

    com_ptr<IMFMediaStream2> stream;
    com_ptr<IMFMediaEventQueue> queue;
    bool announce = false;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        check_hresult(CheckShutdown());
        stream = m_stream;
        queue = m_eventQueue;
        announce = !m_streamAnnounced;
        m_streamAnnounced = true;
    }

    // The pipeline learns about the stream through the source's event queue;
    // the first Start announces it, later ones only refresh it.
    check_hresult(queue->QueueEventParamUnk(announce ? MENewStream : MEUpdatedStream,
                                            GUID_NULL, S_OK, stream.get()));
    check_hresult(stream->SetStreamState(MF_STREAM_STATE_RUNNING));

    PROPVARIANT position{};
    if (startPosition) {
        check_hresult(queue->QueueEventParamVar(MESourceStarted, GUID_NULL, S_OK, startPosition));
    } else {
        position.vt = VT_I8;
        position.hVal.QuadPart = 0;
        check_hresult(queue->QueueEventParamVar(MESourceStarted, GUID_NULL, S_OK, &position));
    }
    return S_OK;
} catch (...) { return winrt::to_hresult(); }

IFACEMETHODIMP MediaSource::Stop() noexcept try {
    com_ptr<IMFMediaStream2> stream;
    com_ptr<IMFMediaEventQueue> queue;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        check_hresult(CheckShutdown());
        stream = m_stream;
        queue = m_eventQueue;
    }
    check_hresult(stream->SetStreamState(MF_STREAM_STATE_STOPPED));
    return queue->QueueEventParamVar(MESourceStopped, GUID_NULL, S_OK, nullptr);
} catch (...) { return winrt::to_hresult(); }

IFACEMETHODIMP MediaSource::Shutdown() noexcept {
    MediaStream* stream = nullptr;
    com_ptr<IMFMediaEventQueue> queue;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (m_shutdown) return S_OK;
        m_shutdown = true;
        stream = m_streamImpl;
        queue = m_eventQueue;
    }

    // Outside the lock: the stream joins its worker thread on shutdown.
    if (stream) stream->Shutdown();
    if (queue) queue->Shutdown();

    std::lock_guard<std::mutex> guard(m_lock);
    m_stream = nullptr;
    m_streamImpl = nullptr;
    m_eventQueue = nullptr;
    m_presentationDescriptor = nullptr;
    m_streamDescriptor = nullptr;
    m_attributes = nullptr;
    return S_OK;
}

// --- IMFMediaSourceEx -------------------------------------------------------

IFACEMETHODIMP MediaSource::GetSourceAttributes(IMFAttributes** attributes) noexcept {
    if (!attributes) return E_POINTER;
    *attributes = nullptr;
    std::lock_guard<std::mutex> guard(m_lock);
    if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
    m_attributes.copy_to(attributes);
    return S_OK;
}

IFACEMETHODIMP MediaSource::GetStreamAttributes(DWORD streamId, IMFAttributes** attributes) noexcept {
    if (!attributes) return E_POINTER;
    *attributes = nullptr;
    if (streamId != 0) return MF_E_INVALIDSTREAMNUMBER;
    std::lock_guard<std::mutex> guard(m_lock);
    if (FAILED(CheckShutdown())) return MF_E_SHUTDOWN;
    return m_streamDescriptor->QueryInterface(IID_PPV_ARGS(attributes));
}

IFACEMETHODIMP MediaSource::SetD3DManager(IUnknown*) noexcept {
    return E_NOTIMPL; // frames are produced on the CPU
}

// --- IMFGetService ----------------------------------------------------------

IFACEMETHODIMP MediaSource::GetService(REFGUID, REFIID riid, LPVOID* object) noexcept {
    if (!object) return E_POINTER;
    *object = nullptr;
    return MF_E_UNSUPPORTED_SERVICE;
}

// --- IKsControl -------------------------------------------------------------
// The frame server probes for camera controls; this source exposes none.

IFACEMETHODIMP MediaSource::KsProperty(PKSPROPERTY, ULONG, LPVOID, ULONG, ULONG* bytesReturned) noexcept {
    if (bytesReturned) *bytesReturned = 0;
    return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND);
}

IFACEMETHODIMP MediaSource::KsMethod(PKSMETHOD, ULONG, LPVOID, ULONG, ULONG* bytesReturned) noexcept {
    if (bytesReturned) *bytesReturned = 0;
    return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND);
}

IFACEMETHODIMP MediaSource::KsEvent(PKSEVENT, ULONG, LPVOID, ULONG, ULONG* bytesReturned) noexcept {
    if (bytesReturned) *bytesReturned = 0;
    return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND);
}

// --- IMFSampleAllocatorControl ----------------------------------------------
// Samples are allocated by the stream itself, so there is nothing for the
// pipeline to hand us.

IFACEMETHODIMP MediaSource::SetDefaultAllocator(DWORD, IUnknown*) noexcept {
    return E_NOTIMPL;
}

IFACEMETHODIMP MediaSource::GetAllocatorUsage(DWORD outputStreamId, DWORD* inputStreamId,
                                              MFSampleAllocatorUsage* usage) noexcept {
    if (!inputStreamId || !usage) return E_POINTER;
    if (outputStreamId != 0) return MF_E_INVALIDSTREAMNUMBER;
    *inputStreamId = 0;
    *usage = MFSampleAllocatorUsage_UsesCustomAllocator;
    return S_OK;
}

} // namespace tobiicam
