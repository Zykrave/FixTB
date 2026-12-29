#include "visual_tree.hpp"

#ifdef GetCurrentTime
#undef GetCurrentTime
#endif

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Media.Animation.h>
#include <winrt/Windows.UI.Xaml.Shapes.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <tuple>

namespace fixtb {
namespace {

using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::UI;
using namespace winrt::Windows::UI::Core;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using namespace winrt::Windows::UI::Xaml::Input;
using namespace winrt::Windows::UI::Xaml::Media;
using namespace winrt::Windows::UI::Xaml::Media::Animation;
using namespace winrt::Windows::UI::Xaml::Shapes;

template <typename Fn>
bool RunOnDispatcher(const CoreDispatcher& dispatcher, Fn&& fn, BoundedLogger& logger) {
    try {
        if (!dispatcher) {
            logger.Log(L"RunOnDispatcher skipped: null CoreDispatcher.");
            return false;
        }
        if (dispatcher.HasThreadAccess()) {
            fn();
            return true;
        }
        dispatcher.RunAsync(CoreDispatcherPriority::Normal, [f = std::forward<Fn>(fn)]() mutable {
            try {
                f();
            } catch (...) {
            }
        });
        return true;
    } catch (const winrt::hresult_error& ex) {
        logger.Log(L"RunOnDispatcher failed: 0x%08X", static_cast<unsigned int>(ex.code().value));
        return false;
    } catch (...) {
        logger.Log(L"RunOnDispatcher failed with unknown exception.");
        return false;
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

bool HasSameAbi(const DependencyObject& a, const DependencyObject& b) {
    return winrt::get_abi(a) == winrt::get_abi(b);
}

void LogAndClearSubtree(
    const DependencyObject& root,
    int depth,
    int& visitedCount,
    int& clearedCount,
    std::vector<std::tuple<DependencyObject, Brush, double>>& saved,
    BoundedLogger& logger) {
    if (!root || depth > 16) {
        return;
    }

    ++visitedCount;

    try {
        // Never strip brushes from interactive buttons or text/icon elements.
        const auto className = winrt::get_class_name(root);
        if (wcsstr(className.c_str(), L"Button") != nullptr ||
            wcsstr(className.c_str(), L"TextBlock") != nullptr ||
            wcsstr(className.c_str(), L"Image") != nullptr ||
            wcsstr(className.c_str(), L"FontIcon") != nullptr ||
            wcsstr(className.c_str(), L"PathIcon") != nullptr) {
            return;
        }

        std::wstring elemName;
        if (auto fe = root.try_as<FrameworkElement>()) {
            elemName = fe.Name().c_str();
        }

        Brush curBrush{ nullptr };
        double curOpacity = 1.0;
        if (TryGetBrush(root, curBrush, curOpacity) && curBrush && curOpacity > 0.001) {
            bool isOpaqueOrVisible = false;
            wchar_t brushDesc[128]{};
            if (auto scb = curBrush.try_as<SolidColorBrush>()) {
                const auto c = scb.Color();
                const double effAlpha = (static_cast<double>(c.A) / 255.0) * scb.Opacity() * curOpacity;
                if (effAlpha > 0.005) {
                    isOpaqueOrVisible = true;
                    _snwprintf_s(brushDesc, _countof(brushDesc), _TRUNCATE,
                                 L"Solid(%u,%u,%u,%u) op=%.2f",
                                 c.A, c.R, c.G, c.B, scb.Opacity());
                }
            } else if (auto ab = curBrush.try_as<AcrylicBrush>()) {
                const auto c = ab.TintColor();
                const auto lumRef = ab.TintLuminosityOpacity();
                const double lum = lumRef ? lumRef.Value() : 0.0;
                isOpaqueOrVisible = true;
                _snwprintf_s(brushDesc, _countof(brushDesc), _TRUNCATE,
                             L"Acrylic tint=(%u,%u,%u,%u) op=%.2f lum=%.2f",
                             c.A, c.R, c.G, c.B, ab.TintOpacity(), lum);
            } else {
                const auto bClass = winrt::get_class_name(curBrush);
                isOpaqueOrVisible = true;
                _snwprintf_s(brushDesc, _countof(brushDesc), _TRUNCATE,
                             L"%s op=%.2f", bClass.c_str(), curBrush.Opacity());
            }

            if (isOpaqueOrVisible) {
                logger.Log(L"Subtree[d=%d] name='%s' type=%s brush=%s",
                           depth, elemName.c_str(), className.c_str(), brushDesc);
                if (root.try_as<Shape>() || root.try_as<Border>() || root.try_as<Panel>() || root.try_as<Control>()) {
                    saved.emplace_back(root, curBrush, curOpacity);
                    SetBrush(root, SolidColorBrush(Colors::Transparent()), 1.0);
                    ++clearedCount;
                }
            }
        }

        const int children = VisualTreeHelper::GetChildrenCount(root);
        for (int i = 0; i < children; ++i) {
            auto child = VisualTreeHelper::GetChild(root, i);
            LogAndClearSubtree(child, depth + 1, visitedCount, clearedCount, saved, logger);
        }
    } catch (const winrt::hresult_error& ex) {
        logger.Log(L"LogAndClearSubtree error at d=%d (0x%08X)",
                   depth, static_cast<unsigned int>(ex.code().value));
    } catch (...) {
        logger.Log(L"LogAndClearSubtree unknown error at d=%d", depth);
    }
}

Brush CreateBrushForStyle(const TaskbarStyle& style, ElementRole role, BoundedLogger& logger) {
    (void)logger;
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

    case TaskbarMode::Acrylic:
        // Leave the XAML layer transparent so the DWM blur applied by
        // SetWindowCompositionAttribute in FixTB.exe shows through cleanly.
        return SolidColorBrush(Colors::Transparent());

    case TaskbarMode::Normal:
    default:
        return nullptr;
    }
}

CompositeTransform EnsureCompositeTransform(const UIElement& elem) {
    if (auto existing = elem.RenderTransform().try_as<CompositeTransform>()) {
        return existing;
    }
    CompositeTransform ct;
    ct.ScaleX(1.0);
    ct.ScaleY(1.0);
    ct.TranslateY(0.0);
    elem.RenderTransformOrigin(Point{ 0.5f, 0.85f });
    elem.RenderTransform(ct);
    return ct;
}

void AnimateWaveTransform(const UIElement& elem, double targetScale, double targetTranslateY, int durationMs) {
    try {
        CompositeTransform ct = EnsureCompositeTransform(elem);

        CubicEase ease;
        ease.EasingMode(EasingMode::EaseOut);

        const Duration duration = DurationHelper::FromTimeSpan(std::chrono::milliseconds(durationMs));

        DoubleAnimation animX;
        animX.To(targetScale);
        animX.Duration(duration);
        animX.EasingFunction(ease);
        Storyboard::SetTarget(animX, ct);
        Storyboard::SetTargetProperty(animX, L"ScaleX");

        DoubleAnimation animY;
        animY.To(targetScale);
        animY.Duration(duration);
        animY.EasingFunction(ease);
        Storyboard::SetTarget(animY, ct);
        Storyboard::SetTargetProperty(animY, L"ScaleY");

        DoubleAnimation animTY;
        animTY.To(targetTranslateY);
        animTY.Duration(duration);
        animTY.EasingFunction(ease);
        Storyboard::SetTarget(animTY, ct);
        Storyboard::SetTargetProperty(animTY, L"TranslateY");

        Storyboard sb;
        sb.Children().Append(animX);
        sb.Children().Append(animY);
        sb.Children().Append(animTY);
        sb.Begin();
    } catch (...) {
    }
}

} // namespace

VisualTreeManager::VisualTreeManager(BoundedLogger& logger)
    : m_logger(logger) {}

ElementRole VisualTreeManager::ClassifyElement(const wchar_t* name, const wchar_t* type) {
    if (name && name[0] != L'\0') {
        if (wcscmp(name, L"BackgroundFill") == 0) {
            return ElementRole::BackgroundFill;
        }
        if (wcscmp(name, L"BackgroundStroke") == 0) {
            return ElementRole::BackgroundStroke;
        }
        if (wcscmp(name, L"StartButton") == 0) {
            return ElementRole::StartButton;
        }
        if (wcscmp(name, L"TaskbarFrame") == 0 ||
            wcscmp(name, L"RootGrid") == 0 ||
            wcscmp(name, L"SystemTrayFrame") == 0 ||
            wcscmp(name, L"SystemTrayFrameGrid") == 0) {
            return ElementRole::BackgroundFill;
        }
        if (type && (wcsstr(name, L"TaskbarBackground") != nullptr || wcsstr(name, L"BackgroundFill") != nullptr) &&
            (wcsstr(type, L"Rectangle") != nullptr || wcsstr(type, L"Border") != nullptr || wcsstr(type, L"Grid") != nullptr)) {
            return ElementRole::BackgroundFill;
        }
    }

    if (type && type[0] != L'\0') {
        if (wcsstr(type, L"TaskListButton") != nullptr) {
            return ElementRole::DockButton;
        }
        if (wcsstr(type, L"ExperienceToggleButton") != nullptr) {
            if (name && wcsstr(name, L"Start") != nullptr) {
                return ElementRole::StartButton;
            }
            return ElementRole::DockButton;
        }
    }

    if (name && wcsstr(name, L"LaunchListButton") != nullptr) {
        return ElementRole::DockButton;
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

    ::IInspectable* rawObj = nullptr;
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
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_elements.find(handle);
            if (it == m_elements.end()) {
                return;
            }
            if (auto obj = it->second.object.get()) {
                if ((it->second.role == ElementRole::BackgroundFill || it->second.role == ElementRole::BackgroundStroke) &&
                    !it->second.hasOriginalBrush) {
                    Brush orig{ nullptr };
                    double origOpacity = 1.0;
                    if (TryGetBrush(obj, orig, origOpacity)) {
                        it->second.originalBrush = orig;
                        it->second.originalOpacity = origOpacity;
                        it->second.hasOriginalBrush = true;
                    }
                } else if (it->second.role == ElementRole::StartButton || it->second.role == ElementRole::DockButton) {
                    if (auto ui = obj.try_as<UIElement>(); ui && !it->second.hasOriginalTransform) {
                        it->second.originalTransform = ui.RenderTransform();
                        it->second.originalOrigin = ui.RenderTransformOrigin();
                        it->second.originalOpacity = ui.Opacity();
                        it->second.hasOriginalTransform = true;
                    }
                    if (it->second.role == ElementRole::StartButton && !it->second.hasOriginalForeground) {
                        if (auto ctrl = obj.try_as<Control>()) {
                            it->second.originalForeground = ctrl.Foreground();
                            it->second.hasOriginalForeground = true;
                        }
                    }
                }
            }
            localCopy = it->second;
        }
        ApplyToElement(localCopy, stateCopy);
    }, m_logger);
}

void VisualTreeManager::Unregister(InstanceHandle handle) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_elements.erase(handle);
}

void VisualTreeManager::ApplyToElement(const TrackedElement& entry, const SharedState& state) {
    switch (entry.role) {
    case ElementRole::BackgroundFill:
    case ElementRole::BackgroundStroke: {
        auto obj = entry.object.get();
        if (!obj) {
            return;
        }
        const TaskbarStyle style = SelectStyleForObject(obj, state);
        ApplyBackground(entry, style);
        break;
    }
    case ElementRole::StartButton:
    case ElementRole::DockButton:
        ApplyDockAnimation(entry, state);
        break;
    default:
        break;
    }
}

void VisualTreeManager::ApplyBackground(const TrackedElement& entry, const TaskbarStyle& style) {
    auto obj = entry.object.get();
    if (!obj) {
        return;
    }

    if (style.mode == TaskbarMode::Normal) {
        RestoreClearedChildren();
        RestoreElement(entry);
        return;
    }

    const Brush brush = CreateBrushForStyle(style, entry.role, m_logger);
    if (!brush) {
        return;
    }

    try {
        if (entry.role == ElementRole::BackgroundFill && style.mode == TaskbarMode::Acrylic) {
            int visited = 0;
            int cleared = 0;
            std::vector<std::tuple<DependencyObject, Brush, double>> saved;
            LogAndClearSubtree(obj, 0, visited, cleared, saved, m_logger);

            if (!saved.empty()) {
                std::lock_guard<std::mutex> lock(m_mutex);
                for (const auto& item : saved) {
                    const auto& childObj = std::get<0>(item);
                    bool exists = false;
                    for (const auto& existing : m_clearedChildren) {
                        if (auto live = existing.object.get()) {
                            if (HasSameAbi(live, childObj)) {
                                exists = true;
                                break;
                            }
                        }
                    }
                    if (!exists) {
                        ClearedChild rec{};
                        rec.object = childObj;
                        rec.dispatcher = entry.dispatcher;
                        rec.originalBrush = std::get<1>(item);
                        rec.originalOpacity = std::get<2>(item);
                        m_clearedChildren.push_back(std::move(rec));
                    }
                }
            }

            m_logger.Log(L"Acrylic subtree visited=%d cleared=%d", visited, cleared);
        }

        SetBrush(obj, brush, 1.0);
        if (entry.role == ElementRole::BackgroundFill) {
            m_logger.Log(L"Applied style mode=%s rgba=(%u,%u,%u,%u) blur=%u noColor=%u",
                         ModeToString(style.mode), style.r, style.g, style.b, style.a, style.blur, style.noColor);
        }
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_elements.find(entry.handle);
        if (it != m_elements.end()) {
            it->second.isModified = true;
        }
    } catch (const winrt::hresult_error& ex) {
        m_logger.Log(L"ApplyBackground failed (0x%08X)", static_cast<unsigned int>(ex.code().value));
    }
}

void VisualTreeManager::UpdateDockWave(InstanceHandle hoveredHandle, bool isEntering) {
    struct DockNode {
        InstanceHandle handle = 0;
        UIElement ui{ nullptr };
        double centerX = 0.0;
        double baseScale = 1.0;
    };

    double hoverFactor = 1.25;
    std::vector<DockNode> nodes;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        hoverFactor = m_dockHoverFactor;

        if (isEntering) {
            m_hoveredHandle = hoveredHandle;
        } else {
            if (m_hoveredHandle != hoveredHandle) {
                return;
            }
            m_hoveredHandle = 0;
        }

        for (const auto& kv : m_elements) {
            if (kv.second.role != ElementRole::DockButton && kv.second.role != ElementRole::StartButton) {
                continue;
            }
            auto live = kv.second.object.get();
            if (!live) {
                continue;
            }
            auto ui = live.try_as<UIElement>();
            if (!ui) {
                continue;
            }
            nodes.push_back(DockNode{ kv.first, ui, 0.0, kv.second.baseScale });
        }
    }

    if (nodes.empty()) {
        return;
    }

    m_logger.Log(L"DockWave %s handle=%llu nodes=%zu scale=%.2f",
                 isEntering ? L"enter" : L"exit",
                 static_cast<unsigned long long>(hoveredHandle),
                 nodes.size(),
                 hoverFactor);

    if (!isEntering) {
        for (const auto& node : nodes) {
            AnimateWaveTransform(node.ui, node.baseScale, 0.0, 220);
        }
        return;
    }

    double hoveredX = 0.0;
    bool foundHovered = false;
    double refWidth = 44.0;

    for (auto& node : nodes) {
        try {
            if (auto fe = node.ui.try_as<FrameworkElement>()) {
                const double w = fe.ActualWidth();
                if (w > 8.0 && w < 120.0) {
                    refWidth = w;
                }
                const auto pt = fe.TransformToVisual(nullptr).TransformPoint(Point{ static_cast<float>(w * 0.5), 0.0f });
                node.centerX = pt.X;
                if (node.handle == hoveredHandle) {
                    hoveredX = node.centerX;
                    foundHovered = true;
                }
            }
        } catch (...) {
        }
    }

    const double maxDelta = std::max(0.05, hoverFactor - 1.0);
    const double sigma = std::max(20.0, refWidth * 0.75);

    for (const auto& node : nodes) {
        double influence = 0.0;
        if (node.handle == hoveredHandle) {
            influence = 1.0;
        } else if (foundHovered) {
            const double dist = std::fabs(node.centerX - hoveredX);
            if (dist < sigma * 2.2) {
                influence = std::exp(-(dist * dist) / (2.0 * sigma * sigma));
            }
        }

        const double targetScale = node.baseScale * (1.0 + maxDelta * influence);
        const double targetLift = -5.0 * influence;
        AnimateWaveTransform(node.ui, targetScale, targetLift, 190);
    }
}

void VisualTreeManager::ApplyDockAnimation(const TrackedElement& entry, const SharedState& state) {
    auto obj = entry.object.get();
    if (!obj) {
        return;
    }

    auto ui = obj.try_as<UIElement>();
    if (!ui) {
        return;
    }

    const bool wantEnabled = state.dockAnimationEnabled != 0;
    const double hoverFactor = std::clamp(static_cast<double>(state.dockHoverScalePct) / 100.0, 1.05, 1.6);

    try {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_elements.find(entry.handle);
        if (it == m_elements.end()) {
            return;
        }

        m_dockHoverFactor = hoverFactor;
        it->second.hoverScale = it->second.baseScale * hoverFactor;

        if (wantEnabled && !it->second.hasPointerHooks) {
            const InstanceHandle h = entry.handle;
            it->second.pointerEnteredToken = ui.PointerEntered(
                PointerEventHandler([this, h](winrt::Windows::Foundation::IInspectable const&, PointerRoutedEventArgs const&) {
                    UpdateDockWave(h, true);
                }));

            it->second.pointerExitedToken = ui.PointerExited(
                PointerEventHandler([this, h](winrt::Windows::Foundation::IInspectable const&, PointerRoutedEventArgs const&) {
                    UpdateDockWave(h, false);
                }));

            it->second.hasPointerHooks = true;
            it->second.isModified = true;
        } else if (!wantEnabled && it->second.hasPointerHooks) {
            ui.PointerEntered(it->second.pointerEnteredToken);
            ui.PointerExited(it->second.pointerExitedToken);
            it->second.pointerEnteredToken = {};
            it->second.pointerExitedToken = {};
            it->second.hasPointerHooks = false;

            if ((it->second.role == ElementRole::DockButton || it->second.role == ElementRole::StartButton) &&
                it->second.hasOriginalTransform) {
                ui.RenderTransform(it->second.originalTransform);
                ui.RenderTransformOrigin(it->second.originalOrigin);
            }
        }
    } catch (const winrt::hresult_error& ex) {
        m_logger.Log(L"ApplyDockAnimation failed (0x%08X)", static_cast<unsigned int>(ex.code().value));
    }
}

void VisualTreeManager::RestoreElement(const TrackedElement& entry) {
    auto obj = entry.object.get();
    if (!obj) {
        return;
    }

    try {
        if (entry.role == ElementRole::BackgroundFill || entry.role == ElementRole::BackgroundStroke) {
            if (!entry.hasOriginalBrush) {
                return;
            }
            SetBrush(obj, entry.originalBrush, entry.originalOpacity);
        } else if (entry.role == ElementRole::StartButton || entry.role == ElementRole::DockButton) {
            if (auto ui = obj.try_as<UIElement>()) {
                std::lock_guard<std::mutex> lock(m_mutex);
                auto it = m_elements.find(entry.handle);
                if (it != m_elements.end() && it->second.hasPointerHooks) {
                    ui.PointerEntered(it->second.pointerEnteredToken);
                    ui.PointerExited(it->second.pointerExitedToken);
                    it->second.pointerEnteredToken = {};
                    it->second.pointerExitedToken = {};
                    it->second.hasPointerHooks = false;
                }
                if (entry.hasOriginalTransform) {
                    ui.Opacity(entry.originalOpacity);
                    ui.RenderTransform(entry.originalTransform);
                    ui.RenderTransformOrigin(entry.originalOrigin);
                }
            }
            if (entry.role == ElementRole::StartButton && entry.hasOriginalForeground) {
                if (auto ctrl = obj.try_as<Control>()) {
                    ctrl.Foreground(entry.originalForeground);
                    ctrl.Background(SolidColorBrush(Colors::Transparent()));
                }
            }
        }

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
            ApplyToElement(entry, stateSnapshot);
        }, m_logger);
    }
}

void VisualTreeManager::RestoreClearedChildren() {
    std::vector<ClearedChild> copy;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        copy.swap(m_clearedChildren);
    }
    for (const auto& rec : copy) {
        RunOnDispatcher(rec.dispatcher, [rec]() {
            if (auto live = rec.object.get()) {
                try {
                    SetBrush(live, rec.originalBrush, rec.originalOpacity);
                } catch (...) {
                }
            }
        }, m_logger);
    }
}

void VisualTreeManager::RestoreAll(std::function<void()> onDone) {
    RestoreClearedChildren();
    std::vector<TrackedElement> copy;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        copy.reserve(m_elements.size());
        for (const auto& kv : m_elements) {
            if (kv.second.isModified || kv.second.hasPointerHooks) {
                copy.push_back(kv.second);
            }
        }
    }

    m_logger.Log(L"Restoring %zu modified taskbar element(s).", copy.size());
    if (copy.empty()) {
        if (onDone) {
            onDone();
        }
        return;
    }

    auto remaining = std::make_shared<std::atomic<size_t>>(copy.size());
    auto finishOne = [remaining, onDone]() mutable {
        if (remaining->fetch_sub(1, std::memory_order_acq_rel) == 1 && onDone) {
            onDone();
        }
    };

    for (const auto& entry : copy) {
        const bool dispatched = RunOnDispatcher(entry.dispatcher, [this, entry, finishOne]() mutable {
            try {
                RestoreElement(entry);
            } catch (...) {
            }
            finishOne();
        }, m_logger);
        if (!dispatched) {
            finishOne();
        }
    }
}

void VisualTreeManager::Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_elements.clear();
}

} // namespace fixtb
