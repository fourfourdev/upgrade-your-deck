// Merkt sich, was in dieser Sitzung schon lief. Bleibt nach einem Neustart am selben Abend, danach ist wieder alles frisch.
#pragma once
#include <map>
#include <set>
#include "library.h"

class Played {
public:
    explicit Played(const std::string& file, double wall = -1);     // wall: Uhrzeit in Sekunden, nur für Tests
    static constexpr double NEED = 60, REST = 6 * 3600.0;           // so lange hörbar gelaufen; so lange Pause beendet die Sitzung
    // wahr: der Track gilt ab jetzt als gespielt. dt = Sekunden seit dem letzten Aufruf
    bool run(const TrackInfo& t, int deck, double dt, double wall = -1);
    bool has(const TrackInfo& t) const { return at_.count(t.stick + '\n' + t.path) != 0; }
private:
    static double clock();
    std::string file_;
    std::map<std::string, double> at_;
    struct { std::string id; double s = 0; } on_[8];
};
