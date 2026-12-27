// Zahlen und Marken auf den Jog-Displays des DDJ-FLX10 über einfache MIDI-Nachrichten, wie in der öffentlichen MIDI-Liste des Herstellers beschrieben.
// Waveform und Cover gibt es auf diesem Weg nicht.
#pragma once
#include <functional>
#include "jogscreen.h"

class JogInfo {
public:
    using Send = std::function<void(uint8_t, uint8_t, uint8_t)>;
    explicit JogInfo(Send s) : send_(std::move(s)) { reset(); }
    void reset();                               // alles neu senden
    void update(double now, int deck, const jog::Live& l, bool master_tempo);       // deck ab 0
private:
    void one(int deck, uint8_t st, uint8_t num, int val);
    void two(int deck, uint8_t num, int val);   // 14 Bit: oberer Teil bei num, unterer bei num + 20 hex
    Send send_;
    struct D { int v[384]; double due; } d_[4];
};
