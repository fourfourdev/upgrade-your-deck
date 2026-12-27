#!/bin/bash
# Packs the player for the Mac: package.sh PLAYER PRUEFEN OUTPUT-FOLDER [VERSION]. A ZIP that keeps the right to run the files.
set -e
here=$(cd "$(dirname "$0")" && pwd); src=$(cd "$here/../../.." && pwd)
[ $# -ge 3 ] || { echo "package.sh PLAYER PRUEFEN OUTPUT-FOLDER [VERSION]"; exit 2; }
mkdir -p "$3"; out=$(cd "$3" && pwd); name="upgrade-your-deck-mac-${4:-test}"; d="$out/$name"
rm -rf "$d" "$d.zip"
mkdir -p "$d/web" "$d/controllers" "$d/docs" "$d/licenses" "$d/tests"
cp "$1" "$d/player"; cp "$2" "$d/tests/pruefen"
cp "$here"/package/*.command "$d"; cp "$here/README.md" "$src/LICENSE" "$d"
cp "$src"/web/{index.html,kern.js,live.js,ui.css} "$d/web"
cp "$src"/controllers/{ddj-1000,ddj-flx10,_template}.txt "$d/controllers"
cp "$src"/docs/*.md "$d/docs"
cp "$src/third_party/miniaudio-LICENSE" "$d/licenses/miniaudio.txt"
for f in stretch linear; do cp "$src/third_party/signalsmith/LICENSE-$f.txt" "$d/licenses/signalsmith-$f.txt"; done
python3 "$here/tests/make_stick.py" "$d/demo" 24 2
chmod 755 "$d/player" "$d/tests/pruefen" "$d"/*.command
if command -v codesign >/dev/null; then codesign --force --sign - "$d/player"; codesign --force --sign - "$d/tests/pruefen"; fi
if command -v ditto >/dev/null; then ditto -c -k --keepParent "$d" "$d.zip"; else (cd "$out" && zip -qry "$name.zip" "$name"); fi
echo "$d.zip"
