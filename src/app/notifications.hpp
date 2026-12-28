#pragma once

#include "settings.hpp"
#include <windows.h>
#include <atomic>
#include <mutex>
#include <unordered_map>

namespace fixtb {

class BoundedLogger;

class NotificationPlacer {
public:
    NotificationPlacer() = default;
    ~NotificationPlacer();

    void Configure(NotifyCorner corner, NotifyMonitor monitor, NotifyAnimation animation, BoundedLogger* logger);
    void Stop();

private:
    struct ToastAnimRecord {
        int startX = 0;
        int startY = 0;
        int endX = 0;
        int endY = 0;
        uint64_t generation = 0;
        bool dismissing = false;
    };

    static void CALLBACK WinEventProc(
        HWINEVENTHOOK hook,
        DWORD event,
        HWND hwnd,
        LONG idObject,
        LONG idChild,
        DWORD eventThread,
        DWORD eventTime);

    static bool IsToastWindow(HWND hwnd, bool requireVisible);
    static HMONITOR ResolveTargetMonitor(NotifyMonitor target);
    static void DisableDwmTransitions(HWND hwnd);

    void HandleWindowEvent(DWORD event, HWND hwnd);
    void ComputePositions(
        const MONITORINFO& mi,
        int w,
        int h,
        int marginX,
        int marginY,
        NotifyAnimation effective,
        int& startX,
        int& startY,
        int& endX,
        int& endY) const;
    void StartSlide(HWND hwnd, int fromX, int fromY, int toX, int toY, uint64_t gen, bool isDismiss);

    static NotificationPlacer* s_instance;

    NotifyCorner m_corner = NotifyCorner::Default;
    NotifyMonitor m_monitor = NotifyMonitor::Primary;
    NotifyAnimation m_animation = NotifyAnimation::Auto;
    BoundedLogger* m_logger = nullptr;

    HWINEVENTHOOK m_createHook = nullptr;
    HWINEVENTHOOK m_showHook = nullptr;
    HWINEVENTHOOK m_hideHook = nullptr;
    HWINEVENTHOOK m_moveHook = nullptr;

    std::mutex m_animMutex;
    std::unordered_map<HWND, ToastAnimRecord> m_toasts;
    std::atomic<uint64_t> m_nextGen{ 1 };
    bool m_repositioning = false;
};

} // namespace fixtb
