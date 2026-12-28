#include "volume.hpp"
#include "logger.hpp"

#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <algorithm>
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

bool TaskbarVolumeControl::IsPointOverTaskbar(POINT pt) {
    HWND hwnd = WindowFromPoint(pt);
    if (!hwnd) {
        return false;
    }
    HWND root = GetAncestor(hwnd, GA_ROOT);
    if (!root) {
        root = hwnd;
    }

    wchar_t cls[64]{};
    if (GetClassNameW(root, cls, _countof(cls)) <= 0) {
        return false;
    }
    return wcscmp(cls, L"Shell_TrayWnd") == 0 ||
           wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0;
}

void TaskbarVolumeControl::AdjustMasterVolume(int wheelDelta) {
    if (wheelDelta == 0) {
        return;
    }

    IMMDeviceEnumerator* enumerator = nullptr;
    HRESULT hr = CoCreateInstance(
        __uuidof(MMDeviceEnumerator),
        nullptr,
        CLSCTX_INPROC_SERVER,
        __uuidof(IMMDeviceEnumerator),
        reinterpret_cast<void**>(&enumerator));
    if (FAILED(hr) || !enumerator) {
        return;
    }

    IMMDevice* device = nullptr;
    hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
    if (SUCCEEDED(hr) && device) {
        IAudioEndpointVolume* endpoint = nullptr;
        hr = device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**>(&endpoint));
        if (SUCCEEDED(hr) && endpoint) {
            float level = 0.0f;
            if (SUCCEEDED(endpoint->GetMasterVolumeLevelScalar(&level))) {
                const float notches = static_cast<float>(wheelDelta) / static_cast<float>(WHEEL_DELTA);
                const float next = std::clamp(level + notches * 0.02f, 0.0f, 1.0f);
                endpoint->SetMasterVolumeLevelScalar(next, nullptr);
                if (next > 0.0f) {
                    BOOL muted = FALSE;
                    if (SUCCEEDED(endpoint->GetMute(&muted)) && muted) {
                        endpoint->SetMute(FALSE, nullptr);
                    }
                }
            }
            endpoint->Release();
        }
        device->Release();
    }
    enumerator->Release();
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
