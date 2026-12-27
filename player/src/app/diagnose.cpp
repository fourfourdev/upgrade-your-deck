#include "diagnose.h"
#include <algorithm>
#include <cstdarg>
#include <sstream>

static std::string form(const char* f, ...)
{
    char b[300];
    va_list a;
    va_start(a, f);
    vsnprintf(b, sizeof b, f, a);
    va_end(a);
    return b;
}
static std::string trim(const std::string& s)
{
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
static std::string pad(std::string s, size_t n) { if (s.size() < n) s.resize(n, ' '); return s; }

// „button  play 1 | PLAY, left deck“; [Überschrift]; # Kommentar
std::vector<DiagStep> Diagnose::parse(const std::string& text, std::vector<std::string>& err)
{
    std::vector<DiagStep> v;
    std::istringstream in(text.rfind("\xEF\xBB\xBF", 0) == 0 ? text.substr(3) : text);
    std::string s, part;
    for (int line = 1; std::getline(in, s); line++) {
        s = trim(s);
        if (s.empty() || s[0] == '#') continue;
        if (s[0] == '[') { part = trim(s.substr(1, s.find(']') - 1)); continue; }
        const size_t bar = s.find('|');
        std::istringstream left(s.substr(0, bar));
        std::string kind, w;
        DiagStep d;
        left >> kind;
        while (left >> w) d.action += (d.action.empty() ? "" : " ") + w;
        d.part = part;
        if (bar != std::string::npos) d.text = trim(s.substr(bar + 1));
        if (kind == "rest") d.kind = DiagStep::REST;
        else if (kind == "button") d.kind = DiagStep::BUTTON;
        else if (kind == "knob") d.kind = DiagStep::KNOB;
        else if (kind == "turn") d.kind = DiagStep::TURN;
        else if (kind == "free") d.kind = DiagStep::FREE;
        else { err.push_back("line " + std::to_string(line) + ": \"" + kind + "\" is not one of: rest, button, knob, turn, free"); continue; }
        if (d.text.empty()) { err.push_back("line " + std::to_string(line) + ": the text after | is missing"); continue; }
        v.push_back(d);
    }
    return v;
}

void Diagnose::midi(uint8_t st, uint8_t n, uint8_t v, double now)
{
    std::lock_guard<std::mutex> l(m_);
    if (st >= 0xF0 || finished()) return;               // Takt und Lebenszeichen gehören zu keiner Taste
    int s = st;
    if ((st & 0xF0) == 0x80) { s = 0x90 | (st & 15); v = 0; }
    // Bewegt sich der Regler aus dem Schritt davor noch, gehört das zu ihm und nicht zum neuen Schritt
    int to = at_;
    if (late_ >= 0) { const Pick p = pick(late_); if (s == p.st && (n == p.n || (p.low && n == p.n + p.low))) to = late_; }
    Got& g = got_[to];
    auto it = std::find_if(g.msg.begin(), g.msg.end(), [&](const Msg& m) { return m.st == s && m.n == n; });
    if (it == g.msg.end()) { g.msg.push_back({s, n}); it = g.msg.end() - 1; }
    it->count++;
    if (it->v.size() < 20000) it->v.push_back(v);
    it->down = (s & 0xF0) == 0x90 && v;
    if (to != at_) return;
    const auto key = std::make_pair(s, (int)n);
    if (steps_[at_].kind == DiagStep::REST) idle_.insert(key);
    else if (steps_[at_].action == "shift" && it->down) shift_.insert(key);
    if (!idle_.count(key)) g.last = now;
}
void Diagnose::sysex(const uint8_t* m, int n)
{
    std::lock_guard<std::mutex> l(m_);
    if (finished()) return;
    std::string s;
    for (int i = 0; i < n; i++) s += form(i ? " %02X" : "%02X", m[i]);
    auto& v = got_[at_].sysex;
    if (v.size() < 50 && std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s);
}
bool Diagnose::hid(int dev, const uint8_t* r, int n)
{
    std::lock_guard<std::mutex> l(m_);
    Bytes& o = last_hid_[dev];
    const bool first = o.empty();
    bool changed = first;
    if ((int)o.size() != n) o.resize(n);
    for (int i = 0; i < n; i++) if (o[i] != r[i]) { changed = true; o[i] = r[i]; if (!first && !finished()) got_[at_].hid[dev].insert(i); }
    return changed;
}
void Diagnose::note(const std::string& s) { std::lock_guard<std::mutex> l(m_); if (!steps_.empty()) got_[std::min(at_, count() - 1)].notes.push_back(s); }

void Diagnose::go(int i, double now)
{
    std::lock_guard<std::mutex> l(m_);
    const int from = at_;
    at_ = std::max(0, std::min(i, count()));
    late_ = at_ == from + 1 && steps_[from].kind == DiagStep::KNOB ? from : -1;
    if (finished()) return;
    Got& g = got_[at_];
    if (steps_[at_].action == "shift") shift_.clear();
    g = Got{};
    g.seen = true;
    g.last = now;
}

bool Diagnose::idle(const Msg& m) const { return idle_.count({m.st, m.n}) != 0; }
bool Diagnose::is_shift(const Msg& m) const { return shift_.count({m.st, m.n}) != 0; }
// Zweite Hälfte eines 14-Bit-Reglers: Nummer 20 hex höher und etwa genauso oft da
bool Diagnose::is_low(const Got& g, const Msg& m)
{
    if ((m.st & 0xF0) != 0xB0 || m.n < 0x20) return false;
    for (auto& o : g.msg) if (o.st == m.st && o.n == m.n - 0x20 && o.count <= m.count * 2 && m.count <= o.count * 2) return true;
    return false;
}

bool Diagnose::done(double now) const
{
    std::lock_guard<std::mutex> l(m_);
    if (finished()) return false;
    const DiagStep& s = steps_[at_];
    const Got& g = got_[at_];
    const double quiet = now - g.last;
    if (s.kind == DiagStep::REST) return quiet > 3;
    bool any = false, down = false, half = false;
    for (auto& m : g.msg) {
        if (idle(m) || (is_shift(m) && s.action != "shift")) { down |= m.down && !idle(m); continue; }
        if (s.kind == DiagStep::BUTTON) {
            any |= std::any_of(m.v.begin(), m.v.end(), [](uint8_t v) { return v != 0; });
            down |= m.down;
        } else if (s.kind == DiagStep::KNOB && (m.st & 0xF0) == 0xB0 && !is_low(g, m)) {
            const auto [lo, hi] = std::minmax_element(m.v.begin(), m.v.end());
            if (*lo > 1 || *hi < 0x7E) continue;        // erst beide Anschläge
            any = true;
            // Stand er schon an einem Anschlag, war das vielleicht erst der halbe Weg: dann länger warten
            half |= (m.v.front() <= 8 && m.v.back() >= 0x7E) || (m.v.front() >= 0x77 && m.v.back() <= 1);
        }
    }
    if (!any) return false;                             // TURN und FREE gehen nur mit Enter weiter
    // Manche Tasten melden einen Zustand statt gedrückt und losgelassen: dann reicht längere Ruhe
    return s.kind == DiagStep::KNOB ? quiet > (half ? 2.5 : 1.0) : quiet > (down ? 2.5 : 0.5);
}

Diagnose::Pick Diagnose::pick(int i) const
{
    const DiagStep& s = steps_[i];
    const Got& g = got_[i];
    Pick p;
    const Msg* best = nullptr;
    for (auto& m : g.msg) {
        if (is_shift(m) && s.action != "shift") { p.shifted = true; continue; }
        if (idle(m)) continue;
        const int t = m.st & 0xF0;
        if (s.kind == DiagStep::BUTTON) {
            const bool pressed = std::any_of(m.v.begin(), m.v.end(), [](uint8_t v) { return v != 0; });
            if (!best && pressed && (t == 0x90 || t == 0xB0)) best = &m;
        } else if (t == 0xB0 && !is_low(g, m) && (!best || m.count > best->count)) best = &m;
    }
    if (!best) return p;
    p.st = best->st;
    p.n = best->n;
    if (s.kind == DiagStep::KNOB) {
        for (auto& m : g.msg) if (m.st == p.st && m.n == p.n + 0x20 && is_low(g, m)) p.low = 0x20;
        // Die Anweisung lautet immer: erst ganz nach links oder unten, dann ganz nach rechts oder oben
        const auto [lo, hi] = std::minmax_element(best->v.begin(), best->v.end());
        p.reversed = *hi - *lo > 32 && std::find(best->v.rbegin(), best->v.rend(), *lo) < std::find(best->v.rbegin(), best->v.rend(), *hi);
    } else if (s.kind == DiagStep::TURN) {
        std::vector<uint8_t> v = best->v;
        std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
        const int mid = v[v.size() / 2];
        const bool around64 = mid >= 0x20 && mid < 0x60;
        p.back = around64 ? 0x3F : 0x7F;
        p.reversed = around64 ? mid < 0x40 : mid >= 0x60;
        for (int x : best->v) p.sum += around64 ? x - 64 : x >= 64 ? x - 128 : x;
        p.sum = labs(p.sum);
    }
    return p;
}

std::string Diagnose::heard(int i) const { std::lock_guard<std::mutex> l(m_); return heard_(i); }
std::string Diagnose::heard_(int i) const
{
    const Got& g = got_[i];
    std::string s;
    auto add = [&](const std::string& x) { s += (s.empty() ? "" : ",  ") + x; };
    for (auto& m : g.msg) {
        if (is_low(g, m)) continue;
        std::string x = form("%02X %02X", m.st, m.n);
        for (auto& o : g.msg) if (o.st == m.st && o.n == m.n + 0x20 && is_low(g, o)) x += "+20";
        const auto [lo, hi] = std::minmax_element(m.v.begin(), m.v.end());
        if ((m.st & 0xF0) != 0x90) x += form(" values %02X-%02X (%ld)", *lo, *hi, m.count);
        else if (*hi != 0x7F) x += form(" value %02X", *hi);
        if (idle(m)) x += " (also without touching anything)";
        else if (is_shift(m) && steps_[i].action != "shift") x += " (SHIFT)";
        add(x);
    }
    if (!g.sysex.empty()) add(form("%d system messages", (int)g.sysex.size()));
    for (auto& [d, b] : g.hid) {
        std::string x = form("HID %d bytes", d);
        int k = 0;
        for (int n : b) { if (k++ == 12) { x += " ..."; break; } x += form(" %d", n); }
        add(x);
    }
    return s;
}
int Diagnose::silent() const
{
    std::lock_guard<std::mutex> l(m_);
    int n = 0;
    for (int i = 0; i < count(); i++) n += got_[i].seen && steps_[i].kind != DiagStep::REST && got_[i].msg.empty() && got_[i].hid.empty();
    return n;
}

std::string Diagnose::report() const
{
    std::lock_guard<std::mutex> l(m_);
    std::string s, part;
    int k = 0, open = 0;
    for (int i = 0; i < count(); i++) {
        const Got& g = got_[i];
        if (!g.seen) { open++; continue; }
        if (steps_[i].part != part) { part = steps_[i].part; s += "\n[" + part + "]\n"; }
        const std::string h = heard_(i);
        s += form("%3d  ", i + 1) + pad(steps_[i].text, 60) + "  " + (h.empty() ? "nothing" : h) + "\n";
        for (auto& x : g.sysex) s += "       system message: " + x + "\n";
        for (auto& x : g.notes) s += "       note: " + x + "\n";
        k++;
    }
    return form("# %d of %d steps recorded, %d still open\n", k, count(), open) + s;
}

std::string Diagnose::draft(const DiagInfo& d) const
{
    std::lock_guard<std::mutex> l(m_);
    std::map<std::string, int> used;                    // Nachricht -> Schritt
    std::string rows, part;
    long steps = 0;
    for (int i = 0; i < count(); i++) {
        const DiagStep& s = steps_[i];
        if (!got_[i].seen || s.action.empty()) continue;
        if (s.part != part) { part = s.part; rows += "\n# " + part + "\n"; }
        const Pick p = pick(i);
        if (p.st < 0) { rows += "# ..       ..      " + pad(s.action, 24) + "  # nothing arrived: " + s.text + "\n"; continue; }
        // Schickt eine Taste mit SHIFT dasselbe wie ohne, muss „shift“ davor
        std::string key = form("%02X %02X", p.st, p.n), pre;
        if (p.shifted && used.count(key)) { pre = "shift "; key = pre + key; }
        std::string row = pad(pre + form("%02X", p.st), 11) + pad(form("%02X", p.n) + (p.low ? "+20" : ""), 8) + s.action;
        if (p.back == 0x3F) row += "  back-3F";
        if (p.reversed) row += "  reversed";
        const auto [it, fresh] = used.insert({key, i});
        if (p.low && fresh) used.insert({form("%02X %02X", p.st, p.n + 0x20), i});
        rows += (fresh ? "" : "# ") + pad(row, 44) + "  # " + s.text + (fresh ? "" : form(" (same message as step %d)", it->second + 1)) + "\n";
        if (s.action.rfind("jog-turn", 0) == 0 && !steps) steps = p.sum;
    }
    std::string s = "# DRAFT, written by the recording. Compare it with result.txt before you use it.\n\n[device]\n";
    s += "name      = " + d.name + "\nmidi      = " + d.midi + "\n";
    s += d.audio.empty() ? "audio     = " + d.midi + "            # GUESSED: no matching ASIO driver was installed\n" : "audio     = " + d.audio + "\n";
    if (!d.usb.empty()) s += "usb       = " + d.usb + "\n";
    s += "outputs   = 1 2 3 4             # GUESSED: master left, right, headphones left, right\n";
    if (steps) s += form("jog-steps = %ld               # added up from ONE turn, only right if it really was one turn\n", steps);
    return s + "\n[controls]\n# message  number  action\n" + rows;
}
