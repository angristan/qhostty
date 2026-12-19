# Developing Qhostty

## Build

To build [Qhostty](../README.md) from source, you need:

- Zig 0.17, CMake 3.25+, Ninja, pkg-config and a C++20 compiler
- Qt 6.5+ with Core, DBus, Gui, Network, Widgets, OpenGL and OpenGLWidgets
- Fontconfig, libxkbcommon (including X11), wayland-client and X11 protocol headers
- OpenGL 4.3 with EGL

Optional dependencies:

- **LayerShellQt** positions the quick terminal on Plasma Wayland.
- **KF6WindowSystem** enables KWin slide effects and X11 window state handling.
- **KF6GlobalAccel** registers global shortcuts with Plasma.
- **Qt Multimedia** plays custom bell sounds (`bell-features = audio`). System bells, attention requests, title indicators and pane borders work without it.

From the repository root:

```sh
cmake -S qt -B build/qt -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DBUILD_TESTING=ON
cmake --build build/qt --parallel
build/qt/qhostty +version
build/qt/qhostty
```

### Release build

```sh
cmake -S qt -B build/qt-release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DQHOSTTY_GHOSTTY_OPTIMIZE=ReleaseFast \
  -DQHOSTTY_GHOSTTY_CPU=baseline
cmake --build build/qt-release --parallel
```

Install into a staging directory:

```sh
DESTDIR="$PWD/pkgroot" cmake --install build/qt-release --prefix /usr
```

The installed executable loads a private `libghostty.so` from the configured library directory under `qhostty/`. For a self-contained prefix, configure with `-DQHOSTTY_BUNDLE_RESOURCES=ON` and install ncurses tools (`tic` and `infotocap`) before building. Otherwise, supply Ghostty terminfo, themes and shell integration separately.

## Validation

On x86_64 Linux with KVM, `nix build .#checks.x86_64-linux.qhostty-plasma` boots a clean Plasma Wayland VM without GTK Ghostty. It launches Qhostty from Kickoff and checks Bash integration and terminfo. Screenshots are saved in `result/`.

The window tests require a display with OpenGL. On headless Linux, prefix the `ctest` command with `xvfb-run -a`.

```sh
ctest --test-dir build/qt --output-on-failure
! ldd build/qt/qhostty | grep -E 'libgtk|libadwaita'
```

For a manual Plasma Wayland smoke test, check shell rendering, keyboard shortcuts, IME preedit and commit, selection, both clipboards, mouse-reporting applications, scrolling, tabs, nested splits, window creation, configuration reload, 100% and fractional scaling, and clean shutdown.

## Platform limits

- Plasma Wayland is the primary target. Plasma X11 receives build and startup smoke coverage.
- Exact Wayland quick-terminal placement and layering require LayerShellQt. Without it, Qhostty uses a normal frameless tool window because Wayland clients cannot choose their own global position.
- Global shortcuts require KF6GlobalAccel and Plasma approval. Other desktops need their own shortcut integration.
- Single-instance forwarding supports working directory, title, font size, command, initial input, wait behavior, and `-e` command arguments. Arbitrary per-window Ghostty CLI configuration is not replayed in the running process.
- Secure keyboard entry has no reliable Linux equivalent. Structural undo/redo, background-only opacity toggling, and built-in update checks are reported as unsupported and omitted from the command palette.
- Floating and activation requests remain subject to the Wayland compositor's focus and stacking policy.
- Application-requested resizing is disabled by default (`vt-window-resize-allowed`). On Wayland, enabling it also requires building with Qt 6.8+ and matching Qt Wayland private development headers so Qhostty can skip tiled windows.
- AMD and NVIDIA rendering, physical mixed-DPI displays, and CJK input still need broader testing.

## Rendering

A `QOpenGLWidget` displays frames from Ghostty's EGL render thread. Qt imports
DMA-BUF frames as EGL images to avoid copying pixels back to the CPU. If
export or import fails, Qt uploads RGBA pixels instead. To test that fallback,
run `QHOSTTY_CPU_PRESENT=1 build/qt/qhostty`.
