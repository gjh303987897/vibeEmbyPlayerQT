# Player Runtime

## Scope

This document records the first libmpv runtime integration.

The current implementation covers:

- Windows libmpv runtime and development package installation.
- `PlayerController` as the only class that calls libmpv C APIs.
- Qt Quick player page integration through `MpvVideoItem`.
- Emby / Jellyfin direct stream URL generation with resume start position.
- HTTP/HTTPS direct-media and HLS link playback with strict URL validation, persistent replay history, and daily traffic accounting.
- basic playback controls: play, pause, stop, relative seek, absolute seek, volume and speed.
- basic playback state observation: pause state, position, duration, volume, speed and track list.
- one-second runtime metrics for measured video output frame rate and network input speed.
- subtitle and audio track list exposure to QML.
- Emby / Jellyfin embedded-subtitle preference propagation from playback metadata to libmpv.
- manual loading and immediate selection of a local external subtitle file.
- player exit confirmation, immersive player fullscreen toggle and Esc behavior.
- Emby / Jellyfin playback start, progress and stop reporting.
- Unified playback history for Emby, Jellyfin, WebDAV, IPTV, local files, and direct links.

The current implementation does not yet cover:

- automatic external subtitle discovery
- rich playback error mapping
- WebDAV / SMB / IPTV playback validation

## Runtime Package

Windows runtime files are stored under `third_party/mpv`.

libmpv is **version-pinned** through `deps/libmpv.lock.json` (single source of
truth: release tag, asset name, archive SHA-256 and per-file hashes of the
git-tracked `libmpv.dll.a`). Windows CI installs from that pinned tag and
re-hashes the extracted files; CMake configure re-checks the import library
hash against the lock; `scripts/fetch-mpv-dev.ps1` performs the same
verification for local clones. Do not record concrete tag/hash values in
this document — read them from the lock file, which this paragraph used to
duplicate until the duplication itself became the drift problem.

- Provider: `zhongfly/mpv-winbuild` (see `deps/libmpv.lock.json` for the pin)
- Fetch: `pwsh -NoProfile -File scripts/fetch-mpv-dev.ps1`
- Upgrade: edit the lock, re-run the fetch script, commit refreshed
  git-tracked headers + `libmpv.dll.a` together with the lock

The development package provides:

- `include/mpv/client.h`
- `libmpv.dll.a`
- `libmpv-2.dll`

CMake links `libmpv.dll.a` and copies `libmpv-2.dll` into the executable output directory on Windows.

The pinned DLL also directly imports `vulkan-1.dll`, including in headless mode.
Windows CI downloads the official LunarG runtime components ZIP, using the
version and SHA-256 recorded in `build-release.yml`, and passes its `x64`
directory as `VIBEPLAYER_VULKAN_RUNTIME_DIR`. Local builds can supply the same
directory or use a loader already installed under `VULKAN_SDK/Bin` or
`Windows/System32`. CMake fails with an explicit setup instruction if it cannot
find the loader. It copies both DLLs beside the application and the libmpv test,
installs both into `bin`, and includes `licenses/VulkanRT-License.txt`. This
avoids relying on a GPU driver on CI or on the destination computer. The loader
does not supply a GPU driver; headless tests continue using null outputs.

Official runtime downloads: <https://vulkan.lunarg.com/sdk/home/>.

macOS and Linux resolve libmpv through `pkg-config` and cannot be byte-pinned
with this mechanism (Homebrew is rolling, apt follows the runner image).
Documented baselines live in the lock file's `baselines` section, and
`PlayerController::initializeInternal` logs the actual `mpv-version` runtime
string together with the build-time pin information on every start, so any
field report is traceable to the exact library that produced it (including
the FFmpeg embedded in that libmpv build).

## Window Embedding

On macOS, libmpv's native video output can synchronously wait for the main
thread during creation, reconfiguration and destruction. The controller defers
track queries and metrics until playback restarts, sends live mode changes and
video stop requests asynchronously, and services pending window events while
a worker destroys the handle. The native host stays alive until teardown finishes.
The macOS player sets [force-window](https://mpv.io/manual/stable/#options-force-window)
to `no` so that the idle core does not start a video output while the main thread
is issuing the first load command. A video track is drawn into the host through
the OpenGL render API (see "macOS: OpenGL render API host" below).
On [aboutToQuit](https://doc.qt.io/qt-6/qcoreapplication.html#aboutToQuit),
`MpvVideoItem` stops playback while the QML scene and its renderer are alive.
This keeps the event processing needed by libmpv out of the window destructor.
Queued refreshes and play requests cannot recreate the host during shutdown.
See [MacMediaControls.md](MacMediaControls.md) for the desktop Now Playing session.

The Windows host is validated with `IsWindow` and reparented with `SetParent` when
the Qt Quick window changes. A reparenting failure tears down the host and reports
an error. On other platforms, native-window destruction clears its ID and stops
the controller; geometry and delayed refreshes also guard the `QPointer`.

Resume accepts finite positive positions, including fractions below one second.
Uninitialized/empty playback requests report an error. User property writes report
libmpv failures, observations log registration failures, and identical track lists
keep their model instead of resetting it. Shutdown of an absent handle is a no-op.

Embedded audio covers use `mpv_command_async` and `MPV_EVENT_COMMAND_REPLY` with a
unique request ID. Event results are borrowed until the next event read; image
pixels are copied before that read and the borrowed node is never freed by the
application. Changing media aborts outstanding capture, invalidates retry timers
and discards stale replies. The player requests `screenshot-raw video` and
converts BGR0 pixels to RGB32.
`EncryptedHlsPlaybackProxyTest` verifies a 0.35-second resume and an embedded MP3
cover with `initializeHeadless(true)` and `vo=null`. The MP3 fixture has no adjacent
image when playback begins. With FFmpeg available,
`AppViewModelStateTest::webDavAudioShowsEmbeddedArtworkAndWindowControls` streams a
silent FLAC from a local WebDAV fixture, checks its tags and window controls, and
samples rendered cover pixels before and after switching to the mini player.

References: [mpv commands](https://mpv.io/manual/stable/#command-interface-screenshot-raw),
[libmpv asynchronous API](https://github.com/mpv-player/mpv/blob/master/include/mpv/client.h),
[Windows SetParent](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setparent).

The project uses libmpv Window Embedding through the `wid` option on Windows and
Linux/X11.

### macOS: OpenGL render API host

libmpv 0.42's macOS video outputs (`macvk`, `cocoa-cb`) never read `wid`: the
shared Cocoa code (`video/out/mac/common.swift`) always creates its own `NSWindow`,
and `initApp()` replaces the Dock icon with mpv's own unless `MPVBUNDLE=true`.
The `--wid` manual entry documents only X11, win32 and Android. With `wid`, video
therefore played in a separate mpv window with the mpv icon, and the main page or
the picture-in-picture window showed only the black host.

On macOS, `MpvVideoItem` still creates the same child `QWindow` host (so PiP
reparenting, geometry sync and input overlays are unchanged), but sets it to
`QSurface::OpenGLSurface` (3.2 core profile) and calls
`PlayerController::initializeOpenGl(host)` instead of `initialize(wid)`.
`PlayerController`, still the only libmpv caller:

- sets `vo=libmpv` before `mpv_initialize`, so a missing renderer fails instead of
  falling back to a standalone window, and sets `display-fps-override` from the
  host screen because `vo_libmpv` cannot read the refresh rate;
- owns the `QOpenGLContext` and creates the `mpv_render_context`
  (`MPV_RENDER_API_TYPE_OPENGL`) right after `mpv_initialize`;
- coalesces the render update callback (called on a libmpv thread) into one
  queued `renderFrameRequested()` on the GUI thread;
- `renderOpenGlFrame()` makes the context current on the host, renders to the
  default framebuffer with `FLIP_Y`, swaps and calls `mpv_render_context_report_swap`.
  It is a no-op while the host is not exposed. `MpvVideoItem` also calls it on host
  `Expose`/`Resize`/`UpdateRequest`, so the last frame is redrawn after moving into PiP;
- frees the render context in `shutdown()` before `mpv_terminate_destroy` (render.h
  requirement), using an offscreen surface when the host window is already gone.

The mpv `Common`/`MacCommon` window code is never instantiated, so libmpv no longer
opens its own window or changes the application icon. Hardware decoding stays
VideoToolbox (`VO: [libmpv] ... videotoolbox[nv12]`). Rendering runs on the GUI thread.
If a long GUI-thread stall causes A/V drift in the future, move rendering to a
dedicated render thread.

References: [render.h](https://github.com/mpv-player/mpv/blob/master/include/mpv/render.h),
[render_gl.h](https://github.com/mpv-player/mpv/blob/master/include/mpv/render_gl.h),
[QOpenGLContext](https://doc.qt.io/qt-6/qopenglcontext.html).

`MpvVideoItem` is a QML-facing `QQuickItem` that creates a platform-native video host, keeps it aligned to the Qt Quick item geometry, and passes the host window id to `PlayerController`. Windows uses a real `WS_CHILD` HWND owned by the main Qt Quick window; other platforms use a child `QWindow`.

QML owns only the page layout and buttons. It does not call libmpv directly.

`PlayerController` owns:

- mpv handle creation and destruction
- `wid` option setup
- play, pause, resume, stop
- relative seek and absolute seek
- software volume, limited to 0–100
- speed, clamped to the supported `0.5x-5.0x` range before it is sent to
  libmpv; the player page offers `0.5x`, `0.75x`, `1x`, `1.25x`, `1.5x`,
  `2x`, `2.5x`, `3x`, `4x`, and `5x` presets
- finite-number validation for seek, speed, position, duration, volume, and observed
  speed values before they cross the C++/libmpv/QML boundary
- pause toggling through libmpv's atomic `cycle pause` command instead of a cached
  pause-state read
- playback property observation through `mpv_observe_property`
- subtitle and audio track parsing from `track-list`
- audio tag parsing from the libmpv `metadata` node map, with stale values cleared before each replacement load
- subtitle and audio track switching through libmpv properties
- asynchronous external subtitle loading through libmpv `sub-add`

The desktop stores its last volume in the current profile's `playback/volume`
setting. Both video layouts, picture-in-picture wheel gestures and WebDAV audio
share this level. The default is 100 and a saved 0 stays silent. The controller
accepts a volume before the native window exists and applies it when creating
each libmpv handle. Successful changes update the setting immediately, even if
playback closes before the next property observation. The CLI keeps its own
`player/volume` default.

Ordinary embedded video instances use a smooth-playback profile before libmpv
initialization. Hardware decoding uses `hwdec=auto`, which keeps libmpv's
software fallback when no compatible decoder is available. Video timing uses
`video-sync=display-resample` with temporal interpolation and the low-overhead
`oversample` temporal scaler. This avoids the default audio-clock mode's frame
drops or repeats when a selected playback speed does not divide evenly into the
display refresh rate, while reducing decoder pressure at higher speeds. The
profile is not applied to scheduled headless playback or audio-only playback.

IPTV supplies an explicit `liveStream` flag through `MpvVideoItem` to
`PlayerController`. Live playback uses `video-sync=audio` and
`interpolation=no`, avoiding extra interpolation work for live streams with
variable frame timing. Hardware decoding and its software fallback remain
enabled. Changing the flag also updates an already initialized handle, because
QML can apply the source and mode bindings in either order. Leaving IPTV
restores `display-resample` and interpolation for ordinary video.

Reference: <https://mpv.io/manual/master/#video-synchronization>

On Windows, Settings offers **Video output backend** with **Automatic**
(hardware-aware adapter choice plus measured D3D11/Vulkan selection, described
below) and **Prefer Vulkan**. The preference is saved and applied
when a new embedded video instance starts. The latter sets mpv's
`gpu-api=vulkan,d3d11,opengl` priority list. If a Vulkan context cannot be
initialized, mpv probes D3D11 and then OpenGL during the same load, preserving
the file and resume position. If the option is unavailable, the player keeps
libmpv's automatic selection. Hardware decoding remains `hwdec=auto`.
This setting applies only to embedded video on Windows.

On the 165 Hz Windows test system, a one-minute HEVC 4K60 clip still
dropped frames with D3D11 outside the app using the same libmpv DLL.
Vulkan reduced output drops in the standalone and embedded runs, though
the embedded run still recorded late presentation. A separate run with
Vulkan driver discovery disabled resumed the same clip through D3D11.

Reference: [mpv GPU API priority list](https://mpv.io/manual/stable/#options-gpu-api).

### D3D11 adapter on hybrid graphics

Without `d3d11-adapter`, mpv creates its D3D11 device on DXGI's default
adapter (`EnumAdapters1` index 0), and zero-copy D3D11VA decodes on that same
device. On hybrid-graphics laptops that adapter is the integrated GPU driving
the panel, while mpv's Vulkan path (libplacebo prefers discrete GPUs) runs on
the discrete GPU. This explains the 2026-12-11 field measurement of a 4K60
HEVC clip with the pinned libmpv on the Intel UHD + NVIDIA test laptop:

| ~9 s of the same clip | Output drops |
| --- | ---: |
| `gpu-next` + D3D11 + D3D11VA, display-resample + interpolation | 446 |
| same D3D11 path, `video-sync=audio`, no interpolation | 390 |
| `gpu-next` + Vulkan + NVDEC, display-resample + interpolation | 0 |

Disabling interpolation barely helped, so the bottleneck was the adapter, not
the timing mode. Before `mpv_initialize`, embedded video on Windows now asks
DXGI 1.6 for the first hardware adapter from
`EnumAdapterByGpuPreference(DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE)` and passes
its description as `d3d11-adapter`; mpv documents that D3D11VA follows the
selected adapter. The pure rules live in `D3D11AdapterPreference.h` and are
covered by `selectsHighPerformanceD3D11Adapter`. No option is set when:

- the default adapter already is the high-performance one (single GPU, MUX or
  dGPU-direct mode, or "High performance" chosen in Windows Settings);
- the user chose **Power saving** for this executable in Windows Settings >
  Display > Graphics (`HKCU\Software\Microsoft\DirectX\UserGpuPreferences`);
- DXGI 1.6 is unavailable (before Windows 10 1803), or only a software adapter
  is reported;
- mpv's case-insensitive prefix match would first hit a different adapter
  (identical or prefix-sharing descriptions).

The adapter list, the high-performance adapter, the Windows preference and the
final decision are logged on every embedded start. Only libmpv's device is
affected; the Qt Quick interface keeps its own D3D11 adapter. Presenting from
the discrete GPU to an iGPU-driven panel uses Windows' cross-adapter copy, as
in the Vulkan run. The option is ignored by Vulkan and applies when
**Prefer Vulkan** or the in-place switch falls back to D3D11.

References: [mpv `--d3d11-adapter`](https://mpv.io/manual/stable/#options-d3d11-adapter),
[IDXGIFactory6::EnumAdapterByGpuPreference](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_6/nf-dxgi1_6-idxgifactory6-enumadapterbygpupreference).

### Automatic GPU API selection

In Automatic mode on Windows the player chooses between D3D11 and Vulkan by
measuring this machine instead of asking the user. The rules live in
`AutomaticVideoOutputSelector.h` and are covered by
`automaticVideoOutputKeepsTheSmootherApi`.

1. **Start.** `configureD3D11Adapter` returns a hardware signature: a SHA-256
   prefix over every hardware adapter's vendor/device/subsystem/revision,
   user-mode driver version and description, the Windows per-app GPU
   preference and the chosen `d3d11-adapter`. If the saved memory
   (`playback/automaticVideoOutput`, format `v1;<signature>;<api>`) matches,
   the learned API is applied as the global `gpu-api` priority list before
   `mpv_initialize`. A new GPU, driver update, eGPU or preference change gives
   a different signature, so the machine is measured again.
2. **Detect.** Once per second of steady playback (not loading, paused,
   buffering, seeking or mid-switch) the controller feeds libmpv's
   `frame-drop-count` to the selector. `PlaybackFrameDropMonitor` still
   decides "sustained": six or more drops per second in three consecutive
   samples. The average of those three samples is the baseline rate.
3. **Trial.** For seekable media the controller sets
   `file-local-options/gpu-api` to the other API first (D3D11 <-> Vulkan); mpv
   reinitializes video in place and restores the global value when the file
   ends. A 5-second notice ("switched to Vulkan") is shown without taking
   focus. After `MPV_EVENT_PLAYBACK_RESTART` (or 5 s without it) the active
   `current-gpu-context` is checked; if mpv fell back to the old API the trial
   ends and nothing changes.
4. **Decide.** The trial is measured over 8 s of steady playback. If the drop
   rate is at most half the baseline, the new API is kept and learned. If it
   is not lower than the baseline after 3 s, or not halved after 8 s, the file
   returns to the original API ("restored" notice) and the original API is
   learned. At most one trial runs per file.
5. **Remember.** `PlayerController::videoOutputLearned` reaches QML through
   `MpvVideoItem`, which stores it in `AppViewModel.videoOutputMemory`. Within
   the same libmpv handle later files receive the learned API as a bracketed
   per-file option (`gpu-api=[vulkan,d3d11,opengl]`), because changing the
   global option while a file-local value is active would be undone when mpv
   restores that file's backup.

**Prefer Vulkan** disables steps 2-5; the user's explicit choice is not
second-guessed. Headless and audio-only playback are unaffected. Learning is
per machine, not per file: a later file that drops on the learned API starts
a new trial and may move the memory back.

Reference: [mpv property list (`frame-drop-count`, `current-gpu-context`)](https://mpv.io/manual/stable/#property-list).

No other module should include `mpv/client.h`.

Before `mpv_create`, `PlayerController::initializeInternal` resets only the C
runtime's `LC_NUMERIC` category to `C`, as required by libmpv. Qt application
startup can select a different numeric locale, especially on macOS, so this
requirement belongs at the shared initialization boundary for embedded,
headless and test callers. UI translation and Qt's `QLocale` remain independent.
`playerInitializesWithNonCNumericLocale` verifies initialization after selecting
a non-C locale and restores the test process's original locale afterward.

Reference: [libmpv client API requirements](https://github.com/mpv-player/mpv/blob/master/include/mpv/client.h).

## Local Encrypted HLS Cache

Local `.m3u8s` and `.m3u8sp` playback reaches libmpv through the authenticated
localhost proxy. `AppViewModel.localEncryptedPlayback` identifies this source
explicitly; a localhost URL alone cannot distinguish it from remote WebDAV.
`MpvVideoItem` passes the flag to `PlayerController::playUrl`.

For this source, `loadfile` supplies per-file options: `demuxer-max-bytes=64MiB`,
`demuxer-max-back-bytes=8MiB`, `demuxer-donate-buffer=no`, and `cache-secs=8`.
These keep read-ahead and rewind caching useful while reducing unnecessary
network-style prefetch for local disk data. Resume positions share the same
option list. mpv restores the previous options when the file ends or is
replaced, so subsequent HTTP, WebDAV, SMB and other playback retains its
existing behavior. Decoder and video-output memory are separate from these
approximate demuxer cache limits; an entire encrypted segment must still be
authenticated before it can be exposed to the player.

Calls with per-file options use `mpv_command_node` with the named `url`,
`flags` and `options` arguments. The command name uses the compatible `name`
key. mpv 0.38 added a positional insertion index before the options argument;
named arguments avoid that version-dependent ordering and work with Ubuntu
24.04's mpv 0.37 and newer Windows/macOS runtimes. The regression fixture also
checks ordinary local-file resume, which uses the same options path.

`EncryptedHlsPlaybackProxyTest` generates a temporary 30-second HLS fixture
with FFmpeg and verifies ordinary local HLS playback, encrypted container
playback, read-ahead limits, seeking, two audio tracks, an external subtitle,
and restoration of network caching after replacement with a mock WebDAV Range
source. It skips this fixture when FFmpeg is absent.

Reference: [mpv manual: cache, demuxer and loadfile options](https://mpv.io/manual/stable/).

## Player Page Behavior

The player page uses a full-content native video surface with player chrome
floating above the top and bottom edges. While `currentView` is `player`, the
application header, page margins, and spacing are removed so the player is the
only in-app surface; application errors are presented through the global modal
error dialog; the operating-system window
frame remains available unless the user enters system fullscreen.

With libmpv Window Embedding, the video surface is a platform-native child window and can cover ordinary QML items that overlap it. The current layout avoids mixing player startup with overlay state: `MpvVideoItem` owns only the native video window, while the top title / exit bar and bottom playback controls live in two narrow transparent Qt Quick tool windows that follow the player page geometry.

Track menus (streams, subtitles, audio and speed) sit entirely above the bottom
control window with a 12-pixel gap. Their height is capped to the available player
area so long lists scroll without intersecting the controls, including while
switching layouts. Pointer movement over already visible controls does not raise
the native windows again; opening overlays and native video refreshes still restore
their stacking order. Repeatedly raising overlapping translucent windows had
exposed the progress bar through the lower stream rows and caused flicker.
See [Qt QWindow::raise](https://doc.qt.io/qt-6/qwindow.html#raise) for native stacking behavior.

The top and bottom chrome windows cover only their own control-bar heights. The center of the video is not covered by a transparent window, so pointer reveal and double-click fullscreen behavior still come from the main player page. The application enables `QQuickWindow::setDefaultAlphaBuffer(true)` before creating QML windows so the floating chrome remains transparent on Windows.

The player view deliberately skips the application's translated/scaled page-entry animation. The embedded video surface and chrome bars are separate native windows, while the animation transforms only the Qt Quick item hierarchy. Calculating their global geometry during that transform would leave controls offset after opening playback until an unrelated main-window move or resize resynchronized them. Other pages retain the normal transition animation, and the player chrome is raised and resynchronized after the stable player layout is selected.

Interactive window resizing uses a retargetable, critically damped native geometry animation. Qt Quick and `QWindow` geometry notifications update one continuously running target; the host follows at approximately 60 frames per second with a short 75 ms smoothing constant, then snaps to the final pixel when both distance and velocity are negligible. The motion has no overshoot or bounce, remains responsive when the user reverses direction, and uses a black QML backing surface so growth never exposes the normal page background. On Windows the host class deliberately omits `CS_HREDRAW` and `CS_VREDRAW`, and ordinary animation frames do not force invalidation; this lets mpv resize its own child surface without a full-window erase between frames. Initial visibility, file-load, and video-reconfiguration events retain the immediate refresh path needed for delayed video-output initialization.

The Windows host also has its own opaque black class background brush.
`WM_ERASEBKGND` delegates to `DefWindowProc` to actually paint that background;
returning success without painting used to expose desktop/stale pixels between
clicking Play and video-output initialization. The QML rectangle cannot fill
this gap because native child-window clipping excludes the host area from its
parent's painting. First show synchronously paints the host only, without
invalidating mpv's children; ordinary resize frames retain the no-forced-erase
path. `WS_CLIPCHILDREN` protects video already rendered by mpv. Other platforms
retain the existing Qt child-window implementation. The native regression
`QmlUtilityTest::nativeHostPaintsOpaqueWhileLoading` stalls an HTTP response and
checks that the visible host paints real black pixels before a video frame is
available. See [WM_ERASEBKGND](https://learn.microsoft.com/en-us/windows/win32/winmsg/wm-erasebkgnd)
and [RedrawWindow](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-redrawwindow).

Additional local acceptance on 2026-10-18 used a generated video with two audio
tracks through local files, HTTP and the authenticated WebDAV playback proxy.
Playback, external subtitle selection, audio switching and resize assertions
passed, but the standalone Qt test process subsequently crashed during exit in
`qwindowsd.dll` (0xc0000005). A baseline build using the committed, unmodified
`MpvVideoItem.cpp` reproduces the same exit crash. Its root cause remains open;
it is not counted as a passing acceptance test and is not added to the regular
CTest suite. The stable native background-paint regression and existing native
IPTV/picker playback checks remain in CTest. Real SMB playback was not tested
because this environment has no configured SMB test server. Local diagnostic
logs are in `build-clang/native-playback-baseline*.txt` and
`build-clang/native-playback-isolated.txt` (ignored build artifacts).

Controls include:

- exit playback
- fullscreen / exit fullscreen
- play / pause
- seek backward 15 seconds
- seek forward 15 seconds
- progress slider
- subtitle menu
- load external subtitle
- audio track menu
- playback speed button and menu, placed next to the transport controls so it remains visible before optional track and status actions
- live frame-rate and network-speed status in both player layouts
- volume slider

The player has two selectable control layouts. The default `trendy` layout
uses one centered, inset, semi-transparent bottom panel for the title, exit,
fullscreen, transport, seek, progress, volume, track, speed, and information
controls. The `traditional` layout keeps the same commands and state but
presents them in one shorter compact panel centered near the bottom of the
video with a bottom margin.

Visible player actions use dedicated `PlayerTransportButton` and
`PlayerChromeButton` QML components. Transport actions are circular and use
the existing Canvas icon set, while secondary actions use consistent compact
icon labels, translucent hover states, focus borders, press feedback,
accessibility names, and tooltips. These components are scoped to player chrome
so application-wide buttons keep their existing appearance.

The floating track picker shares the same translucent chrome styling. Playback
speeds use a compact three-column grid with a prominent current-speed state,
while subtitle and audio choices remain scan-friendly single-selection lists.
The subtitle picker keeps external subtitle loading as a distinct action above
the track list, and all picker variants use the same header, close control,
focus border, press feedback, and semi-transparent surface treatment. The
picker's bottom edge meets the triggering button center. Opening expands
horizontally from that exact button coordinate while its clipped viewport grows
upward; closing plays the reverse contraction before the tool window is hidden.
The anchor remains stable until contraction finishes, preventing a final-frame
geometry jump.

The delayed video-loading overlay uses a compact translucent panel with the
shared dot spinner, the active loading state, the media title, and the network
hint. While buffering, it also displays the existing one-second network-speed
metric from `PlayerController`, falling back to `--` while no sample is
available. Buffering with a known percentage renders a determinate progress bar;
initial loading and seeking use a smooth indeterminate sweep instead.

Runtime metrics stay in `PlayerController`. Once per second it reads libmpv's
`estimated-vf-fps`, which measures the recent video-filter output frame rate,
and reuses the existing `cache-speed` traffic sample in bytes per second.
For a remote M3U8SP session, the desktop speed label instead uses the proxy's
received payload bytes per elapsed second, including speculative segment reads.
This excludes directory previews and loopback delivery. The rate falls to zero
while downloads are idle. It does not add another usage record. The playable
buffer duration still comes from libmpv and excludes unverified ciphertext. The
network value is exposed only for URL-based playback so local disk read speed
is not presented as network traffic. `MpvVideoItem` forwards both read-only
values to QML; both control layouts show a compact status summary and the video
information panel shows the values separately from the source track frame rate.
Unavailable measurements render as `--` and are reset between playback items.

Reference: <https://mpv.io/manual/master/#properties>

Progress sliders keep a local preview position while the pointer is held. They submit one absolute exact seek when the pointer is released instead of sending an exact seek for every drag movement. The preview remains stable until libmpv reports `playback-restart` (or the seek timeout fires), preventing asynchronous `time-pos` updates from pulling the handle back and avoiding repeated native-window refreshes during a drag.

Controls use a semi-transparent player chrome. The native video window keeps a fixed full-page geometry whether controls are visible or hidden, so pause, progress, subtitle, audio, speed and volume controls do not resize the video surface. libmpv keeps the video aspect ratio inside that surface.

The subtitle menu can open even when the current video has no subtitle tracks. Its load action opens Qt Quick's asynchronous file dialog. `MpvVideoItem` accepts only a local file URL, and `PlayerController` canonicalizes and verifies the file before issuing an asynchronous libmpv `sub-add` command with the `select` flag. libmpv remains responsible for subtitle parsing and adds a successful load to the observed `track-list`; QML never calls libmpv directly.

In normal playback mode the player chrome auto-hides after a short idle delay.
Moving or clicking in the video area shows the chrome again. The playback view
always hides the app's global header, removes page margins and makes the player
fill the application content. Immersive fullscreen additionally removes the
remaining application window chrome according to the platform's fullscreen
behavior.

Clicking a visible exit button stops playback and returns to the media details
page immediately. The keyboard `Esc` exit path still uses the inline
confirmation state so an accidental key press does not stop playback.

Exit playback is guarded by an inline confirmation state in the top player chrome. A separate QML dialog is intentionally avoided because the Window Embedding native video window can cover or intercept QML popups on some platforms. If the user confirms, QML reports playback stopped, calls `MpvVideoItem::stop()` and then `AppViewModel::closePlayerToDetails()`. This hides the embedded native video window immediately, stops mpv, destroys the native video window, clears the current playback URL, preserves the selected media item and returns to the media details page.

In embedded-video mode, `MpvVideoItem` also stops and destroys the native mpv window when:

- its `source` becomes empty
- it leaves the scene
- it becomes invisible
- it is destroyed

This prevents `StackLayout` page retention or navigation away from leaving video playback running in the background. Audio-only WebDAV playback is the deliberate exception: it has no native video window and remains active when the full player page becomes invisible so the same controller can power the mini player.

`MpvVideoItem` must not initialize libmpv while the item is hidden or has zero size. If a playback URL arrives before the page is visible, the item records a pending playback request and retries when the item becomes visible or its geometry becomes valid. This prevents the second-playback black-screen case where the server stream is loaded but the native child window is not repainted until a later fullscreen geometry change.

`PlayerController` emits `videoOutputChanged()` on libmpv file-loaded and video-reconfig events; `MpvVideoItem` responds by syncing geometry and hide/show/raising the child window. A playback-restart event still completes seek/loading state, but it does not invalidate or reposition the native child window because an ordinary seek does not rebuild the video output. Each successful `loadfile` request also schedules extra native-window refreshes at startup, so the repaint that previously only happened after pressing fullscreen happens automatically even if a platform delays video output events.

## Video mini player

Both player layouts open `qml/PictureInPicture.qml` beside the fullscreen action.
The main window minimizes while `AppViewModel::currentView` stays on the player.
Restoring the main window, pressing Escape, double-clicking the picture or using
the return button restores the prior normal, maximized or fullscreen view.
Closing the mini player uses the regular
stop, progress-reporting and navigation path. WebDAV music keeps its own mini player.

`MpvVideoItem::setPictureInPictureWindow` reparents the native video host before
minimizing the main window. The QML item stays attached to the original scene
throughout. This preserves the `wid`, controller, source, proxy and server session.
The floating window uses its own client size and DPI. Reparenting resets the
geometry animation so the first frame immediately fits the new window.
The initial position uses the current screen's available area, including its
offset in a multi-monitor desktop. One transparent tool window handles the
controls, dragging and proportional corner resizing.
Controls fade after two seconds (`transport.visible` drops to `false` once faded
out, stopping per-frame slider/timestamp repaints so the transparent D3D11 overlay
stays idle over the embedded video). The pin button toggles the topmost hint.

On Windows, presenting a live Vulkan (`winvk` / `VK_KHR_win32_surface`) child
HWND across Win32 `SetParent` into a topmost PiP window while minimizing the old
parent can trigger a GPU driver TDR (`LiveKernelEvent 0x117`, black screen) and
subsequent UI hang (`AppHangB1`) on hybrid-graphics systems. Before calling
`SetParent` on Windows, `MpvVideoItem` exposes the destination window first (and
restores the main window first when leaving PiP so libmpv never attaches to an
iconic `0×0` parent), switches an active Vulkan file in-place to `d3d11,opengl`
via `file-local-options/gpu-api` without reopening the media stream, suspends
`AutomaticVideoOutputSelector` and frame interpolation (`video-sync=audio`,
`interpolation=no`) while floating, applies `SWP_FRAMECHANGED`, and coalesces
interactive PiP width/height updates into a single `SetWindowPos`. Returning to
the main window restores smooth timing (`display-resample` + `interpolation=yes`
for non-live media) and automatic drop monitoring.

On macOS, transitioning from fullscreen to minimized can briefly report a
windowed state. `WindowAppearanceController` forwards AppKit notifications for
completed fullscreen entry, minimization and restoration to the QML window.
Only a completed deminiaturization triggers a return from the Dock. After
minimization the floating window checks the available desktop bounds again
and activates its input overlay. The native test waits for these notifications
and also exits the application event loop while the floating video is playing.
It checks that playback has stopped before the QML engine is destroyed.

The supported Qt platform plugins are `windows`, `xcb` and `cocoa`. Native
Wayland hides the entry point. Verify embedding and stacking on the target
macOS or X11 desktop with its installed libmpv before release.

Run `ctest -R native_picture_in_picture --output-on-failure` on Windows with
FFmpeg on PATH. On other native desktops run `app_viewmodel_state_test
nativePictureInPicture` directly. The test uses a generated dual-audio video
and external subtitle, switches layouts, moves and resizes the small window,
toggles pinning, restores fullscreen and checks playback continuity and close
behavior. It also checks the HTTP request count for direct and WebDAV-proxied
playback. Windows additionally checks that the original child HWND survives.

During repeated playback with audio, Windows diagnostics showed libmpv
releasing a COM reference on the calling thread at each handle teardown.
This could exhaust Qt's UI thread references and crash WinRT cleanup on exit.
On Windows, after stopping the event timers, PlayerController hands the
detached handle exclusively to a short-lived thread for termination and waits
for it to finish before the native host is destroyed. Switching windows never
performs this teardown.

Esc behavior:

- In immersive player fullscreen or system fullscreen: exit fullscreen first.
- During WebDAV audio playback: minimize the full audio page and keep playback active.
- Outside fullscreen: open the exit playback confirmation dialog.

The player page must not print or display token-bearing playback URLs.

Desktop Emby playback uses the validating Qt loopback proxy for HTTPS media,
including servers with a publicly trusted certificate. Disabling self-signed
trust still enforces normal certificate validation. Jellyfin's HTTPS route is
unchanged: the proxy is used only when explicitly allowing self-signed trust.
The playback log identifies the proxy route without printing URLs or credentials.
Desktop media-server usage keeps libmpv's playback-network samples and does not
also count the proxy's samples for the same bytes.

The routing change addresses a reproduced compatibility failure: the same
Emby source resumed at 15:01 twice over each route. libmpv HTTPS direct playback
stalled at 15:08–15:10, whereas playback through the Qt proxy reached 15:30
and 15:48 without entering buffering. Qt direct Range requests also succeeded
over both HTTP/1.1 and HTTP/2. This isolates the failing transport path; it
does not identify a particular libmpv, TLS or server-side bug.

HTTP(S) on-demand playback applies libmpv's 15-second per-file network
timeout (not to IPTV or local encrypted HLS). This is a protocol timeout,
not a deadline for the whole playback session. While rebuffering, if the
cached media end position has not advanced for three seconds, the UI
shows zero rather than repeating libmpv's last positive rate estimate.

## Playback URL Flow

The detail page calls `AppViewModel::playSelectedItem()`.

`AppViewModel` asks the active `MediaServiceClient` for a playback request and switches to the `player` view if URL generation succeeds.

`EmbyClient` and `JellyfinClient` use:

- `/Videos/{id}/stream`
- `static=true`
- `api_key=<token>`

The playback request also carries a resume start position derived from `UserData.PlaybackPositionTicks`. `MpvVideoItem` passes this to libmpv as a file-local `start=<seconds>` option when loading the URL.

The same request carries the preferred embedded subtitle stream index from the selected media source. A valid non-forced `DefaultSubtitleStreamIndex` remains authoritative. If that index points only to a forced track while the container declares a non-forced default subtitle, the full default track is preferred so sparse forced captions are not presented as normal subtitles. Invalid or absent subtitle metadata leaves selection on libmpv's `auto` behavior.

Media-server stream indexes are FFmpeg indexes, not libmpv `sid` values. After `MPV_EVENT_FILE_LOADED`, `PlayerController` matches the preferred stream against libmpv's `track-list/N/ff-index`, then assigns the corresponding `track-list/N/id` to `sid`. Selection is delayed until the replacement file is loaded so stale track events from the previous file cannot apply the preference early. A user's later subtitle-menu action always overrides this automatic selection.

Reference contracts:

- Emby PlaybackInfo: <https://dev.emby.media/reference/RestAPI/MediaInfoService/getItemsByIdPlaybackinfo.html>
- Jellyfin stable OpenAPI: <https://api.jellyfin.org/openapi/jellyfin-openapi-stable.json>
- mpv track selection and `track-list`: <https://mpv.io/manual/master/>

For HTTPS playback, `PlayerController` configures libmpv with the PEM bundle produced by `TlsCertificateStore`. The bundle mirrors the operating-system trusted CA certificates exposed by Qt, allowing libmpv's FFmpeg/OpenSSL backend to validate the same public certificate authorities used by the application network layer. TLS verification remains enabled. Foreground, CLI and scheduled playback for a server saved with explicit self-signed trust use a validating Qt proxy. The proxy accepts only the chain trust errors documented in [SelfSignedTlsPolicy.md](SelfSignedTlsPolicy.md); it still rejects hostname, expiry and other certificate failures.

WebDAV Basic authentication is supplied through libmpv's supported runtime
`options/http-header-fields` property as an `Authorization: Basic ...` header. The
property is explicitly set or cleared before every load. A failure to update either
the authentication header or TLS policy aborts the load, preventing stale credentials
or a stale insecure TLS mode from carrying into a different server.

During playback, `AppViewModel` reports:

- start: `POST /Sessions/Playing`
- progress: `POST /Sessions/Playing/Progress`
- stop: `POST /Sessions/Playing/Stopped`

The body includes the current item id, `PositionTicks`, direct-play method, seek capability and pause state where appropriate. Progress is reported periodically and after pause, seek, fast-forward and rewind actions.

The same player lifecycle feeds Global Playback History. A history occurrence is created only after libmpv reports playback started. Progress updates are throttled before reaching SQLite, while stop and playback-ended events persist the final position. End of file, or reaching at least 97 percent of a known duration, marks the occurrence complete.

This is the minimum direct-play path. More advanced server playback should later query media sources and choose between static stream, transcoding, HLS, server-provided external subtitles, and stream indexes.

## Security Notes

The playback URL currently contains an access token because libmpv receives a URL directly. Logs must not print full playback URLs.

Future work should prefer passing authorization headers to libmpv when practical, or move playback URL construction behind a short-lived local proxy if needed for stricter token isolation.

## Window and event lifetime (2026-10-07)

IPTV adds a bounded stream retry flow in AppViewModel and a “Streams” menu in the
existing player tool window. Failed loads or a 20-second initial startup timeout
try the next unattempted candidate; ordinary stop and EOF do not. Manual selection
starts a new round and cancels pending replacement callbacks. PlayerController uses
`playlist/0/id` to ignore superseded IPTV lifecycle/property events after loadfile
replacement. See [IPTV stream selection](IptvStreamSelection.md) for cache rules,
menu fields, cancellation and CLI scope.

`MpvVideoItem` shuts down libmpv before destroying its host HWND/QWindow. A
teardown guard blocks nested teardown and native-window creation from synchronous
state-change handlers until shutdown finishes. Hiding a video item still stops it;
an explicit play request can recreate the player, and automatic resume was not added.

`PlayerController` copies the event header and end-file payload before emitting
Qt signals. Shutdown advances a handle generation; the current event drain stops
when the handle is absent or its generation changed, including synchronous restart
which could reuse the same handle address. Native libmpv event storage is never
read again through an end-file pointer after shutdown.

The proxy test suite exercises shutdown from position, end-of-file and error
callbacks using real headless libmpv, then reinitialization. The position case
uses a 10-second WAV and shuts down on the first positive position within the
5-second wait. [libmpv coalesces property updates](https://github.com/mpv-player/mpv/blob/master/include/mpv/client.h),
so a short clip can reach EOF before the event loop observes a positive
`time-pos`. The EOF case uses a 500 ms WAV to reach the end quickly.

The playback case covers local encrypted playback, HTTP/WebDAV ranges, seeking, audio-track
selection and an external subtitle. This does not validate GPU output, native-window
stress on every platform or a live SMB share. QObject destruction from a signal
handler should follow Qt's normal `deleteLater()` lifecycle.

## Headless Keep-Alive Playback

`PlayerController::initializeHeadless()` creates a separate libmpv handle for manually or automatically started Emby keep-alive playback. It does not set `wid` and uses `force-window=no`, `vo=null`, and `ao=null`, so no video surface or audio output is created.

`MpvVideoItem::audioOnly` uses the same initialization path with audio output explicitly enabled for interactive WebDAV music playback. This variant still uses `force-window=no` and `vo=null`, but leaves `ao` on libmpv's normal output so cover art or other video tracks cannot create a native player window while audio remains audible. Switching between audio-only and embedded-video playback tears down and reinitializes the libmpv handle because these options are pre-initialization options.

Embedded audio artwork stays inside the player layer. `PlayerController` recognizes the official `track-list/N/albumart` flag, requests the decoded cover frame with `screenshot-raw video` (BGR0 for compatibility with mpv 0.37), validates dimensions and byte layout, bounds the stored image to 1024 pixels, and exposes only a temporary local `QUrl` through `MpvVideoItem`. The previous temporary image is removed before a replacement track is shown, so QML never downloads or parses the source audio file itself.

### Music artwork and play queue

WebDAV and Navidrome use the same full music page and draggable mini player. Both share a single `MpvVideoItem`. Returning from the full page changes only `AppViewModel::currentView`. The mini player stays synchronized with playback, queue changes, metadata and artwork. Exiting playback stops and clears the stream.

During minimize and restore, `audioMotion` keeps the library behind the music surface and suppresses the usual page slide. Only the visual surface temporarily changes parent. The original cover scales toward the mini player's mapped cover center, including after a drag. A single expansion value coordinates the tinted card, cover, caption and controls over 360 ms when shrinking and 420 ms when expanding. Disabling page transitions settles the layout immediately. The Navidrome playback test checks the dragged position, both directions, interruption and continuity of the media source.

The full player and the floating audio card share one [poster palette](MediaHomeUi.md) outside the page stack. It samples the visible cover, so a track change while minimized works even when the full player is hidden. The sample excludes shadows, placeholders and controls. `PosterPalette` rejects outdated samples and calls `AppViewModel::featuredColors` for three local hues. `AudioBackdrop` blends them into the full player's background on a 160 × 100 canvas. The mini player uses a three-stop gradient over the theme surface and tints the play button and progress fill with the left hue. Color changes take 680 ms when transitions are enabled. Playback position updates do not repaint the gradient. Missing artwork restores the theme colors.

The full and mini music players use button highlights and focus indicators without hover tooltips. Icon buttons keep their accessible names. The volume percentage appears only while the slider is pressed.

The top queue button moves the controls and artwork together without replacing the stream. The queue shows track duration and artist when available. Its footer retains the three playback modes. `AppViewModelStateTest::navidromeLibraryAndPlayback` checks regional hues, switching covers after mini-player navigation and URL stability when collapsing the queue.

Audio loading uses libmpv file lifecycle events instead of the video loading overlay. `MPV_EVENT_START_FILE` resets stale position/duration and starts the indicator; `MPV_EVENT_FILE_LOADED` or `MPV_EVENT_PLAYBACK_RESTART` clears it. When `loadfile replace` switches tracks, the old file's `MPV_END_FILE` with `STOP` reason does not clear the new request's loading state or network accounting.

`PlayerController::playbackEnded` reports the final position together with whether libmpv reached EOF and whether playback failed. The WebDAV audio queue advances only on EOF or failure, so a user-initiated stop or a `loadfile replace` during manual track selection cannot accidentally skip another track.

The headless player emits the same playback-ended position signal used to accumulate actual elapsed time across multiple media items. It remains owned by `ScheduledPlaybackManager`; no manager or QML code calls libmpv directly.

Foreground playback always has priority. `AppViewModel` marks normal player, WebDAV, IPTV, link, and local verification playback as foreground activity. The scheduler stops and reports its current item, preserves elapsed seconds, waits, and selects another random item after foreground playback ends.

Foreground link playback reuses the normal `playbackNetworkBytes` sampling path. Its received bytes are assigned to the built-in `Link` usage source, while its watch time and playback lifecycle remain isolated from Emby/Jellyfin reporting.
