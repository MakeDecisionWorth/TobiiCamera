// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#include "SourceActivate.h"

#include <mfapi.h>
#include <mferror.h>

using winrt::check_hresult;
using winrt::make_self;

namespace tobiicam {

SourceActivate::SourceActivate() {
    check_hresult(MFCreateAttributes(m_attributes.put(), 4));
}

IFACEMETHODIMP SourceActivate::ActivateObject(REFIID riid, void** object) noexcept try {
    if (!object) return E_POINTER;
    *object = nullptr;

    std::lock_guard<std::mutex> guard(m_lock);
    if (!m_source) {
        auto source = make_self<MediaSource>();
        check_hresult(source->Initialize());
        m_impl = source;
        m_source = source.as<IMFMediaSource>();
    }
    return m_source->QueryInterface(riid, object);
} catch (...) { return winrt::to_hresult(); }

IFACEMETHODIMP SourceActivate::DetachObject() noexcept {
    std::lock_guard<std::mutex> guard(m_lock);
    m_source = nullptr;
    m_impl = nullptr;
    return S_OK;
}

IFACEMETHODIMP SourceActivate::ShutdownObject() noexcept {
    winrt::com_ptr<IMFMediaSource> source;
    {
        std::lock_guard<std::mutex> guard(m_lock);
        source = std::move(m_source);
        m_impl = nullptr;
    }
    // Outside the lock: Shutdown joins the stream's worker thread.
    if (source) source->Shutdown();
    return S_OK;
}

} // namespace tobiicam
