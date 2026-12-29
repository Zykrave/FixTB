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

    AppendMenuW(menu, MF_STRING, kCmdModeNormal,  L"Normal");
    AppendMenuW(menu, MF_STRING, kCmdModeClear,   L"Clear");
    AppendMenuW(menu, MF_STRING, kCmdModeAcrylic, L"Acrylic");
    AppendMenuW(menu, MF_STRING, kCmdModeSolid,   L"Solid Color");

    UINT checkedMode = kCmdModeNormal;
    switch (settings.normalStyle.mode) {
    case TaskbarMode::Normal:  checkedMode = kCmdModeNormal;  break;
    case TaskbarMode::Clear:   checkedMode = kCmdModeClear;   break;
    case TaskbarMode::Acrylic: checkedMode = kCmdModeAcrylic; break;
    case TaskbarMode::Solid:   checkedMode = kCmdModeSolid;   break;
    }
    CheckMenuRadioItem(menu, kCmdModeNormal, kCmdModeSolid, checkedMode, MF_BYCOMMAND);

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    const bool normalGlass = (settings.normalStyle.mode == TaskbarMode::Acrylic && settings.normalStyle.noColor != 0);
    AppendMenuW(menu,
                MF_STRING | (normalGlass ? MF_GRAYED : 0),
                kCmdPickColor,
                normalGlass ? L"Pick Color... (Glass)" : L"Pick Color...");

    HMENU opacityMenu = CreatePopupMenu();
    if (opacityMenu) {
        AppendMenuW(opacityMenu, MF_STRING, kCmdOpacity100, L"100%");
        AppendMenuW(opacityMenu, MF_STRING, kCmdOpacity85,  L"85%");
        AppendMenuW(opacityMenu, MF_STRING, kCmdOpacity70,  L"70%");
        AppendMenuW(opacityMenu, MF_STRING, kCmdOpacity50,  L"50%");
        AppendMenuW(opacityMenu, MF_STRING, kCmdOpacity30,  L"30%");
        AppendMenuW(opacityMenu, MF_STRING, kCmdOpacity15,  L"15%");

        UINT checkedOp = kCmdOpacity85;
        if (settings.normalStyle.a >= 242) checkedOp = kCmdOpacity100;
        else if (settings.normalStyle.a >= 200) checkedOp = kCmdOpacity85;
        else if (settings.normalStyle.a >= 155) checkedOp = kCmdOpacity70;
        else if (settings.normalStyle.a >= 105) checkedOp = kCmdOpacity50;
        else if (settings.normalStyle.a >= 60)  checkedOp = kCmdOpacity30;
        else checkedOp = kCmdOpacity15;

        CheckMenuRadioItem(opacityMenu, kCmdOpacity100, kCmdOpacity15, checkedOp, MF_BYCOMMAND);
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(opacityMenu), L"Opacity");
    }

    HMENU maxMenu = CreatePopupMenu();
    if (maxMenu) {
        AppendMenuW(maxMenu, MF_STRING, kCmdMaxUseSame, L"Use Same");
        AppendMenuW(maxMenu, MF_STRING, kCmdMaxNormal,  L"Normal");
        AppendMenuW(maxMenu, MF_STRING, kCmdMaxClear,   L"Clear");
        AppendMenuW(maxMenu, MF_STRING, kCmdMaxAcrylic, L"Acrylic");
        AppendMenuW(maxMenu, MF_STRING, kCmdMaxSolid,   L"Solid Color");

        UINT checkedMax = kCmdMaxUseSame + static_cast<UINT>(settings.maximizedMode);
        CheckMenuRadioItem(maxMenu, kCmdMaxUseSame, kCmdMaxSolid, checkedMax, MF_BYCOMMAND);

        AppendMenuW(maxMenu, MF_SEPARATOR, 0, nullptr);
        const bool maxGlass = (settings.maximizedMode == MaximizedMode::Acrylic && settings.maximizedNoColor);
        AppendMenuW(maxMenu,
                    MF_STRING | (maxGlass ? MF_GRAYED : 0),
                    kCmdMaxPickColor,
                    maxGlass ? L"Pick Color... (Glass)" : L"Pick Color...");

        HMENU maxOpacityMenu = CreatePopupMenu();
        if (maxOpacityMenu) {
            AppendMenuW(maxOpacityMenu, MF_STRING, kCmdMaxOpacity100, L"100%");
            AppendMenuW(maxOpacityMenu, MF_STRING, kCmdMaxOpacity85,  L"85%");
            AppendMenuW(maxOpacityMenu, MF_STRING, kCmdMaxOpacity70,  L"70%");
            AppendMenuW(maxOpacityMenu, MF_STRING, kCmdMaxOpacity50,  L"50%");
            AppendMenuW(maxOpacityMenu, MF_STRING, kCmdMaxOpacity30,  L"30%");
            AppendMenuW(maxOpacityMenu, MF_STRING, kCmdMaxOpacity15,  L"15%");

            UINT checkedMaxOp = kCmdMaxOpacity85;
            if (settings.maximizedOpacity >= 242) checkedMaxOp = kCmdMaxOpacity100;
            else if (settings.maximizedOpacity >= 200) checkedMaxOp = kCmdMaxOpacity85;
            else if (settings.maximizedOpacity >= 155) checkedMaxOp = kCmdMaxOpacity70;
            else if (settings.maximizedOpacity >= 105) checkedMaxOp = kCmdMaxOpacity50;
            else if (settings.maximizedOpacity >= 60)  checkedMaxOp = kCmdMaxOpacity30;
            else checkedMaxOp = kCmdMaxOpacity15;

            CheckMenuRadioItem(maxOpacityMenu, kCmdMaxOpacity100, kCmdMaxOpacity15, checkedMaxOp, MF_BYCOMMAND);
            AppendMenuW(maxMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(maxOpacityMenu), L"Opacity");
        }

        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(maxMenu), L"When Maximized");
    }

    HMENU extrasMenu = CreatePopupMenu();
    if (extrasMenu) {
        AppendMenuW(extrasMenu, MF_STRING | (settings.volumeControlEnabled ? MF_CHECKED : MF_UNCHECKED),
                    kCmdVolumeControlToggle, L"Taskbar Volume Control");
        AppendMenuW(extrasMenu, MF_STRING | (settings.dockAnimationEnabled ? MF_CHECKED : MF_UNCHECKED),
                    kCmdDockAnimToggle, L"Dock Hover Animation");

        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(extrasMenu), L"Extras");
    }

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (settings.startWithWindows ? MF_CHECKED : MF_UNCHECKED),
                kCmdStartWithWindows, L"Start with Windows");
    AppendMenuW(menu, MF_STRING | (settings.enableLogging ? MF_CHECKED : MF_UNCHECKED),
                kCmdToggleLogging, L"Enable Logging");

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
