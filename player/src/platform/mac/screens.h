// Welcher Bildschirm zeigt was. Nur die Regeln, ohne macOS, damit pruefen_mac sie überall prüfen kann.
// Rollen wie unter Windows: 0 = frei, 1 = linke Decks, 2 = rechte Decks, 3 = beide Seiten
#pragma once
#include <algorithm>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

struct Scr {
    std::string id;                             // bleibt gleich, auch wenn sich Lage oder Reihenfolge ändern
    int x = 0, y = 0, w = 0, h = 0;
    bool main = false, builtin = false;
    int turn = 0;                               // Grad
    int role = 0;
    bool window = false;                        // Hauptbildschirm: normales Fenster statt Vollbild
};
struct Kept { int role; bool window; std::string id; };

// Zwei gleiche Bildschirme können dieselbe Kennung melden: dann zählt die Reihenfolge von links nach rechts
inline void name_twins(std::vector<Scr>& v)
{
    std::vector<Scr*> p;
    for (auto& s : v) p.push_back(&s);
    std::stable_sort(p.begin(), p.end(), [](const Scr* a, const Scr* b) { return a->x != b->x ? a->x < b->x : a->y < b->y; });
    std::vector<std::string> seen;
    for (auto* s : p) {
        const int n = (int)std::count(seen.begin(), seen.end(), s->id);
        seen.push_back(s->id);
        if (n) s->id += "#" + std::to_string(n + 1);
    }
}
// Die zwei kleinsten Zusatzbildschirme von links nach rechts; nur einer: beide Seiten; keiner: Fenster auf dem Hauptbildschirm
inline void guess_roles(std::vector<Scr>& v)
{
    std::vector<Scr*> e;
    for (auto& s : v) { s.role = 0; s.window = s.main; if (!s.main) e.push_back(&s); }
    std::stable_sort(e.begin(), e.end(), [](const Scr* a, const Scr* b) { const long A = (long)a->w * a->h, B = (long)b->w * b->h; return A != B ? A < B : a->x < b->x; });
    if (e.size() >= 2) {
        if (e[1]->x < e[0]->x || (e[1]->x == e[0]->x && e[1]->y < e[0]->y)) std::swap(e[0], e[1]);
        e[0]->role = 1; e[1]->role = 2;
    } else if (e.size() == 1) e[0]->role = 3;
    else if (!v.empty()) v[0].role = 3;
}
// Nächste Rolle; hat sie schon ein anderer, tauschen die beiden
inline void next_role(std::vector<Scr>& v, size_t i)
{
    const int old = v[i].role, n = (old + 1) % 4;
    if (n) for (auto& s : v) if (s.role == n) s.role = old;
    v[i].role = n;
}
inline void swap_sides(std::vector<Scr>& v) { for (auto& s : v) s.role = s.role == 1 ? 2 : s.role == 2 ? 1 : s.role; }

inline std::string write_roles(const std::vector<Scr>& v)
{
    std::string o = "# Which screen shows what: role (1 left decks, 2 right decks, 3 both), window or full, screen\n";
    for (auto& s : v) if (s.role) o += std::to_string(s.role) + (s.window ? " window " : " full ") + s.id + "\n";
    return o;
}
inline std::vector<Kept> read_roles(const std::string& text)
{
    std::vector<Kept> v;
    std::istringstream f(text);
    for (std::string l; std::getline(f, l);) {
        std::istringstream w(l);
        std::string how, id;
        int role = 0;
        if (w >> role >> how >> id && role >= 1 && role <= 3 && (how == "window" || how == "full")) v.push_back({role, how == "window", id});
    }
    return v;
}
// Falsch, wenn ein gemerkter Bildschirm fehlt: dann wird neu gefragt
inline bool use_roles(std::vector<Scr>& v, const std::vector<Kept>& kept)
{
    if (kept.empty()) return false;
    std::vector<Scr> t = v;
    for (auto& s : t) { s.role = 0; s.window = s.main; }
    for (auto& k : kept) {
        auto it = std::find_if(t.begin(), t.end(), [&](const Scr& s) { return s.id == k.id; });
        if (it == t.end() || it->role || std::any_of(t.begin(), t.end(), [&](const Scr& s) { return s.role == k.role; })) return false;
        it->role = k.role; it->window = k.window;
    }
    v = t;
    return true;
}
inline const char* role_name(int r) { static const char* N[] = {"not used", "left decks (1 and 3)", "right decks (2 and 4)", "both sides"}; return N[r & 3]; }
inline std::string roles_text(const std::vector<Scr>& v)
{
    static const char* N[] = {"", "left decks", "right decks", "both sides"};
    std::string o;
    for (size_t i = 0; i < v.size(); i++) if (v[i].role) o += (o.empty() ? "" : ", ") + std::string(N[v[i].role]) + " on screen " + std::to_string(i + 1) + (v[i].window ? " (window)" : "");
    return o.empty() ? "none, open them in a browser yourself" : o;
}
// Liegt das Fenster auf diesem Bildschirm und füllt ihn? Oben darf ein Streifen für die Kamera frei bleiben
inline bool fills(const Scr& s, int x, int y, int w, int h)
{
    const int cx = x + w / 2, cy = y + h / 2;
    return cx >= s.x && cx < s.x + s.w && cy >= s.y && cy < s.y + s.h && w >= s.w - 4 && h >= s.h - 80;
}
