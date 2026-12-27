// Lampen am Controller. Welche Nachricht was zeigt, steht in der Datei des Controllers. Merkt sich, was zuletzt gesendet wurde, und liefert nur Änderungen.
#pragma once
#include <functional>
#include <vector>
#include "../util.h"

struct DeckLeds {
    bool shown = false, loaded = false, playing = false, at_cue = false, hp = false, loop = false, slip = false, slipping = false, quantize = false, vinyl = false, reverse = false, sync = false, master = false, master_tempo = false, key_sync = false;
    double loop_beats = 0;
    float level = 0;
    uint8_t pad[8] = {0};
};
struct FxLeds { bool on = false, autobpm = true; int color = -1; };
enum class Show : uint8_t { ALWAYS, PLAY, CUE, LOADED, HEADPHONES, LOOP, LOOP_IN, LOOP_OUT, BEAT_LOOP, BEAT_LOOP_PAD, HOT_CUE, SHOWN, QUANTIZE, SLIP, SLIPPING, VINYL, REVERSE, SYNC, MASTER, MASTER_TEMPO, KEY_SYNC, LEVEL, LEVEL_ABOVE, FX_ON, FX_AUTO, FX_TAP, COLOR_FX };
struct Lamp {
    uint8_t st, num;
    Show show;
    int8_t deck;                                 // 0..3, 4 und 5 = das gerade links oder rechts gewählte, -1 = keins
    int16_t on, off;                             // Werte für an und aus; on = -1: die Farbe des Hot Cues
    double val;                                  // Schläge des Loops, Nummer des Hot Cues oder Pegel in dB
};
struct LevelStep { double db; uint8_t val; };
class Leds {
public:
    using Send = std::function<void(uint8_t, uint8_t, uint8_t)>;
    explicit Leds(Send s) : send_(std::move(s)) { reset(); }
    void reset() { for (auto& c : last_) for (auto& v : c) v = -1; }
    void use(const std::vector<Lamp>& l, const std::vector<LevelStep>& scale) { lamps_ = l; scale_ = scale; reset(); }
    void update(double now, const DeckLeds* d, const FxLeds& fx = {});
private:
    void put(uint8_t st, uint8_t num, uint8_t val);
    Send send_;
    std::vector<Lamp> lamps_;
    std::vector<LevelStep> scale_;
    int16_t last_[256][128];
};
uint8_t cue_color(uint8_t code, uint8_t r, uint8_t g, uint8_t b);       // Farbnummer für Pads und Jog-Display
