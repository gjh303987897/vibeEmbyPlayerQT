# 服务卡片扫光

`qml/ServiceCardSheen.qml` 负责在卡片内绘制扫光。调用方把 `sweepPosition` 从 `-1` 动画到 `1`，并提供卡片圆角半径和峰值透明度。`Main.qml` 继续管理 300 ms 悬停等待和 640 ms 扫光时长，以及主题对应的 16% 和 20% 峰值。

Qt Quick 的 `ShaderEffect` 使用 `service-card-sheen.frag` 计算渐变、斜边和一像素内缩的圆角裁切。进度改变时更新着色器参数，避免在每帧栅格化整张 Canvas 并上传纹理。Qt Shader Tools 在构建阶段将 GLSL 编译为 `.qsb` 并嵌入资源，供 Qt 的 Direct3D、Metal、OpenGL 和 Vulkan 后端选用。应用继续由 Qt 选择图形后端。

当 `GraphicsInfo.api` 为 `Software` 时，组件用 Canvas 绘制相同的渐变和轮廓。Windows WARP 走 Direct3D 着色器，像素处理由 WARP 在 CPU 上执行。

`qml_utility` 验证软件回退。Windows 的 `native_service_card_sheen` 用 D3D11 WARP 验证着色器可用性、亮度、斜边、圆角和待机状态。实机可使用 `QSG_INFO=1` 核对选择的设备，再以相同窗口尺寸和构建配置对比悬停扫光的进程 CPU 时间。
