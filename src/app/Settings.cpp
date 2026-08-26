// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#include "Settings.h"

namespace tobiicam {
namespace {

constexpr wchar_t kSettingsKey[] = L"Software\\TobiiCamera";
constexpr wchar_t kRunKey[]      = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[]    = L"TobiiCamera";

std::wstring QuotedExePath() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    return L"\"" + std::wstring(path) + L"\"";
}

} // namespace

DWORD Settings::ReadDword(const wchar_t* name, DWORD fallback) {
    DWORD value = 0, size = sizeof(value), type = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, name, RRF_RT_REG_DWORD,
                     &type, &value, &size) != ERROR_SUCCESS) {
        return fallback;
    }
    return value;
}

void Settings::WriteDword(const wchar_t* name, DWORD value) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kSettingsKey, 0, nullptr, 0,
                        KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        return;
    }
    RegSetValueExW(key, name, 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&value), sizeof(value));
    RegCloseKey(key);
}

std::wstring Settings::ReadString(HKEY root, const wchar_t* subkey, const wchar_t* name) {
    DWORD size = 0;
    if (RegGetValueW(root, subkey, name, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS)
        return {};

    std::wstring value(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(root, subkey, name, RRF_RT_REG_SZ, nullptr, value.data(), &size) != ERROR_SUCCESS)
        return {};

    value.resize(wcslen(value.c_str()));
    return value;
}

bool Settings::OutputEnabled() const {
    return ReadDword(L"OutputEnabled", 1) != 0;
}

void Settings::SetOutputEnabled(bool enabled) {
    WriteDword(L"OutputEnabled", enabled ? 1 : 0);
}

SourceMode Settings::Source() const {
    return ReadDword(L"Source", 0) == 1 ? SourceMode::Infrared : SourceMode::Colour;
}

void Settings::SetSource(SourceMode mode) {
    WriteDword(L"Source", static_cast<DWORD>(mode));
}

std::wstring Settings::DeviceId() const {
    return ReadString(HKEY_CURRENT_USER, kSettingsKey, L"DeviceId");
}

void Settings::SetDeviceId(const std::wstring& id) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kSettingsKey, 0, nullptr, 0,
                        KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        return;
    }
    RegSetValueExW(key, L"DeviceId", 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(id.c_str()),
                   static_cast<DWORD>((id.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
}

std::wstring Settings::Language() const {
    return ReadString(HKEY_CURRENT_USER, kSettingsKey, L"Language");
}

bool Settings::RunAtStartup() const {
    // Compare against the current image path so a moved executable reports off
    // rather than silently keeping a stale entry.
    return ReadString(HKEY_CURRENT_USER, kRunKey, kRunValue) == QuotedExePath();
}

void Settings::SetRunAtStartup(bool enabled) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0,
                        KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        return;
    }
    if (enabled) {
        const std::wstring command = QuotedExePath();
        RegSetValueExW(key, kRunValue, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(command.c_str()),
                       static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, kRunValue);
    }
    RegCloseKey(key);
}

} // namespace tobiicam
