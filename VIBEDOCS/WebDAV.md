# WebDAV 模块说明

桌面与 CLI 共用 `WebDavUploadPlanner` 的文件夹规划；CLI 的条件 PUT、目录
路径和下载无覆盖发布见 [CLI.md](CLI.md)、[SharedWorkflows.md](SharedWorkflows.md)。

## Audio player window controls

The WebDAV audio player has a dedicated top bar when the application uses a
custom title bar. Dragging the empty area of this bar calls the platform
window move API, so the frameless application window can be repositioned.
The top-left arrow is a back action: it returns to the WebDAV browser while
keeping audio playback active and showing the mini-player. It does not stop
playback. The red exit action in the queue panel remains the explicit command
for stopping audio playback.

## M3U8S metadata visibility

WebDAV also recognizes the single-file `.m3u8sp` TAR container. It remains one playable item; TAR members are never exposed as separate WebDAV entries. Playback requires byte-range responses (`206 Partial Content`) and a stable `ETag`; servers that return the whole object (`200`) are rejected for this format.

列表和网格只为已创建或复用的条目请求元数据，范围包含视图的缓冲区。音频模式不批量探测加密视频。两个显示开关继续独立控制识别码和源文件名的可见性。模型按 URL 同时更新完整列表和过滤后的行，切换模式后仍保留结果。

- 对于 `m3u8s_<64 位十六进制摘要>[_数字].m3u8sp`，后台按根清单摘要打开单个本地 TSSL。v4 包有效且长度匹配目录记录时，可直接返回短识别码和解密的源文件名，不额外请求远程文件。文件名和长度只能作为预览提示，同名等长替换可能显示旧信息。播放或导出 TSSL 时仍独立验证远端。
- 文件改名、缺少长度或本地匹配失败时，按 [M3U8SP 容器读取流程](EncryptedHlsTarContainer.md) 读取索引和最多 16 KiB 清单头。截断时只解析完整行，避免截断 UTF-8 字符。完整清单检查 SHA-256。索引中的清单摘要可定位 TSSL，核对索引摘要、文件长度、识别码和加密文件名后才显示源文件名。没有匹配包时仅展示识别码。
- 旧版 `.m3u8s` 先请求 16 KiB，服务器不支持 Range 或元数据不完整时回退到有大小限制的完整读取。按识别码查源文件名的请求共用一次后台 TSSL 索引构建，缺失项不会逐一触发全库扫描。
- 预览最多并发四项，相同请求合并。成功结果按服务 ID、用户名、URL、大小、ETag 和修改时间在内存中保留五分钟，按最近使用顺序最多保留 4096 项。缺少 ETag 和修改时间时不缓存。TSSL 目录刷新会使索引与预览缓存失效。瞬时错误在 300 和 600 毫秒后重试，失败不缓存。替换目录或退出服务会取消旧预览，播放请求独立运行。

See `bugFix/2026-07-13-16.05.00.md` for the bandwidth/GPU analysis this
replaced (per-file full reads, 16 MiB index prefixes, unbounded concurrency).

## 视频媒体信息探测

WebDAV 视频支持按需读取基础媒体规格。视频卡片进入可见区域时，详情抽屉打开时会
优先触发探测。任务通过 `WebDavMediaProbe` 访问现有的本地 `WebDavPlaybackProxy`，
再调用可用的 `ffprobe`，因此 WebDAV 用户名和密码不会传给子进程，也不会进入 QML
或播放 URL。每次只运行一个探测任务，队列最多保留 12 个可见窗口请求，切换目录或
离开服务会取消队列和当前进程，单个任务超时为 8 秒。

结果包括时长、分辨率、视频编码、音频编码、码率、HDR 标记以及音频和字幕轨数量。
`WebDavLocalStore` 按服务、规范化 URL 和 `ETag|Last-Modified|size` 版本保存结果，
文件发生变化后不会继续使用旧信息。ffprobe 不可用、远程服务器拒绝读取或探测超时
时，页面保留原有占位卡片并记录失败状态，不阻塞目录加载和视频播放。

WebDAV 页面使用轻量的 Vesper Apple 风格表面层，侧栏选中项、视频卡片、详情抽屉和
音乐区域共享圆角、半透明强调色和低对比边框。视觉层只使用现有主题 token，QML
不承担媒体探测、缓存或网络请求。

## 模块边界

WebDAV 下载相关功能拆成五层：

- `WebDavClient`：标准 WebDAV 请求与 XML 解析。
- `WebDavItemListModel`：目录条目模型与显示模式过滤。
- `CredentialStore`：WebDAV 密码的系统凭据存储。
- `WebDavDownloadPlanner`：单次遍历远程目录并生成本地下载计划。
- `TransferManager`：运行期后台上传/下载队列与进度统计。
- `AppViewModel`：服务卡片、目录导航、上传下载入口、播放入口的编排。

QML 只负责展示和交互，不直接发网络请求。

WebDAV 页面使用独立的中文文案表覆盖上传、下载、下载任务、目录加载和存储空间提示，未命中的键再回退到全局翻译表。

## 上传文件选择与生命周期

上传文件和文件夹统一使用 `FileDialogController`（详见 `FileSelection.md`），
优先使用系统原生选择器。控制器为选择框设置主 Quick 窗口的 transient parent 和
`Qt.WindowModal`，用堆对象持有其生命周期，通过 `QDialog::open()` 异步显示。
Windows 不再强制使用非原生界面，也不恢复无父窗口的同步静态调用。
Qt 官方明确指出 Windows 静态文件对话框会运行阻塞模态循环且不派发 `QTimer`，因此
在 Qt Quick 按钮回调中同步等待选择结果会妨碍正常事件处理。

QML 只调用 ViewModel 的选择入口；控制器完成选择后，由 C++ 把本地 URL 交给
`AppViewModel::uploadWebDavFiles()` / `uploadWebDavFolder()`；取消不会入队或跳转。
离开页面、切换服务器或隐藏/销毁主窗口时关闭选择器，C++ 收到结果后重新检查
当前页面、服务、目标目录及本地 URL，并只接受现存且可读的文件或文件夹。

文件夹上传通过 `QtConcurrent::run()` 在后台遍历，准备期间使用独立的
`webDavUploadPreparing` 状态显示进度指示并禁用重复选择。工作线程只持有本地路径与
远端目录的值副本，完成后由以 ViewModel 为上下文的 `QFutureWatcher` 回调在主线程
入队；服务、密码和远端根目录在选择时快照，避免扫描过程中导航改变上传目标。
清除或替换 WebDAV 会话会递增准备代次、通知扫描停止并复位准备状态，旧结果会被丢弃，
不访问已清除的服务。
任务顺序仍为根目录 MKCOL、按路径排序的子目录 MKCOL、文件 PUT。

官方接口依据：
[QFileDialog 原生支持与模式](https://doc.qt.io/qt-6/qfiledialog.html)、
[QDialog 异步显示](https://doc.qt.io/qt-6/qdialog.html#open)、
[QWindow transient parent](https://doc.qt.io/qt-6/qwindow.html#transientParent-prop)。

## 新建文件夹

WebDAV 文件页在“上传文件夹”旁提供“新建文件夹”按钮。点击后使用现有
`ModernDialog` 输入一个文件夹名称，支持 Enter 确认；取消或直接关闭输入框不会发送请求。
QML 只负责输入和展示，由 `AppViewModel::createWebDavFolder()` 编排创建操作。

名称校验和目标 URL 构造复用 `WebDavClient::childDirectoryUrl()`：去掉首尾空白，
拒绝空名称、`.`、`..`、路径分隔符及控制字符；中文、空格、`#`、`%`、`?`
按单个路径段进行编码，同时保留父目录已有的 URL 转义。创建目标始终是当前目录
的直接子文件夹，不自动创建多层目录。

`WebDavClient::createDirectory()` 异步发送不带请求体的标准 `MKCOL`，复用现有
认证、TLS 信任设置和 30 秒请求超时。只把 HTTP 201 视为创建成功；HTTP 405
不会作为成功吞掉，界面提示同名资源已存在或服务器不允许创建。权限不足、父目录
不存在和存储空间不足等失败沿用统一错误展示。

创建期间禁用重复点击并显示忙碌状态，成功后刷新当前列表。操作捕获服务和父目录；
用户切换目录后，旧请求不会刷新或报错到新目录。清除或替换服务时递增创建代次并
复位忙碌状态，忽略旧回调。输入框在离开 WebDAV 页面、切换服务或更换当前目录时关闭。
上传任务中的建目录重试语义仍由 `TransferManager` 独立处理。

`tests/WebDavClientTest.cpp` 验证特殊名称编码和非法名称校验，使用本地 HTTP 服务
验证 MKCOL 的成功/重名/权限/父目录/空间错误，以及创建后 PROPFIND 能显示新目录。

依据：[RFC 4918 §9.3 MKCOL](https://www.rfc-editor.org/rfc/rfc4918.html#section-9.3)、
[Qt QUrl 路径编码](https://doc.qt.io/qt-6/qurl.html#setPath)。

## 目录显示模式与独立浏览架构

WebDAV 浏览页面已独立拆分为 `qml/WebDavPage.qml`、`WebDavViewModel`、`WebDavAudioQueueModel`、`WebDavCoverCache` 与 `WebDavLocalStore`，其余非 WebDAV 模块保持零侵入：

- **独立侧栏与分区导航**：侧栏沿用滑移选中底色（使用 WebDAV 服务强调色），统一提供「全部文件 / 视频 / 音乐 / 收藏夹 / 最近访问 / 传输任务（含进行中计数）」六项导航，切换进入与退出「传输任务」与其余分区共用同一滑移选中条与两段式内容过渡动画（不跳出 WebDAV 页面，不中断后台音频）；「传输任务」内联分区与独立 `TransfersPage` 统一复用 `qml/WebDavTransferPanel.qml`（详见 [WebDavTransferPanel.md](WebDavTransferPanel.md)），提供 Apple Bento 遥测卡片、单滑块分段筛选、液态流光进度条、动态 Squircle 方向徽标与空态快捷上传入口；窄窗口自动折叠为图标。`WebDavClient::listDirectory` 在单次 `PROPFIND` 中同步解析 RFC 4331 `quota-available-bytes` / `quota-used-bytes`，仅当服务端返回有效容量时展示侧栏存储空间条，不增加额外请求。
- **面包屑、双向导航栈与快捷键**：路径采用可点击面包屑（超长路径自动折叠中间层级）并支持行内编辑（严格限制在服务根目录内）；前进/后退双向栈记录每级目录的滚动位置并自动恢复；支持 `Ctrl+F`（macOS `Cmd+F`）、`Ctrl+L`、`F5`、`Alt+←/→` 及鼠标侧键。
- **C++ 本地过滤、自然排序与视图虚拟化**：`WebDavItemListModel` 使用 `QCollator`（`numericMode=true`）实现文件夹优先的自然排序，支持按名称、修改时间（后台线程解析 RFC 2822 / ISO 8601 时间戳）、大小、类型升降序；搜索仅过滤当前目录且不发额外 `PROPFIND`，严格遵循 `webDavShowM3u8sIdentifier` / `webDavShowM3u8sSourceFileName` 开关，隐藏字段不参与搜索、提示或复制。**「全部文件」显示当前目录的子文件夹和全部文件；「视频」与「音乐」分区仅显示当前目录下符合要求的视频或音频文件，不显示文件夹。**全部文件与视频分区可独立切换列表/网格并按 `(serviceId, section)` 记住布局；视频网格保持单 `GridView` 虚拟化，继续观看行置于 `GridView.header`。
- **独立目录加载态**：拆出 `directoryLoading` / `refreshing` / `directoryError`，移除覆盖整页的遮罩；首次加载显示内容区骨架，刷新保留现有列表并旋转刷新图标，失败时在内容区提供重试与返回。
- **同目录封面缓存与继续观看**：`WebDavCoverCache` 基于当前目录已有列表零 `PROPFIND` 匹配同名图片、`poster.jpg`、`folder.jpg`、`cover.jpg`、`front.jpg`，最多 4 并发、单图上限 4 MiB、LRU 64 MiB 临时文件缓存，切换目录取消未完成请求，退出服务释放缓存。`WebDavLocalStore` 独立保存 WebDAV 布局偏好、视频观看进度/继续观看、已播音频标签缓存、收藏夹与最近访问，严格按 `serviceId` 与隐私模式隔离。
- **音乐浏览与独立播放队列**：进入「音乐」分区仅浏览当前目录中的音频文件（不显示文件夹，支持本地封面专辑头），点击歌曲、「播放全部」或「随机播放」才写入独立的 `WebDavAudioQueueModel` 并开始播放；切换目录、筛选或排序不中断后台音乐，曲目高亮按规范化 `QUrl` 匹配而非行号。保留旧版 `AppViewModel::setWebDavDisplayMode("audio")` 兼容路径。
- **右侧文件详情抽屉**：按需展开/收起，不重置列表位置，展示预览、播放/下载/收藏、路径/大小/修改时间/类型/播放进度，以及加密文件的源文件名、存储文件名、识别码复制和 TSSL 导出入口。

WebDAV 音频播放底层的循环与播放器能力继续沿用：

- 列表和网格均通过 `WebDavItemListModel` 与虚拟化视图渲染，目录条目较多时不会一次性创建全部节点。

音频模式的业务状态由 `AppViewModel` 管理：

- `WebDavClient` 根据标准 `getcontenttype` 的 `audio/*` MIME 类型与常见音频扩展名标记音频文件；`WebDavItemListModel` 只负责本地模式过滤。
- 音频队列复制当前目录中标记为音频的条目，保留 `WebDavClient` 已按名称排好的顺序。切换模式不重新发送 `PROPFIND`。
- 播放每一首时继续使用 `WebDavPlaybackProxy`，WebDAV 凭据不会暴露给 QML 或写入播放 URL 日志。
- 播放策略由 `webDavAudioRepeatMode` 保存：`off` 为顺序播放，末曲结束后停止；`one` 在正常 EOF 后重播当前曲目；`all` 在正常 EOF 播完末曲后回到第一首。
- 单个文件加载失败时记录错误并继续下一首。失败事件不触发单曲重播，也不会从失败的末曲回绕列表，避免服务器不可用时形成无限错误循环。
- 手动上一首/下一首在列表循环模式下可跨越队列首尾，顺序播放和单曲循环模式仍遵守队列边界。
- 音频加载、缓冲和定位状态显示在暂停/播放主按钮内部，不复用视频播放的全屏加载提示。`PlayerController` 在 `MPV_EVENT_START_FILE` 到 `MPV_EVENT_FILE_LOADED` / `MPV_EVENT_PLAYBACK_RESTART` 之间保持加载状态；`loadfile replace` 结束旧曲目的 `STOP` 事件不会提前清除新曲目的加载指示。
- QML 音乐播放器只展示当前曲目、进度、暂停、上一首、下一首、音量、循环模式和播放队列，并把用户操作转发给 C++ ViewModel，不在 QML 中计算或维护队列。传输控制与循环模式使用固定尺寸的本地绘制图标，避免平台字体差异改变图标外观。
- 音频播放器左上角返回和 Esc 只返回 WebDAV 文件页，不停止播放。播放器缩为右下角可拖动展板，并继续复用原 `MpvVideoItem` 的暂停、加载、进度和曲目状态；点击展板主体恢复完整播放器，展板上的退出按钮才会清空播放 URL、撤销代理流并停止音频。
- Windows 非全屏音乐页在右上角复用主窗口的最小化、最大化或还原、关闭按钮，与左侧返回按钮共用同一栏高度。缩到迷你播放器后由当前页面控制标题栏。macOS 和 Linux 沿用原生窗口控件。
- 完整播放器和迷你播放器共用 `PlayerController` 从 libmpv 的 `metadata` 读取的曲目信息。标题缺失时显示文件名。艺术家优先使用 `artist`，其次依次读取 `album_artist`、`albumartist`、`album artist`、`performer`，不区分大小写。完整播放器还显示专辑、流派、日期和音轨编号。切歌时先清空上一首的元数据。
- `PlayerController` 根据 libmpv `track-list/N/albumart` 识别音频内嵌封面，并通过客户端 API 的 `screenshot-raw video` 读取 BGR0 封面帧并转换为 RGB32。图片缩放后只写入播放器生命周期内的临时目录，不额外向 WebDAV 发起图片请求；切歌或停止时立即清除旧封面。
- 完整音频页与 Navidrome 共用[音乐播放布局和封面取色](PlayerRuntime.md#music-artwork-and-play-queue)。标题、艺术家、专辑和播放控件在大封面下方居中排列。右上角的列表按钮展开或收起播放队列，队列底部可切换循环模式。迷你播放器复用同一封面。无封面时显示音符占位，背景回到主题底色。
- 内嵌封面由 `PlayerController` 在 headless 音频模式下通过 `screenshot-raw` 截取图片轨道帧提取：抓取失败时先以 140ms 间隔快试 3 次，随后降频为 600ms 继续重试直到首帧真正可解码（总预算 18 次）；仅靠事件驱动的抓取点（video-reconfig / playback-restart）可能全部早于专辑封面轨道在 `track-list` 中标记，因此轨道挂载时还会直接补发一次抓取；此前“短突发失败即永久放弃”的策略会在 WebDAV 慢响应下随机导致封面不显示。
- 两种播放器复用 `PosterImage` 显示同一张本地临时封面。硬件渲染时，圆角矩形通过 `layer.enabled` 为 `MultiEffect` 提供遮罩纹理。Qt Quick 软件渲染时使用 `Canvas` 裁剪。两条路径均按比例居中裁切，并保留外框和无封面时的音符占位。
- 迷你播放器的进度条使用带内边距的圆角轨道，不再贴住组件底边，因此拖动展板或不同缩放比例下都不会越过外层圆角。
- 迷你播放器必须作为页面根容器（`mainPageRoot`）的直接子项而不是 `ColumnLayout` 子项
  实例化：它是 `z: 200` 的悬浮覆盖层，若处于布局行中，缩小可见后会在页面栈下方占用
  94px 布局行，导致音频列表等页面底部被截断、出现空白带。

标准 WebDAV `PROPFIND` 不定义视频画面预览地址。当前缩略图由 QML 本地绘制为文件夹/视频视觉卡片，不额外读取远程视频数据，避免目录浏览触发大量媒体流量或阻塞 UI。未来如增加真实画面缩略图，应单独实现跨平台异步缩略图缓存服务，不得在 QML 中下载或解析视频。

## 协议实现

当前使用标准 WebDAV 方法：

- `PROPFIND` + `Depth: 1`：列出当前目录。
- `PROPFIND` + `Depth: 0`：获取单个资源信息。
- `MKCOL`：创建远程目录。
- `GET`：下载文件。
- `PUT`：上传文件。

认证使用 Qt 的 `QNetworkAccessManager::authenticationRequired`，由 `QAuthenticator` 处理 Basic/Digest。

## 凭据策略

SQLite 不保存 WebDAV 密码。

当前策略：

- Windows：使用 Credential Manager。
- 其他平台：返回不可用，自动降级为每次输入密码。

后续如果增加 macOS/Linux 支持，应继续放在 `CredentialStore` 内，不要把平台代码泄漏到 ViewModel 或 QML。

## 传输任务

`TransferManager` 是运行期队列：

- 任务类型：上传、下载、远程建目录。
- 支持进度、状态、单文件/总任务暂停与恢复、失败或取消重试、取消。
- 页面命名为“传输任务”（中文文案 `action.transfers` / `transfers.title` /
  `transfers.empty`；英文对应 Transfers），覆盖下载与上传两类任务。
- 剩余量瓦片（`TransferRemainingSummaryBlock`）自动识别当前活动方向：只有下载时显
  示“剩余下载量”，只有上传时显示“剩余上传量”；两者同时在跑时每 4s 左右横滑轮换
  （下载向左滑出、上传从右滑入，反之对称，240ms `OutCubic`），并允许鼠标点击立即切
  换且重置轮换节奏；活动方向由 `TransferManager::hasActiveDirection`（未完成的顶层
  任务）判定，上传剩余量走 `remainingBytesForDirection("upload")`。任务行内的分组剩
  余量标签同样按 `direction` 使用两个独立键。
- `TransferManager` 写入模型的 `detail` 是机读英文（同时供日志使用）：行组件用
  `localizedDetail()` 把已知字面量（Waiting/Running/Paused/Canceled）与模式（Retry
  attempt、Retrying in N s、x / y files）映射到 `transfers.detail*`/`retryAttempt`/
  `retryingIn`/`filesProgress` 文案键，修复中文界面局部显示英文的问题；自由格式的
  网络错误文本无映射，保持原样。
- 上传任务行不展示 WebDAV 目标 URL：传输中显示由剩余字节与实时速度推算的预计完成
  时刻（`transfers.finishAt`，速度未知时文件夹组回退到“已完成/总数 个文件”、单文件
  显示计算中），其它状态回退到 detail 文本；文件夹明细里的 mkdir 子项同样不显示
  目标 URL；单文件传输速率按方向显示↑/↓箭头。
- 任务行进度条为 `TransferTaskRow` 内的自定义胶囊条，不用默认 `ProgressBar`：
  圆形轨道（theme.input 底 + 描边），填充按任务状态色水平渐变（左 45% 透明→右
  全色），宽度过渡用 240ms `OutCubic` Behavior 避免逐次进度回调造成的跳变，
  运行中至少保留 5px 小胶囊表示“活着但 stalled”，右侧紧跟状态色百分比读数；
  `mkdir` 任务不显示进度条。
- 上传的字节量在入队前就全部已知（本地 stat），因此上传总量/剩余量永不用 -1 哨兵值：
  单文件与组总任务都把负值钳为 0、溢出饱和，多文件上传的“剩余上传量”不会因某个请求
  大小溢出而长时间显示“计算中”（下载保留 -1 未知语义，因为远端大小可能真未知）。
- “清除已结束”不用全量 reset：`TransferTaskListModel::removeTasks()` 按连续段发
  removeRows，列表 `remove` 过渡先淡出再用 `collapsingToZero` 标志把行高压到 0（行内
  Behavior 动画，避免直接动画 height 与 implicitHeight 绑定互斥导致回弹），其余行经
  `removeDisplaced` 平滑上移；因 reuseItems 会缓存 delegate 使 remove 过渡失效，任务
  列表已关闭 reuseItems。
- 只有**文件夹**才会成为可展开的总任务（多文件组）；单文件上传与单文件下载都是平铺
  行，不能进入子页面。`enqueueDownload`/`enqueueDownloads` 对单文件请求直接走
  `enqueue()` 平铺路径（不再包一层单子项组），`enqueueUploads` 对单文件上传同样如此。
  这保持传输页原有结构：只有文件夹（及 m3u8s 打包上传）显示行展箭头与下钻页。
- 上传与下载对称：单文件上传（含 m3u8s 打包上传）仍是独立平铺行；“上传文件夹”通
  过 `enqueueUploads` 生成一个上传总任务，根目录/子目录的 MKCOL 也作为子任务入组（
  排在全队最前，保证目录先于子文件创建），子任务标题用相对路径而非 URL；组状态已
  统一为 `GroupState`（`isUpload` 区分），取消/暂停/恢复/重试/进度聚合全部复用同一条
  管线；上传组的取消与清理永不删除本地源文件或远端目录（仅下载组清理半成品）。
- 打开文件夹明细不再原位换模型，而是把任务列表与子文件列表作为两页左右横滑交接
  （`TransferListDelegate` 共享委托，用 `model.xxx` 显式绑定——在委托里重声明
  `required property` 会遮蔽 TransferTaskRow 同名属性导致整行空白；进入时任务页左
  移、子项页从右滑入，260ms `OutCubic` + 200ms 淡变，返回时反向）。
- 文件夹中的实际文件作为总任务的子任务保存，下载页默认只展示总任务，进入总任务后才展示逐文件进度。
- 文件明细页提供全部、未完成、已完成、失败、已取消五种等宽筛选；未完成包含等待中、传输中、自动重试等待中和已暂停状态。
- 总任务暂停会暂停其全部排队和运行子任务；单文件暂停只影响对应子任务，其他文件继续按并发队列执行。
- Qt `QNetworkReply` 没有可保留当前 GET 连接的暂停接口。运行中下载暂停时调用 `abort()`、关闭并删除不完整文件；恢复后从该文件开头重新下载。排队中的文件暂停不会发起网络请求。
- 重试只重新排队状态为失败或已取消的文件，已经完成的文件不会重复下载；总任务的重试按钮会重试该任务中的全部失败或已取消文件，文件明细的重试按钮只重试对应文件。
- 单文件取消会关闭活动写入并删除对应本地文件；总任务取消会移除排队任务、中止运行任务，并删除该任务已产生的全部本地文件，文件夹下载会清理本次规划得到的独立目标目录。
- 取消后的下载定义会保留到用户清除已结束任务，因此完成本地清理后仍可重做；重试时会重新创建已被总任务取消删除的目标目录。
- 桌面默认队列不使用 HTTP Range，也不跨应用重启恢复暂停任务。CLI 可通过
  retainPartial/resumeEtag 请求保留独立暂存，强 ETag 配合 Range/If-Range；
  200 安全截断重下，206 检查偏移。持久检查点由 CLI 宿主维护，见
  [CliBackgroundTasks.md](CliBackgroundTasks.md)。
- 文件夹上传会把远程目录创建和文件上传按队列执行。
- 上传文件任务支持暂停、继续、取消和重新上传。运行中暂停会中止当前 `PUT` 并释放本地只读文件，继续时从文件开头重新上传；排队中的上传可直接暂停而不发起请求。
- 取消或上传失败后会保留本地源文件与任务定义，用户可在清除已结束任务前重新上传。远程建目录任务不提供暂停，取消上传也不会删除本地源文件。
- 网络级临时错误（连接被远端关闭、连接超时、临时网络故障等）以及 408/423/425/429/502/503/504 等临时 HTTP 响应会自动重试最多 3 次（总计最多 4 次尝试），重试间隔按 1 秒、2 秒、4 秒递增；任务在等待期间显示 `retrying`，日志会记录尝试次数、退避时间和错误原因。其他 HTTP 业务错误仍保留为可手动重试的失败任务。423 的成因：客户端中止 PUT/MKCOL 后，服务端处理器仍会运行到自行发现断连，期间 x/net/webdav 对目标路径持有每请求临时锁，立即重新上传同一路径会撞上这把残留锁；退避重试即可自愈（rclone serve webdav 与 Go x/net/webdav 同构，IIS 等其他服务的锁冲突同理）。
- 第一版不支持上传断点续传或分块续传协议；暂停和自动重试都会重新打开源文件并从头发起完整 `PUT`，不会续传已发送的字节。
- 下载任务最多同时执行 3 个；上传和远程建目录保持独占串行，避免改变文件夹上传顺序。
- 多文件下载使用一次批量模型插入，进度更新只刷新对应行，并限制为约每 120 毫秒发布一次。
- 传输连续 60 秒没有数据或进度时会超时；失败或取消的下载会删除不完整文件，上传任务始终保留本地源文件。
- 下载页使用虚拟化 `ListView`，不会因任务数增加而一次性创建全部 QML 行。

下载统计口径：

- 当前速度：按下载与上传两个方向分别展示；各方向为正在运行任务的瞬时采样速度之和，采样周期约 500 毫秒。
- 平均速度：按下载与上传两个方向分别展示；单个总任务从首个文件开始，以累计字节数除以实际经过时间。
- 剩余下载量：所有子任务可确认总大小时，以总字节数减去已完成字节数；任一文件大小未知或累加溢出时显示“计算中”。
- 顶层待完成、已完成、失败/取消计数按总任务统计，不会把一个文件夹中的每个文件重复计数。
- 下载统计行按固定权重分配列宽，列宽只随页面宽度变化，不受计数、速度或剩余大小文本变化影响。

`TransferTaskListModel` 分别承载顶层任务和当前选中总任务的文件明细。QML 通过 ViewModel 暴露的选择接口切换模型，不持有或计算下载业务状态。

统计实现遵循 Qt 的 `QNetworkReply::downloadProgress` / `uploadProgress` 约定：无法预知的 `bytesTotal` 为 `-1`，收到可确认总量后再更新剩余下载量。平均速度使用 `QElapsedTimer` 的单调计时结果计算，暂停期间不计入总任务平均速度时间。上传通过 `QNetworkAccessManager::put(request, QIODevice*)` 读取本地文件；Qt 官方接口确认 `abort()` 会中止操作并仍触发 `finished()`：<https://doc.qt.io/qt-6/qnetworkreply.html#downloadProgress>、<https://doc.qt.io/qt-6/qnetworkreply.html#uploadProgress>、<https://doc.qt.io/qt-6/qnetworkreply.html#abort>、<https://doc.qt.io/qt-6/qnetworkaccessmanager.html#put>、<https://doc.qt.io/qt-6/qelapsedtimer.html>。

## 文件夹下载规划

`WebDavDownloadPlanner` 使用标准 `PROPFIND` + `Depth: 1` 逐层遍历文件夹：

- 最多并发读取 4 个远程目录。
- 在同一次遍历中同时收集文件、空目录和总大小，不再先估算大小再重复扫描下载内容。
- 对远程名称进行本地文件名清理，并为重名文件或目录预留唯一目标路径。
- 规划完成后先创建本地目录，再把全部文件一次性加入下载队列。

RFC 4918 允许客户端使用一系列 `Depth: 1` 请求遍历集合，以兼容拒绝 `Depth: infinity` 的服务器：<https://www.rfc-editor.org/rfc/rfc4918>。

## 播放

WebDAV 视频和音频播放都通过本地 `WebDavPlaybackProxy` 把远程内容交给 libmpv。视频使用窗口嵌入；音频使用不创建视频窗口、但保留音频输出的 headless libmpv 实例。音频专用实例在播放器页面因 `StackLayout` 导航变为不可见时仍继续运行，只有播放源被清空、用户显式退出或组件销毁时才停止。

需要认证时，播放代理通过 `QNetworkAccessManager` 和 `QAuthenticator` 访问远端，libmpv 只读取本机回环地址。QML 和 libmpv 都不会接触 WebDAV 密码。

注意：

- 不要记录密码到日志。
- 离开播放时清空临时播放凭据。

## 下载安全检查

下载前会检查目标磁盘空间：

- 单文件使用 `getcontentlength`。
- 文件夹在下载规划的同一次递归 `PROPFIND` 中累计总大小。
- 若空间不足，弹警告但允许继续。
- 若大小无法确认，弹警告但允许继续。

本地重名文件使用自动重命名，规则为：

- `file.ext`
- `file (1).ext`
- `file (2).ext`

文件夹同理。

## CLI 文件操作和传输策略

WebDavClient::mutate 使用标准 DELETE/COPY/MOVE，目标 Destination 必须同源，
Overwrite 默认 F，显式覆盖为 T，Depth 为 infinity；207 多状态结果不视为全部成功。
CLI remove 需要确认并拒绝根目录；mkdir --parents 逐级 stat/MKCOL。
下载 --overwrite 在最终发布时使用 QSaveFile；默认不覆盖重命名保护竞争。
前台 --resume 或后台任务保存 ETag/摘要和暂存，桌面调用保留原有默认行为。
PROPFIND 新增 getetag 属性，WebDavItem 的 etag 提供恢复时的修订校验。

EncryptedHlsPlaybackProxy::cancelNetworkRequests 中止当前远程准备请求，
让正常的完成回调报告失败；CLI stop 等待回调清理后退出宿主。
本地准备使用现有有界工作线程读取。桌面没有调用新增取消接口。

## M3U8S remote export

The M3U8S manager can package into a temporary local staging directory and
upload the completed package to a selected directory from a saved WebDAV
service. Directory browsing is performed by `WebDavClient` using `PROPFIND`
with directory depth 1; QML only consumes the exposed directory model.

The export flow exposes packaging and upload progress separately. Uploads use
the existing `TransferManager` `PUT` queue and its `taskProgress` signal. A
local fallback directory is required for WebDAV exports: failed uploads are
copied there, and successful uploads may also be retained there by the user.
For directory-format packages, `MKCOL` tasks are queued for the package tree
before its files are uploaded. WebDAV credentials continue to come from
`CredentialStore` and are never exposed to QML or written to logs.

## Transfer-driven directory refresh

`TransferManager::remoteWriteCompleted(serviceId, remoteUrl)` reports successful
PUT/MKCOL operations only. Downloads, failures and cancellation do not emit it.
The desktop schedules a 200 ms single-shot refresh only when that operation
changes the currently displayed service and directory. A burst of writes restarts
the timer and coalesces into one PROPFIND. The timer rechecks the page, service and
directory before requesting, so navigating away discards pending refreshes.
MKCOL's optional trailing slash is removed before resolving its parent. Existing
manual refresh and folder-creation refresh remain available.

Tests verify signal filtering for upload/download/failed MKCOL, and actual desktop
uploads verify both one directory read per burst and discarded reads after
navigation. TSSL catalogue/page refreshes already use background workers and are
independent of this timer.
