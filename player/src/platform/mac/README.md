# Upgrade Your Deck on a Mac: test version

**Mac: not yet.** This is a first build for testing. Nobody has played on a Mac with a controller yet. MIDI, jog wheels, jog displays and the sound of a controller are written but untested. Do not use it for a gig.

## Start

1. Unpack the archive.
2. macOS blocks programs that are not signed by a registered developer. Open Terminal, type `xattr -dr com.apple.quarantine ` (with a space at the end), drag the unpacked folder into the window and press Enter. Only do this with a file whose origin you know.
3. Double-click `Start.command`. It checks what is needed and says what is missing. If macOS asks whether Terminal may access a removable volume, allow it, otherwise the stick cannot be read.

Without a controller the player uses the normal sound output of the Mac and shows buttons below the decks (`http://127.0.0.1:8790/test`). There is no headphone cue in this mode, it needs four outputs.

| File | What it does |
|---|---|
| `Start.command` | Checks and starts. `--mac-audio` keeps the sound on the Mac even with a controller |
| `Stop.command` | Quits the player |
| `Demo.command` | Starts with two built-in test loops instead of a stick |
| `Midi-Monitor.command` | Shows what a controller sends and saves it in `midi-monitor.txt`. Sends nothing to the controller |
| `Self-Test.command` | Checks the program on this Mac and saves the result in `self-test.txt` |

Messages are in `data/player.log`. The program contains code for Apple Silicon (macOS 11 or newer) and Intel (macOS 10.15 or newer).

## Differences from Windows

- The stick is only read. Saving hot cues to the stick is not available, they stay in `data/hotcues.txt`.
- There is no window for choosing the screens. Open `/?deck=1`, `/?deck=2` or `/?deck=both` yourself.
- `audio` in a controller file is matched against the name of the audio device in macOS instead of the ASIO driver.
- Not found yet: sticks formatted by rekordbox as Mac OS Extended that hide their folder (`.PIONEER`). Use FAT32 or exFAT.

## Build

Needs the Xcode command line tools and CMake.

```
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=10.15
cmake --build build
build/pruefen kern && build/pruefen belegung /tmp && build/pruefen_mac
src/platform/mac/package.sh build/player build/pruefen dist
```

| File here | Task |
|---|---|
| `main_mac.cpp` | Entry point, counterpart of `src/app/main.cpp` |
| `ctl_mac.cpp`, `midi_parse.h` | MIDI (CoreMIDI) and HID (IOKit), same interface as `platform/win/ddj_win.h` |
| `audio_mac.cpp` | Sound, same interface as `platform/win/asio_out.h`. miniaudio for the normal output, CoreAudio directly for controllers |
| `test_page.h` | The page with the buttons |
