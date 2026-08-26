// User-visible text.
//
// English is compiled in and is always the fallback, so the app is fully usable
// with no lang directory at all. Translations live in lang\<tag>.ini next to the
// executable and may be partial - any key a file omits keeps its English text.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#pragma once

#include <string>

namespace tobiicam {

enum class Text {
    TrayStreaming,       // carries the {format} placeholder
    TrayWaiting,
    TrayNoDevice,
    TrayDisabled,
    MenuEnableOutput,
    MenuSource,
    MenuSourceColour,
    MenuSourceInfrared,
    MenuDevice,
    MenuDeviceAuto,
    MenuRunAtStartup,
    MenuExit,
    Count
};

namespace strings {

// Picks a language and loads its file. `preferred` is a BCP-47 tag that
// overrides the system UI language; empty selects automatically. Call once at
// startup - Get is not synchronised against a concurrent Load.
void Load(const std::wstring& preferred);

const std::wstring& Get(Text id);

// Literal replacement of a named placeholder. Translator-edited files never
// reach a printf-style formatter, so a mistyped file cannot crash the app.
std::wstring Substitute(std::wstring text, const wchar_t* placeholder,
                        const std::wstring& value);

// The BCP-47 tag actually in use, for diagnostics.
const std::wstring& ActiveTag();

} // namespace strings
} // namespace tobiicam
