#!/usr/bin/env bash
# Homebrew no longer ships an Intel mpv bottle. Build the native Cocoa backend
# against binary dependencies without replacing the runner's Python or Qt.
set -euo pipefail

work="$RUNNER_TEMP/intel-mpv"
prefix="$work/deps"
mkdir -p "$work"
cd "$work"
curl -fsSL --retry 3 -o micromamba.tar.bz2 \
  https://conda.anaconda.org/conda-forge/osx-64/micromamba-2.10.0-0.tar.bz2
echo "17b20c4271d65c030a5c86788f5ca86eb575187209f626edabdb8c6a875c6838  micromamba.tar.bz2" | shasum -a 256 -c -
tar -xjf micromamba.tar.bz2 bin/micromamba
bin/micromamba create --no-rc -y -r "$work/mamba" -p "$prefix" -c conda-forge \
  'ffmpeg=7' 'libplacebo>=7.387' libass expat 'openssl=3' meson ninja pkg-config p7zip zlib libiconv

curl -fsSL --retry 3 -o mpv.tar.gz https://codeload.github.com/mpv-player/mpv/tar.gz/refs/tags/v0.42.0
echo "bcfebbfa2b65a6d88dc97ea18117831072373e38b5785a2afb874ed4df5070dd  mpv.tar.gz" | shasum -a 256 -c -
tar -xzf mpv.tar.gz
# mpv 0.42 builds MetalLayer only with Vulkan, but View references it unconditionally.
patch -d mpv-0.42.0 -p1 <<'PATCH'
--- a/video/out/mac/view.swift
+++ b/video/out/mac/view.swift
@@ -32,3 +32,5 @@
+        #if HAVE_VULKAN
-        if let metalLayer = layer as? MetalLayer {
-            return !metalLayer.isOpaque
-        }
+        if let metalLayer = layer as? MetalLayer {
+            return !metalLayer.isOpaque
+        }
+        #endif
PATCH
export PATH="$prefix/bin:$PATH"
export PKG_CONFIG_LIBDIR="$prefix/lib/pkgconfig:$prefix/share/pkgconfig"
# fontconfig requires expat.pc from the development package.
pkg-config --cflags libass >/dev/null
# Swift imports Darwin through Cocoa with the conda include directory on -I.
# Keep the SDK's curses.h paired with its own unctrl.h during the build.
if [[ -e "$prefix/include/unctrl.h" ]]; then
  mv "$prefix/include/unctrl.h" "$work/conda-unctrl.h"
  trap 'mv "$work/conda-unctrl.h" "$prefix/include/unctrl.h"' EXIT
fi
meson setup build mpv-0.42.0 --prefix="$prefix" --buildtype=release --wrap-mode=nodownload \
  -Dlibmpv=true -Dcplayer=false -Dcocoa=enabled -Dgl-cocoa=enabled -Dmanpage-build=disabled
meson install -C build
test -f "$prefix/include/mpv/client.h"
lipo "$prefix/lib/libmpv.dylib" -verify_arch x86_64
{
  echo "MPV_ROOT=$prefix"
  echo "OPENSSL_ROOT_DIR=$prefix"
  echo "AQT_7Z=$prefix/bin/7z"
} >> "$GITHUB_ENV"
mkdir -p "$work/tools"
ln -sf "$prefix/bin/ninja" "$work/tools/ninja"
ln -sf "$prefix/bin/ffmpeg" "$work/tools/ffmpeg"
echo "$work/tools" >> "$GITHUB_PATH"
