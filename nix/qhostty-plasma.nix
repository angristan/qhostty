{
  testers,
  qhostty,
  ncurses,
}:
testers.runNixOSTest {
  name = "qhostty-plasma";
  enableOCR = true;

  nodes.machine = {
    virtualisation = {
      memorySize = 4096;
      cores = 4;
    };
    services.xserver.enable = true;
    services.desktopManager.plasma6.enable = true;
    services.displayManager = {
      sddm.enable = true;
      defaultSession = "plasma";
      autoLogin = {
        enable = true;
        user = "alice";
      };
    };
    users.users.alice = {
      isNormalUser = true;
      uid = 1000;
    };
    environment.systemPackages = [qhostty ncurses];
  };

  testScript = ''
    machine.start()
    machine.wait_until_succeeds("pgrep -u alice -f /bin/.*plasmashell", timeout=60)
    machine.wait_for_file("/run/user/1000/wayland-0", timeout=30)
    machine.fail("command -v ghostty")
    machine.succeed("test ! -e /home/alice/.config/ghostty/config")
    # On a cold runner the splash screen can still intercept the Meta key.
    machine.wait_until_succeeds(
        "journalctl -b USER_UNIT=plasma-ksplash.service --grep='^Finished' -q",
        timeout=60,
    )
    machine.sleep(2)
    machine.screenshot("desktop")
    machine.send_key("meta_l")
    machine.wait_for_text("Favorites", timeout=30)
    machine.send_chars("qhostty")
    machine.wait_for_text("Terminal Emulator", timeout=30)
    machine.screenshot("launcher")
    machine.send_key("ret")
    machine.wait_until_succeeds("pgrep -u alice -f /bin/.*qhostty", timeout=30)
    machine.sleep(3)
    machine.screenshot("terminal")
    machine.send_chars("env > /tmp/terminal-env\n")
    machine.wait_for_file("/tmp/terminal-env", timeout=15)
    machine.succeed("grep -x TERM=xterm-ghostty /tmp/terminal-env")
    machine.succeed("grep -x GHOSTTY_RESOURCES_DIR=${qhostty}/share/qhostty/ghostty /tmp/terminal-env")
    machine.send_chars("declare -F > /tmp/functions\n")
    machine.wait_until_succeeds("grep __ghostty_precmd /tmp/functions", timeout=15)
    machine.send_chars("infocmp > /tmp/terminfo\n")
    machine.wait_until_succeeds("grep xterm-ghostty /tmp/terminfo", timeout=15)
    machine.screenshot("qhostty")
  '';
}
