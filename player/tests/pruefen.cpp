// Automatische Prüfungen ohne DDJ. Aufruf: pruefen kern | jog MITSCHNITTE STICK | stick ORDNER [TEIL VON | TITEL]
// MITSCHNITTE = Ordner mit *.bin aus tests/mitschnitt.py. Mitschnitte und Musik gehören nicht ins Repo.
#include "app/hotcues.h"
#include "app/link.h"
#include "library/hotcue_file.h"
#include "../src/ddj/leds.h"
#include <map>
#include <set>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <thread>
#include "core/mixer.h"
#include "ddj/handshake.h"
#include "ddj/jogscreen.h"
#include "ddj/leds.h"
#include "app/control.h"
#include "app/diagnose.h"
#include "ddj/joginfo.h"
#include "ddj/fxscreen.h"
#include "app/beatfx_ctl.h"
#include "library/library.h"

static int fails = 0;
static void check(bool ok, const char* what, double v = NAN, const char* unit = "")
{
    if (std::isnan(v)) printf("  %s  %s\n", ok ? "ok    " : "FEHLER", what);
    else printf("  %s  %s: %.4g %s\n", ok ? "ok    " : "FEHLER", what, v, unit);
    if (!ok) fails++;
}

static const double PI = 3.14159265358979323846, FS = 44100;
static std::shared_ptr<Audio> sine(double hz, double sec, double sr, float amp = 0.5f)
{
    auto a = std::make_shared<Audio>();
    a->cap = (int64_t)(sec * sr); a->sr = sr;
    a->pcm = (float*)malloc(sizeof(float) * 2 * a->cap);
    for (int64_t i = 0; i < a->cap; i++) a->pcm[i * 2] = a->pcm[i * 2 + 1] = amp * (float)sin(2 * PI * hz * i / sr);
    a->ready = a->cap; a->done = true;
    return a;
}
static DeckTrack* track(std::shared_ptr<Audio> a, double cue = 0)
{
    auto* t = new DeckTrack;
    t->audio = a; t->id = 1; t->dur = a->cap / a->sr; t->cue = cue;
    for (auto& h : t->hot) h = -1;
    return t;
}
static std::shared_ptr<Audio> kicks(double sec, double sr)       // kurze Schläge alle 0,5 s auf einem leisen Ton, um Lage und Schärfe zu messen
{
    auto a = sine(440, sec, sr, 0.02f);
    for (int64_t i = 0; i < a->ready; i++) { double t = fmod(i / sr, 0.5); float v = (float)(0.7 * exp(-t * 60) * sin(2 * PI * 1500 * t)); a->pcm[i * 2] += v; a->pcm[i * 2 + 1] += v; }
    return a;
}
struct Rig {                                    // Deck mit künstlicher Uhr und künstlichem Teller (1000 Berichte je Sekunde)
    Deck d{FS};
    double t = 100, next = 100, frac = 0;
    int block = 256;                            // Puffer des Treibers in Frames
    std::function<double(double)> speed = [](double) { return 0.0; };
    std::function<bool(double)> touch = [](double) { return false; };
    std::vector<float> out;
    void run(double sec)
    {
        for (int b = 0, n = (int)(sec * FS / block); b < n; b++) {
            while (next <= t) { frac += speed(next) * 0.001 / JOG_TURN * JOG_TICKS; int k = (int)floor(frac); frac -= k; d.platter.push(next, k, touch(next)); next += 0.001; }
            size_t o = out.size();
            out.resize(o + block * 2);
            d.render(&out[o], block, t);
            t += block / FS;
        }
    }
};
// Störabstand: Sinus der Frequenz f herausrechnen, Rest gegen Signal
static double snr(const std::vector<float>& x, size_t from, size_t n, double f)
{
    double cc = 0, ss = 0, cs = 0, xc = 0, xs = 0, xx = 0;
    for (size_t i = 0; i < n; i++) { double w = 2 * PI * f * i / FS, c = cos(w), s = sin(w), v = x[(from + i) * 2]; cc += c * c; ss += s * s; cs += c * s; xc += v * c; xs += v * s; xx += v * v; }
    double det = cc * ss - cs * cs, a = (xc * ss - xs * cs) / det, b = (xs * cc - xc * cs) / det, sig = a * xc + b * xs;
    return 10 * log10(sig / std::max(1e-30, xx - sig));
}

static void test_core()
{
    puts("Wiedergabe mit anderem Tempo");
    for (auto [hz, sr, rate] : {std::tuple{1000., 44100., 1.0}, {1000., 44100., 1.06}, {997., 44100., 0.94}, {10000., 44100., 1.031}, {15000., 44100., 0.97}, {1000., 48000., 1.0}, {1000., 44100., 1.6}}) {
        Rig r;
        r.d.send(Deck::MASTER_TEMPO); r.d.tempo = rate;
        r.d.send(Deck::LOAD, 0, track(sine(hz, 4, sr)));
        r.d.send(Deck::PLAY);
        r.run(1.5);
        double s = snr(r.out, 22050, 32768, hz * rate);
        char b[100];
        snprintf(b, sizeof b, "%.0f Hz, Datei %.0f, Tempo x%.3f, Störabstand", hz, sr, rate);
        check(s > 75, b, s, "dB");
    }
    puts("Scratch und Backspin bei jedem Puffer, den der Treiber anbietet");
    for (int n : {64, 128, 256, 441, 512, 1024, 2048}) {
        Rig r;                                  // Hand dreht gleichmäßig, 1000 Hz müssen ein sauberer Ton bleiben
        r.block = n;
        r.d.send(Deck::LOAD, 0, track(sine(1000, 12, 44100)));
        r.d.send(Deck::PLAY);
        r.run(3);
        r.touch = [](double) { return true; };
        r.speed = [](double) { return -1.0; };
        r.run(1.5);
        const double s = snr(r.out, r.out.size() / 2 - 40000, 32768, 1000);
        // Backspin: anreißen, loslassen, ausrollen. Springt der Ton dabei, zeigt das der größte Schritt zwischen zwei Frames
        r.touch = [](double t) { return t < 104.7; };
        r.speed = [](double t) { return t < 104.7 ? -4.0 : -4.0 * exp(-(t - 104.7) * 3); };
        const size_t from = r.out.size();
        r.run(1);
        double step = 0;
        for (size_t i = from + 2; i < r.out.size(); i += 2) step = std::max(step, (double)fabs(r.out[i] - r.out[i - 2]));
        char b[100];
        snprintf(b, sizeof b, "Puffer %d: Störabstand beim Scratch (größter Schritt beim Backspin %.2f)", n, step);
        check(s > 25 && step < 0.75, b, s, "dB");
    }
    {   // hohe Töne dürfen bei schnellem Vorlauf nicht als falsche Töne zurückkommen
        Rig r;
        r.d.send(Deck::MASTER_TEMPO); r.d.tempo = 2;
        r.d.send(Deck::LOAD, 0, track(sine(16000, 6, 44100)));
        r.d.send(Deck::PLAY);
        r.run(1);
        double p = 0;
        for (size_t i = 22050; i < 40000; i++) p = std::max(p, (double)fabsf(r.out[i * 2]));
        check(p < 0.005, "16 kHz bei doppeltem Tempo bleibt still, Spitze", p);
    }
    puts("Sinus-Sweep (Fremdtöne gegen Nutzton, 50 Hz bis 19 kHz)");
    for (double rate : {0.5, 0.94, 1.06, 1.5, 2.0, 4.0}) {
        double worst = 1e9, at = 0, leak = 0;
        for (double hz = 50; hz <= 19000; hz *= 1.19) {
            Rig r;
            r.d.send(Deck::MASTER_TEMPO); r.d.tempo = rate;
            r.d.send(Deck::LOAD, 0, track(sine(hz, 0.7 * rate + 0.3, 44100)));
            r.d.send(Deck::PLAY);
            r.run(0.55);
            const size_t from = 11025, n = 8192;
            double f = hz * rate;
            if (f < 19500) { double s = snr(r.out, from, n, f); if (s < worst) { worst = s; at = hz; } }
            else if (f > 25000) { double e = 0; for (size_t i = 0; i < n; i++) e += r.out[(from + i) * 2] * r.out[(from + i) * 2]; leak = std::max(leak, sqrt(2 * e / n) / 0.5); }
        }
        char b[120];
        snprintf(b, sizeof b, "Tempo x%.2f, schlechtester Störabstand (bei %.0f Hz)", rate, at);
        check(worst > 75, b, worst, "dB");
        if (leak > 0) check(20 * log10(leak) < -75, "      Töne über der Hörgrenze zurückgespiegelt", 20 * log10(leak), "dB");
    }
    puts("Position");
    {
        Rig r;
        r.d.send(Deck::LOAD, 0, track(sine(200, 60, 44100), 2.0));
        r.run(0.1);
        check(fabs(r.d.pos - 2) < 1e-6, "steht nach dem Laden am Cue");
        r.d.send(Deck::MASTER_TEMPO); r.d.tempo = 1.04;
        r.d.send(Deck::PLAY);
        r.run(20);
        double want = 2 + 20 * 1.04;
        check(fabs(r.d.pos - want) < 0.02, "nach 20 s bei +4 % richtig, Abweichung", (r.d.pos - want) * 1000, "ms");
        r.d.send(Deck::CUE_DOWN); r.run(0.05); r.d.send(Deck::CUE_UP); r.run(0.05);
        check(fabs(r.d.pos - 2) < 1e-6 && !r.d.playing, "CUE beim Spielen: zurück und Pause");
        r.d.send(Deck::CUE_DOWN); r.run(0.5);
        check(r.d.playing && r.d.pos > 2.4, "CUE halten spielt vor");
        r.d.send(Deck::CUE_UP); r.run(0.05);
        check(fabs(r.d.pos - 2) < 1e-6 && !r.d.playing, "CUE loslassen: zurück");
        r.d.send(Deck::CUE_DOWN); r.run(0.2); r.d.send(Deck::PLAY); r.d.send(Deck::CUE_UP); r.run(0.2);
        check(r.d.playing && r.d.pos > 2.3, "PLAY während CUE gehalten: läuft weiter");
        r.d.send(Deck::HOT_DOWN, 3); r.run(0.01);
        double h = r.d.hot[3];
        r.d.send(Deck::HOT_UP, 3); r.run(1); r.d.send(Deck::HOT_DOWN, 3); r.run(0.1);
        check(h > 2.3 && fabs(r.d.pos - h - 0.1 * 1.04) < 0.02, "Hot Cue setzen und anspringen");
        r.d.send(Deck::PLAY); r.run(0.1);
        r.d.send(Deck::CUE_DOWN); r.run(0.02);
        check(fabs(r.d.cue - r.d.pos) < 1e-3 && r.d.cue > 2.3, "CUE bei Pause setzt neuen Punkt");
        float m = 0, last = 0;
        for (size_t i = 1; i < r.out.size() / 2; i++) { m = std::max(m, fabsf(r.out[i * 2] - last)); last = r.out[i * 2]; }
        check(m < 0.06, "keine Knackser bei Sprung, Start und Stopp, größter Schritt", m);
    }
    {
        Rig r;                                  // Laden, während das Deck noch klingt
        r.d.send(Deck::LOAD, 0, track(sine(200, 20, 44100), 1)); r.d.send(Deck::PLAY); r.run(0.503);
        r.d.send(Deck::LOAD, 0, track(sine(200, 20, 44100), 3)); r.run(0.1);
        float m = 0, last = 0;
        for (size_t i = 1; i < r.out.size() / 2; i++) { m = std::max(m, fabsf(r.out[i * 2] - last)); last = r.out[i * 2]; }
        check(m < 0.02 && fabs(r.d.pos - 3) < 1e-6 && !r.d.playing, "Laden blendet den alten Track aus, größter Schritt", m);
    }
    puts("Jogteller");
    {
        Rig r;
        r.d.send(Deck::LOAD, 0, track(sine(500, 60, 44100), 20));
        r.d.send(Deck::PLAY);
        r.run(1);
        r.touch = [](double t) { return t > 101 && t < 103; };
        r.speed = [](double t) { return t > 101 && t < 103 ? 3 * sin(2 * PI * 2 * (t - 101)) : 0; };     // 2 Hz hin und her, Spitze 3-fach
        r.run(0.1);
        std::vector<std::pair<double, double>> way;
        for (int i = 0; i < 300; i++) { r.run(256 / FS * 1.01); way.push_back({r.d.pos_t, r.d.pos}); }
        double worst = 1, lag = 0;
        for (double l = 0.004; l < 0.016; l += 0.0002) {
            auto hand = [&](double t) { return 3 / (2 * PI * 2) * (1 - cos(2 * PI * 2 * (t - l - 101))); };
            double w = 0;
            for (auto& [t, x] : way) w = std::max(w, fabs(x - way[0].second - hand(t) + hand(way[0].first)));
            if (w < worst) { worst = w; lag = l; }
        }
        check(worst < 0.001, "Scratch folgt der Hand (Spitze 3-faches Tempo), größte Abweichung", worst * 1000, "ms");
        check(lag < 0.012, "Verzug bis zur Tonberechnung", lag * 1000, "ms");
        r.run(103.05 - r.t);
        check(!r.d.scratching && r.d.playing, "nach dem Loslassen läuft der Track weiter");
        double a = r.d.pos; r.run(1);
        check(fabs(r.d.pos - a - 1) < 0.01, "und zwar mit normalem Tempo");
    }
    {   // Backspin: loslassen bei schnellem Rückwärtsschwung, der Teller läuft aus
        Rig r;
        r.d.send(Deck::LOAD, 0, track(sine(500, 60, 44100), 30));
        r.d.send(Deck::PLAY);
        r.touch = [](double t) { return t > 101 && t < 101.2; };
        r.speed = [](double t) { return t < 101 ? 0 : t < 101.2 ? -(t - 101) * 25 : t < 102.2 ? -5 * (102.2 - t) : 0; };
        r.run(1.6);
        check(r.d.scratching && r.d.speed < -2, "Backspin: Track läuft nach dem Loslassen rückwärts weiter, Tempo", r.d.speed);
        r.run(0.8);
        check(!r.d.scratching && fabs(r.d.speed - 1) < 0.01, "danach wieder Spieltempo", r.d.speed);
    }
    {
        Rig r;
        r.d.send(Deck::LOAD, 0, track(sine(500, 60, 44100), 10));
        r.d.send(Deck::PLAY);
        r.speed = [](double t) { return t > 101 ? 1.35 : 0; };
        r.run(2);
        check(r.d.speed > 1.04 && r.d.speed < 1.08, "Anschieben am Rand (rekordbox: 1,05 bis 1,07), Tempo", r.d.speed);
        r.speed = [](double) { return 0.0; };
        r.run(0.3);
        check(fabs(r.d.speed - 1) < 1e-4, "danach genau Spieltempo");
        r.d.send(Deck::PLAY); r.run(0.2);
        double a = r.d.pos;
        r.speed = [](double) { return -0.5; };
        r.run(1);
        check(r.d.pos < a - 0.4 && r.d.pos > a - 0.55, "Pause, Rand drehen: Position folgt dem Teller, Weg", (r.d.pos - a) * 1000, "ms");
    }
    puts("Loops, Slip, Quantize (Grid 140 BPM, erster Schlag bei 0,1 s)");
    {
        const double per = 60 / 140.0;
        auto grid = [&](DeckTrack* t) { for (int i = 0; i < 400; i++) t->beats.push_back({0.1 + i * per, per}); return t; };
        auto fresh = [&](double cue = 0.1) { auto r = std::make_unique<Rig>(); r->d.send(Deck::LOAD, 0, grid(track(sine(200, 170, 44100), cue))); r->d.send(Deck::PLAY); return r; };
        auto on_beat = [&](double t) { double x = (t - 0.1) / per; return fabs(x - floor(x + 0.5)) * per; };
        auto click = [](Rig& r) { float m = 0, l = 0; for (size_t i = 1; i < r.out.size() / 2; i++) { m = std::max(m, fabsf(r.out[i * 2] - l)); l = r.out[i * 2]; if (getenv("KNACK") && i > 9 && fabsf(r.out[i * 2] - r.out[i * 2 - 2]) > 0.05) printf("    bei %zu %.4f s: %.3f %.3f %.3f %.3f\n", i, i / FS, r.out[i * 2 - 4], r.out[i * 2 - 2], r.out[i * 2], r.out[i * 2 + 2]); } return m; };
        {
            auto r = fresh(); r->run(1.0);
            r->d.send(Deck::LOOP_BEATS, 4); r->run(0.02);
            check(on_beat(r->d.loop_in) < 1e-6 && fabs(r->d.loop_out - r->d.loop_in - 4 * per) < 1e-9, "4-Beat-Loop liegt auf dem Schlag");
            double in = r->d.loop_in, p0 = r->d.pos, t0 = r->d.pos_t; r->run(60);
            double x = fmod(p0 - in + (r->d.pos_t - t0), 4 * per) + in;
            check(fabs(x - r->d.pos) < 1e-4, "nach 35 Runden noch genau im Takt, Abweichung", (r->d.pos - x) * 1000, "ms");
            r->d.send(Deck::LOOP_HALF); r->d.send(Deck::LOOP_HALF); r->run(1); check(fabs(r->d.loop_out - in - per) < 1e-9 && r->d.pos < r->d.loop_out, "zweimal halbiert: 1 Schlag");
            r->d.send(Deck::LOOP_DOUBLE); r->run(0.1); check(fabs(r->d.loop_out - in - 2 * per) < 1e-9, "verdoppelt: 2 Schläge");
            r->d.send(Deck::LOOP_EXIT); r->run(2); check(!r->d.loop_on && r->d.pos > r->d.loop_out, "EXIT: Track läuft weiter");
            r->d.send(Deck::RELOOP); r->run(0.05); check(r->d.loop_on && r->d.pos < r->d.loop_out, "RELOOP springt zurück in den Loop");
            check(click(*r) < 0.03, "keine Knackser an den Loop-Grenzen, größter Schritt", click(*r));
        }
        {
            auto r = fresh(); r->run(1.03); r->d.send(Deck::LOOP_IN); r->run(1.7); r->d.send(Deck::LOOP_OUT); r->run(0.1);
            check(r->d.loop_on && on_beat(r->d.loop_in) < 1e-6 && on_beat(r->d.loop_out) < 1e-6, "LOOP IN und OUT rasten auf Schläge ein");
            r->d.send(Deck::BEAT_JUMP, 8); r->run(0.1); check(r->d.loop_on && r->d.pos >= r->d.loop_in && r->d.pos < r->d.loop_out && r->d.loop_in > 4, "Beat Jump nimmt den Loop mit");
            r->d.send(Deck::CUE_CALL, 7.25); r->run(0.5); bool c = !r->d.playing && !r->d.loop_on && fabs(r->d.pos - 7.25) < 1e-6 && fabs(r->d.cue - 7.25) < 1e-6;
            r->d.send(Deck::PLAY); r->run(1); check(c && r->d.playing && r->d.pos > 8, "CUE CALL: springt hin und wartet, PLAY geht von da weiter");
        }
        {
            auto r = fresh(); r->run(1.2); double p = r->d.pos, t = r->d.pos_t; r->d.send(Deck::BEAT_JUMP, 16); r->run(0.5);
            check(fabs(r->d.pos - p - (r->d.pos_t - t) - 16 * per) < 1e-6, "Beat Jump: genau 16 Schläge weiter");
            r->d.send(Deck::SEEK, 20); r->run(0.31); r->d.send(Deck::HOT_DOWN, 0); r->d.send(Deck::HOT_UP, 0); r->run(0.777);
            double a = r->d.pos, ta = r->d.pos_t; r->d.send(Deck::HOT_DOWN, 0); r->run(0.1);
            double f0 = (a + r->d.pos_t - ta - 0.1) / per, f1 = (r->d.pos - 0.1) / per; f0 -= floor(f0); f1 -= floor(f1);
            check(on_beat(r->d.hot[0]) < 1e-6 && fabs(f0 - f1) < 1e-4, "Hot Cue mit QUANTIZE bleibt im Takt");
        }
        {
            auto r = fresh(); r->d.send(Deck::SLIP); r->run(2); double p = r->d.pos, t = r->d.pos_t;
            r->d.send(Deck::LOOP_BEATS, 1); r->run(3); check(r->d.slipping && r->d.pos < p + 1, "SLIP mit Loop: Track bleibt hörbar im Loop");
            r->d.send(Deck::LOOP_EXIT); r->run(0.5); check(fabs(r->d.pos - p - (r->d.pos_t - t)) < 0.002, "danach dort, wo er ohne Loop wäre, Abweichung", (r->d.pos - p - (r->d.pos_t - t)) * 1000, "ms");
            r->d.send(Deck::SLIP); r->run(0.1); p = r->d.pos; t = r->d.pos_t;
            r->d.send(Deck::SLIP_REVERSE, 1); r->run(1); check(r->d.pos < p - 0.9, "SLIP REVERSE spielt rückwärts, Weg", (r->d.pos - p) * 1000, "ms");
            r->d.send(Deck::SLIP_REVERSE, 0); r->run(0.5); check(fabs(r->d.pos - p - (r->d.pos_t - t)) < 0.002, "losgelassen: weiter, als wäre nichts gewesen, Abweichung", (r->d.pos - p - (r->d.pos_t - t)) * 1000, "ms");
            r->d.send(Deck::SLIP); double T = r->t; r->touch = [T](double x) { return x > T + 0.1 && x < T + 0.8; }; r->speed = [T](double x) { return x > T + 0.1 && x < T + 0.8 ? -2.0 : 0.0; };
            r->run(1.5); check(!r->d.scratching && fabs(r->d.pos - p - (r->d.pos_t - t)) < 0.002, "SLIP mit Scratch: danach wieder am richtigen Platz, Abweichung", (r->d.pos - p - (r->d.pos_t - t)) * 1000, "ms");
            check(click(*r) < 0.08, "keine Knackser, größter Schritt", click(*r));
        }
    }
    puts("Mischpult");
    {
        Mixer m(44100);
        Deck a(FS), b(FS), c(FS), d(FS);
        Deck* dk[4] = {&a, &b, &c, &d};
        a.send(Deck::LOAD, 0, track(sine(1000, 30, 44100, 0.25f)));
        b.send(Deck::LOAD, 0, track(sine(3000, 30, 44100, 0.25f)));
        a.send(Deck::PLAY); b.send(Deck::PLAY);
        m.par.fader[0] = 1; m.par.cue[1] = 1; m.par.master = 40.f / 46; m.par.hp_level = 40.f / 46;
        std::vector<float> o(172 * 1024);
        auto run = [&] { for (size_t i = 0; i < o.size(); i += 1024) m.process(dk, &o[i], 256, 0); };
        auto lvl = [&](int ch, double f) { double x = 0, y = 0; int n = 16384; size_t s = o.size() / 4 - n; for (int i = 0; i < n; i++) { x += o[(s + i) * 4 + ch] * cos(2 * PI * f * i / FS); y += o[(s + i) * 4 + ch] * sin(2 * PI * f * i / FS); } return 20 * log10(std::max(1e-9, 2 * sqrt(x * x + y * y) / n) / 0.25); };
        run();
        check(fabs(lvl(0, 1000)) < 0.2, "Kanal 1 mit offenem Fader auf dem Master, Pegel", lvl(0, 1000), "dB");
        check(lvl(0, 3000) < -80, "Kanal 2 mit geschlossenem Fader nicht auf dem Master", lvl(0, 3000), "dB");
        check(fabs(lvl(2, 3000)) < 0.2 && lvl(2, 1000) < -80, "Vorhören: nur Kanal 2 im Kopfhörer", lvl(2, 3000), "dB");
        m.par.ch[0].mid = 0; run();
        check(lvl(0, 1000) < -12, "Mitten ganz zu: 1 kHz stark gedämpft", lvl(0, 1000), "dB");
        m.par.ch[0].mid = 0.5f; m.par.ch[0].color = 0.05f; run();
        check(lvl(0, 1000) < -40, "Filter links zugedreht: 1 kHz weg", lvl(0, 1000), "dB");
        m.par.ch[0].mid = 0.5f; m.par.ch[0].color = 0.5f; m.par.fader[0] = 0; run(); m.met.ch[0] = 0; run(); float aus = m.met.ch[0].exchange(0);
        m.par.meter_post = false; run(); float vor = m.met.ch[0].exchange(0); m.par.meter_post = true; m.par.fader[0] = 1;
        check(aus == 0 && vor > 0, "Kanalpegel: Fader zu ist aus, mit der Einstellung vor dem Fader läuft er weiter", vor);
        double t0 = now_s(); run(); double u = now_s() - t0;
        check(u < 0.1, "Rechenzeit für 1 s Ton mit 2 laufenden Decks", u * 100, "% eines Kerns");
    }
}
static void test_cpu()
{
    puts("Rechenzeit für vier Decks, je Puffer 256 Frames = 5,8 ms");
    for (int mode = 0; mode < 4; mode++) {
        auto m = std::make_unique<Mixer>(44100.f);
        std::unique_ptr<Deck> d[4];
        Deck* dk[4];
        for (int i = 0; i < 4; i++) {
            d[i] = std::make_unique<Deck>(FS); dk[i] = d[i].get();
            d[i]->send(Deck::LOAD, 0, track(sine(300 + 100 * i, 90, 44100, 0.2f), 40)); d[i]->send(Deck::PLAY); d[i]->tempo = 1.03 + i * 0.01;
            m->par.fader[i] = 1; m->par.cue[i] = 1; m->par.ch[i].hi = 0.7f; m->par.ch[i].low = 0.3f;
            if (mode) m->par.ch[i].color = 0.25f;
            if (mode == 3) d[i]->send(Deck::KEY, i - 2 ? i - 2 : 2);
        }
        std::vector<float> o(1024);
        std::vector<double> us;
        double t = 100, next = 100, frac = 0, after[12] = {};
        for (int b = 0; b < 5168; b++) {                // 30 s Musik
            while (mode == 2 && next <= t) { double v = 8 * sin(2 * PI * 3 * (next - 100)); frac += v * 0.001 / JOG_TURN * JOG_TICKS; int k = (int)floor(frac); frac -= k; for (auto& x : d) x->platter.push(next, k, true); next += 0.001; }
            if ((mode == 1 || mode == 3) && b % 40 == 0) for (auto& x : d) x->send(Deck::SEEK, 40 + b % 7);
            double a = now_s();
            m->process(dk, o.data(), 256, t);
            us.push_back((now_s() - a) * 1e6);
            if ((mode == 1 || mode == 3) && b > 40) { int k = b % 40; if (k < 12) after[k] += us.back() / 128; }
            t += 256 / FS;
        }
        if (mode == 1 || mode == 3) { printf("    Puffer nach dem Sprung, Mittel in µs:"); for (double x : after) printf(" %.0f", x); puts(""); }
        double sum = 0;
        for (double x : us) sum += x;
        std::sort(us.begin(), us.end());
        const char* nm[] = {"spielen, EQ", "dazu Filter und dauernd Sprünge", "alle vier scratchen bis 8-faches Tempo", "dauernd Sprünge mit verschobener Tonart"};
        char b[160];
        snprintf(b, sizeof b, "%s: Mittel %.0f µs, 99,9 %% unter %.0f µs, schlechtester", nm[mode], sum / us.size(), us[(size_t)(us.size() * 0.999)]);
        check(us[(size_t)(us.size() * 0.999)] < 2900, b, us.back(), "µs von 5805");
    }
}
static void test_stretch()
{
    puts("Master Tempo (Signalsmith Stretch)");
    {
        auto click = [](Rig& r, size_t from) { float m = 0; for (size_t i = from + 1; i < r.out.size() / 2; i++) m = std::max(m, fabsf(r.out[i * 2] - r.out[i * 2 - 2])); return m; };
        for (double sr : {44100., 48000.}) for (double tp : {0.94, 1.06, 1.3}) {
            Rig r; r.d.send(Deck::LOAD, 0, track(sine(440, 60, sr))); r.d.tempo = tp; r.d.send(Deck::PLAY); r.run(4);
            double s = snr(r.out, 44100 * 2, 65536, 440), p = r.d.pos, t = r.d.pos_t; r.run(2);
            check(s > 45 && fabs((r.d.pos - p) / (r.d.pos_t - t) - tp) < 1e-9, ("Tonhöhe bleibt 440 Hz bei Tempo " + std::to_string(tp).substr(0, 4) + ", Datei " + std::to_string((int)sr) + " Hz, Störabstand").c_str(), s, "dB");
        }
        for (auto [tp, key] : {std::pair{0.94, 0}, {1.06, 0}, {1.0, 3}, {1.06, -4}}) {        // liegt der gestreckte Ton genau da, wo das Deck die Position meldet?
            Rig r; r.d.send(Deck::LOAD, 0, track(kicks(60, 44100))); r.d.tempo = tp; r.d.send(Deck::KEY, key); r.d.send(Deck::PLAY); r.run(20);
            double worst = 0, pre = 0;
            for (int k = 4; k < 36; k++) {
                size_t c = (size_t)(k * 0.5 / tp * FS), a = c - 4410; double e = 0, x = 0, before = 0;
                for (size_t i = a; i < c + 4410; i++) { double v = r.out[i * 2]; v *= v; e += v; x += v * i; if (i + 220 < c) before += v; }
                worst = std::max(worst, fabs((x / e - c) / FS * 1000 - 8.3)); pre = std::max(pre, before / e);
            }
            check(worst < 2, "Schläge sitzen, Schwerpunkt höchstens daneben", worst, "ms"); printf("    Vorecho mehr als 5 ms vor dem Schlag: %.1f %% der Energie\n", pre * 100);
        }
        {
            Rig r; r.d.send(Deck::LOAD, 0, track(sine(220, 60, 44100))); r.d.tempo = 1.05; r.d.send(Deck::PLAY); r.run(2);
            size_t f = r.out.size() / 2; r.d.send(Deck::SEEK, 20.0013); r.run(0.6); r.d.send(Deck::LOOP_BEATS, 1); r.run(2.5); r.d.send(Deck::LOOP_EXIT); r.run(0.7); r.d.send(Deck::REVERSE); r.run(0.7); r.d.send(Deck::REVERSE); r.run(0.7);
            r.d.send(Deck::MASTER_TEMPO); r.run(0.5); r.d.send(Deck::MASTER_TEMPO); r.run(0.5); r.d.tempo = 1; r.run(1.5); r.d.tempo = 0.97; r.run(1); r.d.send(Deck::PLAY); r.run(0.3);
            float c = click(r, f); check(c < 0.05, "Sprung, Loop, Reverse, an und aus: keine Knackser, größter Schritt", c);
            float pk = 0; for (size_t i = f; i < r.out.size() / 2 - 13000; i += 441) { float m = 0; for (size_t k = i; k < i + 441; k++) m = std::max(m, fabsf(r.out[k * 2])); pk = i == f ? m : std::min(pk, m); }
            check(pk > 0.2, "dabei nie eine Lücke, leisester Abschnitt", pk);
        }
        {
            Rig r; r.d.send(Deck::LOAD, 0, track(sine(440, 60, 44100))); r.d.send(Deck::KEY, 2); r.d.send(Deck::PLAY); r.run(4);
            double s = -99, at = 0; for (double c = -30; c <= 30; c += 0.5) { double q = snr(r.out, 44100 * 2, 65536, 440 * pow(2, (2 + c / 100) / 12.)); if (q > s) { s = q; at = c; } } printf("    Abweichung von der Tonhöhe: %.1f Cent\n", at); check(s > 35 && fabs(at) < 3, "KEY +2 Halbtöne bei Originaltempo, Störabstand", s, "dB");
            r.d.send(Deck::KEY, 0); r.run(3); s = snr(r.out, r.out.size() / 2 - 66000, 65536, 440); check(s > 80, "KEY zurück auf 0: wieder der Originalton", s, "dB");
        }
    }
}
static void test_fx()
{
    puts("EQ (Pioneer: -26 bis +6 dB bei 20 Hz, 1 kHz, 20 kHz)");
    {
        static Strip st;
        auto resp = [&](float lo, float mid, float hi, double f) {
            strip_init(&st, (float)FS);
            StripParams p{0.5f, hi, mid, lo, 0.5f, 0.5f, -1};
            std::vector<float> b(44100 * 2);
            double e = 0; float pk;
            for (int i = 0; i < 44100; i++) b[i * 2] = b[i * 2 + 1] = 0.1f * (float)sin(2 * M_PI * f * i / FS);
            for (int i = 0; i < 44100; i += 256) strip_process(&st, &p, &b[i * 2], std::min(256, 44100 - i), 128, &pk);
            for (int i = 22050; i < 44100; i++) e += b[i * 2] * b[i * 2];
            return 10 * log10(e / 22050 / 0.005 + 1e-12);
        };
        double flat = 0;
        for (double f : {30., 100., 300., 1000., 3000., 10000.}) flat = std::max(flat, fabs(resp(.5f, .5f, .5f, f)));
        check(flat < 0.01, "Mitte: Klang unverändert, größte Abweichung", flat, "dB");
        printf("    LOW ganz links:  ");
        for (int f : {20, 50, 100, 200, 300, 500, 1000}) printf("%d Hz %.1f  ", f, resp(0, .5f, .5f, f));
        printf("\n    LOW halb links:  ");
        for (int f : {20, 50, 100, 200, 300, 500, 1000}) printf("%d Hz %.1f  ", f, resp(.25f, .5f, .5f, f));
        puts("");
        double a = resp(0, .5f, .5f, 20), b = resp(.5f, 0, .5f, 1000), c = resp(.5f, .5f, 0, 18000);
        check(fabs(a + 26) < 1 && fabs(b + 26) < 1 && fabs(c + 26) < 1, "ganz links: -26 dB in jedem Band, schlechtestes", std::max({a, b, c}), "dB");
        a = resp(1, .5f, .5f, 20); b = resp(.5f, 1, .5f, 1000); c = resp(.5f, .5f, 1, 18000);
        check(fabs(a - 6) < .5 && fabs(b - 6) < .5 && fabs(c - 6) < .5, "ganz rechts: +6 dB in jedem Band, kleinstes", std::min({a, b, c}), "dB");
        check(resp(0, .5f, .5f, 500) > -1.5 && resp(.5f, .5f, 0, 1000) > -2, "Nachbarbänder bleiben stehen");
    }
    puts("Beat FX");
    {
        static BeatFx fx;
        beatfx_init(&fx, (float)FS);
        const int N = 44100 * 4;
        std::vector<float> in(N * 2), x;
        for (int i = 0; i < N; i++) { double t = i / FS, b = fmod(t, 60 / 140.); in[i * 2] = in[i * 2 + 1] = (float)(0.4 * exp(-b * 18) * sin(2 * M_PI * 55 * b) + 0.15 * sin(2 * M_PI * 440 * t)); }
        bool off = true, sane = true, works = true, quiet = true;
        float top = 0; double slow = 0;
        for (int type = 0; type < FX_COUNT; type++) {
            FxParams p{type, 0, type == FX_REVERB ? 50.f : type == FX_PITCH ? -50.f : 1.f, 1.f};
            x = in;
            double beat = 0, db = 140 / 60. / FS, diff = 0, tail = 0; float pk = 0;
            auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i + 256 <= N; i += 256) {
                p.on = i > N / 4 && i < N / 2;
                if (i > N * 5 / 8) p.val = type == FX_PITCH ? 50.f : type == FX_REVERB ? 90.f : 0.25f;
                beatfx_process(&fx, &p, &x[i * 2], 256, 140, beat, db);
                beat += 256 * db;
            }
            slow = std::max(slow, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 4000 * 100);
            for (int i = 0; i < N * 2; i++) {
                float d = fabsf(x[i] - in[i]);
                if (!std::isfinite(x[i])) sane = false;
                pk = std::max(pk, fabsf(x[i]));
                if (i < N / 2 - 512 && d > 1e-6f) off = false;
                if (i > N * 1 / 2 && i < N) diff = std::max(diff, (double)d);
                if (i > N * 2 - 8820) tail = std::max(tail, (double)d);
            }
            top = std::max(top, pk);
            if (diff < 0.02) { works = false; printf("    Effekt %d ändert nichts\n", type); }
            if (tail > 0.06) { quiet = false; printf("    Effekt %d klingt 1,8 s nach dem Ausschalten noch mit %.3f\n", type, tail); }
        }
        // Wirkung über den Reglerweg: Unterschied zum Original, 1 = voll aufgedreht
        bool half = true, smooth = true;
        printf("    Wirkung bei 1/4, 1/2, 3/4:");
        for (int type = 0; type < FX_COUNT; type++) {
            double e[5] = {};
            for (int l = 0; l < 5; l++) {
                BeatFx* f = &fx; f->last = -1;
                FxParams p{type, 0, type == FX_REVERB ? 50.f : type == FX_PITCH ? -50.f : 0.5f, l / 4.f};
                x = in; double beat = 0, db = 140 / 60. / FS;
                for (int i = 0; i + 256 <= N; i += 256) { p.on = i > N / 4; beatfx_process(f, &p, &x[i * 2], 256, 140, beat, db); beat += 256 * db; }
                for (int i = N; i < N * 2 - 1024; i++) e[l] += (x[i] - in[i]) * (x[i] - in[i]);
                e[l] = sqrt(e[l]);
            }
            printf("  %d: %.0f %.0f %.0f", type, e[1] / e[4] * 100, e[2] / e[4] * 100, e[3] / e[4] * 100);
            half &= e[2] / e[4] > 0.5 && e[2] / e[4] < 0.85 && e[0] < 1e-3 * e[4];
        }
        puts(" %");
        for (int type : {(int)FX_TRANS, (int)FX_PITCH, (int)FX_ECHO, (int)FX_REVERB}) {        // Regler springt hin und her: darf nicht knacken
            fx.last = -1; FxParams p{type, 1, type == FX_PITCH ? 0.f : 16.f, 0.2f}; double beat = 9, w = 0; std::vector<float> y(N * 2);
            for (int i = 0; i < N; i++) y[i * 2] = y[i * 2 + 1] = (float)(0.3 * sin(2 * M_PI * 100 * i / FS));
            for (int i = 0; i + 256 <= N / 4; i += 256) { p.level = i / 256 % 2 ? 0.2f : 0.3f; beatfx_process(&fx, &p, &y[i * 2], 256, 140, beat, 1e-9); }
            for (int i = 4000; i < N / 4 - 600; i++) w = std::max(w, (double)fabsf(y[i * 2] - y[i * 2 - 2]));
            if (w > 0.03) { smooth = false; printf("    Effekt %d: Sprung %.3f beim Drehen\n", type, w); }
        }
        check(half, "LEVEL/DEPTH: links zu bleibt das Original, in der Mitte 50 bis 85 % der vollen Wirkung");
        check(smooth, "LEVEL/DEPTH drehen knackt nicht");
        // Hall: dicht statt einzelner Rückwürfe, richtige Länge, links und rechts verschieden
        static Reverb rv;
        reverb_init(&rv, 44100);
        std::vector<float> hl(44100 * 5), hr(hl.size());
        for (size_t i = 0; i < hl.size(); i++) reverb_run(&rv, i == 0, i == 0, &hl[i], &hr[i]);
        double s = 0, lr = 0, ll = 0, rr = 0, e = 0;
        int over = 0;
        for (int i = 3969; i < 4851; i++) s += hl[i] * hl[i];
        for (int i = 3969; i < 4851; i++) over += fabs(hl[i]) > sqrt(s / 882);
        for (size_t i = 0; i < hl.size(); i++) { lr += hl[i] * hr[i]; ll += hl[i] * hl[i]; rr += hr[i] * hr[i]; }
        int t5 = 0, t25 = 0;
        for (int i = (int)hl.size() - 1; i >= 0; i--) { e += hl[i] * hl[i]; if (!t25 && e > ll * 0.00316) t25 = i; if (!t5 && e > ll * 0.316) t5 = i; }
        double rt = 3.0 * (t25 - t5) / 44100, dicht = over / 882.0 / 0.3173;
        check(dicht > 0.6 && fabs(lr / sqrt(ll * rr)) < 0.2 && rt > 2 && rt < 2.8, "Hall: nach 100 ms dicht, breit, Nachhall bei 2,4 s", rt);
        check(off, "aus: Ton bleibt unverändert");
        check(works, "alle 14 Effekte wirken");
        check(sane && top < 2.5f, "alle stabil, höchste Spitze (Eingang 0,5)", top);
        check(quiet, "nach dem Ausschalten kommt der Track wieder sauber");
        check(slow < 6, "Rechenzeit, teuerster Effekt", slow, "% eines Kerns");
        auto body = [](const Bytes& m, int at, const Bytes& v) { return m.size() >= at + v.size() && std::equal(v.begin(), v.end(), m.begin() + at); };
        check(body(FxScreen::name_msg("REVERB"), 16, {0x24, 0x15, 0x32, 0x55, 0x48, 0x14, 0x21}) && body(FxScreen::name_msg("ECHO"), 16, {0x0A, 0x0D, 0x42, 0x74, 0x09}) && body(FxScreen::beat_msg("50%"), 11, {0x35, 0x60, 0x14, 0x01}) &&
              body(FxScreen::bpm_msg(120), 13, {0x02, 0x0E, 0x0E, 0x00}) && FxScreen::name_msg("ECHO").size() == 54, "Beat-FX-Display: gleiche Bytes wie rekordbox");
        Mixer mx((float)FS); FxControl c(mx);
        std::string all;
        for (int i = 0; i < 14; i++) { c.select(i); all += c.value() + " "; }
        check(all == "1 1 1 1 50% 1/2 +4 4 4 -50% 2 1 +4 +4 ", "Startwerte wie in rekordbox");
        c.select(12); c.beat(1); c.beat(1); check(c.value() == "+16", "BEAT-Tasten: MOBIUS SAW +4, +8, +16");
    }
    puts("Tonart-Nummern");
    const std::pair<const char*, int> K[] = {{"8A", 0x82}, {"12A", 0x8a}, {"7B", 0x8b}, {"7A", 0x8c}, {"9A", 0x90}, {"4A", 0x92}, {"11B", 0x93}, {"11A", 0x94}, {"6A", 0x96}, {"3A", 0x84}, {"9B", 0x8f}, {"Em", 0x90}, {"Am", 0x82}, {"F#m", 0x94}, {"C", 0x81}, {"", 0x80}};
    bool ok = true;
    for (auto& [k, v] : K) if (jog::key_code(k) != v) { ok = false; printf("    %s -> %02x statt %02x\n", k, jog::key_code(k), v); }
    check(ok, "gegen rekordbox");
    check(cue_color(0, 0, 0xc4, 0xff) == 8 && cue_color(0, 0xff, 0x5e, 0) == 0x26, "Farbnummern der Hot Cues");
    {
        const std::string f = (fs::temp_directory_path() / "pruefen-hotcues.txt").u8string(), song = "/Contents/Künstler/Lied – eins.mp3";
        std::error_code e;
        fs::remove(upath(f), e);
        { HotCues h(f); h.set("A", song, 0, {12.3456, -1}, {}); h.set("A", song, 3, {60, 64.5}, {1, -1}); h.set("A", song, 7, {-1, -1}, {90, 94}); }
        HotCues h(f);
        auto* m = h.of("A", song);
        check(m && m->size() == 3 && fabs(m->at(0).cue.in - 12.3456) < 1e-4 && m->at(0).cue.out < 0 && m->at(3).cue.out == 64.5 && m->at(3).was.in == 1 && m->at(7).cue.in < 0 && m->at(7).was.out == 94 && !h.of("A", "anderes"), "eigene Hot Cues überstehen einen Neustart, auch Loops und gelöschte");
        check(!h.of("B", song) && h.waiting("A") && !h.waiting("B") && h.on_load("B", song, std::array<HotCues::Cue, 8>{}.data()).empty(), "auf dem Stick eines anderen DJs gelten sie nicht, trotz gleichem Pfad");
        std::array<HotCues::Cue, 8> st{};       // so steht es jetzt auf dem Stick
        st[3] = {1, -1}; st[7] = {90, 94};
        auto o = h.on_load("A", song, st.data());
        check(o.size() == 3 && fabs(o[0].in - 12.3456) < 1e-4 && o[3].out == 64.5 && o[7].in < 0, "Stick unverändert: die eigenen gelten");
        o = h.on_load("A", song, std::array<HotCues::Cue, 8>{}.data(), nullptr, false);
        check(o.size() == 3 && h.of("A", song)->size() == 3, "Stick beim Lesen gezogen: nichts wird verworfen");
        std::vector<int> lost;
        st[0] = {12.346, -1}; st[3] = {70, -1};
        o = h.on_load("A", song, st.data(), &lost);
        check(o.size() == 1 && o.count(7) && lost == std::vector<int>{3} && h.of("A", song)->size() == 1, "in rekordbox geändert: der Stick gilt, gleiche sind erledigt");
        check(HotCues(f).of("A", song)->size() == 1, "auch nach einem Neustart");
        { std::ofstream x(upath(f), std::ios::binary); x << "1 5000.0 -1.0\t" << song << "\r\n2 6000.0 -1.0\t" << song << "\n3 -1.0 -1.0\t" << song << "\nMüll\n9 1 1\t/x\n1 1 1\t@A\n"; }
        HotCues alt(f);
        st = {}; st[0] = {33, -1}; st[2] = {44, -1};
        o = alt.on_load("B", song, st.data());
        check(o.size() == 1 && o[1].in == 6 && !alt.waiting("A") && !alt.waiting("B"), "Zeilen aus alten Versionen füllen nur leere Pads und werden nie geschrieben");
        alt.set("B", song, 1, {-1, -1}, {});
        check(alt.on_load("B", song, st.data()).empty() && HotCues(f).on_load("B", song, st.data()).empty(), "auf dem Pad gelöscht: auch die alte Zeile ist weg");
        fs::remove(upath(f), e);
        check(utf8("K\xc3\xbcnstler") == "K\xc3\xbcnstler" && utf8("K\xfcnstler") == "K\xc3\xbcnstler" && utf8("\xff\xc3") == "\xc3\xbf\xc3\x83" && utf8("\xed\xa0\x80") != "\xed\xa0\x80" && utf8("\xf0\x9f\x8e\xb5") == "\xf0\x9f\x8e\xb5", "kaputte Zeichen werden lesbar");
        bool thrown = false;
        try { for (const char* x : {"/Contents/\xe9\xff\x80.wav", "\xed\xa0\x80", "\xf8\x88", "\xc0\xaf"}) { std::string why; fs::path p = upath(x); decode_open(p, 10, why); (void)slurp(p); } } catch (const std::exception&) { thrown = true; }
        check(!thrown, "ein Pfad mit kaputten Zeichen wirft keine Ausnahme");
        std::string aac;
        decode_open(upath("/x/ein ganz normaler, etwas längerer Name.M4A"), 10, aac);
        check(aac.rfind("AAC", 0) == 0, "die Endung der Datei wird erkannt");
    }
    {
        auto at = [](int c) { return std::pair((c - 0x81) / 2 * 7 % 12, (c - 0x81) % 2); };
        bool good = true, names = jog::key_name(jog::key_shift(jog::key_code("8A"), 1)) == "3A" && jog::key_name(jog::key_code("Em")) == "9A";
        int far = 0;
        for (int a = 0x81; a <= 0x98; a++) {
            names &= jog::key_code(jog::key_name((uint8_t)a)) == a;
            for (int b = 0x81; b <= 0x98; b++) {
                int s = jog::key_match((uint8_t)a, (uint8_t)b);
                auto [x, m] = at(jog::key_shift((uint8_t)a, s)); auto [y, n] = at(b);
                int d = (x - y + 12) % 12;
                good &= d == 0 || d == 1 || d == 11; far = std::max(far, abs(s));
            }
        }
        check(names, "Tonarten verschieben und benennen");
        jog::Live l; l.loaded = true; bool same = true;             // Mitschnitt: 9A, dann +1 = 4A und +2 = 11A
        for (int i = 0; i < 3; i++) { l.shift = i; l.key = jog::key_shift(jog::key_code("9A"), i); Report r = jog::live(2, l); same &= r[60] == 0x90 + 2 * i && r[61] == 0x0d + i; }
        check(same, "verschobene Tonart auf dem Jog-Display wie im Mitschnitt");
        check(good && far <= 2, "KEY SYNC: jede Tonart passt danach zum Master, weiteste Verschiebung", far, "Halbtöne");
    }
    puts("Lampen gegen den Mitschnitt von rekordbox (Deck 1 leer, Deck 2 geladen und angehalten, Deck 3 spielt)");
    {
        std::map<int, int> L; std::map<int, std::set<int>> all;
        Leds leds([&](uint8_t s, uint8_t n, uint8_t v) { L[s << 8 | n] = v; all[s << 8 | n].insert(v); });
        std::vector<std::string> err;
        const Mapping mp = Mapping::load(upath(CONTROLLERS "/ddj-1000.txt"), err);
        leds.use(mp.lamps, mp.scale);
        DeckLeds d[4];
        for (auto& k : d) k.quantize = k.vinyl = k.master_tempo = true;
        d[1].loaded = true; d[2].loaded = d[2].playing = d[2].master = true;
        for (double t = 0; t < 4; t += 0.02) leds.update(t, d);
        const std::pair<int, int> REST[] = {{0x11, 0x7f}, {0x14, 0}, {0x17, 0x7f}, {0x1A, 0x7f}, {0x65, 0}, {0x21, 0x20}, {0x35, 0x7f}, {0x40, 0}, {0x4D, 0}, {0x50, 0}, {0x54, 0}, {0x58, 0}, {0x63, 0x20}, {0x6A, 0x20}, {0x6C, 0x20}, {0x6E, 0}, {0x74, 0x20}, {0x76, 0}};
        bool same = true;
        for (int i = 0; i < 3; i++) for (auto& [n, v] : REST) if (L[(0x90 + i) << 8 | n] != v) { same = false; printf("    %02x%02x = %02x statt %02x\n", 0x90 + i, n, L[(0x90 + i) << 8 | n], v); }
        const std::set<int> BLINK{0, 0x7f}, ON{0x7f}, OFF{0};
        check(same, "Ruhezustand aller Tasten");
        check(all[0x900B] == OFF && all[0x900C] == OFF && all[0x9010] == ON && all[0x9F00] == OFF, "leeres Deck: PLAY und CUE aus");
        check(all[0x910B] == BLINK && all[0x910C] == BLINK && all[0x9110] == BLINK && all[0x9F01] == ON, "geladen: PLAY, CUE und LOOP IN blinken");
        check(all[0x920B] == ON && all[0x920C] == ON && all[0x9210] == ON && all[0x925C] == ON, "spielt: PLAY, CUE und MASTER an");
        const int J[16] = {0x6a, 0x6a, 0x65, 0x65, 0x65, 0x65, 0x6a, 0x6a, 0x6a, 0x6a, 0x65, 0x65, 0x65, 0x65, 0x6a, 0x6a};
        bool pads = true;
        for (int i = 0; i < 16; i++) pads &= L[0x9720 | i] == J[i] && L[0x9760 | i] == (i < 8 ? 0x64 : 0x66) && L[0x9820 | i] == J[i] && L[0x9860 | i] == (i < 8 ? 0x64 : 0x66);
        check(pads, "Pad-Farben Beat Jump und Beat Loop, auch mit SHIFT");
        auto meter = [&](float v) { d[0].level = v; leds.update(4, d); return L[0xB002]; };
        const int stumm = meter(0), laut = meter(1), rot = meter(2.8184f);
        check(stumm == 0 && laut == 94 && rot == 116 && meter(8) == 127, "Pegel-LEDs: lauter Track 94, Trim ganz auf 116", rot);
    }
}

// ---- Belegung aus Dateien ----
static void test_mapping(const std::string& data)
{
    puts("Controller-Dateien");
    auto load = [](const char* f, int& n) { std::vector<std::string> e; Mapping m = Mapping::load(upath(std::string(CONTROLLERS) + "/" + f), e); n = (int)e.size(); for (auto& x : e) printf("    %s\n", x.c_str()); return m; };
    int e1, e2;
    Mapping ddj = load("ddj-1000.txt", e1), tpl = load("_template.txt", e2);
    check(!e1 && ddj.controls() > 500 && ddj.lamps.size() > 400 && ddj.missing().empty() && ddj.needed().empty(), "ddj-1000.txt ohne Fehler", ddj.controls(), "Bedienungen");
    check(e2 == 1 && !tpl.controls(), "die Vorlage enthält keine Belegung und kein Gerät");
    const std::string HEAD = "[device]\nname = T\nmidi = T\naudio = T\njog-steps = 6480\n[controls]\n";
    static const struct { const char *row, *want; } BAD[] = {
        {"90 0B plya 1", "unknown action \"plya\""}, {"90 0B play", "needs a deck"}, {"90 0B play 5", "is not a deck"}, {"90 0B play 1 7", "unexpected \"7\""}, {"80 0B play 1", "write the 9x message"}, {"E0 00 tempo 1", "only 9x"},
        {"90 GG play 1", "\"gg\" is not a number"}, {"90 0B", "expected"}, {"90-91 0B play 1-3", "3 decks do not match 2"}, {"90 00-07 hot-cue 1 1-4", "4 values do not match 8"}, {"90 00 hot-cue 1 9", "\"9\" is not"}, {"90 10 beat-loop 1 1/0", "part of a beat"},
        {"90 00 tempo 1", "needs a knob"}, {"B0 70+20 tempo 1", "above 7F"}, {"90 05-01 play 1", "runs backwards"}, {"90 01 play 1\n90 01 cue 1", "already used in line 7"}, {"[lamp]", "unknown section"}, {"[device]\nusb = 12", "expected two numbers"},
        {"[device]\nunlock = magic", "there is no code for \"magic\""}, {"[device]\nlevel-scale = 0:10 -3:20", "have to rise"}, {"B0 00+20 tempo 1 back-7F", "one message"}, {"90 01 switch-deck 1", "needs left or right"}, {"90 01 show-deck left", "needs a deck from 1 to 4"}, {"[lamps]\n90 01 always", "needs a value"}, {"[lamps]\n90 01 play 1\n90 01 cue 1", "used twice"}, {"[lamps]\n90 01-02 always on=1,2,3", "3 lamp values"}, {"90 , play 1", "is not"}, {"90 1- play 1", "is not"}, {"- - play -", "is not"}};
    int good = 0, all = 0;
    for (auto& b : BAD) {
        std::vector<std::string> e;
        Mapping::parse(HEAD + b.row, "t.txt", e);
        const int line = 7 + (int)std::count(b.row, b.row + strlen(b.row), '\n');
        const bool ok = e.size() == 1 && e[0].find(b.want) != std::string::npos && e[0].rfind("t.txt, line " + std::to_string(line) + ": ", 0) == 0;
        if (!ok) printf("    %s -> %s\n", b.row, e.empty() ? "kein Fehler" : e[0].c_str());
        good += ok; all++;
    }
    check(good == all, "Fehler nennen Zeile und Grund", good);
    {
        Bytes f = slurp(upath(CONTROLLERS "/ddj-1000.txt"));            // zufällig beschädigte Dateien dürfen nichts abstürzen lassen
        uint32_t s = 5; auto r = [&](size_t n) { s = s * 1664525u + 1013904223u; return (size_t)(s >> 8) % n; };
        size_t n = 0;
        for (int i = 0; i < 400; i++) { std::string t(f.begin(), f.end()); for (int k = 0; k < 30; k++) t[r(t.size())] = (char)r(256); t.resize(r(t.size())); std::vector<std::string> e; Mapping::parse(t, "t", e); n += e.size(); }
        check(n > 0, "400 beschädigte Dateien: nur Meldungen, kein Absturz", (double)n);
    }
    {
        std::vector<std::string> e;
        Player p(FS, data); Control c(p);
        Mapping m = Mapping::parse(HEAD + "B0 10 fader 1\nB0 11 trim 1 reversed\nB0 12 crossfader reversed\nB0 22 jog-turn 1 back-3F\nB1 22 jog-turn 2\n90 36 jog-touch 1\n91 03 show-deck 4\n", "t", e);
        c.use(&m);
        auto& x = p.mix.par;
        c.midi(0xB0, 0x10, 0); bool ok = x.fader[0] == 0; c.midi(0xB0, 0x10, 64); ok &= x.fader[0] == 0.5f; c.midi(0xB0, 0x10, 127); ok &= x.fader[0] == 1;
        c.midi(0xB0, 0x11, 0); ok &= x.ch[0].trim == 1; c.midi(0xB0, 0x12, 127); ok &= x.xfader == 0;
        check(e.empty() && ok, "Regler mit 7 Bit, auch umgekehrt");
        for (int i = 0; i < 100; i++) { c.midi(0xB0, 0x22, 0x40 + 33); c.midi(0xB1, 0x22, 0x7F); }
        const double a = p.deck[0]->platter.at(now_s() + 1), b = p.deck[1]->platter.at(now_s() + 1);
        check(fabs(a - 3300 / 6480.0 * JOG_TURN) < 1e-9 && fabs(b + 100 / 6480.0 * JOG_TURN) < 1e-9, "Jogteller über MIDI: beide Zählweisen, eigene Schritte je Umdrehung", a, "s Musik");
        c.midi(0x90, 0x36, 0x7F); ok = p.deck[0]->platter.touched(); c.midi(0xB0, 0x22, 0x41); ok &= p.deck[0]->platter.touched(); c.midi(0x90, 0x36, 0); ok &= !p.deck[0]->platter.touched();
        c.midi(0x91, 0x03, 0x7F); ok &= p.layer(0) == 0 && p.layer(1) == 3;
        p.set_layer(1, 1);
        uint8_t h[64] = {0, 0x20, 0x0F}; c.hid(h, 64, now_s()); ok &= !p.deck[0]->platter.touched();
        check(ok, "Berührung über MIDI, Deck wählen, HID bleibt ohne jog-wheels aus");

        m = Mapping::load(upath(CONTROLLERS "/ddj-flx10.txt"), e); c.use(&m);      // so aufgenommen: 7F beim Einschalten, 00 erst beim Ausschalten oder Wechseln
        c.midi(0x96, 5, 0x7F); ok = e.empty() && x.ch[0].cfx_type == CFX_FILTER; c.midi(0x96, 5, 0); c.midi(0x96, 4, 0x7F); ok &= x.ch[0].cfx_type == CFX_NOISE; c.midi(0x96, 4, 0); ok &= x.ch[0].cfx_type == -1;
        check(ok, "Color FX am DDJ-FLX10: ein Druck an, ein Druck aus");
        p.fx.on(false); c.midi(0x94, 0x46, 0x7F); ok = p.fx.is_on(); c.midi(0x94, 0x47, 0x7F); c.midi(0x94, 0x47, 0); ok &= p.fx.is_on(); c.midi(0x94, 0x46, 0); ok &= !p.fx.is_on();
        check(ok, "Beat FX am DDJ-FLX10: das Gerät meldet den Zustand");

        // ein einfaches Gerät: zwei Seiten für vier Decks, SHIFT als eigene Taste, Endlosregler, Beat FX auf den Pads
        m = Mapping::parse(HEAD + "90 3F shift\n90 48 switch-deck left\n90 54 headphones left\n90 36 jog-touch left\nB0 13 fader left\nB0 04 trim left back-41\nB0 07 high left back-3F reversed\nB0 08 low left back-7F\n"
                           "shift B0 13 fx-level\nshift 90 54 headphones 4\nshift 90 36 fx-on\n97 00 fx-toggle\n97 01-02 fx-next -1,1\n97 03-04 fx-level-step -1,1\n97 05 fx-target 2\n97 06 color-fx-select noise\nshift 97 01-02 fx-beat -1,1\n", "t", e);
        for (auto& w : e) printf("    %s\n", w.c_str());
        p.set_layer(0, 0); c.use(&m);
        auto tap = [&](int s, int n) { c.midi((uint8_t)s, (uint8_t)n, 0x7F); c.midi((uint8_t)s, (uint8_t)n, 0); };
        c.midi(0xB0, 0x04, 0x41); c.midi(0xB0, 0x04, 0x42); c.midi(0xB0, 0x04, 0x01); ok = fabs(x.ch[0].trim - (0.5f - 2 / 128.f)) < 1e-6;
        c.midi(0xB0, 0x07, 0x44); ok &= fabs(x.ch[0].hi - (0.5f - 4 / 128.f)) < 1e-6;
        c.midi(0xB0, 0x08, 0x7E); ok &= fabs(x.ch[0].low - (0.5f - 2 / 128.f)) < 1e-6;
        for (int i = 0; i < 300; i++) c.midi(0xB0, 0x08, 0x01);
        ok &= x.ch[0].low == 1;
        check(e.empty() && ok, "Endlosregler: drei Zählweisen, umkehrbar, mit Anschlag");
        tap(0x90, 0x54); ok = x.cue[0] == 1; tap(0x90, 0x48); ok &= p.layer(0) == 2; tap(0x90, 0x54); ok &= x.cue[2] == 1 && x.cue[0] == 1;
        c.midi(0xB0, 0x13, 127); ok &= x.fader[2] == 1;
        c.midi(0x90, 0x36, 0x7F); c.midi(0x90, 0x48, 0x7F); ok &= p.layer(0) == 0 && p.deck[2]->platter.touched(); c.midi(0x90, 0x36, 0); ok &= !p.deck[2]->platter.touched() && !p.deck[0]->platter.touched();
        check(ok, "Deck-Umschaltung: Tasten gelten fürs gewählte Deck, das Loslassen fürs alte");
        const float f0 = x.fader[0];
        c.midi(0x90, 0x3F, 0x7F); c.midi(0xB0, 0x13, 0); ok = p.mix.fx.level == 0 && x.fader[0] == f0; tap(0x90, 0x54); ok &= x.cue[3] == 1; tap(0x90, 0x48); ok &= p.layer(0) == 2;
        c.midi(0x90, 0x36, 0x7F); c.midi(0x90, 0x3F, 0); ok &= p.fx.is_on(); c.midi(0x90, 0x36, 0); ok &= !p.fx.is_on();
        check(ok, "SHIFT als eigene Taste: zweite Belegung, sonst gilt die erste, Loslassen nach SHIFT stimmt");
        const std::string f = p.fx.name();
        tap(0x97, 0); ok = p.fx.is_on(); tap(0x97, 0); ok &= !p.fx.is_on(); tap(0x97, 2); ok &= f != p.fx.name(); tap(0x97, 1); ok &= f == p.fx.name(); tap(0x97, 1); tap(0x97, 1); ok &= std::string(p.fx.name()) == "MOBIUS TRI"; tap(0x97, 2); tap(0x97, 2);
        for (int i = 0; i < 3; i++) tap(0x97, 4);
        ok &= fabs(p.mix.fx.level - 0.3f) < 1e-5; tap(0x97, 3); ok &= fabs(p.mix.fx.level - 0.2f) < 1e-5; tap(0x97, 5); ok &= p.mix.fx_target == 1; tap(0x97, 6); ok &= x.ch[3].cfx_type == CFX_NOISE; tap(0x97, 6); ok &= x.ch[3].cfx_type == -1 && x.ch[0].cfx_type == -1; tap(0x97, 6); ok &= x.ch[0].cfx_type == CFX_NOISE;
        const std::string b0 = p.fx.value(); c.midi(0x90, 0x3F, 0x7F); tap(0x97, 2); c.midi(0x90, 0x3F, 0); ok &= b0 != p.fx.value();
        check(ok, "Beat FX und Color FX ganz auf Pads");
        check(m.needed() == "play, cue, tempo, load" && m.missing().find("crossfader") != std::string::npos, "fehlende Bedienung wird genannt");
        // Lampen: eigene Werte für an und aus, Pegel mit eigener Skala oder als einzelne LEDs, gewähltes Deck
        m = Mapping::parse("[device]\nname = T\nmidi = T\naudio = T\nlevel-scale = -20:01 -10:02 0:05\n[lamps]\n90 0B play left on=05 off=01\n97 00-01 hot-cue 1 1-2 on=10,11 off=02\nB0 10 level 1\n90 20-22 level-above 1 -20,-10,0\n90 30 deck-shown 3\n", "t", e);
        std::map<int, int> L; Leds l([&](uint8_t s, uint8_t n, uint8_t v) { L[s << 8 | n] = v; }); l.use(m.lamps, m.scale);
        DeckLeds d[6]; d[4].loaded = d[4].playing = true; d[0].pad[1] = 0x26; d[0].level = 0.4f; d[2].shown = true;
        l.update(1, d); ok = L[0x900B] == 5 && L[0x9700] == 2 && L[0x9701] == 0x11 && L[0xB010] == 2 && L[0x9020] == 0x7F && L[0x9021] == 0x7F && L[0x9022] == 0 && L[0x9030] == 0x7F;
        d[4] = {}; d[0].level = 0; l.update(1, d); ok &= L[0x900B] == 1 && L[0xB010] == 0 && L[0x9020] == 0;
        check(e.empty() && ok, "Lampen mit eigenen Werten und eigener Pegelskala");
    }
    {                                               // Teller über MIDI kommt seltener als über HID: gleichmäßig gedreht muss das Tempo trotzdem ruhig sein
        double lo = 9, hi = -9;
        Deck d(FS); d.send(Deck::LOAD, 0, track(sine(1000, 20, FS)));
        float buf[256 * 2]; double sent = 0; const int all = 1700;
        for (int b = 0; b < all; b++) {
            const double t = 10 + b * 256 / FS;
            for (; sent < t - 10; sent += 0.004) d.platter.push(10 + sent, 29, true);      // 28,8 Schritte je 4 ms sind Originaltempo
            d.render(buf, 256, t - 256 / FS);
            if (b > 200) { lo = std::min(lo, (double)d.speed); hi = std::max(hi, (double)d.speed); }
        }
        check(lo > 0.97 && hi < 1.05, "Scratch mit einer Nachricht alle 4 ms: Tempo ruhig", (hi - lo) * 100, "% Schwankung");
    }
    {
        MidiMonitor m; std::string o;
        o += m.midi(0x90, 0x0B, 0x7F, 1); o += m.midi(0x80, 0x0B, 0, 1.1);
        for (int i = 0; i < 20; i++) { o += m.midi(0xB0, 0x00, (uint8_t)(0x40 + i), 2 + i * 0.01); o += m.midi(0xB0, 0x20, (uint8_t)(i * 5), 2 + i * 0.01); }
        o += m.flush(2.3); o += m.flush(3); o += m.midi(0xB1, 0x22, 0x41, 4); o += m.midi(0xB1, 0x22, 0x3F, 4.1); o += m.midi(0xE0, 1, 2, 5); o += m.flush(9);
        const std::string want = "90 0B       # pressed, value 7F\n            # 90 0B released\nB0 00+20    # knob, two messages, upper half: 40 41 42 43 44 45 46 47 ... 51 52 53\nB1 22       # knob, values: 41 3F\n            # E0 01 02, cannot be used in the file\n";
        if (o != want) printf("%s", o.c_str());
        check(o == want, "Mitlesen zeigt Nachrichten in der Schreibweise der Datei");
    }
}

// ---- Mitschnitte ----
struct Rec { double t; int kind; Bytes d; };
static std::vector<Rec> load_cap(const fs::path& p)
{
    Bytes b = slurp(p);
    std::vector<Rec> v;
    for (size_t o = 0; o + 12 <= b.size();) {
        Rec r;
        memcpy(&r.t, &b[o], 8); r.kind = b[o + 8];
        size_t n = b[o + 10] | b[o + 11] << 8;
        o += 12;
        r.d.assign(b.begin() + o, b.begin() + std::min(b.size(), o + n));
        o += n;
        v.push_back(std::move(r));
    }
    return v;
}
static void test_jog(const std::string& dir, const std::string& stick)
{
    Library L;
    if (!L.open(stick)) { check(false, "Stick lesen"); return; }
    auto beats_of = [](Bytes b) { b.resize(std::min(b.size(), size_t(2 + 4 * (b[0] | b[1] << 8)))); return b; };
    std::map<Bytes, std::vector<uint32_t>> by_grid;
    for (auto& [id, t] : L.tracks()) { auto g = jog::grid(1, L.anlz(t).beats); Bytes k; for (auto& r : g) k.insert(k.end(), r.begin() + 6, r.end()); by_grid[beats_of(k)].push_back(id); }
    int n_wave = 0, n_wave_ok = 0, n_grid = 0, n_grid_ok = 0, n_cov = 0, n_cov_ok = 0, n_cue = 0, n_cue_ok = 0, n_mark = 0, n_mark_ok = 0, n_live = 0, n_live_ok = 0, n_hs = 0, n_hs_ok = 0, n_empty = 0, n_empty_ok = 0;
    std::map<int, int> diff;
    for (auto& e : fs::directory_iterator(upath(dir))) {
        if (e.path().extension() != ".bin") continue;
        auto recs = load_cap(e.path());
        std::map<int, std::vector<Report>> part;        // Deck << 8 | Typ
        std::vector<uint32_t> cur[5];
        std::map<int, Reports> done;
        std::vector<Reports> want[5], over[5];  // die Waveforms enden erst nach dem Beatgrid
        Bytes sx[4], challenge;
        for (auto& r : recs) {
            if ((r.kind == 1 || r.kind == 3) && r.d.size() >= 4)
                for (size_t i = 0; i + 3 < r.d.size(); i += 4) {
                    int c = r.d[i] & 15;
                    Bytes& s = sx[r.kind];
                    if (c < 4 || c > 7) continue;
                    s.insert(s.end(), r.d.begin() + i + 1, r.d.begin() + i + 1 + (c == 4 ? 3 : c - 4));
                    if (c == 4) continue;
                    if (r.kind == 3 && s.size() > 10 && s[9] == 0x13) challenge = s;
                    if (r.kind == 1 && s.size() > 10 && s[9] == 0x14 && !challenge.empty()) {
                        Bytes got;
                        Handshake h([&](const uint8_t* m, int n) { got.assign(m, m + n); });
                        h.sysex(challenge.data(), (int)challenge.size());
                        n_hs++; n_hs_ok += got == s;
                    }
                    s.clear();
                }
            if (r.kind != 0 || (r.d.size() != 64 && r.d.size() != 128)) continue;
            const Report p = r.d;
            const bool flx = p.size() == 128;
            const Model M = flx ? Model::FLX10 : Model::DDJ1000;
            int dk = p[0] >> 4, ty = p[1];
            if (ty == 0x21) {
                if (!p[58] || p[61] != 0x0d) continue;
                jog::Live l;                            // Werte herauslesen und den Bericht neu bauen
                auto m3 = [&](int o) { return (uint32_t)(p[o] | p[o + 1] << 8 | (p[o + 2] & 0x7F) << 16); };
                auto ck = [&](int o) { return p[o] * 60000u + p[o + 1] * 1000u + (p[o + 2] | p[o + 3] << 8); };
                l.loaded = true; l.touched = p[3] & 0x10; l.on_air = p[3] & 2; l.master = p[5] & 0x80; l.sync = p[5] & 0x10; l.paused_off_cue = p[2] & 2; l.loop_on = p[10] != 0; l.loop_len = p[10]; l.loop_set = p[9] & 8;
                l.range = p[4] >> 4; l.pos_ms = ck(11); l.dur_ms = ck(15); l.in_ms = m3(25); l.out_ms = m3(28); l.cue_ms = m3(31);
                l.bpm = p[21] + (p[22] >> 4) / 10.0; l.orig_bpm = p[38] + (p[39] >> 4) / 10.0; l.pct = (int16_t)(p[23] | p[24] << 8) / 100.0; l.key = p[60];
                if (flx) { l.fader_up = p[3] & 2; l.master_tempo = p[4] & 4; l.bpm = p[21] + (p[22] >> 4) / 10.0 + (p[49] >> 4) / 100.0; l.cue_ms = m3(31); }
                Report q = jog::live(dk, l, M);
                n_live++;
                bool same = true;
                for (int i = 0; i < (int)p.size(); i++) if (p[i] != q[i] && !(flx && p[58] == 3 && i >= 55 && i <= 59)) { same = false; diff[i]++; }        // 3: rekordbox markiert dort den Hot Cue statt des Cue-Punkts
                n_live_ok += same;
                continue;
            }
            auto& v = part[dk << 8 | ty];
            if (p[2] == 1 && p[3] == 0) v.clear();
            v.push_back(p);
            if (v.size() != (size_t)(p[4] | p[5] << 8)) continue;
            Bytes body;
            for (auto& x : v) body.insert(body.end(), x.begin() + 6, x.end());
            bool empty = std::all_of(body.begin(), body.end(), [](uint8_t c) { return !c; });
            if (dk < 1 || dk > 4) continue;
            if (flx) {                              // hier kommt das Beatgrid zuletzt: erst sammeln, dann alles zu diesem Track vergleichen
                done[dk << 8 | ty] = v;
                bool known = false;
                Reports start = jog::hello(dk);
                for (size_t i = 0; i + v.size() <= start.size(); i++) known |= std::equal(v.begin(), v.end(), start.begin() + i);
                if (empty || known) { n_empty++; n_empty_ok += known; continue; }
                if (ty != 0x2F) continue;
                n_grid++;
                auto g = by_grid.find(beats_of(body));
                if (g == by_grid.end()) continue;
                bool ok[8] = {false};
                for (uint32_t id : g->second) {
                    const TrackInfo& t = *L.track(id);
                    Anlz a = L.anlz(t);
                    const Bytes& c = done[dk << 8 | 0x30].at(0);
                    const uint32_t dur = c[6] * 60000 + c[7] * 1000 + (c[8] | c[9] << 8);
                    const jog::Hot none[8];
                    ok[0] |= jog::grid(dk, a.beats, M) == v;
                    ok[1] |= jog::cover(dk, L.cover(t, false), M) == done[dk << 8 | 0x2B];
                    ok[2] |= jog::big_cover(dk, L.cover(t, true)) == done[dk << 8 | 0x33];
                    over[dk].push_back(jog::overview(dk, a.pwv6));
                    ok[4] |= jog::cues(dk, dur, none, M) == done[dk << 8 | 0x30];
                    ok[5] |= jog::marks(dk, dur, M) == done[dk << 8 | 0x2D];
                    want[dk].push_back(jog::detail(dk, a.pwv7));
                }
                n_grid_ok += ok[0]; n_cov += 2; n_cov_ok += ok[1] + ok[2]; n_cue++; n_cue_ok += ok[4]; n_mark++; n_mark_ok += ok[5];
                continue;
            }
            if (ty == 0x2F) { cur[dk].clear(); if (!empty) { n_grid++; auto g = by_grid.find(body); if (g != by_grid.end()) { cur[dk] = g->second; n_grid_ok++; } } }
            else if (empty) { Reports z = ty == 0x2C ? jog::wave(dk, {}) : ty == 0x2B ? jog::cover(dk, {}) : ty == 0x2D ? jog::marks(dk, 0) : jog::cues(dk, 0, std::array<jog::Hot, 8>{}.data()); if (z != v) { check(false, "leerer Bericht"); } }
            else if (ty == 0x2D) { n_mark++; n_mark_ok += jog::marks(dk, body[0] * 60000 + body[1] * 1000 + (body[2] | body[3] << 8)) == v; }
            else if (!cur[dk].empty()) {
                bool ok = false;
                for (uint32_t id : cur[dk]) {
                    const TrackInfo& t = *L.track(id);
                    Anlz a = L.anlz(t);
                    if (ty == 0x2C) ok |= jog::wave(dk, a.pwv4) == v;
                    if (ty == 0x2B) ok |= jog::cover(dk, L.cover(t, false)) == v;
                    if (ty == 0x30) { jog::Hot h[8]; for (auto& c : a.cues) if (!c.memory && c.hot >= 1 && c.hot <= 8) h[c.hot - 1] = {true, cue_color(c.code, c.r, c.g, c.b), c.ms}; ok |= jog::cues(dk, body[0] * 60000 + body[1] * 1000 + (body[2] | body[3] << 8), h) == v; }
                }
                if (ty == 0x2C) n_wave++, n_wave_ok += ok;
                if (ty == 0x2B) n_cov++, n_cov_ok += ok;
                if (ty == 0x30) n_cue++, n_cue_ok += ok;
            }
        }
        for (int d = 1; d <= 4; d++) if (!want[d].empty()) { n_wave += 2; n_wave_ok += std::count(over[d].begin(), over[d].end(), done[d << 8 | 0x37]) > 0; n_wave_ok += std::count(want[d].begin(), want[d].end(), done[d << 8 | 0x38]) > 0; }
    }
    if (n_empty) printf("Startfolge %d/%d, ", n_empty_ok, n_empty);
    printf("Freischaltung %d/%d, Beatgrid %d/%d, Waveform %d/%d, Cover %d/%d, Hot Cues %d/%d, Marken %d/%d, Status %d/%d\n", n_hs_ok, n_hs, n_grid_ok, n_grid, n_wave_ok, n_wave, n_cov_ok, n_cov, n_cue_ok, n_cue, n_mark_ok, n_mark, n_live_ok, n_live);
    for (auto& [i, n] : diff) printf("   Statusbyte %d weicht %d-mal ab\n", i, n);
}

// ---- Stick ----
static void test_stick(const std::string& root, int part, int of, const std::string& only)
{
    Library L;
    double t0 = now_s();
    if (!L.open(root)) { check(false, "Stick lesen"); return; }
    if (part == 0) printf("%zu Tracks in %.0f ms\n", L.tracks().size(), (now_s() - t0) * 1000);
    int i = 0, n = 0, bad = 0, miss = 0;
    double worst = 0, slow = 0;
    for (auto& [id, t] : L.tracks()) {
        if (i++ % of != part || (!only.empty() && t.title.find(only) == std::string::npos)) continue;
        if (!fs::exists(L.file(t))) { miss++; continue; }
        std::string err;
        double a0 = now_s();
        auto j = decode_open(L.file(t), t.dur, err);
        if (!j) { printf("  FEHLER %s: %s\n", t.title.c_str(), err.c_str()); bad++; continue; }
        decode_run(j);
        auto a = decode_audio(j);
        slow = std::max(slow, now_s() - a0);
        Anlz z = L.anlz(t);
        int hn = (int)z.pwv5.size() / 2;
        const double R = 2000, f = a->sr / R;       // Hüllkurve in Schritten von 0,5 ms gegen die Waveform (150 je Sekunde)
        int m = (int)std::min(a->ready / f, 60 * R + 200);
        std::vector<float> pk(m);
        for (int k = 0; k < m; k++) { float p = 0; for (int64_t s = (int64_t)(k * f); s < (int64_t)((k + 1) * f); s++) p = std::max({p, fabsf(a->pcm[2 * s]), fabsf(a->pcm[2 * s + 1])}); pk[k] = p; }
        double best = -2;
        int bo = 0, K = std::min(hn, (int)(m * 150 / R) - 1);
        for (int o = -120; o <= 120; o++) {
            double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0; int N = 0;
            for (int k = 10; k < K - 10; k++) { int q = (int)(k * R / 150) + o; if (q < 0 || q + 13 > m) continue; float p = *std::max_element(&pk[q], &pk[q] + 13); double y = (z.pwv5[2 * k] << 8 | z.pwv5[2 * k + 1]) >> 2 & 31; sx += p; sy += y; sxx += p * p; syy += y * y; sxy += p * y; N++; }
            double r = (sxy - sx * sy / N) / sqrt((sxx - sx * sx / N) * (syy - sy * sy / N));
            if (r > best) { best = r; bo = o; }
        }
        double ms = bo / 2.0, len = a->ready / a->sr;
        n++;
        if (best > 0.8) worst = std::max(worst, fabs(ms));
        if ((best > 0.7 && fabs(ms) > 5) || fabs(len - t.dur) > 2) { bad++; printf("  FEHLER %s: Versatz %.1f ms (r %.2f), Länge %.1f / %d\n", t.title.c_str(), ms, best, len, t.dur); }
    }
    printf("  Teil %d: %d Tracks dekodiert, %d fehlen, %d Fehler, größter Versatz %.1f ms, längstes Dekodieren %.2f s\n", part, n, miss, bad, worst, slow);
    fails += bad;
}

// Hot Cues in die Analysedateien: liest vom Stick, schreibt nur in den Arbeitsordner
static void test_hotfile(const std::string& root, const std::string& work)
{
    int files = 0, same = 0, tried = 0, added = 0, loops = 0;
    std::string first;
    std::error_code e;
    for (auto& f : fs::recursive_directory_iterator(upath(root + "/PIONEER/USBANLZ"), e)) {
        if (f.path().extension() != ".DAT") continue;
        const std::string dat = f.path().u8string(), base = dat.substr(0, dat.size() - 4);
        const Bytes D = slurp(upath(dat)), E = slurp(upath(base + ".EXT"));
        files++;
        Anlz a = read_anlz(dat);
        // den vordersten Eintrag löschen und neu setzen: es muss byteweise dasselbe herauskommen wie von rekordbox
        const Cue* k = nullptr;
        for (auto& c : a.cues) if (!c.memory) { k = &c; break; }
        if (k && !k->code) {
            FileCue c;
            c.pad = k->hot; c.ms = k->ms; c.loop_ms = k->loop_ms; c.r = k->r; c.g = k->g; c.b = k->b;
            if (k->type == 2) { loops++; double bpm = a.beats.empty() ? 0 : a.beats[0].bpm100 / 100.0, n = (k->loop_ms - k->ms) * bpm / 60000; c.num = (uint16_t)floor(n + 0.5); c.den = 1; }
            Bytes d0 = with_hot_cue(D, false, c), e0 = with_hot_cue(E, true, c);
            c.on = true;
            tried++;
            bool eq = !d0.empty() && !e0.empty() && e0.size() < E.size() && with_hot_cue(e0, true, c) == E;
            // in .DAT/PCOB kann die Reihenfolge eine andere sein, dann zählt nur die Länge
            Bytes d1 = with_hot_cue(d0, false, c);
            eq = eq && d1.size() == D.size();
            same += eq;
            if (!eq) printf("    anders: %s Pad %d\n", dat.c_str(), c.pad);
        }
        FileCue h;
        h.pad = 8; h.on = true; h.ms = 61234; h.loop_ms = 63000; h.num = 4; h.den = 1; h.r = 255; h.g = 140;
        Bytes e1 = with_hot_cue(E, true, h), d1 = with_hot_cue(D, false, h);
        const bool leer = std::none_of(a.cues.begin(), a.cues.end(), [](const Cue& c) { return !c.memory && c.hot == 8; });
        h.on = false;
        added += leer && d1 == D && e1.size() == E.size() + 0x38 + 0x58 && with_hot_cue(e1, true, h) == E;
        if (first.empty() && k) first = base;
    }
    check(files > 0 && tried > 0 && same == tried, "löschen und neu setzen ergibt dieselben Bytes wie rekordbox, Tracks", tried);
    check(added == files, "Pad H dazu und wieder weg: Datei wie vorher, Tracks", files);
    printf("    davon Loops: %d\n", loops);
    const std::string w = work + "/anlz/ANLZ0000", s = work + "/sicherung/ANLZ0000";
    fs::remove_all(upath(work + "/anlz"), e); fs::remove_all(upath(work + "/sicherung"), e);
    fs::create_directories(upath(work + "/anlz"), e);
    for (const char* x : {".DAT", ".EXT", ".2EX"}) fs::copy_file(upath(first + x), upath(w + x), e);
    std::string err;
    FileCue c;
    c.pad = 2; c.on = true; c.ms = 5000; c.g = 196; c.b = 255;
    const bool wrote = write_hot_cue(w + ".DAT", s, c, err) == CueWrite::DONE;
    Anlz a = read_anlz(w + ".DAT"), o = read_anlz(first + ".DAT");
    int hit = 0;
    for (auto& k : a.cues) hit += !k.memory && k.hot == 2 && k.ms == 5000 && k.g == 196;
    int n = 0;
    for (auto& f : fs::directory_iterator(upath(work + "/anlz"), e)) { (void)f; n++; }
    check(wrote && hit == 1 && n == 3 && a.pwv5 == o.pwv5 && a.pwv7 == o.pwv7 && a.beats.size() == o.beats.size(), "geschrieben und wieder gelesen, Waveform und Beatgrid gleich, keine Reste");
    check(slurp(upath(s + ".DAT")) == slurp(upath(first + ".DAT")) && slurp(upath(s + ".EXT")) == slurp(upath(first + ".EXT")), "Originale gesichert");
    c.ms = 7000;
    write_hot_cue(w + ".DAT", s, c, err);
    check(slurp(upath(s + ".EXT")) == slurp(upath(first + ".EXT")), "zweites Schreiben lässt die Sicherung in Ruhe");
    Bytes x = slurp(upath(first + ".EXT"));
    Bytes cut(x.begin(), x.end() - 9), junk = x;
    junk[9] ^= 1;
    check(with_hot_cue(cut, true, c).empty() && with_hot_cue(junk, true, c).empty() && with_hot_cue({}, true, c).empty(), "beschädigte Dateien werden nicht angefasst");
}

// ---- Aufnahme eines unbekannten Controllers ----
static void test_diagnose()
{
    printf("Diagnose\n");
    std::vector<std::string> e;
    {
        NameMonitor n(Mapping::load(upath(CONTROLLERS "/ddj-flx10.txt"), e));
        const std::string before = n.open();
        bool ok = e.empty() && n.midi(0x90, 0x0B, 127, 1) == "  ok   play, deck 1\n" && n.midi(0x90, 0x0B, 0, 1).empty();
        for (int i = 127; i >= 0; i--) ok &= n.midi(0xB1, 0x13, (uint8_t)i, 1).empty() && n.midi(0xB1, 0x33, 0, 1).empty();
        for (int i = 0; i < 10; i++) n.midi(0xB0, 0x22, 0x3E, 1);
        ok &= n.flush(1.1).empty();
        const std::string s = n.flush(2);
        ok &= s.find("jog-turn, deck 1  backward 20 steps") != std::string::npos && s.find("fader, deck 2  now at 0 %, whole way") != std::string::npos;
        ok &= n.midi(0x9F, 0x7E, 127, 2).find("??   9F 7E") != std::string::npos && n.midi(0xF8, 0, 0, 2).empty();
        ok &= before.find("play, deck 1") != std::string::npos && n.open().find("play, deck 1") == std::string::npos && n.open().find("play, deck 2") != std::string::npos;
        if (!ok) printf("%s%s\n", s.c_str(), n.open().c_str());
        check(ok, "freier Modus: Name, Stellung, Richtung und was noch fehlt");
    }
    {
        const Bytes b = slurp(upath(CONTROLLERS "/../diagnose/steps.txt"));
        const auto s = Diagnose::parse(std::string(b.begin(), b.end()), e);
        for (auto& x : e) printf("    %s\n", x.c_str());
        check(e.empty() && s.size() > 100, "Schrittliste ist lesbar, Schritte", (double)s.size());
        // Jede Aktion muss es in den Controller-Dateien geben
        std::string f = "[device]\nname = T\nmidi = T\naudio = T\njog-steps = 100\n[controls]\n";
        int n = 0;
        for (auto& x : s) if (!x.action.empty()) { char r[20]; snprintf(r, sizeof r, "B%X %02X ", n / 128, n % 128); f += r + x.action + "\n"; n++; }
        std::vector<std::string> bad;
        Mapping::parse(f, "steps", bad);
        for (auto& x : bad) printf("    %s\n", x.c_str());
        check(bad.empty() && n > 60, "alle Aktionen der Schrittliste sind bekannt", n);
        Diagnose::parse("wrong x | y\nbutton play 1\n", e);
        check(e.size() == 2, "Fehler in der Schrittliste werden gemeldet");
    }
    e.clear();
    {
        // Jog-Anzeige des DDJ-FLX10 über MIDI, Werte aus der öffentlichen Liste
        std::map<int, int> L; int sent = 0;
        JogInfo j([&](uint8_t s, uint8_t n, uint8_t v) { L[s << 8 | n] = v; sent++; });
        jog::Live l; l.loaded = true; l.bpm = 145; l.pos_ms = 83450; l.dur_ms = 326000; l.cue_ms = 900; l.key = 0x82; l.master = true; l.pct = -6;
        for (int i = 0; i < 4; i++) j.update(1, i, l, true);
        auto v14 = [&](int n) { return L[0xBF00 | n] * 128 + L[0xBF00 | (n + 0x20)]; };
        bool ok = v14(0x14) == 1450 && v14(0x17) == 1450 && v14(0x18) == 940 && v14(0x1C) == 180 && v14(0x10) == 83450 % 1800 / 5 && L[0xBF42] == 4 && L[0xBF43] == 2 && L[0xBF49] == 2 && L[0x9F14] == 0x7F && L[0xB349] == 2 && L[0xB04A] == 0x0D && L[0x9F18] == 0x7F && L[0x9F1C] == 0 && L[0x9F5D] == 0;
        const int n = sent;
        for (int i = 0; i < 4; i++) j.update(2, i, l, true);
        ok &= sent == n;                                // unverändert: nichts senden
        l.loaded = false; j.update(3, 0, l, true); ok &= L[0x9F5D] == 0x7F && sent == n + 1;
        check(ok, "Jog-Anzeige DDJ-FLX10: Werte nach Liste, nur Änderungen");
    }
    Diagnose d(Diagnose::parse("[A]\nrest | r\nbutton shift | SHIFT\nbutton play 1 | PLAY\nbutton cue 1 | CUE\nturn jog-turn 1 | JOG\nknob tempo 1 | TEMPO\nknob fader 1 | FADER\nbutton to-start 1 | SHIFT + CUE\nbutton master 1 | SHIFT + SYNC\nbutton fx-on | FX\nturn browse-turn | BROWSE\nbutton sync 1 | SYNC\n", e));
    double t = 1;
    auto m = [&](int s, int n, int v) { d.midi((uint8_t)s, (uint8_t)n, (uint8_t)v, t += 0.01); };
    auto next = [&](double wait) { const bool r = d.done(t + wait); if (r) d.go(d.at() + 1, t += wait); return r; };
    d.go(0, t);
    m(0xBF, 0x01, 5);                                   // kommt ständig von allein
    bool ok = !d.done(t + 1) && next(3.5);
    m(0xBF, 0x01, 6); ok &= !d.done(t + 9);
    m(0x90, 0x3F, 127); ok &= !d.done(t + 1); m(0x80, 0x3F, 0); ok &= next(0.6);
    m(0x90, 0x0B, 127); m(0x90, 0x0B, 0); ok &= !d.done(t + 0.3); m(0xBF, 0x01, 7); ok &= next(0.6);
    m(0x90, 0x0C, 127); m(0x90, 0x0C, 0); ok &= next(0.6);
    check(ok, "Tasten: weiter nach dem Loslassen, Hintergrundmeldungen stören nicht");
    m(0x90, 0x36, 127); for (int i = 0; i < 1000; i++) m(0xB0, 0x22, 0x43); ok = !d.done(t + 9); d.go(d.at() + 1, t);
    m(0xB0, 0x00, 64); m(0xB0, 0x20, 0);                // steht in der Mitte: beide Anschläge sind der ganze Weg
    for (int i = 0; i < 16384; i += 100) { m(0xB0, 0x00, i >> 7); m(0xB0, 0x20, i & 127); if (i == 8000) ok &= !d.done(t + 5); }
    m(0xB0, 0x00, 127); m(0xB0, 0x20, 127); ok &= next(1.1);
    for (int i = 127; i >= 0; i--) m(0xB0, 0x13, i);
    ok &= !d.done(t + 1.1) && next(2.6);                // stand schon oben: das war erst der halbe Weg
    check(ok, "Regler: erst nach beiden Anschlägen weiter, Drehgeber nur mit Enter");
    ok = d.draft({}).find("fader 1  reversed") != std::string::npos;
    for (int i = 0; i < 128; i++) m(0xB0, 0x13, i);     // die zweite Hälfte kommt erst im nächsten Schritt
    ok &= d.heard(d.at()).empty() && d.draft({}).find("fader 1  reversed") == std::string::npos;
    check(ok, "Regler: Nachzügler zählen zum alten Schritt und berichtigen die Richtung");
    m(0x90, 0x3F, 127); m(0x90, 0x0C, 127); m(0x90, 0x0C, 0); ok = !d.done(t + 1); m(0x90, 0x3F, 0); ok &= next(0.6);
    m(0x90, 0x3F, 127); ok &= !d.done(t + 9); m(0x90, 0x5C, 127); m(0x90, 0x5C, 0); m(0x90, 0x3F, 0); ok &= next(0.6);
    m(0x94, 0x46, 127); ok &= !d.done(t + 1) && next(2.6);
    for (int i = 0; i < 5; i++) m(0xB6, 0x40, 0x7F);
    const uint8_t sx[] = {0xF0, 0x01, 0xF7}; d.sysex(sx, 3); d.note("hello");
    uint8_t h[4] = {0, 1, 2, 3}; ok &= d.hid(1, h, 4); ok &= !d.hid(1, h, 4); h[2] = 9; ok &= d.hid(1, h, 4);
    d.go(d.at() + 1, t);
    d.go(d.at() + 1, t);
    d.midi(0x90, 1, 1, t);                              // nach dem letzten Schritt passiert nichts mehr
    ok &= d.finished() && d.silent() == 1;
    check(ok, "SHIFT halten, Taste mit Zustand, HID nur bei Änderung, Schritt ohne Antwort");
    const std::string f = d.draft({"X", "X MIDI", "", "2B73:0001"}), r = d.report();
    Mapping p = Mapping::parse(f, "draft", e);
    for (auto& x : e) printf("    %s\n", x.c_str());
    auto is = [&](bool sh, bool k, int ch, int n, Act a) { return p.find(sh, k, ch, n).act == a; };
    ok = e.empty() && is(false, false, 0, 0x3F, Act::SHIFT) && is(false, false, 0, 0x0B, Act::PLAY) && is(false, false, 0, 0x0C, Act::CUE) && is(true, false, 0, 0x0C, Act::TO_START) && is(false, false, 0, 0x5C, Act::MASTER) && is(false, false, 4, 0x46, Act::FX_ON);
    ok &= is(false, true, 0, 0x22, Act::JOG_TURN) && p.find(false, true, 0, 0x22).back == 0x3F && p.steps == 3000;
    ok &= is(false, true, 0, 0, Act::TEMPO) && p.find(false, true, 0, 0x20).part == 2 && !p.find(false, true, 0, 0).reversed && p.find(false, true, 0, 0x13).act == Act::FADER && !p.find(false, true, 0, 0x13).reversed && p.find(false, true, 6, 0x40).reversed;
    if (!ok) printf("%s", f.c_str());
    check(ok, "Entwurf ist eine gültige Controller-Datei mit richtiger Belegung");
    ok = r.find("F0 01 F7") != std::string::npos && r.find("note: hello") != std::string::npos && r.find("HID 1 bytes 2") != std::string::npos && r.find("nothing") != std::string::npos;
    if (!ok) printf("%s", r.c_str());
    check(ok, "Bericht enthält Systemnachricht, Notiz, HID und stumme Schritte");
}

// Verbindung zum Controller, mit einem erfundenen Gerät und einer erfundenen Uhr
static void test_link()
{
    printf("Controller und Ton im laufenden Betrieb\n");
    struct Dev { bool plugged = false, stuck = false, lost = false, ask = false, busy = false, late = false; int open = 0, sound = 0, opened = 0, sounds = 0; long blocks = 0; } d;
    std::vector<std::string> log;
    LinkIo io;
    io.lost = [&] { return d.lost; };
    io.present = [&] { return d.plugged; };
    io.connect = [&](std::string& e) { if (!d.plugged) { e = "DDJ-1000 not found"; return false; } d.lost = false; d.open++; d.opened++; return true; };
    io.disconnect = [&] { d.open--; };
    io.sound_on = [&](std::string& e) { if (d.busy || d.late) { e = d.busy ? "in use" : "does not start"; return false; } d.sound++; d.sounds++; d.stuck = false; return true; };
    io.sound_off = [&] { d.sound--; };
    io.blocks = [&] { return d.blocks; };
    io.reset = [&] { const bool a = d.ask; d.ask = false; return a; };
    io.say = [&](const std::string& s) { log.push_back(s); };
    Link k(io);
    double t = 100;
    auto run = [&](double sec) { for (double e = t + sec; t < e; t += 0.02) { if (d.sound > 0 && d.plugged && !d.stuck) d.blocks++; k.tick(t); } };
    auto has = [&](const char* s) { return k.message(t).find(s) != std::string::npos; };
    run(3);
    check(!k.linked() && has("DDJ-1000 not found"), "ohne Controller: sagt, was fehlt");
    d.plugged = true; run(2);
    check(k.ok() && k.message(t).empty(), "eingesteckt: verbunden, Ton, keine Meldung");
    run(60);
    check(d.opened == 1 && d.sounds == 1, "eine Minute Betrieb: nichts wird neu geöffnet");
    d.plugged = false; run(3.5);
    check(!k.linked() && !k.sound() && has("Check the USB cable"), "abgezogen: Meldung nach spätestens 3,5 s");
    const size_t lines = log.size();
    run(600);
    check(log.size() - lines < 3 && d.open == 0 && d.sound == 0, "zehn Minuten ab: das Protokoll läuft nicht voll");
    d.plugged = true; run(2);
    check(k.ok() && k.message(t).empty() && d.opened == 2 && d.sounds == 2, "wieder eingesteckt: ohne Neustart zurück");
    d.lost = true; d.plugged = false; run(0.1);
    check(has("Check the USB cable"), "meldet sich das Gerät selbst ab: Meldung sofort");
    d.plugged = true; d.late = true; run(4);
    check(k.linked() && has("The sound is starting"), "Treiber braucht nach dem Einstecken länger: Tasten schon da");
    d.late = false; run(4);
    check(k.ok() && k.message(t).empty(), "dann kommt auch der Ton");
    int n = d.opened;
    d.stuck = true; run(2.2);
    check(has("Sound stopped"), "Treiber bleibt stehen: Meldung");
    run(2);
    check(k.ok() && d.opened == n + 1 && d.open == 1 && d.sound == 1, "Treiber und Tasten kommen von allein wieder");
    run(5); n = d.opened;
    int m = d.sounds;
    d.ask = true; run(2);
    check(k.ok() && d.sounds == m + 1 && d.opened == n, "Treiber bittet um Neustart (Puffer umgestellt): nur der Ton wird neu geöffnet");
    d.ask = true; run(1);
    check(d.sounds == m + 1, "Bitte gleich nach dem Öffnen: keine Schleife");
    run(3); d.plugged = false; run(0.3); d.plugged = true; run(5);
    check(k.ok() && k.message(t).empty(), "ganz kurz ab und wieder an");
    d.busy = true; d.stuck = true; run(20);
    check(k.linked() && !k.sound() && k.message(t) == "in use", "Ton von anderem Programm belegt: Grund steht da");
    d.busy = false; run(4);
    check(k.ok() && k.message(t).empty(), "frei: geht weiter");
    k.close();
    check(d.open == 0 && d.sound == 0, "Beenden schließt alles genau einmal");
}

// Suche: Schreibweisen, Tonarten, schon gespielt. Braucht keinen Stick
static void test_search()
{
    printf("Suche\n");
    check(fold("Über die Straße") == "uber die strasse" && fold("Über die Straße", true) == "ueber die strasse", "Umlaute und ß");
    check(fold("BJÖRK – Jóga (Señor's Mix)") == "bjork joga senors mix", "Akzente, Striche, Klammern, Apostroph");
    check(fold("Łukasz Æther Øre Œuvre Čau İzmir") == "lukasz aether ore oeuvre cau izmir", "polnisch, dänisch, tschechisch, türkisch");
    check(fold("u\xCC\x88" "ber e\xCC\x81lan") == "uber elan" && fold("u\xCC\x88" "ber", true) == "ueber", "Akzent als eigenes Zeichen (Mac)");
    check(fold("ОЛЯ Ёлка Йод") == fold("оля елка иод"), "kyrillisch");
    check(fold("\xC3") .size() < 4 && fold("").empty() && fold(" - ").empty(), "halbe Zeichen und nichts");
    const struct { const char* k; const char* c; } K[] = {{"Am", "8A"}, {"C", "8B"}, {"F#m", "11A"}, {"Gbm", "11A"}, {"Db", "3B"}, {"Abm", "1A"}, {"B", "1B"}, {"E", "12B"}, {"8A", "8A"}, {"12B", "12B"}, {"1m", "8A"}, {"6d", "1B"}, {"Cmaj", "8B"}, {"Ebm", "2A"}};
    bool ok = true;
    for (auto& x : K) if (camelot_name(camelot(x.k)) != x.c) { ok = false; printf("    %s -> %s statt %s\n", x.k, camelot_name(camelot(x.k)).c_str(), x.c); }
    for (const char* x : {"", "13A", "0A", "8", "8C", "H", "Unknown", "8AB"}) ok &= camelot(x) < 0;
    check(ok, "Tonarten in jeder Schreibweise");
    auto k = [](const char* a, const char* b) { return keys_fit(camelot(a), camelot(b)); };
    check(k("8A", "8A") && k("8A", "9A") && k("8A", "7A") && k("8A", "8B") && k("12A", "1A") && k("1B", "12B") && !k("8A", "9B") && !k("8A", "10A") && !k("8A", ""), "passende Tonarten");

    const std::string f = (fs::temp_directory_path() / ("played-" + std::to_string((long long)(now_s() * 1e6)) + ".txt")).u8string();
    TrackInfo a, b;
    a.stick = b.stick = "1234-ABCD"; a.path = "/Contents/Jörg.mp3"; b.path = "/Contents/b.mp3"; a.dur = 300; b.dur = 40;
    {
        Played p(f, 1e9);
        for (int i = 0; i < 59 * 4; i++) p.run(a, 0, 0.25, 1e9);
        check(!p.has(a), "59 Sekunden gelaufen: noch nicht gespielt");
        for (int i = 0; i < 8; i++) p.run(a, 0, 0.25, 1e9);
        for (int i = 0; i < 90; i++) p.run(b, 1, 0.25, 1e9 + 60);
        check(p.has(a) && p.has(b), "nach einer Minute gespielt, kurze Tracks nach der Hälfte");
    }
    { Played p(f, 1e9 + 3600); check(p.has(a) && p.has(b), "nach einem Neustart noch da"); }
    { Played p(f, 1e9 + 7 * 3600); check(!p.has(a) && !fs::exists(upath(f)), "am nächsten Abend wieder frisch"); }
}
// Suchen, Sortieren, "Fits" und Springen an einem Stick, mit Zeiten. Aufruf: pruefen library STICK (große Sticks: make_stick.py ... gross)
static void test_library(const std::string& root)
{
    Library L;
    auto ms = [](double t) { return (now_s() - t) * 1000; };
    double t = now_s();
    if (!L.open(root)) { check(false, "Stick lesen"); return; }
    const double read = ms(t);
    const int n = (int)L.tracks().size();
    auto ix = std::make_shared<Index>();
    t = now_s(); ix->build(L);
    printf("%d Tracks: lesen %.1f ms, vorbereiten %.1f ms\n", n, read, ms(t));
    auto worst = [&](auto f) { double w = 0; for (int i = 0; i < 20; i++) { const double a = now_s(); f(); w = std::max(w, ms(a)); } return w; };
    double slow = 0;
    for (const char* q : {"a", "e", "strasse", "jorg mu", "kuch", "über nacht", "808", "xyzxyz"}) {
        size_t hits = 0;
        const double w = worst([&] { hits = ix->find(ix->all(), q).size(); });
        slow = std::max(slow, w);
        size_t plain = 0;                                   // zum Vergleich: ganz einfach nachgezählt
        for (auto& [id, x] : L.tracks()) {
            bool in = false;
            for (bool g : {false, true}) {
                const std::string hay = " " + fold(x.title, g) + " " + fold(x.artist, g), need = fold(q);
                bool all = true;
                for (size_t p = 0; p <= need.size();) { size_t e = std::min(need.find(' ', p), need.size()); all &= hay.find(need.substr(p, e - p)) != std::string::npos; p = e + 1; }
                in |= all;
            }
            plain += in;
        }
        printf("  \"%s\": %zu Treffer, höchstens %.2f ms\n", q, hits, w);
        if (hits != plain) { check(false, "Trefferzahl stimmt nicht, erwartet", (double)plain); }
    }
    check(slow < 20, "Suchen, langsamster Fall", slow, "ms");
    slow = 0;
    for (int s = 1; s < SORTS; s++) for (bool down : {false, true}) {
        std::vector<uint32_t> v;
        slow = std::max(slow, worst([&] { v.clear(); for (auto& [id, x] : L.tracks()) v.push_back(id); ix->sort(v, (Sort)s, down); }));
        bool ok = (int)v.size() == n, end = false;
        for (size_t i = 0; i < v.size(); i++) {
            auto val = [&](uint32_t id) { const TrackInfo& x = *L.track(id); return s == 1 ? fold(x.title) : s == 2 ? fold(x.artist) : s == 6 ? x.added : std::string(); };
            auto nr = [&](uint32_t id) { const TrackInfo& x = *L.track(id); return s == 3 ? x.bpm : s == 4 ? camelot(x.key) + 1.0 : s == 5 ? x.dur : 0.0; };
            const bool none = val(v[i]).empty() && nr(v[i]) <= 0;
            if (none) end = true; else if (end) ok = false;            // ohne Angabe nur am Ende
            if (i && !none) { const bool wrong = s <= 2 || s == 6 ? (down ? val(v[i - 1]) < val(v[i]) : val(v[i]) < val(v[i - 1])) : (down ? nr(v[i - 1]) < nr(v[i]) : nr(v[i]) < nr(v[i - 1])); ok &= !wrong; }
        }
        if (!ok) { printf("    Spalte %s, %s\n", sort_name((Sort)s), down ? "absteigend" : "aufsteigend"); check(false, "Reihenfolge"); }
    }
    check(slow < 20, "Sortieren, langsamster Fall", slow, "ms");

    // dieselben Wege, die Regler und Screens gehen
    Browse B(L);
    int loads = 0;
    B.on_load = [&](int, uint32_t) { loads++; };
    B.reset(ix);
    double now = 1000;
    auto rowsof = [&] { return B.list() ? (int)B.list()->size() : -1; };
    B.key(Browse::VIEW, 0, now); now += 1; B.key(Browse::PRESS, 1, now);
    check(rowsof() > 0 && rowsof() < n, "vorgewählt ist die erste Playlist", rowsof());
    now += 1; B.key(Browse::BACK, 0, now); now += 1; B.key(Browse::TURN, -1, now); now += 1; B.key(Browse::PRESS, 1, now);
    check(rowsof() == n, "\"All tracks\" steht ganz oben und enthält alles", rowsof());
    B.key(Browse::BACK, 0, now); B.tap(2, 0, now); B.key(Browse::PRESS, 1, now);
    const auto own = *B.list();
    const Node* pl = L.children(0).size() > 1 ? L.children(0)[1] : L.children(0)[0];
    check(own == pl->tracks, "Playlist: zuerst in ihrer eigenen Reihenfolge", (double)own.size());
    B.key(Browse::TURN, 3, now);
    B.find("s", now); B.find("st", now); B.key(Browse::BAR, 0, now); B.key(Browse::TURN, 3, now); B.key(Browse::PRESS, 1, now); B.sort(Sort::BPM, now); B.sort(Sort::BPM, now); B.find("", now);
    check(*B.list() == own && B.json({}).find("\"sel\":3") != std::string::npos, "nach der Suche wieder dieselbe Liste und Zeile");
    FitRef r; r.deck = 1; r.key = camelot("8A"); r.bpm = 128;
    now += 5; B.reference(r, now);
    double w = 0;
    B.key(Browse::BACK, 0, now); B.tap(0, 0, now); B.key(Browse::PRESS, 1, now);
    w = worst([&] { B.fits(false, now); B.fits(true, now); });
    int should = 0;
    for (auto& [id, x] : L.tracks()) should += keys_fit(camelot(x.key), camelot("8A")) && x.bpm >= 128 / 1.06 - .005 && x.bpm <= 128 / .94 + .005;
    check(rowsof() == should, "\"Fits\": genau die passenden", rowsof());
    check(w < 40, "\"Fits\" an und aus, langsamster Fall", w, "ms");
    r = {}; now += 5; B.reference(r, now);
    check(rowsof() == should, "Deck hält an: die Liste bleibt");
    B.fits(false, now); B.fits(true, now);
    check(rowsof() == n, "nichts läuft: \"Fits\" filtert nicht und sagt es");
    B.sort(Sort::TITLE, now); B.sort(Sort::TITLE, now); B.sort(Sort::ARTIST, now);
    std::string last;
    int jumps = 0;
    for (; jumps < 400; jumps++) { B.key(Browse::JUMP, 1, now); const std::string j = B.json({}); const size_t s = j.find("\"sel\":"), k = j.find("\"rows\":"); const std::string at = j.substr(s, 9) + j.substr(k, 40); if (at == last) break; last = at; }
    check(jumps > 0 && jumps < 80, "SHIFT + Drehen: von Buchstabe zu Buchstabe bis ans Ende, Schritte", jumps);
    int slowly = 0, fast = 0;
    B.sort(Sort::BPM, now);
    auto pos = [&] { const std::string j = B.json({}); const int s = atoi(j.c_str() + j.find("\"sel\":") + 6), no = atoi(j.c_str() + j.find("\"no\":") + 5); return no - 1 + s; };
    int p0 = pos();
    for (int i = 0; i < 10; i++) { now += 0.2; B.key(Browse::TURN, 1, now); }
    slowly = pos() - p0; p0 = pos(); now += 2;
    for (int i = 0; i < 60; i++) { now += 1 / 60.; B.key(Browse::TURN, 1, now); }
    fast = pos() - p0;
    check(slowly == std::min(10, n - 1), "langsam drehen: eine Raste, eine Zeile", slowly);
    if (n >= 1000) check(fast > 200, "eine Sekunde schnell drehen: Zeilen", fast);
    check(loads == 0, "bei all dem wurde nichts geladen", loads);
    now += 1; B.key(Browse::PRESS, 2, now);
    check(loads == 1 && !B.open(now), "LOAD lädt einmal, die Library geht zu");
}

int main(int c, char** v)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    std::string m = c > 1 ? v[1] : "kern";
    // die Teile von "kern" gehen auch einzeln und dann nebeneinander: deck, zeit, tempo, klang, verbindung, suche
    if (m == "kern" || m == "deck") test_core();
    if (m == "kern" || m == "zeit") test_cpu();
    if (m == "kern" || m == "tempo") test_stretch();
    if (m == "kern" || m == "klang") test_fx();
    if (m == "kern" || m == "verbindung") test_link();
    if (m == "kern" || m == "suche") test_search();
    if (m == "kern" || m == "deck" || m == "zeit" || m == "tempo" || m == "klang" || m == "verbindung" || m == "suche") ;
    else if (m == "library" && c > 2) test_library(v[2]);
    else if (m == "diagnose") test_diagnose();
    else if (m == "jog" && c > 3) test_jog(v[2], v[3]);
    else if (m == "belegung" && c > 2) test_mapping(v[2]);
    else if (m == "hotcues" && c > 3) test_hotfile(v[2], v[3]);
    else if (m == "stick" && c > 2) test_stick(v[2], c > 4 ? atoi(v[3]) : 0, c > 4 ? atoi(v[4]) : 1, c == 4 ? v[3] : "");
    else return 2;
    printf("%s\n", fails ? "NICHT BESTANDEN" : "BESTANDEN");
    return fails ? 1 : 0;
}
