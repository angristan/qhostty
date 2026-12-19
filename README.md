# <img src="qt/resources/icons/qhostty.svg" width="40" height="40" alt=""> Qhostty

Qhostty is an experimental native Qt 6 frontend for the [Ghostty](https://ghostty.org/) terminal core. It targets KDE Plasma on Linux and does not use GTK or libadwaita at runtime.

## GTK vs Qt on KDE Plasma

Compare the tabs and context menus in dark mode, then the split panes with Vim and the same color palette. Select a screenshot to view it at full size.

<table>
  <tr>
    <th>Ghostty · GTK</th>
    <th>Qhostty · Qt 6</th>
  </tr>
  <tr>
    <td><a href="docs/screenshots/ghostty-gtk.png"><img src="docs/screenshots/ghostty-gtk.png" alt="Ghostty’s GTK tabs and context menu on a dark Plasma desktop"></a></td>
    <td><a href="docs/screenshots/qhostty-qt.png"><img src="docs/screenshots/qhostty-qt.png" alt="Qhostty’s Qt tabs and context menu on the same dark Plasma desktop"></a></td>
  </tr>
  <tr>
    <td><a href="docs/screenshots/ghostty-gtk-splits.png"><img src="docs/screenshots/ghostty-gtk-splits.png" alt="Ghostty GTK on KWin Wayland with Vim and a color palette in two panes"></a></td>
    <td><a href="docs/screenshots/qhostty-qt-splits.png"><img src="docs/screenshots/qhostty-qt-splits.png" alt="Qhostty on KWin Wayland with the same Vim session and palette in Qt split panes"></a></td>
  </tr>
</table>

Qhostty currently provides:

- Ghostty terminal, PTY, font, configuration, and OpenGL rendering
- Native Qt windows, detachable tabs, nested splits, search, and title UI
- Keyboard, IME, mouse, smooth scrolling, focus, both clipboards, DPI, and resize handling
- Single-instance activation with working-directory and command forwarding
- A persistent quick terminal with Plasma Wayland and X11 integration
- KDE global shortcuts for Ghostty `global:` bindings when KGlobalAccel is available
- A searchable command palette and an OpenGL terminal inspector
- Per-surface readonly, key-state, progress, scrollbar, child-exit, and renderer-health UI
- Command-finished notifications, desktop notifications, URLs, terminal export, and close confirmation
- Plasma launcher metadata, AppStream metadata, icons, and a Dolphin service action

## What Qt replaces

Custom bell sounds (`bell-features = audio`) require Qt Multimedia at build time. System bells, attention requests, title indicators and pane borders work without it.

GTK4 becomes Qt 6 Widgets: `QOpenGLWidget` displaying frames from Ghostty's EGL render thread, `QSplitter` for splits, `QTabBar` for tabs, `QMessageBox` for dialogs.

Qt imports DMA-BUF frames as EGL images to avoid reading pixels back to the CPU. If export or import fails, Qt uploads RGBA pixels instead. Set `QHOSTTY_CPU_PRESENT=1` to force this fallback when troubleshooting display issues.

libadwaita is dropped rather than reimplemented. Its widgets become plain Qt ones, and its styling role falls to the desktop's own Qt style, which is Breeze under Plasma. That is why Qhostty looks native on KDE without depending on anything from KDE.

The optional KDE Frameworks packages cover only what Qt has no portable API for: quick-terminal placement and layering (LayerShellQt), the quick-terminal slide effect and X11 window state (KF6WindowSystem), and global shortcuts (KF6GlobalAccel). Kirigami is not used.

## NixOS

Run the Qt frontend without installing it:

```sh
nix run github:angristan/qhostty#qhostty
```

The explicit `#qhostty` matters: the default output remains GTK Ghostty.
For a declarative install, add `inputs.qhostty.url = "github:angristan/qhostty";`
to your flake and include this in a NixOS module with access to that input:

```nix
environment.systemPackages = [
  inputs.qhostty.packages.${pkgs.stdenv.hostPlatform.system}.qhostty
];
```

The package includes the KDE integrations, Qt Multimedia, themes, shell
integration and terminfo. Its resources are private so it can be installed
alongside GTK Ghostty. Both frontends read the same Ghostty configuration.

On Plasma, launch **Qhostty** from Kickoff or KRunner. Dolphin offers **Open
Qhostty Here** on directories. To use Dolphin's built-in terminal action too,
choose Qhostty as the terminal emulator in **System Settings → Default Applications**.

## Build

Requirements: Zig 0.17, CMake 3.25 or newer, Ninja, Qt 6.5 or newer with Core, DBus, Gui, Network, Widgets, OpenGL, and OpenGLWidgets, Fontconfig, pkg-config, libxkbcommon (including X11), wayland-client, X11 protocol headers, a C++20 compiler, and OpenGL 4.3 with EGL.

LayerShellQt, KF6WindowSystem, and KF6GlobalAccel are optional at build time. They enable exact Plasma quick-terminal placement, KWin effects, and KDE global shortcuts.

```sh
cmake -S qt -B build/qt -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DBUILD_TESTING=ON
cmake --build build/qt --parallel
build/qt/qhostty +version
build/qt/qhostty
```

For a portable release build:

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

A Plasma Wayland smoke test must cover shell rendering, keyboard shortcuts, IME preedit and commit, selection, both clipboards, mouse-reporting applications, scrolling, tabs, nested splits, window creation, configuration reload, 100% and fractional scaling, and clean shutdown.

## Platform limits

- Plasma Wayland is the primary target. Plasma X11 receives build and startup smoke coverage.
- Exact Wayland quick-terminal placement and layering require LayerShellQt. Without it, Qhostty uses a normal frameless tool window because Wayland clients cannot choose their own global position.
- Global shortcuts require KF6GlobalAccel and Plasma approval. Other desktops need their own shortcut integration.
- Single-instance forwarding supports working directory, title, font size, command, initial input, wait behavior, and `-e` command arguments. Arbitrary per-window Ghostty CLI configuration is not replayed in the running process.
- Secure keyboard entry has no reliable Linux equivalent. Structural undo/redo, background-only opacity toggling, and built-in update checks are reported as unsupported and omitted from the command palette.
- Floating and activation requests remain subject to the Wayland compositor's focus and stacking policy.
- Application-requested resizing is disabled by default (`vt-window-resize-allowed`). On Wayland, enabling it also requires building with Qt 6.8+ and matching Qt Wayland private development headers so Qhostty can skip tiled windows.
- AMD and NVIDIA rendering, physical mixed-DPI displays, and CJK input still need broader testing.

See [PLAN.md](PLAN.md) for the roadmap. Qhostty is independent from the official Ghostty project and uses the [MIT license](LICENSE).
