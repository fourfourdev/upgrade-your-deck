#!/bin/bash
# Quits the player and closes its windows.
cd "$(dirname "$0")" || exit 1
URL="http://127.0.0.1:${PORT:-8790}"
s=$(curl -s -m 1 "$URL/status")
if [ -n "$s" ]; then
  case "$s" in *'"playing":0'*) ;; *) if [ -t 0 ]; then read -r -p '  A track is still playing. Quit anyway? (y/n) ' a; [ "$a" = y ] || exit 0; fi;; esac
  curl -s -m 2 -X POST -d '{}' "$URL/quit" >/dev/null
  for _ in $(seq 1 20); do s=$(curl -s -m 1 "$URL/status") || true; [ -z "$s" ] && break; sleep 0.3; done
fi
p=$(cat data/screens.pid 2>/dev/null)
case "$([ -n "$p" ] && ps -o command= -p "$p" 2>/dev/null)" in *'--screens keep'*) kill "$p"; sleep 1;; esac
rm -f data/screens.pid
pkill -f -- "--user-data-dir=$PWD/data/chrome" 2>/dev/null
if [ -n "$s" ]; then printf '\n  The player did not stop. Please end "player" in the Activity Monitor.\n\n'; exit 1; fi
printf '\n  Player stopped.\n\n'
