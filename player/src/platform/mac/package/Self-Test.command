#!/bin/bash
# Checks the program on this Mac without a controller and without a stick. Takes about a minute. The result is in self-test.txt.
cd "$(dirname "$0")" || exit 1
export UYD_CONTROLLERS="$PWD/controllers"
P=8799; U="http://127.0.0.1:$P"; T=$(mktemp -d); bad=0
run() {
  echo "# $(date '+%Y-%m-%d %H:%M')  macOS $(sw_vers -productVersion 2>/dev/null) ($(sw_vers -buildVersion 2>/dev/null)), $(sysctl -n hw.model 2>/dev/null), $(uname -m)"
  res() { if [ "$1" = 0 ]; then echo "  ok      $2"; else echo "  FAILED  $2"; bad=$((bad + 1)); fi; }
  for part in deck tempo klang; do ./tests/pruefen $part; res $? "decks and sound ($part)"; done
  ./tests/pruefen zeit || echo '  NOTE    calculating took long at times, was the Mac busy?'
  ./tests/pruefen belegung "$T"; res $? 'controller files'
  ./player --check-controllers; res $? 'player reads the controller files'
  ./player --screens list; res $? 'the screens of this Mac'
  for how in --no-ddj --computer-audio; do
    echo "Player with $how"
    ./player $how --port $P --stick "$PWD/demo" --data "$T/data" 2>&1 &
    pid=$!
    for _ in $(seq 1 20); do s=$(curl -s -m 1 $U/status) && [ -n "$s" ] && break; sleep 0.5; done
    sleep 1; s=$(curl -s -m 1 $U/status); echo "  $s"
    case "$s" in *'"tracks":2'*) res 0 'the test stick is read';; *) res 1 'the test stick is read';; esac
    curl -s $U/'?deck=both' | grep -q kern.js; res $? 'the page with the decks'
    curl -s $U/test | grep -q 'LOAD'; res $? 'the page with the buttons'
    lib() { curl -s -X POST -d "{\"kind\":\"$1\",\"val\":$2}" $U/lib >/dev/null; sleep 0.6; }
    midi() { curl -s -X POST -d "{\"midi\":\"$1\"}" $U/sim >/dev/null; sleep "${2:-0.3}"; }
    lib turn 1; lib load 1; midi 96467f; lib turn 1; lib turn 1; midi 96477f 1
    midi b0137fb0337fb1137fb1337f; midi 900b7f; midi 910b7f 1
    curl -s $U/status >/dev/null; sleep 1; s=$(curl -s -m 1 $U/status); echo "  $s"
    case "$how$s" in
      *'"audio":"none"'*) case "$how" in --no-ddj) ;; *) echo '  NOTE    this Mac has no audio output'; how=none;; esac;;
    esac
    if [ "$how" != none ]; then
      case "$s" in *'"playing":2'*) res 0 'both decks play';; *) res 1 'both decks play';; esac
      case "$s" in *'"master":0.000'*) res 1 'the decks can be heard on the master';; *) res 0 'the decks can be heard on the master';; esac
    fi
    curl -s -X POST -d '{}' $U/quit >/dev/null
    for _ in $(seq 1 20); do kill -0 $pid 2>/dev/null || break; sleep 0.3; done
    if kill -0 $pid 2>/dev/null; then kill $pid; res 1 'quits'; else wait $pid; res $? 'quits'; fi
  done
  if [ "$bad" = 0 ]; then echo 'ALL PASSED'; else echo "$bad CHECKS FAILED"; fi
  return "$bad"
}
set -o pipefail
run | tee self-test.txt
code=$?
rm -rf "$T"
if [ -t 0 ]; then printf '\n  Saved in: %s\n' "$PWD/self-test.txt"; read -r -p '  Press Enter to close ' _; fi
exit $code
