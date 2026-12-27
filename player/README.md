# DDJ-1000 player

A DJ player for the Pioneer DDJ-1000 that works without rekordbox running. It reads a USB stick exported from rekordbox, plays through the sound card of the DDJ-1000 and draws on the displays in the jog wheels. The decks and the library are shown on two small monitors, on one screen or in a window.

**This is a beta.** One person has used it on one DDJ-1000 and one Windows 11 computer. Please do not rely on it at a gig yet. No other controller has been used so far.

## Start

You need:

- Windows 10 or 11 (64-bit) and a DDJ-1000 with its audio driver (ASIO)
- Google Chrome, which shows the deck screens
- a USB stick with playlists exported from rekordbox
- a screen for the decks: two small extra monitors (1024 × 600 fits best), one extra monitor, or just your main screen

1. Unpack the whole ZIP.
2. Close rekordbox. Only one program can use the DDJ-1000 at a time.
3. Connect the DDJ-1000 and the stick, then double-click `Start.cmd`. It checks everything first and tells you what is missing.
4. On the first start, a window asks which screen shows what. Click a screen to change it: left decks, right decks, both sides or nothing. Your extra monitors show their choice, so you see at once if left and right are the wrong way round.
5. To quit, double-click `Stop.cmd`.

`player.exe` is not signed, so Windows may warn you on the first start. If you prefer, build it yourself (see below).

`Setup.cmd` asks about the screens again, also while the player is running. On the main screen the decks open in a normal window, F11 makes it full screen. You can also open `http://127.0.0.1:8790/?deck=both` in a browser, or `?deck=1` and `?deck=2`. Messages and audio dropouts are written to `data\player.log`.

### Closing the laptop, screens mounted upside down

- Are your screens mounted upside down? Turn them in the Windows display settings (Display orientation: Landscape (flipped)). Windows keeps the rotation separately for the open and the closed laptop. The player remembers it and turns the screens back when you close the laptop, and puts the deck windows back on their screens.
- Set Windows to do nothing when you close the lid, for mains and for battery. Otherwise the laptop goes to sleep and the music stops.
- Touch needs a USB cable from each screen to the computer, HDMI alone does not carry it.

### Hot cues and your stick

**The player does not change your stick** unless you switch that on. Hot cues you set or delete are kept on this computer in `data\hotcues.txt` and are back the next time you load the track. Delete that file to get back the ones from the stick.

You can also have them saved to the stick:

- Switch it on with `Start.cmd -SaveCuesToStick on`, off again with `Start.cmd -SaveCuesToStick off`. The choice is remembered, and `Start.cmd` tells you when it is on. If the player is running, run `Stop.cmd` first.
- Hot cues that are still waiting in `data\hotcues.txt` are then written too.
- It changes the two analysis files of a track (`ANLZ0000.DAT` and `.EXT`), the place where rekordbox puts hot cues when it exports. The untouched originals are copied to `data\stick-backup` first. To go back, copy them over the ones on the stick.
- If the stick cannot be written, or Windows has marked it as damaged, the hot cues keep waiting on this computer.
- **It has only been tested on copies of a stick**, never on a real one, on a CDJ or back in rekordbox. Make a full copy of your stick before you switch it on.

Your rekordbox collection never changes. Exporting a track again replaces its hot cues on the stick.

## What works

**Used on a real DDJ-1000**

- Browsing playlists and loading tracks from the controller
- Play, cue, tempo, scratching, nudging and backspins
- Trim, EQ and channel faders
- Setting and deleting hot cues, shown on the deck screens
- Beat Sync, tempo range and Master Tempo
- Slip Reverse
- Beat FX. How they sound and which steps they offer is estimated, not compared with rekordbox.
- Pictures on the jog displays
- Level meters after the fader. rekordbox shows them before the fader, you can switch this in the settings.
- Deck screens on two monitors, including layouts for two and four decks
- The setup window for the screens

**Built, but only checked by automatic tests or not confirmed on the controller yet**

- Loops, beat loops, beat jump, quantize, slip and reverse
- Hot cues that hold a loop, track search, crossfader and headphone cue
- Key Sync and Key Reset
- 4 Color FX. How they sound is estimated, not compared with rekordbox.
- The curve of the EQ knobs between the two ends
- The controls of the DDJ-1000 now come from a text file (`controllers\ddj-1000.txt`). With the same input, the player does the same as before, but this version has not been played on the controller yet.
- Files for other controllers. See [how to write one](docs/other-controllers.md). None has been tried with a real device.
- The blinking of the loop and slip lamps
- Saving hot cues to the stick (off by default, see above). On copies, the files of 177 tracks came out identical to those of rekordbox.
- Playing for several hours without a break

**Missing**

- AAC files (`.m4a`), memory cues, auto gain
- Pad FX, Key Shift on the pads, sampler, recording, microphone effects
- Hot cues in `exportLibrary.db`, the newer library that rekordbox also puts on the stick. Devices that only read that one will not show new hot cues, even with saving switched on.
- Analysing new tracks. They have to come from a rekordbox export.
- Sound without an ASIO driver (WASAPI)
- macOS and Linux

Supported files: MP3, WAV, AIFF and FLAC.

## Build it yourself

You need Visual Studio with "Desktop development with C++" and CMake. Run `build.ps1`, then `Start.cmd`. `package.ps1` creates the ZIP.

Tests that need no controller (their output is in German):

```
build\Release\pruefen.exe kern                 decks, timing, tempo and sound
build\Release\pruefen.exe stick D:             decodes every track on the stick and compares it with its waveform
build\Release\pruefen.exe hotcues D: WORKFOLDER   writes hot cues into copies of the analysis files
build\Release\pruefen.exe belegung WORKFOLDER     controller files and the MIDI monitor
node tests\oberflaeche.mjs D: WORKFOLDER       the whole player with an invisible Chrome
```

## More

- [How it is built](docs/architecture.md)
- [What the DDJ-1000 sends and expects over USB](docs/ddj-1000.md)
- [Writing a file for another controller](docs/other-controllers.md)

## License

GPL-3. Includes [miniaudio](https://miniaud.io) (public domain or MIT-0), [Signalsmith Stretch and Linear](https://github.com/Signalsmith-Audio) (MIT, for Master Tempo) and parts of the Steinberg ASIO SDK (used here under the GPL-3). ASIO is a trademark of Steinberg Media Technologies GmbH. This project is not connected to Pioneer DJ or AlphaTheta.
