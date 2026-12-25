# PlayerGlassChrome（Apple / Infuse 风格视频播放器覆盖层组件）

## 模块定位

本模块将视频播放器覆盖层中复用的视觉原语从 `qml/Main.qml` 独立拆分至 `VibePlayer 1.0` QML 模块，用于统一现代（`trendy`）布局、传统（`traditional`）布局以及全部次级浮层（设置弹层、视频信息卡、IPTV 频道抽屉、缓冲提示胶囊、渲染器通知）的 Apple / Infuse 视觉语言：

- `qml/PlayerVectorIcon.qml`：面向视频播放器的 SF Symbols 风格矢量图标组件。
- `qml/PlayerGlassPanel.qml`：面向视频画面之上的 Apple 风格深色磨砂玻璃容器组件。
- `qml/SplitFlapText.qml`：机场大屏风格机械翻页数字/单位显示组件（双半页折叠 + 光影过渡，仅变动字符翻页，支持固定槽位右对齐与单翻页词牌模式）。

两者均在 `CMakeLists.txt` 中同时注册到主程序（`vibePlayerQT` 的 `qt_add_qml_module`）与集成测试（`app_viewmodel_state_test` 的 `test_desktop_qml` 资源），确保 Windows、macOS、Linux 与软件渲染测试环境下表现一致。

## `PlayerVectorIcon`

基于 Qt Quick `Canvas` 绘制的抗锯齿矢量图标，消除此前播放器中混用的 ASCII 字符按钮（`X`、`[ ]`、`CC`、`A`、`i`、`C`、`<`）。

### 属性

| 属性 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `kind` | `string` | `"play"` | 图标种类 |
| `iconColor` | `color` | `"#f5f5f7"` | 描边与填充主色 |
| `filled` | `bool` | `false` | 部分图标（如 `subtitles`）的实心激活态 |
| `strokeScale` | `real` | `1.0` | 线宽微调系数 |

### 支持的图标种类

- 导航与窗口：`back`、`close`、`chevronRight`、`plus`、`check`、`pip`、`restore`、`pin`、`pinned`、`fullscreen`、`exitFullscreen`
- 播放控制：`play`、`pause`、`rewind15`、`forward15`、`previous`、`next`
- 音量与媒体设置：`volumeHigh`、`volumeLow`、`volumeMute`、`subtitles`、`audioTrack`、`speed`、`settings`、`lock`、`unlock`、`info`、`channels`、`streamQuality`

## `PlayerGlassPanel`

用于覆盖在原生嵌入式 libmpv 视频窗口之上的深色半透明磨砂玻璃胶囊/卡片表面（配合 `PlayerOverlayWindow` 使用，避免被 `WS_CHILD` / `NSView` 原生视频层遮挡）。

### 属性

| 属性 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `surfaceOpacity` | `real` | `0.78` | 暗色基底不透明度（浮层弹框建议 `0.86–0.88`） |
| `cornerRadius` | `real` | `20` | 圆角半径 |
| `specularStrength` | `real` | `1.0` | 顶部高光与纵向玻璃光泽强度（`0` 可关闭光泽） |
| `tintColor` | `color` | `Qt.rgba(0.08, 0.085, 0.105, surfaceOpacity)` | 背景色调 |
| `rimColor` | `color` | `Qt.rgba(1, 1, 1, 0.16)` | 1px 半透明玻璃轮廓边 |

### 设计考量

- 玻璃光泽层与顶部 1px 高光条位于 `z: -2 / -1`，始终处于调用方子控件下方，不干扰布局或命中测试。
- 不依赖额外的窗口外部阴影扩边，因此 `PlayerOverlayWindow` 的 `x / y / width / height` 与视觉边界严格一致，保证弹出菜单与控制栏之间无重叠。
- 顶部与底部控制栏统一由 `playerPage.controlsReveal`（`0.0 ↔ 1.0`）驱动双向平滑显隐动效（顶部向下轻滑 10px + 渐显 + 0.985→1.0 景深缩放，底部向上轻浮 14px + 渐显 + 0.97→1.0 景深缩放；消失时反向下沉渐隐至全透明后才隐藏原生 `Tool` 窗口），并配合 `Qt.WindowDoesNotAcceptFocus`、悬停自动保活（`chromeHoverActive`）与 2px 指针防抖，杜绝 Windows 分层窗口闪帧、抢焦点及悬停超时循环抖动。

## 视频播放器 HUD 布局约定

### 现代布局（`trendy`）—— Infuse / Apple TV 分离式 HUD

1. **顶部悬浮条（`playerTopChromeWindow`，高度 `54px`，顶边距 `16px`）**
   - 窗口背景透明，仅绘制左右两侧悬浮磨砂胶囊，中间完整留空不遮挡视频。
   - 左侧自动避让 macOS 红绿灯区域（`root.macTrafficLightsInset`）；包含圆形返回按钮 + 片名/剧集双行信息胶囊（`selectedItemSeriesName · selectedItemSeasonEpisode` + `selectedItemName`，IPTV 时附带红色直播圆点；按下 Esc 触发退出确认时就地变形为内联确认胶囊）。
   - 右侧独立紧凑悬浮层（`playerTopMetricsWindow` / `topMetricsCapsule`，高度 `36px`，紧贴胶囊自身宽高不遮挡其余视频区域），整体右对齐，采用 `SplitFlapText` 实现机场大屏机械翻页数字与单位切换动效。支持在播放器设置中自由多选与组合显示项，按规范顺序排布并由每项独立固定宽度槽位求和得到胶囊总宽（全部取消勾选时自动隐藏）；同时支持「常驻显示右上角信息」（`playerHudAlwaysVisible`）开关，开启后在控制栏自动隐藏后仍常驻右上角（同时柔和降低磨砂底色不透明度以减少观影干扰，并在传统布局下同样生效）：
     - `fps`（帧率，默认开启）
     - `network`（实时网速，默认开启）
     - `cpu`（CPU 占用率）
     - `gpu`（GPU 占用率）
     - `cache`（已缓存时长）
     - `bitrate`（视频码率）
     - `clock`（当前时钟）
     点击胶囊从顶部锚点向下弹出视频信息卡。
   - Windows 自定义标题栏非全屏状态下，顶部中间空白区域支持直接拖拽移动窗口。

2. **底部悬浮控制胶囊（`playerBottomChromeWindow`，高度 `114px`，底边距 `22px`，最大宽 `920px`）**
   - 第一行：全宽苹果风进度条，两侧固定宽度时间戳避免跳秒引起滑块微抖，悬停或拖动时在光标上方显示时间预览气泡；右侧时间支持点击在「剩余时间 `-MM:SS`」与「总时长」之间切换并持久化至 `playerShowRemainingTime`（无时长的 IPTV 直播流显示 `● LIVE` 胶囊）。
   - 第二行三段式对称布局：左侧静音切换图标 + 精简音量条；正中绝对居中的 `rewind15` / 白色圆形 `play-pause` / `forward15` 播控组；右侧纯图标快捷栏（IPTV 频道、IPTV 线路 `objectName: "iptvStreamButton"`、字幕、音轨、倍速按钮——`1x` 时以 `speed` 矢量仪表盘图标与邻近按钮完全统一，非 `1x` 时显示居中数值激活胶囊、视频信息——点击从该按钮正上方弹出并共用平滑展开动效、播放器设置 `objectName: "playerSettingsButton"`，分割线后接画中画 `objectName: "miniPlayerButton"` 与全屏切换）。所有播放器控制按钮均不显示原生悬停黄框 ToolTip（保留无障碍 `Accessible.name`）。

3. **Infuse 风格标签化设置弹层（`playerTrackMenuWindow`）**
   - 保留 `playerTrackMenuRoot.revealProgress` 展开动效与 `iptvStreamMenu` 对象名。
   - 在已打开状态下点击底栏其它按钮（字幕 ↔ 音轨 ↔ 倍速 ↔ 设置 ↔ 线路）或切换视频信息锚点（底栏 `(i)` ↔ 右上实时指标）时，先由旧锚点快速收起至全透明（`130ms InOutCubic`），再静默重定位并从新按钮展开（`220ms OutCubic`），杜绝跨按钮瞬移跳帧与 DWM 残影；弹层打开时层级始终置于正在关闭的旧弹层之上。
   - 弹层顶部内嵌 Apple 分段标签栏（`字幕 · 音轨 · 倍速 · 设置`，IPTV 播放时自动增加 `线路`），内置滑动高亮胶囊（`200ms OutCubic`）与方向感知的内容平移渐显过渡（`210ms OutCubic`），可在不关闭弹层的情况下平滑切换类别。
   - 字幕、音轨与线路列表统一采用无框悬停胶囊 + 右侧 Apple 勾号（`check`）+ 编码徽标；倍速采用分段线性精密拖动条（`0.5x–2.0x` 占 60% 行程方便微调，`2.0x–5.0x` 平滑衔接，`0.05x` 步进），附带 `±0.05x` 微调按钮、一键复原 `1x` 徽标与可点击刻度标签（`0.5x / 1x / 1.5x / 2x / 3x / 5x`）。
   - **播放器设置面板（`playerSettingsPanel`，宽度 `404px`，最大高度 `456px` 可滚动）**：
     - **右上角实时显示**：两列对齐的深色磨砂玻璃磁贴网格（帧率 / 网速 / CPU / GPU / 已缓存 / 码率 / 时间），右侧统一对齐 Apple 绿色圆形勾选徽标与空心环状态，附「常驻显示右上角信息」开关（`playerHudAlwaysVisible`）与一键恢复默认，即时同步并持久化。
     - **画面与解码**：画面比例分段切换（适应 / 铺满 / 16:9 / 4:3，实时写入 `libmpv` `panscan` 与 `video-aspect-override`）、硬件解码（`hwdec`）、流畅补帧（`video-sync=display-resample` + `interpolation`）、单集循环（`loop-file`）。
     - **字幕与音频同步**：字幕缩放（`0.50x–2.00x`，持久化至 `playerSubtitleScale`）、字幕延迟与音频延迟步进微调（`±0.1s`，点击数值一键归零）。
     - **界面与渲染**：控制器风格切换（现代 / 传统）、剩余时间显示开关、Windows 平台 Vulkan 优先渲染后端开关（下次播放生效）。
   - 高度受限于 `topChrome` 下方至 `bottomChrome` 上方安全区（至少保留 `12px` 间距，避免 Tool 窗口重叠），默认窗口下 IPTV 7 条线路上限为 `440px`，缩至 `980×640` 时自动收缩并启用内部滚动。

### 传统布局（`traditional`）

- 保留底部居中单条紧凑 HUD（`traditionalPlayerControls`，`600×132`），并将容器与按钮统一升级为 `PlayerGlassPanel` 与 `PlayerVectorIcon`，保留 `traditionalMiniPlayerButton`、`traditionalIptvStreamButton` 与新增 `traditionalPlayerSettingsButton` 接口。

### 次级浮层

- `playerLoadingWindow`：精简为 `320×76` 居中悬浮磨砂胶囊，底部附 3px 细进度/流光条；画中画模式（`PictureInPicture.qml`）通过 `loadingOverlay` 在小窗覆盖层内同步展示紧凑型磨砂加载进度胶囊（`pipLoadingCard`），缓冲/跳转期间不依赖主窗口显示。
- `playerInfoWindow`：顶部增加分辨率 / 编码 / 源帧率规格徽标条，下方采用右对齐数值两栏指标表（包含 CPU 与 GPU 实时占用率，并在窗口可见时自动激活 `SystemPerformanceMonitor` 采样）。
- `playerIptvChannelWindow`、`playerLockWindow` 与 `videoOutputNotice`：统一改用 `PlayerGlassPanel` 与 `PlayerVectorIcon`；其中 `playerLockWindow`（`objectName: "playerLockButton"`）悬浮于播放器左侧居中位置（`40×40` 圆形磨砂按钮），点击锁定后自动隐藏并屏蔽其余播放器控件的鼠标唤醒，移动/点击鼠标仅拉起该锁按钮用于解锁。画中画模式（`PictureInPicture.qml`）左侧居中同样提供 `30×30` 锁按钮（`objectName: "pipLockButton"`），锁定后隐藏其余小窗控件并屏蔽拖拽、缩放、滚轮调音与双击还原，仅在鼠标移动时唤起锁按钮用于解锁。
