#include "player.h"
#include <algorithm>
#include <cmath>
#include "../ddj/leds.h"
#include "../library/hotcue_file.h"

static const double RANGE[4] = {6, 10, 16, 100};
static const char* RANGE_NAME[4] = {"6", "10", "16", "WIDE"};
static const uint8_t HOT_RGB[8][3] = {{0xff, 0, 0x17}, {0, 0xc4, 0xff}, {0x33, 0xff, 0}, {0x4d, 0, 0xff}, {0, 0xff, 0x30}, {0xff, 0x5e, 0}, {0, 0, 0xff}, {0xff, 0x8c, 0}};      // Farben, die rekordbox je Pad vergibt

static uint8_t pad_color(int p) { return cue_color(0, HOT_RGB[p][0], HOT_RGB[p][1], HOT_RGB[p][2]); }

Player::Player(double rate, const std::string& dir) : mix((float)rate), settings(dir + "/settings.txt"), fx(mix), browse_(lib), hots_(dir + "/hotcues.txt"), run_id_((long)std::chrono::system_clock::now().time_since_epoch().count() & 0xFFFFFFF)
{
    for (auto& d : deck) d = std::make_unique<Deck>(rate);
    layer_[0] = 0; layer_[1] = 1;
    browse_.on_load = [this](int d, uint32_t id) { if (d >= 1 && d <= DECKS && browse_.list() && !deck[d - 1]->playing) list_[d - 1] = browse_.list()->tracks; load(d - 1, id); };
    browse_.on_settings = [this] { settings.show(true, now_s()); };
    th_ = std::thread([this] { worker(); });
}
Player::~Player()
{
    { std::lock_guard<std::mutex> l(mx); quit_ = true; jobs_.clear(); for (auto& a : last_audio_) if (a) a->stop = true; }
    cv_.notify_all();
    th_.join();
}

bool Player::open_stick(const std::string& root)
{
    std::lock_guard<std::mutex> l(mx);
    bool ok = lib.open(root);
    note = ok ? "" : "No rekordbox USB stick found";
    browse_.reset();
    return ok;
}

// ---- Laden ----
void Player::load(int d, uint32_t id)           // mx kann schon gehalten sein (aus browse_key), daher ohne Sperre
{
    if (d < 0 || d >= DECKS) return;
    const TrackInfo* t = lib.track(id);
    if (!t) return;
    loading_[d] = {true, t->title, "", now_s()};
    if (deck[d]->playing) { loading_[d].err = "Not loaded: deck is playing"; return; }
    jobs_.push_back({d, id});
    cv_.notify_all();
}

void Player::fail(int d, const std::string& e) { std::lock_guard<std::mutex> l(mx); loading_[d].err = e; loading_[d].t = now_s(); }

void Player::worker()
{
    for (;;) {
        Job j;
        {
            std::unique_lock<std::mutex> l(mx);
            cv_.wait(l, [&] { return quit_ || flush_ || !jobs_.empty(); });
            if (quit_) return;
            if (jobs_.empty()) {                // Laden geht vor
                l.unlock();
                const bool ok = write_cue();
                l.lock();
                flush_ = false;
                flush_at_ = now_s() + (ok ? 0 : 10);
                continue;
            }
            j = jobs_.front();
            jobs_.pop_front();
            for (auto& k : jobs_) if (k.d == j.d) { j.d = -1; break; }      // für dieses Deck wartet schon ein neuerer Auftrag
        }
        if (j.d >= 0) run_load(j);
    }
}

bool Player::write_cue()
{
    TrackInfo t;
    HotCues::Cue c;
    int pad = -1;
    std::string root;
    {
        std::lock_guard<std::mutex> l(mx);
        root = lib.root();
        for (auto& [id, x] : lib.tracks()) {
            auto* own = hots_.of(x.path);
            if (!own || own->empty() || x.anlz.empty() || std::find(refused_.begin(), refused_.end(), x.path) != refused_.end()) continue;
            t = x; pad = own->begin()->first; c = own->begin()->second;
            break;
        }
    }
    if (pad < 0) return false;
    if (stick_ok && !stick_ok(root)) { tell("Hot cues are kept on this computer: Windows reports errors on the stick " + root + ". They will be written once it is repaired."); return false; }
    FileCue f;
    f.pad = pad + 1; f.on = c.in >= 0;
    if (f.on) {
        f.ms = (uint32_t)llround(c.in * 1000);
        f.r = HOT_RGB[pad][0]; f.g = HOT_RGB[pad][1]; f.b = HOT_RGB[pad][2];
        if (c.out > c.in) {
            f.loop_ms = (uint32_t)llround(c.out * 1000);
            Anlz a = read(t);
            double bpm = t.bpm;
            for (auto& b : a.beats) { if (b.ms > f.ms + 5) break; if (b.bpm100) bpm = b.bpm100 / 100.0; }
            const double n = (c.out - c.in) * bpm / 60;
            for (int k = 0; k < 10; k++) {      // 1 bis 512 Schläge oder 1/2 bis 1/512
                if (fabs(n / (1 << k) - 1) < 0.01) { f.num = (uint16_t)(1 << k); f.den = 1; }
                else if (k && fabs(n * (1 << k) - 1) < 0.01) { f.num = 1; f.den = (uint16_t)(1 << k); }
            }
        }
    }
    std::string err;
    CueWrite r;
    {
        std::lock_guard<std::mutex> l(files_);
        r = write_hot_cue(root + t.anlz, backup_dir + t.anlz.substr(0, t.anlz.rfind('.')), f, err);
    }
    if (r == CueWrite::DONE) {
        { std::lock_guard<std::mutex> l(mx); hots_.done(t.path, pad, c); }
        told_.clear();
        if (log) log(std::string("Hot cue ") + (char)('A' + pad) + (f.on ? " written to the stick: " : " deleted on the stick: ") + t.title);
        return true;
    }
    tell("Hot cue not written to the stick (" + err + "), kept on this computer: " + t.title);
    if (r == CueWrite::REFUSED) { refused_.push_back(t.path); return true; }
    return false;
}

void Player::run_load(const Job& j)
{
    TrackInfo ti;
    { std::lock_guard<std::mutex> l(mx); const TrackInfo* t = lib.track(j.id); if (!t) return; ti = *t; }
    std::string err;
    auto job = decode_open(lib.file(ti), ti.dur, err);
    if (!job) return fail(j.d, "Not loaded: " + err);
    auto audio = decode_audio(job);
    auto an = std::make_shared<Anlz>(read(ti));
    auto* t = new DeckTrack;
    t->audio = audio; t->id = j.id; t->dur = ti.dur;
    DeckView v;
    v.id = j.id; v.info = ti; v.anlz = an;
    if (!an->beats.empty()) t->cue = an->beats[0].ms / 1000.0;
    double mem = -1;
    t->beats.reserve(an->beats.size());
    for (size_t i = 0; i < an->beats.size(); i++) {         // Abstand aus dem Tempo: die Zeiten sind auf ms gerundet
        auto& b = an->beats[i];
        double per = b.bpm100 > 0 ? 6000.0 / b.bpm100 : 0.5, next = i + 1 < an->beats.size() ? (an->beats[i + 1].ms - b.ms) / 1000.0 : per;
        t->beats.push_back({b.ms / 1000.0, fabs(next - per) < 0.0015 ? per : std::max(0.05, next)});
    }
    for (auto& c : an->cues) {
        if (c.memory) { if (mem < 0 || c.ms / 1000.0 < mem) mem = c.ms / 1000.0; continue; }
        if (c.hot < 1 || c.hot > HOTS) continue;
        t->hot[c.hot - 1] = c.ms / 1000.0;
        if (c.type == 2 && c.loop_ms > c.ms) t->hot_out[c.hot - 1] = c.loop_ms / 1000.0;
        v.color[c.hot - 1] = c.colored ? cue_color(c.code, c.r, c.g, c.b) : pad_color(c.hot - 1);
    }
    {
        std::lock_guard<std::mutex> l(mx);
        if (auto* own = hots_.of(ti.path)) for (auto& [p, c] : *own) {      // selbst gesetzte und gelöschte gehen vor
            t->hot[p] = c.in; t->hot_out[p] = c.out;
            v.color[p] = c.in < 0 ? 0 : pad_color(p);
        }
    }
    if (mem >= 0) t->cue = mem;                 // wie am CDJ: der erste Memory Cue, sonst der erste Beat
    std::thread ready([&] {                     // Deck freigeben, sobald genug zum Abspielen da ist
        int64_t need = (int64_t)((t->cue + 5) * audio->sr);
        while (!audio->done && audio->ready < need) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        std::lock_guard<std::mutex> l(mx);
        for (auto& k : jobs_) if (k.d == j.d) { audio->stop = true; delete t; return; }
        if (deck[j.d]->playing) { audio->stop = true; delete t; loading_[j.d].err = "Not loaded: deck is playing"; loading_[j.d].t = now_s(); return; }
        if (last_audio_[j.d]) last_audio_[j.d]->stop = true;
        last_audio_[j.d] = audio;
        v.range = view_[j.d].range; v.fader = view_[j.d].fader; v.gen = view_[j.d].gen + 1;
        view_[j.d] = v;
        key_on_[j.d] = false;                   // LOAD setzt auch die Tonart zurück
        deck[j.d]->send(Deck::LOAD, 0, t);
        loading_[j.d] = {};
        browse_.touch();
    });
    decode_run(job);
    ready.join();
}

// ---- Bedienung ----
void Player::set_tempo(int d, float f)
{
    std::lock_guard<std::mutex> l(mx);
    view_[d].fader = f;
    SyncState& s = sync_[d];
    double p = (f - 0.5) * 2 * RANGE[view_[d].range];
    if (fabs(f - 0.5) < 0.0015) p = 0;                      // die Raste in der Mitte trifft nie ganz genau
    p = floor(p * 100 + 0.5) / 100;                         // Schritte von 0,01 % wie in der Anzeige: gleich angezeigt heißt gleich schnell
    double want = 1 + p / 100, now = deck[d]->tempo;
    if (s.on && master_ != d) { s.last_f = want; return; }
    if (s.pick && fabs(want - now) > 0.0003 && (s.last_f - now) * (want - now) > 0) { s.last_f = want; return; }
    s.pick = false;
    deck[d]->tempo = want;
}
// Stellt SYNC ein Tempo außerhalb des Bereichs ein, wächst der Bereich mit; sonst käme der Fader später nicht mehr heran
static void fit_range(DeckView& v, double tempo) { while (v.range < 3 && fabs(tempo - 1) * 100 > RANGE[v.range] + 0.005) v.range++; }
void Player::next_range(int d)
{
    float f;
    {
        std::lock_guard<std::mutex> l(mx);
        DeckView& v = view_[d];
        SyncState& s = sync_[d];
        v.range = (v.range + 1) % 4;
        f = v.fader;
        if ((s.on && master_ != d) || s.pick) {             // das Tempo kommt von SYNC: der Fader muss es weiter erreichen können
            fit_range(v, deck[d]->tempo);
            s.last_f = 1 + (f - 0.5) * 2 * RANGE[v.range] / 100;
        }
    }
    set_tempo(d, f);
}
void Player::reset_tempo(int d)
{
    std::lock_guard<std::mutex> l(mx);
    SyncState& s = sync_[d];
    if (master_ != d) sync_on_[d] = s.on = false;                         // sonst zöge SYNC das Tempo sofort zurück
    s.pick = true;
    s.last_f = 1 + (view_[d].fader - 0.5) * 2 * RANGE[view_[d].range] / 100;
    deck[d]->tempo = 1;
}
void Player::hot(int d, int pad, bool down, bool shift)
{
    if (pad < 0 || pad >= HOTS) return;
    std::lock_guard<std::mutex> l(mx);
    if (!view_[d].id) return;
    const bool empty = deck[d]->hot[pad] < 0;
    if (down && shift != empty) hot_edits_.push_back({d, pad, view_[d].gen, now_s()});
    if (shift) { if (down) { deck[d]->send(Deck::HOT_CLEAR, pad); view_[d].color[pad] = 0; } return; }
    if (down && empty) view_[d].color[pad] = pad_color(pad);
    deck[d]->send(down ? Deck::HOT_DOWN : Deck::HOT_UP, pad);
}
// CUE/LOOP CALL: der vorige oder nächste Memory Cue des Tracks
void Player::cue_call(int d, int dir)
{
    std::lock_guard<std::mutex> l(mx);
    if (!view_[d].id || !view_[d].anlz) return;
    const double now = deck[d]->pos, gap = deck[d]->playing ? 0.5 : 0.01;       // im Lauf zurück: nicht gleich wieder derselbe
    double to = -1;
    for (auto& c : view_[d].anlz->cues) {
        const double t = c.ms / 1000.0;
        if (!c.memory || (dir < 0 ? t >= now - gap : t <= now + 0.01)) continue;
        if (to < 0 || (dir < 0 ? t > to : t < to)) to = t;
    }
    if (to >= 0) deck[d]->send(Deck::CUE_CALL, to);
}
void Player::track_search(int d, int dir)
{
    if (dir < 0 && (deck[d]->playing || deck[d]->pos > 1)) { deck[d]->send(Deck::SEEK, 0); return; }
    std::lock_guard<std::mutex> l(mx);
    auto& v = list_[d];
    auto i = std::find(v.begin(), v.end(), view_[d].id);
    if (i == v.end() || (dir < 0 ? i == v.begin() : i + 1 == v.end())) return;
    load(d, dir < 0 ? *(i - 1) : *(i + 1));     // ein laufendes Deck lädt nicht, das meldet load()
}

double Player::fx_bpm(double)
{
    std::lock_guard<std::mutex> l(mx);
    int t = mix.fx_target, d = t >= 0 && t < DECKS ? t : (int)master_;
    double b = view_[d].info.bpm * deck[d]->tempo;
    return fx.manual() > 0 ? fx.manual() : b > 0 ? b : 120;
}

void Player::sync(int d)
{
    std::lock_guard<std::mutex> l(mx);
    SyncState& s = sync_[d];
    s.on = !s.on;
    sync_on_[d] = s.on;
    s.align = s.on && deck[d]->playing;
    s.off = 0;
    if (!s.on) { s.pick = true; s.last_f = 1 + (view_[d].fader - 0.5) * 2 * RANGE[view_[d].range] / 100; }
}

void Player::key_sync(int d)
{
    if (key_on_[d]) return key_reset(d);
    std::lock_guard<std::mutex> l(mx);
    int m = master_;
    if (m == d || !deck[m]->loaded) {           // das Deck ist selbst Master: dann zählt ein anderes laufendes
        m = -1;
        for (int i = 0; i < DECKS; i++) if (i != d && deck[i]->playing) { m = i; break; }
    }
    if (m < 0 || !deck[d]->loaded) return;
    uint8_t mine = jog::key_code(view_[d].info.key), other = jog::key_shift(jog::key_code(view_[m].info.key), deck[m]->key);
    if (mine == 0x80 || other == 0x80) return;  // Tonart unbekannt
    key_on_[d] = true;
    deck[d]->send(Deck::KEY, jog::key_match(mine, other));
}

static double bpm_now(const DeckView& v, double t)          // Tempo des Grids an dieser Stelle
{
    if (!v.anlz || v.anlz->beats.empty()) return v.info.bpm;
    auto& b = v.anlz->beats;
    auto i = std::upper_bound(b.begin(), b.end(), t * 1000, [](double x, const auto& y) { return x < y.ms; });
    if (i != b.begin()) --i;
    return i->bpm100 > 0 ? i->bpm100 / 100.0 : v.info.bpm;
}
static double beat_phase(const DeckView& v, double t)       // 0..1 zwischen zwei Schlägen
{
    if (!v.anlz || v.anlz->beats.empty()) return -1;
    auto& b = v.anlz->beats;
    auto i = std::upper_bound(b.begin(), b.end(), t * 1000, [](double x, const auto& y) { return x < y.ms; });
    if (i != b.begin()) --i;
    double x = (t - i->ms / 1000.0) * (i->bpm100 > 0 ? i->bpm100 / 6000.0 : 2);
    return x - floor(x);
}
double Player::loop_beats(int d)
{
    if (!deck[d]->loop_on) return 0;
    std::lock_guard<std::mutex> l(mx);
    return (deck[d]->loop_out - deck[d]->loop_in) * bpm_now(view_[d], deck[d]->loop_in) / 60;
}

// SYNC: Tempo des Masters übernehmen, beim Einschalten und Starten auf den Schlag legen und dort halten.
// Verschiebt man das Deck am Jogteller, bleibt der neue Abstand.
void Player::run_sync(double now)
{
    int m = master_;
    Deck& M = *deck[m];
    for (int d = 0; d < DECKS; d++) {
        SyncState& s = sync_[d];
        Deck& k = *deck[d];
        const bool play = k.playing && !k.cueing;
        if (play && !s.was_playing) { s.align = s.on; s.off = 0; s.quiet = now + 0.03; }
        s.was_playing = play;
        double corr = 0;
        struct Bend { Deck& k; double& c; ~Bend() { k.bend = 1 + c; } } bend{k, corr};
        if (!s.on || d == m || !k.loaded || !M.loaded || k.id != view_[d].id || M.id != view_[m].id) continue;
        double td, tm, pd = k.where(td), pm = M.where(tm), own = bpm_now(view_[d], pd), lead = bpm_now(view_[m], pm) * M.tempo;
        if (own <= 0 || lead <= 0) continue;
        double r = lead / own;
        while (r > 1.42) r /= 2;                            // halbes oder doppeltes Tempo passt auch
        while (r < 0.71) r *= 2;
        const bool steady = play && M.playing && !k.scratching && !M.scratching && !k.slipping && !k.reverse && !M.reverse && fabs(M.speed - M.tempo) < 0.003;
        const bool bent = fabs(k.speed - k.tempo) > 0.004;
        if (steady && now > s.quiet) {
            double t = std::max(td, tm);            // beide Stellen auf denselben Zeitpunkt rechnen
            double a = beat_phase(view_[d], pd + (t - td) * k.speed), b = beat_phase(view_[m], pm + (t - tm) * M.speed);
            if (a >= 0 && b >= 0) {
                double e = b - a - s.off;
                e -= floor(e + 0.5);
                if (s.align) { k.send(Deck::NUDGE, e * 60 / own); s.align = false; s.quiet = now + 0.15; }
                else if (bent) s.moved = true;
                else if (s.moved) { s.off += e; s.moved = false; s.quiet = now + 0.15; }
                else if (fabs(e) < 0.12) corr = clampv(e * 60 / own * 0.4, -0.002, 0.002);
            }
        } else if (k.scratching) s.moved = true;
        k.tempo = r;
        fit_range(view_[d], r);
    }
}

void Player::browse_key(Browse::Key k, int v)
{
    double now = now_s();
    if (settings.knob(k == Browse::TURN ? v : 0, k == Browse::PRESS, k == Browse::BACK || k == Browse::VIEW, now)) return;
    std::lock_guard<std::mutex> l(mx);
    browse_.key(k, v, now);
}

void Player::tick(double now)
{
    mix.par.meter_post = settings.get("pegel") == "nach";
    for (auto& d : deck) d->collect();
    {
        int t = mix.fx_target;
        mix.fx_deck = t >= 0 && t < DECKS ? t : (int)master_;
        mix.fx_bpm = (float)fx_bpm(now);
    }
    for (int d = 0; d < DECKS; d++) if (int f = fast_[d]) deck[d]->send(Deck::NUDGE, f * 0.3);
    std::lock_guard<std::mutex> l(mx);
    browse_.tick(now);
    for (size_t i = 0; i < hot_edits_.size();) {
        auto& e = hot_edits_[i];
        if (now - e.t < 0.1) { i++; continue; }
        if (view_[e.d].gen == e.gen && deck[e.d]->id == view_[e.d].id) hots_.set(view_[e.d].info.path, e.pad, {deck[e.d]->hot[e.pad], deck[e.d]->hot_end[e.pad]});
        hot_edits_.erase(hot_edits_.begin() + i);
        flush_at_ = 0;
    }
    if (!backup_dir.empty() && !flush_ && jobs_.empty() && now >= flush_at_ && !hots_.all().empty() && !lib.tracks().empty()) { flush_ = true; flush_at_ = now + 10; cv_.notify_all(); }
    for (auto& x : loading_) if (!x.err.empty() && now - x.t > 7) x = {};
    auto live = [&](int d) { return deck[d]->playing && mix.par.fader[d] > 0.02f; };
    int m = master_;
    if (!live(m)) for (int d = 0; d < DECKS; d++) if (live(d)) { m = d; break; }
    if (!deck[m]->playing) for (int d = 0; d < DECKS; d++) if (deck[d]->playing) { m = d; break; }
    master_ = m;
    run_sync(now);
    if (view_[m].info.bpm > 0) mix.bpm = (float)(view_[m].info.bpm * deck[m]->tempo);
}

// ---- Anzeige ----
static std::string num(double x, int p = 3) { char b[40]; snprintf(b, sizeof b, "%.*f", p, std::isfinite(x) ? x : 0.0); return b; }

std::string Player::state_json(double now)
{
    std::lock_guard<std::mutex> l(mx);
    std::string d = "[", u = "[", ld = "[";
    bool ok = !lib.tracks().empty();
    for (int i = 0; i < DECKS; i++) {
        Deck& k = *deck[i];
        DeckView& v = view_[i];
        double at, tp = k.tempo, pos = k.where(at);
        if (i) d += ",", u += ",", ld += ",";
        std::string hc;
        for (int h = 0; h < HOTS; h++) hc += (h ? "," : "") + (k.hot[h] < 0 ? std::string("0") : "[" + num(k.hot[h]) + "," + num(std::max(0.0, k.hot_end[h].load())) + "]");
        d += "{\"hot\":[" + hc + "],\"time\":" + num(pos, 4) + ",\"stamp\":" + num(at, 4) + ",\"track\":" + std::to_string(k.id) + ",\"title\":" + jstr(v.info.title) + ",\"artist\":" + jstr(v.info.artist) +
             ",\"playing\":" + (k.playing ? "true" : "false") + ",\"rate\":" + num(tp, 5) + ",\"tempo\":" + num(tp, 5) + ",\"obpm\":" + num(v.info.bpm, 2) + ",\"dur\":" + num(k.dur, 2) + ",\"mt\":" + (k.master_tempo ? "true" : "false") + ",\"ks\":" + (key_on_[i] ? "true" : "false") + ",\"shift\":" + std::to_string(k.key) + ",\"key\":" + jstr(k.key ? jog::key_name(jog::key_shift(jog::key_code(v.info.key), k.key)) : "") + "}";
        u += "{\"bpm\":" + num(v.info.bpm * tp, 2) + ",\"pct\":" + num((tp - 1) * 100, 2) + ",\"range\":\"" + RANGE_NAME[v.range] + "\",\"loop\":" + (k.loop_on ? "[" + num(k.loop_in, 3) + "," + num(k.loop_out, 3) + "]" : "null") + ",\"sync\":" + (sync_[i].on ? "true" : "false") + ",\"pos\":" + num(pos, 3) + ",\"dur\":" + num(k.dur, 2) + ",\"t\":" + num(now, 3) + "}";
        Loading& x = loading_[i];
        ld += x.on ? "{\"title\":" + jstr(x.title) + ",\"err\":" + (x.err.empty() ? "null" : jstr(x.err)) + ",\"t\":" + num(x.t, 3) + "}" : "null";
    }
    return "{\"connected\":" + std::string(ok ? "true" : "false") + ",\"error\":" + jstr(note) + ",\"ddj\":" + (ddj_ok ? "true" : "false") + ",\"master\":" + std::to_string(master_) +
           ",\"decks\":" + d + "],\"decks_usb\":" + u + "],\"loading\":" + ld + "],\"layer\":[" + std::to_string(layer_[0] + 1) + "," + std::to_string(layer_[1] + 1) + "],\"zoom\":" + std::to_string(zoom_) +
           ",\"browse\":{\"open\":" + (browse_.open(now) ? "true" : "false") + ",\"deck\":0,\"seq\":" + std::to_string(browse_.seq()) + "},\"ui\":" + settings.json() + ",\"t\":" + num(now, 4) + ",\"run\":" + std::to_string(run_id_) + "}";
}

static std::string b64(const Bytes& b)
{
    static const char* A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    o.reserve(b.size() * 4 / 3 + 4);
    for (size_t i = 0; i < b.size(); i += 3) {
        uint32_t x = b[i] << 16 | (i + 1 < b.size() ? b[i + 1] << 8 : 0) | (i + 2 < b.size() ? b[i + 2] : 0);
        o += A[x >> 18]; o += A[x >> 12 & 63];
        o += i + 1 < b.size() ? A[x >> 6 & 63] : '=';
        o += i + 2 < b.size() ? A[x & 63] : '=';
    }
    return o;
}

std::string Player::track_json(uint32_t id)
{
    TrackInfo t;
    { std::lock_guard<std::mutex> l(mx); auto p = lib.track(id); if (!p) return ""; t = *p; }
    Anlz a = read(t);
    std::string n, b, m, c;
    for (auto& x : a.beats) { n += (n.empty() ? "" : ",") + std::to_string(x.n); b += (b.empty() ? "" : ",") + std::to_string(x.bpm100); m += (m.empty() ? "" : ",") + std::to_string(x.ms); }
    for (auto& x : a.cues) {
        c += (c.empty() ? "" : ",") + std::string("{\"hot\":") + std::to_string(x.hot) + ",\"type\":" + std::to_string(x.type) + ",\"ms\":" + std::to_string(x.ms) + ",\"loop_ms\":" + (x.type == 2 ? std::to_string(x.loop_ms) : "null") +
             ",\"rgb\":" + (x.colored ? "[" + std::to_string(x.r) + "," + std::to_string(x.g) + "," + std::to_string(x.b) + "]" : "null") + ",\"memory\":" + (x.memory ? "true" : "false") + "}";
    }
    std::string name = t.artist.empty() || t.title.compare(0, t.artist.size(), t.artist) == 0 ? t.title : t.artist + " - " + t.title;
    return "{\"id\":" + std::to_string(id) + ",\"name\":" + jstr(name) + ",\"title\":" + jstr(t.title) + ",\"artist\":" + jstr(t.artist) + ",\"key\":" + jstr(t.key) + ",\"pwv5\":\"" + b64(a.pwv5) + "\",\"pwv4\":\"" + b64(a.pwv4) +
           "\",\"pwv7\":\"" + b64(a.pwv7) + "\",\"pwv6\":\"" + b64(a.pwv6) + "\",\"beats\":[" + n + "],\"bpm100\":[" + b + "],\"beat_ms\":[" + m + "],\"cues\":[" + c + "],\"cover\":" + (t.art.empty() ? "false" : "true") + "}";
}

std::string Player::mini_json(uint32_t id)      // kleine Übersicht für eine Listenzeile: 220 Spalten aus der Detail-Waveform
{
    TrackInfo t;
    { std::lock_guard<std::mutex> l(mx); auto p = lib.track(id); if (!p) return ""; t = *p; }
    Bytes w = read(t).pwv7, o;
    const int N = 220;
    size_t n = w.size() / 3;
    if (n) {
        std::vector<float> v(N * 3), tops, c;
        for (int i = 0; i < N; i++) {
            size_t a = n * i / N, e = std::max(a + 1, n * (i + 1) / N);
            for (int k = 0; k < 3; k++) {
                float s = 0;
                c.clear();
                for (size_t q = a; q < e; q++) { s += w[q * 3 + k]; c.push_back(w[q * 3 + k]); }
                size_t at = (size_t)(0.92 * (c.size() - 1) + 0.5);
                std::nth_element(c.begin(), c.begin() + at, c.end());
                v[i * 3 + k] = 0.55f * s / c.size() + 0.45f * c[at];
            }
            tops.push_back(std::max(v[i * 3], v[i * 3 + 1]));
        }
        std::sort(tops.begin(), tops.end());
        float g = 250 / std::max(1.f, tops[(size_t)(0.99 * (N - 1))]);
        for (float x : v) o.push_back((uint8_t)clampv(x * g, 0.f, 255.f));
    }
    return "{\"w\":\"" + b64(o) + "\"}";
}

std::string Player::browse_json()
{
    std::set<uint32_t> on;
    for (auto& d : deck) if (d->id) on.insert(d->id);
    std::lock_guard<std::mutex> l(mx);
    return browse_.json(on);
}
Bytes Player::cover(uint32_t id)
{
    TrackInfo t;
    { std::lock_guard<std::mutex> l(mx); auto p = lib.track(id); if (!p) return {}; t = *p; }
    return lib.cover(t, true);
}
