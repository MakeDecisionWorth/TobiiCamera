// Reads colour frames from the Tobii Hello camera.
//
// The device is registered only under KSCATEGORY_SENSOR_CAMERA, so it is
// invisible to DirectShow and to DeviceInformation(VideoCapture). WinRT frame
// source groups are the supported way to reach it.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#pragma once

#include "SourceMode.h"

#include <winrt/base.h>
#include <winrt/Windows.Media.Capture.h>
#include <winrt/Windows.Media.Capture.Frames.h>

#include <functional>
#include <string>
#include <vector>

namespace tobiicam {

struct CaptureDevice {
    std::wstring id;
    std::wstring name;
    bool         preferred = false; // a Tobii device rather than some other sensor camera
};

class Capture {
public:
    using FrameHandler = std::function<void(PixelLayout layout, const uint8_t* pixels,
                                            uint32_t width, uint32_t height, uint32_t stride)>;

    ~Capture();

    static std::vector<CaptureDevice> Enumerate();

    // deviceId may be empty, which selects a device automatically.
    bool Start(const std::wstring& deviceId, SourceMode mode, FrameHandler handler);
    void Stop();
    bool Running() const { return m_reader != nullptr; }

private:
    winrt::Windows::Media::Capture::MediaCapture           m_capture{ nullptr };
    winrt::Windows::Media::Capture::Frames::MediaFrameReader m_reader{ nullptr };
    winrt::event_token                                     m_token{};
    FrameHandler                                           m_handler;
};

} // namespace tobiicam
