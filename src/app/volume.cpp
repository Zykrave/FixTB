#include "volume.hpp"
#include "logger.hpp"

#include <cwchar>

namespace fixtb {

HHOOK TaskbarVolumeControl::s_hook = nullptr;
BoundedLogger* TaskbarVolumeControl::s_logger = nullptr;

TaskbarVolumeControl::~TaskbarVolumeControl() {
    SetEnabled(false, nullptr);
}

bool TaskbarVolumeControl::SetEnabled(bool enabled, BoundedLogger* logger) {
    if (logger) {
        s_logger = logger;
    }

    if (enabled) {
        if (m_hook) {
            return true;
        }
        m_hook = SetWindowsHookExW(WH_MOUSE_LL, &TaskbarVolumeControl::MouseProc, GetModuleHandleW(nullptr), 0);
        s_hook = m_hook;
        if (s_logger) {
            s_logger->Log(L"TaskbarVolumeControl enabled (%s)", m_hook ? L"hook ok" : L"hook failed");
        }
        return m_hook != nullptr;
    }

    if (m_hook) {
        UnhookWindowsHookEx(m_hook);
        m_hook = nullptr;
        s_hook = nullptr;
        if (s_logger) {
            s_logger->Log(L"TaskbarVolumeControl disabled");
        }
    }
    return true;
}

namespace {

struct TaskbarHitTest {
    POINT pt{};
    bool hit = false;
};

BOOL CALLBACK EnumTaskbarsForHitProc(HWND hwnd, LPARAM lParam) {
    auto* test = reinterpret_cast<TaskbarHitTest*>(lParam);
    wchar_t cls[64]{};
    if (GetClassNameW(hwnd, cls, _countof(cls)) <= 0) {
        return TRUE;
    }
    if (wcscmp(cls, L"Shell_TrayWnd") == 0 || wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0) {
        RECT rc{};
        if (GetWindowRect(hwnd, &rc) && PtInRect(&rc, test->pt)) {
            test->hit = true;
            return FALSE;
        }
    }
    return TRUE;
}

} // namespace

bool TaskbarVolumeControl::IsPointOverTaskbar(POINT pt) {
    TaskbarHitTest test{ pt, false };
    EnumWindows(EnumTaskbarsForHitProc, reinterpret_cast<LPARAM>(&test));
    return test.hit;
}

void TaskbarVolumeControl::AdjustMasterVolume(int wheelDelta) {
    if (wheelDelta == 0) {
        return;
    }

    // Use native Windows media volume keys so Windows handles the step size
    // and displays the native volume flyout OSD.
    const WORD vk = (wheelDelta > 0) ? VK_VOLUME_UP : VK_VOLUME_DOWN;

    INPUT inputs[2]{};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = vk;
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = vk;
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;

    SendInput(2, inputs, sizeof(INPUT));
}

LRESULT CALLBACK TaskbarVolumeControl::MouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && wParam == WM_MOUSEWHEEL && lParam != 0) {
        const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
        if (IsPointOverTaskbar(info->pt)) {
            const int delta = static_cast<short>(HIWORD(info->mouseData));
            AdjustMasterVolume(delta);
            return 1; // Consume wheel event over taskbar
        }
    }
    return CallNextHookEx(s_hook, nCode, wParam, lParam);
}

} // namespace fixtb
