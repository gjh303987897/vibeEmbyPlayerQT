# macOS nix-darwin 开发环境配置记录

配置与验证日期：**2026-12-21**。硬件/系统：Apple Silicon（`aarch64-darwin`），macOS 26.3.1。

本机采用「**系统层 `nix-darwin` + 项目层 `flake.nix` `devShell`**」的分层方案：

- **系统层**（`~/.config/nix-darwin`）：管理多用户 `nix-daemon` 配置（`nix-command flakes`、清华二进制缓存镜像优先）、`zsh` 集成、`direnv` + `nix-direnv` 以及通用轻量工具；不接管现有 macOS 系统偏好与 Homebrew。
- **项目层**（仓库根目录 `flake.nix`、`flake.lock`、`.envrc`）：提供 Vesper 所需的完整可复现工具链，避免污染全局环境。

---

## 1. 组件清单（已验证）

| 层级 | 组件 | 版本 | 说明 |
| --- | --- | --- | --- |
| 系统层 | `nix-darwin` | `master`（`stateVersion = 6`） | 配置路径：`~/.config/nix-darwin/flake.nix`，主机名 `GdeMacBook-Air` |
| 系统层 | `direnv` + `nix-direnv` | 2.38.2 / 3.2.0 | 进入项目目录自动加载并缓存 `devShell` |
| 项目层 | Clang（C++23） | 21.1.8 | Nix Apple SDK 工具链 |
| 项目层 | CMake / Ninja / pkg-config | 4.5.0 / 1.13.2 / 0.29.2 | 构建与依赖探测 |
| 项目层 | Qt 6 | 6.12.1 | `qtbase`（含 SQLite、OpenSSL TLS）、`qtdeclarative`、`qtshadertools`、`qtsvg`、`qtimageformats` |
| 项目层 | `libmpv`（`mpv-unwrapped`） | 0.42.0（`mpv.pc` 2.6.0） | 通过 `pkg-config` 链接 |
| 项目层 | OpenSSL 3 | 3.5.9 | `AesGcmDecryptor` 及 TLS 回归测试所需 `libcrypto.3.dylib` / `libssl.3.dylib` |
| 项目层 | FFmpeg | 9.0.2 | M3U8S 打包/还原与播放代理测试 |

---

## 2. 日常开发命令

### 方式一：使用 `direnv` 自动进入（推荐）

新开终端（让 `nix-darwin` 生成的 `/etc/zshrc` 生效）后，在仓库根目录执行一次授权：

```bash
# 若 flake.nix 尚未被 git 追踪，先加入追踪（Nix flakes 只读取 git 追踪文件）
git add flake.nix flake.lock .envrc
direnv allow
```

之后每次 `cd` 进入仓库都会自动加载完整开发环境，退出目录自动还原。

### 方式二：手动进入 `nix develop`

```bash
nix develop
```

### 配置、构建、测试与运行

在已进入 `devShell` 的终端中执行：

```bash
# 配置（Debug 或 Release）
cmake -S . -B build-nix -G Ninja -DCMAKE_BUILD_TYPE=Debug

# 编译主程序（Vesper.app）、CLI（Vesper-cli）、播放宿主（VesperPlayback）及全部测试
cmake --build build-nix --parallel

# 运行完整测试套件（使用临时 macOS Keychain，避免污染登录钥匙串）
bash scripts/test-with-system-credentials.sh --test-dir build-nix --output-on-failure

# 启动桌面应用或 CLI
./build-nix/Vesper.app/Contents/MacOS/Vesper
./build-nix/Vesper-cli --version
```

---

### 从 Finder 启动开发版

在项目的 `nix develop` 环境中完成配置和构建后，可以直接双击 `build-nix/Vesper.app`。Finder 不继承开发 shell 的 `QML_IMPORT_PATH` 和 `QT_PLUGIN_PATH`。macOS 构建使用 flake 提供的 `VESPER_NIX_QT_ROOT`，在链接后将 QML 和插件路径写入 `Contents/Resources/qt.conf`，再对应用包做本机临时签名。

开发版依赖本机 Nix store 中的 Qt 环境。更新 flake 或清理 Nix store 后，如果出现 `qtquickcontrols2plugin not found`，在仓库根目录重新配置并构建。

```bash
nix develop -c cmake -S . -B build-nix
nix develop -c cmake --build build-nix --target vibePlayerQT
```

## 3. `nix-darwin` 系统维护命令

修改 `~/.config/nix-darwin/flake.nix` 后应用变更：

```bash
sudo darwin-rebuild switch --flake ~/.config/nix-darwin
```

若本机通过本地代理访问 GitHub，在需要更新 lock 文件时可显式传入代理：

```bash
https_proxy=http://127.0.0.1:7890 http_proxy=http://127.0.0.1:7890 nix flake update --flake ~/.config/nix-darwin
```

---

## 4. macOS Nix 环境注意事项

1. **`TMPDIR` 规范化**：`nix develop` 默认把 `TMPDIR` 设为 `/tmp/nix-shell.*`，而 macOS 上 `/tmp` 是指向 `/private/tmp` 的符号链接，会触发 `CliTest::smbPathsStayWithinConfiguredRoot`（检测符号链接祖先）及 `EncryptedHlsPackagerTest`（规范路径比对）失败。`flake.nix` 的 `shellHook` 已自动将 `TMPDIR` 规范化为 `/private/tmp/...`。
2. **OpenSSL 3 路径**：`CMakeLists.txt` 在 macOS 上会读取 `OPENSSL_CRYPTO_LIBRARY` 所在目录并符号链接 `libcrypto.3.dylib` 与 `libssl.3.dylib` 供 TLS 测试使用；`flake.nix` 已自动导出 `OPENSSL_CRYPTO_LIBRARY`、`OPENSSL_SSL_LIBRARY` 与 `OPENSSL_INCLUDE_DIR`。
3. **验证结果**：
   - `cmake` 配置与 `ninja` 全量构建（`414/414` 目标）：通过。
   - `Vesper-cli --version`：输出 `1.0.1-stable`。
   - `ctest` 全量测试：**31/31 通过**（其中 `cli`、`encrypted_hls_packager` 在规范化 `TMPDIR` 后复测 2/2 通过，其余 29/29 首次即通过）。
