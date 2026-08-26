// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#include "Strings.h"

#include <windows.h>

#include <string>
#include <vector>

namespace tobiicam {
namespace strings {
namespace {

struct Entry {
    const wchar_t* key;
    const wchar_t* english;
};

// Order must match the Text enum; the key is what a language file uses.
constexpr Entry kEntries[] = {
    { L"TrayStreaming",      L"TobiiCamera — streaming {format}" },
    { L"TrayWaiting",        L"TobiiCamera — idle, waiting for an app" },
    { L"TrayNoDevice",       L"TobiiCamera — no Tobii device available" },
    { L"TrayDisabled",       L"TobiiCamera — output disabled" },
    { L"MenuEnableOutput",   L"Enable output" },
    { L"MenuSource",         L"Video source" },
    { L"MenuSourceColour",   L"Colour" },
    { L"MenuSourceInfrared", L"Infrared" },
    { L"MenuDevice",         L"Device" },
    { L"MenuDeviceAuto",     L"Automatic" },
    { L"MenuRunAtStartup",   L"Start with Windows" },
    { L"MenuExit",           L"Exit" },
};

static_assert(ARRAYSIZE(kEntries) == static_cast<size_t>(Text::Count),
              "kEntries and Text must stay in step");

std::wstring g_text[static_cast<size_t>(Text::Count)];
std::wstring g_activeTag = L"en";
bool         g_loaded = false;

std::wstring LangDirectory() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    std::wstring directory(path);
    const size_t slash = directory.find_last_of(L'\\');
    directory.resize(slash == std::wstring::npos ? 0 : slash);
    return directory + L"\\lang\\";
}

void Trim(std::wstring& value) {
    const wchar_t* blank = L" \t\r\n";
    const size_t first = value.find_first_not_of(blank);
    if (first == std::wstring::npos) { value.clear(); return; }
    const size_t last = value.find_last_not_of(blank);
    value = value.substr(first, last - first + 1);
}

// Reads a UTF-8 file, with or without a BOM.
bool ReadTextFile(const std::wstring& path, std::wstring& out) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > (1 << 20)) {
        CloseHandle(file);
        return false;
    }

    std::vector<char> bytes(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    const bool ok = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr);
    CloseHandle(file);
    if (!ok) return false;
    bytes.resize(read);

    size_t offset = 0;
    if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB &&
        static_cast<unsigned char>(bytes[2]) == 0xBF) {
        offset = 3;
    }

    const int needed = MultiByteToWideChar(CP_UTF8, 0, bytes.data() + offset,
                                           static_cast<int>(bytes.size() - offset), nullptr, 0);
    if (needed <= 0) return false;
    out.resize(needed);
    MultiByteToWideChar(CP_UTF8, 0, bytes.data() + offset,
                        static_cast<int>(bytes.size() - offset), out.data(), needed);
    return true;
}

bool ApplyFile(const std::wstring& path) {
    std::wstring content;
    if (!ReadTextFile(path, content)) return false;

    size_t position = 0;
    while (position <= content.size()) {
        size_t end = content.find(L'\n', position);
        if (end == std::wstring::npos) end = content.size();
        std::wstring line = content.substr(position, end - position);
        position = end + 1;

        Trim(line);
        if (line.empty() || line[0] == L';' || line[0] == L'#' || line[0] == L'[') continue;

        const size_t equals = line.find(L'=');
        if (equals == std::wstring::npos) continue;

        std::wstring key = line.substr(0, equals);
        std::wstring value = line.substr(equals + 1);
        Trim(key);
        Trim(value);
        if (key.empty() || value.empty()) continue;

        for (size_t i = 0; i < ARRAYSIZE(kEntries); ++i) {
            if (key == kEntries[i].key) { g_text[i] = value; break; }
        }
    }
    return true;
}

std::wstring SystemTag() {
    wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(name, ARRAYSIZE(name)) > 0) return name;
    return L"en";
}

// Windows reports zh-HK, zh-Hant and friends, none of which name a shipped
// file. Steering them at the right Chinese variant beats dropping to English.
const wchar_t* Alias(const std::wstring& tag) {
    if (tag == L"zh-HK" || tag == L"zh-MO" || tag == L"zh-Hant" ||
        tag == L"zh-Hant-HK" || tag == L"zh-Hant-TW") return L"zh-TW";
    if (tag == L"zh-SG" || tag == L"zh-Hans" || tag == L"zh-Hans-CN") return L"zh-CN";
    return nullptr;
}

} // namespace

void Load(const std::wstring& preferred) {
    for (size_t i = 0; i < ARRAYSIZE(kEntries); ++i) g_text[i] = kEntries[i].english;
    g_activeTag = L"en";
    g_loaded = true;

    std::wstring tag = preferred;
    Trim(tag);
    if (tag.empty()) tag = SystemTag();
    if (_wcsicmp(tag.c_str(), L"en") == 0) return;

    const std::wstring directory = LangDirectory();

    // Exact tag, then a known alias, then the bare language. English stays in
    // place for anything none of those find.
    std::vector<std::wstring> candidates{ tag };
    if (const wchar_t* alias = Alias(tag)) candidates.push_back(alias);
    const size_t dash = tag.find(L'-');
    if (dash != std::wstring::npos) candidates.push_back(tag.substr(0, dash));

    for (const auto& candidate : candidates) {
        if (ApplyFile(directory + candidate + L".ini")) {
            g_activeTag = candidate;
            return;
        }
    }
}

const std::wstring& Get(Text id) {
    const size_t index = static_cast<size_t>(id);
    if (!g_loaded) Load(L"");
    return g_text[index];
}

std::wstring Substitute(std::wstring text, const wchar_t* placeholder,
                        const std::wstring& value) {
    const size_t length = wcslen(placeholder);
    for (size_t at = text.find(placeholder); at != std::wstring::npos;
         at = text.find(placeholder, at + value.size())) {
        text.replace(at, length, value);
    }
    return text;
}

const std::wstring& ActiveTag() { return g_activeTag; }

} // namespace strings
} // namespace tobiicam
