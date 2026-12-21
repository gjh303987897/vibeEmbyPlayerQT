{
  description = "Vesper (vibeEmbyPlayerQT) cross-platform Qt6 + libmpv development environment";

  inputs = {
    nixpkgs.url = "https://channels.nixos.org/nixpkgs-unstable/nixexprs.tar.zst";
  };

  outputs =
    { self, nixpkgs }:
    let
      supportedSystems = [
        "aarch64-darwin"
        "x86_64-darwin"
        "x86_64-linux"
        "aarch64-linux"
      ];
      forAllSystems = nixpkgs.lib.genAttrs supportedSystems;
    in
    {
      devShells = forAllSystems (
        system:
        let
          pkgs = import nixpkgs { inherit system; };
          lib = pkgs.lib;

          qtPackages = with pkgs.qt6; [
            qtbase
            qtdeclarative
            qtshadertools
            qtsvg
            qtimageformats
          ];

          qtEnv = pkgs.qt6.env "vesper-qt6-env" qtPackages;
        in
        {
          default = pkgs.mkShell {
            name = "vesper-dev";

            nativeBuildInputs = [
              pkgs.cmake
              pkgs.ninja
              pkgs.pkg-config
              pkgs.qt6.wrapQtAppsHook
            ];

            buildInputs =
              qtPackages
              ++ [
                pkgs.mpv-unwrapped
                pkgs.openssl
                pkgs.ffmpeg
              ]
              ++ lib.optionals pkgs.stdenv.hostPlatform.isLinux [
                pkgs.dbus
                pkgs.gnome-keyring
                pkgs.libGL
                pkgs.libsecret
                pkgs.libxkbcommon
              ];

            # Expose unified Qt6 plugin and QML trees for local builds & CTest.
            QT_PLUGIN_PATH = "${qtEnv}/lib/qt-6/plugins";
            QML_IMPORT_PATH = "${qtEnv}/lib/qt-6/qml";
            QML2_IMPORT_PATH = "${qtEnv}/lib/qt-6/qml";
            VESPER_NIX_QT_ROOT = "${qtEnv}/lib/qt-6";

            shellHook =
              lib.optionalString pkgs.stdenv.hostPlatform.isDarwin ''
                # CMake on macOS links OpenSSL 3 directly and symlinks libcrypto.3.dylib
                # and libssl.3.dylib into the test directory for TLS regression tests.
                export OPENSSL_CRYPTO_LIBRARY="${pkgs.openssl.out}/lib/libcrypto.3.dylib"
                export OPENSSL_SSL_LIBRARY="${pkgs.openssl.out}/lib/libssl.3.dylib"
                export OPENSSL_INCLUDE_DIR="${pkgs.openssl.dev}/include"

                # Match the macOS SDK version used by nixpkgs Qt6 to avoid ld target warnings.
                export MACOSX_DEPLOYMENT_TARGET="14.4"

                # nix develop sets TMPDIR=/tmp/nix-shell.*, where /tmp is a symlink to
                # /private/tmp on macOS. Canonicalize it so path-safety and canonical-path
                # tests see a real directory without symlinked ancestors.
                if [ -n "''${TMPDIR:-}" ] && [ -d "$TMPDIR" ]; then
                  TMPDIR="$(cd "$TMPDIR" && pwd -P)"
                  export TMPDIR
                  export TEMPDIR="$TMPDIR"
                  export TMP="$TMPDIR"
                  export TEMP="$TMPDIR"
                fi
              ''
              + ''
                echo "Vesper Nix devShell ready (Qt ${pkgs.qt6.qtbase.version}, libmpv ${pkgs.mpv-unwrapped.version}, OpenSSL ${pkgs.openssl.version}, FFmpeg ${pkgs.ffmpeg.version})"
                echo "  Configure: cmake -S . -B build-nix -G Ninja -DCMAKE_BUILD_TYPE=Debug"
                echo "  Build:     cmake --build build-nix --parallel"
                echo "  Test:      bash scripts/test-with-system-credentials.sh --test-dir build-nix --output-on-failure"
              '';
          };
        }
      );
    };
}
