#include "visual_tree.hpp"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Shapes.h>

#include <cmath>
#include <cwchar>

namespace fixtb {
namespace {

using namespace winrt::Windows::UI;
using namespace winrt::Windows::UI::Core;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using namespace winrt::Windows::UI::Xaml::Media;
using namespace winrt::Windows::UI::Xaml::Shapes;

template <typename Fn>
void RunOnDispatcher(const CoreDispatcher& dispatcher, Fn&& fn, BoundedLogger& logger) {
    try {
        if (!dispatcher) {
            logger.Log(L"RunOnDispatcher skipped: null CoreDispatcher.");
            return;
        }
        if (dispatcher.HasThreadAccess()) {
            fn();
        } else {
            dispatcher.RunAsync(CoreDispatcherPriority::Normal, [f = std::forward<Fn>(fn)]() mutable {
                try {
                    f();
                } catch (...) {
                }
            });
        }
    } catch (const winrt::hresult_error& ex) {
        logger.Log(L"RunOnDispatcher failed: 0x%08X", static_cast<unsigned int>(ex.code().value));
    } catch (...) {
        logger.Log(L"RunOnDispatcher failed with unknown exception.");
    }
}

bool TryGetBrush(const DependencyObject& obj, Brush& outBrush, double& outOpacity) {
    if (auto rect = obj.try_as<Shape>()) {
        outBrush = rect.Fill();
        outOpacity = rect.Opacity();
        return true;
    }
    if (auto border = obj.try_as<Border>()) {
        outBrush = border.Background();
        outOpacity = border.Opacity();
        return true;
    }
    if (auto panel = obj.try_as<Panel>()) {
        outBrush = panel.Background();
        outOpacity = panel.Opacity();
        return true;
    }
    if (auto ctrl = obj.try_as<Control>()) {
        outBrush = ctrl.Background();
        outOpacity = ctrl.Opacity();
        return true;
    }
    return false;
}

void SetBrush(const DependencyObject& obj, const Brush& brush, double opacity) {
    if (auto rect = obj.try_as<Shape>()) {
        rect.Fill(brush);
        rect.Opacity(opacity);
        return;
    }
    if (auto border = obj.try_as<Border>()) {
        border.Background(brush);
        border.Opacity(opacity);
        return;
    }
    if (auto panel = obj.try_as<Panel>()) {
        panel.Background(brush);
        panel.Opacity(opacity);
        return;
    }
    if (auto ctrl = obj.try_as<Control>()) {
        ctrl.Background(brush);
        ctrl.Opacity(opacity);
        return;
    }
}

Brush CreateBrushForStyle(const TaskbarStyle& style, ElementRole role, BoundedLogger& logger) {
    if (role == ElementRole::BackgroundStroke) {
        return SolidColorBrush(Colors::Transparent());
    }

    switch (style.mode) {
    case TaskbarMode::Clear:
        return SolidColorBrush(Colors::Transparent());

    case TaskbarMode::Solid: {
        const Color c = ColorHelper::FromArgb(style.a, style.r, style.g, style.b);
        return SolidColorBrush(c);
    }

    case TaskbarMode::Acrylic: {
        try {
            AcrylicBrush acrylic;
            acrylic.BackgroundSource(AcrylicBackgroundSource::HostBackdrop);
            acrylic.TintColor(ColorHelper::FromArgb(255, style.r, style.g, style.b));
            acrylic.TintOpacity(static_cast<double>(style.a) / 255.0);
            acrylic.FallbackColor(ColorHelper::FromArgb(style.a, style.r, style.g, style.b));
            return acrylic;
        } catch (const winrt::hresult_error& ex) {
            logger.Log(L"AcrylicBrush creation failed (0x%08X); falling back to SolidColorBrush",
                       static_cast<unsigned int>(ex.code().value));
            const Color c = ColorHelper::FromArgb(style.a, style.r, style.g, style.b);
            return SolidColorBrush(c);
        }
    }

    case TaskbarMode::Normal:
    default:
        return nullptr;
    }
}

} // namespace

VisualTreeManager::VisualTreeManager(BoundedLogger& logger)
    : m_logger(logger) {}

ElementRole VisualTreeManager::ClassifyElement(const wchar_t* name, const wchar_t* type) {
    if (!name || name[0] == L'\0') {
        return ElementRole::Unknown;
    }

    if (wcscmp(name, L"BackgroundFill") == 0) {
        return ElementRole::BackgroundFill;
    }
    if (wcscmp(name, L"BackgroundStroke") == 0) {
        return ElementRole::BackgroundStroke;
    }

    // Fallback check for taskbar background border/rectangle naming variations
    if (type && (wcsstr(name, L"TaskbarBackground") != nullptr) &&
        (wcsstr(type, L"Rectangle") != nullptr || wcsstr(type, L"Border") != nullptr || wcsstr(type, L"Grid") != nullptr)) {
        return ElementRole::BackgroundFill;
    }

    return ElementRole::Unknown;
}

TaskbarStyle VisualTreeManager::SelectStyleForObject(
    const DependencyObject& obj,
    const SharedState& state) {
    if (state.monitorCount == 1) {
        return state.monitors[0].style;
    }

    if (state.monitorCount > 1) {
        try {
            if (auto fe = obj.try_as<FrameworkElement>()) {
                if (auto root = fe.XamlRoot()) {
                    const auto sz = root.Size();
                    for (uint32_t i = 0; i < state.monitorCount && i < kMaxMonitors; ++i) {
                        const auto& mon = state.monitors[i];
                        if (std::fabs(sz.Width - mon.widthDip) <= 2.0f &&
                            std::fabs(sz.Height - mon.heightDip) <= 2.0f) {
                            return mon.style;
                        }
                    }
                }
            }
        } catch (...) {
        }
    }

    return state.defaultStyle;
}

void VisualTreeManager::RegisterCandidate(
    InstanceHandle handle,
    const wchar_t* elementName,
    const wchar_t* elementType,
    IXamlDiagnostics* diagnostics,
    const SharedState* stateSnapshot) {
    const ElementRole role = ClassifyElement(elementName, elementType);
    if (role == ElementRole::Unknown || !diagnostics) {
        return;
    }

    IInspectable* rawObj = nullptr;
    const HRESULT hr = diagnostics->GetIInspectableFromHandle(handle, &rawObj);
    if (FAILED(hr) || !rawObj) {
        m_logger.Log(L"GetIInspectableFromHandle failed for %s (0x%08X)",
                     elementName ? elementName : L"<null>",
                     static_cast<unsigned int>(hr));
        return;
    }

    winrt::Windows::Foundation::IInspectable inspectable;
    winrt::attach_abi(inspectable, rawObj);

    auto depObj = inspectable.try_as<DependencyObject>();
    if (!depObj) {
        return;
    }

    TrackedElement entry{};
    entry.handle = handle;
    entry.role = role;
    entry.object = depObj;
    // Capture CoreDispatcher while on the XAML UI thread so background config/exit
    // callbacks can marshal back safely without hitting RPC_E_WRONG_THREAD.
    try {
        entry.dispatcher = depObj.Dispatcher();
    } catch (const winrt::hresult_error& ex) {
        m_logger.Log(L"Failed to capture CoreDispatcher (0x%08X)",
                     static_cast<unsigned int>(ex.code().value));
    }

    m_logger.Log(L"Matched taskbar element: name=%s type=%s role=%u dispatcher=%s",
                 elementName ? elementName : L"",
                 elementType ? elementType : L"",
                 static_cast<unsigned int>(role),
                 entry.dispatcher ? L"ok" : L"null");

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_elements[handle] = entry;
    }

    const SharedState stateCopy = stateSnapshot ? *stateSnapshot : SharedState{};

    RunOnDispatcher(entry.dispatcher, [this, handle, stateCopy]() {
        TrackedElement localCopy{};
        TaskbarStyle style = stateCopy.defaultStyle;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_elements.find(handle);
            if (it == m_elements.end()) {
                return;
            }
            if (auto obj = it->second.object.get()) {
                if (!it->second.hasOriginalBrush) {
                    Brush orig{ nullptr };
                    double origOpacity = 1.0;
                    if (TryGetBrush(obj, orig, origOpacity)) {
                        it->second.originalBrush = orig;
                        it->second.originalOpacity = origOpacity;
                        it->second.hasOriginalBrush = true;
                    }
                }
                style = SelectStyleForObject(obj, stateCopy);
            }
            localCopy = it->second;
        }
        ApplyToElement(localCopy, style);
    }, m_logger);
}

void VisualTreeManager::Unregister(InstanceHandle handle) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_elements.erase(handle);
}

void VisualTreeManager::ApplyToElement(const TrackedElement& entry, const TaskbarStyle& style) {
    auto obj = entry.object.get();
    if (!obj) {
        return;
    }

    if (style.mode == TaskbarMode::Normal) {
        RestoreElement(entry);
        return;
    }

    const Brush brush = CreateBrushForStyle(style, entry.role, m_logger);
    if (!brush) {
        return;
    }

    try {
        SetBrush(obj, brush, 1.0);
        if (entry.role == ElementRole::BackgroundFill) {
            m_logger.Log(L"Applied style mode=%s rgba=(%u,%u,%u,%u)",
                         ModeToString(style.mode), style.r, style.g, style.b, style.a);
        }
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_elements.find(entry.handle);
        if (it != m_elements.end()) {
            it->second.isModified = true;
        }
    } catch (const winrt::hresult_error& ex) {
        m_logger.Log(L"ApplyToElement failed (0x%08X)", static_cast<unsigned int>(ex.code().value));
    }
}

void VisualTreeManager::RestoreElement(const TrackedElement& entry) {
    if (!entry.hasOriginalBrush) {
        return;
    }
    auto obj = entry.object.get();
    if (!obj) {
        return;
    }

    try {
        SetBrush(obj, entry.originalBrush, entry.originalOpacity);
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_elements.find(entry.handle);
        if (it != m_elements.end()) {
            it->second.isModified = false;
        }
    } catch (const winrt::hresult_error& ex) {
        m_logger.Log(L"RestoreElement failed (0x%08X)", static_cast<unsigned int>(ex.code().value));
    }
}

void VisualTreeManager::ApplyState(const SharedState& stateSnapshot) {
    std::vector<TrackedElement> copy;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        copy.reserve(m_elements.size());
        for (const auto& kv : m_elements) {
            copy.push_back(kv.second);
        }
    }

    for (const auto& entry : copy) {
        RunOnDispatcher(entry.dispatcher, [this, entry, stateSnapshot]() {
            auto liveObj = entry.object.get();
            if (!liveObj) {
                return;
            }
            // SelectStyleForObject reads XamlRoot/Size, so it must run on the UI thread.
            const TaskbarStyle style = SelectStyleForObject(liveObj, stateSnapshot);
            ApplyToElement(entry, style);
        }, m_logger);
    }
}

void VisualTreeManager::RestoreAll() {
    std::vector<TrackedElement> copy;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        copy.reserve(m_elements.size());
        for (const auto& kv : m_elements) {
            copy.push_back(kv.second);
        }
    }

    m_logger.Log(L"Restoring %zu tracked taskbar element(s).", copy.size());
    for (const auto& entry : copy) {
        RunOnDispatcher(entry.dispatcher, [this, entry]() {
            RestoreElement(entry);
        }, m_logger);
    }
}

void VisualTreeManager::Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_elements.clear();
}

} // namespace fixtb
