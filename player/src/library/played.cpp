#include "played.h"
#include <algorithm>

double Played::clock() { return (double)std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

// Eine Zeile je Track: Zeit, Kennung des Sticks, Pfad, mit Tabulator dazwischen
Played::Played(const std::string& file, double wall) : file_(file)
{
    if (wall < 0) wall = clock();
    double last = 0;
    std::ifstream f(upath(file));
    for (std::string l; std::getline(f, l);) {
        const size_t a = l.find('\t'), b = a == std::string::npos ? a : l.find('\t', a + 1);
        if (b == std::string::npos) continue;
        const double t = atof(l.c_str());
        if (t > wall + 60) continue;                    // Uhr verstellt
        if (t - last > REST) at_.clear();
        last = t;
        at_[l.substr(a + 1, b - a - 1) + '\n' + l.substr(b + 1)] = t;
    }
    f.close();
    if (wall - last > REST) at_.clear();
    if (at_.empty()) { std::error_code e; fs::remove(upath(file), e); }
}

bool Played::run(const TrackInfo& t, int d, double dt, double wall)
{
    auto& o = on_[clampv(d, 0, 7)];
    const std::string id = t.stick + '\n' + t.path;
    if (o.id != id) { o.id = id; o.s = 0; }
    const double need = t.dur > 0 ? std::min(NEED, t.dur * 0.5) : NEED;
    const bool was = o.s >= need;
    o.s += clampv(dt, 0.0, 1.0);
    if (was || o.s < need) return false;
    const bool fresh = !at_.count(id);
    at_[id] = wall < 0 ? clock() : wall;
    std::ofstream f(upath(file_), std::ios::binary | std::ios::app);
    char b[32];
    snprintf(b, sizeof b, "%.0f", at_[id]);
    f << b << '\t' << t.stick << '\t' << t.path << '\n';
    return fresh;
}
