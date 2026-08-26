// TobiiCamera - exposes the Tobii Eye Tracker 5 infrared sensor as an ordinary
// webcam. Tray only: no window, no console, no log files.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#include "Controller.h"
#include "Settings.h"
#include "Strings.h"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace tobiicam;

namespace {

constexpr wchar_t kWindowClass[]  = L"TobiiCameraTrayWindow";
constexpr wchar_t kInstanceMutex[] = L"Local\\TobiiCamera.SingleInstance";
constexpr UINT    WM_TRAY_ICON    = WM_APP + 1;
constexpr UINT    kIconId         = 1;
constexpr UINT    kStateTimer     = 1;

enum : UINT {
    ID_TOGGLE_OUTPUT  = 1,
    ID_AUTOSTART      = 2,
    ID_EXIT           = 3,
    ID_SOURCE_COLOUR  = 4,
    ID_SOURCE_INFRARED = 5,
    ID_DEVICE_AUTO    = 100,
    ID_DEVICE_FIRST   = 101,
};

Settings                   g_settings;
Controller                 g_controller;
std::vector<CaptureDevice> g_devices;
NOTIFYICONDATAW            g_icon{};
HICON                      g_activeIcon = nullptr;
HICON                      g_idleIcon = nullptr;
OutputState                g_shownState = OutputState::Disabled;
UINT                       g_taskbarCreated = 0;

// A lens: light ring, coloured pupil when frames are flowing. Drawn rather than
// shipped as a resource so the build stays a plain source tree.
HICON MakeIcon(bool active) {
    constexpr int size = 32;
    constexpr double centre = (size - 1) / 2.0;

    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = size;
    header.bV5Height = -size; // top-down
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask   = 0x00FF0000;
    header.bV5GreenMask = 0x0000FF00;
    header.bV5BlueMask  = 0x000000FF;
    header.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP colour = CreateDIBSection(screen, reinterpret_cast<BITMAPINFO*>(&header),
                                      DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!colour) return nullptr;

    const COLORREF ring  = active ? RGB(232, 236, 244) : RGB(128, 132, 140);
    const COLORREF pupil = active ? RGB( 56, 132, 255) : RGB( 88,  92, 100);

    auto* pixels = static_cast<uint32_t*>(bits);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const double dx = x - centre;
            const double dy = y - centre;
            const double r = std::sqrt(dx * dx + dy * dy);

            // 1px alpha ramp on each edge keeps the shape smooth when scaled.
            const double outer = 1.0 - std::clamp(r - 14.0, 0.0, 1.0);
            const double inner = 1.0 - std::clamp(r - 6.0, 0.0, 1.0);
            if (outer <= 0.0) { pixels[y * size + x] = 0; continue; }

            const COLORREF base = inner > 0.0 ? pupil : ring;
            const double mix = inner > 0.0 ? inner : 1.0;
            const double alpha = outer * (active ? 1.0 : 0.75);

            const auto premultiply = [&](int channel) {
                const double blended = channel * mix + GetRValue(ring) * 0.0;
                return static_cast<uint32_t>(blended * alpha) & 0xFF;
            };
            const uint32_t a = static_cast<uint32_t>(alpha * 255.0) & 0xFF;
            pixels[y * size + x] = (a << 24) | (premultiply(GetRValue(base)) << 16) |
                                   (premultiply(GetGValue(base)) << 8) |
                                    premultiply(GetBValue(base));
        }
    }

    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO info{ TRUE, 0, 0, mask, colour };
    HICON icon = CreateIconIndirect(&info);
    DeleteObject(mask);
    DeleteObject(colour);
    return icon;
}

std::wstring StateText(OutputState state) {
    switch (state) {
    case OutputState::Streaming: {
        // Built from the contract constants rather than written into the
        // translations, so the tooltip cannot drift out of date.
        wchar_t format[64]{};
        swprintf_s(format, L"%ux%u @%ufps", kFrameWidth, kFrameHeight,
                   kFrameRateNumerator / kFrameRateDenominator);
        return strings::Substitute(strings::Get(Text::TrayStreaming), L"{format}", format);
    }
    case OutputState::Waiting:   return strings::Get(Text::TrayWaiting);
    case OutputState::NoDevice:  return strings::Get(Text::TrayNoDevice);
    default:                     return strings::Get(Text::TrayDisabled);
    }
}

void RefreshIcon(HWND window, bool force) {
    const OutputState state = g_controller.State();
    if (!force && state == g_shownState) return;
    g_shownState = state;

    g_icon.hIcon = (state == OutputState::Streaming) ? g_activeIcon : g_idleIcon;
    wcsncpy_s(g_icon.szTip, StateText(state).c_str(), _TRUNCATE);
    g_icon.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    Shell_NotifyIconW(NIM_MODIFY, &g_icon);
    (void)window;
}

void AddIcon(HWND window) {
    g_icon = {};
    g_icon.cbSize = sizeof(g_icon);
    g_icon.hWnd = window;
    g_icon.uID = kIconId;
    g_icon.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    g_icon.uCallbackMessage = WM_TRAY_ICON;
    g_icon.hIcon = g_idleIcon;
    wcsncpy_s(g_icon.szTip, StateText(OutputState::Disabled).c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_ADD, &g_icon);
    RefreshIcon(window, true);
}

void ShowMenu(HWND window) {
    g_devices = Capture::Enumerate();
    const std::wstring current = g_settings.DeviceId();

    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | (g_settings.OutputEnabled() ? MF_CHECKED : 0),
                ID_TOGGLE_OUTPUT, strings::Get(Text::MenuEnableOutput).c_str());

    const bool infrared = g_settings.Source() == SourceMode::Infrared;
    HMENU sourceMenu = CreatePopupMenu();
    AppendMenuW(sourceMenu, MF_STRING | (infrared ? 0 : MF_CHECKED),
                ID_SOURCE_COLOUR, strings::Get(Text::MenuSourceColour).c_str());
    AppendMenuW(sourceMenu, MF_STRING | (infrared ? MF_CHECKED : 0),
                ID_SOURCE_INFRARED, strings::Get(Text::MenuSourceInfrared).c_str());
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sourceMenu),
                strings::Get(Text::MenuSource).c_str());

    HMENU deviceMenu = CreatePopupMenu();
    AppendMenuW(deviceMenu, MF_STRING | (current.empty() ? MF_CHECKED : 0),
                ID_DEVICE_AUTO, strings::Get(Text::MenuDeviceAuto).c_str());
    if (!g_devices.empty()) AppendMenuW(deviceMenu, MF_SEPARATOR, 0, nullptr);
    for (size_t i = 0; i < g_devices.size(); ++i) {
        const bool checked = current == g_devices[i].id;
        AppendMenuW(deviceMenu, MF_STRING | (checked ? MF_CHECKED : 0),
                    ID_DEVICE_FIRST + static_cast<UINT>(i), g_devices[i].name.c_str());
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(deviceMenu),
                strings::Get(Text::MenuDevice).c_str());

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (g_settings.RunAtStartup() ? MF_CHECKED : 0),
                ID_AUTOSTART, strings::Get(Text::MenuRunAtStartup).c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_EXIT, strings::Get(Text::MenuExit).c_str());

    POINT cursor{};
    GetCursorPos(&cursor);
    // Required so the menu closes when the user clicks elsewhere.
    SetForegroundWindow(window);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, cursor.x, cursor.y, 0, window, nullptr);
    PostMessageW(window, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

void OnCommand(HWND window, UINT id) {
    switch (id) {
    case ID_TOGGLE_OUTPUT: {
        const bool enabled = !g_settings.OutputEnabled();
        g_settings.SetOutputEnabled(enabled);
        g_controller.SetEnabled(enabled);
        RefreshIcon(window, true);
        return;
    }
    case ID_SOURCE_COLOUR:
        g_settings.SetSource(SourceMode::Colour);
        g_controller.SetSource(SourceMode::Colour);
        return;
    case ID_SOURCE_INFRARED:
        g_settings.SetSource(SourceMode::Infrared);
        g_controller.SetSource(SourceMode::Infrared);
        return;
    case ID_AUTOSTART:
        g_settings.SetRunAtStartup(!g_settings.RunAtStartup());
        return;
    case ID_EXIT:
        DestroyWindow(window);
        return;
    case ID_DEVICE_AUTO:
        g_settings.SetDeviceId(L"");
        g_controller.SetDeviceId(L"");
        return;
    default:
        break;
    }

    const size_t index = id - ID_DEVICE_FIRST;
    if (id >= ID_DEVICE_FIRST && index < g_devices.size()) {
        g_settings.SetDeviceId(g_devices[index].id);
        g_controller.SetDeviceId(g_devices[index].id);
    }
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == g_taskbarCreated && g_taskbarCreated != 0) {
        AddIcon(window); // explorer restarted
        return 0;
    }

    switch (message) {
    case WM_TRAY_ICON:
        if (LOWORD(lparam) == WM_RBUTTONUP || LOWORD(lparam) == WM_LBUTTONUP)
            ShowMenu(window);
        return 0;

    case WM_COMMAND:
        OnCommand(window, LOWORD(wparam));
        return 0;

    case WM_TIMER:
        if (wparam == kStateTimer) RefreshIcon(window, false);
        return 0;

    case WM_DESTROY:
        KillTimer(window, kStateTimer);
        Shell_NotifyIconW(NIM_DELETE, &g_icon);
        PostQuitMessage(0);
        return 0;

    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

} // namespace

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
    HANDLE single = CreateMutexW(nullptr, TRUE, kInstanceMutex);
    if (!single || GetLastError() == ERROR_ALREADY_EXISTS) return 0;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.lpszClassName = kWindowClass;
    RegisterClassExW(&wc);

    HWND window = CreateWindowExW(0, kWindowClass, kWindowClass, 0, 0, 0, 0, 0,
                                  HWND_MESSAGE, nullptr, instance, nullptr);
    if (!window) return 1;

    strings::Load(g_settings.Language());

    g_activeIcon = MakeIcon(true);
    g_idleIcon = MakeIcon(false);
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    g_controller.Start();
    g_controller.SetDeviceId(g_settings.DeviceId());
    g_controller.SetSource(g_settings.Source());
    g_controller.SetEnabled(g_settings.OutputEnabled());

    AddIcon(window);
    SetTimer(window, kStateTimer, 1000, nullptr);

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    g_controller.Shutdown();
    if (g_activeIcon) DestroyIcon(g_activeIcon);
    if (g_idleIcon) DestroyIcon(g_idleIcon);
    ReleaseMutex(single);
    CloseHandle(single);
    return 0;
}
