// Registers and tears down the virtual camera device. The lifetime is tied to
// this process, so the device disappears from other apps as soon as output is
// switched off or TobiiCamera exits.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#pragma once

#include <winrt/base.h>
#include <mfvirtualcamera.h>

namespace tobiicam {

class VirtualCamera {
public:
    ~VirtualCamera();

    HRESULT Start();
    void    Stop();
    bool    Running() const { return m_camera != nullptr; }

private:
    winrt::com_ptr<IMFVirtualCamera> m_camera;
};

} // namespace tobiicam
