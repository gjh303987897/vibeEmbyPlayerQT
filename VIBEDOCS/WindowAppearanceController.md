# WindowAppearanceController

## 模块职责

`WindowAppearanceController` 位于 `src/app`，负责连接 Qt Quick 主窗口与平台窗口管理能力。它不接管窗口生命周期；关闭事件和托盘策略仍由现有 QML 与 `TrayController` 负责。

## 当前实现

- QML 根窗口通过 `attachWindow(QObject*)` 传入 `ApplicationWindow`。
- QML 在主题变化时调用 `applyTheme(QString)`。
- Windows 主窗口使用 `Qt.FramelessWindowHint` 隐藏系统标题栏。非 Emby 页面继续使用原有右上角窗口控制组。进入 Emby 内容页面后，最小化、最大化/还原和关闭按钮改由右上角小型半透明圆角悬浮控制组提供；鼠标在窗口顶部停留 0.5 秒后控制组从上沿滑入，不参与页面布局，离开后短暂延迟收起。
- 服务页将隐私、隐私卡片、更多工具、添加、编辑和设置收拢为窗口控制按钮左侧的紧凑图标组。图标组与窗口控制组统一使用 40 像素高度、8 像素圆角、相同边框和表面色，组间保留 8 像素安全间距。图标使用随主题着色的本地 Lucide SVG，并通过提示文字和无障碍名称保留操作含义。
- 保号任务和历史统计统一收进“更多工具”弹出菜单。菜单使用图标化选项、悬停/焦点反馈和短时缩放淡入动画，避免窗口宽度变化导致工具栏操作重新排列。
- Windows 应用工具栏通过不参与布局的 `DragHandler` 识别拖动手势，再由 `startSystemMove()` 调用 `QWindow::startSystemMove()`。Emby 内容子页面额外提供顶部拖动热区，现代播放器的视频顶部也提供独立拖动热区。这些热区避开窗口控制和业务按钮，普通点击仍由业务按钮处理。八个边缘/角落通过 `startSystemResize(Qt::Edges)` 交回系统处理，因此保留 Windows 吸附、跨屏拖动和原生缩放约束。
- 双击应用工具栏的页面标题区域切换最大化与还原；最大化和全屏时禁用边缘缩放热区。悬浮窗口控制组在全屏时隐藏。
- 无边框模式仍应用 Windows DWM 深色窗口属性，但通过 `DWMWA_COLOR_NONE` 关闭原生窗口边框，避免圆角外沿出现一像素亮线；系统阴影和圆角不受影响。原生标题文字和标题栏背景设置仅用于非无边框窗口。
- Windows 11 下通过 `DWMWA_WINDOW_CORNER_PREFERENCE` 请求 `DWMWCP_ROUND`，由 DWM 为应用四周提供标准原生圆角。最大化和全屏时由系统自动取消圆角；不支持该属性的旧版 Windows 会忽略请求并继续使用原有窗口外观。
- 所有平台都会请求 Qt Quick 窗口和内容场景重绘。
- macOS（`cocoa` 平台插件）通过封装在 `WindowAppearanceControllerMac.mm` 中的 AppKit 适配层启用原生一体化透明标题栏：
  - Qt 6.9+ 使用 `Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint` 将窗口内容扩展至标题栏。`QQmlProperty::write` 将 `ApplicationWindow.topPadding` 设为零并移除默认安全区绑定，其他三边沿用系统值。仅调用 `QObject::setProperty` 会保留绑定，窗口显示后工具栏会再次下移。
  - 窗口模式下，AppKit 启用 `NSWindowStyleMaskFullSizeContentView`，将标题栏背景设为透明并隐藏系统标题。macOS 11+ 在窗口没有工具栏时添加空的 `NSWindowToolbarStyleUnified` 工具栏，让 AppKit 垂直居中原生交通灯。实际业务按钮由 QML 绘制。
  - Qt 或 AppKit 任一方处于全屏状态时，移除本应用创建的 `VesperMainToolbar`，避免系统栏展开时空工具栏遮住 QML 按钮。两边都退出全屏后才恢复窗口模式的工具栏和交通灯留白。服务页在全屏时保留标题和操作组，视频播放页继续使用原有沉浸布局。
  - 同步 `NSWindow.appearance`（`NSAppearanceNameDarkAqua` / `NSAppearanceNameAqua`）与窗口背景色（`#0A0A0C` / `#F2F2F7`）跟随应用内明暗主题切换，避免系统深色模式 + 应用浅色主题时出现黑色标题栏割裂。
  - 动态测量 `NSWindowZoomButton` 右边界和 `contentLayoutRect` 顶部高度，通过 `titleBarLeftInset` 和 `unifiedTitleBarHeight` 暴露给 QML。全屏时两项归零。常规页工具栏高度限定为 52–56 个逻辑像素，主内容区顶距为 12。服务页隐藏副标题，标题靠左避让交通灯，操作组相对整个窗口居中。
  - 常规工具栏、沉浸首页、详情页和音频页复用 `MacTitleBarDragArea`。按钮优先处理点击，标题和空白区在左键按下时立即请求 `QWindow::startSystemMove()`。若平台拒绝，`moveWindowBy()` 根据当前局部坐标相对按下点的偏移移动普通窗口。双击调用 `performTitleBarDoubleClick()` 按系统偏好执行缩放、最小化或忽略。全屏时禁用拖动和双击。
  - `offscreen` 无头测试环境下跳过 Cocoa `NSView`/`NSWindow` 强转，保证 CI 与本地无头测试稳定。
- `attachChildWindow(QWindow* parent, QWindow* child)`：让 `child` 始终叠在 `parent` 正上方，供画中画控制层使用。macOS 上 `Qt.Tool` 窗口是 `NSPanel`，应用失去激活时会自动隐藏；transientParent 也不会把它排在同层级的父窗口之上。此外 Qt Cocoa 会给无边框窗口保留 `NSWindowStyleMaskResizable`，导致 AppKit 拦截边缘和角落拖拽并单独缩放控制层窗口、而视频小窗保持原尺寸。这里改用 AppKit 子窗口 `addChildWindow:ordered:NSWindowAbove`，移除父子窗口的 `NSWindowStyleMaskResizable`（由 QML 边缘和四角热区按视频比例统一缩放 `pip` 与 `overlay`），并设置 `hidesOnDeactivate = NO` 与 `ignoresMouseEvents = NO`（确保按钮淡出后低透明度热区仍可响应悬停和点击）。子窗口隐藏或窗口标志（如置顶状态）变化后可能脱离或重置，所以 QML 在控制层每次变为可见、置顶状态切换以及每次 `raise()` 之后都会重新调用。Windows 和 Linux 上该方法为空实现。

## 设计边界

- 无边框窗口及内置右上角窗口控制按钮只在 Windows 启用；macOS 保留系统原生红黄绿交通灯与全屏动画，Linux 继续使用系统原生窗口框架。
- QML 只负责按钮呈现、安全区避让和交互，系统移动/缩放/标题栏双击与原生窗口外观统一由 C++ 控制器提供。
- 内部关闭按钮调用 `ApplicationWindow.close()`，因此不会绕过最小化到托盘策略。
- 播放器沉浸/全屏状态隐藏应用工具栏，避免覆盖视频表面和播放器控制层。

## 验证

- Windows 125% 缩放下验证了应用工具栏布局、最大化、还原和最小化。
- 最大化前后窗口从 `1550x975` 进入 `2560x1380` 工作区，并能还原到原始位置和大小。
- macOS（Apple Silicon，Nix Qt 6.12.1 + Clang 21）验证了 `OBJCXX` + `AppKit` 编译链接以及 `app_viewmodel_state`、`qml_utility` 回归测试通过。
- macOS 下使用 `nix develop -c ./build-nix/app_viewmodel_state_test macUnifiedTitleBar` 验证原生窗口。该用例检查标题栏位置、操作组对齐、拖动和菜单点击。Cocoa 环境还会进入全屏，验证原生空工具栏已移除、QML 的“更多”菜单可打开和关闭，再退出全屏检查工具栏和交通灯留白恢复。CTest 的 `offscreen` 环境跳过原生全屏切换。
- 相关 Qt 接口：`QWindow::startSystemMove()`、`QWindow::startSystemResize()` 与 `Qt::FramelessWindowHint`。
- 相关 Windows 接口：`DwmSetWindowAttribute()`、`DWMWA_WINDOW_CORNER_PREFERENCE`、`DWMWCP_ROUND` 与 `DWMWA_COLOR_NONE`。
- 相关 macOS AppKit 接口：`NSWindowStyleMaskFullSizeContentView`、`titlebarAppearsTransparent`、`titleVisibility`、`NSWindowToolbarStyleUnified`、`NSTitlebarSeparatorStyleNone`、`NSAppearance` 与 `AppleActionOnDoubleClick`。

## 相关文件

- `src/app/WindowAppearanceController.h`
- `src/app/WindowAppearanceController.cpp`
- `src/app/WindowAppearanceControllerMac.h`
- `src/app/WindowAppearanceControllerMac.mm`
- `src/app/main.cpp`
- `qml/Main.qml`
