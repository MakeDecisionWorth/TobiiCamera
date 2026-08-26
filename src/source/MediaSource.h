// The virtual camera media source. The Windows Camera Frame Server activates
// this class by CLSID on behalf of MFCreateVirtualCamera.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#pragma once

#include "../common/Protocol.h"
#include "MediaStream.h"

#include <winrt/base.h>
#include <mfidl.h>
#include <mfapi.h>
#include <ks.h>
#include <ksproxy.h>

#include <mutex>

namespace tobiicam {

struct MediaSource : winrt::implements<MediaSource, IMFMediaEventGenerator, IMFMediaSource,
                                       IMFMediaSourceEx, IMFGetService, IKsControl,
                                       IMFSampleAllocatorControl> {
    HRESULT Initialize();

    // IMFMediaEventGenerator
    IFACEMETHODIMP BeginGetEvent(IMFAsyncCallback* callback, IUnknown* state) noexcept override;
    IFACEMETHODIMP EndGetEvent(IMFAsyncResult* result, IMFMediaEvent** event) noexcept override;
    IFACEMETHODIMP GetEvent(DWORD flags, IMFMediaEvent** event) noexcept override;
    IFACEMETHODIMP QueueEvent(MediaEventType type, REFGUID extendedType, HRESULT status,
                              const PROPVARIANT* value) noexcept override;

    // IMFMediaSource
    IFACEMETHODIMP CreatePresentationDescriptor(IMFPresentationDescriptor** descriptor) noexcept override;
    IFACEMETHODIMP GetCharacteristics(DWORD* characteristics) noexcept override;
    IFACEMETHODIMP Pause() noexcept override;
    IFACEMETHODIMP Shutdown() noexcept override;
    IFACEMETHODIMP Start(IMFPresentationDescriptor* descriptor, const GUID* timeFormat,
                         const PROPVARIANT* startPosition) noexcept override;
    IFACEMETHODIMP Stop() noexcept override;

    // IMFMediaSourceEx
    IFACEMETHODIMP GetSourceAttributes(IMFAttributes** attributes) noexcept override;
    IFACEMETHODIMP GetStreamAttributes(DWORD streamId, IMFAttributes** attributes) noexcept override;
    IFACEMETHODIMP SetD3DManager(IUnknown* manager) noexcept override;

    // IMFGetService
    IFACEMETHODIMP GetService(REFGUID service, REFIID riid, LPVOID* object) noexcept override;

    // IKsControl
    IFACEMETHODIMP KsProperty(PKSPROPERTY property, ULONG propertyLength, LPVOID data,
                              ULONG dataLength, ULONG* bytesReturned) noexcept override;
    IFACEMETHODIMP KsMethod(PKSMETHOD method, ULONG methodLength, LPVOID data,
                            ULONG dataLength, ULONG* bytesReturned) noexcept override;
    IFACEMETHODIMP KsEvent(PKSEVENT event, ULONG eventLength, LPVOID data,
                           ULONG dataLength, ULONG* bytesReturned) noexcept override;

    // IMFSampleAllocatorControl
    IFACEMETHODIMP SetDefaultAllocator(DWORD outputStreamId, IUnknown* allocator) noexcept override;
    IFACEMETHODIMP GetAllocatorUsage(DWORD outputStreamId, DWORD* inputStreamId,
                                     MFSampleAllocatorUsage* usage) noexcept override;

private:
    HRESULT CheckShutdown() const;
    static HRESULT CreateMediaType(IMFMediaType** type);

    mutable std::mutex m_lock;
    bool               m_shutdown = false;
    bool               m_streamAnnounced = false;

    winrt::com_ptr<IMFMediaEventQueue>        m_eventQueue;
    winrt::com_ptr<IMFAttributes>             m_attributes;
    winrt::com_ptr<IMFStreamDescriptor>       m_streamDescriptor;
    winrt::com_ptr<IMFPresentationDescriptor> m_presentationDescriptor;
    winrt::com_ptr<IMFMediaStream2>           m_stream;
    MediaStream*                              m_streamImpl = nullptr;
};

} // namespace tobiicam
