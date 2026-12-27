// Berichte für die Jog-Displays des DDJ-1000 (HID, 64 Byte) und des DDJ-FLX10 (128 Byte). Nur Daten, keine Übertragung.
// Aufbau aus USB-Mitschnitten bestimmt und Byte für Byte dagegen geprüft, siehe docs/ddj-1000.md und docs/ddj-flx10.md.
#pragma once
#include "../library/library.h"

using Report = Bytes;                                   // 64 oder 128 Byte
using Reports = std::vector<Report>;

enum class Model { DDJ1000, FLX10 };

namespace jog {
Reports wave(int deck, const Bytes& pwv4, Model m = Model::DDJ1000);            // leer: leeres Display
Reports grid(int deck, const std::vector<Beat>& beats, Model m = Model::DDJ1000);
Reports cover(int deck, const Bytes& jpeg, Model m = Model::DDJ1000);
struct Hot { bool on = false; uint8_t color = 0; uint32_t ms = 0; };
Reports cues(int deck, uint32_t dur_ms, const Hot hot[8], Model m = Model::DDJ1000);
Reports marks(int deck, uint32_t dur_ms, Model m = Model::DDJ1000);             // Bericht 2D, Bedeutung offen, wie rekordbox
// Nur DDJ-FLX10
Reports big_cover(int deck, const Bytes& jpeg);         // 240 x 240
Reports overview(int deck, const Bytes& pwv6);          // ganzer Track, drei Farben
Reports detail(int deck, const Bytes& pwv7);            // laufende Waveform, 150 Säulen je Sekunde
Reports pads(int deck, const Hot hot[8]);               // Text zu den Pads
Reports hello(int deck);                                // einmal nach dem Verbinden: alles leeren

struct Live {
    bool loaded = false, touched = false, on_air = false, master = false, sync = false, paused_off_cue = false, loop_on = false, loop_set = false, fader_up = false, master_tempo = false;
    int range = 1;                                      // 1 = ±6, 2 = ±10, 3 = ±16, 4 = WIDE
    uint32_t pos_ms = 0, dur_ms = 0, cue_ms = 0, in_ms = 0, out_ms = 0;
    double bpm = 0, pct = 0, orig_bpm = 0;
    uint8_t key = 0x80, loop_len = 0;
    int shift = 0;                                      // Halbtöne; key ist schon die verschobene Tonart
};
Report live(int deck, const Live& s, Model m = Model::DDJ1000);
uint8_t key_code(const std::string& key);               // "9A" oder "Em"; 0x80 = keine
uint8_t key_shift(uint8_t code, int semitones);
std::string key_name(uint8_t code);                     // "9A"; leer = keine
int key_match(uint8_t code, uint8_t master);            // kleinste Verschiebung in Halbtönen, mit der die Tonarten zusammenpassen
}
