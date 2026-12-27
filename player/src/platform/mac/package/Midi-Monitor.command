#!/bin/bash
# Writes down what a controller sends, on the screen and in midi-monitor.txt. Sends nothing to the controller.
cd "$(dirname "$0")" || exit 1
F=midi-monitor.txt
info() { echo "# $(date '+%Y-%m-%d %H:%M')  macOS $(sw_vers -productVersion 2>/dev/null) ($(sw_vers -buildVersion 2>/dev/null)), $(sysctl -n hw.model 2>/dev/null), $(uname -m)"; }
printf '\n  Connect the controller by USB, switch it on and close rekordbox.\n  Then press one button at a time. Quit with Ctrl+C.\n\n'
while :; do
  trap ':' INT
  { info; ./player --midi-monitor "$@"; } 2>&1 | tee -i -a "$F"
  code=${PIPESTATUS[0]}
  trap - INT
  [ "$code" = 0 ] && break
  [ -t 0 ] || exit "$code"
  read -r -p '  Press Enter to look again, or close this window. ' _
done
printf '\n  Saved in: %s\n\n' "$PWD/$F"
