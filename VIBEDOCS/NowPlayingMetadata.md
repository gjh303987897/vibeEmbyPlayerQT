# 当前播放媒体信息

[`NowPlayingMetadata`](../src/app/NowPlayingMetadata.h) 为桌面托盘和 macOS 系统媒体控制提供同一份展示信息。调用方在主线程调用 `NowPlayingMetadata::from(model, player)`，获得当前快照。它不保存播放器指针，不发起网络请求，也不读取文件。

## 取值规则

| 字段 | 视频和直播 | 音频 |
| --- | --- | --- |
| `title` | 当前项目或频道名 | 优先使用内嵌标题，缺失时使用播放队列中的名称 |
| `artist` | 剧集所属的系列名 | 优先使用内嵌艺术家，其次使用 Navidrome 队列的艺术家 |
| `album` | 留空 | 优先使用内嵌专辑名，其次使用 Navidrome 队列的专辑名 |
| `coverId` | 留空 | Navidrome 当前曲目的封面标识，仅供现有 macOS 封面逻辑使用 |

隐私模式下四个字段全部留空，调用方显示通用标题 Vesper，并且不再追加季集信息或封面。展示文本会合并空白字符，过滤完整地址、绝对路径以及带有 `api_key=` 或 `token=` 的内容，每个字段最多保留 512 个字符。不要用播放地址填充空标题。

## 消费方与验证

[桌面托盘](DesktopLifecycle.md) 根据菜单宽度截断长标题，Windows 使用纯文本标签，Linux 转义菜单助记符。[macOS 系统媒体控制](MacMediaControls.md) 保留既有的封面加载和播放控制流程。各消费方根据播放器信号决定何时刷新或清空快照。

`AppViewModelStateTest` 中的 `windowsTrayPlayback` 覆盖链接标题、长标题、隐私切换和播放结束。Navidrome 和 WebDAV 音频用例分别验证队列回退和内嵌标签。macOS 上还可以运行 `macVideoMediaControls` 验证系统播放卡片。
