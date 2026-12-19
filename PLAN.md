# Qhostty roadmap

Qhostty is an experimental Qt 6 frontend for Ghostty on Linux. KDE Plasma
on Wayland is the primary target. The next milestone is a first alpha that
people can install, try alongside Ghostty, and remove without disturbing it.

## Before the first alpha

- [ ] Build the [Arch package](packaging/arch/PKGBUILD) in a clean environment.
      Check dependencies, launch it from Plasma, and verify terminfo and shell
      integration without relying on a development checkout.
- [ ] Exercise the renderer on AMD and NVIDIA hardware, including suspend and
      resume, moving between displays, and the CPU upload fallback.
- [ ] Test long-running editor and shell sessions, including CJK composition
      and candidate placement on mixed-DPI displays.
- [ ] Choose a Qhostty version and record the exact upstream Ghostty revision.
      Build release artifacts from the tag, verify checksums, and test a clean
      install, an upgrade, and removal.

## What works today

- [GTK parity tracker](https://github.com/angristan/qhostty/issues/9): all 17
  tracked items are complete, including draggable splits, the tab overview,
  file drops, and clickable notifications. The tracker covers specific
  comparisons with GTK 1.4.0, not every platform feature.
- Window startup, tab placement, split navigation, and pane colors follow
  Ghostty settings ([#16](https://github.com/angristan/qhostty/pull/16),
  [#17](https://github.com/angristan/qhostty/pull/17),
  [#18](https://github.com/angristan/qhostty/pull/18)).
- [Search and close confirmation](https://github.com/angristan/qhostty/pull/19)
  and [rapid split closure](https://github.com/angristan/qhostty/pull/20)
  have regression tests.
- [Nix packaging](https://github.com/angristan/qhostty/pull/21) includes
  private terminal resources so Qhostty and GTK Ghostty can coexist.

See [platform limits](docs/development.md#platform-limits) for unsupported actions and
compositor restrictions.

## Validation

[CI](.github/workflows/qhostty.yml) runs the Qt tests, launches a staged
installation under Xvfb, builds the Nix package, and boots a clean
[Plasma Wayland VM](nix/qhostty-plasma.nix). The VM launches Qhostty from
Kickoff and checks Bash integration and terminfo. See the
[local commands](docs/development.md#validation) to reproduce these checks.

Separate KWin tests have covered Intel graphics with DMA-BUF and CPU upload,
US and French keyboards, dead keys, Compose, IBus and Fcitx input, live config
reloads, and movement between virtual displays at 100%, 150% and 200%.
Virtual displays do not replace testing on physical monitors.

## Upstream updates

Keep the frontend in `qt/` and limit shared changes to the embedded API,
renderer bridge, and build integration. Merge upstream release tags on a
dedicated branch and preserve ancestry, as in the
[Ghostty 1.4.0 port](https://github.com/angristan/qhostty/pull/5).
Review new actions and settings against GTK, then repeat the rendering,
input, and packaging checks before updating the release baseline.
