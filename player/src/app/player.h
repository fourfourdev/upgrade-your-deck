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
#include "../library/played.h"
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
    HotCues::Cue was[HOTS];                     // Hot Cues, wie sie auf dem Stick stehen
    std::shared_ptr<const Bytes> art[2];        // Cover klein und groß: der Stick kann inzwischen weg sein
};
struct SyncState {
    bool on = false;
    bool pick = false;                          // das Tempo kam nicht vom Fader: er greift erst wieder, wenn er daran vorbeikommt
    bool fresh = true;                          // seit dem Verbinden hat der Fader seine Stellung noch nicht gemeldet
    bool align = false, moved = false, was_playing = false;
    double off = 0, quiet = 0;                  // gewollter Abstand zum Schlag des Masters (in Schlägen)
};
struct Loading { bool on = false; std::string title, err; double t = 0; };

class Player {
public:
    Player(double rate, const std::string& data_dir);
    ~Player();
    // Eigener Faden, das Lesen dauert. id: Kennung des Sticks
    bool open_stick(const std::string& root, const std::string& id);
    void close_stick(bool pulled);              // geladene Tracks laufen weiter
    size_t tracks() { std::lock_guard<std::mutex> l(mx); return lib.tracks().size(); }
    // ---- Audiofaden ----
    void audio(float* out4, int n, double t0) { Deck* d[DECKS]; for (int i = 0; i < DECKS; i++) d[i] = deck[i].get(); mix.process(d, out4, n, t0); }
    // ---- Bedienung ----
    void load(int d, uint32_t id);
    void set_tempo(int d, float fader);
    void faders_unknown();                      // Controller neu verbunden: die Tempofader können inzwischen woanders stehen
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
    // Maus und Touch auf den Screens; dafür zählt nur, was dort steht, nie ein offenes Einstellungsfenster
    void screen_key(Browse::Key k, int val);
    void screen_tap(int no, uint32_t id, bool open);
    void screen_load(uint32_t id, int d);
    void screen_find(const std::string& text);              // Suchen, Sortieren und Filtern laden nie einen Track
    void screen_sort(const std::string& by);
    void screen_fits(bool on);
    void screen_keep();                                     // jemand wischt: Library offen lassen
    void show_settings(bool on);
    void zoom_step(int n);                                  // nach rechts = hinein. Bei offener Library: zum nächsten Buchstaben
    void toggle_view();                                     // bei offener Liste: Leiste mit Sortierung und "Fits"
    void set_layer(int side, int d) { layer_[side] = d; }           // side 0/1, d = Decknummer 0..3
    int layer(int side) const { return layer_[side]; }
    void tick(double now);                      // etwa 50-mal je Sekunde
    // ---- Anzeige ----
    std::string state_json(double now);
    std::string track_json(uint32_t id);
    std::string browse_json();
    std::string rows_json(int from);
    void check_files(double secs);                          // sucht fehlende Dateien, höchstens so lange. Faden des Sticks, macht Pause, solange ein Track lädt
    Bytes cover(uint32_t id);
    void alert(const std::string& what, const std::string& text) { std::lock_guard<std::mutex> l(mx); alerts_[what] = text; }      // Streifen über alle Screens, leer = weg
    DeckView view(int d) { std::lock_guard<std::mutex> l(mx); return view_[d]; }
    int master() const { return master_; }

    // Hot Cues auf den Stick schreiben: Ordner für die Originale (leer = nie schreiben) und ob der Stick in Ordnung ist
    std::string backup_dir;
    std::function<bool(const std::string& root)> stick_ok;
    std::function<std::string(const std::string& root)> stick_id;
    std::function<void(const std::string&)> log;

    std::unique_ptr<Deck> deck[DECKS];
    Mixer mix;
    Library lib;                                // nur unter mx
    Settings settings;
    FxControl fx;                               // nur der Bedienfaden
    std::atomic<bool> ddj_ok{false};
    std::string note;                           // Meldung statt „kein Track“, wenn etwas fehlt (unter mx)
    std::mutex mx;
private:
    struct Job { int d; TrackInfo t; };
    bool find(uint32_t id, TrackInfo& t, std::shared_ptr<const Anlz>* a = nullptr, std::shared_ptr<const Bytes>* art = nullptr);     // vom Stick oder aus einem Deck
    void worker();
    void run_load(const Job& j);
    void run_sync(double now);
    void fail(int d, const std::string& err);
    Anlz read(const TrackInfo& t) { std::lock_guard<std::mutex> l(files_); return Library::anlz(t); }
    bool write_cue();                           // Ladefaden: einen wartenden Hot Cue auf den Stick, false = später wieder
    void tell(const std::string& s) { if (log && s != told_) log(s); told_ = s; }
    Browse browse_;
    Played played_;
    double tick_ = 0;
    std::map<uint32_t, std::string> broken_;    // Tracks, die nicht spielen, mit Grund (unter mx)
    std::vector<uint32_t> unchecked_;           // Dateien, nach denen noch niemand gesehen hat (unter mx)
    std::vector<uint32_t> shown_;               // stehen gerade auf den Screens und kommen zuerst dran (unter mx)
    std::set<uint32_t> on_decks();
    void look_first(int from);                  // mx gehalten
    std::map<std::string, std::string> alerts_;
    DeckView view_[DECKS];
    Loading loading_[DECKS];
    SyncState sync_[DECKS];
    int fader_of_[2] = {-1, -1};                // Deck, für das der linke und der rechte Tempofader zuletzt galten
    void take_fader(int d, float from, bool fresh);
    HotCues hots_;
    struct HotEdit { int d, pad, gen; double t; };
    std::mutex files_;                          // Analysedateien: nicht lesen, während eine getauscht wird
    bool flush_ = false;
    double flush_at_ = 0;
    std::string told_;
    std::string stick_;                         // Kennung des eingelesenen Sticks (unter mx)
    std::map<std::string, uint32_t> ids_;       // Track-Nummern gelten für den ganzen Lauf: zwei Sticks haben oft dieselben
    std::set<uint32_t> used_;
    std::vector<std::string> refused_;          // Tracks, deren Dateien anders aufgebaut sind (nur Ladefaden)
    std::map<std::string, double> later_;       // ging gerade nicht: frühestens dann wieder (nur Ladefaden)
    std::vector<HotEdit> hot_edits_;            // gedrückt, aber vom Audiofaden noch nicht ausgeführt
    std::atomic<bool> sync_on_[DECKS]{}, key_on_[DECKS]{};
    std::atomic<int> layer_[2], master_{0};
    std::atomic<int> fast_[DECKS]{};
    std::vector<uint32_t> list_[DECKS];         // Playlist, aus der das Deck geladen wurde
    std::deque<Job> jobs_;
    std::condition_variable cv_;
    std::thread th_;
    bool quit_ = false;
    std::shared_ptr<Audio> last_audio_[DECKS];
    long run_id_;
};
