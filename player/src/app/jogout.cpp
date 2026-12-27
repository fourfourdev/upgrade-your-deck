#include "jogout.h"
#include <cmath>

jog::Live JogOut::live(Player& p, int d, const DeckView& v)
{
    Deck& k = *p.deck[d];
    jog::Live l;
    l.loaded = k.loaded;
    l.touched = k.platter.touched();
    l.fader_up = p.mix.par.fader[d] > 0.02f;
    l.on_air = k.playing && l.fader_up;
    l.master_tempo = k.master_tempo;
    l.master = l.loaded && k.playing && p.master() == d;
    l.paused_off_cue = l.loaded && !k.playing && !k.at_cue;
    l.range = v.range + 1;
    l.sync = p.synced(d);
    double lb = p.loop_beats(d);
    l.loop_set = k.loop_out > k.loop_in && k.loop_in >= 0;
    if (lb > 0) {                               // Länge: 0x0E = 4 Schläge, je Verdopplung eins mehr; 1 = frei gesetzt
        double e = log2(lb);
        int n = (int)floor(e + 0.5);
        l.loop_on = true; l.loop_len = fabs(e - n) < 0.02 && n >= -5 && n <= 9 ? (uint8_t)(12 + n) : 1;
        l.in_ms = (uint32_t)(k.loop_in * 1000); l.out_ms = (uint32_t)(k.loop_out * 1000);
    }
    l.pos_ms = (uint32_t)(k.pos * 1000); l.dur_ms = (uint32_t)(k.dur * 1000); l.cue_ms = (uint32_t)(k.cue * 1000 + 0.5);
    double tp = k.tempo;
    l.pct = (tp - 1) * 100; l.orig_bpm = v.info.bpm; l.bpm = v.info.bpm * tp;
    l.key = l.loaded ? jog::key_shift(jog::key_code(v.info.key), k.key) : 0x80;
    l.shift = k.key;
    return l;
}

static uint32_t hot_sum(const Deck& k) { uint32_t h = 17; for (auto& x : k.hot) h = h * 31 + (uint32_t)(int)(x * 1000); return h; }
static Reports hot_reports(const Deck& k, int deck, const DeckView& v, Model m)
{
    jog::Hot h[8];
    for (int i = 0; i < 8; i++) { double t = k.hot[i]; if (t >= 0) h[i] = {true, v.color[i], (uint32_t)(t * 1000 + 0.5)}; }
    Reports r = jog::cues(deck, (uint32_t)(k.dur * 1000), h, m);
    if (m == Model::FLX10) { const Reports t = jog::pads(deck, h); r.insert(r.end(), t.begin(), t.end()); }
    return r;
}

// Reihenfolge wie rekordbox: Cues leer, Beatgrid, Cues, Marken, Cover; die Waveform 0,4 s später
void JogOut::queue(int d, const DeckView& v, double now)
{
    D& x = d_[d];
    x.q.clear(); x.late.clear();
    jog::Hot none[8];
    int n = d + 1;
    const bool flx = m_ == Model::FLX10;
    if (flx && (!v.id || !started_)) add(x.q, jog::hello(n));
    if (!v.id) {
        if (flx) return;
        add(x.q, jog::wave(n, {})); add(x.q, jog::grid(n, {})); add(x.q, jog::cues(n, 0, none)); add(x.q, jog::marks(n, 0)); add(x.q, jog::cover(n, {}));
        return;
    }
    const Deck& k = *p_.deck[d];
    const Anlz& a = *v.anlz;
    add(x.q, jog::cues(n, 0, none, m_));
    if (!flx) add(x.q, jog::grid(n, a.beats));
    add(x.q, hot_reports(k, n, v, m_));
    add(x.q, jog::marks(n, (uint32_t)(k.dur * 1000), m_));
    add(x.q, jog::cover(n, p_.lib.cover(v.info, false), m_));
    if (!flx) add(x.late, jog::wave(n, a.pwv4));
    else {
        add(x.q, jog::big_cover(n, p_.lib.cover(v.info, true)));
        // Ohne .2EX (ältere Analyse) die Waveform des DDJ-1000: denselben Bericht schickt rekordbox leer an den FLX10. Ob er sie zeigt, ist nicht geprüft
        add(x.late, a.pwv6.empty() ? jog::wave(n, a.pwv4, m_) : jog::overview(n, a.pwv6));
        add(x.late, jog::grid(n, a.beats, m_));
        if (!a.pwv7.empty()) add(x.late, jog::detail(n, a.pwv7));
    }
    x.late_t = now + 0.4;
}

bool JogOut::next(double now, Report& out)
{
    for (int i = 0; i < DECKS; i++) {
        D& x = d_[i];
        if (!started_ || now - x.v_t > 0.02) {
            x.v = p_.view(i); x.v_t = now;
            bool ready = !x.v.id || p_.deck[i]->id == x.v.id;       // der Audiofaden hat den Track übernommen
            if (!started_ || (x.v.gen != x.gen && ready)) { x.gen = x.v.gen; queue(i, x.v, now); x.hots = hot_sum(*p_.deck[i]); x.due = 0; }
            else if (uint32_t h = hot_sum(*p_.deck[i]); h != x.hots && x.v.id) { x.hots = h; add(x.q, hot_reports(*p_.deck[i], i + 1, x.v, m_)); }
        }
    }
    started_ = true;
    // Position: sichtbare Decks alle 8 ms, verdeckte seltener
    for (int k = 0; k < DECKS; k++) {
        int i = (turn_ + k) % DECKS;
        if (now < d_[i].due) continue;
        bool vis = p_.layer(0) == i || p_.layer(1) == i;
        d_[i].due = std::max(d_[i].due + (vis ? 0.008 : 0.040), now);
        turn_ = i + 1;
        out = jog::live(i + 1, live(p_, i, d_[i].v), m_);
        return true;
    }
    for (int k = 0; k < DECKS; k++) {           // mehrteilige Berichte eines Decks am Stück, dann das nächste
        int i = (part_ + k) % DECKS;
        D& x = d_[i];
        if (x.q.empty() && !x.late.empty() && now >= x.late_t) x.q.swap(x.late);
        if (x.q.empty()) continue;
        out = x.q.front(); x.q.pop_front();
        part_ = i;
        return true;
    }
    return false;
}
