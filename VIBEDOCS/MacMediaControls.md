# macOS 系统媒体控制

## 接入方式

macOS 桌面版在主窗口加载后通过 `attachMacMediaControls` 连接唯一的 `MpvVideoItem` 和 `AppViewModel`。实现位于 `src/app/MacMediaControls.mm`，使用 Apple MediaPlayer 和 AppKit，由 CMake 仅在 Apple 构建中启用。ARC 只用于此文件。命令行播放器和其他平台不注册系统会话。

系统通过 `MPNowPlayingInfoCenter` 取得播放信息，通过 `MPRemoteCommandCenter` 发送控制指令。回调切回主线程后核对播放器生命周期、会话代数和命令可用性，避免旧指令作用于下一首歌曲。播放操作经 `MpvVideoItem` 交给 `PlayerController`，后者统一调用 libmpv。

## 控制规则

| 播放场景 | 系统操作 |
| --- | --- |
| 视频和单曲 | 播放、暂停、切换播放状态。时长有效时可拖动进度和前后跳转 15 秒 |
| WebDAV 和 Navidrome 多曲队列 | 播放、暂停、拖动进度、上一首和下一首。队首、队尾和列表循环采用播放器现有规则 |
| IPTV 直播 | 播放和暂停，省略进度和跳转 |

实际显示的控件由 macOS 选择。音频播放器缩小时保留系统会话。首次收到 `playbackRestarted` 后注册，后续跳转只更新状态。切换地址、停止播放、自然结束、失败或销毁播放器时注销本次注册的处理器，清空系统信息。

## 元数据与隐私

- 视频使用所选项目名称和剧集名。音频优先使用播放器读到的标题、艺术家、专辑、内嵌封面，再使用曲目名和 Navidrome 队列信息。
- 封面只读取播放器和曲库提供的本地文件。工作线程检查尺寸、缩放和解码，完成后核对当前封面路径。远程海报地址、媒体源地址和认证信息不写入系统卡片。
- 隐私模式只显示通用标题 Vesper，保留进度和控制功能，隐藏真实标题、艺术家、专辑和封面。
- 系统按时间点和倍速推进进度。暂停、缓冲、加载或跳转时速率归零，恢复后按当前倍速继续。状态改变或预测误差超过一秒时重新同步。

## 验证

在带图形会话的 macOS 上使用项目 Nix 环境执行以下命令。

```sh
nix develop -c cmake --build build-nix --target vibePlayerQT app_viewmodel_state_test
nix develop -c ./build-nix/app_viewmodel_state_test macVideoMediaControls
nix develop -c env QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software ./build-nix/app_viewmodel_state_test webDavAudioShowsEmbeddedArtworkAndWindowControls navidromeLibraryAndPlayback
```

`tests/MacMediaControlsProbe.mm` 读取 MediaPlayer 的状态快照。视频用例需要 FFmpeg 和 Cocoa，覆盖本地、HTTP、WebDAV 代理、字幕、音轨切换、进度、直播模式和隐私模式。音频用例覆盖封面、队列边界、缩小播放器和会话清理。要核对具体系统版本的卡片布局与按键投递，可在播放期间打开控制中心的“正在播放”，切换暂停、拖动进度并切歌，确认应用响应且退出播放后卡片清除。
