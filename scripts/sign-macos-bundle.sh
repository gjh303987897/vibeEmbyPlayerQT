#!/usr/bin/env bash
# Ad-hoc sign a deployed macOS .app bundle inside-out so Apple Silicon (arm64)
# does not kill the process at launch with CODESIGNING / Invalid Page after
# macdeployqt rewrites Mach-O load commands with install_name_tool.
set -euo pipefail

if [[ $# -ne 1 ]]; then
  echo "Usage: $0 <path/to/App.app>" >&2
  exit 2
fi

app="$1"
if [[ ! -d "$app/Contents" ]]; then
  echo "Not a macOS app bundle: $app" >&2
  exit 1
fi

identity="${CODESIGN_IDENTITY:--}"

# Strip extended attributes and ensure copied Homebrew/Qt binaries are writable.
xattr -cr "$app" 2>/dev/null || true
chmod -R u+w "$app"

# Remove stray libtool/qmake metadata files that break strict framework sealing.
if [[ -d "$app/Contents/Frameworks" ]]; then
  find "$app/Contents/Frameworks" -type f \( -name '*.prl' -o -name '*.la' \) -delete
fi

is_macho() {
  local desc
  desc="$(file -b "$1")"
  [[ "$desc" == *Mach-O* ]]
}

sign_target() {
  codesign --force --sign "$identity" "$1"
}

# 1. Sign standalone Mach-O files outside *.framework bundles and Contents/MacOS
#    (Qt PlugIns, QML plugins, loose Homebrew/conda dylibs in Frameworks, etc.).
while IFS= read -r -d '' file_path; do
  if is_macho "$file_path"; then
    sign_target "$file_path"
  fi
done < <(find "$app/Contents" -type f \
  ! -path "$app/Contents/MacOS/*" \
  ! -path "*.framework/*" \
  -print0)

# 2. Sign nested dylibs/modules inside frameworks, then sign each .framework bundle
#    from deepest to shallowest.
if [[ -d "$app/Contents/Frameworks" ]]; then
  while IFS= read -r -d '' nested_lib; do
    if is_macho "$nested_lib"; then
      sign_target "$nested_lib"
    fi
  done < <(find "$app/Contents/Frameworks" -path "*.framework/*" -type f \( -name "*.dylib" -o -name "*.so" \) -print0)

  while IFS= read -r fw_path; do
    [[ -n "$fw_path" ]] || continue
    sign_target "$fw_path"
  done < <(find "$app/Contents/Frameworks" -type d -name "*.framework" | awk '{ print length($0), $0 }' | sort -rn | cut -d' ' -f2-)
fi

# 3. Sign auxiliary executables in Contents/MacOS before sealing the main bundle.
main_exec="$(plutil -extract CFBundleExecutable raw -o - "$app/Contents/Info.plist" 2>/dev/null || true)"
while IFS= read -r -d '' exe_path; do
  if [[ -n "$main_exec" && "$(basename "$exe_path")" == "$main_exec" ]]; then
    continue
  fi
  if is_macho "$exe_path"; then
    sign_target "$exe_path"
  fi
done < <(find "$app/Contents/MacOS" -maxdepth 1 -type f -print0)

# 4. Sign the outer .app bundle itself (signs CFBundleExecutable and seals CodeResources).
sign_target "$app"

# 5. Strictly verify the signed bundle.
codesign --verify --deep --strict --verbose=2 "$app"
