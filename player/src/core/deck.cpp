#include "deck.h"
#include <cmath>
#include <cstring>
#include <algorithm>

namespace {
// Fenster-Sinc zum Lesen zwischen den Abtastwerten; schneller als 1 wird der Kern breiter und filtert mit.
constexpr int HALF = 24, RES = 512;
struct Kernel {
    float t[HALF * RES + 2];
    Kernel()
    {
        auto i0 = [](double x) { double s = 1, q = 1; for (int k = 1; k < 40; k++) { q *= (x / 2 / k) * (x / 2 / k); s += q; } return s; };
        const double beta = 8.0, d = i0(beta), pi = 3.14159265358979323846;
        for (int i = 0; i < HALF * RES + 2; i++) {
            double x = (double)i / RES, w = x < HALF ? i0(beta * sqrt(1 - x * x / HALF / HALF)) / d : 0;
            t[i] = (float)((x < 1e-9 ? 1.0 : sin(pi * x) / (pi * x)) * w);
        }
    }
};
const Kernel K;

// Jog-Verhalten, an rekordbox gemessen: Nachlauf 8 ms, Anschieben am Rand rund 4,5 % je Umdrehungstempo.
constexpr double LAG = 0.007, SPRING = 1.0 / 0.0015, BEND = 0.045, BEND_MAX = 0.5;
constexpr double STILL = 0.04;                  // langsamer gilt der losgelassene Teller als stehend
constexpr double FREE = 40 / JOG_TICKS * JOG_TURN;      // so weit muss er bei Pause ohne Berührung gedreht sein
}

// ---- Jogteller ----
void Platter::push(double t, int32_t d, bool touch)
{
    unsigned w = w_.load(std::memory_order_relaxed);
    acc_ += d;
    s_[w % N].t.store(t, std::memory_order_relaxed);
    s_[w % N].n.store(acc_, std::memory_order_relaxed);
    w_.store(w + 1, std::memory_order_release);
    touch_.store(touch, std::memory_order_release);
}

double Platter::at(double t) const
{
    unsigned w = w_.load(std::memory_order_acquire);
    unsigned have = w < N / 2 ? w : N / 2;      // ältere Plätze könnte der Schreiber gerade überschreiben
    if (!have) return 0;
    double nt = 0, nn = 0;
    for (unsigned i = 1; i <= have; i++) {
        const S& s = s_[(w - i) % N];
        double st = s.t.load(std::memory_order_relaxed), sn = (double)s.n.load(std::memory_order_relaxed);
        if (st <= t || i == have) {
            double r = i == 1 || nt <= st || t <= st ? sn : sn + (nn - sn) * (t - st) / (nt - st);
            return r / JOG_TICKS * JOG_TURN;
        }
        nt = st; nn = sn;
    }
    return nn / JOG_TICKS * JOG_TURN;
}

// ---- Beatgrid ----
static size_t beat_at(const std::vector<GridBeat>& b, double t)
{
    size_t i = std::upper_bound(b.begin(), b.end(), t, [](double x, const GridBeat& y) { return x < y.t; }) - b.begin();
    return i ? i - 1 : 0;
}
double beat_index(const std::vector<GridBeat>& b, double t)
{
    if (b.empty()) return t * 2;
    size_t i = beat_at(b, t);
    double f = (t - b[i].t) / b[i].per;
    return (double)i + (i + 1 < b.size() && f > 0.9999 ? 0.9999 : f);
}
double beat_time(const std::vector<GridBeat>& b, double x)
{
    if (b.empty()) return x / 2;
    size_t i = x < 0 ? 0 : std::min((size_t)x, b.size() - 1);
    return b[i].t + (x - (double)i) * b[i].per;
}
double beat_len(const std::vector<GridBeat>& b, double t) { return b.empty() ? 0.5 : b[beat_at(b, t)].per; }

double Deck::snap(double t, double g) const
{
    if (!quant_ || tr_->beats.empty()) return t;
    return beat_time(tr_->beats, floor(beat_index(tr_->beats, t) / g + 0.5) * g);
}
void Deck::leave_loop(double t) { if (lon_ && (t < lin_ - 1e-4 || t >= lout_)) lon_ = false; }
void Deck::fit_loop(double now)
{
    double len = lout_ - lin_;
    if (lon_ && now >= lout_ && len > 1e-3) jump(lin_ + fmod(now - lin_, len));
}

double Deck::beat_now() const { return tr_ && play_ && mode_ == RUN && !tr_->beats.empty() ? std::max(0.0, beat_index(tr_->beats, p_ / tr_->audio->sr)) : -1; }

// ---- Master Tempo ----
double Deck::st_ahead(double q, double way) const
{
    const double sr = tr_->audio->sr, lin = lin_ * sr, lout = lout_ * sr, len = lout - lin;
    double e = q + dir_ * way;
    if (lon_ && len > 1) {
        if (dir_ > 0 && q < lout && e >= lout) e = lin + fmod(e - lin, len);
        if (dir_ < 0 && q >= lin && e < lin) e = lout - fmod(lout - e, len);
    }
    return e;
}
void Deck::st_feed(int n, double step, bool rough)
{
    const Audio& a = *tr_->audio;
    const int64_t have = a.ready.load(std::memory_order_acquire);
    const double sr = a.sr, lin = lin_ * sr, lout = lout_ * sr;
    for (int i = 0; i < n; i++) {
        float* o = &st_in_[i * 2];
        if (step == 1) {                        // Werte der Datei direkt übernehmen
            int64_t k = (int64_t)floor(st_q_ + 0.5);
            if (k >= 0 && k < have) { o[0] = a.pcm[k * 2]; o[1] = a.pcm[k * 2 + 1]; } else o[0] = o[1] = 0;
        } else if (rough) {                     // Vorgeschichte: hört man nicht, einfach gerade verbinden
            const double k = floor(st_q_), f = st_q_ - k;
            const int64_t j = (int64_t)k;
            for (int c = 0; c < 2; c++) o[c] = j >= 0 && j + 1 < have ? (float)(a.pcm[j * 2 + c] * (1 - f) + a.pcm[j * 2 + 2 + c] * f) : 0;
        } else read(st_q_, step, o);
        double was = st_q_;
        st_q_ += dir_ * step;
        if (lon_ && dir_ > 0 && was < lout && st_q_ >= lout) st_q_ += lin - lout;
        if (lon_ && dir_ < 0 && was >= lin && st_q_ < lin) st_q_ += lout - lin;
    }
    st_way_ += n * step;
}
// Rechnet n Frames nach st_out_. p_ und v_ gelten für den Anfang des Stücks.
// Die Tonhöhe entsteht beim Lesen (Schrittweite step), der Strecker gleicht nur die Dauer aus. Das klingt sauberer als seine eigene Tonhöhenverschiebung.
void Deck::st_block(int n, bool want, double conv)
{
    const double speed = clampv(fabs(v_), 0.05, 2.5), kf = pow(2.0, key_ / 12.0) * (mt_ ? 1 : speed);
    const double step = conv * kf, rate = speed / kf;       // rate = Eingabe je Ausgabe
    const double lead = st_.lat_in() * step + st_.lat_out() * speed * conv;
    const int dir = v_ < 0 ? -1 : 1;
    if (want && (!st_on_ || dir != dir_ || fabs(st_ahead(p_, st_way_) - st_q_) > 3)) {
        if (st_on_ && w_ > 0.5f) {              // der bisherige Ton klingt kurz aus
            bool l = lon_; lon_ = false;
            int m = (int)(TAIL * rate);
            st_feed(m, step);
            st_.run(st_in_.data(), m, tail_, TAIL);
            lon_ = l;
            tail_n_ = 0;
            st_on_ = false;
            w_ = 0;
            st_wait_ = 256;
        }
        // Neu ansetzen kostet Rechenzeit. Damit kein Puffer zu spät kommt, beginnt es erst einen Puffer nach dem Ausklingen,
        // und der Strecker läuft über rund 60 ms verteilt warm.
        if (st_wait_ > 0) { st_wait_ -= n; return; }
        dir_ = dir;
        st_on_ = true;
        w_ = 0;
        st_x_ = st_.block();
        const int h = st_.history();
        const double from = step == 1 ? floor(p_ + 0.5) : p_, short_ = st_x_ * speed * conv;
        const double q = st_ahead(from, lead - short_);
        const bool l = lon_;
        lon_ = false;
        st_q_ = q - dir_ * h * step;
        st_feed(h, step, true);
        lon_ = l;
        st_.start(st_in_.data(), h, rate);
        st_q_ = q;
        st_way_ = lead - short_ + (from - p_) * dir_;
    }
    if (!st_on_) return;
    // so viel nachlegen, wie das Deck gleich verbraucht; nach Tempoänderungen den Vorlauf allmählich angleichen
    const int extra = std::min((int)EXTRA, st_x_);
    st_x_ -= extra;
    const double use = n * fabs(v_) * conv, goal = lead - st_x_ * speed * conv, usual = (n + extra) * rate;
    const int m = clampv((int)floor((goal + use - st_way_) / step + 0.5), (int)(usual * 0.7), (int)(usual * 1.3) + 1);
    st_feed(m, step);
    st_way_ -= use;
    st_.run(st_in_.data(), m, st_out_, n + extra);
    if (extra) memmove(st_out_, st_out_ + extra * 2, n * 2 * sizeof(float));
}

// ---- Befehle ----
Deck::Deck(double rate) : st_(rate), st_in_(ST_IN * 2), fs_(rate)
{
    for (auto& h : hot) h = -1;
    for (auto& h : hot_end) h = -1;
    for (auto& t : trash_) t = nullptr;
}

void Deck::send(Op op, double val, DeckTrack* t)
{
    std::lock_guard<std::mutex> l(qm_);
    unsigned w = qw_.load(std::memory_order_relaxed);
    if (w - qr_.load(std::memory_order_acquire) >= Q) { delete t; return; }
    q_[w % Q] = {op, val, t};
    qw_.store(w + 1, std::memory_order_release);
}

void Deck::collect() { for (auto& t : trash_) delete t.exchange(nullptr); }
void Deck::drop(DeckTrack* t)
{
    if (!t) return;
    for (auto& s : trash_) { DeckTrack* e = nullptr; if (s.compare_exchange_strong(e, t)) return; }
}

void Deck::jump(double sec)
{
    if (g_ >= old_g_) { old_p_ = p_; old_v_ = v_; old_g_ = g_; }       // zwei Sprünge kurz hintereinander: der lautere Lesekopf klingt aus
    if (w_ >= 1) old_g_ = 0;                    // zu hören war der Strecker, der klingt für sich aus
    g_ = 0;
    p_ = sec * (tr_ ? tr_->audio->sr : fs_);
    if (!was_touch_) mode_ = RUN;               // Hand auf dem Teller: Scratch geht an der neuen Stelle weiter
}

void Deck::apply(const Cmd& c)
{
    if (c.op == LOAD || c.op == EJECT) {
        // der alte Track ist hier schon ausgeblendet; am Tellerstand ändert Laden nichts
        drop(tr_);
        tr_ = c.t; play_ = prev_ = hotprev_ = false; mode_ = RUN; v_ = 0; g_ = old_g_ = 0; p_ = 0; hot_i_ = -1; st_on_ = false; st_wait_ = 0; w_ = ge_ = 0; tail_n_ = TAIL; key_ = 0;
        lon_ = rev_ = srev_ = shot_ = dev_ = false; lin_ = lout_ = -1;
        if (tr_) {
            p_ = tr_->cue * tr_->audio->sr;
            for (int i = 0; i < HOTS; i++) { hot[i] = tr_->hot[i]; hot_end[i] = tr_->hot_out[i]; }
        } else for (auto& h : hot) h = -1;
        id = tr_ ? tr_->id : 0; dur = tr_ ? tr_->dur : 0; cue = tr_ ? tr_->cue : 0; loaded = tr_ != nullptr;
        return;
    }
    switch (c.op) {                             // gehen auch ohne Track
    case SLIP: slip_ = !slip_; return;
    case QUANTIZE: quant_ = !quant_; return;
    case VINYL: vinyl_ = !vinyl_; return;
    case MASTER_TEMPO: mt_ = !mt_; return;
    case KEY: key_ = clampv((int)c.val, -12, 12); return;
    default: break;
    }
    if (!tr_) return;
    double sr = tr_->audio->sr, now = p_ / sr;
    int h = (int)c.val;
    switch (c.op) {
    case PLAY:
        if (prev_ || hotprev_) { prev_ = hotprev_ = false; play_ = true; }     // aus dem Vorhören weiterlaufen
        else play_ = !play_ && now < tr_->dur;
        break;
    case STOP: play_ = prev_ = hotprev_ = false; break;
    case CUE_DOWN:
        if (play_) { play_ = false; prev_ = hotprev_ = rev_ = srev_ = false; leave_loop(tr_->cue); jump(tr_->cue); v_ = 0; }
        else if (fabs(now - tr_->cue) < 0.0015) prev_ = true;
        else { tr_->cue = clampv(snap(now), 0.0, tr_->dur); jump(tr_->cue); cue = tr_->cue; }
        break;
    case CUE_UP:
        if (prev_) { prev_ = false; jump(tr_->cue); v_ = 0; }
        break;
    case CUE_CALL:                              // gespeicherter Cue: dorthin und warten, CUE und PLAY gehen von da aus
        play_ = prev_ = hotprev_ = rev_ = srev_ = false;
        tr_->cue = clampv(c.val, 0.0, tr_->dur); leave_loop(tr_->cue); jump(tr_->cue); cue = tr_->cue; v_ = 0;
        break;
    case HOT_DOWN:
        if (h < 0 || h >= HOTS) break;
        if (hot[h] < 0) {
            hot_end[h] = tr_->hot_out[h] = lon_ ? lout_ : -1;            // im Loop gedrückt: der Hot Cue merkt sich den Loop
            hot[h] = lon_ ? lin_ : clampv(snap(now), 0.0, tr_->dur);
            break;
        }
        {
            double to = hot[h];
            if (!play_) { hotprev_ = true; hot_i_ = h; prev_ = false; }
            else {
                if (slip_ && !dev_) { dev_ = true; sp_ = p_; }
                shot_ = slip_; hot_i_ = h;
                if (quant_ && !tr_->beats.empty()) {        // im Takt bleiben: gleicher Abstand zum Schlag wie vor dem Sprung
                    double i = beat_index(tr_->beats, now), f = i - floor(i + 0.5);
                    to = std::max(0.0, to + f * beat_len(tr_->beats, to));
                }
            }
            if (tr_->hot_out[h] > hot[h]) { lin_ = hot[h]; lout_ = tr_->hot_out[h]; lon_ = true; }
            else leave_loop(to);
            jump(to);
        }
        break;
    case HOT_UP:
        if (hot_i_ == h) shot_ = false;         // SLIP: Pad loslassen kehrt zurück
        // bei Pause spielt der Hot Cue nur, solange das Pad gehalten wird
        if (hotprev_ && hot_i_ == h) { hotprev_ = false; jump(hot[h] >= 0 ? hot[h].load() : now); v_ = 0; }
        break;
    case HOT_CLEAR: if (h >= 0 && h < HOTS) hot[h] = hot_end[h] = tr_->hot_out[h] = -1; break;
    case SEEK: leave_loop(c.val); jump(clampv(c.val, 0.0, tr_->dur)); break;
    case NUDGE: {
        double to = now + c.val;
        if (lon_ && to >= lout_) to -= lout_ - lin_;
        else if (lon_ && now >= lin_ && to < lin_) to += lout_ - lin_;
        jump(clampv(to, 0.0, tr_->dur));
        break;
    }
    case LOOP_IN: lin_ = std::max(0.0, snap(now)); lout_ = -1; lon_ = false; break;
    case LOOP_OUT:
        if (lin_ < 0 || lon_) break;
        lout_ = snap(now);
        if (lout_ <= lin_ + 0.005) { lout_ = -1; break; }
        lon_ = true;
        fit_loop(now);
        break;
    case LOOP_BEATS: {
        double len = c.val * beat_len(tr_->beats, now);
        if (lon_ && fabs(lout_ - lin_ - len) < 1e-3) { lon_ = false; break; }          // gleiche Länge noch einmal: Loop aus
        if (!lon_) lin_ = std::max(0.0, snap(now, c.val < 1 ? c.val : 1));
        lout_ = lin_ + len;
        lon_ = true;
        fit_loop(now);
        break;
    }
    case LOOP_EXIT: lon_ = false; break;
    case RELOOP:
        if (lon_) lon_ = false;
        else if (lout_ > lin_) { lon_ = true; if (now < lin_ || now >= lout_) jump(lin_); }
        break;
    case LOOP_HALF: case LOOP_DOUBLE:
        if (lout_ > lin_) {
            double len = (lout_ - lin_) * (c.op == LOOP_HALF ? 0.5 : 2);
            if (len > 0.010 && len < 600) { lout_ = lin_ + len; fit_loop(now); }
        }
        break;
    case BEAT_JUMP: {
        double to = clampv(beat_time(tr_->beats, beat_index(tr_->beats, now) + c.val), 0.0, tr_->dur);
        if (lon_ && lin_ + to - now >= 0) { lin_ += to - now; lout_ += to - now; }      // der Loop wandert mit
        jump(to);
        break;
    }
    case REVERSE: rev_ = !rev_; break;
    case SLIP_REVERSE: srev_ = c.val > 0; break;
    default: break;
    }
}

// ---- Lesen ----
void Deck::read(double p, double step, float* o) const
{
    const Audio& a = *tr_->audio;
    const int64_t n = a.ready.load(std::memory_order_acquire);
    step = fabs(step);
    double inv = step > 1 ? 1 / (step < 8 ? step : 8) : 1;
    int64_t c = (int64_t)floor(p);
    int w = (int)(HALF / inv);
    float l = 0, r = 0;
    if (c + w < 0 || c - w >= n) { o[0] = o[1] = 0; return; }
    int64_t lo = c - w + 1 < 0 ? 0 : c - w + 1, hi = c + w >= n ? n - 1 : c + w;
    const float* s = a.pcm + lo * 2;
    double x = ((double)lo - p) * inv * RES, dx = inv * RES;
    for (int64_t i = lo; i <= hi; i++, s += 2, x += dx) {
        double y = x < 0 ? -x : x;
        int k = (int)y;
        if (k >= HALF * RES) continue;
        float h = K.t[k] + (K.t[k + 1] - K.t[k]) * (float)(y - k);
        l += s[0] * h; r += s[1] * h;
    }
    o[0] = l * (float)inv; o[1] = r * (float)inv;
}

// ---- Wiedergabe ----
void Deck::render(float* out, int n, double t0)
{
    unsigned r = qr_.load(std::memory_order_relaxed), w = qw_.load(std::memory_order_acquire);
    fade_ = false;
    for (; r != w; r++) {
        const Cmd& c = q_[r % Q];
        if ((c.op == LOAD || c.op == EJECT) && tr_ && (g_ > 1e-3f || old_g_ > 1e-3f)) { fade_ = true; break; }     // erst ausblenden, rund 8 ms
        apply(c);
    }
    qr_.store(r, std::memory_order_release);
    if (!tr_) {
        memset(out, 0, sizeof(float) * 2 * n);
        last_at_ = platter.at(t0 - LAG); vp_ = 0; was_touch_ = platter.touched();
        playing = scratching = cueing = false; speed = 0; publish(0, t0);
        loop_on = slipping = reverse = false; loop_in = loop_out = -1; slip = slip_; quantize = quant_; vinyl = vinyl_; master_tempo = mt_; key = key_;
        return;
    }
    const double sr = tr_->audio->sr, conv = sr / fs_, dt = 1 / fs_, tp = tempo.load() * bend.load();
    const bool touch = platter.touched() && vinyl_;
    const float gk = (float)(1 - exp(-dt / 0.0012));
    const double vk = 1 - exp(-dt / 0.0015);

    publish(p_ / sr, t0);
    for (int b = 0; b < n; b += SUB) {
        int m = n - b < SUB ? n - b : SUB;
        double from = last_at_, to = platter.at(t0 - LAG + (b + m) * dt), len = m * dt;
        last_at_ = to;
        vp_ += ((to - from) / len - vp_) * (1 - exp(-len / 0.010));
        const bool run = play_ || prev_ || hotprev_;

        // Teller übernehmen oder loslassen
        if (touch && !was_touch_) { if (mode_ == RUN) { mode_ = SCRATCH; x_ = from; xv_ = v_; } }
        else if (!touch && mode_ == RUN && !run) {
            // Pause, Rand gedreht: rekordbox folgt dem Teller 1:1, sobald er sich deutlich bewegt
            free_ = fabs(vp_) < STILL ? 0 : free_ + (to - from);
            if (fabs(free_) > FREE) { mode_ = SCRATCH; x_ = from; xv_ = vp_; free_ = 0; }
        }
        was_touch_ = touch;
        // Losgelassen folgt der Track dem Teller, bis er steht (Backspin) oder nach vorn höchstens Spieltempo hat
        if (!touch && mode_ == SCRATCH && (fabs(vp_) < STILL || (run && vp_ > 0 && vp_ <= tp))) { mode_ = RUN; free_ = 0; }

        // SLIP: solange der Track abseits läuft, zählt sp_ unhörbar weiter; danach geht es dort weiter
        const bool back = rev_ || srev_, off = play_ && ((slip_ && (mode_ == SCRATCH || lon_ || rev_ || shot_)) || srev_);
        if (off && !dev_) { dev_ = true; sp_ = p_; }
        else if (!off && dev_) { dev_ = false; if (play_) { jump(sp_ / sr); if (mode_ == RUN) v_ = tp; } }
        if (dev_) sp_ += tp * conv * m;
        const double lin = lin_ * sr, lout = lout_ * sr;

        double goal = run ? (back ? -tp : tp) + clampv(BEND * vp_, -BEND_MAX, BEND_MAX) : 0;
        if (run && mode_ == RUN && fabs(vp_) < 0.01) goal = back ? -tp : tp;
        // MASTER TEMPO und KEY: nur beim normalen Lauf; am Teller und bei Originaltempo ohne Verschiebung liest das Deck direkt
        const bool lock = run && mode_ == RUN && !fade_ && fabs(goal) > 0.3 && fabs(goal) < 2.4 && (key_ || (mt_ && fabs(fabs(goal) - 1) > 1e-5));
        if (lock) hold_ = 0; else if (hold_ < 1 && run && mode_ == RUN && !fade_ && st_on_) hold_ += len;      // kurz weiterlaufen, sonst pendelt es beim Anschieben
        else hold_ = 9;
        const bool want = lock || (hold_ < 1 && fabs(goal) > 0.3);
        if (want) v_ = goal;                    // der Strecker braucht kein weiches Anlaufen
        if (want || (st_on_ && w_ > 1e-3f && !st_x_)) st_block(m, want, conv);
        else { st_on_ = false; w_ = 0; }
        for (int i = 0; i < m; i++) {
            float o[2] = {0, 0}, e[2];
            float gt;
            if (mode_ == SCRATCH) {
                double P = from + (to - from) * (i + 1) / m;
                xv_ += dt * (SPRING * SPRING * (P - x_) - 2 * SPRING * xv_);
                x_ += xv_ * dt;
                v_ = xv_;
                gt = (float)clampv(fabs(v_) * 12, 0.0, 1.0);
            } else {
                v_ += (goal - v_) * vk;
                gt = run ? 1.f : 0.f;
            }
            if (fade_) gt = 0;
            g_ += (gt - g_) * gk;
            double step = v_ * conv;
            ge_ += (gt - ge_) * gk;
            w_ += ((want && st_on_ && !st_x_ ? 1.f : 0.f) - w_) * gk;
            if (w_ > 0.9999f) w_ = 1;
            if (g_ > 1e-4f && w_ < 1) { read(p_, step, e); o[0] = e[0] * g_; o[1] = e[1] * g_; }
            p_ += step;
            if (old_g_ > 1e-3f) {
                if (w_ < 1) read(old_p_, old_v_ * conv, e); else e[0] = e[1] = 0;
                o[0] += e[0] * old_g_; o[1] += e[1] * old_g_;
                old_p_ += old_v_ * conv; old_g_ -= old_g_ * gk;      // ein- und ausblenden ergänzen sich zu 1
            }
            if (lon_ && ((p_ >= lout && p_ - step < lout) || (step < 0 && p_ < lin && p_ - step >= lin))) {
                if (w_ < 1) {
                    if (g_ >= old_g_) { old_p_ = p_; old_v_ = v_; old_g_ = g_; }
                    g_ = 0;
                }
                p_ += step > 0 ? lin - lout : lout - lin;
            }
            if (w_ > 0) for (int c = 0; c < 2; c++) o[c] += (st_out_[i * 2 + c] * ge_ - o[c]) * w_;
            if (tail_n_ < TAIL) {
                float f = (tail_n_ + 1) / (float)TAIL;
                for (int c = 0; c < 2; c++) o[c] = o[c] * f + tail_[tail_n_ * 2 + c] * ge_ * (1 - f);
                tail_n_++;
            }
            out[(b + i) * 2] = o[0]; out[(b + i) * 2 + 1] = o[1];
        }
        // Grenzen des Tracks
        if (p_ < 0 && v_ <= 0) p_ = 0;
        double end = tr_->audio->done ? (double)tr_->audio->ready.load() : tr_->dur * sr;
        if (p_ > end) { p_ = end; if (mode_ == RUN) play_ = prev_ = hotprev_ = false; }
    }
    playing = play_ || prev_ || hotprev_;
    cueing = prev_ || hotprev_;
    scratching = mode_ == SCRATCH;
    speed = v_;
    loop_on = lon_; loop_in = lin_; loop_out = lout_;
    slip = slip_; slipping = dev_; quantize = quant_; vinyl = vinyl_; reverse = rev_ || srev_; master_tempo = mt_; key = key_;
    at_cue = fabs(p_ / sr - tr_->cue) < 0.0015;
}
