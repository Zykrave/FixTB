#include "tray.hpp"
#include "resource.h"

#include <commdlg.h>
#include <cwchar>

namespace fixtb {

TrayIcon::~TrayIcon() {
    Destroy();
}

bool TrayIcon::Create(HWND ownerHwnd, const wchar_t* tooltip) {
    Destroy();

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
    AppendMenuW(menu, MF_STRING, kCmdPickColor, L"Pick Color...");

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
        AppendMenuW(maxMenu, MF_STRING, kCmdMaxPickColor, L"Pick Color...");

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

        HMENU notifyMenu = CreatePopupMenu();
        if (notifyMenu) {
            AppendMenuW(notifyMenu, MF_STRING, kCmdNotifyDefault,     L"Default");
            AppendMenuW(notifyMenu, MF_STRING, kCmdNotifyTopLeft,     L"Top Left");
            AppendMenuW(notifyMenu, MF_STRING, kCmdNotifyTopRight,    L"Top Right");
            AppendMenuW(notifyMenu, MF_STRING, kCmdNotifyBottomLeft,  L"Bottom Left");
            AppendMenuW(notifyMenu, MF_STRING, kCmdNotifyBottomRight, L"Bottom Right");
            CheckMenuRadioItem(
                notifyMenu,
                kCmdNotifyDefault,
                kCmdNotifyBottomRight,
                kCmdNotifyDefault + static_cast<UINT>(settings.notifyCorner),
                MF_BYCOMMAND);

            AppendMenuW(notifyMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(notifyMenu, MF_STRING, kCmdNotifyMonPrimary, L"Primary Monitor");
            AppendMenuW(notifyMenu, MF_STRING, kCmdNotifyMonCursor,  L"Cursor Monitor");
            AppendMenuW(notifyMenu, MF_STRING, kCmdNotifyMonSecond,  L"Secondary Monitor");
            CheckMenuRadioItem(
                notifyMenu,
                kCmdNotifyMonPrimary,
                kCmdNotifyMonSecond,
                kCmdNotifyMonPrimary + static_cast<UINT>(settings.notifyMonitor),
                MF_BYCOMMAND);

            HMENU animMenu = CreatePopupMenu();
            if (animMenu) {
                AppendMenuW(animMenu, MF_STRING, kCmdNotifyAnimAuto,   L"Auto (Match Edge)");
                AppendMenuW(animMenu, MF_STRING, kCmdNotifyAnimNone,   L"None");
                AppendMenuW(animMenu, MF_STRING, kCmdNotifyAnimRight,  L"From Right");
                AppendMenuW(animMenu, MF_STRING, kCmdNotifyAnimLeft,   L"From Left");
                AppendMenuW(animMenu, MF_STRING, kCmdNotifyAnimTop,    L"From Top");
                AppendMenuW(animMenu, MF_STRING, kCmdNotifyAnimBottom, L"From Bottom");
                CheckMenuRadioItem(
                    animMenu,
                    kCmdNotifyAnimAuto,
                    kCmdNotifyAnimBottom,
                    kCmdNotifyAnimAuto + static_cast<UINT>(settings.notifyAnimation),
                    MF_BYCOMMAND);
                AppendMenuW(notifyMenu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(notifyMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(animMenu), L"Slide Animation");
            }

            AppendMenuW(extrasMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(notifyMenu), L"Notifications");
        }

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
