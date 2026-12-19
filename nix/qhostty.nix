{
  lib,
  stdenv,
  callPackage,
  cmake,
  ninja,
  pkg-config,
  zig_0_17,
  ncurses,
  qt6,
  kdePackages,
  libglvnd,
  libxkbcommon,
  wayland,
  xorgproto,
  fontconfig,
  freetype,
  harfbuzz,
  libpng,
  zlib,
  oniguruma,
  simdutf,
  glslang,
  spirv-cross,
}: let
  deps = callPackage ../build.zig.zon.nix {};
in
  stdenv.mkDerivation {
    pname = "qhostty";
    version = "0.1.0";

    src = lib.fileset.toSource {
      root = ../.;
      fileset = lib.fileset.unions [
        ../build.zig
        ../build.zig.zon
        ../dist/linux
        ../images
        ../include
        ../pkg
        ../po
        ../qt
        ../src
        ../vendor
      ];
    };

    nativeBuildInputs = [
      cmake
      ninja
      pkg-config
      ncurses
      qt6.wrapQtAppsHook
    ];

    buildInputs = [
      qt6.qtbase
      qt6.qtwayland
      qt6.qtmultimedia
      kdePackages.layer-shell-qt
      kdePackages.kwindowsystem
      kdePackages.kglobalaccel
      libglvnd
      libxkbcommon
      wayland
      xorgproto
      fontconfig
      freetype
      harfbuzz
      libpng
      zlib
      oniguruma
      simdutf
      glslang
      spirv-cross
    ];

    preConfigure = ''
      export ZIG_GLOBAL_CACHE_DIR="$TMPDIR/zig-cache"
    '';

    cmakeDir = "../qt";
    cmakeFlags = [
      "-DZIG_EXECUTABLE=${lib.getExe zig_0_17}"
      "-DBUILD_TESTING=OFF"
      "-DCMAKE_REQUIRE_FIND_PACKAGE_LayerShellQt=ON"
      "-DCMAKE_REQUIRE_FIND_PACKAGE_KF6WindowSystem=ON"
      "-DCMAKE_REQUIRE_FIND_PACKAGE_KF6GlobalAccel=ON"
      "-DCMAKE_REQUIRE_FIND_PACKAGE_Qt6Multimedia=ON"
      "-DCMAKE_REQUIRE_FIND_PACKAGE_Qt6WaylandClientPrivate=ON"
      "-DQHOSTTY_GHOSTTY_OPTIMIZE=ReleaseFast"
      "-DQHOSTTY_BUNDLE_RESOURCES=ON"
      "-DQHOSTTY_ZIG_FLAGS=--system;${deps};-Dversion-string=1.4.0"
    ];

    # Keep both resources private: Ghostty expects terminfo beside its
    # resources directory, and the GTK package owns the public paths.
    postInstall = ''
      mkdir -p "$out/share/qhostty"
      mv "$out/share/ghostty" "$out/share/terminfo" "$out/share/qhostty/"
    '';
    qtWrapperArgs = ["--set" "GHOSTTY_RESOURCES_DIR" "${placeholder "out"}/share/qhostty/ghostty"];

    doInstallCheck = true;
    installCheckPhase = ''
      runHook preInstallCheck
      "$out/bin/qhostty" +version
      test -s "$out/share/qhostty/ghostty/shell-integration/bash/ghostty.bash"
      test -d "$out/share/qhostty/ghostty/themes"
      TERMINFO="$out/share/qhostty/terminfo" infocmp xterm-ghostty >/dev/null
      runHook postInstallCheck
    '';

    meta = {
      description = "Qt 6 terminal emulator powered by Ghostty";
      homepage = "https://github.com/angristan/qhostty";
      license = lib.licenses.mit;
      mainProgram = "qhostty";
      platforms = ["x86_64-linux" "aarch64-linux"];
    };
  }
