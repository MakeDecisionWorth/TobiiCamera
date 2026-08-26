// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#include "VirtualCamera.h"
#include "../common/Protocol.h"

namespace tobiicam {

VirtualCamera::~VirtualCamera() { Stop(); }

HRESULT VirtualCamera::Start() {
    if (m_camera) return S_OK;

    winrt::com_ptr<IMFVirtualCamera> camera;
    HRESULT hr = MFCreateVirtualCamera(
        MFVirtualCameraType_SoftwareCameraSource,
        MFVirtualCameraLifetime_Session,   // gone when this process exits
        MFVirtualCameraAccess_CurrentUser,
        kVirtualCameraName,
        kSourceClsidString,                // the registered media source
        nullptr, 0,
        camera.put());
    if (FAILED(hr)) return hr;

    hr = camera->Start(nullptr);
    if (FAILED(hr)) {
        camera->Remove();
        return hr;
    }

    m_camera = std::move(camera);
    return S_OK;
}

void VirtualCamera::Stop() {
    if (!m_camera) return;
    m_camera->Stop();
    m_camera->Remove();
    m_camera = nullptr;
}

} // namespace tobiicam
