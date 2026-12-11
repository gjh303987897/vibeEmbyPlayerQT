#pragma once

#include "player/PlaybackFrameDropMonitor.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringView>

#include <algorithm>
#include <array>
#include <cstdint>

// Automatic choice between mpv's D3D11 and Vulkan GPU APIs on Windows.
//
// The selector is fed one sample per second of steady playback (not paused,
// loading, buffering or seeking) with libmpv's cumulative `frame-drop-count`.
// When the current API keeps dropping frames it asks the controller to try the
// other API for the same file, measures the other API for a short trial and
// then keeps whichever API dropped fewer frames. The controller persists the
// winner per machine (see the memory helpers below), so the next playback on
// the same hardware starts with it.
class AutomaticVideoOutputSelector {
public:
    enum class Decision {
        None,
        TryAlternative,   // switch this file to the other API and start a trial
        KeepAlternative,  // trial succeeded; the other API is better here
        ReturnToOriginal, // trial did not help; go back to the previous API
    };

    // New file or new handle.
    void reset() { *this = AutomaticVideoOutputSelector {}; }

    // Pause, seek, buffering, loading or a video-output reinitialization.
    // The next sample only re-establishes the counter baseline.
    void interrupt()
    {
        m_monitor.reset();
        m_previousCount = -1;
        m_recentCount = 0;
    }

    // No (further) switching for this file, e.g. no seekable alternative or
    // the alternative API could not be initialized.
    void settle() { m_phase = Phase::Settled; }

    bool trialActive() const { return m_phase == Phase::Trial; }
    bool settled() const { return m_phase == Phase::Settled; }
    double baselineDropsPerSecond() const { return m_baselineRate; }
    double trialDropsPerSecond() const
    {
        return m_trialElapsedMs > 0 ? m_trialDrops * 1000.0 / static_cast<double>(m_trialElapsedMs) : 0.0;
    }

    Decision sample(std::int64_t dropCount, std::int64_t elapsedMs)
    {
        if (m_phase == Phase::Settled) return Decision::None;
        const auto continuous = m_previousCount >= 0 && dropCount >= m_previousCount && elapsedMs > 0
            && elapsedMs <= maximumSampleIntervalMs;
        const auto delta = continuous ? dropCount - m_previousCount : 0;
        m_previousCount = dropCount < 0 ? -1 : dropCount;

        if (m_phase == Phase::Observing) {
            const auto sustained = m_monitor.sample(dropCount, elapsedMs);
            if (continuous) {
                m_recent[m_recentNext] = { delta, elapsedMs };
                m_recentNext = (m_recentNext + 1) % m_recent.size();
                m_recentCount = std::min<std::size_t>(m_recentCount + 1, m_recent.size());
            } else {
                m_recentCount = 0;
            }
            if (!sustained || m_recentCount < m_recent.size()) return Decision::None;

            std::int64_t drops = 0;
            std::int64_t elapsed = 0;
            for (const auto& [sampleDrops, sampleElapsed] : m_recent) {
                drops += sampleDrops;
                elapsed += sampleElapsed;
            }
            m_baselineRate = elapsed > 0 ? drops * 1000.0 / static_cast<double>(elapsed) : 0.0;
            m_phase = Phase::Trial;
            m_trialDrops = 0;
            m_trialElapsedMs = 0;
            interrupt();
            return Decision::TryAlternative;
        }

        // Trial: only continuous steady samples on the alternative API count.
        if (!continuous) return Decision::None;
        m_trialDrops += delta;
        m_trialElapsedMs += elapsedMs;
        const auto rate = trialDropsPerSecond();
        // Clearly not better: stop the trial early to shorten the bad period.
        if (m_trialElapsedMs >= earlyRejectMs && rate >= m_baselineRate) {
            m_phase = Phase::Settled;
            return Decision::ReturnToOriginal;
        }
        if (m_trialElapsedMs < trialDurationMs) return Decision::None;
        m_phase = Phase::Settled;
        return rate <= m_baselineRate * requiredImprovement ? Decision::KeepAlternative
                                                            : Decision::ReturnToOriginal;
    }

    static constexpr std::int64_t trialDurationMs = 8000;
    static constexpr std::int64_t earlyRejectMs = 3000;
    static constexpr double requiredImprovement = 0.5;

private:
    enum class Phase { Observing, Trial, Settled };
    struct RecentSample {
        std::int64_t drops { 0 };
        std::int64_t elapsedMs { 0 };
    };
    static constexpr std::int64_t maximumSampleIntervalMs = 2500;

    PlaybackFrameDropMonitor m_monitor;
    Phase m_phase { Phase::Observing };
    std::int64_t m_previousCount { -1 };
    std::array<RecentSample, 3> m_recent {};
    std::size_t m_recentNext { 0 };
    std::size_t m_recentCount { 0 };
    double m_baselineRate { 0.0 };
    std::int64_t m_trialDrops { 0 };
    std::int64_t m_trialElapsedMs { 0 };
};

// Persisted value: "v1;<hardware signature>;<api>", api is "d3d11" or "vulkan".
// A different signature (new GPU, driver update, eGPU, changed Windows GPU
// preference) invalidates the learned API so the machine is evaluated again.
inline QString encodeVideoOutputMemory(const QString& hardwareSignature, const QString& api)
{
    if (hardwareSignature.isEmpty() || (api != u"d3d11" && api != u"vulkan")) return {};
    return QStringLiteral("v1;%1;%2").arg(hardwareSignature, api);
}

inline QString learnedVideoOutputApi(QStringView memory, QStringView hardwareSignature)
{
    if (hardwareSignature.isEmpty()) return {};
    const auto parts = memory.split(u';');
    if (parts.size() != 3 || parts[0] != u"v1" || parts[1] != hardwareSignature) return {};
    if (parts[2] == u"d3d11" || parts[2] == u"vulkan") return parts[2].toString();
    return {};
}

// mpv `gpu-api` priority list that starts with `api` and keeps fallbacks.
inline QByteArray gpuApiPriorityList(QStringView api)
{
    if (api == u"vulkan") return QByteArrayLiteral("vulkan,d3d11,opengl");
    if (api == u"d3d11") return QByteArrayLiteral("d3d11,vulkan,opengl");
    return {};
}

// mpv `current-gpu-context` name -> api name used above.
inline QString videoOutputApiForContext(QStringView context)
{
    if (context == u"d3d11") return QStringLiteral("d3d11");
    if (context == u"winvk") return QStringLiteral("vulkan");
    return {};
}

inline QString videoOutputDisplayName(QStringView api)
{
    if (api == u"d3d11") return QStringLiteral("D3D11");
    if (api == u"vulkan") return QStringLiteral("Vulkan");
    return {};
}