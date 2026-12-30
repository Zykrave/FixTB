#pragma once

#include "settings.hpp"
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <functional>
#include <string>
#include <vector>

namespace fixtb {

enum class SettingsPage : uint32_t {
    Appearance = 0,
    Behavior   = 1,
    Extras     = 2,
    About      = 3
};

struct SettingsWindowCallbacks {
    // Applies live in-memory preview without writing settings.ini to disk.
    std::function<void(const AppSettings& draft)> onPreview;
    // Persists settings immediately (used by toggles/pickers/debounced sliders).
    std::function<void(const AppSettings& draft)> onSave;
    // Commits settings to disk (and updates HKCU Run if changed) on OK.
    std::function<void(const AppSettings& committed)> onCommit;
    // Restores snapshot settings in memory (no disk write) on Cancel / Close.
    std::function<void(const AppSettings& snapshot)> onRevert;
    // Immediately resets crash guard (persisted to disk; not undone by Cancel).
    std::function<void()> onResetCrashGuard;
};

class SettingsWindow {
public:
    SettingsWindow() = default;
    ~SettingsWindow();

    bool IsOpen() const { return m_hwnd != nullptr; }
    HWND GetHwnd() const { return m_hwnd; }

    void Open(HINSTANCE hInstance, HWND ownerHwnd, const AppSettings& current, SettingsWindowCallbacks callbacks);
    void CloseWithoutSaving();
    void SyncFromTray(const AppSettings& current);
    void RefreshFromSettings(const AppSettings& current) { SyncFromTray(current); }
    void SyncCrashGuardReset();

private:
    enum class ControlKind : uint8_t {
        NavItem,
        ModeCard,
        Slider,
        ColorPicker,
        Dropdown,
        Toggle,
        Button,
        LinkButton
    };

    enum ControlId : uint32_t {
        kCtrlNavAppearance = 1,
        kCtrlNavBehavior,
        kCtrlNavExtras,
        kCtrlNavAbout,

        kCtrlCardNormal = 10,
        kCtrlCardClear,
        kCtrlCardAcrylic,
        kCtrlCardSolid,

        kCtrlNormalOpacity = 20,
        kCtrlNormalBlur,
        kCtrlNormalColor,
        kCtrlNormalNoColor,
        kCtrlMaxMode = 30,
        kCtrlMaxCardUseSame,
        kCtrlMaxCardNormal,
        kCtrlMaxCardClear,
        kCtrlMaxCardAcrylic,
        kCtrlMaxCardSolid,
        kCtrlMaxOpacity,
        kCtrlMaxBlur,
        kCtrlMaxColor,
        kCtrlMaxNoColor,

        kCtrlStartWithWindows = 40,
        kCtrlEnableLogging,
        kCtrlResetCrashGuard,

        kCtrlVolumeControl = 50,
        kCtrlDockAnimation,
        kCtrlDockScale,
        kCtrlShakeToFindCursor,
        kCtrlShakeBallSize,
        kCtrlShakeBallColor,
        kCtrlShakeTriggerMs,
        kCtrlShakeHoldMs,

        kCtrlOpenDataFolder = 60,
        kCtrlOpenRepo,
        kCtrlCheckForUpdates,

        kCtrlOk = 90,
        kCtrlCancel
    };

    struct ControlRect {
        ControlId id = kCtrlNavAppearance;
        ControlKind kind = ControlKind::Button;
        D2D1_RECT_F rect{}; // logical DIPs (content coords for scrollable controls)
        bool scrollable = false;
        bool enabled = true;
        std::wstring accessibleName;
        std::wstring accessibleValue;
        int role = 0; // MSAA ROLE_SYSTEM_*
    };

    struct DropdownState {
        bool open = false;
        ControlId target = kCtrlMaxMode;
        D2D1_RECT_F anchor{};
        std::vector<std::wstring> items;
        int selectedIndex = 0;
        int hoverIndex = -1;
    };

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    bool CreateGraphicsResources();
    void ReleaseGraphicsResources();
    bool CreateRenderTarget();
    void DiscardRenderTarget();
    ID2D1Bitmap* LoadPngResourceBitmap(UINT resourceId);
    ID2D1Bitmap* LoadIconResourceBitmap(UINT resourceId, UINT sizePx);

    void UpdateDpi(UINT dpi);
    float DipToPx(float dip) const { return dip * (static_cast<float>(m_dpi) / 96.0f); }
    float PxToDip(int px) const { return static_cast<float>(px) * (96.0f / static_cast<float>(m_dpi)); }

    void RebuildLayout();
    void ClampScroll();
    void EnsureFocusVisible();
    void Render();
    void DrawSidebar(float width, float height);
    void DrawHeader(float contentX, float contentW);
    void DrawContent(float contentX, float contentY, float contentW, float contentH);
    void DrawFooter(float width, float height);
    void DrawDropdownOverlay();

    void DrawNavIcon(SettingsPage page, float cx, float cy, const D2D1_COLOR_F& color);
    void DrawPreviewCard(const ControlRect& ctrl, TaskbarMode mode, const wchar_t* label, bool selected,
                         uint8_t r, uint8_t g, uint8_t b, uint8_t a, bool noColor, bool isUseSame = false);
    void DrawSliderRow(const ControlRect& ctrl, const wchar_t* label, uint8_t value, bool enabled, bool focused);
    void DrawColorRow(const ControlRect& ctrl, const wchar_t* label, uint8_t r, uint8_t g, uint8_t b, bool noColor, bool enabled, bool focused);
    void DrawDropdownRow(const ControlRect& ctrl, const wchar_t* label, const std::wstring& valueText, bool enabled, bool focused);
    void DrawToggleRow(const ControlRect& ctrl, const wchar_t* label, const wchar_t* subtitle, bool on, bool enabled, bool focused);
    void DrawButton(const ControlRect& ctrl, const wchar_t* label, bool accent, bool enabled, bool focused);

    const ControlRect* HitTest(float dipX, float dipY) const;
    void ActivateControl(ControlId id);
    void OpenDropdown(const ControlRect& ctrl);
    void SelectDropdownItem(int index);
    void UpdateSliderFromX(ControlId id, float dipX);
    void MoveFocus(int delta);
    void NotifyAccessibilityFocus();
    LRESULT HandleGetObject(WPARAM wParam, LPARAM lParam);

    static constexpr UINT_PTR kSliderSaveTimerId = 0x46544253u; // "FTBS"
    static constexpr UINT kSliderSaveDebounceMs = 250u;

    void EmitPreview();
    void SaveImmediately();
    void ScheduleDebouncedSave();
    void FlushPendingSave();
    void DoCommitAndClose();
    void DoCancelAndClose();
    static std::wstring GetWindowsBuildLabel();

    HWND m_hwnd = nullptr;
    HINSTANCE m_hInstance = nullptr;
    UINT m_dpi = 96;

    SettingsPage m_page = SettingsPage::Appearance;
    AppSettings m_snapshot{};
    AppSettings m_draft{};
    SettingsWindowCallbacks m_callbacks{};

    std::vector<ControlRect> m_controls;
    ControlId m_focusId = kCtrlCardNormal;
    ControlId m_hoverId = static_cast<ControlId>(0);
    ControlId m_draggingSlider = static_cast<ControlId>(0);
    bool m_showFocusRect = false;

    float m_scrollY = 0.0f;
    float m_contentHeight = 0.0f;
    DropdownState m_dropdown{};
    bool m_closing = false;
    bool m_savePending = false;

    // Direct2D / DirectWrite / WIC resources (created on open, released on close)
    ID2D1Factory* m_d2dFactory = nullptr;
    ID2D1HwndRenderTarget* m_rt = nullptr;
    IDWriteFactory* m_dwriteFactory = nullptr;
    IWICImagingFactory* m_wicFactory = nullptr;

    IDWriteTextFormat* m_fmtTitle = nullptr;
    IDWriteTextFormat* m_fmtSection = nullptr;
    IDWriteTextFormat* m_fmtBody = nullptr;
    IDWriteTextFormat* m_fmtBodyBold = nullptr;
    IDWriteTextFormat* m_fmtSmall = nullptr;
    IDWriteTextFormat* m_fmtButton = nullptr;

    ID2D1SolidColorBrush* m_brush = nullptr;

    ID2D1Bitmap* m_bmpLogo = nullptr;
    ID2D1Bitmap* m_bmpBrushSidebar = nullptr;
    ID2D1Bitmap* m_bmpBrushTitle = nullptr;
    ID2D1Bitmap* m_bmpBrushOk = nullptr;
    ID2D1Bitmap* m_bmpMountainsLeft = nullptr;
    ID2D1Bitmap* m_bmpMountainsRight = nullptr;
};

} // namespace fixtb
