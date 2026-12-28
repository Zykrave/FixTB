#pragma once

#include "ipc_protocol.hpp"
#include "logger.hpp"

#include <windows.h>
#include <xamlom.h>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Media.h>

namespace fixtb {

enum class ElementRole : uint8_t {
    Unknown = 0,
    BackgroundFill,
    BackgroundStroke
};

struct TrackedElement {
    InstanceHandle handle = 0;
    ElementRole role = ElementRole::Unknown;
    winrt::weak_ref<winrt::Windows::UI::Xaml::DependencyObject> object{};
    winrt::Windows::UI::Core::CoreDispatcher dispatcher{ nullptr };
    winrt::Windows::UI::Xaml::Media::Brush originalBrush{ nullptr };
    double originalOpacity = 1.0;
    bool hasOriginalBrush = false;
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
    void RestoreAll();
    void Clear();

private:
    static ElementRole ClassifyElement(const wchar_t* name, const wchar_t* type);
    static TaskbarStyle SelectStyleForObject(
        const winrt::Windows::UI::Xaml::DependencyObject& obj,
        const SharedState& state);

    void ApplyToElement(const TrackedElement& entry, const TaskbarStyle& style);
    void RestoreElement(const TrackedElement& entry);

    BoundedLogger& m_logger;
    std::mutex m_mutex;
    std::unordered_map<InstanceHandle, TrackedElement> m_elements;
};

} // namespace fixtb
