#pragma once

#include <cstdint>

class PlaybackFrameDropMonitor {
public:
    bool sample(std::int64_t droppedFrames, std::int64_t elapsedMs)
    {
        if (droppedFrames < 0 || elapsedMs <= 0 || elapsedMs > maximumSampleIntervalMs) {
            reset();
            return false;
        }

        const auto sustainedLoss = m_previousCount >= 0 && droppedFrames >= m_previousCount
            && static_cast<double>(droppedFrames - m_previousCount) >= dropsPerSecond * (elapsedMs / 1000.0);
        m_previousCount = droppedFrames;
        m_consecutiveSamples = sustainedLoss ? m_consecutiveSamples + 1 : 0;
        return m_consecutiveSamples >= requiredSamples;
    }

    void reset()
    {
        m_previousCount = -1;
        m_consecutiveSamples = 0;
    }

private:
    static constexpr auto dropsPerSecond = 6.0;
    static constexpr auto requiredSamples = 3;
    static constexpr auto maximumSampleIntervalMs = 2500;
    std::int64_t m_previousCount { -1 };
    int m_consecutiveSamples { 0 };
};
