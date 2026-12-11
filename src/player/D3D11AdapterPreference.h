#pragma once

#include <QList>
#include <QString>
#include <QStringView>

#include <cstdint>
#include <optional>
#include <span>

// Pure selection rules for libmpv's `d3d11-adapter` option. The Windows-only
// DXGI/registry queries live in PlayerController.cpp; keeping the decision
// here makes it testable on every platform.
//
// Background: when `d3d11-adapter` is unset, mpv creates its D3D11 device on
// DXGI's default adapter (EnumAdapters1 index 0). On hybrid-graphics laptops
// that is the integrated GPU driving the panel, so D3D11VA decoding and
// gpu-next rendering of 4K60 HEVC run on the iGPU and drop most frames, while
// mpv's Vulkan path (libplacebo prefers discrete GPUs) runs on the dGPU.
struct GraphicsAdapterInfo {
    QString description;
    std::uint64_t luid { 0 };
    bool software { false };
};

// Values of the per-application "GpuPreference=N;" entry that Windows Settings
// > System > Display > Graphics writes under
// HKCU\Software\Microsoft\DirectX\UserGpuPreferences.
enum class WindowsGpuPreference {
    Unspecified,
    PowerSaving,
    HighPerformance,
};

inline WindowsGpuPreference parseWindowsGpuPreference(QStringView value)
{
    constexpr QStringView key = u"GpuPreference=";
    for (const auto entry : value.split(u';')) {
        const auto trimmed = entry.trimmed();
        if (!trimmed.startsWith(key, Qt::CaseInsensitive)) continue;
        bool ok = false;
        const auto number = trimmed.sliced(key.size()).trimmed().toInt(&ok);
        if (!ok) return WindowsGpuPreference::Unspecified;
        if (number == 1) return WindowsGpuPreference::PowerSaving;
        if (number == 2) return WindowsGpuPreference::HighPerformance;
        return WindowsGpuPreference::Unspecified;
    }
    return WindowsGpuPreference::Unspecified;
}

// Returns the description to pass as `d3d11-adapter`, or nullopt when mpv's
// default adapter should be kept.
//
// `enumerationOrder` is DXGI EnumAdapters1 order, which is the order mpv uses
// both for its default adapter (index 0) and for the case-insensitive prefix
// match of `d3d11-adapter`. `highPerformance` is the first hardware adapter
// returned by EnumAdapterByGpuPreference(DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE).
inline std::optional<QString> d3d11AdapterOverride(std::span<const GraphicsAdapterInfo> enumerationOrder,
                                                   const std::optional<GraphicsAdapterInfo>& highPerformance,
                                                   WindowsGpuPreference userPreference)
{
    // An explicit "Power saving" choice in Windows Settings wins.
    if (userPreference == WindowsGpuPreference::PowerSaving) return std::nullopt;
    if (!highPerformance || highPerformance->software) return std::nullopt;
    const auto description = highPerformance->description.trimmed();
    if (description.isEmpty() || enumerationOrder.empty()) return std::nullopt;
    // mpv already uses the high-performance adapter (single GPU, MUX/dGPU
    // direct mode, or the user chose "High performance" in Windows Settings).
    if (enumerationOrder.front().luid == highPerformance->luid) return std::nullopt;

    // mpv picks the first adapter whose description starts with the option
    // value. Only override when that first match is the intended adapter, so
    // identical or prefix-sharing descriptions can never select another GPU.
    for (const auto& adapter : enumerationOrder) {
        if (adapter.description.startsWith(description, Qt::CaseInsensitive)) {
            if (adapter.luid != highPerformance->luid) return std::nullopt;
            return description;
        }
    }
    return std::nullopt;
}