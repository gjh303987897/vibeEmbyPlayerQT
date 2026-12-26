# WebDavTransferPanel（Apple 风格文件传输仪表盘与动态卡片模块）

## 模块定位

`qml/WebDavTransferPanel.qml` 是从 `qml/WebDavPage.qml`（内联传输分区）与 `qml/Main.qml`（独立 `TransfersPage` 视图）中统一抽离的可复用 Apple / macOS Finder / Safari 风格文件传输面板组件，注册于 `VibePlayer 1.0` QML 模块（同时接入 `vibePlayerQT` 与 `app_viewmodel_state_test`）。

该组件仅负责页面展示、过渡动效与用户交互事件转发，全部队列调度、断点重试、文件数与速率聚合均继续由 C++ 层 `TransferManager` / `TransferTaskListModel` / `AppViewModel` 驱动。

## 对外属性接口

| 属性 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `theme` | `var` | 必填 | 当前深浅色主题 token 表 |
| `darkTheme` | `bool` | 必填 | 是否处于深色模式 |
| `vm` | `var` | 必填 | `AppViewModel` 实例 |
| `accentColor` | `color` | 必填 | 服务强调色（WebDAV 蓝色系） |
| `tFunc` / `formatBytesFunc` / `withAlphaFunc` | `var` | 必填 | 本地化文案、字节格式化与透明度辅助函数 |
| `showHeader` | `bool` | `false` | 是否渲染内置顶部标题与返回栏（独立 `TransfersPage` 开启，WebDAV 内联分区由外层对齐标题栏承载） |
| `showBackToServices` | `bool` | `false` | 是否展示返回上一级视图胶囊按钮 |
| `allowQuickUpload` | `bool` | `false` | 空列表态是否展示「上传文件 / 上传文件夹」快捷胶囊按钮 |
| `listBottomMargin` | `real` | `16` | 列表底部留白（后台音频迷你播放器激活时自动抬高至 `116`） |
| `activeListView` | `ListView` | 只读 | 当前激活的列表实例（主任务列表或文件夹子任务列表，供 `WebDavPage` 侧栏切换门控读取） |

## Apple 风格视觉与动效设计

1. **Bento 遥测仪表盘（三卡片式布局）**
   - **队列概览卡**：将「待完成 / 已完成 / 失败」整合为带状态圆点的三栏 Bento 卡片；有进行中任务时蓝色圆点柔和呼吸，任意计数变化时数字触发弹性微缩放（`1.0 → 1.15 → 1.0`，`OutBack`）。
   - **实时速率卡**：左侧圆角徽标在传输活跃时做方向性微幅浮动，右侧同时兼顾实时速度与平均速度（上传与下载并行时双行同时展示）。
   - **剩余数据轮播卡**：单方向传输时直显对应剩余字节；上传与下载同时进行时每 4 秒水平交叉滑移轮播，右上角提供动态页码指示点并支持点击即时翻转。

2. **macOS 单滑块分段状态筛选栏**
   - 进入文件夹批量传输详情时平滑展开高度与不透明度，内置单一悬浮滑块（`210ms OutCubic`）在「全部 / 未完成 / 已完成 / 失败 / 已取消」之间平滑滑移，悬停采用不透明度过渡避免透明色插值发黑。

3. **动态传输卡片（`appleTransferCardDelegate`）**
   - **Squircle 方向徽标**：`44×44` 圆角方块配双色柔和渐变；进行中任务外圈呈现呼吸光环且上传/下载箭头沿传输方向轻柔浮动；切换至完成态（`done`）时切换为对勾并触发弹性弹出动效；文件夹任务右下角附带镂空描边的文件数量角标。
   - **液态流光进度条**：无外框凹槽胶囊轨道，填充宽度 `240ms OutCubic` 平滑插值；处于 `running` 状态时叠加柔和的横向高光流光扫掠（暂停或完成后立即停止动画，空闲态零 GPU 开销）。
   - **矢量圆形操作组**：以 `Canvas` 抗锯齿矢量图标绘制重试（悬停微旋 `+40°`）、暂停/继续、取消（悬停柔和警示红高亮）与文件夹详情箭头（整卡悬停向右轻滑 `+3px`），消除平台字体字符基线偏移。

4. **列表推入与增删编排**
   - 主任务列表与文件夹子任务列表之间采用 macOS / iOS 导航视差推入（主列表左移 `-28%` 渐隐、详情列表从 `+35%` 滑入渐显），配合顶部标题交叉滑移。
   - 新增任务渐显，点击「清理已完成」时已完成卡片折叠高度渐隐、剩余卡片沿 `OutCubic` 平滑上移补位。
