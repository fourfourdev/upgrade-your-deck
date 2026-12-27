# DDJ-FLX10: what goes over USB

Measured from our own USB recording of rekordbox with a DDJ-FLX10. Where something is only assumed, it says so. Much of it is the same as on the [DDJ-1000](ddj-1000.md).

## Switching on the displays (MIDI)

All SysEx messages start with `F0 00 40 05 00 00 04 01 00`. Unlike the DDJ-1000, the FLX10 sets no task that has to be answered.

1. Computer `50 00`, then every 200 ms as a sign of life
2. Computer note `9F 70 00`: the DDJ reports its own settings and starts sending the jog wheels over HID
3. Computer `00 0A` (54 bytes), `00 0B`, `00 0C` for the Beat FX display, same content as on the DDJ-1000
4. Computer `03 01`: the DDJ reports all knobs and faders

Note `9F 00`–`9F 03` with `7F`: a track is loaded on deck 1–4.

After that BEAT FX ON/OFF sends its state as note `94 46` (`7F` on, `00` off), as on the DDJ-1000. The public MIDI list only has `94 47`, which counts for the normal MIDI mode. rekordbox lights the lamps `94 46`, `4D`, `66` and `6B`.

## Displays (HID, endpoint 05, 128 bytes)

Byte 0 = deck × 16, byte 1 = type. Reports with several parts: number (u16) from byte 2, count (u16) from byte 4, then 122 bytes of content.

| Type | Content |
|---|---|
| `21` | Status, see below. 125 per second for a deck with a track |
| `2B` | Small cover, `aNNN.jpg` (80 × 80) from the stick, preceded by its length (u16) |
| `33` | Large cover, `aNNN_m.jpg` (240 × 240), preceded by its length (3 bytes) |
| `37` | Waveform of the whole track: `80`, then PWV6 from the `.2EX` file |
| `38` | Moving waveform: number of columns (u32), then PWV7 from the `.2EX` file, 3 bytes per column, 150 per second |
| `2F` | Beat grid, as on the DDJ-1000 |
| `30` | Hot cues, as on the DDJ-1000 |
| `2D` | Track length and fixed marks, as on the DDJ-1000 |
| `39` | Text for the pads in lines of 32 bytes (color, text): heading, then pad A. Assumed: B to H follow in the next lines |
| `2C` | Only seen empty, 35 parts. Assumed: the waveform of the DDJ-1000. The player sends it for tracks without a `.2EX` file |
| `2E`, `3B`, `3C`, `3E` | Only seen empty or with a single value, meaning unknown |

After loading: empty `30`, `30`, `2D`, `39`, `2B`, `33`, and about 0.4 s later `37`, `38`, `2F`. The exact layout is in `src/ddj/jogscreen.cpp`.

## Status `21`, differences to the DDJ-1000

| Byte | Content |
|---|---|
| 2 | Always `00` |
| 3 | Bit 1: channel fader is up, also while the deck is stopped |
| 4 | Upper half: tempo range (1 = ±6, 2 = ±10, 3 = ±16, 4 = WIDE). Bit 2: Master Tempo |
| 7 | `02` on decks 1 and 3, `01` on decks 2 and 4 |
| 8 | `80` |
| 9 | `B4` with a track, `10` without. Assumed: a loop is marked as on the DDJ-1000 |
| 43, 44 | `FF` |
| 49 | Second decimal of the BPM, × 16 |
| 55–59 | Marker: position, state and color. The cue point at first, a hot cue after a pad was pressed. The player always marks the cue point |

## Jog wheels (HID, endpoint 84, 1000 per second)

The reports look like those of the DDJ-1000. The device also sends the wheels over MIDI, as in the normal MIDI mode, and the player uses that. Bytes 5–8 (position) moved together with the wheels. The touch bits in byte 2 are assumed.
