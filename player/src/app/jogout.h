// Entscheidet, welcher Bericht als Nächstes an die Jog-Displays geht.
#pragma once
#include <deque>
#include "player.h"

class JogOut {
public:
    explicit JogOut(Player& p) : p_(p) {}
    void use(Model m) { m_ = m; reset(); }
    void reset() { started_ = false; }          // nach dem Freischalten: alles neu senden
    bool next(double now, Report& out);         // falsch: gerade nichts zu senden
    static jog::Live live(Player& p, int d, const DeckView& v);
private:
    void queue(int d, const DeckView& v, double now);
    static void add(std::deque<Report>& q, const Reports& r) { q.insert(q.end(), r.begin(), r.end()); }
    Player& p_;
    Model m_ = Model::DDJ1000;
    bool started_ = false;
    struct D { std::deque<Report> q, late; double late_t = 0, due = 0; int gen = 0; uint32_t hots = 0; DeckView v; double v_t = -1; } d_[DECKS];
    int turn_ = 0, part_ = 0;
};
