// Verbindet Bibliothek, Decks, Mischpult, Jog-Displays und Oberfläche. Kennt weder Windows noch den Treiber.
#pragma once
#include <array>
#include <condition_variable>
#include <deque>
#include <functional>
#include <thread>
#include "../core/mixer.h"
#include "../ddj/jogscreen.h"
#include "../library/browse.h"
#include "settings.h"
#include "beatfx_ctl.h"
#include "hotcues.h"

struct DeckView {                               // was die Bedienseite über ein Deck weiß
    uint32_t id = 0;
    TrackInfo info;
    std::shared_ptr<const Anlz> anlz;
    int range = 0;                              // 0..3 = ±6, 10, 16, WIDE
    float fader = 0.5f;                         // Tempofader 0..1, unten = schneller
    uint8_t color[HOTS] = {0};
    int gen = 0;                                // zählt Ladevorgänge, für die Jog-Displays
};
struct SyncState {
    bool on = false;
    bool pick = false;                          // nach SYNC: der Fader greift erst wieder, wenn er am Tempo vorbeikommt
    bool align = false, moved = false, was_playing = false;
    double off = 0, quiet = 0, last_f = 0;      // gewollter Abstand zum Schlag des Masters (in Schlägen)
};
struct Loading { bool on = false; std::string title, err; double t = 0; };

class Player {
public:
    Player(double rate, const std::string& data_dir);
    ~Player();
    bool open_stick(const std::string& root);
    // ---- Audiofaden ----
    void audio(float* out4, int n, double t0) { Deck* d[DECKS]; for (int i = 0; i < DECKS; i++) d[i] = deck[i].get(); mix.process(d, out4, n, t0); }
    // ---- Bedienung ----
    void load(int d, uint32_t id);
    void set_tempo(int d, float fader);
    void next_range(int d);
    void reset_tempo(int d);                    // auf 0 %; der Fader greift erst wieder, wenn er dort vorbeikommt
    void hot(int d, int pad, bool down, bool shift);
    void op(int d, Deck::Op o, double val = 0) { deck[d]->send(o, val); }
    void sync(int d);
    void key_sync(int d);                       // Tonart an den Master anpassen, noch einmal: zurück
    void key_reset(int d) { key_on_[d] = false; deck[d]->send(Deck::KEY, 0); }
    bool key_synced(int d) const { return key_on_[d]; }
    void make_master(int d) { if (deck[d]->playing) master_ = d; }
    bool synced(int d) const { return sync_on_[d]; }
    double loop_beats(int d);                   // Länge des Loops in Schlägen, 0 = keiner
    void track_search(int d, int dir);          // -1: an den Anfang, dort noch einmal: voriger Track; +1: nächster aus der Playlist
    void cue_call(int d, int dir);
    void fast_search(int d, int dir) { fast_[d] = dir; }            // gedrückt halten: schnell vor oder zurück
    double fx_bpm(double now);                  // Tempo, das für die Beat FX gilt
    void browse_key(Browse::Key k, int val);
    void zoom_step(int n) { zoom_ += n; }
    void toggle_view() { settings.toggle_view(); }
    void set_layer(int side, int d) { layer_[side] = d; }           // side 0/1, d = Decknummer 0..3
    int layer(int side) const { return layer_[side]; }
    void tick(double now);                      // etwa 50-mal je Sekunde
    // ---- Anzeige ----
    std::string state_json(double now);
    std::string track_json(uint32_t id);
    std::string mini_json(uint32_t id);
    std::string browse_json();
    Bytes cover(uint32_t id);
    DeckView view(int d) { std::lock_guard<std::mutex> l(mx); return view_[d]; }
    int master() const { return master_; }

    // Hot Cues auf den Stick schreiben: Ordner für die Originale (leer = nie schreiben) und ob der Stick in Ordnung ist
    std::string backup_dir;
    std::function<bool(const std::string& root)> stick_ok;
    std::function<void(const std::string&)> log;

    std::unique_ptr<Deck> deck[DECKS];
    Mixer mix;
    Library lib;
    Settings settings;
    FxControl fx;                               // nur der Bedienfaden
    std::atomic<bool> ddj_ok{false};
    std::string note;                           // Meldung statt „kein Track“, wenn etwas fehlt (unter mx)
    std::mutex mx;
private:
    struct Job { int d; uint32_t id; };
    void worker();
    void run_load(const Job& j);
    void run_sync(double now);
    void fail(int d, const std::string& err);
    Anlz read(const TrackInfo& t) { std::lock_guard<std::mutex> l(files_); return lib.anlz(t); }
    bool write_cue();                           // Ladefaden: einen wartenden Hot Cue auf den Stick, false = später wieder
    void tell(const std::string& s) { if (log && s != told_) log(s); told_ = s; }
    Browse browse_;
    DeckView view_[DECKS];
    Loading loading_[DECKS];
    SyncState sync_[DECKS];
    HotCues hots_;
    struct HotEdit { int d, pad, gen; double t; };
    std::mutex files_;                          // Analysedateien: nicht lesen, während eine getauscht wird
    bool flush_ = false;
    double flush_at_ = 0;
    std::string told_;
    std::vector<std::string> refused_;          // Tracks, deren Dateien anders aufgebaut sind (nur Ladefaden)
    std::vector<HotEdit> hot_edits_;            // gedrückt, aber vom Audiofaden noch nicht ausgeführt
    std::atomic<bool> sync_on_[DECKS]{}, key_on_[DECKS]{};
    std::atomic<int> layer_[2], master_{0}, zoom_{0};
    std::atomic<int> fast_[DECKS]{};
    std::vector<uint32_t> list_[DECKS];         // Playlist, aus der das Deck geladen wurde
    std::deque<Job> jobs_;
    std::condition_variable cv_;
    std::thread th_;
    bool quit_ = false;
    std::shared_ptr<Audio> last_audio_[DECKS];
    long run_id_;
};
