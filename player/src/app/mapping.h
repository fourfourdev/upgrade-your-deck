// Belegung eines Controllers aus controllers\*.txt: welche MIDI-Nachricht was bedeutet und welche Lampe was zeigt.
#pragma once
#include <map>
#include <set>
#include "../ddj/jogscreen.h"
#include "../core/mixer.h"
#include "../ddj/leds.h"

enum class Act : uint8_t {
    NONE,
    // Regler, 0..1; auch als Endlosregler
    TEMPO, TRIM, HIGH, MID, LOW, FADER, COLOR, CROSSFADER, MASTER_LEVEL, HP_MIX, HP_LEVEL, FX_LEVEL,
    // Drehgeber, Schritte
    BROWSE_TURN, ZOOM, JOG_TURN,
    // Tasten
    JOG_TOUCH, PLAY, CUE, TO_START, TRACK_SEARCH, FAST_SEARCH, SYNC, MASTER, LOOP_IN, LOOP_OUT, LOOP_HALF, LOOP_DOUBLE, LOOP_IN_HALF, LOOP_OUT_DOUBLE, CUE_CALL, LOOP_TOGGLE, RELOOP, QUANTIZE, SLIP, VINYL,
    SLIP_REVERSE, REVERSE, HEADPHONES, MASTER_TEMPO, KEY_SYNC, KEY_RESET, TEMPO_RANGE, TEMPO_RESET, XF_SIDE, HOT_CUE, HOT_CUE_DELETE, BEAT_JUMP, BEAT_LOOP, SHOW_DECK, SWITCH_DECK,
    SHIFT, FX_ON, FX_TOGGLE, FX_TARGET, FX_SELECT, FX_NEXT, FX_BEAT, FX_LEVEL_STEP, FX_TAP, FX_AUTO, COLOR_FX, COLOR_FX_SELECT, BROWSE_PRESS, LOAD, BROWSE_BACK, BROWSE_VIEW, VIEW
};
struct Assign {
    Act act = Act::NONE;
    uint8_t deck = 0;                           // 0..3; 4 und 5 = das gerade links oder rechts gewählte
    bool held = false;                          // auch das Loslassen zählt
    bool reversed = false;
    uint8_t back = 0;                           // sendet Schritte: so sieht ein Schritt zurück aus (7F, 3F oder 41 hex); 0 = sendet die Stellung
    uint8_t part = 0, base = 0;                 // 14-Bit-Regler: 1 oberer, 2 unterer Teil; base = Nummer des oberen
    double val = 0;
    int line = 0;
};
struct Mapping {
    std::string file, name, midi, audio;
    int vid = 0, pid = 0;
    int outs[4] = {0, 1, 2, 3};                 // Master L R, Kopfhörer L R, ab 0
    double steps = 0;                           // Schritte je Umdrehung des Jogtellers
    bool unlock = false, jog_hid = false, jog_displays = false, fx_display = false, jog_info = false, cue_colors = false;     // Teile, die für ein Gerät im Code stehen, in der Datei mit Namen eingeschaltet
    Model model = Model::DDJ1000;               // für welches Gerät diese Teile sind
    std::vector<Assign> at = std::vector<Assign>(2 * 2 * 16 * 128);
    std::vector<Lamp> lamps;
    std::vector<LevelStep> scale;               // Pegelanzeige: ab welchem Pegel welcher Wert
    static int slot(bool shift, bool knob, int ch, int num) { return (shift ? 4096 : 0) + (knob ? 2048 : 0) + ch * 128 + num; }
    const Assign& find(bool shift, bool knob, int ch, int num) const { return at[slot(shift, knob, ch, num)]; }
    std::string missing() const;                // was dieser Controller nicht hat, für die Meldung beim Start; leer = alles da
    std::string needed() const;                 // was zum Auflegen fehlt
    static std::string label(const Assign& a);  // „play, deck 1“
    int controls() const { int n = 0; for (auto& a : at) n += a.act != Act::NONE && a.part != 2; return n; }

    static Mapping parse(const std::string& text, const std::string& file, std::vector<std::string>& err);      // err: „Datei, line 12: Grund“
    static Mapping load(const fs::path& p, std::vector<std::string>& err);
    static std::vector<fs::path> files(const fs::path& dir);            // alle *.txt, ohne die mit _ am Anfang
};

// Sagt zu jeder Nachricht, was sie laut Controller-Datei ist, und merkt sich, was noch nie kam. Reihenfolge egal.
class NameMonitor {
public:
    explicit NameMonitor(Mapping m) : m_(std::move(m)) {}
    std::string midi(uint8_t st, uint8_t n, uint8_t v, double now);     // fertige Zeilen oder leer
    std::string flush(double now);                                      // Regler und Drehgeber, sobald sie ruhen
    std::string open() const;                                           // was zum Auflegen gehört und noch nicht kam
private:
    struct Move { const Assign* a; double last; int lo, hi, v; long sum; };
    Mapping m_;
    bool shift_ = false;
    std::map<int, Move> moves_;
    std::set<std::string> seen_;
};

// Zeigt ankommende Nachrichten so, wie sie in der Datei stehen müssen. Ein gedrehter Regler gibt eine Zeile, sobald er ruht.
class MidiMonitor {
public:
    std::string midi(uint8_t st, uint8_t n, uint8_t v, double now);
    std::string flush(double now, bool force = false);
private:
    int st_ = -1, n_ = -1, low_ = -1;
    double t_ = 0;
    std::vector<uint8_t> v_;
};
