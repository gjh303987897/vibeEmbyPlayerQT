#include "utils/SystemPerformanceMonitor.h"

#include <QHash>
#include <QMetaObject>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <pdh.h>
#include <pdhmsg.h>
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#elif defined(Q_OS_LINUX)
#include <QDir>
#include <QFile>
#include <dlfcn.h>
#endif

namespace {
constexpr int kSampleIntervalMs = 1000;

QString windowsGpuEngineKey(const QString& instanceName)
{
    // Windows PDH GPU Engine instance names follow:
    //   pid_<N>_luid_0x..._0x..._phys_<P>_eng_<E>_engtype_<Type>
    // Strip the per-process prefix so processes sharing one hardware engine are
    // summed together, then take the max across engines (matching Task Manager).
    const auto luidPos = instanceName.indexOf(QStringLiteral("_luid_"), 0, Qt::CaseInsensitive);
    if (luidPos >= 0) {
        return instanceName.mid(luidPos + 1).toLower();
    }
    return instanceName.toLower();
}

#ifdef Q_OS_WIN
std::uint64_t fileTimeToUint64(const FILETIME& ft)
{
    return (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) | static_cast<std::uint64_t>(ft.dwLowDateTime);
}
#endif

#ifdef Q_OS_MACOS
std::optional<double> readMacGpuServiceUtilization(const char* serviceName)
{
    CFMutableDictionaryRef matchDict = IOServiceMatching(serviceName);
    if (!matchDict) {
        return std::nullopt;
    }

    io_iterator_t iterator = 0;
    if (IOServiceGetMatchingServices(MACH_PORT_NULL, matchDict, &iterator) != KERN_SUCCESS) {
        return std::nullopt;
    }

    double maxUtilization = -1.0;
    io_registry_entry_t entry = 0;
    while ((entry = IOIteratorNext(iterator)) != 0) {
        CFMutableDictionaryRef properties = nullptr;
        if (IORegistryEntryCreateCFProperties(entry, &properties, kCFAllocatorDefault, kNilOptions) == KERN_SUCCESS
            && properties) {
            const void* statsRaw = CFDictionaryGetValue(properties, CFSTR("PerformanceStatistics"));
            if (statsRaw && CFGetTypeID(statsRaw) == CFDictionaryGetTypeID()) {
                const auto stats = static_cast<CFDictionaryRef>(statsRaw);
                const CFStringRef keys[] = {
                    CFSTR("Device Utilization %"),
                    CFSTR("Renderer Utilization %"),
                };
                for (const auto key : keys) {
                    const void* numRaw = CFDictionaryGetValue(stats, key);
                    if (numRaw && CFGetTypeID(numRaw) == CFNumberGetTypeID()) {
                        double value = 0.0;
                        if (CFNumberGetValue(static_cast<CFNumberRef>(numRaw), kCFNumberDoubleType, &value)
                            && std::isfinite(value)) {
                            maxUtilization = std::max(maxUtilization, std::clamp(value, 0.0, 100.0));
                            break;
                        }
                    }
                }
            }
            CFRelease(properties);
        }
        IOObjectRelease(entry);
    }
    IOObjectRelease(iterator);

    if (maxUtilization < 0.0) {
        return std::nullopt;
    }
    return maxUtilization;
}
#endif

#ifdef Q_OS_LINUX
struct NvmlUtilization {
    unsigned int gpu;
    unsigned int memory;
};

class LinuxNvmlSampler {
public:
    ~LinuxNvmlSampler()
    {
        if (m_initialized && m_shutdown) {
            m_shutdown();
        }
        if (m_handle) {
            dlclose(m_handle);
        }
    }

    std::optional<double> sample()
    {
        if (!m_probed) {
            m_probed = true;
            init();
        }
        if (!m_initialized || !m_deviceGetCount || !m_deviceGetHandle || !m_deviceGetUtilization) {
            return std::nullopt;
        }
        unsigned int count = 0;
        if (m_deviceGetCount(&count) != 0 || count == 0) {
            return std::nullopt;
        }
        double maxGpu = -1.0;
        for (unsigned int i = 0; i < count; ++i) {
            void* device = nullptr;
            NvmlUtilization util {};
            if (m_deviceGetHandle(i, &device) == 0 && device && m_deviceGetUtilization(device, &util) == 0) {
                maxGpu = std::max(maxGpu, std::clamp(static_cast<double>(util.gpu), 0.0, 100.0));
            }
        }
        return maxGpu >= 0.0 ? std::optional<double>(maxGpu) : std::nullopt;
    }

private:
    using InitFn = int (*)();
    using ShutdownFn = int (*)();
    using DeviceGetCountFn = int (*)(unsigned int*);
    using DeviceGetHandleFn = int (*)(unsigned int, void**);
    using DeviceGetUtilizationFn = int (*)(void*, NvmlUtilization*);

    void init()
    {
        m_handle = dlopen("libnvidia-ml.so.1", RTLD_LAZY);
        if (!m_handle) {
            return;
        }
        const auto initFn = reinterpret_cast<InitFn>(dlsym(m_handle, "nvmlInit_v2"));
        m_shutdown = reinterpret_cast<ShutdownFn>(dlsym(m_handle, "nvmlShutdown"));
        m_deviceGetCount = reinterpret_cast<DeviceGetCountFn>(dlsym(m_handle, "nvmlDeviceGetCount_v2"));
        m_deviceGetHandle = reinterpret_cast<DeviceGetHandleFn>(dlsym(m_handle, "nvmlDeviceGetHandleByIndex_v2"));
        m_deviceGetUtilization = reinterpret_cast<DeviceGetUtilizationFn>(dlsym(m_handle, "nvmlDeviceGetUtilizationRates"));
        if (initFn && m_deviceGetCount && m_deviceGetHandle && m_deviceGetUtilization && initFn() == 0) {
            m_initialized = true;
        }
    }

    bool m_probed { false };
    bool m_initialized { false };
    void* m_handle { nullptr };
    ShutdownFn m_shutdown { nullptr };
    DeviceGetCountFn m_deviceGetCount { nullptr };
    DeviceGetHandleFn m_deviceGetHandle { nullptr };
    DeviceGetUtilizationFn m_deviceGetUtilization { nullptr };
};
#endif
} // namespace

class SystemPerformanceMonitor::Worker final : public QObject {
    Q_OBJECT

public:
    Worker() = default;
    ~Worker() override
    {
        cleanupPlatformResources();
    }

public slots:
    void configure(bool running, bool sampleCpu, bool sampleGpu)
    {
        const bool cpuTurningOn = sampleCpu && (!m_running || !m_sampleCpu);
        const bool gpuTurningOn = sampleGpu && (!m_running || !m_sampleGpu);
        m_running = running && (sampleCpu || sampleGpu);
        m_sampleCpu = sampleCpu;
        m_sampleGpu = sampleGpu;

        if (!m_timer) {
            m_timer = new QTimer(this);
            m_timer->setInterval(kSampleIntervalMs);
            connect(m_timer, &QTimer::timeout, this, &Worker::collect);
        }

        if (!m_running) {
            m_timer->stop();
            m_hasPreviousCpu = false;
            return;
        }

        if (cpuTurningOn) {
            m_hasPreviousCpu = false;
            primeCpuBaseline();
        }
        if (gpuTurningOn) {
            primeGpuBaseline();
        }
        if (!m_timer->isActive()) {
            m_timer->start();
        }
    }

signals:
    void sampleReady(double cpuPercent, double gpuPercent);

private slots:
    void collect()
    {
        if (!m_running) {
            return;
        }
        const double cpu = m_sampleCpu ? queryCpuPercent() : -1.0;
        const double gpu = m_sampleGpu ? queryGpuPercent() : -1.0;
        emit sampleReady(cpu, gpu);
    }

private:
    void primeCpuBaseline()
    {
        std::uint64_t idle = 0;
        std::uint64_t total = 0;
        if (readCpuCounters(idle, total)) {
            m_previousCpuIdle = idle;
            m_previousCpuTotal = total;
            m_hasPreviousCpu = true;
        }
    }

    double queryCpuPercent()
    {
        std::uint64_t idle = 0;
        std::uint64_t total = 0;
        if (!readCpuCounters(idle, total)) {
            return -1.0;
        }
        if (!m_hasPreviousCpu) {
            m_previousCpuIdle = idle;
            m_previousCpuTotal = total;
            m_hasPreviousCpu = true;
            return -1.0;
        }
        const auto percent = SystemPerformanceMonitor::computeCpuPercent(
            m_previousCpuIdle, m_previousCpuTotal, idle, total);
        m_previousCpuIdle = idle;
        m_previousCpuTotal = total;
        return percent.value_or(-1.0);
    }

    bool readCpuCounters(std::uint64_t& idle, std::uint64_t& total) const
    {
#ifdef Q_OS_WIN
        FILETIME idleFt {};
        FILETIME kernelFt {};
        FILETIME userFt {};
        if (!GetSystemTimes(&idleFt, &kernelFt, &userFt)) {
            return false;
        }
        idle = fileTimeToUint64(idleFt);
        // On Windows, kernel time already includes idle time.
        total = fileTimeToUint64(kernelFt) + fileTimeToUint64(userFt);
        return true;
#elif defined(Q_OS_MACOS)
        host_cpu_load_info_data_t cpuInfo {};
        mach_msg_type_number_t count = HOST_CPU_LOAD_INFO_COUNT;
        if (host_statistics(mach_host_self(),
                            HOST_CPU_LOAD_INFO,
                            reinterpret_cast<host_info_t>(&cpuInfo),
                            &count)
            != KERN_SUCCESS) {
            return false;
        }
        const auto user = static_cast<std::uint64_t>(cpuInfo.cpu_ticks[CPU_STATE_USER]);
        const auto system = static_cast<std::uint64_t>(cpuInfo.cpu_ticks[CPU_STATE_SYSTEM]);
        const auto nice = static_cast<std::uint64_t>(cpuInfo.cpu_ticks[CPU_STATE_NICE]);
        const auto idleTicks = static_cast<std::uint64_t>(cpuInfo.cpu_ticks[CPU_STATE_IDLE]);
        idle = idleTicks;
        total = user + system + nice + idleTicks;
        return true;
#elif defined(Q_OS_LINUX)
        QFile file(QStringLiteral("/proc/stat"));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return false;
        }
        const auto firstLine = QString::fromLatin1(file.readLine());
        const auto parsed = SystemPerformanceMonitor::parseLinuxProcStatCpuLine(firstLine);
        if (!parsed) {
            return false;
        }
        idle = parsed->first;
        total = parsed->second;
        return true;
#else
        Q_UNUSED(idle);
        Q_UNUSED(total);
        return false;
#endif
    }

    void primeGpuBaseline()
    {
#ifdef Q_OS_WIN
        if (!ensureWindowsPdhReady()) {
            return;
        }
        PdhCollectQueryData(m_pdhQuery);
#endif
    }

    double queryGpuPercent()
    {
#ifdef Q_OS_WIN
        if (!ensureWindowsPdhReady()) {
            return -1.0;
        }
        if (PdhCollectQueryData(m_pdhQuery) != ERROR_SUCCESS) {
            return -1.0;
        }
        DWORD bufferSize = 0;
        DWORD itemCount = 0;
        auto status = PdhGetFormattedCounterArrayW(
            m_pdhGpuCounter, PDH_FMT_DOUBLE, &bufferSize, &itemCount, nullptr);
        if (status == PDH_CSTATUS_NO_INSTANCE || status == PDH_NO_DATA) {
            return 0.0;
        }
        if (status != static_cast<PDH_STATUS>(PDH_MORE_DATA) || bufferSize == 0) {
            return -1.0;
        }
        std::vector<std::byte> buffer(bufferSize);
        auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
        status = PdhGetFormattedCounterArrayW(
            m_pdhGpuCounter, PDH_FMT_DOUBLE, &bufferSize, &itemCount, items);
        if (status != ERROR_SUCCESS) {
            return -1.0;
        }
        std::vector<std::pair<QString, double>> samples;
        samples.reserve(itemCount);
        for (DWORD i = 0; i < itemCount; ++i) {
            const auto cStatus = items[i].FmtValue.CStatus;
            if (cStatus != PDH_CSTATUS_VALID_DATA && cStatus != PDH_CSTATUS_NEW_DATA) {
                continue;
            }
            samples.emplace_back(
                items[i].szName ? QString::fromWCharArray(items[i].szName) : QString(),
                items[i].FmtValue.doubleValue);
        }
        return SystemPerformanceMonitor::aggregateWindowsGpuInstances(samples);
#elif defined(Q_OS_MACOS)
        if (const auto util = readMacGpuServiceUtilization("IOAccelerator")) {
            return *util;
        }
        if (const auto util = readMacGpuServiceUtilization("IOGPU")) {
            return *util;
        }
        return -1.0;
#elif defined(Q_OS_LINUX)
        QDir drmDir(QStringLiteral("/sys/class/drm"));
        double maxSysfs = -1.0;
        const auto cards = drmDir.entryList({ QStringLiteral("card[0-9]*") }, QDir::Dirs | QDir::NoDotAndDotDot);
        for (const auto& card : cards) {
            QFile busyFile(drmDir.filePath(card + QStringLiteral("/device/gpu_busy_percent")));
            if (!busyFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
                continue;
            }
            bool ok = false;
            const auto value = QString::fromLatin1(busyFile.readAll()).trimmed().toDouble(&ok);
            if (ok && std::isfinite(value)) {
                maxSysfs = std::max(maxSysfs, std::clamp(value, 0.0, 100.0));
            }
        }
        if (maxSysfs >= 0.0) {
            return maxSysfs;
        }
        if (const auto nvmlUtil = m_nvml.sample()) {
            return *nvmlUtil;
        }
        return -1.0;
#else
        return -1.0;
#endif
    }

    void cleanupPlatformResources()
    {
#ifdef Q_OS_WIN
        if (m_pdhQuery) {
            PdhCloseQuery(m_pdhQuery);
            m_pdhQuery = nullptr;
            m_pdhGpuCounter = nullptr;
        }
#endif
    }

#ifdef Q_OS_WIN
    bool ensureWindowsPdhReady()
    {
        if (m_pdhQuery && m_pdhGpuCounter) {
            return true;
        }
        if (m_pdhInitFailed) {
            return false;
        }
        if (PdhOpenQueryW(nullptr, 0, &m_pdhQuery) != ERROR_SUCCESS) {
            m_pdhInitFailed = true;
            return false;
        }
        // PdhAddEnglishCounterW avoids locale-specific performance counter names.
        if (PdhAddEnglishCounterW(m_pdhQuery,
                                  L"\\GPU Engine(*)\\Utilization Percentage",
                                  0,
                                  &m_pdhGpuCounter)
            != ERROR_SUCCESS) {
            PdhCloseQuery(m_pdhQuery);
            m_pdhQuery = nullptr;
            m_pdhGpuCounter = nullptr;
            m_pdhInitFailed = true;
            return false;
        }
        return true;
    }

    PDH_HQUERY m_pdhQuery { nullptr };
    PDH_HCOUNTER m_pdhGpuCounter { nullptr };
    bool m_pdhInitFailed { false };
#elif defined(Q_OS_LINUX)
    LinuxNvmlSampler m_nvml;
#endif

    QTimer* m_timer { nullptr };
    bool m_running { false };
    bool m_sampleCpu { false };
    bool m_sampleGpu { false };
    bool m_hasPreviousCpu { false };
    std::uint64_t m_previousCpuIdle { 0 };
    std::uint64_t m_previousCpuTotal { 0 };
};

SystemPerformanceMonitor::SystemPerformanceMonitor(QObject* parent)
    : QObject(parent)
{
}

SystemPerformanceMonitor::~SystemPerformanceMonitor()
{
    if (m_workerThread) {
        if (m_worker) {
            QMetaObject::invokeMethod(m_worker, "configure", Qt::QueuedConnection,
                                      Q_ARG(bool, false), Q_ARG(bool, false), Q_ARG(bool, false));
        }
        m_workerThread->quit();
        m_workerThread->wait();
        m_worker = nullptr;
    }
}

void SystemPerformanceMonitor::setActive(bool active)
{
    if (m_active == active) {
        return;
    }
    m_active = active;
    emit configurationChanged();
    syncWorkerState();
}

void SystemPerformanceMonitor::setSampleCpu(bool enabled)
{
    if (m_sampleCpu == enabled) {
        return;
    }
    m_sampleCpu = enabled;
    emit configurationChanged();
    syncWorkerState();
}

void SystemPerformanceMonitor::setSampleGpu(bool enabled)
{
    if (m_sampleGpu == enabled) {
        return;
    }
    m_sampleGpu = enabled;
    emit configurationChanged();
    syncWorkerState();
}

void SystemPerformanceMonitor::syncWorkerState()
{
    const bool shouldRun = m_active && (m_sampleCpu || m_sampleGpu);
    if (!shouldRun) {
        if (m_worker) {
            QMetaObject::invokeMethod(m_worker, "configure", Qt::QueuedConnection,
                                      Q_ARG(bool, false), Q_ARG(bool, false), Q_ARG(bool, false));
        }
        applySample(-1.0, -1.0);
        return;
    }

    ensureWorkerStarted();
    QMetaObject::invokeMethod(m_worker, "configure", Qt::QueuedConnection,
                              Q_ARG(bool, true), Q_ARG(bool, m_sampleCpu), Q_ARG(bool, m_sampleGpu));
}

void SystemPerformanceMonitor::ensureWorkerStarted()
{
    if (m_workerThread && m_worker) {
        return;
    }
    m_workerThread = std::make_unique<QThread>();
    m_workerThread->setObjectName(QStringLiteral("SystemPerfMonitor"));
    m_worker = new Worker();
    m_worker->moveToThread(m_workerThread.get());
    connect(m_workerThread.get(), &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &Worker::sampleReady, this, &SystemPerformanceMonitor::applySample, Qt::QueuedConnection);
    m_workerThread->start();
}

void SystemPerformanceMonitor::applySample(double cpuPercent, double gpuPercent)
{
    const double nextCpu = (m_active && m_sampleCpu && std::isfinite(cpuPercent) && cpuPercent >= 0.0)
        ? std::clamp(cpuPercent, 0.0, 100.0)
        : -1.0;
    const double nextGpu = (m_active && m_sampleGpu && std::isfinite(gpuPercent) && gpuPercent >= 0.0)
        ? std::clamp(gpuPercent, 0.0, 100.0)
        : -1.0;
    if (std::abs(m_cpuUsagePercent - nextCpu) < 0.05 && std::abs(m_gpuUsagePercent - nextGpu) < 0.05) {
        return;
    }
    m_cpuUsagePercent = nextCpu;
    m_gpuUsagePercent = nextGpu;
    emit metricsChanged();
}

std::optional<double> SystemPerformanceMonitor::computeCpuPercent(std::uint64_t previousIdle,
                                                                  std::uint64_t previousTotal,
                                                                  std::uint64_t currentIdle,
                                                                  std::uint64_t currentTotal)
{
    if (currentTotal <= previousTotal || currentIdle < previousIdle) {
        return std::nullopt;
    }
    const auto totalDelta = currentTotal - previousTotal;
    const auto idleDelta = currentIdle - previousIdle;
    const auto busyDelta = totalDelta > idleDelta ? totalDelta - idleDelta : 0;
    const auto percent = static_cast<double>(busyDelta) * 100.0 / static_cast<double>(totalDelta);
    return std::clamp(percent, 0.0, 100.0);
}

double SystemPerformanceMonitor::aggregateWindowsGpuInstances(
    std::span<const std::pair<QString, double>> instances)
{
    if (instances.empty()) {
        return -1.0;
    }
    QHash<QString, double> perEngine;
    bool hasFiniteSample = false;
    for (const auto& [name, value] : instances) {
        if (!std::isfinite(value) || value < 0.0) {
            continue;
        }
        hasFiniteSample = true;
        if (value == 0.0) {
            continue;
        }
        const auto key = windowsGpuEngineKey(name);
        perEngine[key] += value;
    }
    if (!hasFiniteSample) {
        return -1.0;
    }
    double maxEngine = 0.0;
    for (auto it = perEngine.cbegin(); it != perEngine.cend(); ++it) {
        maxEngine = std::max(maxEngine, it.value());
    }
    return std::clamp(maxEngine, 0.0, 100.0);
}

std::optional<std::pair<std::uint64_t, std::uint64_t>> SystemPerformanceMonitor::parseLinuxProcStatCpuLine(
    QStringView line)
{
    const auto trimmed = line.trimmed();
    if (!trimmed.startsWith(u"cpu")) {
        return std::nullopt;
    }
    const auto parts = trimmed.split(u' ', Qt::SkipEmptyParts);
    if (parts.size() < 5 || parts[0] != u"cpu") {
        return std::nullopt;
    }
    std::uint64_t total = 0;
    std::uint64_t idle = 0;
    const auto count = std::min<qsizetype>(parts.size(), 9); // cpu + up to 8 fields (user..steal)
    for (qsizetype i = 1; i < count; ++i) {
        bool ok = false;
        const auto val = parts[i].toULongLong(&ok);
        if (!ok) {
            return std::nullopt;
        }
        total += val;
        if (i == 4 || i == 5) { // idle + iowait
            idle += val;
        }
    }
    return std::make_pair(idle, total);
}

#include "SystemPerformanceMonitor.moc"
