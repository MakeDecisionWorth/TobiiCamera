// Persisted user choices. Everything lives under HKCU, so nothing here needs
// elevation - only the one-time COM registration in install\install.ps1 does.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#pragma once

#include "SourceMode.h"

#include <windows.h>
#include <string>

namespace tobiicam {

class Settings {
public:
    bool OutputEnabled() const;
    void SetOutputEnabled(bool enabled);

    SourceMode Source() const;
    void SetSource(SourceMode mode);

    // Empty means "pick a Tobii device automatically".
    std::wstring DeviceId() const;
    void SetDeviceId(const std::wstring& id);

    bool RunAtStartup() const;
    void SetRunAtStartup(bool enabled);

    // BCP-47 tag overriding the system UI language. Empty selects automatically.
    // There is no menu for this by design; set it under HKCU when the system
    // language is not the one you want the tray in.
    std::wstring Language() const;

private:
    static DWORD        ReadDword(const wchar_t* name, DWORD fallback);
    static void         WriteDword(const wchar_t* name, DWORD value);
    static std::wstring ReadString(HKEY root, const wchar_t* subkey, const wchar_t* name);
};

} // namespace tobiicam
