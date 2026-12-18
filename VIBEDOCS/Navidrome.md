# Navidrome 音乐服务

## 添加服务

打开桌面端服务页，点击加号，选择玫红色音符 **Navidrome**。填写服务器根地址、用户名和密码。例如服务器部署在 `https://music.example.org/navidrome`，直接填写这个地址，保留反向代理的路径前缀。客户端会附加 `/rest/<endpoint>.view`。不要填写网页的 `/app` 路径、查询参数或带凭据的地址。优先使用 HTTPS。

填写密码并保存时先执行 `ping`。验证成功后打开资料库。留空密码可保存配置，打开时再登录。自动登录使用系统凭据库，关闭后再次打开需手动输入密码。服务记录采用现有 SQLite 服务表和隐私卡片规则。新服务类型追加到枚举末尾，不改变现有类型的值。

## 交互和数据流

- `NavidromePage` 只负责显示和交互。使用已有的标题栏、主题、按钮、圆角图片和播放窗口。窄窗口中侧栏折叠为图标。搜索框按回车执行，返回键回到上一个资料库层级。
- 侧栏未选中项始终使用 `theme.elevatedHover` 的 RGB 值，鼠标移入和移出时仅改变透明度。直接从透明黑色插值会使浅色主题在动画中途短暂变暗。
- `AppViewModel` 负责服务生命周期、凭据和当前播放。通过 `navidrome` 属性公开 `NavidromeViewModel`。媒体服务器的会话和 WebDAV 目录都不参与音乐库查询。
- `NavidromeViewModel` 维护当前页面、导航历史和独立播放队列。切换资料库页面不会替换正在播放的队列。播放歌曲时以当前曲目列表为队列，从所选曲目开始，随机播放仅打乱队列副本。播放期间左上角返回会缩到迷你播放器。退出服务会停止播放、清空队列并释放缓存。
- `NavidromeClient` 使用 Qt 网络栈，保留同源重定向和显式自签名证书策略。响应按 32 MiB JSON 和 4 MiB 单张封面限制，JSON 在后台解析。切换页面会忽略过期响应，退出时取消请求。

| 界面操作 | Subsonic 请求 |
| --- | --- |
| 现在就听、常听专辑、专辑 | `getAlbumList2` 使用 `newest`、`frequent`、`alphabeticalByName` |
| 专辑详情 | `getAlbum` 的 `song` |
| 艺术家及其专辑 | `getArtists`、`getArtist` |
| 播放列表 | `getPlaylists`、`getPlaylist` 的 `entry` |
| 收藏和歌曲爱心 | `getStarred2`、`star`、`unstar` |
| 搜索 | `search3` 同时返回专辑、艺术家和歌曲 |
| 封面及原音频流 | `getCoverArt` 请求 512 像素，`stream` 使用 `format=raw` |

专辑和搜索按每类 36 项分页，多查询一项判断是否还有下一页。艺术家、歌单、收藏封面等没有分页参数的列表在本地按页展示。曲目行使用 ListView。常听专辑来自服务端已有的统计。当前版本未向服务器提交播放记录，也未实现歌单编辑、离线下载或 CLI 端音乐浏览。

## 凭据和播放

每个 API 请求使用随机盐、用户名、UTF-8 密码与盐的 MD5 摘要进行 Subsonic 1.16.1 鉴权。密码仅在活动连接内使用和按用户设置保存到系统凭据库。网络错误只报告类别，避免记录包含签名的 URL。播放器通过现有本机代理读取流并转发 Range。代理启动失败时停止本次播放，签名地址不交给 libmpv，也不写入全局播放历史。

界面只接收临时本地封面 URL。封面请求按 ID 合并，缓存上限为 64 MiB、最多 256 个临时文件，退出服务清除。曲目缺少内嵌信息时回退到服务器标签和封面。播放、暂停、切歌、重复、音量和迷你播放器均复用已有音频播放流程。

## 正在播放

播放器和 WebDAV 共享[封面取色和播放队列](PlayerRuntime.md#music-artwork-and-play-queue)。当播放器没有内嵌封面时，服务提供的封面同样参与背景取色。队列按需加载可见曲目的缩略图，当前曲目复用播放器封面。折叠队列不会改变当前音频流或进度。

## 验证与依据

`AppViewModelStateTest::navidromeLibraryAndPlayback` 使用独立数据库、本地 HTTP 服务和静音 WAV，覆盖鉴权参数、反向代理路径、卡片保存、列表和详情、封面回退、播放、切歌、收藏、特殊字符搜索、艺术家分页以及错误密码。测试不需要真实账号。

- [Navidrome 官方兼容性说明](https://www.navidrome.org/docs/developers/subsonic-api/)
- [OpenSubsonic 鉴权与协议](https://opensubsonic.github.io/docs/api-reference/)
- [专辑列表](https://opensubsonic.github.io/docs/endpoints/getalbumlist2/)、[搜索](https://opensubsonic.github.io/docs/endpoints/search3/)、[音频流](https://opensubsonic.github.io/docs/endpoints/stream/)
- [Apple Music 资料库交互参考](https://support.apple.com/en-lb/guide/music/mus36265ad9/1.7/mac/27)
