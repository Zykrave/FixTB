#pragma once

#include "ipc_protocol.hpp"
#include "logger.hpp"

#include <windows.h>
#include <xamlom.h>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#ifdef GetCurrentTime
#undef GetCurrentTime
#endif

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Media.h>

namespace fixtb {

enum class ElementRole : uint8_t {
    Unknown = 0,
    BackgroundFill,
    BackgroundStroke,
    StartButton,
    DockButton
};

struct TrackedElement {
    InstanceHandle handle = 0;
    ElementRole role = ElementRole::Unknown;
    winrt::weak_ref<winrt::Windows::UI::Xaml::DependencyObject> object{};
    winrt::Windows::UI::Core::CoreDispatcher dispatcher{ nullptr };

    // Background fill/stroke backup
    winrt::Windows::UI::Xaml::Media::Brush originalBrush{ nullptr };
    double originalOpacity = 1.0;
    bool hasOriginalBrush = false;

    // Start button / dock transform backup
    winrt::Windows::UI::Xaml::Media::Brush originalForeground{ nullptr };
    winrt::Windows::UI::Xaml::Media::Transform originalTransform{ nullptr };
    winrt::Windows::Foundation::Point originalOrigin{ 0.0f, 0.0f };
    bool hasOriginalTransform = false;
    bool hasOriginalForeground = false;

    // Dock animation hook state
    winrt::event_token pointerEnteredToken{};
    winrt::event_token pointerExitedToken{};
    bool hasPointerHooks = false;
    double baseScale = 1.0;
    double hoverScale = 1.25;

    bool isModified = false;
};

class VisualTreeManager {
public:
    explicit VisualTreeManager(BoundedLogger& logger);

    void RegisterCandidate(
        InstanceHandle handle,
        const wchar_t* elementName,
        const wchar_t* elementType,
        IXamlDiagnostics* diagnostics,
        const SharedState* stateSnapshot);

    void Unregister(InstanceHandle handle);

    void ApplyState(const SharedState& stateSnapshot);
    void RestoreAll(std::function<void()> onDone = nullptr);
    void Clear();

private:
    static ElementRole ClassifyElement(const wchar_t* name, const wchar_t* type);
    static TaskbarStyle SelectStyleForObject(
        const winrt::Windows::UI::Xaml::DependencyObject& obj,
        const SharedState& state);

    void ApplyToElement(const TrackedElement& entry, const SharedState& state);
    void ApplyBackground(const TrackedElement& entry, const TaskbarStyle& style);
    void ApplyDockAnimation(const TrackedElement& entry, const SharedState& state);
    void UpdateDockWave(InstanceHandle hoveredHandle, bool isEntering);
    void RestoreElement(const TrackedElement& entry);
    void RestoreClearedChildren();

    struct ClearedChild {
        winrt::weak_ref<winrt::Windows::UI::Xaml::DependencyObject> object{};
        winrt::Windows::UI::Core::CoreDispatcher dispatcher{ nullptr };
        winrt::Windows::UI::Xaml::Media::Brush originalBrush{ nullptr };
        double originalOpacity = 1.0;
    };

    BoundedLogger& m_logger;
    std::mutex m_mutex;
    std::unordered_map<InstanceHandle, TrackedElement> m_elements;
    std::vector<ClearedChild> m_clearedChildren;
    InstanceHandle m_hoveredHandle = 0;
    double m_dockHoverFactor = 1.25;
};

} // namespace fixtb
