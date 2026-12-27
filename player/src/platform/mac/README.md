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
| `Setup.command` | Asks again which screen shows what, then starts |
| `Stop.command` | Quits the player and closes the deck screens |
| `Demo.command` | Starts with two built-in test loops instead of a stick |
| `Midi-Monitor.command` | Shows what a controller sends and saves it in `midi-monitor.txt`. Sends nothing to the controller |
| `Self-Test.command` | Checks the program on this Mac and saves the result in `self-test.txt` |

## Controllers

| Controller | On Windows | On a Mac |
|---|---|---|
| DDJ-1000 | played | written, not tried yet |
| DDJ-FLX10 | in testing, see `docs/ddj-flx10.md` | written, not tried yet |

The player finds the connected one by itself.

## Screens

Every connected screen is found. With two or more, the first start asks in Terminal which one shows what, and every screen shows its number while you choose. The two smallest extra screens are suggested as left and right decks. A deck screen is filled completely (needs Google Chrome), the main screen gets a normal window.

The choice is kept in `data/screens.txt` by the identity of each screen, not by its position. After you close the laptop or plug a screen in again, a window that is in the wrong place is closed and opened again on its own screen. The sound keeps playing. If a chosen screen is missing at the start, you are asked again. `Start.command --swap` swaps left and right.

The screens must be set to "Extended display" in System Settings, Displays. Mirrored screens count as one, `Start.command` tells you. macOS also needs "Displays have separate Spaces" (System Settings, Desktop & Dock, Mission Control), which is on by default. Messages about the screens are in `data/screens.log`.

## Good to know

Messages are in `data/player.log`. The program contains code for Apple Silicon (macOS 11 or newer) and Intel (macOS 10.15 or newer).

## Differences from Windows

- The stick is only read. Saving hot cues to the stick is not available, they stay in `data/hotcues.txt`.
- The rotation of a screen is set in System Settings, Displays. The player does not change it. On Windows it is restored after closing the laptop.
- The diagnosis for new controllers (`Diagnose.cmd`) is only available on Windows, `Midi-Monitor.command` works on both.
- `audio` in a controller file is matched against the name of the audio device in macOS instead of the ASIO driver. `ASIO` at the end is ignored.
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
| `screens_mac.mm`, `screens.h` | Finds the screens, asks, opens the deck windows and keeps them in place (`player --screens`) |
| `test_page.h` | The page with the buttons |
