#pragma once

#include "settings.hpp"
#include <windows.h>
#include <shellapi.h>

namespace fixtb {

inline constexpr UINT kTrayCallbackMsg = WM_APP + 1;
inline constexpr UINT kTrayIconId      = 1;

enum MenuCommandId : UINT {
    kCmdOpenSettings = 1000,

    kCmdModeNormal = 1001,
    kCmdModeClear,
    kCmdModeAcrylic,
    kCmdModeSolid,
    kCmdPickColor,

    kCmdOpacity100 = 1100,
    kCmdOpacity85  = 1101,
    kCmdOpacity70  = 1102,
    kCmdOpacity50  = 1103,
    kCmdOpacity30  = 1104,
    kCmdOpacity15  = 1105,

    kCmdMaxUseSame = 1200,
    kCmdMaxNormal  = 1201,
    kCmdMaxClear   = 1202,
    kCmdMaxAcrylic = 1203,
    kCmdMaxSolid   = 1204,
    kCmdMaxPickColor = 1205,

    kCmdMaxOpacity100 = 1210,
    kCmdMaxOpacity85  = 1211,
    kCmdMaxOpacity70  = 1212,
    kCmdMaxOpacity50  = 1213,
    kCmdMaxOpacity30  = 1214,
    kCmdMaxOpacity15  = 1215,

    kCmdStartWithWindows = 1301,
    kCmdToggleLogging    = 1302,
    kCmdResetCrashGuard  = 1303,

    // Extras (2, 6, 7, 9)
    kCmdVolumeControlToggle = 1500,

    kCmdDockAnimToggle   = 1520,

    kCmdNotifyDefault     = 1530,
    kCmdNotifyTopLeft     = 1531,
    kCmdNotifyTopRight    = 1532,
    kCmdNotifyBottomLeft  = 1533,
    kCmdNotifyBottomRight = 1534,
    kCmdNotifyMonPrimary  = 1540,
    kCmdNotifyMonCursor   = 1541,
    kCmdNotifyMonSecond   = 1542,
    kCmdNotifyAnimAuto    = 1550,
    kCmdNotifyAnimNone    = 1551,
    kCmdNotifyAnimRight   = 1552,
    kCmdNotifyAnimLeft    = 1553,
    kCmdNotifyAnimTop     = 1554,
    kCmdNotifyAnimBottom  = 1555,

    kCmdExit             = 1400
};

class TrayIcon {
public:
    TrayIcon() = default;
    ~TrayIcon();

    bool Create(HWND ownerHwnd, const wchar_t* tooltip);
    void Destroy();
    void UpdateTooltip(const wchar_t* tooltip);
    void ShowBalloon(const wchar_t* title, const wchar_t* text, DWORD flags = NIIF_INFO);
    void ShowContextMenu(HWND ownerHwnd, const AppSettings& settings);

    static bool PickColor(HWND ownerHwnd, uint8_t& r, uint8_t& g, uint8_t& b);

private:
    NOTIFYICONDATAW m_nid{};
    bool m_created = false;
};

} // namespace fixtb
