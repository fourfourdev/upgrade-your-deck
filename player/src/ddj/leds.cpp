#include "leds.h"
#include <algorithm>
#include <cmath>

void Leds::put(uint8_t st, uint8_t num, uint8_t val)
{
    if (last_[st][num] == val) return;
    last_[st][num] = val;
    send_(st, num, val);
}

// Takt wie rekordbox: PLAY blinkt alle 0,53 s, CUE doppelt so schnell
void Leds::update(double now, const DeckLeds* d, const FxLeds& fx)
{
    const bool slow = fmod(now, 1.06) < 0.53, fast = fmod(now, 0.53) < 0.265, loopb = fmod(now, 0.6) < 0.3;
    for (const Lamp& l : lamps_) {
        const DeckLeds& k = d[l.deck < 0 ? 0 : l.deck];
        const uint8_t dark = (uint8_t)l.off, full = l.on < 0 ? 0x7F : (uint8_t)l.on;
        const float db = k.level > 1e-4f ? 20 * log10f(k.level) : -80;
        const bool cue = k.loaded && (k.playing || k.at_cue || fast);
        bool on = false;
        switch (l.show) {
        case Show::ALWAYS: on = true; break;
        case Show::PLAY: on = k.loaded && (k.playing || slow); break;
        case Show::CUE: on = cue; break;
        case Show::LOADED: on = k.loaded; break;
        case Show::HEADPHONES: on = k.hp; break;
        case Show::LOOP: on = k.loop; break;
        case Show::LOOP_IN: on = k.loop ? loopb : !k.loaded || cue; break;     // im Stand blinkt LOOP IN mit CUE
        case Show::LOOP_OUT: on = !k.loop || loopb; break;
        case Show::BEAT_LOOP: on = k.loop && fabs(k.loop_beats - l.val) < 0.02; break;
        case Show::BEAT_LOOP_PAD: on = loopb || !(k.loop && fabs(k.loop_beats / l.val - 1) < 0.02); break;       // der laufende Beat Loop blinkt
        case Show::HOT_CUE: { const uint8_t c = k.pad[(int)l.val - 1]; put(l.st, l.num, !c ? dark : l.on < 0 ? c : full); continue; }
        case Show::SHOWN: on = k.shown; break;
        case Show::QUANTIZE: on = k.quantize; break;
        case Show::SLIP: on = k.slip && (!k.slipping || loopb); break;
        case Show::SLIPPING: on = k.slipping; break;
        case Show::VINYL: on = k.vinyl; break;
        case Show::REVERSE: on = k.reverse; break;
        case Show::SYNC: on = k.sync; break;
        case Show::MASTER: on = k.master; break;
        case Show::MASTER_TEMPO: on = k.master_tempo; break;
        case Show::KEY_SYNC: on = k.key_sync; break;
        case Show::LEVEL: { uint8_t v = 0; for (auto& s : scale_) if (db >= s.db) v = s.val; put(l.st, l.num, v); continue; }
        case Show::LEVEL_ABOVE: on = db >= l.val; break;
        case Show::FX_ON: on = fx.on; break;
        case Show::FX_AUTO: on = fx.autobpm; break;
        case Show::FX_TAP: on = !fx.autobpm; break;
        case Show::COLOR_FX: on = fx.color == (int)l.val; break;
        }
        put(l.st, l.num, on ? full : dark);
    }
}

uint8_t cue_color(uint8_t code, uint8_t r, uint8_t g, uint8_t b)
{
    if (code) return code;
    float R = r, G = g, B = b, mx = std::max({R, G, B}), mn = std::min({R, G, B}), h = 0;
    if (mx > mn) h = mx == R ? 60 * (G - B) / (mx - mn) : mx == G ? 120 + 60 * (B - R) / (mx - mn) : 240 + 60 * (R - G) / (mx - mn);
    if (h < 0) h += 360;
    int c = (int)lroundf(8 + (193.9f - h) / 5.72f);         // die Farbnummern laufen gleichmäßig um den Farbkreis
    return (uint8_t)(c < 1 ? c + 62 : c > 62 ? c - 62 : c);
}
