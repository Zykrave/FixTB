#include "app.hpp"

#include "injector.hpp"
#include "updater.hpp"

#include <algorithm>
#include <cstdio>
#include <cwchar>

namespace fixtb {
namespace {

constexpr wchar_t kWindowClassName[] = L"FixTB_HiddenHostWindow";
constexpr UINT kDeferredAttachMsg    = WM_APP + 10;

enum ACCENT_STATE {
    ACCENT_DISABLED = 0,
    ACCENT_ENABLE_GRADIENT = 1,
    ACCENT_ENABLE_TRANSPARENTGRADIENT = 2,
    ACCENT_ENABLE_BLURBEHIND = 3,
    ACCENT_ENABLE_ACRYLICBLURBEHIND = 4,
    ACCENT_INVALID_STATE = 5
};

struct ACCENT_POLICY {
    ACCENT_STATE AccentState;
    DWORD AccentFlags;
    DWORD GradientColor; // 0xAABBGGRR
    DWORD AnimationId;
};

struct WINDOWCOMPOSITIONATTRIBDATA {
    DWORD Attrib;
    PVOID pvData;
    SIZE_T cbData;
};

using SetWindowCompositionAttributeFn = BOOL(WINAPI*)(HWND, WINDOWCOMPOSITIONATTRIBDATA*);

void ApplyTaskbarCompositionAttribute(HWND taskbarHwnd, const TaskbarStyle& style, BoundedLogger* logger = nullptr) {
    if (!taskbarHwnd || !IsWindow(taskbarHwnd)) {
        return;
    }

    static HMODULE user32 = GetModuleHandleW(L"user32.dll");
    static auto setWca = user32
        ? reinterpret_cast<SetWindowCompositionAttributeFn>(
              GetProcAddress(user32, "SetWindowCompositionAttribute"))
        : nullptr;
    if (!setWca) {
        if (logger) {
            logger->Log(L"SetWindowCompositionAttribute not available in user32.dll");
        }
        return;
    }

    constexpr DWORD WCA_ACCENT_POLICY = 19;
    ACCENT_POLICY policy{};
    policy.AccentState = ACCENT_DISABLED;
    policy.AccentFlags = 0;
    policy.GradientColor = 0;
    (void)style;

    WINDOWCOMPOSITIONATTRIBDATA data{};
    data.Attrib = WCA_ACCENT_POLICY;
    data.pvData = &policy;
    data.cbData = sizeof(policy);
    const BOOL ok = setWca(taskbarHwnd, &data);
    if (!ok && logger) {
        logger->Log(L"SetWindowCompositionAttribute failed for hwnd=%p (err=%lu)",
                    taskbarHwnd, GetLastError());
    }
}

void ResetTaskbarCompositionAttribute(HWND taskbarHwnd, BoundedLogger* logger = nullptr) {
    TaskbarStyle disabled{};
    disabled.mode = TaskbarMode::Normal;
    ApplyTaskbarCompositionAttribute(taskbarHwnd, disabled, logger);
}

} // namespace

FixTBApp::FixTBApp() = default;

FixTBApp::~FixTBApp() {
    m_welcomeWindow.Close();
    m_settingsWindow.CloseWithoutSaving();
    m_cursorShake.Shutdown();
    m_blur.DestroyAll();
    m_volume.SetEnabled(false, nullptr);
    m_monitors.Stop();
    m_tray.Destroy();
    DestroySharedIpc();
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
}

int FixTBApp::Run(HINSTANCE hInstance, bool forceLogging, bool resetCrashGuard, bool isStartupLaunch) {
    m_hInstance = hInstance;
    m_settings = LoadSettings();

    if (forceLogging) {
        m_settings.enableLogging = true;
    }
    if (resetCrashGuard) {
        m_settings.crashCount = 0;
        m_settings.lastAttachEpochSec = 0;
        m_settings.crashGuardTripped = false;
        SaveSettings(m_settings);
    } else if (!m_settings.crashGuardTripped && m_settings.crashCount > 0 && m_settings.lastAttachEpochSec > 0) {
        const uint64_t now = CurrentEpochSeconds();
        if (now >= m_settings.lastAttachEpochSec && (now - m_settings.lastAttachEpochSec) > kCrashWindowSeconds) {
            m_settings.crashCount = 0;
            SaveSettings(m_settings);
        }
    }

    m_logger.SetEnabled(m_settings.enableLogging);
    m_logger.Log(L"FixTB starting (mode=%s, log=%d, crashCount=%u, guardTripped=%d)",
                 ModeToString(m_settings.normalStyle.mode),
                 m_settings.enableLogging ? 1 : 0,
                 m_settings.crashCount,
                 m_settings.crashGuardTripped ? 1 : 0);

    m_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");
    m_showSettingsMsg = RegisterWindowMessageW(kShowSettingsMsgName);
    m_requestExitMsg = RegisterWindowMessageW(kRequestExitMsgName);

    if (!CreateSharedIpc()) {
        MessageBoxW(nullptr, L"FixTB could not initialize local IPC resources.", L"FixTB", MB_ICONERROR | MB_OK);
        return 1;
    }

    if (!CreateMessageWindow(hInstance)) {
        MessageBoxW(nullptr, L"FixTB could not create its hidden event window.", L"FixTB", MB_ICONERROR | MB_OK);
        return 1;
    }

    if (!m_tray.Create(m_hwnd, L"FixTB")) {
        m_logger.Log(L"Failed to create tray icon");
    }

    m_monitors.Start(m_hwnd, [this](const std::vector<TaskbarMonitorInfo>& monitors) {
        HandleMonitorsChanged(monitors);
    });

    m_volume.SetEnabled(m_settings.volumeControlEnabled, &m_logger);
    m_cursorShake.Initialize(m_hInstance, m_hwnd, &m_logger);
    m_cursorShake.SetAppearance(
        m_settings.shakeBallSizePx,
        m_settings.shakeBallColor,
        m_settings.shakeTriggerMs,
        m_settings.shakeHoldMs);
    m_cursorShake.SetEnabled(m_settings.shakeToFindCursor);

    StartWeeklyUpdateCheckAsync(m_settings, &m_logger);

    SetTimer(m_hwnd, kHealthCheckTimerId, kHealthCheckIntervalMs, nullptr);

    PublishSharedState(false);

    if (m_settings.crashGuardTripped) {
        m_logger.Log(L"Crash guard is already tripped; skipping automatic injection.");
        MessageBoxW(
            m_hwnd,
            L"FixTB crash-loop guard is active because Explorer restarted repeatedly after injection.\n\n"
            L"Automatic styling is paused. To reset:\n"
            L"- Right-click the FixTB tray icon and click \"Reset Crash Guard\", or\n"
            L"- Run FixTB.exe --reset-crash-guard, or\n"
            L"- Remove the [CrashGuard] entries in %LOCALAPPDATA%\\FixTB\\settings.ini.",
            L"FixTB - Crash Guard Active",
            MB_ICONWARNING | MB_OK);
    } else {
        // Defer injection until the message pump is running so startup never freezes the UI
        PostMessageW(m_hwnd, kDeferredAttachMsg, 0, 0);
    }

    UpdateTrayTooltip();

    if (!isStartupLaunch) {
        if (!m_settings.firstRunWelcomeShown) {
            OpenWelcomeWindow();
        } else {
            OpenSettingsWindow();
        }
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    RequestShutdownAndRestore();
    m_logger.Log(L"FixTB exited cleanly.");
    return static_cast<int>(msg.wParam);
}

bool FixTBApp::CreateMessageWindow(HINSTANCE hInstance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &FixTBApp::WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = kWindowClassName;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    // IMPORTANT: Hidden top-level window (NOT HWND_MESSAGE) so broadcast messages
    // such as TaskbarCreated, WM_DISPLAYCHANGE, and WM_SETTINGCHANGE are received.
    m_hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kWindowClassName,
        L"FixTB",
        WS_POPUP,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        hInstance,
        this);
    return m_hwnd != nullptr;
}

bool FixTBApp::CreateSharedIpc() {
    const DWORD pid = GetCurrentProcessId();
    wchar_t cfgName[96]{};
    wchar_t rstName[96]{};
    _snwprintf_s(cfgName, _countof(cfgName), _TRUNCATE, L"%s%lu", kConfigEventPrefix, pid);
    _snwprintf_s(rstName, _countof(rstName), _TRUNCATE, L"%s%lu", kRestoreDonePrefix, pid);

    m_configEvent = CreateEventW(nullptr, FALSE, FALSE, cfgName);
    m_restoreDoneEvent = CreateEventW(nullptr, FALSE, FALSE, rstName);
    if (!m_configEvent || !m_restoreDoneEvent) {
        return false;
    }

    m_sharedMap = CreateFileMappingW(
        INVALID_HANDLE_VALUE,
        nullptr,
        PAGE_READWRITE,
        0,
        sizeof(SharedState),
        kSharedMemoryName);
    if (!m_sharedMap) {
        return false;
    }

    m_sharedState = static_cast<SharedState*>(
        MapViewOfFile(m_sharedMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedState)));
    if (!m_sharedState) {
        return false;
    }

    ZeroMemory(m_sharedState, sizeof(SharedState));
    m_sharedState->magic = kSharedMagic;
    m_sharedState->version = kSharedVersion;
    m_sharedState->hostPid = GetCurrentProcessId();
    m_sharedState->enableLogging = m_settings.enableLogging ? 1 : 0;
    return true;
}

void FixTBApp::DestroySharedIpc() {
    if (m_sharedState) {
        UnmapViewOfFile(m_sharedState);
        m_sharedState = nullptr;
    }
    if (m_sharedMap) {
        CloseHandle(m_sharedMap);
        m_sharedMap = nullptr;
    }
    if (m_configEvent) {
        CloseHandle(m_configEvent);
        m_configEvent = nullptr;
    }
    if (m_restoreDoneEvent) {
        CloseHandle(m_restoreDoneEvent);
        m_restoreDoneEvent = nullptr;
    }
}

void FixTBApp::PublishSharedState(bool requestShutdown) {
    if (!m_sharedState || !m_configEvent) {
        return;
    }

    m_sharedState->magic = kSharedMagic;
    m_sharedState->version = kSharedVersion;
    m_sharedState->hostPid = GetCurrentProcessId();
    InterlockedExchange(&m_sharedState->enableLogging, m_settings.enableLogging ? 1 : 0);
    InterlockedExchange(&m_sharedState->shutdownRequested, requestShutdown ? 1 : 0);

    m_sharedState->defaultStyle = m_settings.normalStyle;

    m_sharedState->dockAnimationEnabled = m_settings.dockAnimationEnabled ? 1u : 0u;
    m_sharedState->dockHoverScalePct = m_settings.dockHoverScalePct;

    const auto& monitors = m_monitors.GetMonitors();
    const uint32_t count = static_cast<uint32_t>(
        monitors.size() < kMaxMonitors ? monitors.size() : kMaxMonitors);
    m_sharedState->monitorCount = count;

    std::vector<BlurTarget> blurTargets;
    for (uint32_t i = 0; i < count; ++i) {
        MonitorEntry& dst = m_sharedState->monitors[i];
        const auto& src = monitors[i];
        dst.taskbarHwnd = reinterpret_cast<uint64_t>(src.taskbarHwnd);
        dst.monitorHandle = reinterpret_cast<uint64_t>(src.monitor);
        dst.isPrimary = src.isPrimary ? 1u : 0u;
        dst.isMaximized = src.isMaximized ? 1u : 0u;
        dst.widthDip = src.widthDip;
        dst.heightDip = src.heightDip;
        dst.style = src.isMaximized ? ResolveMaximizedStyle(m_settings) : m_settings.normalStyle;

        // Always keep Shell_TrayWnd accent disabled so our independent blur overlay handles Acrylic.
        ResetTaskbarCompositionAttribute(src.taskbarHwnd, &m_logger);
        if (!requestShutdown && dst.style.mode == TaskbarMode::Acrylic) {
            blurTargets.push_back(BlurTarget{ src.taskbarHwnd, dst.style });
        }
    }

    if (requestShutdown) {
        m_blur.DestroyAll();
    } else {
        m_blur.Initialize(m_hInstance, m_hwnd, &m_logger);
        m_blur.UpdateTargets(blurTargets);
    }

    InterlockedIncrement(&m_sharedState->sequence);
    SetEvent(m_configEvent);
}

void FixTBApp::HandleMonitorsChanged(const std::vector<TaskbarMonitorInfo>& monitors) {
    if (m_shuttingDown) {
        return;
    }
    for (size_t i = 0; i < monitors.size(); ++i) {
        m_logger.Log(L"Monitor[%zu] primary=%d maximized=%d (reason=%s)",
                     i,
                     monitors[i].isPrimary ? 1 : 0,
                     monitors[i].isMaximized ? 1 : 0,
                     monitors[i].maxReason ? monitors[i].maxReason : L"none");
    }
    PublishSharedState(false);
}

void FixTBApp::HandleTaskbarCreated() {
    const DWORD currentPid = ExplorerInjector::FindExplorerPid();
    m_logger.Log(L"TaskbarCreated received (currentExplorerPid=%lu, lastAttachedPid=%lu).",
                 currentPid, m_lastAttachedPid);
    m_tray.Create(m_hwnd, L"FixTB");
    UpdateTrayTooltip();
    m_blur.DestroyAll();
    m_monitors.RefreshMonitors();
    PublishSharedState(false);

    if (m_settings.crashGuardTripped) {
        m_logger.Log(L"Crash guard tripped; ignoring TaskbarCreated.");
        return;
    }

    // Ignore duplicate TaskbarCreated broadcasts when explorer.exe did not actually restart
    if (currentPid != 0 && m_lastAttachedPid != 0 && currentPid == m_lastAttachedPid) {
        m_logger.Log(L"Explorer PID unchanged; ignoring non-restart TaskbarCreated.");
        return;
    }

    const uint64_t now = CurrentEpochSeconds();
    if (m_attachedThisRun && m_settings.lastAttachEpochSec > 0 &&
        (now >= m_settings.lastAttachEpochSec) &&
        (now - m_settings.lastAttachEpochSec) <= kCrashWindowSeconds) {
        m_settings.crashCount++;
        m_logger.Log(L"Explorer restarted within %llu s of attach (crashCount=%u/%u)",
                     static_cast<unsigned long long>(now - m_settings.lastAttachEpochSec),
                     m_settings.crashCount,
                     kMaxConsecutiveCrashes);

        if (m_settings.crashCount >= kMaxConsecutiveCrashes) {
            m_settings.crashGuardTripped = true;
            SaveSettings(m_settings);
            UpdateTrayTooltip();
            MessageBoxW(
                m_hwnd,
                L"Explorer restarted 3 times within 30 seconds of FixTB attaching.\n\n"
                L"FixTB has stopped injecting to keep your desktop stable.\n"
                L"To reset after resolving the issue, use \"Reset Crash Guard\" in the tray menu "
                L"or run FixTB.exe --reset-crash-guard.",
                L"FixTB - Crash Guard Tripped",
                MB_ICONWARNING | MB_OK);
            return;
        }
        SaveSettings(m_settings);
    } else if (m_attachedThisRun) {
        // Healthy restart outside the crash window
        m_settings.crashCount = 0;
        SaveSettings(m_settings);
    }

    m_lastAttachedPid = 0;
    TryAttachToExplorer(true);
}

void FixTBApp::TryAttachToExplorer(bool /*isRestart*/) {
    if (m_settings.crashGuardTripped) {
        return;
    }

    const DWORD explorerPid = ExplorerInjector::FindExplorerPid();
    if (explorerPid == 0) {
        m_logger.Log(L"Shell_TrayWnd not found; explorer.exe not ready.");
        return;
    }
    if (explorerPid == m_lastAttachedPid) {
        return;
    }

    m_settings.lastAttachEpochSec = CurrentEpochSeconds();
    SaveSettings(m_settings);

    const std::wstring dllPath = ExplorerInjector::GetTapDllPath();
    const HRESULT hr = ExplorerInjector::Inject(explorerPid, dllPath, m_logger);
    if (SUCCEEDED(hr)) {
        m_lastAttachedPid = explorerPid;
        m_attachedThisRun = true;
        PublishSharedState(false);
    } else {
        m_logger.Log(L"Injection failed with HRESULT 0x%08X", static_cast<unsigned int>(hr));
        m_tray.ShowBalloon(L"FixTB", L"Could not attach to Explorer taskbar. Enable logging for details.", NIIF_WARNING);
    }
}

void FixTBApp::ResetCrashGuard(bool reattach) {
    m_settings.crashCount = 0;
    m_settings.lastAttachEpochSec = 0;
    m_settings.crashGuardTripped = false;
    SaveSettings(m_settings);
    m_logger.Log(L"Crash guard reset by user.");
    UpdateTrayTooltip();

    if (reattach) {
        m_lastAttachedPid = 0;
        TryAttachToExplorer(false);
    }
}

void FixTBApp::ApplyLiveSettings(const AppSettings& s) {
    m_logger.SetEnabled(s.enableLogging);
    m_volume.SetEnabled(s.volumeControlEnabled, &m_logger);
    m_cursorShake.Initialize(m_hInstance, m_hwnd, &m_logger);
    m_cursorShake.SetAppearance(
        s.shakeBallSizePx,
        s.shakeBallColor,
        s.shakeTriggerMs,
        s.shakeHoldMs);
    m_cursorShake.SetEnabled(s.shakeToFindCursor);
    UpdateTrayTooltip();
    PublishSharedState(false);
}

void FixTBApp::OpenWelcomeWindow() {
    m_welcomeWindow.Open(
        m_hInstance,
        m_hwnd,
        m_settings.startWithWindows,
        [this](bool startWithWindows, bool openSettings) {
            m_settings.firstRunWelcomeShown = true;
            if (startWithWindows != m_settings.startWithWindows) {
                std::wstring err;
                if (SetStartWithWindows(startWithWindows, err)) {
                    m_settings.startWithWindows = startWithWindows;
                } else {
                    m_settings.startWithWindows = IsStartWithWindowsEnabled();
                }
            }
            SaveSettings(m_settings);
            if (openSettings) {
                OpenSettingsWindow();
            }
        });
}

void FixTBApp::ScheduleWallpaperReload(const wchar_t* reason) {
    if (!m_hwnd || m_shuttingDown) {
        return;
    }
    m_logger.Log(L"Scheduling delayed wallpaper reload (%u ms + %u ms follow-up): %s",
                 kWallpaperReloadDelayMs, kWallpaperReloadFollowupDelayMs, reason ? reason : L"unknown");
    SetTimer(m_hwnd, kWallpaperReloadTimerId, kWallpaperReloadDelayMs, nullptr);
    SetTimer(m_hwnd, kWallpaperReloadFollowupTimerId, kWallpaperReloadFollowupDelayMs, nullptr);
}

void FixTBApp::RunHealthCheck() {
    if (m_shuttingDown) {
        return;
    }

    bool needRefresh = false;
    const auto& monitors = m_monitors.GetMonitors();
    if (monitors.empty()) {
        needRefresh = true;
    } else {
        for (const auto& mon : monitors) {
            if (!mon.taskbarHwnd || !IsWindow(mon.taskbarHwnd)) {
                needRefresh = true;
                break;
            }
        }
    }

    if (needRefresh) {
        m_logger.Log(L"HealthCheck detected stale/missing taskbar HWND; refreshing and re-attaching.");
        m_blur.DestroyAll();
        m_monitors.RefreshMonitors();
        PublishSharedState(false);
        if (!m_settings.crashGuardTripped) {
            TryAttachToExplorer(false);
        }
    }

    if (m_settings.shakeToFindCursor) {
        m_cursorShake.EnsureHook();
    }

    if (m_blur.CheckWallpaperChanged()) {
        m_logger.Log(L"HealthCheck detected wallpaper change; reloaded BlurBackdrop.");
    }

    m_monitors.RecalculateMaximizedState(false, nullptr);
}

void FixTBApp::OpenSettingsWindow() {
    SettingsWindowCallbacks cb{};
    cb.onPreview = [this](const AppSettings& draft) {
        m_settings = draft;
        ApplyLiveSettings(m_settings);
    };
    cb.onSave = [this](const AppSettings& draft) {
        const bool startupChanged = (draft.startWithWindows != IsStartWithWindowsEnabled());
        m_settings = draft;
        if (startupChanged) {
            std::wstring err;
            if (!SetStartWithWindows(m_settings.startWithWindows, err)) {
                m_settings.startWithWindows = IsStartWithWindowsEnabled();
                MessageBoxW(m_hwnd, err.c_str(), L"FixTB", MB_ICONERROR | MB_OK);
            }
        }
        SaveSettings(m_settings);
    };
    cb.onCommit = [this](const AppSettings& committed) {
        const bool startupChanged = (committed.startWithWindows != IsStartWithWindowsEnabled());
        m_settings = committed;
        if (startupChanged) {
            std::wstring err;
            if (!SetStartWithWindows(m_settings.startWithWindows, err)) {
                m_settings.startWithWindows = IsStartWithWindowsEnabled();
                MessageBoxW(m_hwnd, err.c_str(), L"FixTB", MB_ICONERROR | MB_OK);
            }
        }
        SaveSettings(m_settings);
        ApplyLiveSettings(m_settings);
    };
    cb.onRevert = [this](const AppSettings& snapshot) {
        // Discard unconfirmed live preview changes without writing to disk.
        m_settings = snapshot;
        ApplyLiveSettings(m_settings);
    };
    cb.onResetCrashGuard = [this]() {
        // Immediate persisted action — not reversed by Cancel.
        ResetCrashGuard(true);
    };

    m_settingsWindow.Open(m_hInstance, m_hwnd, m_settings, std::move(cb));
}

void FixTBApp::RequestShutdownAndRestore() {
    if (m_shuttingDown) {
        return;
    }
    m_shuttingDown = true;

    // Discard any unconfirmed settings window edits on exit.
    if (m_welcomeWindow.IsOpen()) {
        m_welcomeWindow.Close();
    }
    if (m_settingsWindow.IsOpen()) {
        m_settingsWindow.CloseWithoutSaving();
    }

    if (m_restoreDoneEvent) {
        ResetEvent(m_restoreDoneEvent);
    }

    PublishSharedState(true);

    if (m_attachedThisRun && m_restoreDoneEvent) {
        const DWORD waitRes = WaitForSingleObject(m_restoreDoneEvent, 1000);
        if (waitRes == WAIT_TIMEOUT) {
            m_logger.Log(L"Restore-done wait timed out after 1000 ms.");
        } else {
            m_logger.Log(L"Restore-done wait result: %lu", waitRes);
        }
    }
}

void FixTBApp::UpdateTrayTooltip() {
    wchar_t tip[128]{};
    if (m_settings.crashGuardTripped) {
        wcscpy_s(tip, _countof(tip), L"FixTB - Paused (Crash Guard Active)");
    } else {
        const int pct = static_cast<int>((m_settings.normalStyle.a * 100 + 127) / 255);
        _snwprintf_s(tip, _countof(tip), _TRUNCATE, L"FixTB - %s (%d%%)",
                     ModeToString(m_settings.normalStyle.mode), pct);
    }
    m_tray.UpdateTooltip(tip);
}

void FixTBApp::HandleMenuCommand(UINT cmd) {
    bool changed = false;

    switch (cmd) {
    case kCmdOpenSettings:
        OpenSettingsWindow();
        return;

    case kCmdModeNormal:
        m_settings.normalStyle.mode = TaskbarMode::Normal;
        changed = true;
        break;
    case kCmdModeAcrylic:
        m_settings.normalStyle.mode = TaskbarMode::Acrylic;
        changed = true;
        break;
    case kCmdNoColorToggle:
        m_settings.normalStyle.noColor = m_settings.normalStyle.noColor ? 0 : 1;
        changed = true;
        break;

    case kCmdPickColor:
        if (TrayIcon::PickColor(m_hwnd, m_settings.normalStyle.r, m_settings.normalStyle.g, m_settings.normalStyle.b)) {
            m_settings.normalStyle.noColor = 0;
            m_settings.normalStyle.mode = TaskbarMode::Acrylic;
            changed = true;
        }
        break;

    case kCmdTrans0:   m_settings.normalStyle.a = 255; changed = true; break;
    case kCmdTrans20:  m_settings.normalStyle.a = 204; changed = true; break;
    case kCmdTrans40:  m_settings.normalStyle.a = 153; changed = true; break;
    case kCmdTrans60:  m_settings.normalStyle.a = 102; changed = true; break;
    case kCmdTrans80:  m_settings.normalStyle.a = 51;  changed = true; break;
    case kCmdTrans100: m_settings.normalStyle.a = 0;   changed = true; break;

    case kCmdBlur0:   m_settings.normalStyle.blur = 0;   changed = true; break;
    case kCmdBlur25:  m_settings.normalStyle.blur = 25;  changed = true; break;
    case kCmdBlur50:  m_settings.normalStyle.blur = 50;  changed = true; break;
    case kCmdBlur75:  m_settings.normalStyle.blur = 75;  changed = true; break;
    case kCmdBlur100: m_settings.normalStyle.blur = 100; changed = true; break;

    case kCmdMaxUseSame: m_settings.maximizedMode = MaximizedMode::UseSame; changed = true; break;
    case kCmdMaxNormal:  m_settings.maximizedMode = MaximizedMode::Normal;  changed = true; break;
    case kCmdMaxAcrylic: m_settings.maximizedMode = MaximizedMode::Acrylic; changed = true; break;
    case kCmdMaxNoColorToggle:
        m_settings.maximizedNoColor = !m_settings.maximizedNoColor;
        changed = true;
        break;

    case kCmdMaxPickColor:
        if (TrayIcon::PickColor(m_hwnd, m_settings.maximizedColorR, m_settings.maximizedColorG, m_settings.maximizedColorB)) {
            m_settings.maximizedNoColor = false;
            m_settings.maximizedMode = MaximizedMode::Acrylic;
            changed = true;
        }
        break;

    case kCmdMaxTrans0:   m_settings.maximizedOpacity = 255; changed = true; break;
    case kCmdMaxTrans20:  m_settings.maximizedOpacity = 204; changed = true; break;
    case kCmdMaxTrans40:  m_settings.maximizedOpacity = 153; changed = true; break;
    case kCmdMaxTrans60:  m_settings.maximizedOpacity = 102; changed = true; break;
    case kCmdMaxTrans80:  m_settings.maximizedOpacity = 51;  changed = true; break;
    case kCmdMaxTrans100: m_settings.maximizedOpacity = 0;   changed = true; break;

    case kCmdMaxBlur0:   m_settings.maximizedBlur = 0;   changed = true; break;
    case kCmdMaxBlur25:  m_settings.maximizedBlur = 25;  changed = true; break;
    case kCmdMaxBlur50:  m_settings.maximizedBlur = 50;  changed = true; break;
    case kCmdMaxBlur75:  m_settings.maximizedBlur = 75;  changed = true; break;
    case kCmdMaxBlur100: m_settings.maximizedBlur = 100; changed = true; break;

    case kCmdVolumeControlToggle:
        m_settings.volumeControlEnabled = !m_settings.volumeControlEnabled;
        m_volume.SetEnabled(m_settings.volumeControlEnabled, &m_logger);
        changed = true;
        break;

    case kCmdDockAnimToggle:
        m_settings.dockAnimationEnabled = !m_settings.dockAnimationEnabled;
        changed = true;
        break;

    case kCmdShakeToFindCursorToggle:
        m_settings.shakeToFindCursor = !m_settings.shakeToFindCursor;
        m_cursorShake.Initialize(m_hInstance, m_hwnd, &m_logger);
        m_cursorShake.SetAppearance(
            m_settings.shakeBallSizePx,
            m_settings.shakeBallColor,
            m_settings.shakeTriggerMs,
            m_settings.shakeHoldMs);
        m_cursorShake.SetEnabled(m_settings.shakeToFindCursor);
        changed = true;
        break;

    case kCmdCheckForUpdatesToggle:
        m_settings.checkForUpdates = !m_settings.checkForUpdates;
        changed = true;
        break;

    case kCmdStartWithWindows: {
        const bool target = !m_settings.startWithWindows;
        std::wstring err;
        if (SetStartWithWindows(target, err)) {
            m_settings.startWithWindows = target;
            SaveSettings(m_settings);
            m_logger.Log(L"Start with Windows set to %d", target ? 1 : 0);
            if (m_settingsWindow.IsOpen()) {
                m_settingsWindow.RefreshFromSettings(m_settings);
            }
        } else {
            MessageBoxW(m_hwnd, err.c_str(), L"FixTB", MB_ICONERROR | MB_OK);
        }
        break;
    }

    case kCmdToggleLogging:
        m_settings.enableLogging = !m_settings.enableLogging;
        m_logger.SetEnabled(m_settings.enableLogging);
        m_logger.Log(L"Logging enabled=%d", m_settings.enableLogging ? 1 : 0);
        changed = true;
        break;

    case kCmdResetCrashGuard:
        ResetCrashGuard(true);
        if (m_settingsWindow.IsOpen()) {
            m_settingsWindow.SyncCrashGuardReset();
        }
        break;

    case kCmdRestart:
        m_logger.Log(L"Restart FixTB requested from tray menu.");
        m_restartRequested = true;
        PostQuitMessage(0);
        break;

    case kCmdExit:
        PostQuitMessage(0);
        break;

    default:
        break;
    }

    if (changed) {
        SaveSettings(m_settings);
        UpdateTrayTooltip();
        PublishSharedState(false);
        if (m_settingsWindow.IsOpen()) {
            m_settingsWindow.RefreshFromSettings(m_settings);
        }
    }
}

LRESULT CALLBACK FixTBApp::WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    FixTBApp* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<FixTBApp*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<FixTBApp*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT FixTBApp::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (m_taskbarCreatedMsg != 0 && msg == m_taskbarCreatedMsg) {
        HandleTaskbarCreated();
        return 0;
    }
    if (m_showSettingsMsg != 0 && msg == m_showSettingsMsg) {
        if (m_welcomeWindow.IsOpen()) {
            m_welcomeWindow.Open(m_hInstance, m_hwnd, m_settings.startWithWindows, nullptr);
        } else {
            OpenSettingsWindow();
        }
        return 0;
    }
    if (m_requestExitMsg != 0 && msg == m_requestExitMsg) {
        PostQuitMessage(0);
        return 0;
    }

    switch (msg) {
    case WM_TIMER:
        if (wParam == MonitorTracker::kSettleTimerId) {
            m_monitors.HandleSettleTimer();
        } else if (wParam == TaskbarBlurBackdrop::kTimerId) {
            m_blur.Tick();
        } else if (wParam == CursorShakeFinder::kTimerId) {
            m_cursorShake.Tick();
        } else if (wParam == kWallpaperReloadTimerId) {
            KillTimer(hwnd, kWallpaperReloadTimerId);
            m_logger.Log(L"Wallpaper reload timer fired; reloading backdrop.");
            m_blur.ReloadWallpaper(true);
        } else if (wParam == kWallpaperReloadFollowupTimerId) {
            KillTimer(hwnd, kWallpaperReloadFollowupTimerId);
            if (m_blur.CheckWallpaperChanged()) {
                m_logger.Log(L"Wallpaper follow-up timer detected change; reloaded backdrop.");
            }
        } else if (wParam == kHealthCheckTimerId) {
            RunHealthCheck();
        }
        return 0;

    case kDeferredAttachMsg:
        TryAttachToExplorer(false);
        return 0;

    case kTrayCallbackMsg:
        if (LOWORD(lParam) == WM_RBUTTONUP || LOWORD(lParam) == WM_CONTEXTMENU) {
            m_tray.ShowContextMenu(hwnd, m_settings);
        } else if (LOWORD(lParam) == WM_LBUTTONDBLCLK) {
            OpenSettingsWindow();
        }
        return 0;

    case WM_COMMAND:
        HandleMenuCommand(LOWORD(wParam));
        return 0;

    case WM_DISPLAYCHANGE:
        m_logger.Log(L"WM_DISPLAYCHANGE received.");
        m_monitors.RefreshMonitors();
        m_blur.ReloadWallpaper(true);
        RunHealthCheck();
        return 0;

    case WM_POWERBROADCAST:
        if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
            m_logger.Log(L"WM_POWERBROADCAST resume received (wParam=%llu).", static_cast<unsigned long long>(wParam));
            RunHealthCheck();
            ScheduleWallpaperReload(L"WM_POWERBROADCAST");
        }
        return TRUE;

    case WM_SETTINGCHANGE:
        if (wParam == SPI_SETDESKWALLPAPER) {
            ScheduleWallpaperReload(L"SPI_SETDESKWALLPAPER");
        } else if (lParam == 0) {
            ScheduleWallpaperReload(L"WM_SETTINGCHANGE(null)");
        } else {
            const wchar_t* param = reinterpret_cast<const wchar_t*>(lParam);
            if (param[0] == L'\0') {
                ScheduleWallpaperReload(L"WM_SETTINGCHANGE(empty)");
            } else if (wcscmp(param, L"ImmersiveColorSet") == 0) {
                ScheduleWallpaperReload(L"ImmersiveColorSet");
                PublishSharedState(false);
            }
        }
        return 0;

    case WM_ENDSESSION:
    case WM_QUERYENDSESSION:
        if (msg == WM_ENDSESSION && wParam) {
            RequestShutdownAndRestore();
        }
        return TRUE;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace fixtb
