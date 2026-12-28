#pragma once

#include "settings.hpp"
#include <windows.h>

namespace fixtb {

class BoundedLogger;

class NotificationPlacer {
public:
    NotificationPlacer() = default;
    ~NotificationPlacer();

    void Configure(NotifyCorner corner, NotifyMonitor monitor, NotifyAnimation animation, BoundedLogger* logger);
    void Stop();

private:
    static void CALLBACK WinEventProc(
        HWINEVENTHOOK hook,
        DWORD event,
        HWND hwnd,
        LONG idObject,
        LONG idChild,
        DWORD eventThread,
        DWORD eventTime);

    static bool IsToastWindow(HWND hwnd);
    static HMONITOR ResolveTargetMonitor(NotifyMonitor target);

    void HandleWindowEvent(DWORD event, HWND hwnd);

    static NotificationPlacer* s_instance;

    NotifyCorner m_corner = NotifyCorner::Default;
    NotifyMonitor m_monitor = NotifyMonitor::Primary;
    NotifyAnimation m_animation = NotifyAnimation::Auto;
    BoundedLogger* m_logger = nullptr;
    HWINEVENTHOOK m_showHook = nullptr;
    HWINEVENTHOOK m_moveHook = nullptr;
    HWND m_lastAnimatedHwnd = nullptr;
    bool m_repositioning = false;
};

} // namespace fixtb
