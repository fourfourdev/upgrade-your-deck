# Files for another controller

**Only the DDJ-1000 has been used so far.** What each button, knob and lamp does is written in a text file, `controllers/ddj-1000.txt`. You can write such a file for another controller without changing the program. Nobody has tried this with a real device yet, so expect to find problems.

What another controller needs:

- buttons, knobs and jog wheels that send MIDI notes (`9x`) and control changes (`Bx`)
- play, cue, tempo, a fader and a way to load. Everything else is optional: what is not in the file is left out, and at the start the player notes in `data\player.log` what the controller does not have
- an ASIO driver with at least four outputs that runs at 44.1 kHz. **Sound without ASIO (WASAPI) is missing.** Without such a driver there is no sound and the player cannot be used.

## How to do it

1. Close every other DJ program. Open a terminal in the player folder and run `.\player.exe --midi-monitor`. It shows the names of your MIDI devices and audio drivers, and then every message in the way the file needs it. It sends nothing to the controller. Quit with Ctrl+C.
2. Copy `controllers/_template.txt` to a new name without the `_`. Fill in the names, then one line per button or knob.
3. Run `.\player.exe --check-controllers`. It lists mistakes with line number and reason.
4. Start with `Start.cmd`. The player takes the file whose `midi` name matches the connected controller. Files that contain mistakes are left out, and the reason is in `data\player.log`.

With several controllers connected, `.\player.exe --midi-monitor NAME` listens only to devices with that text in their name.

This is what the monitor prints for a button, a knob with two messages and a jog wheel:

```
90 0B       # pressed, value 7F
            # 90 0B released
B0 00+20    # knob, two messages, upper half: 40 41 42 43
B0 22       # knob, values: 41 41 42 41
```

## Recording a whole controller

`Diagnose.cmd` goes through a list of buttons and knobs, one at a time, and records everything the controller sends. Close every other DJ program and the player first. With several controllers connected, add a part of the name: `Diagnose.cmd FLX10`.

It goes on by itself after a button or a knob, and with Enter after everything else. Each step is saved at once, so you can stop at any time. It only listens. Only if you type `i`, it sends the standard MIDI question for the name of the device.

The result is a new folder in `data\diagnose`:

| File | Content |
|---|---|
| `result.txt` | What arrived in each step, including system messages and HID |
| `controller-draft.txt` | A first controller file made from it. Check it before you use it |
| `device.txt` | USB number, MIDI names, audio outputs and sample rates |
| `raw.txt` | Every message with its time |

The list is `diagnose\steps.txt`. It was written for the DDJ-FLX10, for other controllers skip with Enter what does not exist.

## DDJ-FLX10

`controllers/ddj-flx10.txt` is a draft that is being tested on a device. The messages come from the public MIDI list of the manufacturer, the jog displays from our own USB recording, see [ddj-flx10.md](ddj-flx10.md). What is still guessed is marked in the file.

## The file

```
[device]
name      = DDJ-1000
midi      = DDJ-1000            # part of the MIDI name in Windows
audio     = DDJ-1000            # part of the name of the ASIO driver

[controls]
# message  number  action     deck  value
90-93      0B      play       1-4
B0-B3      00+20   tempo      1-4
97         00-07   hot-cue    1     1-8

[lamps]
# message  number  lamp       deck  value
90-93      0B      play       1-4
```

Messages, numbers and lamp values are hexadecimal, as the monitor shows them. Everything else is decimal. Text after `#` is a comment.

One line can describe several buttons, with ranges (`90-93`) and lists (`97,99,9B,9D`). The deck counts along with the messages, or with the numbers if there is only one message. The value counts along with the numbers. So the first line above says: `90 0B` is PLAY on deck 1, `91 0B` on deck 2, and so on.

### [device]

| Line | Meaning |
|---|---|
| `name`, `midi`, `audio` | Required. `midi` and `audio` only need a part of the name |
| `outputs` | Outputs for master left, right, headphones left, right. `1 2 3 4` if left out |
| `jog-steps` | Steps per turn, needed for jog wheels. Turn the wheel once and add up the steps |
| `level-scale` | Needed for the lamp `level`: from which level in dB which value is sent, for example `-20:10 -10:30 0:50 6:7F` |
| `unlock`, `jog-wheels`, `jog-displays`, `fx-display`, `hot-cue-colors` | Name of a part that is written in code for one controller. `ddj-1000`, or `ddj-flx10` for all but `hot-cue-colors`. **Leave these lines out for other controllers** |
| `jog-info` | `ddj-flx10`: numbers and markers on the jog displays, with the MIDI messages from the public list. Only for the DDJ-FLX10, instead of `jog-displays` |
| `usb` | USB number, only needed for `jog-wheels` and `jog-displays` |

The deck screens on your monitors do not depend on any of this. They work without displays on the controller.

### [controls]

A controller can have two or four decks. If one side of the controller is used for two decks, there are two cases:

- It sends other messages after switching: give each message its deck, and use `show-deck` for the button that switches.
- It always sends the same messages: write `left` or `right` instead of a deck number, and use `switch-deck left` for the button. The messages then go to the deck that is selected.

If SHIFT is a button like any other and does not change the messages, give it the action `shift` and put `shift` in front of the lines that only count while it is held:

```
90         3F      shift
90         0B      play       1
shift 90   0B      to-start   1
```

A button without such a line does the same with and without SHIFT.

**Knobs and faders** (`Bx`)

| Action | Followed by |
|---|---|
| `tempo`, `trim`, `high`, `mid`, `low`, `fader`, `color` | deck |
| `crossfader`, `master-level`, `headphones-mix`, `headphones-level`, `fx-level` | – |

`00+20` means that the knob sends two messages and the second one, the fine part, has a number 20 higher (14 bits). Without `+`, one message is enough (7 bits). Add `reversed` at the end of the line if a knob works the wrong way round. For `tempo`, the highest value is fastest.

A knob without an end sends steps instead of a position. Add how one step backwards looks, `back-7F`, `back-3F` or `back-41` (see below). 128 steps go from one end to the other.

**Knobs without an end** (`Bx`)

| Action | Followed by |
|---|---|
| `jog-turn` | deck |
| `browse-turn`, `zoom` | – |

They send steps, and how a step looks differs between manufacturers. Turn slowly in both directions, look at the monitor and add the matching word at the end of the line. `reversed` works here too.

| One step forwards | One step backwards | Add |
|---|---|---|
| `01` | `7F` | nothing, or `back-7F` |
| `41` | `3F` | `back-3F` |
| `01` | `41` | `back-41` |

**Buttons** (`9x`; `Bx` works too, 0 means released)

| Action | Followed by |
|---|---|
| `play`, `cue`, `to-start`, `sync`, `master`, `headphones` | deck |
| `loop-in`, `loop-out`, `loop-half`, `loop-double`, `reloop` | deck |
| `loop-in-half`, `loop-out-double` | deck. For one button with both functions: half or double while a loop is running |
| `cue-call` | deck, `-1` or `1`. The memory cue before or after this position |
| `quantize`, `slip`, `vinyl`, `slip-reverse`, `reverse` | deck |
| `master-tempo`, `tempo-range`, `tempo-reset`, `key-sync`, `key-reset` | deck |
| `jog-touch` | deck. Sent while the jog wheel is touched |
| `show-deck` | deck. Selects this deck, for example 3 instead of 1 |
| `switch-deck` | `left` or `right`. Changes between 1 and 3, or 2 and 4 |
| `shift` | – |
| `load` | deck |
| `track-search`, `fast-search` | deck, `-1` or `1` |
| `loop-toggle`, `beat-loop` | deck, beats: `1/32` to `512`. `loop-toggle` also ends a running loop |
| `beat-jump` | deck, beats, with `-` for backwards |
| `hot-cue`, `hot-cue-delete` | deck, pad `1` to `8` |
| `crossfader-side` | deck, `a`, `thru` or `b` |
| `browse-press`, `browse-back`, `browse-view`, `view` | – |

**Beat FX and Color FX** (`9x`)

The player calculates the effects itself, the file only says which buttons operate them. They can be on an effects section, on pads or on any other button, also with SHIFT.

| Action | Followed by |
|---|---|
| `fx-toggle` | –. Switches the effect on and off |
| `fx-on` | –. On as long as the button is reported as pressed |
| `fx-next` | `-1` or `1`. Previous or next effect |
| `fx-select` | `1` to `14`, from Low Cut Echo to Mobius Tri |
| `fx-beat` | `-1` or `1`. Shorter or longer |
| `fx-level-step` | `-1` or `1`. Weaker or stronger, if there is no knob for `fx-level` |
| `fx-target` | `1` to `4`, `master` or `none`. Without it, the effect is on the master |
| `fx-tap`, `fx-auto` | – |
| `color-fx-select` | `dub-echo`, `pitch`, `noise`, `filter`, `space` or `crush`. The same button again switches it off. Without it, `color` is the filter |
| `color-fx` | the same, but only on as long as the button is reported as pressed |

### [lamps]

| Lamp | Followed by | Lit |
|---|---|---|
| `play`, `cue` | deck | blinks when a track is ready |
| `loaded`, `deck-shown`, `headphones`, `quantize`, `slip`, `vinyl`, `reverse`, `sync`, `master`, `master-tempo`, `key-sync` | deck | while it is on |
| `loop`, `slip-running` | deck | while it is running |
| `loop-in`, `loop-out` | deck | blinks in a loop |
| `beat-loop` | deck, beats | while a loop of this length is running |
| `beat-loop-pad` | deck, beats | always, blinks while a loop of this length is running |
| `hot-cue` | deck, pad | while the hot cue is set |
| `level` | deck | level meter as one value, taken from `level-scale` |
| `level-above` | deck, dB | from this level on, for meters where each light is a lamp of its own |
| `fx-on`, `fx-auto`, `fx-tap` | – | while it is on |
| `always` | – | always |

A lamp is sent as `7F` when lit and as `00` when dark. For controllers that use other values or colors, add `on=05`, `off=01` or both at the end of the line. With a list, each lamp of the line gets its own: `on=05,11,2A`.

## What stays in the code

| What | File |
|---|---|
| Unlocking after connecting | `src/ddj/handshake.cpp` |
| Jog wheels over HID | `src/app/control.cpp`, `hid()` |
| Jog displays | `src/ddj/jogscreen.cpp`, `src/app/jogout.cpp` |
| Beat FX display | `src/ddj/fxscreen.cpp` |

These parts only fit the DDJ-1000 and the DDJ-FLX10 and are off unless the file names them. A controller that has to be unlocked, sends its jog wheels over HID or has displays needs a part of its own in the code, which gets its own name. Without it, the rest still works if the controller does not have to be unlocked.

## What has been checked

The file for the DDJ-1000 was compared with the version that had everything in the code: every possible MIDI message, 3 million random messages and jog wheel reports, and our own USB recordings. Actions, sound, jog displays and lamps were the same. Only the order in which the lamps are set right after connecting is different. Everything that the DDJ-1000 does not use has only been checked with made-up messages, not with a device: jog wheels over MIDI, knobs without an end, SHIFT as a button, switching decks, effects on pads, own lamp values and the monitor.

## Still open

- **Sound without ASIO** (WASAPI), and controllers that need another sample rate or have fewer than four outputs
- Pitch bend messages (`Ex`), which some controllers use for jog wheels or tempo faders
- Jog wheels that send their position instead of steps, and jog wheels over HID other than those of the DDJ-1000 and DDJ-FLX10
- Lamps in the color of the track's hot cue on other controllers. For now each pad can have one fixed color.
- Level meters for the master
- Knobs whose fine part arrives first, and the speed of knobs without an end. As a tempo control they are coarse.
- The player does not know the position of a knob or fader until you move it. After switching decks or releasing SHIFT, it jumps to the new position with the next movement.
- Buttons for moving through the library. For now this needs a knob.
