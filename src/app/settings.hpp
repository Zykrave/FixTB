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
    TaskbarStyle normalStyle{ TaskbarMode::Clear, 0x1C, 0x1C, 0x1C, 0xCC, 0, 38 };
    MaximizedMode maximizedMode = MaximizedMode::Normal;
    uint8_t maximizedColorR = 0x1C;
    uint8_t maximizedColorG = 0x1C;
    uint8_t maximizedColorB = 0x1C;
    uint8_t maximizedOpacity = 0xE6; // ~90%
    bool maximizedNoColor = false;
    uint8_t maximizedBlur = 38; // 0-100%

    // Extra features (all off/default initially)
    bool volumeControlEnabled = false;
    bool dockAnimationEnabled = false;
    uint32_t dockHoverScalePct = 125;
    bool shakeToFindCursor = false;
    uint32_t shakeBallSizePx = 96;
    uint32_t shakeBallColor = 0x00FF3B30; // 0x00RRGGBB (default coral-red)
    uint32_t shakeTriggerMs = 350;        // 150..1000 ms continuous shake before showing
    uint32_t shakeHoldMs = 500;           // 200..3000 ms hold after shaking stops

    bool startWithWindows = false;
    bool enableLogging = false;
    bool checkForUpdates = true;
    uint64_t lastUpdateCheckUnix = 0;
    bool firstRunWelcomeShown = false;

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
