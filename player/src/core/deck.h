// Ein Deck: Wiedergabe mit freier Geschwindigkeit, Cue, Hot Cues und Jogteller.
// render() läuft im Audiofaden; alles andere darf aus anderen Fäden kommen.
#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>
#include "../decode/decode.h"
#include "stretch.h"

constexpr int HOTS = 8;
constexpr double JOG_TICKS = 12960;             // Ticks je Umdrehung (aus Mitschnitten bestimmt)
constexpr double JOG_TURN = 1.8;                // Sekunden je Umdrehung bei 33 1/3

// Jogteller: Zeit und Weg der letzten Berichte. Ein Schreiber (HID), ein Leser (Audio).
class Platter {
public:
    void push(double t, int32_t delta, bool touch);
    double at(double t) const;                  // Weg in Sekunden Musik zur Zeit t, zwischen zwei Berichten linear
    bool touched() const { return touch_.load(std::memory_order_acquire); }
private:
    static constexpr unsigned N = 256;
    struct S { std::atomic<double> t{0}; std::atomic<int64_t> n{0}; } s_[N];
    std::atomic<unsigned> w_{0};
    std::atomic<bool> touch_{false};
    int64_t acc_ = 0;
};

struct GridBeat { double t, per; };                  // Zeit des Schlags und Abstand zum nächsten, in Sekunden
struct DeckTrack {                              // gehört nach dem Laden dem Audiofaden, bis er es zurückgibt
    std::shared_ptr<Audio> audio;
    uint32_t id = 0;
    double dur = 0, cue = 0;
    double hot[HOTS], hot_out[HOTS];            // hot_out > 0: der Hot Cue ist ein Loop
    std::vector<GridBeat> beats;
    DeckTrack() { for (int i = 0; i < HOTS; i++) hot[i] = hot_out[i] = -1; }
};
// Rechnen im Beatgrid; ohne Grid gelten 120 BPM
double beat_index(const std::vector<GridBeat>& b, double t);       // 12.5 = mitten zwischen Schlag 12 und 13
double beat_time(const std::vector<GridBeat>& b, double i);
double beat_len(const std::vector<GridBeat>& b, double t);

class Deck {
public:
    explicit Deck(double rate);
    // ---- Bedienung ----
    enum Op { LOAD, EJECT, PLAY, CUE_DOWN, CUE_UP, CUE_CALL, HOT_DOWN, HOT_UP, HOT_CLEAR, SEEK, STOP,
              LOOP_IN, LOOP_OUT, LOOP_BEATS, LOOP_EXIT, RELOOP, LOOP_HALF, LOOP_DOUBLE, BEAT_JUMP, NUDGE, SLIP, QUANTIZE, VINYL, REVERSE, SLIP_REVERSE, MASTER_TEMPO, KEY };
    void send(Op op, double val = 0, DeckTrack* t = nullptr);
    void collect();                             // vom Audiofaden abgelegte Tracks freigeben
    std::atomic<double> tempo{1.0};             // 1 = Originaltempo
    std::atomic<double> bend{1.0};              // feine Korrektur von SYNC, erscheint nicht in der Anzeige
    Platter platter;
    // ---- Anzeige ----
    std::atomic<double> pos{0}, pos_t{0}, dur{0}, cue{0}, speed{0};
    double where(double& t) const               // Position mit genau dem dazugehörigen Zeitpunkt; einzeln gelesen passen sie nicht immer zusammen
    {
        for (;;) {
            unsigned a = stamp_;
            double p = pos;
            t = pos_t;
            if (!(a & 1) && a == stamp_) return p;
        }
    }
    std::atomic<bool> playing{false}, loaded{false}, at_cue{true}, scratching{false}, cueing{false};
    std::atomic<uint32_t> id{0};
    std::atomic<double> hot[HOTS], hot_end[HOTS];       // < 0 = leer; Ende nur, wenn der Hot Cue ein Loop ist
    std::atomic<double> loop_in{-1}, loop_out{-1};
    std::atomic<bool> loop_on{false}, slip{false}, slipping{false}, quantize{true}, vinyl{true}, reverse{false}, master_tempo{true};
    std::atomic<int> key{0};                    // Verschiebung in Halbtönen
    // ---- Audio ----
    double beat_now() const;                    // Audiofaden: Stelle im Beatgrid in Schlägen, < 0 = steht oder leer
    void render(float* out, int n, double t0);  // t0 = Zeit (s) des ersten Frames auf der Uhr des Jogtellers
private:
    struct Cmd { Op op; double val; DeckTrack* t; };
    void apply(const Cmd& c);
    void publish(double p, double t) { ++stamp_; pos = p; pos_t = t; ++stamp_; }
    std::atomic<unsigned> stamp_{0};
    void jump(double sec);                      // springen und dabei überblenden
    void leave_loop(double sec);                // Sprung aus dem Loop hinaus beendet ihn
    void fit_loop(double now);                  // Position in den Loop holen
    double snap(double sec, double grid = 1) const;     // mit QUANTIZE auf den nächsten Schlag
    void read(double p, double step, float* o) const;
    // Master Tempo: der Strecker liest dem Deck voraus und folgt dabei Loops; springt das Deck, setzt er neu an
    void st_block(int n, bool want, double conv);
    double st_ahead(double q, double way) const;            // Stelle, die um way Frames weiter vorn auf dem Weg liegt
    void st_feed(int n, double step, bool rough = false);
    Stretch st_;
    static constexpr int ST_IN = 24576, TAIL = 384, SUB = 32, EXTRA = 64;
    std::vector<float> st_in_;
    float st_out_[(SUB + EXTRA) * 2], tail_[TAIL * 2];
    int st_wait_ = 0;
    int st_x_ = 0;                              // so viele Frames muss der Strecker nach dem Ansetzen noch vorlaufen; bis dahin liest das Deck direkt
    int tail_n_ = TAIL, dir_ = 1, key_ = 0;
    bool mt_ = true, st_on_ = false;
    double hold_ = 9, st_q_ = 0, st_way_ = 0;              // nächste Eingabestelle und ihr Abstand zur gehörten Stelle, in Frames der Datei
    float w_ = 0, ge_ = 0;                      // Anteil des Streckers, Lautstärke beim Anlaufen und Anhalten
    static constexpr unsigned Q = 64;
    Cmd q_[Q];
    std::atomic<unsigned> qw_{0}, qr_{0};
    std::mutex qm_;                             // nur unter den Bedienfäden
    std::atomic<DeckTrack*> trash_[Q];
    void drop(DeckTrack* t);

    double fs_;
    DeckTrack* tr_ = nullptr;
    double p_ = 0;                              // Position in Frames der Datei
    double v_ = 0;                              // Geschwindigkeit, 1 = Originaltempo
    double old_p_ = 0, old_v_ = 0;              // auslaufender Lesekopf nach einem Sprung
    float g_ = 0, old_g_ = 0;
    bool play_ = false, prev_ = false, hotprev_ = false, was_touch_ = false;
    bool fade_ = false;                         // vor dem Laden: alter Track blendet noch aus
    double lin_ = -1, lout_ = -1;               // Loop in Sekunden
    bool lon_ = false, slip_ = false, quant_ = true, vinyl_ = true, rev_ = false, srev_ = false, shot_ = false;
    bool dev_ = false;                          // SLIP: Track ist abseits, sp_ läuft unhörbar weiter
    double sp_ = 0;
    int hot_i_ = -1;
    enum Mode { RUN, SCRATCH } mode_ = RUN;
    double x_ = 0, xv_ = 0;                     // geglätteter Teller: Weg und Geschwindigkeit
    double vp_ = 0, last_at_ = 0;               // Tellergeschwindigkeit
    double free_ = 0;                           // Weg des unberührten Tellers bei Pause
};
