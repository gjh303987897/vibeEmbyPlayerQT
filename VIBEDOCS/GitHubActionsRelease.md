# GitHub Actions Release Pipeline

## Scope

This document records the automated push build and packaging pipeline.

The pipeline lives at `.github/workflows/build-release.yml` and builds:

- Windows x86_64: portable ZIP, NSIS `.exe`, and MSI
- macOS x86_64: ZIP and unsigned `.dmg`
- macOS arm64: ZIP and unsigned `.dmg`
- Linux x86_64: tar.gz, AppImage, `.deb`, `.rpm`, and `.flatpak`
- Linux arm64: tar.gz, AppImage, `.deb`, `.rpm`, and `.flatpak`

Each push to `main` builds all packages. Pushing a version tag such as `v1.0.0-stable` or `v1.0.1-beta.1` builds the same packages and publishes them to the matching GitHub Release.

Release filenames start with `Vesper-<version>-<platform>-<architecture>`. Windows installers add `-installer` before the extension. The NSIS uninstall key and MSI upgrade GUID still identify previous installations. Linux DEB and RPM packages use `vesper` and declare the transition from `vibeplayerqt`. Flatpak keeps its existing application ID.

## Build Model

The workflow separates compilation from packaging. A five-platform `build` matrix uses CMake as the single build and install entry point, runs the tests, validates the installed tree, and uploads a short-lived `build-input-*` artifact. Package-format jobs then consume that installed tree independently:

- `portable`: Windows/macOS ZIP and Linux tar.gz
- `native`: NSIS EXE, MSI, DMG, DEB, and RPM, with one matrix job per format and architecture
- `appimage`: one job per Linux architecture
- `flatpak`: one job per Linux architecture

This separation keeps a Flatpak, installer, or archive failure in its own GitHub Actions job instead of mixing every format into the platform compilation job. Windows and macOS build inputs are transported inside ZIP files; Linux uses tar.gz so executable modes and symbolic links survive `upload-artifact` transfer.

### Build input upload retries

The build job checks that the platform archive and `CPackConfig.cmake` are both
nonempty files before uploading them. A staging error fails the job immediately.
The archive is already compressed, so the outer artifact uses compression level 0.

If GitHub's artifact service times out during `CreateArtifact` or the upload
otherwise fails, the same runner retries after 30 seconds and then 90 seconds.
Only the first two attempts allow the job to continue on error. Each delay and
retry checks the preceding upload's [step outcome](https://docs.github.com/en/actions/reference/workflows-and-actions/contexts#steps-context).
The retries use [overwrite](https://github.com/actions/upload-artifact#overwriting-an-artifact)
in case GitHub created the artifact before the client timed out. All attempts
use the same platform-specific name and one-day retention. The last attempt
propagates failures so packaging cannot proceed without the build input.

The `build` step compiles **every** target, including all `*_test` executables, and the `ctest` step then
runs them, so a unit test target is as much a CI gate as the application binary. Two consequences are
recorded because both broke the matrix:

- Each test target lists its sources explicitly, so it must also link every Qt module those sources
  include. `Qt6::Concurrent` was missing from `webdav_download_planner_test` (it compiles
  `WebDavClient.cpp`, which uses `QtConcurrent::run`) and `Qt6::Xml` was missing from
  `encrypted_hls_packager_test` (it compiles `TsslBackupService.cpp`, which uses `QDomDocument`). The
  application target linked both, so only CI - which builds the tests - noticed.
- History fixtures must not use calendar dates; see `GlobalPlaybackHistory.md`. They pruned themselves
  out of the retention window and `ctest` failed once the build got past the link errors.

On failure the CTest step preserves its exit code and annotates failed suites from
`LastTestsFailed.log`. It extracts Qt test names and source locations from
`build/*-results.txt` and CTest's `LastTest.log`. An interrupted audit also reports
the last test entered. Annotations omit assertion values and raw diagnostics.
`app_viewmodel_state` has a 180-second limit for its delayed network fixtures and
software-rendered UI checks. The audit suite has a 240-second budget on macOS and 120 seconds elsewhere.
The audit test uses a scoped `std::thread` join so the
completion signal also works with Apple libc++ builds lacking `std::jthread`.

The Linux `cli_integration` test passes the Qt offscreen platform and plugin
directory to its detached playback and scheduling hosts. Both hosts create a
`QGuiApplication` even when their windows are hidden.

`tests/LocalTlsTestHelpers.h` binds the HTTPS fixtures to a loopback address
returned for `localhost`, the DNS name in the test certificates. On macOS the
fixtures require Qt's OpenSSL backend to load their PEM keys. CMake creates
`build/test-openssl` with links to `libcrypto.3.dylib` and `libssl.3.dylib` from
the selected OpenSSL installation. CTest prepends this directory to
`DYLD_LIBRARY_PATH` only for `audit_regression` and `app_viewmodel_state`.
Exposing the entire Intel conda library directory overrides Apple's `libiconv.2.dylib`
and leaves `libcups` with missing `iconv` symbols, causing a crash at `0xBAD4007`.
Initialization fails immediately if the backend cannot load.
The audit fixture bypasses system proxy lookup and uses TLS 1.2 for the macOS
ALPN server. Failure diagnostics include the certificate case and Qt backend.
The SQLite lock test checks the configured 3000 ms timeout before exercising
contention with a 250 ms timeout on its isolated reader.
HTTP fixtures use explicit IPv4 addresses or bind to the resolved loopback for localhost URLs, including S3 backups.
The UI heartbeat checks wait for timer events while a worker gate or database
lock holds the operation open. The service card test releases the writer lock after
ten timer events. The WebDAV test temporarily extends the refresh interval on
its own ViewModel while serial PUTs complete. It checks that the uploads armed
the timer, navigates away in the navigation case, then restores the normal
200 ms interval. Both cases observe one timeout. The three-file burst must
produce exactly one additional PROPFIND and navigation must produce none.

Ubuntu 24.04 uses FFmpeg 6.1.1. Both `cli_integration` and `encrypted_hls_restorer`
exercise stream copy with this version, which can omit the `frame` progress key.
See [EncryptedHlsRestore.md](EncryptedHlsRestore.md) for the output checks.

`encrypted_hls_playback_proxy` also exercises the real `PlayerController`, so
its runtime dependencies and libmpv initialization requirements are CI gates:

- Windows `0xc0000135` indicates a missing DLL before the test can run. The
  pinned `libmpv-2.dll` directly imports `vulkan-1.dll`; copying libmpv alone is
  insufficient on a runner without a Vulkan runtime. The workflow fetches the
  official LunarG components ZIP, verifies `VULKAN_RUNTIME_SHA256`, and passes
  the extracted x64 directory to CMake. Both DLLs are copied beside the test and
  application and installed into the Windows package. Package validation checks
  the Vulkan loader too. Its license is included under `licenses`.
- macOS Qt startup can change the C numeric locale. PlayerController resets
  `LC_NUMERIC` to `C` before `mpv_create`, as required by the client API. Tests
  check this boundary rather than relying on the runner's locale environment.
- Ubuntu 24.04 supplies mpv 0.37, whose positional `loadfile` arguments differ
  from mpv 0.38 and later. PlayerController uses named client API arguments for
  cache and resume options, preserving compatibility without disabling playback
  assertions or dropping the local cache limits.
- Linux runners without a sound card use `SDL_AUDIODRIVER=dummy` for this test.
  This lets mpv's SDL fallback play the audio while the test decodes and verifies
  the embedded cover.

References: [official Vulkan runtime](https://vulkan.lunarg.com/sdk/home/),
[libmpv client API](https://github.com/mpv-player/mpv/blob/master/include/mpv/client.h),
[mpv loadfile contract](https://mpv.io/manual/stable/#command-interface).

Main commands:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build --build-config Release --output-on-failure
cmake --install build --config Release --prefix package
```

Packaging always starts from the `package` install directory instead of collecting build-tree files manually.

Native installers are configured by `cmake/Packaging.cmake`. Their independent jobs pass the restored install tree to CPack through `CPACK_INSTALLED_DIRECTORIES` and disable a second `CPACK_INSTALL_CMAKE_PROJECTS` install pass:

- `NSIS` and `WIX` on Windows
- `DragNDrop` on macOS
- `DEB` and `RPM` on Linux

The application and package metadata default to the numeric version from `project()`. A version tag such as `v1.2.3-beta.1` overrides `VIBEPLAYER_PACKAGE_VERSION` with the complete `1.2.3-beta.1` SemVer value; commit builds keep the project version internally while the artifact filename contains the short commit SHA. `cmake/SemVer.cmake` is the shared parser used by the application and CPack configuration.

Windows MSI metadata is limited to the numeric `major.minor.patch` core, while the artifact filename and application version retain the complete SemVer. Native Linux packages translate prereleases so package-manager ordering remains correct:

- DEB: `1.2.3-beta.1` becomes upstream version `1.2.3~beta.1` with package release `1`.
- RPM: `1.2.3-beta.1` becomes version `1.2.3` with release `0.beta.1.1`.
- A stable `1.2.3` uses the native release `1`, which sorts after either prerelease form.

## Qt Deployment

CMake uses `qt_generate_deploy_qml_app_script()` after `install(TARGETS)`.

This lets Qt deploy:

- Qt runtime libraries
- Qt plugins
- QML runtime imports used by `Main.qml`
- platform `qt.conf`

Windows and macOS use Qt's platform deployment tools underneath. Linux uses Qt's CMake runtime dependency deployment.

## Native credential storage

Linux compilation also requires `libsecret-1-dev`; runtime credential persistence
requires libsecret, a user D-Bus session and an unlocked Secret Service provider.
macOS links the system Security/CoreFoundation frameworks. Windows retains its
existing DPAPI/Credential Manager backend and runtime dependencies.
The Unix CTest step uses `scripts/test-with-system-credentials.sh` with a temporary
GNOME Keyring or Keychain containing only synthetic test secrets. The Linux matrix
also runs a process with an unavailable D-Bus address to verify fail-closed storage.
These CI changes have not yet been run from the current Windows workspace.
Details are in [NativeCredentialStore](NativeCredentialStore.md).

## libmpv Dependency

Windows resolves the standard x86_64 development package pinned by
`deps/libmpv.lock.json` from `zhongfly/mpv-winbuild`. CI and local builds use
`scripts/fetch-mpv-dev.ps1` to verify the archive SHA-256, extract into
`third_party/mpv/dev` and verify the import library and runtime DLL hashes.
Actions caches the archive by lock file digest and checks its SHA-256 on reuse.
The [upstream retention policy](https://github.com/zhongfly/mpv-winbuild#release-retention-policy)
keeps 30 days of builds. If a cold download returns 404, refresh the tag,
asset and hashes together, run the script and include any changed headers
and import library in the same commit.
The Vulkan loader is fetched separately from the official LunarG runtime ZIP;
its version and archive SHA-256 are pinned in the workflow environment. CMake
copies and installs both runtime DLLs, and the package includes the Vulkan
runtime license.

Windows CI configures CMake with `clang-cl` and `lld-link`, matching the local `scripts/configure-clang.cmd` flow while still using the MSVC-compatible Qt package.

Apple Silicon CI uses Homebrew's `mpv` and `openssl@3` prefixes. Intel CI uses
`scripts/build-macos-intel-mpv.sh` because the Intel runner otherwise spends
the job budget compiling Homebrew dependencies. The script verifies SHA-256
digests for micromamba and the mpv 0.42.0 source archive. It resolves binary
dependencies including the `expat` development files for fontconfig, checks `pkg-config --cflags libass`, and builds libmpv with
Cocoa and OpenGL enabled. During compilation the script temporarily moves the
conda `unctrl.h` outside the header search path so Swift imports the matching
Darwin declarations from the SDK. The exit trap restores the header. The pinned mpv 0.42.0 Swift view references `MetalLayer` even when Meson omits
its Vulkan sources. The Intel script guards that branch with `HAVE_VULKAN`
and uses FFmpeg 7. Only Ninja and FFmpeg are added to the job PATH.

Both jobs set `MPV_ROOT` and `OPENSSL_ROOT_DIR`. CMake requires both
`include/mpv/client.h` and the library under `lib` in that prefix and shares
them through `MPV::MPV` across the desktop, playback helper and test targets.
Linux and macOS builds without an explicit prefix use `pkg-config`.
The builds link `OpenSSL::Crypto`. This keeps both test
executables and the deployed application away from Apple's private libcrypto
compatibility shim, which aborts direct loads on Apple Silicon.

Qt's deployment script checks the desktop, CLI and playback executables and
searches `MPV_ROOT/lib` for libraries to copy into `Vesper.app/Contents/Frameworks`.
Package validation rejects absolute links to Homebrew and the temporary Intel prefix.
ZIP and DMG artifacts use inside-out ad-hoc signing (`scripts/sign-macos-bundle.sh`) after `macdeployqt` so Apple Silicon (`arm64`) accepts all rewritten Mach-O frameworks, plugins and dylibs without `CODESIGNING / Invalid Page` termination. Apple Developer ID signing and notarization must still be added before treating the DMG as a notarized public distribution.

Linux sets install RPATH to `$ORIGIN/../lib` so the installed executable can load libraries deployed beside it.

## Native Linux Packages

The DEB and RPM packages install under `/usr` and include the same deployed Qt, QML, plugin, and libmpv runtime files as the portable archive. CPack asks `dpkg-shlibdeps` to derive DEB system dependencies from the installed binaries. The staged `usr/lib` directory is passed as a private-library search path so ARM64 Qt and libmpv dependencies are resolved from the package payload instead of an incompatible runner library set. Because native packaging runs on a fresh runner, the DEB job also installs `libcjson1`, `libmariadb3`, `libmysofa1` and `libsecret-1-0`; this lets `dpkg-shlibdeps` resolve the deployed media, Qt SQL and credential libraries and record the corresponding package dependencies. RPM keeps its standard automatic requirements/provides scan.

The packages are built on Ubuntu 24.04. They are intended for compatible Debian/Ubuntu and Fedora/RHEL/openSUSE systems, but the oldest supported glibc is therefore bounded by the Ubuntu 24.04 build environment. Broader old-distribution compatibility would require building on an older baseline or in distribution-specific containers.

## Flatpak Bundle

`packaging/flatpak/build-bundle.sh` converts the already deployed Linux package directory into an installable single-file Flatpak bundle. The application ID is `io.github.gjh303987897.vibeEmbyPlayerQT`, the runtime is `org.freedesktop.Platform` 25.08, and the bundle points installers to the Flathub runtime repository. Before invoking `flatpak build-init`, each Flatpak job adds the user-scoped Flathub remote and installs the matching architecture of both `org.freedesktop.Platform//25.08` and `org.freedesktop.Sdk//25.08`. The script renames exported desktop/icon files to the application ID and scales the application icon to Flatpak's 512x512 maximum.

Installing both refs is required: `flatpak build-init` does not download the SDK automatically. Without this setup it fails with `org.freedesktop.Sdk/<arch>/25.08 not installed`.

The bundle grants network, IPC, X11, Wayland, PulseAudio, GPU, and host filesystem access. Host filesystem access is required for the current media-source and local-file behavior. The bundle contains the application but not the Flatpak runtime; installation may download the matching runtime.

## Release Strategy

The workflow publishes releases from `v`-prefixed tags that comply with [Semantic Versioning 2.0.0](https://semver.org/):

```text
v1.0.1-stable
v1.0.1-alpha
v1.0.1-beta.1
v1.0.1-stable+build.19
```

The `major.minor.patch` core and one of the `stable`, `alpha`, or `beta` channel suffixes are mandatory. Alpha and beta may include a numeric suffix; Stable may not. Unknown or missing channel suffixes are ignored. Build identifiers may contain ASCII letters, digits, and hyphens. Numeric prerelease identifiers cannot contain leading zeros. Alpha and Beta tags create or update a GitHub Release marked as a prerelease; Stable tags are marked as the latest release. Artifact filenames use the version without the tag's leading `v`.

For a beta release, create and push:

```bash
git tag v1.0.1-beta
git push origin main
git push origin v1.0.1-beta
```

The release job waits for all portable, native, AppImage, and Flatpak package jobs. It downloads only artifacts whose names start with `release-`, so the short-lived internal `build-input-*` archives are never published in the GitHub Release.

## Release Privacy Guard

GitHub always shows generated "Source code" zip/tar links for a Release tag. The repository uses `.gitattributes` with `export-ignore` so those generated source archives do not include local test fixtures, CI internals, development notes, scripts or VIBEDOCS content.

The release job also inspects the generated source archive and every uploaded binary asset before publishing. It uses format-aware listing for ZIP/tar, NSIS/MSI/DMG, DEB, RPM, and Flatpak artifacts. If a package contains development or local-data paths such as `tests`, `resources`, `fixtures`, `samples`, `cache`, `VIBEDOCS`, `.github`, or scripts, the release job fails before uploading assets. When updating an existing Release, the job deletes old assets before uploading the newly verified files.

## CLI entry points

The installed bundle includes the headless CLI: `bin/Vesper.com` on Windows,
`Vesper.app/Contents/MacOS/Vesper-cli` on macOS, and
`bin/Vesper-cli` on Linux. Windows keeps the same-name desktop `.exe`;
the Linux portable launcher and AppImage `AppRun` forward arguments to the CLI.
Flatpak supports `flatpak run --command=Vesper-cli io.github.gjh303987897.vibeEmbyPlayerQT list`.

The build runs the shared CLI unit and integration tests. Installed packages run
the version and an isolated JSON list smoke check before packaging. The macOS
deployment step passes both helper paths relative to the install prefix, the
working directory of `macdeployqt`. For the Intel conda environment the main
executable supplies the staging library directory via `LC_RPATH` so Qt can
resolve `@rpath/libcrypto.3.dylib` and other dependencies. CI checks that Qt
removed this staging path, bundled OpenSSL 3 and installed all three executables
before running the CLI smoke test.
The bundle also installs VesperPlayback, the independent CLI playback host.
Windows package validation requires its executable alongside .com, .exe and libmpv.
See [CLI.md](CLI.md) for commands and [CliVerification.md](CliVerification.md)
for the Windows verification scope; this local change did not trigger Actions.

## Runner notes

Runner labels were checked against GitHub's hosted runner reference:

- `windows-2022`
- `macos-15-intel`
- `macos-15`
- `ubuntu-24.04`
- `ubuntu-24.04-arm`

Qt packages are installed with `aqtinstall` using Qt 6.7.3:

- Windows: `win64_msvc2019_64`, installed as `msvc2019_64`
- macOS: `clang_64`, installed as `macos`
- Linux x86_64: `linux_gcc_64`, installed as `gcc_64`
- Linux arm64: `linux_gcc_arm64`, installed as `gcc_arm64`

The workflow pins Python 3.13 and `aqtinstall` 3.3.0. Qt archives are extracted with the runner's external `7z` command instead of aqt's default `py7zr` backend. This avoids the intermittent Windows `Bad7zFile: Specified path is bad` failure tracked by [aqtinstall issue #995](https://github.com/miurahr/aqtinstall/issues/995). Linux and macOS install p7zip before the Qt step, while the Windows hosted runner already supplies the same `7z` command used later for the libmpv package.

The Windows 2022 hosted runner supplies NSIS 3 and WiX Toolset 3. Each Linux packaging job installs only its format-specific tools and resolver dependencies: `dpkg-dev`, `libcjson1`, `libmariadb3`, and `libmysofa1` for DEB; `rpm` for RPM; and `flatpak`, `imagemagick`, plus `ostree` for Flatpak. The release inspection job installs the readers needed to validate every published format.
