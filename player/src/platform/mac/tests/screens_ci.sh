#!/bin/bash
# Tests the screens on a build machine: PACKAGE-FOLDER VIRTUAL-SCREENS-PROGRAM PICTURE-FOLDER. Two extra screens, the deck windows on them, one screen gone and back.
cd "$1" || exit 1
V=$2; pic=$3; bad=0; mkdir -p "$pic"
say() { echo "::notice title=Screens::$1"; }
res() { if [ "$1" = 0 ]; then say "ok: $2"; else bad=1; echo "::warning title=Screens::FAILED: $2"; fi; }
opened() { grep -c "^Opening $1 " data/screens.log; }
shot() { screencapture -x "$pic/$1-1.png" "$pic/$1-2.png" "$pic/$1-3.png" 2>/dev/null || true; }
say "alone: $(./player --screens list | tr '\n' ';')"
KEEP_MIRROR=1 "$V" 2 >"$pic/virtual.txt" 2>&1 & vp=$!
sleep 4
say "as macOS sets them up: $(./player --screens notes | tr '\n' ';')"
kill $vp; wait $vp 2>/dev/null; sleep 2
"$V" 2 >"$pic/virtual.txt" 2>&1 & vp=$!
sleep 5
n=$(./player --screens list | grep -c .); say "with virtual screens: $(./player --screens list | tr '\n' ';')"
if [ "$n" -lt 3 ]; then say "this machine makes no virtual screens: $(tr '\n' ' ' <"$pic/virtual.txt")"; 
  # dann wenigstens Vollbild auf dem einen Bildschirm
  kill $vp; sleep 2; mkdir -p data
  id=$(./player --screens list | head -1 | cut -d' ' -f1); echo "1 full $id" >data/screens.txt
  say "check: $(./player --screens check --data "$PWD/data")"
  ./Start.command --demo </dev/null; sleep 22; shot one
  [ "$(opened 1)" = 1 ]; res $? 'the deck is opened once'
  grep -q '^1 fills its screen' data/screens.log; res $? 'the deck fills its screen'
  curl -s -m 2 http://127.0.0.1:8790/status | grep -q '"blocks"'; res $? 'the player runs'
  ./Start.command --demo </dev/null; sleep 12
  [ "$(pgrep -f -- '--screens keep' | wc -l)" -eq 1 ]; res $? 'a second start replaces the first'
  say "log: $(tr '\n' ';' <data/screens.log)"
  ./Stop.command </dev/null; sleep 2
  ! pgrep -f -- "--user-data-dir=$PWD/data/chrome" >/dev/null; res $? 'Stop closes the window'
  ! pgrep -f -- '--screens keep' >/dev/null; res $? 'Stop ends the watcher'
  exit $bad
fi
printf '\n' | ./player --screens ask --data "$PWD/data" >/dev/null 2>&1 || { mkdir -p data; printf '\n' | ./player --screens ask --data "$PWD/data"; }
grep -q '^1 full' data/screens.txt && grep -q '^2 full' data/screens.txt; res $? "suggests left and right deck: $(grep -v '^#' data/screens.txt | tr '\n' ';')"
say "check: $(./player --screens check --data "$PWD/data")"
./Start.command --demo </dev/null; sleep 20
[ "$(opened 1)" = 1 ] && [ "$(opened 2)" = 1 ]; res $? "one window per deck screen, none opened twice"
! grep -q 'instead of' data/screens.log; res $? 'the windows are where they belong'
shot three
kill $vp; wait $vp 2>/dev/null; sleep 9
grep -q 'is gone' data/screens.log; res $? 'notices that the screens are gone'
"$V" 2 >"$pic/virtual.txt" 2>&1 & vp=$!
sleep 25
[ "$(opened 1)" -ge 2 ] && [ "$(opened 2)" -ge 2 ]; res $? 'opens the decks again when the screens are back'
shot back
curl -s -m 2 http://127.0.0.1:8790/status | grep -q '"blocks"'; res $? 'the player kept running'
say "log: $(tr '\n' ';' <data/screens.log)"
./Stop.command </dev/null; sleep 2
! pgrep -f -- "--user-data-dir=$PWD/data/chrome" >/dev/null; res $? 'Stop closes the windows'
kill $vp
exit $bad
