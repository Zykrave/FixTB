#pragma once

#include "ipc_protocol.hpp"
#include <string>

namespace fixtb {

enum class MaximizedMode : uint32_t {
    UseSame = 0,
    Normal  = 1,
    Clear   = 2,
    Acrylic = 3,
    Solid   = 4
};

struct AppSettings {
    TaskbarStyle normalStyle{ TaskbarMode::Clear, 0x1C, 0x1C, 0x1C, 0xCC };
    MaximizedMode maximizedMode = MaximizedMode::Normal;
    uint8_t maximizedColorR = 0x1C;
    uint8_t maximizedColorG = 0x1C;
    uint8_t maximizedColorB = 0x1C;
    uint8_t maximizedOpacity = 0xE6; // ~90%

    // Extra features (all off/default initially)
    bool volumeControlEnabled = false;
    bool dockAnimationEnabled = false;
    uint32_t dockHoverScalePct = 125;

    bool startWithWindows = false;
    bool autoUpdateEnabled = true; // On by default
    bool enableLogging = false;
    bool firstRunWelcomeShown = false;

    // Auto-updater rollback guard (never retry a version that failed to start)
    std::wstring failedUpdateVersion;

    // Crash-loop guard state (persisted across FixTB restarts)
    uint32_t crashCount = 0;
    uint64_t lastAttachEpochSec = 0;
    bool crashGuardTripped = false;
};

std::wstring GetSettingsDirectory();
std::wstring GetSettingsFilePath();

AppSettings LoadSettings();
bool SaveSettings(const AppSettings& settings);

bool SetStartWithWindows(bool enabled, std::wstring& errorMsg);
bool IsStartWithWindowsEnabled();
void EnsureStartupEntryHasFlag();

TaskbarStyle ResolveMaximizedStyle(const AppSettings& settings);
uint64_t CurrentEpochSeconds();

} // namespace fixtb
