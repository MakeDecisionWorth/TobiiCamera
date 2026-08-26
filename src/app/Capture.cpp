// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#include "Capture.h"
#include "../common/Protocol.h"

#include <windows.h>
#include <unknwn.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.MediaProperties.h>

#include <algorithm>

using namespace winrt;
using namespace winrt::Windows::Media::Capture;
using namespace winrt::Windows::Media::Capture::Frames;
using namespace winrt::Windows::Graphics::Imaging;

namespace {

struct __declspec(uuid("5b0d3235-4dba-4d44-865e-8f1d0e4fd04d")) __declspec(novtable)
IMemoryBufferByteAccess : ::IUnknown {
    virtual HRESULT __stdcall GetBuffer(uint8_t** value, uint32_t* capacity) = 0;
};

bool LooksLikeTobii(std::wstring const& name) {
    return name.find(L"Tobii") != std::wstring::npos && name.find(tobiicam::kVirtualCameraName) == std::wstring::npos;
}

bool HasKind(MediaFrameSourceGroup const& group, MediaFrameSourceKind kind) {
    for (auto&& info : group.SourceInfos())
        if (info.SourceKind() == kind) return true;
    return false;
}

// Needs a colour pin to be useful. The infrared pin is what identifies a Hello
// sensor, so it keeps ordinary webcams - which have no infrared stream - out of
// the device list even if the name check ever stops matching.
bool Qualifies(MediaFrameSourceGroup const& group) {
    if (!HasKind(group, MediaFrameSourceKind::Color)) return false;
    return LooksLikeTobii(std::wstring{ group.DisplayName() }) ||
           HasKind(group, MediaFrameSourceKind::Infrared);
}

} // namespace

namespace tobiicam {

Capture::~Capture() { Stop(); }

std::vector<CaptureDevice> Capture::Enumerate() {
    std::vector<CaptureDevice> devices;
    try {
        for (auto&& group : MediaFrameSourceGroup::FindAllAsync().get()) {
            if (!Qualifies(group)) continue;
            std::wstring name{ group.DisplayName() };
            devices.push_back({ std::wstring{ group.Id() }, name, LooksLikeTobii(name) });
        }
    } catch (hresult_error const&) {
        // Enumeration can fail transiently while a device is being reset.
    }

    // Tobii sensors first, so "automatic" picks one of them when present.
    std::stable_sort(devices.begin(), devices.end(),
                     [](CaptureDevice const& a, CaptureDevice const& b) {
                         return a.preferred && !b.preferred;
                     });
    return devices;
}

bool Capture::Start(const std::wstring& deviceId, SourceMode mode, FrameHandler handler) try {
    if (m_reader) return true;

    MediaFrameSourceGroup selected{ nullptr };
    for (auto&& group : MediaFrameSourceGroup::FindAllAsync().get()) {
        if (!Qualifies(group)) continue;
        if (!deviceId.empty()) {
            if (deviceId == std::wstring{ group.Id() }) { selected = group; break; }
            continue;
        }
        if (LooksLikeTobii(std::wstring{ group.DisplayName() })) { selected = group; break; }
        if (!selected) selected = group; // fallback: first qualifying device
    }
    if (!selected) return false;

    MediaCaptureInitializationSettings settings;
    settings.SourceGroup(selected);
    // Shared read-only: Windows Hello keeps working while we are streaming.
    settings.SharingMode(MediaCaptureSharingMode::SharedReadOnly);
    settings.StreamingCaptureMode(StreamingCaptureMode::Video);
    settings.MemoryPreference(MediaCaptureMemoryPreference::Cpu);

    MediaCapture capture;
    capture.InitializeAsync(settings).get();

    const auto wanted = (mode == SourceMode::Infrared) ? MediaFrameSourceKind::Infrared
                                                       : MediaFrameSourceKind::Color;
    MediaFrameSource source{ nullptr };
    for (auto&& entry : capture.FrameSources()) {
        if (entry.Value().Info().SourceKind() == wanted) {
            source = entry.Value();
            break;
        }
    }
    if (!source) return false;

    m_handler = std::move(handler);

    auto reader = capture.CreateFrameReaderAsync(source).get();
    m_token = reader.FrameArrived([this](MediaFrameReader const& sender,
                                         MediaFrameArrivedEventArgs const&) {
        auto frame = sender.TryAcquireLatestFrame();
        if (!frame) return;
        auto video = frame.VideoMediaFrame();
        if (!video) return;

        auto bitmap = video.SoftwareBitmap();
        if (!bitmap) return;

        // Grayscale is passed through as-is; anything else (the colour pin
        // delivers YUY2) is normalised to BGRA so the converter has one layout
        // to handle whatever subtype a device happens to use.
        PixelLayout layout = PixelLayout::Gray8;
        if (bitmap.BitmapPixelFormat() != BitmapPixelFormat::Gray8) {
            layout = PixelLayout::Bgra8;
            if (bitmap.BitmapPixelFormat() != BitmapPixelFormat::Bgra8)
                bitmap = SoftwareBitmap::Convert(bitmap, BitmapPixelFormat::Bgra8,
                                                 BitmapAlphaMode::Ignore);
        }

        auto buffer = bitmap.LockBuffer(BitmapBufferAccessMode::Read);
        auto plane = buffer.GetPlaneDescription(0);
        auto access = buffer.CreateReference().as<IMemoryBufferByteAccess>();

        uint8_t* data = nullptr;
        uint32_t capacity = 0;
        if (SUCCEEDED(access->GetBuffer(&data, &capacity)) && data && m_handler) {
            m_handler(layout,
                      data + plane.StartIndex,
                      static_cast<uint32_t>(plane.Width),
                      static_cast<uint32_t>(plane.Height),
                      static_cast<uint32_t>(plane.Stride));
        }
    });

    reader.StartAsync().get();
    m_capture = std::move(capture);
    m_reader = std::move(reader);
    return true;
} catch (hresult_error const&) {
    // Most often the device is momentarily owned by Windows Hello; the caller
    // retries on its next tick.
    Stop();
    return false;
}

void Capture::Stop() {
    if (m_reader) {
        try {
            m_reader.FrameArrived(m_token);
            m_reader.StopAsync().get();
        } catch (hresult_error const&) {
        }
        m_reader = nullptr;
    }
    if (m_capture) {
        try { m_capture.Close(); } catch (hresult_error const&) {}
        m_capture = nullptr;
    }
    m_handler = nullptr;
}

} // namespace tobiicam
