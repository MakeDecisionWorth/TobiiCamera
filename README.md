# TobiiCamera

Exposes the camera inside the **Tobii Eye Tracker 5** as an ordinary webcam, so
any app that can open a camera can see it.

Tray only — no window, no preview, no console, no log files.

*MakeDecisionWorth and Claude Opus 5*

---

## Why this is needed

The Eye Tracker 5 presents two USB interfaces:

| Interface | Device | Notes |
|---|---|---|
| `MI_00` | `EyeChip` | Tobii's proprietary gaze protocol. No imagery. |
| `MI_01` | `Tobii Hello Sensor` | A plain UVC camera driven by Microsoft's `usbvideo.sys`. |

`MI_01` registers its device interface **only** under `KSCATEGORY_SENSOR_CAMERA`,
never under `KSCATEGORY_VIDEO_CAMERA` or `KSCATEGORY_CAPTURE`. Windows keeps
sensor cameras out of the normal camera list on purpose, so DirectShow, OpenCV,
OBS and `DeviceInformation.FindAllAsync(VideoCapture)` cannot see it — even
though the frames themselves are perfectly ordinary.

TobiiCamera reads the sensor through the API that *can* reach it (WinRT frame
source groups) and republishes the frames as a virtual camera that everything
else can open.

## How it works

```
Tobii Hello camera, colour pin (YUY2 640x480 @8fps)
        |  WinRT MediaFrameReader, SharedReadOnly
        v
TobiiCamera.exe  --- tray UI, converts BGRA -> NV12 (BT.601)
        |  Global\TobiiCamera.Frames.v1  (shared memory ring, seqlock)
        v
TobiiCameraSource.dll  --- MF media source, hosted by the Camera Frame Server
        |
        v
"Tobii Camera"  --- an ordinary video capture device
```

### Which pin

The device exposes two: a **colour** pin (YUY2 640×480 @8fps) and an
**infrared** one (L8 560×560 @16fps). TobiiCamera uses the colour pin.

Both readers can be started at once and both report success, but the two pins
share a single sensor — the infrared frames come back black while colour is
streaming. More importantly, the infrared image is only lit while the eye
tracker's own 850 nm illuminators fire, so on its own it is dark or fully black
most of the time. The colour pin is a normally exposed webcam picture whenever
the room is lit.

Three details drive the design:

- **The frame server creates the shared section, not the app.** It runs as
  LOCAL SERVICE in session 0, so the section must live in the `Global\`
  namespace, and creating there needs `SeCreateGlobalPrivilege` — which an
  interactive user does not hold. The DLL creates; the app opens.
- **The registered CLSID must hand out an `IMFActivate`.**
  `MFCreateVirtualCamera` co-creates the class asking for `IMFActivate` and
  calls `ActivateObject` later to get the source. Returning a bare
  `IMFMediaSource` makes `IMFVirtualCamera::Start` fail with `E_NOINTERFACE`.
- **The camera is only opened while something is watching.** Capture starts when
  a client actually streams from the virtual camera and stops when it goes away,
  so the device stays free for Windows Hello the rest of the time. The stream is
  also opened `SharedReadOnly` rather than taking exclusive control, so it does
  not lock the device out while streaming. (A Hello sign-in concurrent with an
  active stream has not been tested.)

The output format is fixed at **NV12 640×480 @8fps** — the colour pin's native
resolution and rate. Whatever a selected device delivers is scaled and
letterboxed into that, so the DLL never has to negotiate a format across the
process boundary before the frame server has activated it. The shared header
carries a protocol version, so a half-upgraded pair refuses to connect rather
than rendering garbage.

## Build

Needs Visual Studio 2022 with the C++ workload and the Windows 11 SDK
(10.0.22621 or newer — `MFCreateVirtualCamera` lives there).

```powershell
.\build.ps1
```

Outputs `build\TobiiCamera.exe` and `build\TobiiCameraSource.dll`.

## Install

```powershell
.\install\install.ps1
```

Copies the executable, the media source and the `lang` directory to
`%ProgramFiles%\TobiiCamera` and registers the source. **This prompts for
elevation once** and needs it for two reasons: the
frame server resolves the source through `HKLM\SOFTWARE\Classes\CLSID`, and it
must be able to read the DLL as LOCAL SERVICE — which it cannot do from a user
profile directory.

Nothing else needs elevation. All settings live in `HKCU\Software\TobiiCamera`.

To remove everything, including the registry settings and the startup entry:

```powershell
.\install\uninstall.ps1
```

## Using it

The tray icon's menu:

- **Enable output** — publishes or removes the virtual camera. When off, "Tobii
  Camera" disappears from every app's device list rather than showing black.
- **Video source** — colour or infrared. Both are published at the same output
  format, so switching takes effect even while an app is streaming; it never has
  to reopen the camera.
- **Device** — which camera to read. **Automatic** picks a Tobii device and is
  the default; the submenu lists each one if you have more than one.
- **Start with Windows** — a `HKCU\...\Run` entry pointing at the current
  executable. Reported as off if the executable has since moved.

The icon is grey while idle and blue while an app is actually streaming, and the
tooltip reports the live output format.

## Languages

The tray follows the Windows display language. English is compiled into the
executable and is always the fallback, so nothing breaks if the `lang` directory
is missing or damaged.

Everything else lives in `lang\<BCP-47 tag>.ini` beside the executable, shipped
for `zh-TW`, `zh-CN`, `ja` and `ko`. To add one, copy `lang\en.ini` to, say,
`de.ini` and translate the value on the right of each `=`. No rebuild is needed.

- **A translation may be partial.** Any key a file leaves out keeps its English
  text, so there is no need to finish a file before using it.
- **Values are never used as format strings.** `{format}` is replaced literally,
  so a mistyped file cannot crash the app — it can only look wrong.
- Selection tries the full tag, then a known alias (`zh-HK` → `zh-TW`,
  `zh-SG` → `zh-CN`), then the bare language, then English.
- To force a language regardless of the system setting, set a `Language` string
  value under `HKCU\Software\TobiiCamera` to a tag such as `ja`. Empty or absent
  means automatic. There is deliberately no menu for this.

## Notes and limits

- Windows 11 only. `MFCreateVirtualCamera` does not exist before it; on Windows
  10 the same job needs a DirectShow filter built for both x86 and x64.
- 8fps is the colour pin's own rate, not a limit of the pipeline. The camera
  sits below the display, so the framing looks up at you.
- The virtual camera is registered with `MFVirtualCameraLifetime_Session`, so it
  exists only while `TobiiCamera.exe` runs and cannot be left behind by a crash.
- Upgrading requires the Camera Frame Server to recycle, because COM caches an
  in-process server for the lifetime of the host process. `install.ps1` restarts
  the service for you; without that, the old build keeps being served.
