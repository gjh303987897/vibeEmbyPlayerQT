#pragma once

#include <QObject>
#include <QString>
#include <QStringView>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>

class QThread;

// Cross-platform asynchronous sampler for host CPU and GPU utilization.
//
// All OS queries (Windows GetSystemTimes + PDH GPU Engine counters, macOS Mach
// host_statistics + IOKit IOAccelerator PerformanceStatistics, Linux /proc/stat
// + DRM sysfs / optional NVML) execute on a lazily-started worker thread only
// while `active` is true and at least one metric is enabled.
class SystemPerformanceMonitor final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY configurationChanged)
    Q_PROPERTY(bool sampleCpu READ sampleCpu WRITE setSampleCpu NOTIFY configurationChanged)
    Q_PROPERTY(bool sampleGpu READ sampleGpu WRITE setSampleGpu NOTIFY configurationChanged)
    Q_PROPERTY(double cpuUsagePercent READ cpuUsagePercent NOTIFY metricsChanged)
    Q_PROPERTY(double gpuUsagePercent READ gpuUsagePercent NOTIFY metricsChanged)

public:
    explicit SystemPerformanceMonitor(QObject* parent = nullptr);
    ~SystemPerformanceMonitor() override;

    bool active() const { return m_active; }
    void setActive(bool active);

    bool sampleCpu() const { return m_sampleCpu; }
    void setSampleCpu(bool enabled);

    bool sampleGpu() const { return m_sampleGpu; }
    void setSampleGpu(bool enabled);

    // Returns [0.0, 100.0] when available, or -1.0 when unavailable/inactive.
    double cpuUsagePercent() const { return m_cpuUsagePercent; }
    double gpuUsagePercent() const { return m_gpuUsagePercent; }

    // Pure helpers exposed for deterministic cross-platform unit testing.
    static std::optional<double> computeCpuPercent(std::uint64_t previousIdle,
                                                   std::uint64_t previousTotal,
                                                   std::uint64_t currentIdle,
                                                   std::uint64_t currentTotal);
    static double aggregateWindowsGpuInstances(std::span<const std::pair<QString, double>> instances);
    static std::optional<std::pair<std::uint64_t, std::uint64_t>> parseLinuxProcStatCpuLine(QStringView line);

signals:
    void configurationChanged();
    void metricsChanged();

private:
    class Worker;

    void syncWorkerState();
    void ensureWorkerStarted();
    void applySample(double cpuPercent, double gpuPercent);

    bool m_active { false };
    bool m_sampleCpu { false };
    bool m_sampleGpu { false };
    double m_cpuUsagePercent { -1.0 };
    double m_gpuUsagePercent { -1.0 };
    std::unique_ptr<QThread> m_workerThread;
    Worker* m_worker { nullptr };
};
