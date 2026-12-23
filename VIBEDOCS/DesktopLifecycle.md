# Desktop Lifecycle

## Scope

First version targets desktop only:

- macOS
- Windows
- Linux

TV and remote-control focus behavior are out of scope.

## Window Behavior

The QML `ApplicationWindow` handles close events:

- If minimize-to-tray is enabled, closing the window hides it to tray.
- If disabled, the application can exit normally.

On Windows the same close path is invoked by the application-drawn title-bar
button. It calls `ApplicationWindow.close()` rather than terminating the
process, so minimize-to-tray remains authoritative.

`TrayController` owns platform tray integration through `QSystemTrayIcon`.

## Tray Behavior

Current behavior:

- Show tray icon when minimize-to-tray is enabled and the platform supports a tray.
- Hide main window via QML action or close event.
- Restore the main window from the tray menu. Windows and Linux also support direct tray activation.
- Quit from tray menu.
- If the platform does not report tray availability, window close is allowed to quit normally instead of hiding an unreachable window.
- Windows and Linux use the [Vesper PNG](../icon/vesper/vesper.png). Startup applies the icon before QML loading and after the root native window exists so Windows receives a concrete taskbar `HICON`.
- Finder and the macOS Dock use the [bundle icon](../icon/vesper/app_icon.icns) declared in `CFBundleIconFile`. The desktop app leaves this icon under AppKit control at startup. Setting the full-bleed PNG as the Qt application icon would remove the Dock margins.

## Current media in the tray

Once the root window loads, the desktop entry point connects the existing
`MpvVideoItem` to the tray. Windows shows a read-only header above the two
commands. Linux exports a disabled text action for native tray hosts. macOS
continues to use the title from its [system session](MacMediaControls.md).

- `TrayController::attachPlayback` shows the header after the first
  `playbackRestarted` signal. Pausing, buffering, changing languages and
  switching tracks update the menu without opening the main window.
  Position ticks alone do not rebuild it.
- The header stays available during picture-in-picture and minimized audio
  playback. Changing sources, stopping, reaching the end or encountering a
  playback failure clears both the header and its divider.
- Videos use the selected title or channel name, plus series and episode
  information when available. Audio uses the track title and artist.
  Private sessions show Vesper and the playback state only.

The shared [metadata helper](NowPlayingMetadata.md) uses already loaded data.
The tray performs no media probes, artwork downloads or polling.

Run `windowsTrayPlayback`, `navidromeLibraryAndPlayback` and
`webDavAudioShowsEmbeddedArtworkAndWindowControls` in
`app_viewmodel_state_test` to check the header. The Windows
`native_picture_in_picture` test also checks the title in the small window.

## Windows tray menu

`TrayController::attachWindowsMenu` initializes the tray's `QMenu` after the
Vesper icon is set and before the QML window loads. The two commands use the
application's translations and effective theme. The menu uses a rounded
surface with a soft shadow, the Vesper icon for Show and a power icon that
turns red when Quit is highlighted. Styling is local to the tray menu.

Show and direct tray activation clear the minimized flag before raising the
window. Quit exits the application even when closing the main window would
hide it to the tray.

The Windows `windowsTrayMenu` case in `app_viewmodel_state` checks the labels,
icons, row sizing, theme switch, keyboard navigation, dismissal and restore.
For a visual check, right-click the Vesper icon with the main window hidden,
check both themes and verify that hovering Quit leaves the window hidden.

## macOS Dock refresh

On macOS, replacing the ICNS inside an existing app can leave the Dock
showing an earlier icon even when AppKit reports the new artwork. The
desktop build updates the bundle directory timestamp after linking and
any local signing. The ICNS is a link dependency so an icon-only update
also runs these steps with Ninja.

To verify an update, relaunch the app from the same path and compare its
visible Dock tile with Terminal at rest. A running instance can retain
its original tile until it quits. Hiding the window to the tray keeps
that instance running.

## macOS menu bar

`TrayController` uses the [V and evening star](../icon/vesper/menu-bar.svg)
as a template icon. AppKit supplies the tint for the current menu bar and
selection. If Qt cannot load the SVG, startup supplies the application icon.

`TrayControllerMac.mm` attaches the native menu after the QML window loads.
Opening the menu keeps the window in the background. The first action hides
the active window or brings a hidden, minimized or inactive window forward.
Menu labels follow the application's language. Qt 6.7 and newer can load
system symbols by name. The labels work without symbols on older Qt builds.

- When idle on the services, local, link or settings page, the menu offers
  local playback, link playback and settings. Navigation is checked again
  on selection because those actions clear the current playback.
- During playback the menu reads the title and available commands from
  [macOS media controls](MacMediaControls.md). It offers play or pause,
  queue navigation or 15-second skips as available. Privacy mode shows
  only Vesper as the title. Media commands keep the window in the background.
- Quit remains available in every state.

Run `nix develop -c ./build-nix/app_viewmodel_state_test macTrayMenu macVideoMediaControls`
in a macOS desktop session to check the template flag, native menu entries,
translations, navigation guards and video controls. The Navidrome playback
test covers track selection with the audio player minimized.

## Vesper identity

Desktop windows, tray menus and launcher labels use Vesper. Qt's internal
application and organization names remain `vibePlayerQT` to keep the existing
profile, session database and credentials accessible. The desktop executable is `Vesper`, the CLI is `Vesper.com` on Windows and
`Vesper-cli` elsewhere, and the playback host is `VesperPlayback`. Release files
use the Vesper prefix. The NSIS uninstall key, MSI upgrade GUID, Flatpak ID,
server device ID and remote backup paths remain stable across upgrades.

The [icon assets](../icon/vesper/README.md) provide PNG for Qt and Linux,
ICO for Windows binaries and installers, and ICNS for the macOS bundle.

## Settings

`SessionRepository` stores desktop settings through `QSettings`.

Current setting:

- `desktop/minimizeToTray`

## Platform Notes

- Windows tray behavior should be verified directly.
- Linux tray support varies by desktop environment and should be validated on at least one GNOME/KDE-style setup.

## Windows graphics startup diagnostics

For local builds, `scripts/run-desktop.ps1` provides Qt/OpenSSL runtime paths
without changing persistent environment settings. Hardware graphics remain the
default. `-SoftwareRendering` opts into Qt's D3D11 WARP interface renderer for
machines whose graphics driver crashes during startup. It preserves RHI effects
and leaves the separately embedded libmpv renderer unchanged.

The 2026-10-08 startup crash was reproduced in Intel driver
`igd10iumd64.dll` (`27.20.100.9565`, offset `0x291660`, invalid read at `0xE8`).
WARP passed a 90-second native debug-event observation without an access
violation. See [Windows build notes](../docs/BuildWindows.md#intel-d3d11-startup-crash-workaround)
for the launch command, limitations and the official Qt graphics reference.

## Modal backdrop ownership

`DialogBackdropBlur` assigns an explicit visual parent to each
`ShaderEffectSource` created inside a `MultiEffect.source` property. The
service popup reuses its capture sources while on the service page, and the
PIN popup clears its sources when hidden. In Qt 6.7.3, parentless captures
can retain scene/window references after the popup closes; the IPTV playback,
service-popup and picker regression previously crashed during root-window focus
cleanup. The corrected ownership is covered by `native_iptv_import_playback`.
See [file-selection lifecycle](FileSelection.md) for details and verification.
