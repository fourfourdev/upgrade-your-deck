// Blättern, Suchen und Sortieren, wie es die Monitore zeigen. Kein Bezug zu Tasten oder Netz.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <set>
#include "library.h"
#include "search.h"

class Browse {
public:
    enum Key { TURN, PRESS, BACK, VIEW, JUMP, BAR };        // JUMP: großer Schritt (SHIFT + Drehen), BAR: Leiste mit Sortierung und "Fits" (SHIFT + VIEW)
    explicit Browse(const Library& l);
    void reset(std::shared_ptr<const Index> ix = nullptr);  // nach Stickwechsel; die Liste dazu ist schon vorbereitet
    void key(Key k, int val, double now);                   // val: Schritte bzw. Deck 1..4
    // Maus und Touch: genau die angetippte Zeile, gezählt ab 0. Die Liste bleibt dabei stehen. id: Track, der dort zu sehen war, 0 = egal
    void tap(int no, uint32_t id, double now);
    void load(uint32_t id, int deck, double now);           // dieser Track aus der offenen Liste, wo die Markierung auch steht
    void find(const std::string& text, double now);         // sucht auf dem ganzen Stick; leer = zurück zur Liste davor. Lädt nie etwas
    void sort(Sort by, double now);                         // dieselbe Spalte noch einmal: andersherum
    void fits(bool on, double now);
    void reference(const FitRef& r, double now);            // laufend: woran "Fits" misst
    void keep(double now) { if (open(now)) until_ = std::max(until_, now + stay()); }       // jemand wischt gerade
    void close() { if (until_) { until_ = 0; menu_ = bar_ = false; seq_++; } }
    void tick(double now);                                  // Zeitablauf und Meldungen
    bool open(double now) const { return now < until_; }
    const std::vector<uint32_t>* list() const { return in_list() ? &view_ : nullptr; }      // so, wie sie gerade zu sehen ist
    int seq() const { return seq_; }
    int top() const { return top_; }
    std::string json(const std::set<uint32_t>& loaded) const;
    std::string rows_json(int from, int n, const std::set<uint32_t>& loaded) const;         // beim Wischen: andere Zeilen derselben Liste
    void say(const std::string& text, const char* kind, double now, double secs);
    std::function<void(int deck, uint32_t id)> on_load;
    std::function<void()> on_settings;
    std::function<bool(const TrackInfo&)> played;           // lief schon in dieser Sitzung
    std::function<std::string(const TrackInfo&)> broken;    // warum er nicht spielt, leer = spielt
    void touch() { seq_++; }
private:
    static constexpr int ROWS = 12;
    static constexpr double OPEN_S = 30, SEARCH_S = 180;
    static constexpr uint32_t ALL = 0xFFFFFFFF, FOUND = 0xFFFFFFFE;
    struct Lvl { uint32_t id; int sel; };
    struct Order { Sort by = Sort::ORDER; bool down = false; };
    bool in_list() const { return list_ || !text_.empty(); }
    uint32_t list_id() const { return text_.empty() && list_ ? list_->id : FOUND; }
    double stay() const { return text_.empty() ? OPEN_S : SEARCH_S; }
    std::vector<const Node*> kids() const;
    void make(uint32_t keep);                               // Liste neu zusammenstellen, Markierung bleibt auf diesem Track
    void select(int i);
    int step(int v, double now);                            // schnelles Drehen in langen Listen springt weiter
    void jump(int dir);
    std::string group(uint32_t id) const;                   // Anfangsbuchstabe, Tempo, Tonart ... je nach Sortierung
    std::vector<int> bar_items() const;                     // 0 = Fits, sonst Sort + 1
    void bar_press(double now);
    std::string row(uint32_t id, int no, const std::set<uint32_t>& on) const;
    std::string rows(const std::vector<uint32_t>& v, int top, int n, const std::set<uint32_t>& on) const;
    const Library& lib_;
    std::shared_ptr<const Index> ix_;
    Node all_;                                              // "All tracks"
    std::vector<Lvl> path_{{0, 0}};
    const Node* list_ = nullptr;
    std::string text_;                                      // Suchtext, wie getippt
    std::vector<uint32_t> view_;
    std::map<uint32_t, Order> order_;                       // je Playlist gemerkt, solange der Player läuft
    uint32_t back_ = 0;                                     // markierter Track vor der Suche
    FitRef ref_, now_ref_, live_;                           // womit gefiltert wurde, was auf dem Knopf steht, was gerade läuft
    bool fits_ = false;
    int sel_ = 0, top_ = 0, msel_ = 0, bsel_ = 0, seq_ = 0, rev_ = 0;
    bool menu_ = false, bar_ = false;
    double until_ = 0, quiet_ = 0, w0_ = 0, w1_ = 0, msg_end_ = 0, used_ = 0, spin_t_ = 0, spin_ = 0;
    std::string msg_, kind_;
};
std::string jstr(const std::string& s);                     // Text als JSON
