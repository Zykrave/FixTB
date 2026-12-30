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
    kCmdModeAcrylic = 1002,
    kCmdNoColorToggle = 1005,
    kCmdPickColor = 1006,

    kCmdTrans0 = 1100,
    kCmdTrans20,
    kCmdTrans40,
    kCmdTrans60,
    kCmdTrans80,
    kCmdTrans100,

    kCmdBlur0 = 1110,
    kCmdBlur25,
    kCmdBlur50,
    kCmdBlur75,
    kCmdBlur100,

    kCmdMaxUseSame = 1200,
    kCmdMaxNormal  = 1201,
    kCmdMaxAcrylic = 1202,
    kCmdMaxNoColorToggle = 1205,
    kCmdMaxPickColor = 1206,

    kCmdMaxTrans0 = 1210,
    kCmdMaxTrans20,
    kCmdMaxTrans40,
    kCmdMaxTrans60,
    kCmdMaxTrans80,
    kCmdMaxTrans100,

    kCmdMaxBlur0 = 1220,
    kCmdMaxBlur25,
    kCmdMaxBlur50,
    kCmdMaxBlur75,
    kCmdMaxBlur100,

    kCmdStartWithWindows = 1301,
    kCmdToggleLogging    = 1302,
    kCmdResetCrashGuard  = 1303,
    kCmdCheckForUpdatesToggle = 1304,

    // Extras
    kCmdVolumeControlToggle = 1500,
    kCmdDockAnimToggle   = 1520,
    kCmdShakeToFindCursorToggle = 1521,

    kCmdRestart          = 1399,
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
