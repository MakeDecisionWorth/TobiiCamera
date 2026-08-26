// COM entry points for TobiiCameraSource.dll.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#include "SourceActivate.h"

#include <winrt/base.h>
#include <string>

using winrt::com_ptr;
using winrt::make_self;

namespace {

HMODULE g_module = nullptr;

struct ClassFactory : winrt::implements<ClassFactory, IClassFactory> {
    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** object) noexcept override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;

        // The frame server asks for IMFActivate here and calls ActivateObject
        // later to get the real media source.
        auto activate = make_self<tobiicam::SourceActivate>();
        return activate->QueryInterface(riid, object);
    }

    IFACEMETHODIMP LockServer(BOOL lock) noexcept override {
        if (lock) ++winrt::get_module_lock();
        else      --winrt::get_module_lock();
        return S_OK;
    }
};

std::wstring ModulePath() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(g_module, path, ARRAYSIZE(path));
    return path;
}

LSTATUS WriteValue(HKEY root, const std::wstring& subkey, const wchar_t* name,
                   const std::wstring& value) {
    HKEY key = nullptr;
    LSTATUS status = RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, 0,
                                     KEY_WRITE, nullptr, &key, nullptr);
    if (status != ERROR_SUCCESS) return status;
    status = RegSetValueExW(key, name, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(value.c_str()),
                            static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return status;
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}

_Use_decl_annotations_
STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void** object) {
    if (!object) return E_POINTER;
    *object = nullptr;
    if (clsid != tobiicam::kSourceClsid) return CLASS_E_CLASSNOTAVAILABLE;
    return make_self<ClassFactory>()->QueryInterface(riid, object);
}

STDAPI DllCanUnloadNow() {
    return winrt::get_module_lock() ? S_FALSE : S_OK;
}

STDAPI DllRegisterServer() {
    const std::wstring base = std::wstring(L"SOFTWARE\\Classes\\CLSID\\") + tobiicam::kSourceClsidString;
    LSTATUS status = WriteValue(HKEY_LOCAL_MACHINE, base, nullptr, L"TobiiCamera Source");
    if (status != ERROR_SUCCESS) return HRESULT_FROM_WIN32(status);

    const std::wstring inproc = base + L"\\InprocServer32";
    status = WriteValue(HKEY_LOCAL_MACHINE, inproc, nullptr, ModulePath());
    if (status != ERROR_SUCCESS) return HRESULT_FROM_WIN32(status);

    // "Both" lets the frame server activate the source on whichever apartment
    // it is using without a marshalling proxy.
    status = WriteValue(HKEY_LOCAL_MACHINE, inproc, L"ThreadingModel", L"Both");
    return HRESULT_FROM_WIN32(status);
}

STDAPI DllUnregisterServer() {
    const std::wstring base = std::wstring(L"SOFTWARE\\Classes\\CLSID\\") + tobiicam::kSourceClsidString;
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, (base + L"\\InprocServer32").c_str(), KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, base.c_str(), KEY_WOW64_64KEY, 0);
    return S_OK;
}
