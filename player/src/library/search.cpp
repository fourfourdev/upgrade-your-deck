#include "search.h"
#include <algorithm>
#include <climits>
#include <numeric>

static const char* NAMES[SORTS] = {"order", "title", "artist", "bpm", "key", "time", "date"};
const char* sort_name(Sort s) { return NAMES[(int)s]; }
Sort sort_of(const std::string& n) { for (int i = 0; i < SORTS; i++) if (n == NAMES[i]) return (Sort)i; return Sort::ORDER; }

namespace {
// U+00C0 bis U+017F: Grundbuchstabe, 1 = ae, 2 = oe, 3 = ss, 4 = th, 5 = ij, ' ' = Zeichen
const char LATIN[] =
    "aaaaaa" "\1" "ceeeeiiii" "dnooooo" " " "ouuuuy" "\4\3"
    "aaaaaa" "\1" "ceeeeiiii" "dnooooo" " " "ouuuuy" "\4y"
    "aaaaaa" "cccccccc" "dddd" "eeeeeeeeee" "gggggggg" "hhhh" "iiiiiiiiii" "\5\5" "jj" "kkk" "llllllllll" "nnnnnnnnn" "oooooo" "\2\2" "rrrrrr" "ssssssss" "tttttt" "uuuuuuuuuuuu" "ww" "yyy" "zzzzzz" "s";
static_assert(sizeof LATIN - 1 == 0x180 - 0xC0, "ein Eintrag je Zeichen");

uint32_t next(const std::string& s, size_t& i)          // Text ist schon gültiges UTF-8 (siehe util.h), trotzdem nie über das Ende hinaus
{
    const uint8_t c = (uint8_t)s[i++];
    int n = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
    uint32_t v = n == 0 ? c : n == 1 ? c & 31 : n == 2 ? c & 15 : c & 7;
    while (n-- && i < s.size()) v = v << 6 | ((uint8_t)s[i++] & 63);
    return v;
}
void put(std::string& o, uint32_t c)
{
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
    else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
}
std::vector<std::string> words(const std::string& s)
{
    std::vector<std::string> w;
    for (size_t i = 0; i < s.size();) {
        const size_t e = std::min(s.find(' ', i), s.size());
        if (e > i) w.push_back(s.substr(i, e - i));
        i = e + 1;
    }
    return w;
}
}

std::string fold(const std::string& s, bool german)
{
    std::string o;
    auto space = [&] { if (!o.empty() && o.back() != ' ') o += ' '; };
    for (size_t i = 0; i < s.size();) {
        uint32_t c = next(s, i);
        if (c < 0x80) {
            if (c >= 'A' && c <= 'Z') o += (char)(c + 32);
            else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) o += (char)c;
            else if (c != '\'' && c != '`') space();                    // don't = dont
        } else if (c >= 0x300 && c < 0x370) {                           // Akzent als eigenes Zeichen, so schreibt es der Mac
            if (german && c == 0x308 && !o.empty() && (o.back() == 'a' || o.back() == 'o' || o.back() == 'u')) o += 'e';
        } else if (c >= 0xC0 && c < 0x180) {
            const char k = LATIN[c - 0xC0];
            if (german && (c == 0xC4 || c == 0xD6 || c == 0xDC || c == 0xE4 || c == 0xF6 || c == 0xFC)) { o += k; o += 'e'; }
            else if (k == 1) o += "ae"; else if (k == 2) o += "oe"; else if (k == 3) o += "ss"; else if (k == 4) o += "th"; else if (k == 5) o += "ij";
            else if (k == ' ') space(); else o += k;
        } else if (c >= 0x218 && c <= 0x21B) o += c < 0x21A ? 's' : 't';                                   // rumänisch
        else if (c == 0x1E9E) o += "ss";
        else if (c >= 0x410 && c <= 0x42F) put(o, c == 0x419 ? 0x438 : c + 32);                             // kyrillisch, Й = и
        else if (c >= 0x400 && c <= 0x45F && (c < 0x410 || c > 0x44F)) { c = c < 0x410 ? c + 80 : c; put(o, c == 0x451 ? 0x435 : c); }      // Ё = е
        else if (c == 0x439) put(o, 0x438);
        else if (c >= 0x391 && c <= 0x3A9) put(o, c + 32);                                                  // griechisch
        else if (c == 0x2019 || c == 0x2018 || c == 0xB4) continue;                                         // schräger Apostroph
        else if (c < 0xC0 || (c >= 0x2000 && c < 0x2C00) || (c >= 0x3000 && c < 0x3005)) space();            // Striche, Anführungszeichen, Symbole
        else put(o, c);
    }
    while (!o.empty() && o.back() == ' ') o.pop_back();
    return o;
}

int camelot(const std::string& k)
{
    int n = 0;
    size_t i = 0;
    while (i < k.size() && i < 2 && k[i] >= '0' && k[i] <= '9') n = n * 10 + k[i++] - '0';
    if (n) {
        if (n > 12 || i + 1 != k.size()) return -1;
        const char c = (char)(k[i] | 32);
        if (c == 'a' || c == 'b') return (n - 1) * 2 + (c == 'b');
        if (c == 'm' || c == 'd') return (n + 6) % 12 * 2 + (c == 'd');      // Open Key: 1m = 8A
        return -1;
    }
    if (k.empty() || k[0] < 'A' || k[0] > 'G') return -1;
    static const int TONE[7] = {9, 11, 0, 2, 4, 5, 7};
    int t = TONE[k[0] - 'A'];
    bool minor = false;
    for (i = 1; i < k.size(); i++) {
        if (k[i] == '#') t++;
        else if (k[i] == 'b') t--;
        else if (k[i] == 'm' && k.compare(i, 3, "maj")) { minor = true; break; }
        else break;
    }
    t = (t + (minor ? 3 : 0) + 12) % 12;                // Moll über die parallele Dur-Tonart
    return (t * 7 + 7) % 12 * 2 + (minor ? 0 : 1);      // C-Dur = 8B
}
std::string camelot_name(int k) { return k < 0 ? "" : std::to_string(k / 2 + 1) + (k % 2 ? "B" : "A"); }
bool keys_fit(int a, int b)
{
    if (a < 0 || b < 0) return false;
    const int d = (a / 2 - b / 2 + 12) % 12;
    return a % 2 == b % 2 ? d == 0 || d == 1 || d == 11 : d == 0;
}

void Index::build(const Library& lib)
{
    rows_.clear(); at_.clear(); all_.clear();
    dates_ = false;
    std::vector<const TrackInfo*> t;
    std::vector<std::string> artist;
    for (auto& [id, x] : lib.tracks()) {
        Row r;
        r.title = fold(x.title);
        artist.push_back(fold(x.artist));
        r.text = r.title + ' ' + artist.back();
        r.german = fold(x.title, true) + ' ' + fold(x.artist, true);
        if (r.german == r.text) r.german.clear();
        r.artist = artist.back().substr(0, 4); r.month = x.added.substr(0, 7);
        r.key = camelot(x.key); r.bpm = (float)x.bpm; r.dur = x.dur;
        if (!x.added.empty()) dates_ = true;
        at_[id] = (uint32_t)rows_.size();
        rows_.push_back(std::move(r));
        t.push_back(&x);
        all_.push_back(id);
    }
    const int n = (int)rows_.size();
    std::vector<int> o(n);
    // Je Spalte bekommt jeder Track seinen Platz. Sortieren heißt später nur noch, Zahlen zu vergleichen. INT_MAX = keine Angabe
    auto rank = [&](Sort s, auto less, auto none) {
        std::iota(o.begin(), o.end(), 0);
        std::sort(o.begin(), o.end(), [&](int a, int b) { return less(a, b) || (!less(b, a) && a < b); });
        int p = 0;
        for (int i = 0; i < n; i++) { if (i && less(o[i - 1], o[i])) p++; rows_[o[i]].rank[(int)s] = none(o[i]) ? INT_MAX : p; }
    };
    rank(Sort::TITLE, [&](int a, int b) { return rows_[a].title < rows_[b].title; }, [&](int a) { return rows_[a].title.empty(); });
    rank(Sort::ARTIST, [&](int a, int b) { return artist[a] < artist[b]; }, [&](int a) { return artist[a].empty(); });
    rank(Sort::BPM, [&](int a, int b) { return rows_[a].bpm < rows_[b].bpm; }, [&](int a) { return rows_[a].bpm <= 0; });
    rank(Sort::KEY, [&](int a, int b) { return rows_[a].key < rows_[b].key; }, [&](int a) { return rows_[a].key < 0; });
    rank(Sort::TIME, [&](int a, int b) { return t[a]->dur < t[b]->dur; }, [&](int a) { return t[a]->dur <= 0; });
    rank(Sort::DATE, [&](int a, int b) { return t[a]->added < t[b]->added; }, [&](int a) { return t[a]->added.empty(); });
    sort(all_, Sort::TITLE, false);
}

bool Index::fits(uint32_t id, const FitRef& f) const
{
    const Row* r = row(id);
    if (!r || !f.usable()) return false;
    if (f.key >= 0 && !keys_fit(r->key, f.key)) return false;
    return f.bpm <= 0 || (r->bpm >= f.lo() - 0.005 && r->bpm <= f.hi() + 0.005);
}

std::vector<uint32_t> Index::find(const std::vector<uint32_t>& from, const std::string& text) const
{
    const std::vector<std::string> w = words(fold(text));
    if (w.empty()) return from;
    // Beste zuerst: Titel beginnt so, dann alle Wörter stehen am Wortanfang, dann der Rest
    std::vector<uint32_t> best[3];
    const std::string whole = fold(text);
    for (uint32_t id : from) {
        const Row* r = row(id);
        if (!r) continue;
        for (const std::string* s : {&r->text, &r->german}) {
            bool all = !s->empty(), start = true;
            for (size_t k = 0; all && k < w.size(); k++) {
                size_t p = s->find(w[k]);
                all = p != std::string::npos;
                while (p != std::string::npos && p && (*s)[p - 1] != ' ') p = s->find(w[k], p + 1);
                start &= p != std::string::npos;
            }
            if (!all) continue;
            best[!start ? 2 : s->compare(0, whole.size(), whole) ? 1 : 0].push_back(id);
            break;
        }
    }
    for (int i : {1, 2}) best[0].insert(best[0].end(), best[i].begin(), best[i].end());
    return std::move(best[0]);
}

void Index::sort(std::vector<uint32_t>& v, Sort by, bool down) const
{
    if (by == Sort::ORDER) { if (down) std::reverse(v.begin(), v.end()); return; }
    struct K { int none, a, b; uint32_t id; };
    std::vector<K> k;
    k.reserve(v.size());
    for (uint32_t id : v) {
        const Row* r = row(id);
        const int x = r ? r->rank[(int)by] : INT_MAX;
        k.push_back({x == INT_MAX, down && x != INT_MAX ? -x : x, r ? r->rank[(int)Sort::TITLE] : INT_MAX, id});
    }
    std::stable_sort(k.begin(), k.end(), [](const K& x, const K& y) { return x.none != y.none ? x.none < y.none : x.a != y.a ? x.a < y.a : x.b < y.b; });
    for (size_t i = 0; i < k.size(); i++) v[i] = k[i].id;
}

std::string Index::group(uint32_t id, Sort by) const
{
    const Row* r = row(id);
    if (!r || by == Sort::ORDER) return "";
    if (by == Sort::BPM) return r->bpm > 0 ? std::to_string((int)(r->bpm + 0.05f)) : "";
    if (by == Sort::KEY) return camelot_name(r->key);
    if (by == Sort::TIME) return r->dur > 0 ? std::to_string(r->dur / 60) + " min" : "";
    if (by == Sort::DATE) return r->month;
    const std::string& s = by == Sort::TITLE ? r->title : r->artist;
    if (s.empty()) return "";
    const uint8_t c = (uint8_t)s[0];
    if (c >= '0' && c <= '9') return "0-9";
    if (c < 0x80) return std::string(1, (char)(c - 32));
    return s.substr(0, c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4);
}
