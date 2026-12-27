#!/bin/bash
# Checks what is needed, starts the player and opens the decks. With extra screens it asks once which one shows what.
#   --check       only check, start nothing
#   --setup       ask again which screen shows what (same as Setup.command)
#   --swap        swap the left and right decks (remembered)
#   --demo        use the two built-in test loops instead of a USB stick
#   --no-window   only the player, no screens
#   --mac-audio   sound through the Mac even if a controller is connected
cd "$(dirname "$0")" || exit 1
PORT=${PORT:-8790}; URL="http://127.0.0.1:$PORT"; stop=0; check=; demo=; window=1; setup=; swap=; args=()
for a in "$@"; do case "$a" in --check) check=1;; --demo) demo=1;; --setup) setup=1;; --swap) swap=1;; --no-window) window=;; --mac-audio) args+=(--computer-audio);; *) echo "Unknown option: $a"; exit 2;; esac; done
ok()   { printf '  \033[32m[ OK ]\033[0m %s\n' "$1"; }
note() { printf '  \033[33m[NOTE]\033[0m %s\n' "$1"; [ -n "$2" ] && printf '         %s\n' "$2"; }
bad()  { stop=$((stop + 1)); printf '  \033[31m[STOP]\033[0m %s\n' "$1"; [ -n "$2" ] && printf '         %s\n' "$2"; }
leave() { if [ -z "$check" ] && [ -t 0 ]; then echo; read -r -p '  Press Enter to close ' _; fi; exit "$1"; }
status() { curl -s -m 1 "$URL/status" 2>/dev/null; }
value() { sed -n "s/.*\"$1\":\"\{0,1\}\([^,\"}]*\).*/\1/p"; }

printf '\n  Upgrade Your Deck for Mac (test version)\n\n'
if [ ! -f player ]; then bad 'The program "player" is missing.' 'Unpack the whole archive first and start from that folder.'
elif ! [ -x player ]; then bad 'The program "player" may not be run.' "In Terminal: chmod +x \"$PWD/player\""
elif ! ./player --help >/dev/null 2>&1; then bad 'macOS does not let the program "player" start.' "In Terminal: xattr -dr com.apple.quarantine \"$PWD\"   (needs macOS 10.15 on Intel, 11 on Apple Silicon)"
else ok "player ($(uname -m), macOS $(sw_vers -productVersion 2>/dev/null))"; fi

s=$(status); running=
if [ -n "$s" ]; then running=1; ok 'The player is already running'
elif pgrep -x rekordbox >/dev/null 2>&1; then bad 'rekordbox is open.' 'Close it first. Two programs would react to the same controller.'
else ok 'rekordbox is closed'; fi

if [ -x player ] && [ "$stop" = 0 ]; then
  if ./player --check-controllers >/dev/null 2>&1; then ok 'Controller files'; else note 'There is a mistake in a controller file:' "$(./player --check-controllers 2>&1 | grep ', line ' | head -3)"; fi
fi
usb=$(ioreg -p IOUSB -w0 2>/dev/null); found=
for f in controllers/*.txt; do
  case "$f" in */_*) continue;; esac
  m=$(sed -n 's/^midi[[:space:]]*=[[:space:]]*\([^#]*\).*/\1/p' "$f" | sed 's/[[:space:]]*$//' | head -1)
  if [ -n "$m" ] && printf '%s' "$usb" | grep -qF -- "$m"; then found="$m"; fi
done
if [ -n "$found" ]; then ok "$found is connected"; else note 'No known controller is connected.' 'That is fine for a first test: the player starts with buttons on the screen.'; fi

chrome=
for c in '/Applications/Google Chrome.app' "$HOME/Applications/Google Chrome.app"; do [ -d "$c" ] && chrome="$c"; done
if [ -n "$window" ]; then if [ -n "$chrome" ]; then ok 'Google Chrome'; else note 'Google Chrome is missing. Your normal browser is used instead.' 'The decks were made for Chrome: https://www.google.com/chrome/'; fi; fi

ask=; screens=
if [ -n "$window" ] && [ -n "$chrome" ] && [ "$stop" = 0 ]; then
  screens=$(./player --screens check --data "$PWD/data"); code=$?
  if [ "$code" = 0 ]; then ok "Screens: $screens"
  elif [ "$code" = 5 ]; then ok 'One screen, the decks get a window'
  else ask=1; [ -n "$check" ] && note "$screens." 'The first start asks which one shows what.'; fi
  [ "$code" = 5 ] || ./player --screens spaces || note 'With this macOS setting only one screen can be full screen.' 'System Settings > Desktop & Dock > Mission Control > switch on "Displays have separate Spaces", then log out and in.'
fi

if [ -n "$demo" ]; then args+=(--stick "$PWD/demo"); ok 'Test loops instead of a USB stick'
else
  stick=; blocked=
  for v in /Volumes/*; do
    [ -L "$v" ] && continue
    if [ -r "$v/PIONEER/rekordbox/export.pdb" ]; then stick="$v"
    elif ls "$v" 2>&1 >/dev/null | grep -qi 'not permitted'; then blocked="$v"; fi
  done
  if [ -n "$stick" ]; then ok "USB stick with a rekordbox export ($stick)"
  elif [ -n "$blocked" ]; then note "macOS blocks access to $blocked." 'System Settings > Privacy & Security > Files & Folders > Terminal > switch on Removable Volumes. Then start again.'
  else note 'No USB stick with a rekordbox export found.' 'You can plug it in later, the player keeps looking. Without a stick: Demo.command'; fi
fi
if [ "$stop" != 0 ]; then printf '\n  Not started. Please fix what is marked STOP and start again.\n'; leave 1; fi
if [ -n "$check" ]; then printf '\n  Ready to start.\n'; exit 0; fi

mkdir -p data
if [ -n "$window" ] && [ -n "$chrome" ]; then
  [ -n "$swap" ] && [ -z "$ask" ] && { ./player --screens swap --data "$PWD/data" || true; }
  if [ -n "$setup$ask" ]; then
    ./player --screens ask --data "$PWD/data"; code=$?
    [ "$code" = 4 ] && exit 0
    [ "$code" = 0 ] || leave 1
  fi
fi
if [ -z "$running" ]; then
  nohup ./player --port "$PORT" "${args[@]+"${args[@]}"}" >/dev/null 2>data/errors.log </dev/null &
  pid=$!
  command -v caffeinate >/dev/null && nohup caffeinate -dims -w "$pid" >/dev/null 2>&1 &
  for _ in $(seq 1 30); do s=$(status); [ "$(printf '%s' "$s" | value blocks)" -gt 0 ] 2>/dev/null && break; kill -0 "$pid" 2>/dev/null || break; sleep 0.5; done
fi
if [ -z "$s" ]; then printf '\n  The player did not start. Last messages:\n\n'; tail -5 data/player.log data/errors.log 2>/dev/null; leave 1; fi
if [ -n "$window" ]; then
  page="$URL/test"; test=--test; [ "$(printf '%s' "$s" | value ddj)" = true ] && { page="$URL/?deck=both"; test=; }
  if [ -n "$chrome" ]; then
    # Opens the windows, keeps them on their screens and ends with the player. The old one goes first and takes its windows along
    old=$(cat data/screens.pid 2>/dev/null)
    case "$([ -n "$old" ] && ps -o command= -p "$old" 2>/dev/null)" in *'--screens keep'*) kill "$old"; for _ in $(seq 1 30); do kill -0 "$old" 2>/dev/null || break; sleep 0.2; done;; esac
    nohup ./player --screens keep --data "$PWD/data" --port "$PORT" --chrome "$chrome/Contents/MacOS/Google Chrome" $test >data/screens.log 2>&1 </dev/null &
    echo $! >data/screens.pid
  else open "$page"; fi
fi
if [ "$(printf '%s' "$s" | value blocks)" -gt 0 ] 2>/dev/null; then printf '\n  The player is running. Sound: %s\n' "$(printf '%s' "$s" | value audio)"
else printf '\n  The player is running, but there is no sound yet. Last messages:\n\n'; tail -4 data/player.log; fi
printf '  Buttons on the screen: %s/test   Screens: Setup.command   Quit: Stop.command\n\n' "$URL"
