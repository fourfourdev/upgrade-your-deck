#include "control.h"
#include <algorithm>
#include <cmath>

static const int FX[6] = {CFX_DUBECHO, CFX_PITCH, CFX_NOISE, CFX_FILTER, CFX_SPACE, CFX_CRUSH};
int color_fx_index(int type) { for (int i = 0; i < 6; i++) if (FX[i] == type) return i; return -1; }

void Control::use(const Mapping* m)
{
    m_ = m;
    p_.faders_unknown();
    for (auto& a : pos_) for (float& x : a) x = 0.5f;
    for (int d = 0; d < DECKS; d++) pos_[(int)Act::FADER][d] = p_.mix.par.fader[d];
    pos_[(int)Act::MASTER_LEVEL][0] = p_.mix.par.master; pos_[(int)Act::HP_LEVEL][0] = p_.mix.par.hp_level; pos_[(int)Act::HP_MIX][0] = p_.mix.par.hp_mix;
}

void Control::release()
{
    for (int i = 0; m_ && i < (int)down_.size(); i++) {
        if (!down_[i].a) continue;
        if (down_[i].a->act == Act::COLOR_FX) down_[i].a = nullptr;     // der gewählte Effekt bleibt, bis das Gerät etwas anderes meldet
        else midi((uint8_t)((i & 2048 ? 0xB0 : 0x80) | (i >> 7 & 15)), (uint8_t)(i & 127), 0);
    }
    shift_ = 0;
    last_[0] = last_[1] = -1;
    midi_jog_ = hid_jog_ = false;
    for (bool& b : cfx_) b = false;
    for (int d = 0; d < DECKS; d++) { touch_[d] = false; rest_[d] = 0; p_.deck[d]->platter.push(now_s(), 0, false); }
}

void Control::knob(Act a, int d, float x)
{
    MixParams& m = p_.mix.par;
    switch (a) {
    case Act::TEMPO: p_.set_tempo(d, x); break;
    case Act::TRIM: m.ch[d].trim = x; break;
    case Act::HIGH: m.ch[d].hi = x; break;
    case Act::MID: m.ch[d].mid = x; break;
    case Act::LOW: m.ch[d].low = x; break;
    case Act::FADER: m.fader[d] = x; break;
    case Act::COLOR: m.ch[d].color = x; break;
    case Act::CROSSFADER: m.xfader = x; break;
    case Act::MASTER_LEVEL: m.master = x; break;
    case Act::HP_MIX: m.hp_mix = x; break;
    case Act::HP_LEVEL: m.hp_level = x; break;
    case Act::FX_LEVEL: p_.fx.level(x); break;
    default: break;
    }
}

static int steps(const Assign& a, int v)                // Drehgeber: je Hersteller sieht ein Schritt zurück anders aus
{
    const int n = a.back == 0x3F ? v - 64 : a.back == 0x41 ? (v >= 64 ? 64 - v : v) : v >= 64 ? v - 128 : v;
    return a.reversed ? -n : n;
}

void Control::midi(uint8_t st, uint8_t n, uint8_t v)
{
    const int type = st & 0xF0, ch = st & 15;
    if (!m_ || n > 127 || (type != 0x80 && type != 0x90 && type != 0xB0)) return;
    const bool on = type != 0x80 && v > 0;
    const Assign* e = &m_->find(false, type == 0xB0, ch, n);
    if (shift_ > 0) { const Assign& s = m_->find(true, type == 0xB0, ch, n); if (s.act != Act::NONE) e = &s; }
    Down& w = down_[Mapping::slot(false, type == 0xB0, ch, n)];
    int d = e->deck < DECKS ? e->deck : p_.layer(e->deck - DECKS);
    if (!on && w.a) { e = w.a; d = w.deck; w.a = nullptr; }
    const Assign& a = *e;
    if (a.act == Act::NONE) return;
    if (a.act <= Act::FX_LEVEL) {
        float x = v >= 64 ? 0.5f + (v - 64) / 126.f : v / 128.f;                // Mitte liegt genau bei 64
        if (a.part) {
            cc_[ch][n] = v;
            if (a.part == 1) return;                    // auf den unteren Teil warten: so gibt es keine Sprünge
            const int w14 = cc_[ch][a.base] << 7 | v;
            x = w14 >= 8192 ? 0.5f + (w14 - 8192) / 16382.f : w14 / 16384.f;    // Mitte liegt genau bei 8192
        }
        if (a.back) { float& p = pos_[(int)a.act][d]; x = p = clampv(p + steps(a, v) / 128.f, 0.f, 1.f); }
        else if (a.reversed) x = 1 - x;
        knob(a.act, d, x);
        return;
    }
    if (a.act == Act::BROWSE_TURN) { p_.browse_key(Browse::TURN, steps(a, v)); return; }
    if (a.act == Act::ZOOM) { p_.zoom_step(steps(a, v)); return; }
    if (a.act == Act::JOG_TURN) { midi_jog_ = true; jog(d, now_s(), steps(a, v), touch_[d]); return; }
    if (on && a.held) { if (a.act == Act::SHIFT && w.a) return; w.a = &a; w.deck = d; }
    MixParams& m = p_.mix.par;
    const int val = (int)a.val;
    Deck& k = *p_.deck[d];
    if (!on && !a.held) return;
    switch (a.act) {
    case Act::JOG_TOUCH: touch_[d] = on; jog(d, now_s(), 0, on); break;
    case Act::PLAY: k.send(Deck::PLAY); break;
    case Act::CUE: k.send(on ? Deck::CUE_DOWN : Deck::CUE_UP); break;
    case Act::TO_START: k.send(Deck::STOP); k.send(Deck::SEEK, 0); break;
    case Act::TRACK_SEARCH: p_.track_search(d, val); break;
    case Act::FAST_SEARCH: p_.fast_search(d, on ? val : 0); break;
    case Act::SYNC: p_.sync(d); break;
    case Act::MASTER: p_.make_master(d); break;
    case Act::LOOP_IN: k.send(Deck::LOOP_IN); break;
    case Act::LOOP_OUT: k.send(Deck::LOOP_OUT); break;
    case Act::LOOP_HALF: k.send(Deck::LOOP_HALF); break;
    case Act::LOOP_DOUBLE: k.send(Deck::LOOP_DOUBLE); break;
    case Act::LOOP_IN_HALF: k.send(k.loop_on ? Deck::LOOP_HALF : Deck::LOOP_IN); break;         // eine Taste für beides
    case Act::LOOP_OUT_DOUBLE: k.send(k.loop_on ? Deck::LOOP_DOUBLE : Deck::LOOP_OUT); break;
    case Act::CUE_CALL: p_.cue_call(d, val); break;
    case Act::LOOP_TOGGLE: if (k.loop_on) k.send(Deck::LOOP_EXIT); else k.send(Deck::LOOP_BEATS, a.val); break;
    case Act::RELOOP: k.send(Deck::RELOOP); break;
    case Act::QUANTIZE: k.send(Deck::QUANTIZE); break;
    case Act::SLIP: k.send(Deck::SLIP); break;
    case Act::VINYL: k.send(Deck::VINYL); break;
    case Act::SLIP_REVERSE: k.send(Deck::SLIP_REVERSE, on); break;      // wirkt, solange die Taste gedrückt ist
    case Act::REVERSE: k.send(Deck::REVERSE); break;
    case Act::HEADPHONES: m.cue[d] = !m.cue[d]; break;
    case Act::MASTER_TEMPO: k.send(Deck::MASTER_TEMPO); break;
    case Act::KEY_SYNC: p_.key_sync(d); break;
    case Act::KEY_RESET: p_.key_reset(d); break;
    case Act::TEMPO_RANGE: p_.next_range(d); break;
    case Act::TEMPO_RESET: p_.reset_tempo(d); break;
    case Act::XF_SIDE: m.xf[d] = val; break;
    case Act::HOT_CUE: p_.hot(d, val - 1, on, false); break;
    case Act::HOT_CUE_DELETE: p_.hot(d, val - 1, on, true); break;
    case Act::BEAT_JUMP: p_.op(d, Deck::BEAT_JUMP, a.val); break;
    case Act::BEAT_LOOP: p_.op(d, Deck::LOOP_BEATS, a.val); break;
    case Act::SHOW_DECK: p_.set_layer(d & 1, d); break;
    case Act::SWITCH_DECK: p_.set_layer(d & 1, d ^ 2); break;
    case Act::SHIFT: shift_ = std::max(0, shift_ + (on ? 1 : -1)); break;
    case Act::FX_ON: p_.fx.on(on); break;
    case Act::FX_TOGGLE: p_.fx.toggle(); break;
    case Act::FX_NEXT: p_.fx.next(val); break;
    case Act::FX_LEVEL_STEP: p_.fx.level_step(val); break;
    case Act::FX_TARGET: p_.fx.target(val); break;
    case Act::FX_SELECT: p_.fx.select(val - 1); break;
    case Act::FX_BEAT: p_.fx.beat(val); break;
    case Act::FX_TAP: p_.fx.tap(now_s()); break;
    case Act::FX_AUTO: p_.fx.autobpm(); break;
    case Act::COLOR_FX: {                               // gilt, solange die Nachricht anliegt; der DDJ hält selbst fest, welche Taste an ist
        cfx_[val] = on;
        int t = -1;
        for (int i = 0; i < 6; i++) if (cfx_[i]) t = FX[i];
        for (auto& c : m.ch) c.cfx_type = t;
        break;
    }
    case Act::COLOR_FX_SELECT: {                        // dieselbe Taste noch einmal: aus, die Stellung des Reglers zählt dann nicht
        const int t = m.ch[0].cfx_type == FX[val] ? -1 : FX[val];
        for (auto& c : m.ch) c.cfx_type = t;
        break;
    }
    case Act::BROWSE_PRESS: p_.browse_key(Browse::PRESS, p_.layer(0) + 1); break;
    case Act::LOAD: p_.browse_key(Browse::PRESS, d + 1); break;
    case Act::BROWSE_BACK: p_.browse_key(Browse::BACK, 0); break;
    case Act::BROWSE_VIEW: p_.browse_key(Browse::VIEW, 0); break;
    case Act::VIEW: p_.toggle_view(); break;
    default: break;
    }
}

void Control::jog(int d, double t, int n, bool touch)
{
    if (m_->steps != JOG_TICKS) {                       // das Deck rechnet immer mit den Schritten des DDJ-1000
        rest_[d] += n * JOG_TICKS / m_->steps;
        n = (int)floor(rest_[d]);
        rest_[d] -= n;
    }
    p_.deck[d]->platter.push(t, n, touch);
}

// 1000 Berichte je Sekunde: 1 = 0x20, 2 = Bewegung und Berührung, 4 = gewählte Decks, 5-6 und 7-8 = Teller links/rechts
void Control::hid(const uint8_t* r, int n, double t)
{
    if (!m_ || !m_->jog_hid || n < 9 || r[1] != 0x20) return;       // vor dem Freischalten kommen nur Nullen
    const bool flx = m_->model == Model::FLX10;
    if (flx && midi_jog_) return;                                   // kommen die Teller auch über MIDI, gilt das
    const int shown[2] = {p_.layer(0), p_.layer(1)};
    const int deck[2] = {flx ? shown[0] : r[4] & 0x10 ? 2 : 0, flx ? shown[1] : r[4] & 0x02 ? 3 : 1};
    const bool touch[2] = {(r[2] & 0x08) != 0 || (flx && touch_[deck[0]]), (r[2] & 0x01) != 0 || (flx && touch_[deck[1]])};
    for (int s = 0; s < 2; s++) {
        int v = r[5 + s * 2] | r[6 + s * 2] << 8;
        int d = last_[s] < 0 ? 0 : (int16_t)(uint16_t)(v - last_[s]);
        last_[s] = v;
        if (d) hid_jog_ = true;
        if (!flx) p_.set_layer(s, deck[s]);
        jog(deck[s], t, d, touch[s]);
        p_.deck[deck[s] ^ 2]->platter.push(t, 0, false);
    }
}
