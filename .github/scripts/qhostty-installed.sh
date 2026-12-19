#!/usr/bin/env bash
# Run under Xvfb against the staged installation, not the build tree.
set -euo pipefail
prefix=$1
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export HOME=$tmp XDG_CONFIG_HOME=$tmp/config XDG_RUNTIME_DIR=$tmp/run
unset GHOSTTY_RESOURCES_DIR TERMINFO TERMINFO_DIRS
mkdir -m 700 "$XDG_RUNTIME_DIR" "$tmp/with spaces"
cd "$tmp"

"$prefix/bin/qhostty" +version
timeout 30 "$prefix/bin/qhostty" --working-directory="$tmp/with spaces" \
  --command='env > terminal-env; infocmp > capabilities'
cd "with spaces"
grep -Fx "TERM=xterm-ghostty" terminal-env
grep -Fx "GHOSTTY_RESOURCES_DIR=$prefix/share/ghostty" terminal-env
grep -Fx "TERMINFO=$prefix/share/terminfo" terminal-env
grep -q xterm-ghostty capabilities
test -s "$prefix/share/ghostty/shell-integration/bash/ghostty.bash"
test -n "$(find "$prefix/share/ghostty/themes" -type f -print -quit)"
