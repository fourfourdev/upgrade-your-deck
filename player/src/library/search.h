// Suchen, Sortieren und "Fits" über alle Tracks eines Sticks. Einmal beim Einlesen vorbereitet, danach nur noch gelesen.
#pragma once
#include <unordered_map>
#include "library.h"

enum class Sort { ORDER, TITLE, ARTIST, BPM, KEY, TIME, DATE };
constexpr int SORTS = 7;
const char* sort_name(Sort s);                      // "order", "title", ... wie in der Oberfläche
Sort sort_of(const std::string& name);              // unbekannt = ORDER

// Kleinbuchstaben ohne Akzente, Satzzeichen werden Leerzeichen. german: ä, ö, ü als ae, oe, ue statt a, o, u
std::string fold(const std::string& utf8, bool german = false);
int camelot(const std::string& key);                // 8A = 14, 8B = 15 ... (Nummer - 1) * 2 + Buchstabe, -1 = unbekannt
std::string camelot_name(int k);
bool keys_fit(int a, int b);                        // gleich, Nachbar oder Dur/Moll-Partner

// Woran "Fits" misst: das laufende Master-Deck, mit seinem jetzigen Tempo und seiner jetzigen Tonart
struct FitRef {
    int deck = 0;                                   // 1..4, 0 = nichts läuft
    int key = -1;
    double bpm = 0;
    static constexpr double TEMPO = 0.06;           // so weit darf das Tempo weg sein, ohne den Bereich von 6 % zu verlassen
    double lo() const { return bpm / (1 + TEMPO); }
    double hi() const { return bpm / (1 - TEMPO); }
    bool usable() const { return deck && (key >= 0 || bpm > 0); }
};

class Index {
public:
    void build(const Library& lib);
    const std::vector<uint32_t>& all() const { return all_; }       // alle Tracks nach Titel
    bool dates() const { return dates_; }
    bool fits(uint32_t id, const FitRef& r) const;
    // Teilwörter in beliebiger Reihenfolge, in Titel und Künstler. Leer = alle
    std::vector<uint32_t> find(const std::vector<uint32_t>& from, const std::string& text) const;
    // ORDER lässt die Reihenfolge, wie sie ist. Ohne Angabe (kein Tempo, kein Datum ...) stehen Tracks immer am Ende
    void sort(std::vector<uint32_t>& v, Sort by, bool down) const;
    std::string group(uint32_t id, Sort by) const;                  // Sprungmarke: Anfangsbuchstabe, ganzes Tempo, Tonart, Minute, Monat
private:
    struct Row { std::string text, title, german, artist, month; int rank[SORTS] = {0}; int key = -1, dur = 0; float bpm = 0; };
    const Row* row(uint32_t id) const { auto i = at_.find(id); return i == at_.end() ? nullptr : &rows_[i->second]; }
    std::vector<Row> rows_;
    std::unordered_map<uint32_t, uint32_t> at_;
    std::vector<uint32_t> all_;
    bool dates_ = false;
};
