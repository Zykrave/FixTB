#pragma once

#include <windows.h>
#include <cstdint>

namespace fixtb {

// {9D7E3F8A-4B21-4C5E-8A1F-72B9E4D3C0F1}
inline constexpr CLSID kTapClsid = {
    0x9d7e3f8a, 0x4b21, 0x4c5e,
    { 0x8a, 0x1f, 0x72, 0xb9, 0xe4, 0xd3, 0xc0, 0xf1 }
};

inline constexpr wchar_t kSharedMemoryName[] = L"Local\\FixTB_SharedState_v1";
inline constexpr wchar_t kConfigEventPrefix[]  = L"Local\\FixTB_ConfigChanged_";
inline constexpr wchar_t kRestoreDonePrefix[]  = L"Local\\FixTB_RestoreDone_";
inline constexpr wchar_t kSingleInstanceMutex[] = L"Local\\FixTB_SingleInstance_v1";
inline constexpr wchar_t kShowSettingsMsgName[] = L"FixTB_ShowSettings_v1";
inline constexpr wchar_t kRequestExitMsgName[]  = L"FixTB_RequestExit_v1";
inline constexpr wchar_t kHiddenWindowClass[]   = L"FixTB_HiddenHostWindow";

inline constexpr uint32_t kSharedMagic   = 0x46544231u; // "FTB1"
inline constexpr uint32_t kSharedVersion = 3u;
inline constexpr uint32_t kMaxMonitors   = 16u;

inline constexpr uint32_t kMinWin11Build = 22000u;

// Crash-loop guard policy:
// If explorer.exe restarts (TaskbarCreated) within kCrashWindowSeconds of attach,
// increment CrashCount (persisted in settings.ini). At kMaxConsecutiveCrashes,
// CrashGuardTripped is set to 1 and automatic injection stops until reset.
inline constexpr uint64_t kCrashWindowSeconds   = 30u;
inline constexpr uint32_t kMaxConsecutiveCrashes = 3u;

enum class TaskbarMode : uint32_t {
    Normal  = 0,
    Clear   = 1,
    Acrylic = 2,
    Solid   = 3
};

struct TaskbarStyle {
    TaskbarMode mode = TaskbarMode::Normal;
    uint8_t r = 0x1C;
    uint8_t g = 0x1C;
    uint8_t b = 0x1C;
    uint8_t a = 0xCC; // Opacity / transparency tint (0-255)
    uint8_t noColor = 0; // Non-zero = neutral frosted glass (no color tint) in Acrylic mode
    uint8_t blur = 38;   // Blur intensity (0-100%; 0 = pure clear glass, 100 = max radius 16)
};

struct MonitorEntry {
    uint64_t taskbarHwnd = 0;
    uint64_t monitorHandle = 0;
    uint32_t isPrimary = 0;
    uint32_t isMaximized = 0;
    float widthDip = 0.0f;
    float heightDip = 0.0f;
    TaskbarStyle style{};
};

struct SharedState {
    uint32_t magic = kSharedMagic;
    uint32_t version = kSharedVersion;
    volatile LONG sequence = 0;
    uint32_t hostPid = 0;
    volatile LONG enableLogging = 0;
    volatile LONG shutdownRequested = 0;
    uint32_t monitorCount = 0;
    TaskbarStyle defaultStyle{};
    MonitorEntry monitors[kMaxMonitors]{};

    // Taskbar Dock Animation (hover zoom via native XAML Storyboard)
    uint32_t dockAnimationEnabled = 0;
    uint32_t dockHoverScalePct = 125;
};

inline bool operator==(const TaskbarStyle& lhs, const TaskbarStyle& rhs) {
    return lhs.mode == rhs.mode &&
           lhs.r == rhs.r &&
           lhs.g == rhs.g &&
           lhs.b == rhs.b &&
           lhs.a == rhs.a &&
           lhs.noColor == rhs.noColor &&
           lhs.blur == rhs.blur;
}

inline bool operator!=(const TaskbarStyle& lhs, const TaskbarStyle& rhs) {
    return !(lhs == rhs);
}

inline const wchar_t* ModeToString(TaskbarMode mode) {
    switch (mode) {
    case TaskbarMode::Normal:  return L"Normal";
    case TaskbarMode::Clear:   return L"Clear";
    case TaskbarMode::Acrylic: return L"Acrylic";
    case TaskbarMode::Solid:   return L"Solid";
    default:                   return L"Unknown";
    }
}

} // namespace fixtb
