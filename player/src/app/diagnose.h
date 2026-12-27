// Geführte Aufnahme eines unbekannten Controllers: ein Schritt je Taste oder Regler, daraus Bericht und Entwurf für die Controller-Datei.
// Kennt weder Windows noch Dateien, damit es sich ohne Gerät prüfen lässt.
#pragma once
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include "../util.h"

struct DiagStep {
    enum Kind : uint8_t { REST, BUTTON, KNOB, TURN, FREE } kind = FREE;     // REST: nichts anfassen; TURN: nur im Uhrzeigersinn; FREE: nur aufzeichnen
    std::string action, text, part;                                         // action wie in der Controller-Datei, etwa „play 1“
};
struct DiagInfo { std::string name, midi, audio, usb; };

class Diagnose {
public:
    static std::vector<DiagStep> parse(const std::string& text, std::vector<std::string>& err);
    explicit Diagnose(std::vector<DiagStep> s) : steps_(std::move(s)), got_(steps_.size()) {}

    void midi(uint8_t st, uint8_t n, uint8_t v, double now);
    void sysex(const uint8_t* m, int n);
    bool hid(int dev, const uint8_t* r, int n);         // true, wenn sich etwas geändert hat
    void note(const std::string& s);

    bool done(double now) const;                        // Schritt erkennbar fertig: alles losgelassen und Ruhe
    void go(int i, double now);                         // zu Schritt i (ab 0); ein wiederholter Schritt fängt leer an
    int at() const { return at_; }
    int count() const { return (int)steps_.size(); }
    const DiagStep& step() const { return steps_[at_]; }
    bool finished() const { return at_ >= count(); }
    std::string heard(int i) const;                     // kurz, was in diesem Schritt ankam
    int silent() const;                                 // Schritte, die an der Reihe waren und nichts ergeben haben

    std::string report() const;
    std::string draft(const DiagInfo& d) const;         // Entwurf für controllers\*.txt

private:
    struct Msg { int st, n; std::vector<uint8_t> v; bool down = false; long count = 0; };
    struct Got {
        bool seen = false;                              // war an der Reihe
        std::vector<Msg> msg;                           // in der Reihenfolge des Eintreffens
        std::vector<std::string> sysex, notes;
        std::map<int, std::set<int>> hid;               // Gerät -> Bytes, die sich geändert haben
        double last = 0;
    };
    struct Pick { int st = -1, n = -1, low = 0, back = 0; bool reversed = false, shifted = false; long sum = 0; };
    static bool is_low(const Got& g, const Msg& m);
    bool idle(const Msg& m) const;                      // kommt auch, wenn niemand etwas anfasst
    bool is_shift(const Msg& m) const;
    Pick pick(int i) const;
    std::string heard_(int i) const;

    mutable std::mutex m_;
    std::vector<DiagStep> steps_;
    std::vector<Got> got_;
    int at_ = 0, late_ = -1;                            // late_: der Regler-Schritt davor, dessen Nachzügler noch zu ihm gehören
    std::set<std::pair<int, int>> idle_, shift_;
    std::map<int, Bytes> last_hid_;
};
