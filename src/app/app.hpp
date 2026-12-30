#pragma once

#include "blur_backdrop.hpp"
#include "cursor_shake.hpp"
#include "ipc_protocol.hpp"
#include "logger.hpp"
#include "monitor.hpp"
#include "settings.hpp"
#include "settings_window.hpp"
#include "tray.hpp"
#include "volume.hpp"
#include "welcome_window.hpp"

#include <windows.h>
#include <vector>

namespace fixtb {

class FixTBApp {
public:
    FixTBApp();
    ~FixTBApp();

    int Run(HINSTANCE hInstance, bool forceLogging, bool resetCrashGuard, bool isStartupLaunch);
    bool RestartRequested() const { return m_restartRequested; }

private:
    static constexpr UINT_PTR kWallpaperReloadTimerId = 0x46544257u;         // "FTBW"
    static constexpr UINT kWallpaperReloadDelayMs = 300u;
    static constexpr UINT_PTR kWallpaperReloadFollowupTimerId = 0x46544258u; // "FTBX"
    static constexpr UINT kWallpaperReloadFollowupDelayMs = 1200u;
    static constexpr UINT_PTR kHealthCheckTimerId = 0x46544248u;             // "FTBH"
    static constexpr UINT kHealthCheckIntervalMs = 5000u;

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    bool CreateMessageWindow(HINSTANCE hInstance);
    bool CreateSharedIpc();
    void DestroySharedIpc();

    void PublishSharedState(bool requestShutdown = false);
    void HandleMonitorsChanged(const std::vector<TaskbarMonitorInfo>& monitors);
    void HandleTaskbarCreated();
    void RunHealthCheck();
    void ScheduleWallpaperReload(const wchar_t* reason);
    void HandleMenuCommand(UINT cmd);

    void TryAttachToExplorer(bool isRestart);
    void ResetCrashGuard(bool reattach);
    void OpenSettingsWindow();
    void OpenWelcomeWindow();
    void ApplyLiveSettings(const AppSettings& s);
    void RequestShutdownAndRestore();
    void UpdateTrayTooltip();

    HINSTANCE m_hInstance = nullptr;
    HWND m_hwnd = nullptr;
    UINT m_taskbarCreatedMsg = 0;
    UINT m_showSettingsMsg = 0;
    UINT m_requestExitMsg = 0;

    HANDLE m_sharedMap = nullptr;
    SharedState* m_sharedState = nullptr;
    HANDLE m_configEvent = nullptr;
    HANDLE m_restoreDoneEvent = nullptr;

    AppSettings m_settings{};
    BoundedLogger m_logger{ L"fixtb.log" };
    TrayIcon m_tray{};
    MonitorTracker m_monitors{};
    TaskbarVolumeControl m_volume{};
    TaskbarBlurBackdrop m_blur{};
    CursorShakeFinder m_cursorShake{};
    SettingsWindow m_settingsWindow{};
    WelcomeWindow m_welcomeWindow{};

    DWORD m_lastAttachedPid = 0;
    bool m_attachedThisRun = false;
    bool m_shuttingDown = false;
    bool m_restartRequested = false;
};

} // namespace fixtb
