# Navidrome 音乐服务

## 添加服务

打开桌面端服务页，点击加号，选择玫红色音符 **Navidrome**。填写服务器根地址、用户名和密码。例如服务器部署在 `https://music.example.org/navidrome`，直接填写这个地址，保留反向代理的路径前缀。客户端会附加 `/rest/<endpoint>.view`。不要填写网页的 `/app` 路径、查询参数或带凭据的地址。优先使用 HTTPS。

填写密码并保存时先执行 `ping`。验证成功后打开资料库。留空密码可保存配置，打开时再登录。自动登录使用系统凭据库，关闭后再次打开需手动输入密码。服务记录采用现有 SQLite 服务表和隐私卡片规则。新服务类型追加到枚举末尾，不改变现有类型的值。

## 交互和数据流

- `NavidromePage` 只负责显示和交互。使用已有的标题栏、主题、按钮、圆角图片和播放窗口。窄窗口中侧栏折叠为图标。搜索框按回车执行，返回键回到上一个资料库层级。
- 侧栏未选中项始终使用 `theme.elevatedHover` 的 RGB 值，鼠标移入和移出时仅改变透明度。直接从透明黑色插值会使浅色主题在动画中途短暂变暗。
- 点击侧栏时，共用的选中底色在 240 毫秒内滑到目标行。右侧保留原内容，收到新分区数据后，标题和列表淡入，列表沿切换方向滑入 14 像素。快速连点时以最后一次请求为准，失败或取消后选中位置回到实际页面。关闭页面动效后直接切换。
- `AppViewModel` 负责服务生命周期、凭据和当前播放。通过 `navidrome` 属性公开 `NavidromeViewModel`。媒体服务器的会话和 WebDAV 目录都不参与音乐库查询。
- `NavidromeViewModel` 维护当前页面、导航历史和独立播放队列。切换资料库页面不会替换正在播放的队列。播放歌曲时以当前曲目列表为队列，从所选曲目开始，随机播放仅打乱队列副本。播放期间左上角返回会缩到迷你播放器。退出服务会停止播放、清空队列并释放缓存。
- `NavidromeClient` 使用 Qt 网络栈，保留同源重定向和显式自签名证书策略。响应按 32 MiB JSON 和 4 MiB 单张封面限制，JSON 在后台解析。切换页面会忽略过期响应，退出时取消请求。

| 界面操作 | Subsonic 请求 |
| --- | --- |
| 现在就听、常听专辑、专辑 | `getAlbumList2` 使用 `newest`、`frequent`、`alphabeticalByName` |
| 专辑详情 | `getAlbum` 的 `song` |
| 艺术家及其专辑 | `getArtists`、`getArtist` |
| 播放列表 | `getPlaylists`、`getPlaylist` 的 `entry` |
| 创建播放列表 | `createPlaylist` 传入 `name` 和可选的重复 `songId` |
| 追加和移除歌曲 | `updatePlaylist` 传入 `playlistId`，追加使用重复的 `songIdToAdd`，移除使用 `songIndexToRemove` |
| 修改名称、描述和公开状态 | `updatePlaylist` 传入 `playlistId`、`name`、`comment` 和 `public` |
| 删除播放列表 | `deletePlaylist` 传入 `id` |
| 收藏和歌曲爱心 | `getStarred2`、`star`、`unstar` |
| 搜索 | `search3` 同时返回专辑、艺术家和歌曲 |
| 封面及原音频流 | `getCoverArt` 请求 512 像素，`stream` 使用 `format=raw` |
| 歌词 | `getLyricsBySongId` 按当前歌曲 ID 请求，附加 `enhanced=true` 获取可用的逐词时间 |

专辑和搜索按每类 36 项分页，多查询一项判断是否还有下一页。艺术家、歌单、收藏封面等没有分页参数的列表在本地按页展示。曲目行使用 ListView。常听专辑来自服务端已有的统计。当前版本未向服务器提交播放记录，也未实现离线下载或 CLI 端音乐浏览。

## 管理播放列表

- 在“播放列表”页点击顶部加号，输入名称可创建空歌单。进入可编辑歌单后，点击顶部铅笔修改名称、描述或公开状态。编辑窗口中的删除按钮需要二次确认，删除歌单会保留资料库中的歌曲。
- 点击歌曲右侧的加号可添加单曲。专辑详情中，歌曲标题行旁的列表加号添加整张专辑。点击顶部“多选”后可以选中当前页的多首歌曲，按原曲序添加。完整播放器和迷你播放器中的加号会记住点击时正在播放的歌曲。
- 歌曲行的添加、喜欢和移除按钮与专辑的添加按钮共用 `MusicActionButton`。圆形底板为 32 像素，点击区域为 42 × 42 像素。悬停时高亮，按下时收缩。服务器确认添加后，发起操作的按钮显示对勾约 1.4 秒。取消或失败时不显示对勾。收藏更新成功后，爱心随状态切换并回弹。关闭页面过渡动画后仍保留图标和颜色反馈。
- 添加窗口会独立获取全部歌单，可按名称搜索。点击可写歌单直接追加，或选“新建播放列表”将歌曲和名称一起提交。操作失败时窗口保留输入和选择。成功后刷新相关歌单页面，播放队列和进度保持不变。
- 服务端标为 `readonly` 的歌单（包括智能歌单）仅供浏览、播放和复制歌曲到其他歌单。缺少该字段时，仅在 `owner` 与当前用户名匹配时开放编辑。公开状态不授予编辑权限。服务器仍会校验每次写入。
- 在可编辑歌单中点歌曲右侧的减号，确认后按原始 `entry` 的零基位置移除该次出现。提交前重新读取歌单并比对曲序，发现变化时刷新页面并提示重新选择。查询和更新是两次独立请求，无法锁定其他客户端在这两次请求之间的修改。

写操作使用 OpenSubsonic 的 `formPost` 表单，保留重复的参数名和顺序。每次最多选择 50,000 首歌曲，服务器可设置更低上限。追加仅使用 `updatePlaylist`，避免携带已有 ID 的 `createPlaylist` 替换原歌单。写入期间禁用重复提交。连接超时时应先刷新歌单确认结果，再决定是否重试。

## 凭据和播放

每个 API 请求使用随机盐、用户名、UTF-8 密码与盐的 MD5 摘要进行 Subsonic 1.16.1 鉴权。密码仅在活动连接内使用和按用户设置保存到系统凭据库。网络错误只报告类别，避免记录包含签名的 URL。播放器通过现有本机代理读取流并转发 Range。代理启动失败时停止本次播放，签名地址不交给 libmpv，也不写入全局播放历史。

界面只接收临时本地封面 URL。封面请求按 ID 合并，缓存上限为 64 MiB、最多 256 个临时文件，退出服务清除。曲目缺少内嵌信息时回退到服务器标签和封面。播放、暂停、切歌、重复、音量和迷你播放器均复用已有音频播放流程。

## 正在播放

播放器和 WebDAV 共享[封面取色和播放队列](PlayerRuntime.md#music-artwork-and-play-queue)。当播放器没有内嵌封面时，服务提供的封面同样参与背景取色。队列按需加载可见曲目的缩略图，当前曲目复用播放器封面。折叠队列不会改变当前音频流或进度。

点按播放页左上角的返回按钮或按 Esc，封面与背景会收拢到迷你播放器。点按卡片的封面、曲名或歌手即可展开。拖动卡片后，下一次缩放会沿用新位置。切换时保留播放进度、暂停状态以及已打开的歌词或队列面板。关闭设置中的页面过渡动画后，两个方向都立即切换。

迷你播放器会沿用封面色，切歌后背景、播放按钮和进度条随新封面过渡。

## 同步歌词

在 Navidrome 播放页右上角点按对话气泡图标，歌词与播放队列共用封面右侧的空间。再点一次可收起。切换面板、浏览资料库和返回播放器都沿用原来的播放流。

- 有时间轴时，当前句随进度高亮。点击歌词会跳到该句，暂停时点击仍保持暂停。手动滚动可以预览，停止滚动约 4.5 秒后恢复跟随，也可以点“回到当前歌词”。
- 手动浏览时，`AudioLyrics` 暂停 [ListView 的高亮范围定位](https://doc.qt.io/qt-6/qml-qtquick-listview.html#highlightRangeMode-prop)，保留按播放时间计算的当前句。滚轮、拖动和惯性滚动结束后才开始计时。恢复时先启用 `ApplyRange`，再在下一轮事件循环定位到最新的当前句，避免松手时回弹。
- 只有普通文本时可以手动滚动，不提供跳转。没有歌词时显示空状态，请求失败时可以重试。歌词由当前 Navidrome 服务提供，客户端不会把歌名发给其他服务。
- `NavidromeViewModel` 按需加载，最多保留当前曲目的结果。切歌、停止播放和退出服务会使旧请求失效。歌词与资料库浏览使用独立请求序号，返回上一页不影响同步。歌词响应上限为 2 MiB，解析在工作线程完成。
- `src/services/navidrome/NavidromeLyrics` 独立于界面和播放器。传入 OpenSubsonic 响应体中的 `subsonic-response` 对象，优先选取第一份带有效时间的主歌词，否则回退到纯文本。每份最多 4096 行，单行最多 2048 个 UTF-16 码元。按 `start - offset` 计算毫秒位置，同一时间的双语行合并显示。缺失或倒序的时间不用于定位。
- `lineAt` 和 `sungLength` 二分查找当前行和已唱前缀。`timeAt` 返回可供进度条跳转的秒数。逐词效果需要服务端提供匹配的 `cueLine` 和有效的 UTF-8 字节区间。旧版逐行数据仍能同步。歌词以纯文本显示，逐词着色前会转义原文。

## 验证与依据

`AppViewModelStateTest::navidromeLibraryAndPlayback` 使用独立数据库、本地 HTTP 服务和静音 WAV，覆盖鉴权参数、反向代理路径、卡片保存、列表和详情、封面回退、播放、切歌、收藏、特殊字符搜索、艺术家分页以及错误密码。测试不需要真实账号。

该用例还检查播放列表的 POST 表单、空歌单、整张专辑创建、批量追加、只读和权限拒绝、重复提交、移除重复歌曲、曲序冲突、元数据更新和删除后导航。迷你播放器添加歌曲时，同时检查播放地址、暂停状态和播放队列。

`navidromeLyricsTiming` 检查正负偏移、同一时间的多行歌词、中文逐词区间、异常时间、纯文本与空响应。上面的播放测试同时覆盖按需请求、随进度更新、暂停跳转、重新展开、快速切换分区及缩小后切歌取色。测试向歌词列表发送双向滚轮事件，在滚动停止后检查位置，并验证手动返回、定时跟随和浏览中点击歌词。

- [Navidrome 官方兼容性说明](https://www.navidrome.org/docs/developers/subsonic-api/)
- [Navidrome 播放列表实现](https://github.com/navidrome/navidrome/blob/master/server/subsonic/playlists.go)、[创建](https://opensubsonic.github.io/docs/endpoints/createplaylist/)、[更新](https://opensubsonic.github.io/docs/endpoints/updateplaylist/)、[删除](https://opensubsonic.github.io/docs/endpoints/deleteplaylist/)
- [OpenSubsonic 鉴权与协议](https://opensubsonic.github.io/docs/api-reference/)
- [专辑列表](https://opensubsonic.github.io/docs/endpoints/getalbumlist2/)、[搜索](https://opensubsonic.github.io/docs/endpoints/search3/)、[音频流](https://opensubsonic.github.io/docs/endpoints/stream/)
- [Apple Music 资料库交互参考](https://support.apple.com/en-lb/guide/music/mus36265ad9/1.7/mac/27)
- [Apple Music 歌词及全屏播放交互](https://support.apple.com/zh-cn/guide/music/musf438ffc97/mac)
- [OpenSubsonic 歌词接口](https://opensubsonic.github.io/docs/endpoints/getlyricsbysongid/)、[时间偏移](https://opensubsonic.github.io/docs/responses/structuredlyrics/)、[逐词时间](https://opensubsonic.github.io/docs/responses/cue/)
