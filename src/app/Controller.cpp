// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#include "Controller.h"

#include <mfapi.h>

#include <chrono>

namespace tobiicam {

bool Controller::Start() {
    std::lock_guard<std::mutex> guard(m_lock);
    if (m_running) return true;
    m_running = true;
    m_thread = std::thread([this] { Run(); });
    return true;
}

void Controller::Shutdown() {
    {
        std::lock_guard<std::mutex> guard(m_lock);
        if (!m_running) return;
        m_running = false;
    }
    m_signal.notify_all();
    if (m_thread.joinable()) m_thread.join();
}

void Controller::SetEnabled(bool enabled) {
    m_enabled = enabled;
    Wake();
}

void Controller::SetDeviceId(const std::wstring& id) {
    {
        std::lock_guard<std::mutex> guard(m_deviceLock);
        m_deviceId = id;
    }
    Wake();
}

void Controller::SetSource(SourceMode mode) {
    m_source = mode;
    Wake();
}

void Controller::Wake() { m_signal.notify_all(); }

void Controller::Run() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    MFStartup(MF_VERSION);

    for (;;) {
        Reconcile();

        std::unique_lock<std::mutex> guard(m_lock);
        // Polling: the frame ring only exists once some app opens the camera,
        // and there is no notification for that.
        m_signal.wait_for(guard, std::chrono::milliseconds(500), [this] { return !m_running; });
        if (!m_running) break;
    }

    m_capture.Stop();
    m_sender.Close();
    m_camera.Stop();

    MFShutdown();
    winrt::uninit_apartment();
}

void Controller::Reconcile() {
    if (!m_enabled) {
        if (m_capture.Running()) m_capture.Stop();
        if (m_sender.IsOpen())   m_sender.Close();
        if (m_camera.Running())  m_camera.Stop();
        m_state = OutputState::Disabled;
        return;
    }

    if (!m_camera.Running() && FAILED(m_camera.Start())) {
        m_state = OutputState::NoDevice;
        return;
    }

    if (!m_sender.IsOpen() && !m_sender.Open()) {
        // Nothing has opened the virtual camera yet, so the ring does not exist.
        if (m_capture.Running()) m_capture.Stop();
        m_state = OutputState::Waiting;
        return;
    }

    std::wstring wanted;
    {
        std::lock_guard<std::mutex> guard(m_deviceLock);
        wanted = m_deviceId;
    }

    // A device or pin change takes effect by restarting the session. The output
    // format is the same either way, so a client streaming from the virtual
    // camera never notices the switch.
    const SourceMode source = m_source.load();
    if (m_capture.Running() && (wanted != m_activeDeviceId || source != m_activeSource.load()))
        m_capture.Stop();

    if (!m_sender.ConsumerActive()) {
        if (m_capture.Running()) m_capture.Stop();
        m_state = OutputState::Waiting;
        return;
    }

    if (!m_capture.Running()) {
        const bool started = m_capture.Start(wanted, source,
            [this](PixelLayout layout, const uint8_t* pixels, uint32_t width,
                   uint32_t height, uint32_t stride) {
                // The infrared illuminators strobe, so half the frames off that
                // pin are unlit. Dropping them leaves the previous frame in
                // place instead of publishing a black flash.
                if (layout == PixelLayout::Gray8 && IsUnlit(pixels, width, height, stride))
                    return;

                m_converter.Convert(layout, pixels, width, height, stride);
                m_sender.Publish(m_converter.Frame());
            });
        if (!started) {
            m_state = OutputState::NoDevice;
            return;
        }
        m_activeDeviceId = wanted;
        m_activeSource = source;
    }

    m_state = OutputState::Streaming;
}

} // namespace tobiicam
