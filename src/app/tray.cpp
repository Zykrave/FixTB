#include "tray.hpp"
#include "resource.h"

#include <commdlg.h>
#include <cwchar>

namespace fixtb {
namespace {

enum class PreferredAppMode : int {
    Default = 0,
    AllowDark = 1,
    ForceDark = 2,
    ForceLight = 3,
    Max = 4
};

using SetPreferredAppModeFn = PreferredAppMode(WINAPI*)(PreferredAppMode);
using AllowDarkModeForWindowFn = bool(WINAPI*)(HWND, bool);
using FlushMenuThemesFn = void(WINAPI*)();

void EnableDarkMenusForWindow(HWND hwnd) {
    static HMODULE uxtheme = LoadLibraryW(L"uxtheme.dll");
    if (!uxtheme) {
        return;
    }
    static auto setPreferredAppMode = reinterpret_cast<SetPreferredAppModeFn>(
        GetProcAddress(uxtheme, MAKEINTRESOURCEA(135)));
    static auto allowDarkModeForWindow = reinterpret_cast<AllowDarkModeForWindowFn>(
        GetProcAddress(uxtheme, MAKEINTRESOURCEA(133)));
    static auto flushMenuThemes = reinterpret_cast<FlushMenuThemesFn>(
        GetProcAddress(uxtheme, MAKEINTRESOURCEA(136)));

    static bool initialized = false;
    if (!initialized) {
        if (setPreferredAppMode) {
            setPreferredAppMode(PreferredAppMode::AllowDark);
        }
        initialized = true;
    }
    if (hwnd && allowDarkModeForWindow) {
        allowDarkModeForWindow(hwnd, true);
    }
    if (flushMenuThemes) {
        flushMenuThemes();
    }
}

} // namespace

TrayIcon::~TrayIcon() {
    Destroy();
}

bool TrayIcon::Create(HWND ownerHwnd, const wchar_t* tooltip) {
    Destroy();
    EnableDarkMenusForWindow(ownerHwnd);

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    HICON icon = static_cast<HICON>(LoadImageW(
        hInst,
        MAKEINTRESOURCEW(IDI_TRAY_ICON),
        IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),
        GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR));
    if (!icon) {
        icon = LoadIconW(nullptr, IDI_APPLICATION);
    }

    m_nid = {};
    m_nid.cbSize = sizeof(NOTIFYICONDATAW);
    m_nid.hWnd = ownerHwnd;
    m_nid.uID = kTrayIconId;
    m_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    m_nid.uCallbackMessage = kTrayCallbackMsg;
    m_nid.hIcon = icon;
    if (tooltip) {
        wcsncpy_s(m_nid.szTip, _countof(m_nid.szTip), tooltip, _TRUNCATE);
    }

    m_created = Shell_NotifyIconW(NIM_ADD, &m_nid) != FALSE;
    return m_created;
}

void TrayIcon::Destroy() {
    if (m_created) {
        Shell_NotifyIconW(NIM_DELETE, &m_nid);
        m_created = false;
    }
}

void TrayIcon::UpdateTooltip(const wchar_t* tooltip) {
    if (!m_created || !tooltip) {
        return;
    }
    m_nid.uFlags = NIF_TIP;
    wcsncpy_s(m_nid.szTip, _countof(m_nid.szTip), tooltip, _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &m_nid);
}

void TrayIcon::ShowBalloon(const wchar_t* title, const wchar_t* text, DWORD flags) {
    if (!m_created) {
        return;
    }
    m_nid.uFlags = NIF_INFO;
    m_nid.dwInfoFlags = flags;
    wcsncpy_s(m_nid.szInfoTitle, _countof(m_nid.szInfoTitle), title ? title : L"FixTB", _TRUNCATE);
    wcsncpy_s(m_nid.szInfo, _countof(m_nid.szInfo), text ? text : L"", _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &m_nid);
}

void TrayIcon::ShowContextMenu(HWND ownerHwnd, const AppSettings& settings) {
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }

    AppendMenuW(menu, MF_STRING, kCmdOpenSettings, L"Settings");
    SetMenuDefaultItem(menu, kCmdOpenSettings, FALSE);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    auto transparencyPctFromAlpha = [](uint8_t a) -> int {
        return 100 - ((static_cast<int>(a) * 100 + 127) / 255);
    };
    auto nearestTransCmd = [&](uint8_t a, UINT baseCmd) -> UINT {
        const int pct = transparencyPctFromAlpha(a);
        if (pct < 10)  return baseCmd + 0; // 0%
        if (pct < 30)  return baseCmd + 1; // 20%
        if (pct < 50)  return baseCmd + 2; // 40%
        if (pct < 70)  return baseCmd + 3; // 60%
        if (pct < 90)  return baseCmd + 4; // 80%
        return baseCmd + 5;                // 100%
    };
    auto nearestBlurCmd = [](uint8_t blur, UINT baseCmd) -> UINT {
        if (blur < 13) return baseCmd + 0; // 0%
        if (blur < 38) return baseCmd + 1; // 25%
        if (blur < 63) return baseCmd + 2; // 50%
        if (blur < 88) return baseCmd + 3; // 75%
        return baseCmd + 4;                // 100%
    };

    // When Minimized submenu (symmetric with When Maximized)
    HMENU minMenu = CreatePopupMenu();
    if (minMenu) {
        AppendMenuW(minMenu, MF_STRING, kCmdModeNormal,  L"Normal");
        AppendMenuW(minMenu, MF_STRING, kCmdModeAcrylic, L"Acrylic");

        const UINT checkedMode = (settings.normalStyle.mode == TaskbarMode::Acrylic)
            ? kCmdModeAcrylic
            : kCmdModeNormal;
        CheckMenuRadioItem(minMenu, kCmdModeNormal, kCmdModeAcrylic, checkedMode, MF_BYCOMMAND);

        AppendMenuW(minMenu, MF_SEPARATOR, 0, nullptr);
        const bool normalIsAcrylic = (settings.normalStyle.mode == TaskbarMode::Acrylic);
        const bool normalGlass = normalIsAcrylic && (settings.normalStyle.noColor != 0);

        HMENU transMenu = CreatePopupMenu();
        if (transMenu) {
            AppendMenuW(transMenu, MF_STRING, kCmdTrans0,   L"0%");
            AppendMenuW(transMenu, MF_STRING, kCmdTrans20,  L"20%");
            AppendMenuW(transMenu, MF_STRING, kCmdTrans40,  L"40%");
            AppendMenuW(transMenu, MF_STRING, kCmdTrans60,  L"60%");
            AppendMenuW(transMenu, MF_STRING, kCmdTrans80,  L"80%");
            AppendMenuW(transMenu, MF_STRING, kCmdTrans100, L"100%");
            CheckMenuRadioItem(transMenu, kCmdTrans0, kCmdTrans100,
                               nearestTransCmd(settings.normalStyle.a, kCmdTrans0), MF_BYCOMMAND);
            AppendMenuW(minMenu, MF_POPUP | (normalIsAcrylic ? 0 : MF_GRAYED),
                        reinterpret_cast<UINT_PTR>(transMenu), L"Transparency");
        }

        HMENU blurMenu = CreatePopupMenu();
        if (blurMenu) {
            AppendMenuW(blurMenu, MF_STRING, kCmdBlur0,   L"0%");
            AppendMenuW(blurMenu, MF_STRING, kCmdBlur25,  L"25%");
            AppendMenuW(blurMenu, MF_STRING, kCmdBlur50,  L"50%");
            AppendMenuW(blurMenu, MF_STRING, kCmdBlur75,  L"75%");
            AppendMenuW(blurMenu, MF_STRING, kCmdBlur100, L"100%");
            CheckMenuRadioItem(blurMenu, kCmdBlur0, kCmdBlur100,
                               nearestBlurCmd(settings.normalStyle.blur, kCmdBlur0), MF_BYCOMMAND);
            AppendMenuW(minMenu, MF_POPUP | (normalIsAcrylic ? 0 : MF_GRAYED),
                        reinterpret_cast<UINT_PTR>(blurMenu), L"Blur");
        }

        AppendMenuW(minMenu,
                    MF_STRING | (normalGlass ? MF_CHECKED : MF_UNCHECKED) | (normalIsAcrylic ? 0 : MF_GRAYED),
                    kCmdNoColorToggle, L"No color (Glass)");
        AppendMenuW(minMenu,
                    MF_STRING | ((normalIsAcrylic && !normalGlass) ? 0 : MF_GRAYED),
                    kCmdPickColor, L"Pick Color...");

        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(minMenu), L"When Minimized");
    }

    // When Maximized submenu (1:1 with Settings UI: Same as Desktop, Normal, Acrylic)
    HMENU maxMenu = CreatePopupMenu();
    if (maxMenu) {
        AppendMenuW(maxMenu, MF_STRING, kCmdMaxUseSame, L"Same as Desktop");
        AppendMenuW(maxMenu, MF_STRING, kCmdMaxNormal,  L"Normal");
        AppendMenuW(maxMenu, MF_STRING, kCmdMaxAcrylic, L"Acrylic");

        UINT checkedMax = kCmdMaxUseSame;
        if (settings.maximizedMode == MaximizedMode::Normal)       checkedMax = kCmdMaxNormal;
        else if (settings.maximizedMode == MaximizedMode::Acrylic) checkedMax = kCmdMaxAcrylic;
        CheckMenuRadioItem(maxMenu, kCmdMaxUseSame, kCmdMaxAcrylic, checkedMax, MF_BYCOMMAND);

        AppendMenuW(maxMenu, MF_SEPARATOR, 0, nullptr);
        const bool maxIsAcrylic = (settings.maximizedMode == MaximizedMode::Acrylic);
        const bool maxGlass = maxIsAcrylic && settings.maximizedNoColor;

        HMENU maxTransMenu = CreatePopupMenu();
        if (maxTransMenu) {
            AppendMenuW(maxTransMenu, MF_STRING, kCmdMaxTrans0,   L"0%");
            AppendMenuW(maxTransMenu, MF_STRING, kCmdMaxTrans20,  L"20%");
            AppendMenuW(maxTransMenu, MF_STRING, kCmdMaxTrans40,  L"40%");
            AppendMenuW(maxTransMenu, MF_STRING, kCmdMaxTrans60,  L"60%");
            AppendMenuW(maxTransMenu, MF_STRING, kCmdMaxTrans80,  L"80%");
            AppendMenuW(maxTransMenu, MF_STRING, kCmdMaxTrans100, L"100%");
            CheckMenuRadioItem(maxTransMenu, kCmdMaxTrans0, kCmdMaxTrans100,
                               nearestTransCmd(settings.maximizedOpacity, kCmdMaxTrans0), MF_BYCOMMAND);
            AppendMenuW(maxMenu, MF_POPUP | (maxIsAcrylic ? 0 : MF_GRAYED),
                        reinterpret_cast<UINT_PTR>(maxTransMenu), L"Transparency");
        }

        HMENU maxBlurMenu = CreatePopupMenu();
        if (maxBlurMenu) {
            AppendMenuW(maxBlurMenu, MF_STRING, kCmdMaxBlur0,   L"0%");
            AppendMenuW(maxBlurMenu, MF_STRING, kCmdMaxBlur25,  L"25%");
            AppendMenuW(maxBlurMenu, MF_STRING, kCmdMaxBlur50,  L"50%");
            AppendMenuW(maxBlurMenu, MF_STRING, kCmdMaxBlur75,  L"75%");
            AppendMenuW(maxBlurMenu, MF_STRING, kCmdMaxBlur100, L"100%");
            CheckMenuRadioItem(maxBlurMenu, kCmdMaxBlur0, kCmdMaxBlur100,
                               nearestBlurCmd(settings.maximizedBlur, kCmdMaxBlur0), MF_BYCOMMAND);
            AppendMenuW(maxMenu, MF_POPUP | (maxIsAcrylic ? 0 : MF_GRAYED),
                        reinterpret_cast<UINT_PTR>(maxBlurMenu), L"Blur");
        }

        AppendMenuW(maxMenu,
                    MF_STRING | (maxGlass ? MF_CHECKED : MF_UNCHECKED) | (maxIsAcrylic ? 0 : MF_GRAYED),
                    kCmdMaxNoColorToggle, L"No color (Glass)");
        AppendMenuW(maxMenu,
                    MF_STRING | ((maxIsAcrylic && !maxGlass) ? 0 : MF_GRAYED),
                    kCmdMaxPickColor, L"Pick Color...");

        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(maxMenu), L"When Maximized");
    }

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    HMENU extrasMenu = CreatePopupMenu();
    if (extrasMenu) {
        AppendMenuW(extrasMenu, MF_STRING | (settings.volumeControlEnabled ? MF_CHECKED : MF_UNCHECKED),
                    kCmdVolumeControlToggle, L"Taskbar Volume Control");
        AppendMenuW(extrasMenu, MF_STRING | (settings.dockAnimationEnabled ? MF_CHECKED : MF_UNCHECKED),
                    kCmdDockAnimToggle, L"Dock Hover Animation");
        AppendMenuW(extrasMenu, MF_STRING | (settings.shakeToFindCursor ? MF_CHECKED : MF_UNCHECKED),
                    kCmdShakeToFindCursorToggle, L"Shake to find cursor (Experimental)");

        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(extrasMenu), L"Extras");
    }

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (settings.startWithWindows ? MF_CHECKED : MF_UNCHECKED),
                kCmdStartWithWindows, L"Start with Windows");
    AppendMenuW(menu, MF_STRING | (settings.enableLogging ? MF_CHECKED : MF_UNCHECKED),
                kCmdToggleLogging, L"Enable Logging");
    AppendMenuW(menu, MF_STRING | (settings.checkForUpdates ? MF_CHECKED : MF_UNCHECKED),
                kCmdCheckForUpdatesToggle, L"Check for updates weekly");

    if (settings.crashGuardTripped || settings.crashCount > 0) {
        wchar_t label[64]{};
        if (settings.crashGuardTripped) {
            wcscpy_s(label, _countof(label), L"Reset Crash Guard (Tripped)");
        } else {
            _snwprintf_s(label, _countof(label), _TRUNCATE, L"Reset Crash Guard (%u/3)", settings.crashCount);
        }
        AppendMenuW(menu, MF_STRING, kCmdResetCrashGuard, label);
    }

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdRestart, L"Restart FixTB");
    AppendMenuW(menu, MF_STRING, kCmdExit, L"Exit");

    POINT pt{};
    GetCursorPos(&pt);
    EnableDarkMenusForWindow(ownerHwnd);
    SetForegroundWindow(ownerHwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, ownerHwnd, nullptr);
    PostMessageW(ownerHwnd, WM_NULL, 0, 0);

    DestroyMenu(menu);
}

bool TrayIcon::PickColor(HWND ownerHwnd, uint8_t& r, uint8_t& g, uint8_t& b) {
    static COLORREF customColors[16]{};

    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = ownerHwnd;
    cc.lpCustColors = customColors;
    cc.rgbResult = RGB(r, g, b);
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;

    if (!ChooseColorW(&cc)) {
        return false;
    }

    r = GetRValue(cc.rgbResult);
    g = GetGValue(cc.rgbResult);
    b = GetBValue(cc.rgbResult);
    return true;
}

} // namespace fixtb
