// Owns the virtual camera, the capture session and the frame ring, and keeps
// them consistent with what the user picked in the tray menu.
//
// All blocking work happens on this thread so the tray stays responsive.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#pragma once

#include "Capture.h"
#include "FrameConvert.h"
#include "FrameSender.h"
#include "VirtualCamera.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace tobiicam {

enum class OutputState {
    Disabled,   // the user switched output off
    Waiting,    // camera published, no app is streaming from it yet
    Streaming,  // an app is streaming and frames are flowing
    NoDevice,   // streaming was requested but no Tobii sensor could be opened
};

class Controller {
public:
    bool Start();
    void Shutdown();

    void SetEnabled(bool enabled);
    void SetDeviceId(const std::wstring& id);
    void SetSource(SourceMode mode);

    OutputState State() const { return m_state.load(); }

private:
    void Run();
    void Reconcile();
    void Wake();

    VirtualCamera       m_camera;
    FrameSender         m_sender;
    Capture             m_capture;
    FrameConverter      m_converter;

    std::thread              m_thread;
    std::mutex               m_lock;
    std::condition_variable  m_signal;
    bool                     m_running = false;

    std::atomic<bool>        m_enabled{ false };
    std::atomic<OutputState> m_state{ OutputState::Disabled };
    std::atomic<SourceMode>  m_source{ SourceMode::Colour };
    std::atomic<SourceMode>  m_activeSource{ SourceMode::Colour };

    std::mutex               m_deviceLock;
    std::wstring             m_deviceId;
    std::wstring             m_activeDeviceId;
};

} // namespace tobiicam
