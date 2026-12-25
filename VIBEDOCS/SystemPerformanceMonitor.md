# SystemPerformanceMonitor（跨平台异步 CPU / GPU 占用率采样模块）

## 模块定位

`SystemPerformanceMonitor`（`src/utils/SystemPerformanceMonitor.h` / `src/utils/SystemPerformanceMonitor.cpp`）是一个可复用的跨平台系统性能采样模块，用于在播放器右上角实时状态栏与视频信息弹层中展示宿主机的实时 CPU 与 GPU 占用率。

模块被编入 `VIBE_CORE_SOURCES`（见 `cmake/Cli.cmake`）与主程序 `vibePlayerQT`（见 `CMakeLists.txt`），不依赖 UI 层或 `libmpv`，可供任意 ViewModel 或后台服务直接复用。

## 设计原则

- **零 UI 线程阻塞**：所有操作系统性能计数查询与动态库调用均在惰性启动的独立工作线程（`SystemPerfMonitor`）上以 `1000ms` 周期执行，通过信号跨线程回报给主线程。
- **按需启动、无感休眠**：默认不启动后台线程；仅当 `active == true` 且 `sampleCpu || sampleGpu` 时启动工作线程并采样。退出播放或关闭 CPU/GPU 指标后立即暂停定时器并将读数复位为 `-1.0`。
- **原生系统接口**：
  - **Windows**：CPU 使用 `GetSystemTimes` 差值计算；GPU 使用 PDH 英文计数器 `\GPU Engine(*)\Utilization Percentage`（`PdhAddEnglishCounterW`，避免中文等本地化系统名称失效），按物理引擎聚合各进程占用后取所有引擎最大值（与任务管理器口径一致）。链接 `Pdh`。
  - **macOS**：CPU 使用 Mach `host_statistics(HOST_CPU_LOAD_INFO)` 差值计算；GPU 遍历 IOKit `IOAccelerator` / `IOGPU` 设备的 `PerformanceStatistics`（`Device Utilization %` / `Renderer Utilization %`）。链接 `-framework IOKit`。
  - **Linux**：CPU 读取 `/proc/stat` 汇总行差值计算；GPU 优先读取 `/sys/class/drm/card*/device/gpu_busy_percent`（AMD / Intel），无可用值时可选通过 `dlopen` 加载 `libnvidia-ml.so.1`（NVML）获取 NVIDIA GPU 占用率，无硬依赖。链接 `${CMAKE_DL_LIBS}`。

## 对外接口

### 属性（`QObject`）

| 属性 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `active` | `bool` | `false` | 采样总开关（离开播放器且信息面板关闭时置 `false`） |
| `sampleCpu` | `bool` | `false` | 是否采样 CPU 占用率 |
| `sampleGpu` | `bool` | `false` | 是否采样 GPU 占用率 |
| `cpuUsagePercent` | `double` | `-1.0` | `[0.0, 100.0]`；未启用或不可用时为 `-1.0` |
| `gpuUsagePercent` | `double` | `-1.0` | `[0.0, 100.0]`；未启用或不可用时为 `-1.0` |

### 纯函数辅助接口（用于跨平台确定性单测）

- `computeCpuPercent(previousIdle, previousTotal, currentIdle, currentTotal)`：校验计数器单调性并计算 `[0.0, 100.0]` CPU 占用百分比。
- `aggregateWindowsGpuInstances(instances)`：剥离 `pid_<N>_` 前缀按硬件引擎汇总再取最大值并钳位至 `[0.0, 100.0]`。
- `parseLinuxProcStatCpuLine(line)`：解析 `/proc/stat` 的 `cpu` 汇总行返回 `(idle+iowait, total)`。

## 在播放器中的接入方式

- `AppViewModel` 持有唯一实例，并通过 `syncSystemPerformanceMonitor()` 监听 `currentView`、`playerHudMetrics` 与视频信息弹层显隐（`setPlayerSystemMetricsActive(bool)`）：
  - 当处于播放器页面且右上角 HUD 勾选了 `cpu`/`gpu`，或打开了视频信息弹层时自动开启对应采样；
  - 其余时间保持停止，不产生任何系统性能查询开销。

## 验证测试

- `tests/QmlUtilityTest.cpp` -> `computesSystemPerformanceMetrics()`：覆盖 CPU 差值/边界/回绕、Windows GPU 引擎跨进程聚合与钳位、Linux `/proc/stat` 解析以及真实工作线程激活/停止生命周期。
