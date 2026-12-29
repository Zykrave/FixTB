#include "settings.hpp"

#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <cstdio>
#include <cwchar>

namespace fixtb {
namespace {

constexpr wchar_t kSectionApp[]   = L"FixTB";
constexpr wchar_t kSectionGuard[] = L"CrashGuard";
constexpr wchar_t kRunKeyPath[]   = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"FixTB";

UINT ReadInt(const wchar_t* path, const wchar_t* section, const wchar_t* key, INT defaultValue) {
    return GetPrivateProfileIntW(section, key, defaultValue, path);
}

uint64_t ReadU64(const wchar_t* path, const wchar_t* section, const wchar_t* key, uint64_t defaultValue) {
    wchar_t buf[64]{};
    wchar_t def[64]{};
    _snwprintf_s(def, _countof(def), _TRUNCATE, L"%llu", static_cast<unsigned long long>(defaultValue));
    GetPrivateProfileStringW(section, key, def, buf, _countof(buf), path);
    return _wcstoui64(buf, nullptr, 10);
}

bool WriteStr(const wchar_t* path, const wchar_t* section, const wchar_t* key, const wchar_t* value) {
    return WritePrivateProfileStringW(section, key, value, path) != FALSE;
}

bool WriteU32(const wchar_t* path, const wchar_t* section, const wchar_t* key, uint32_t value) {
    wchar_t buf[32]{};
    _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%u", value);
    return WriteStr(path, section, key, buf);
}

bool WriteU64(const wchar_t* path, const wchar_t* section, const wchar_t* key, uint64_t value) {
    wchar_t buf[64]{};
    _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%llu", static_cast<unsigned long long>(value));
    return WriteStr(path, section, key, buf);
}

std::wstring GetExePath() {
    wchar_t buf[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, buf, _countof(buf));
    return std::wstring(buf, len);
}

} // namespace

std::wstring GetSettingsDirectory() {
    wchar_t* localAppData = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
        dir = localAppData;
        dir += L"\\FixTB";
        CoTaskMemFree(localAppData);
        CreateDirectoryW(dir.c_str(), nullptr);
    }
    return dir;
}

std::wstring GetSettingsFilePath() {
    const std::wstring dir = GetSettingsDirectory();
    if (dir.empty()) {
        return L"settings.ini";
    }
    return dir + L"\\settings.ini";
}

AppSettings LoadSettings() {
    AppSettings s;
    const std::wstring path = GetSettingsFilePath();

    const UINT mode = ReadInt(path.c_str(), kSectionApp, L"Mode", static_cast<INT>(s.normalStyle.mode));
    if (mode <= static_cast<UINT>(TaskbarMode::Solid)) {
        s.normalStyle.mode = static_cast<TaskbarMode>(mode);
    }

    s.normalStyle.r = static_cast<uint8_t>(std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"ColorR", s.normalStyle.r), 0, 255));
    s.normalStyle.g = static_cast<uint8_t>(std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"ColorG", s.normalStyle.g), 0, 255));
    s.normalStyle.b = static_cast<uint8_t>(std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"ColorB", s.normalStyle.b), 0, 255));
    s.normalStyle.a = static_cast<uint8_t>(std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"Opacity", s.normalStyle.a), 0, 255));
    s.normalStyle.noColor = ReadInt(path.c_str(), kSectionApp, L"NoColor", 0) != 0 ? 1 : 0;
    s.normalStyle.blur = static_cast<uint8_t>(std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"Blur", s.normalStyle.blur), 0, 100));

    const UINT maxMode = ReadInt(path.c_str(), kSectionApp, L"MaximizedMode", static_cast<INT>(s.maximizedMode));
    if (maxMode <= static_cast<UINT>(MaximizedMode::Solid)) {
        s.maximizedMode = static_cast<MaximizedMode>(maxMode);
    }
    s.maximizedColorR = static_cast<uint8_t>(std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"MaximizedColorR", s.normalStyle.r), 0, 255));
    s.maximizedColorG = static_cast<uint8_t>(std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"MaximizedColorG", s.normalStyle.g), 0, 255));
    s.maximizedColorB = static_cast<uint8_t>(std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"MaximizedColorB", s.normalStyle.b), 0, 255));
    s.maximizedOpacity = static_cast<uint8_t>(std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"MaximizedOpacity", s.maximizedOpacity), 0, 255));
    s.maximizedNoColor = ReadInt(path.c_str(), kSectionApp, L"MaximizedNoColor", 0) != 0;
    s.maximizedBlur = static_cast<uint8_t>(std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"MaximizedBlur", s.maximizedBlur), 0, 100));

    s.volumeControlEnabled = ReadInt(path.c_str(), kSectionApp, L"VolumeControlEnabled", 0) != 0;

    s.dockAnimationEnabled = ReadInt(path.c_str(), kSectionApp, L"DockAnimationEnabled", 0) != 0;
    s.dockHoverScalePct = std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"DockHoverScalePct", s.dockHoverScalePct), 105, 160);
    s.shakeToFindCursor = ReadInt(path.c_str(), kSectionApp, L"ShakeToFindCursor", 0) != 0;
    s.shakeBallSizePx = std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"ShakeBallSizePx", s.shakeBallSizePx), 48, 200);
    s.shakeBallColor = static_cast<uint32_t>(ReadInt(path.c_str(), kSectionApp, L"ShakeBallColor", static_cast<INT>(s.shakeBallColor))) & 0x00FFFFFFu;
    s.shakeTriggerMs = std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"ShakeTriggerMs", s.shakeTriggerMs), 150, 1000);
    s.shakeHoldMs = std::clamp<UINT>(ReadInt(path.c_str(), kSectionApp, L"ShakeHoldMs", s.shakeHoldMs), 200, 3000);

    s.enableLogging = ReadInt(path.c_str(), kSectionApp, L"EnableLogging", 0) != 0;
    s.checkForUpdates = ReadInt(path.c_str(), kSectionApp, L"CheckForUpdates", 1) != 0;
    s.lastUpdateCheckUnix = ReadU64(path.c_str(), kSectionApp, L"LastUpdateCheckUnix", 0);
    s.firstRunWelcomeShown = ReadInt(path.c_str(), kSectionApp, L"FirstRunWelcomeShown", 0) != 0;
    EnsureStartupEntryHasFlag();
    s.startWithWindows = IsStartWithWindowsEnabled();

    s.crashCount = ReadInt(path.c_str(), kSectionGuard, L"CrashCount", 0);
    s.lastAttachEpochSec = ReadU64(path.c_str(), kSectionGuard, L"LastAttachEpochSec", 0);
    s.crashGuardTripped = ReadInt(path.c_str(), kSectionGuard, L"CrashGuardTripped", 0) != 0;

    return s;
}

bool SaveSettings(const AppSettings& s) {
    const std::wstring path = GetSettingsFilePath();
    bool ok = true;
    ok &= WriteU32(path.c_str(), kSectionApp, L"Mode", static_cast<uint32_t>(s.normalStyle.mode));
    ok &= WriteU32(path.c_str(), kSectionApp, L"ColorR", s.normalStyle.r);
    ok &= WriteU32(path.c_str(), kSectionApp, L"ColorG", s.normalStyle.g);
    ok &= WriteU32(path.c_str(), kSectionApp, L"ColorB", s.normalStyle.b);
    ok &= WriteU32(path.c_str(), kSectionApp, L"Opacity", s.normalStyle.a);
    ok &= WriteU32(path.c_str(), kSectionApp, L"NoColor", s.normalStyle.noColor ? 1u : 0u);
    ok &= WriteU32(path.c_str(), kSectionApp, L"Blur", s.normalStyle.blur);
    ok &= WriteU32(path.c_str(), kSectionApp, L"MaximizedMode", static_cast<uint32_t>(s.maximizedMode));
    ok &= WriteU32(path.c_str(), kSectionApp, L"MaximizedColorR", s.maximizedColorR);
    ok &= WriteU32(path.c_str(), kSectionApp, L"MaximizedColorG", s.maximizedColorG);
    ok &= WriteU32(path.c_str(), kSectionApp, L"MaximizedColorB", s.maximizedColorB);
    ok &= WriteU32(path.c_str(), kSectionApp, L"MaximizedOpacity", s.maximizedOpacity);
    ok &= WriteU32(path.c_str(), kSectionApp, L"MaximizedNoColor", s.maximizedNoColor ? 1u : 0u);
    ok &= WriteU32(path.c_str(), kSectionApp, L"MaximizedBlur", s.maximizedBlur);
    ok &= WriteU32(path.c_str(), kSectionApp, L"VolumeControlEnabled", s.volumeControlEnabled ? 1u : 0u);
    ok &= WriteU32(path.c_str(), kSectionApp, L"DockAnimationEnabled", s.dockAnimationEnabled ? 1u : 0u);
    ok &= WriteU32(path.c_str(), kSectionApp, L"DockHoverScalePct", s.dockHoverScalePct);
    ok &= WriteU32(path.c_str(), kSectionApp, L"ShakeToFindCursor", s.shakeToFindCursor ? 1u : 0u);
    ok &= WriteU32(path.c_str(), kSectionApp, L"ShakeBallSizePx", s.shakeBallSizePx);
    ok &= WriteU32(path.c_str(), kSectionApp, L"ShakeBallColor", s.shakeBallColor & 0x00FFFFFFu);
    ok &= WriteU32(path.c_str(), kSectionApp, L"ShakeTriggerMs", s.shakeTriggerMs);
    ok &= WriteU32(path.c_str(), kSectionApp, L"ShakeHoldMs", s.shakeHoldMs);
    ok &= WriteU32(path.c_str(), kSectionApp, L"EnableLogging", s.enableLogging ? 1u : 0u);
    ok &= WriteU32(path.c_str(), kSectionApp, L"CheckForUpdates", s.checkForUpdates ? 1u : 0u);
    ok &= WriteU64(path.c_str(), kSectionApp, L"LastUpdateCheckUnix", s.lastUpdateCheckUnix);
    ok &= WriteU32(path.c_str(), kSectionApp, L"FirstRunWelcomeShown", s.firstRunWelcomeShown ? 1u : 0u);

    ok &= WriteU32(path.c_str(), kSectionGuard, L"CrashCount", s.crashCount);
    ok &= WriteU64(path.c_str(), kSectionGuard, L"LastAttachEpochSec", s.lastAttachEpochSec);
    ok &= WriteU32(path.c_str(), kSectionGuard, L"CrashGuardTripped", s.crashGuardTripped ? 1u : 0u);
    return ok;
}

bool SetStartWithWindows(bool enabled, std::wstring& errorMsg) {
    HKEY hKey = nullptr;
    const LONG openRes = RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_SET_VALUE | KEY_QUERY_VALUE, &hKey);
    if (openRes != ERROR_SUCCESS) {
        errorMsg = L"Failed to open HKCU Run registry key.";
        return false;
    }

    bool ok = false;
    if (enabled) {
        const std::wstring exePath = L"\"" + GetExePath() + L"\" --startup";
        const DWORD bytes = static_cast<DWORD>((exePath.size() + 1) * sizeof(wchar_t));
        const LONG setRes = RegSetValueExW(hKey, kRunValueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(exePath.c_str()), bytes);
        ok = (setRes == ERROR_SUCCESS);
        if (!ok) {
            errorMsg = L"Failed to write startup registry value.";
        }
    } else {
        const LONG delRes = RegDeleteValueW(hKey, kRunValueName);
        ok = (delRes == ERROR_SUCCESS || delRes == ERROR_FILE_NOT_FOUND);
        if (!ok) {
            errorMsg = L"Failed to remove startup registry value.";
        }
    }

    RegCloseKey(hKey);
    return ok;
}

void EnsureStartupEntryHasFlag() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
        return;
    }

    wchar_t buf[MAX_PATH * 2]{};
    DWORD type = 0;
    DWORD bytes = sizeof(buf);
    const LONG res = RegQueryValueExW(hKey, kRunValueName, nullptr, &type, reinterpret_cast<BYTE*>(buf), &bytes);
    if (res == ERROR_SUCCESS && type == REG_SZ && bytes > 0) {
        std::wstring value(buf);
        if (value.find(L"--startup") == std::wstring::npos) {
            const std::wstring updated = L"\"" + GetExePath() + L"\" --startup";
            const DWORD outBytes = static_cast<DWORD>((updated.size() + 1) * sizeof(wchar_t));
            RegSetValueExW(hKey, kRunValueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(updated.c_str()), outBytes);
        }
    }
    RegCloseKey(hKey);
}

bool IsStartWithWindowsEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    const LONG res = RegQueryValueExW(hKey, kRunValueName, nullptr, &type, nullptr, &size);
    RegCloseKey(hKey);
    return (res == ERROR_SUCCESS && type == REG_SZ && size > 0);
}

TaskbarStyle ResolveMaximizedStyle(const AppSettings& s) {
    switch (s.maximizedMode) {
    case MaximizedMode::UseSame:
        return s.normalStyle;
    case MaximizedMode::Normal:
        return TaskbarStyle{ TaskbarMode::Normal, s.normalStyle.r, s.normalStyle.g, s.normalStyle.b, 0xFF, 0, 0 };
    case MaximizedMode::Clear:
        return TaskbarStyle{ TaskbarMode::Clear, s.normalStyle.r, s.normalStyle.g, s.normalStyle.b, 0x00, 0, 0 };
    case MaximizedMode::Acrylic:
        return TaskbarStyle{ TaskbarMode::Acrylic, s.maximizedColorR, s.maximizedColorG, s.maximizedColorB, s.maximizedOpacity, s.maximizedNoColor ? static_cast<uint8_t>(1) : static_cast<uint8_t>(0), s.maximizedBlur };
    case MaximizedMode::Solid:
        return TaskbarStyle{ TaskbarMode::Solid, s.maximizedColorR, s.maximizedColorG, s.maximizedColorB, s.maximizedOpacity, 0, 0 };
    default:
        return s.normalStyle;
    }
}

uint64_t CurrentEpochSeconds() {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER uli{};
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    // Windows epoch (1601) -> Unix epoch (1970)
    constexpr uint64_t kEpochDiff100ns = 116444736000000000ULL;
    if (uli.QuadPart < kEpochDiff100ns) {
        return 0;
    }
    return (uli.QuadPart - kEpochDiff100ns) / 10000000ULL;
}

} // namespace fixtb
