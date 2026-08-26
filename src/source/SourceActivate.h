// The object behind the registered CLSID.
//
// MFCreateVirtualCamera(MFVirtualCameraType_SoftwareCameraSource, ...) does not
// co-create the media source directly: it co-creates this CLSID asking for
// IMFActivate, and the frame server later calls ActivateObject to obtain the
// source. Handing out a bare IMFMediaSource makes Start() fail E_NOINTERFACE.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#pragma once

#include "MediaSource.h"

#include <winrt/base.h>
#include <mfidl.h>
#include <mfobjects.h>

#include <mutex>

namespace tobiicam {

// IMFAttributes is 30 methods of pure delegation to a standard attribute store.
#define TOBIICAM_FORWARD_ATTRIBUTE(signature, call)                       \
    IFACEMETHODIMP signature noexcept override { return m_attributes->call; }

struct SourceActivate : winrt::implements<SourceActivate, IMFActivate, IMFAttributes> {
    SourceActivate();

    // IMFActivate
    IFACEMETHODIMP ActivateObject(REFIID riid, void** object) noexcept override;
    IFACEMETHODIMP DetachObject() noexcept override;
    IFACEMETHODIMP ShutdownObject() noexcept override;

    // IMFAttributes
    TOBIICAM_FORWARD_ATTRIBUTE(GetItem(REFGUID key, PROPVARIANT* value), GetItem(key, value))
    TOBIICAM_FORWARD_ATTRIBUTE(GetItemType(REFGUID key, MF_ATTRIBUTE_TYPE* type), GetItemType(key, type))
    TOBIICAM_FORWARD_ATTRIBUTE(CompareItem(REFGUID key, REFPROPVARIANT value, BOOL* result), CompareItem(key, value, result))
    TOBIICAM_FORWARD_ATTRIBUTE(Compare(IMFAttributes* other, MF_ATTRIBUTES_MATCH_TYPE type, BOOL* result), Compare(other, type, result))
    TOBIICAM_FORWARD_ATTRIBUTE(GetUINT32(REFGUID key, UINT32* value), GetUINT32(key, value))
    TOBIICAM_FORWARD_ATTRIBUTE(GetUINT64(REFGUID key, UINT64* value), GetUINT64(key, value))
    TOBIICAM_FORWARD_ATTRIBUTE(GetDouble(REFGUID key, double* value), GetDouble(key, value))
    TOBIICAM_FORWARD_ATTRIBUTE(GetGUID(REFGUID key, GUID* value), GetGUID(key, value))
    TOBIICAM_FORWARD_ATTRIBUTE(GetStringLength(REFGUID key, UINT32* length), GetStringLength(key, length))
    TOBIICAM_FORWARD_ATTRIBUTE(GetString(REFGUID key, LPWSTR value, UINT32 size, UINT32* length), GetString(key, value, size, length))
    TOBIICAM_FORWARD_ATTRIBUTE(GetAllocatedString(REFGUID key, LPWSTR* value, UINT32* length), GetAllocatedString(key, value, length))
    TOBIICAM_FORWARD_ATTRIBUTE(GetBlobSize(REFGUID key, UINT32* size), GetBlobSize(key, size))
    TOBIICAM_FORWARD_ATTRIBUTE(GetBlob(REFGUID key, UINT8* buffer, UINT32 size, UINT32* written), GetBlob(key, buffer, size, written))
    TOBIICAM_FORWARD_ATTRIBUTE(GetAllocatedBlob(REFGUID key, UINT8** buffer, UINT32* size), GetAllocatedBlob(key, buffer, size))
    TOBIICAM_FORWARD_ATTRIBUTE(GetUnknown(REFGUID key, REFIID riid, LPVOID* value), GetUnknown(key, riid, value))
    TOBIICAM_FORWARD_ATTRIBUTE(SetItem(REFGUID key, REFPROPVARIANT value), SetItem(key, value))
    TOBIICAM_FORWARD_ATTRIBUTE(DeleteItem(REFGUID key), DeleteItem(key))
    TOBIICAM_FORWARD_ATTRIBUTE(DeleteAllItems(), DeleteAllItems())
    TOBIICAM_FORWARD_ATTRIBUTE(SetUINT32(REFGUID key, UINT32 value), SetUINT32(key, value))
    TOBIICAM_FORWARD_ATTRIBUTE(SetUINT64(REFGUID key, UINT64 value), SetUINT64(key, value))
    TOBIICAM_FORWARD_ATTRIBUTE(SetDouble(REFGUID key, double value), SetDouble(key, value))
    TOBIICAM_FORWARD_ATTRIBUTE(SetGUID(REFGUID key, REFGUID value), SetGUID(key, value))
    TOBIICAM_FORWARD_ATTRIBUTE(SetString(REFGUID key, LPCWSTR value), SetString(key, value))
    TOBIICAM_FORWARD_ATTRIBUTE(SetBlob(REFGUID key, const UINT8* buffer, UINT32 size), SetBlob(key, buffer, size))
    TOBIICAM_FORWARD_ATTRIBUTE(SetUnknown(REFGUID key, IUnknown* value), SetUnknown(key, value))
    TOBIICAM_FORWARD_ATTRIBUTE(LockStore(), LockStore())
    TOBIICAM_FORWARD_ATTRIBUTE(UnlockStore(), UnlockStore())
    TOBIICAM_FORWARD_ATTRIBUTE(GetCount(UINT32* count), GetCount(count))
    TOBIICAM_FORWARD_ATTRIBUTE(GetItemByIndex(UINT32 index, GUID* key, PROPVARIANT* value), GetItemByIndex(index, key, value))
    TOBIICAM_FORWARD_ATTRIBUTE(CopyAllItems(IMFAttributes* destination), CopyAllItems(destination))

private:
    std::mutex                      m_lock;
    winrt::com_ptr<IMFAttributes>   m_attributes;
    winrt::com_ptr<IMFMediaSource>  m_source;
    winrt::com_ptr<MediaSource>     m_impl;
};

#undef TOBIICAM_FORWARD_ATTRIBUTE

} // namespace tobiicam
