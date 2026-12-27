// Controller unter Windows: MIDI über winmm, beim DDJ-1000 dazu Jog-Displays und Teller über HID.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "../../util.h"

struct DdjHooks {
    std::function<void(uint8_t, uint8_t, uint8_t)> midi;
    std::function<void(const uint8_t*, int)> sysex;
    std::function<void(const uint8_t*, int, double)> hid;       // 64 Byte, Zeit in s
};
struct DdjPort { std::string name, midi; int vid = 0, pid = 0; };       // midi = Teil des MIDI-Namens, vid 0 = ohne HID
bool ddj_present(const std::string& midi);      // fragt nur Windows, öffnet nichts
bool ddj_open(const DdjPort& p, DdjHooks h, std::string& err);
int midi_listen(const std::string& part, std::function<void(uint8_t, uint8_t, uint8_t)> midi, std::function<void(int)> sysex);      // nur mithören, sendet nichts; liefert, wie viele Eingänge offen sind
void midi_listen_end();
void ddj_midi(uint8_t st, uint8_t d1, uint8_t d2);
void ddj_sysex(const uint8_t* m, int n);
bool ddj_report(const Bytes& r);                // blockiert, bis der Bericht unterwegs ist
void ddj_close();
void boost_thread(const char* task);            // „Pro Audio“ für zeitkritische Fäden
