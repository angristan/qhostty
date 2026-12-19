<h1 align="center">
  <img src="qt/resources/icons/128.png" width="96" height="96" alt=""><br>
  Qhostty
</h1>

[Ghostty](https://ghostty.org/) with a native Qt 6 interface for KDE Plasma.
Qhostty uses Ghostty’s terminal core, renderer and configuration. Tabs, menus
and dialogs follow your Qt theme, with no GTK or libadwaita dependency.

Qhostty is an independent, experimental project for Linux. Plasma on Wayland
is the primary target.

## Try it with Nix

```sh
nix run github:angristan/qhostty#qhostty
```

Keep `#qhostty` in the command. The default package is GTK Ghostty.
You can install both side by side. They share your Ghostty configuration,
but Qhostty ships its own themes, shell integration and terminfo.

[Install on NixOS](#nixos) · [Build from source](docs/development.md#build) · [Platform limits](docs/development.md#platform-limits) · [Roadmap](PLAN.md)

## Qt vs GTK on Plasma

Same script, same output, same Breeze Dark desktop. Compare the tabs and right-click menus.

### Qhostty · Qt 6

![Qhostty with three compact Qt tabs and a right-click menu beside the color palette](docs/screenshots/qhostty-qt.png)

### Ghostty · GTK

![Ghostty with three equal-width GTK tabs and a right-click menu beside the same palette](docs/screenshots/ghostty-gtk.png)

## Desktop integration

- Launch **Qhostty** from Kickoff or KRunner, or right-click a folder in Dolphin and choose **Open Qhostty Here**.
- Set Qhostty as your terminal in **System Settings → Default Applications** to use Dolphin’s built-in terminal action.
- Toggle the quick terminal with a Ghostty `global:` key binding. Plasma may ask you to approve the shortcut.

## NixOS

Add the input to your flake:

```nix
inputs.qhostty.url = "github:angristan/qhostty";
```

In a NixOS module with access to `inputs`, add:

```nix
environment.systemPackages = [
  inputs.qhostty.packages.${pkgs.stdenv.hostPlatform.system}.qhostty
];
```

[Development guide](docs/development.md) · [MIT license](LICENSE)
