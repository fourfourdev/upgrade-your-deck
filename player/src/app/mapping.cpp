#include "mapping.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

namespace {
enum Kind : uint8_t { BUTTON, HELD, KNOB, TURN };
enum Val : uint8_t { NO, STEP, COUNT, BEATS, JUMP, SIDE, TARGET, CFX, DB };    // STEP: -1 oder 1; COUNT: 1 bis max
struct ActInfo { const char* name; Act act; Kind kind; bool deck; Val val; int max; };
const ActInfo ACTS[] = {
    {"tempo", Act::TEMPO, KNOB, true}, {"trim", Act::TRIM, KNOB, true}, {"high", Act::HIGH, KNOB, true}, {"mid", Act::MID, KNOB, true}, {"low", Act::LOW, KNOB, true},
    {"fader", Act::FADER, KNOB, true}, {"color", Act::COLOR, KNOB, true}, {"crossfader", Act::CROSSFADER, KNOB}, {"master-level", Act::MASTER_LEVEL, KNOB},
    {"headphones-mix", Act::HP_MIX, KNOB}, {"headphones-level", Act::HP_LEVEL, KNOB}, {"fx-level", Act::FX_LEVEL, KNOB},
    {"browse-turn", Act::BROWSE_TURN, TURN}, {"zoom", Act::ZOOM, TURN}, {"jog-turn", Act::JOG_TURN, TURN, true}, {"jog-touch", Act::JOG_TOUCH, HELD, true},
    {"play", Act::PLAY, BUTTON, true}, {"cue", Act::CUE, HELD, true}, {"to-start", Act::TO_START, BUTTON, true}, {"track-search", Act::TRACK_SEARCH, BUTTON, true, STEP}, {"fast-search", Act::FAST_SEARCH, HELD, true, STEP},
    {"sync", Act::SYNC, BUTTON, true}, {"master", Act::MASTER, BUTTON, true}, {"loop-in", Act::LOOP_IN, BUTTON, true}, {"loop-out", Act::LOOP_OUT, BUTTON, true},
    {"loop-half", Act::LOOP_HALF, BUTTON, true}, {"loop-double", Act::LOOP_DOUBLE, BUTTON, true}, {"loop-in-half", Act::LOOP_IN_HALF, BUTTON, true}, {"loop-out-double", Act::LOOP_OUT_DOUBLE, BUTTON, true}, {"cue-call", Act::CUE_CALL, BUTTON, true, STEP}, {"loop-toggle", Act::LOOP_TOGGLE, BUTTON, true, BEATS}, {"reloop", Act::RELOOP, BUTTON, true},
    {"quantize", Act::QUANTIZE, BUTTON, true}, {"slip", Act::SLIP, BUTTON, true}, {"vinyl", Act::VINYL, BUTTON, true}, {"slip-reverse", Act::SLIP_REVERSE, HELD, true}, {"reverse", Act::REVERSE, BUTTON, true},
    {"headphones", Act::HEADPHONES, BUTTON, true}, {"master-tempo", Act::MASTER_TEMPO, BUTTON, true}, {"key-sync", Act::KEY_SYNC, BUTTON, true}, {"key-reset", Act::KEY_RESET, BUTTON, true},
    {"tempo-range", Act::TEMPO_RANGE, BUTTON, true}, {"tempo-reset", Act::TEMPO_RESET, BUTTON, true}, {"crossfader-side", Act::XF_SIDE, BUTTON, true, SIDE}, {"hot-cue", Act::HOT_CUE, HELD, true, COUNT, HOTS}, {"hot-cue-delete", Act::HOT_CUE_DELETE, HELD, true, COUNT, HOTS},
    {"beat-jump", Act::BEAT_JUMP, BUTTON, true, JUMP}, {"beat-loop", Act::BEAT_LOOP, BUTTON, true, BEATS}, {"show-deck", Act::SHOW_DECK, BUTTON, true}, {"switch-deck", Act::SWITCH_DECK, BUTTON, true}, {"shift", Act::SHIFT, HELD},
    {"fx-on", Act::FX_ON, HELD}, {"fx-toggle", Act::FX_TOGGLE, BUTTON}, {"fx-next", Act::FX_NEXT, BUTTON, false, STEP}, {"fx-level-step", Act::FX_LEVEL_STEP, BUTTON, false, STEP}, {"fx-target", Act::FX_TARGET, BUTTON, false, TARGET}, {"fx-select", Act::FX_SELECT, BUTTON, false, COUNT, 14}, {"fx-beat", Act::FX_BEAT, BUTTON, false, STEP},
    {"fx-tap", Act::FX_TAP, BUTTON}, {"fx-auto", Act::FX_AUTO, BUTTON}, {"color-fx", Act::COLOR_FX, HELD, false, CFX}, {"color-fx-select", Act::COLOR_FX_SELECT, BUTTON, false, CFX},
    {"browse-press", Act::BROWSE_PRESS, BUTTON}, {"load", Act::LOAD, BUTTON, true}, {"browse-back", Act::BROWSE_BACK, BUTTON}, {"browse-view", Act::BROWSE_VIEW, BUTTON}, {"view", Act::VIEW, BUTTON},
};
struct LampInfo { const char* name; Show show; bool deck; Val val; int max; };
const LampInfo LAMPS[] = {
    {"always", Show::ALWAYS}, {"play", Show::PLAY, true}, {"deck-shown", Show::SHOWN, true}, {"cue", Show::CUE, true}, {"loaded", Show::LOADED, true}, {"headphones", Show::HEADPHONES, true}, {"loop", Show::LOOP, true},
    {"loop-in", Show::LOOP_IN, true}, {"loop-out", Show::LOOP_OUT, true}, {"beat-loop", Show::BEAT_LOOP, true, BEATS}, {"beat-loop-pad", Show::BEAT_LOOP_PAD, true, BEATS}, {"hot-cue", Show::HOT_CUE, true, COUNT, HOTS},
    {"quantize", Show::QUANTIZE, true}, {"slip", Show::SLIP, true}, {"slip-running", Show::SLIPPING, true}, {"vinyl", Show::VINYL, true}, {"reverse", Show::REVERSE, true}, {"sync", Show::SYNC, true}, {"master", Show::MASTER, true},
    {"master-tempo", Show::MASTER_TEMPO, true}, {"key-sync", Show::KEY_SYNC, true}, {"level", Show::LEVEL, true}, {"level-above", Show::LEVEL_ABOVE, true, DB}, {"fx-on", Show::FX_ON}, {"fx-auto", Show::FX_AUTO}, {"fx-tap", Show::FX_TAP}, {"color-fx", Show::COLOR_FX, false, CFX},
};

using Words = std::vector<std::string>;
struct Bad { std::string why; };
[[noreturn]] void bad(const std::string& s) { throw Bad{s}; }
std::string mark(const std::string& s) { return "\"" + s + "\""; }
Words split(const std::string& s, char at)
{
    Words w;
    size_t a = 0;
    for (size_t i = 0; i <= s.size(); i++) if (i == s.size() || s[i] == at) { w.push_back(s.substr(a, i - a)); a = i + 1; }
    return w;
}
std::string trim(std::string s)
{
    while (!s.empty() && strchr(" \t\r", s.back())) s.pop_back();
    s.erase(0, std::min(s.size(), s.find_first_not_of(" \t")));
    return s;
}
int whole(const std::string& s, int base, int lo, int hi, const char* what)
{
    char* e = nullptr;
    long n = s.empty() || s.size() > 6 || !isxdigit((unsigned char)s.back()) ? 0 : strtol(s.c_str(), &e, base);
    if (!e || *e || n < lo || n > hi) {
        char b[80];
        snprintf(b, sizeof b, base == 16 ? " is not %s (%02X to %02X, hexadecimal)" : " is not %s (%d to %d)", what, lo, hi);
        bad(mark(s) + b);
    }
    return (int)n;
}
std::vector<int> numbers(const std::string& s, int base, int lo, int hi, const char* what)      // „90-93“, „97,99“
{
    std::vector<int> v;
    for (auto& w : split(s, ',')) {
        size_t m = w.find('-', 1);
        int a = whole(w.substr(0, m), base, lo, hi, what), b = m == std::string::npos ? a : whole(w.substr(m + 1), base, lo, hi, what);
        if (b < a) bad("the range " + mark(w) + " runs backwards");
        for (; a <= b; a++) v.push_back(a);
    }
    return v;
}
double fraction(const std::string& s)
{
    auto p = split(s, '/');
    if (p.size() == 2 && p[0] == "1") return 1.0 / whole(p[1], 10, 1, 512, "a part of a beat");
    return whole(s, 10, 1, 512, "a number of beats");
}
std::vector<int> decks(const std::string& s)                            // 5 und 6 = das gerade links oder rechts gewählte
{
    std::vector<int> v;
    for (auto& w : split(s, ',')) {
        if (w == "left" || w == "right") v.push_back(w == "left" ? DECKS + 1 : DECKS + 2);
        else for (int d : numbers(w, 10, 1, DECKS, "a deck")) v.push_back(d);
    }
    return v;
}
double decibel(const std::string& s)
{
    char* e = nullptr;
    const double x = strtod(s.c_str(), &e);
    if (s.empty() || *e || !(x >= -80 && x <= 40)) bad(mark(s) + " is not a level in dB (-80 to 40)");
    return x;
}
std::vector<double> values(const std::string& s, Val k, int max)
{
    std::vector<double> v;
    auto pick = [](const std::string& w, std::initializer_list<const char*> names) {
        int i = 0;
        std::string all;
        for (auto n : names) { if (w == n) return (double)i; i++; all += std::string(all.empty() ? "" : ", ") + n; }
        bad(mark(w) + " is not one of: " + all);
    };
    if (k == COUNT) for (int i : numbers(s, 10, 1, max, "a number that fits here")) v.push_back(i);
    else for (auto& w : split(s, ',')) {
        if (k == STEP) v.push_back(pick(w, {"-1", "1"}) * 2 - 1);
        if (k == BEATS) v.push_back(fraction(w));
        if (k == JUMP) v.push_back(w[0] == '-' ? -fraction(w.substr(1)) : fraction(w));
        if (k == DB) v.push_back(decibel(w));
        if (k == SIDE) v.push_back(pick(w, {"a", "thru", "b"}));
        if (k == CFX) v.push_back(pick(w, {"dub-echo", "pitch", "noise", "filter", "space", "crush"}));
        if (k == TARGET) { double t = pick(w, {"1", "2", "3", "4", "master", "none"}); v.push_back(t > DECKS ? -1 : t); }
    }
    return v;
}
template <class T> T nth(const std::vector<T>& v, size_t i) { return v[v.size() == 1 ? 0 : i]; }

// Eine Zeile gilt oft für mehrere Tasten: das Deck zählt mit der ersten Spalte mit (hat die nur einen Eintrag, mit der zweiten), der Wert mit der zweiten
struct Row {
    std::vector<int> st, num, deck{1};
    std::vector<double> val{0};
    void check() const
    {
        const size_t s = st.size(), n = num.size();
        if (deck.size() != 1 && deck.size() != (s > 1 ? s : n)) bad(std::to_string(deck.size()) + " decks do not match " + std::to_string(s > 1 ? s : n) + " messages");
        if (val.size() != 1 && val.size() != n) bad(std::to_string(val.size()) + " values do not match " + std::to_string(n) + " messages");
    }
    template <class F> void each(F f) const { for (size_t j = 0; j < num.size(); j++) for (size_t i = 0; i < st.size(); i++) f(st[i], num[j], nth(deck, st.size() > 1 ? i : j) - 1, nth(val, j), j); }
};
template <class I> size_t deck_and_value(Row& r, const Words& w, const I& info)         // liefert, wie viele Spalten verbraucht sind
{
    size_t i = 3;
    if (info.deck) { if (i >= w.size()) bad(mark(info.name) + " needs a deck"); r.deck = decks(w[i++]); }
    if (info.val != NO) { if (i >= w.size()) bad(mark(info.name) + " needs a value"); r.val = values(w[i++], info.val, info.max); }
    r.check();
    return i;
}

void device(Mapping& m, const std::string& s)
{
    size_t q = s.find('=');
    if (q == std::string::npos) bad("expected \"key = value\"");
    std::string k = trim(s.substr(0, q)), v = trim(s.substr(q + 1));
    if (v.empty()) bad(mark(k) + " is empty");
    std::istringstream in(v);
    Words w;
    for (std::string x; in >> x;) w.push_back(x);
    if (k == "name") m.name = v;
    else if (k == "midi") m.midi = v;
    else if (k == "audio") m.audio = v;
    else if (k == "usb") {
        auto p = split(v, ':');
        if (p.size() != 2) bad("expected two numbers like 1234:ABCD");
        m.vid = whole(p[0], 16, 1, 0xFFFF, "a USB number"); m.pid = whole(p[1], 16, 0, 0xFFFF, "a USB number");
    } else if (k == "outputs") {
        if (w.size() != 4) bad("expected four outputs: master left, master right, headphones left, headphones right");
        for (int i = 0; i < 4; i++) m.outs[i] = whole(w[i], 10, 1, 64, "an output") - 1;
    } else if (k == "jog-steps") m.steps = whole(v, 10, 1, 999999, "a number of steps");
    else if (k == "level-scale") {
        m.scale.clear();
        for (auto& x : w) {
            auto p = split(x, ':');
            if (p.size() != 2) bad("expected pairs of level and lamp value like -12:40");
            LevelStep s{decibel(p[0]), (uint8_t)whole(p[1], 16, 0, 0x7F, "a lamp value")};
            if (!m.scale.empty() && s.db <= m.scale.back().db) bad("the levels have to rise");
            m.scale.push_back(s);
        }
    } else if (k == "unlock" || k == "jog-wheels" || k == "jog-displays" || k == "fx-display" || k == "hot-cue-colors") {
        const bool flx = v == "ddj-flx10" && k != "hot-cue-colors";
        if (v != "ddj-1000" && !flx) bad("there is no code for " + mark(v) + " yet, only for ddj-1000" + (k == "hot-cue-colors" ? "" : " and ddj-flx10") + ". Leave the line out if the controller does not need it");
        const Model want = flx ? Model::FLX10 : Model::DDJ1000;
        if ((m.unlock || m.jog_hid || m.jog_displays || m.fx_display || m.cue_colors) && m.model != want) bad("all these parts have to name the same controller");
        m.model = want;
        (k == "unlock" ? m.unlock : k == "jog-wheels" ? m.jog_hid : k == "jog-displays" ? m.jog_displays : k == "fx-display" ? m.fx_display : m.cue_colors) = true;
    } else if (k == "jog-info") {
        if (v != "ddj-flx10") bad("there is no code for " + mark(v) + " yet, only for ddj-flx10. Leave the line out if the controller does not need it");
        m.jog_info = true;
    } else bad("unknown key " + mark(k));
}

void control(Mapping& m, Words w, int line)
{
    const bool shift = !w.empty() && w[0] == "shift";
    if (shift) w.erase(w.begin());
    if (w.size() < 3) bad("expected: message, number, action");
    const ActInfo* a = nullptr;
    for (auto& x : ACTS) if (w[2] == x.name) a = &x;
    if (!a) bad("unknown action " + mark(w[2]));
    Row r;
    r.st = numbers(w[0], 16, 0x80, 0xFF, "a MIDI message");
    int low = 0;
    size_t plus = w[1].find('+');
    if (plus != std::string::npos) low = whole(w[1].substr(plus + 1), 16, 1, 0x7F, "a number");
    r.num = numbers(w[1].substr(0, plus), 16, 0, 0x7F, "a number");
    size_t i = deck_and_value(r, w, *a);
    bool reversed = false;
    int back = a->kind == TURN ? 0x7F : 0;
    for (; i < w.size() && (a->kind == KNOB || a->kind == TURN); i++) {
        if (w[i] == "reversed") reversed = true;
        else if (w[i] == "back-7f") back = 0x7F;
        else if (w[i] == "back-3f") back = 0x3F;
        else if (w[i] == "back-41") back = 0x41;
        else break;
    }
    if (low && back) bad("a knob that sends steps uses one message, without \"+\"");
    if (i < w.size()) bad("unexpected " + mark(w[i]));
    for (int s : r.st) {
        const int t = s & 0xF0;
        if (t == 0x80) bad("write the 9x message that arrives when the button is pressed, the release is recognised by itself");
        if (t != 0x90 && t != 0xB0) bad("only 9x (buttons) and Bx (knobs) can be used");
        if (t == 0x90 && a->kind >= KNOB) bad(mark(a->name) + " needs a knob message (Bx)");
    }
    if (low && a->kind != KNOB) bad("\"+\" is only for knobs");
    for (int d : r.deck) {
        if (a->act == Act::SWITCH_DECK && d <= DECKS) bad("\"switch-deck\" needs left or right");
        if (a->act == Act::SHOW_DECK && d > DECKS) bad("\"show-deck\" needs a deck from 1 to 4");
    }
    r.each([&](int s, int n, int d, double v, size_t) {
        for (int part = 0; part <= (low ? 1 : 0); part++) {
            int at = n + part * low;
            if (at > 0x7F) bad("the second half of the knob is above 7F");
            Assign& x = m.at[Mapping::slot(shift, (s & 0xF0) == 0xB0, s & 15, at)];
            char b[60];
            snprintf(b, sizeof b, "%02X %02X is already used in line %d", s, at, x.line);
            if (x.act != Act::NONE) bad(b);
            x.act = a->act; x.deck = (uint8_t)d; x.held = a->kind == HELD; x.reversed = reversed; x.back = (uint8_t)back; x.part = (uint8_t)(low ? part + 1 : 0); x.base = (uint8_t)n; x.val = v; x.line = line;
        }
    });
}

void lamp(Mapping& m, Words w)
{
    if (w.size() < 3) bad("expected: message, number, lamp");
    const LampInfo* a = nullptr;
    for (auto& x : LAMPS) if (w[2] == x.name) a = &x;
    if (!a) bad("unknown lamp " + mark(w[2]));
    std::vector<int> on{-1}, off{0};
    for (; w.size() > 3; w.pop_back()) {
        if (w.back().rfind("on=", 0) == 0) on = numbers(w.back().substr(3), 16, 0, 0x7F, "a lamp value");
        else if (w.back().rfind("off=", 0) == 0) off = numbers(w.back().substr(4), 16, 0, 0x7F, "a lamp value");
        else break;
    }
    if (a->show == Show::ALWAYS && on[0] < 0) bad("\"always\" needs a value, for example on=7F");
    Row r;
    r.st = numbers(w[0], 16, 0x90, 0xBF, "a lamp message");
    for (int s : r.st) if ((s & 0xF0) == 0xA0) bad("only 9x and Bx can be used");
    r.num = numbers(w[1], 16, 0, 0x7F, "a number");
    size_t i = deck_and_value(r, w, *a);
    if (i < w.size()) bad("unexpected " + mark(w[i]));
    for (auto* o : {&on, &off}) if (o->size() != 1 && o->size() != r.num.size()) bad(std::to_string(o->size()) + " lamp values do not match " + std::to_string(r.num.size()) + " messages");
    r.each([&](int s, int n, int d, double v, size_t j) {
        for (auto& x : m.lamps) if (x.st == s && x.num == n) { char b[60]; snprintf(b, sizeof b, "the lamp %02X %02X is used twice", s, n); bad(b); }
        m.lamps.push_back({(uint8_t)s, (uint8_t)n, a->show, (int8_t)(a->deck ? d : -1), (int16_t)nth(on, j), (int16_t)nth(off, j), v});
    });
}
}

Mapping Mapping::parse(const std::string& text, const std::string& file, std::vector<std::string>& err)
{
    Mapping m;
    m.file = file;
    const size_t before = err.size();
    std::istringstream in(text.rfind("\xEF\xBB\xBF", 0) == 0 ? text.substr(3) : text);
    std::string s, part;
    for (int line = 1; std::getline(in, s); line++) {
        for (size_t i = 0; i < s.size(); i++) if (s[i] == '#' && (!i || s[i - 1] == ' ' || s[i - 1] == '\t')) { s.resize(i); break; }
        s = trim(s);
        if (s.empty()) continue;
        try {
            if (s[0] == '[') {
                part = s;
                if (s != "[device]" && s != "[controls]" && s != "[lamps]") bad("unknown section " + s + ", expected [device], [controls] or [lamps]");
            } else if (part == "[device]") device(m, s);
            else if (part == "[controls]" || part == "[lamps]") {
                std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)tolower(c); });
                std::istringstream f(s);
                Words w;
                for (std::string x; f >> x;) w.push_back(x);
                if (part == "[controls]") control(m, w, line); else lamp(m, w);
            } else if (part.empty()) bad("the file has to begin with [device]");
        } catch (const Bad& b) { err.push_back(file + ", line " + std::to_string(line) + ": " + b.why); }
    }
    for (auto [k, v] : {std::make_pair("name", &m.name), std::make_pair("midi", &m.midi), std::make_pair("audio", &m.audio)})
        if (v->empty() && err.size() == before) err.push_back(file + ": the line \"" + k + " = ...\" is missing in [device]");
    if (err.size() == before) {
        bool jog = m.jog_hid, level = false;
        for (auto& a : m.at) jog |= a.act == Act::JOG_TURN;
        for (auto& l : m.lamps) level |= l.show == Show::LEVEL;
        if ((m.jog_hid || m.jog_displays) && !m.vid) err.push_back(file + ": jog-wheels and jog-displays need the line \"usb = ...\" in [device]");
        if (jog && !m.steps) err.push_back(file + ": the jog wheels need the line \"jog-steps = ...\" in [device]");
        if (level && m.scale.empty()) err.push_back(file + ": the lamp \"level\" needs the line \"level-scale = ...\" in [device]");
    }
    if (!m.steps) m.steps = JOG_TICKS;
    if (!m.cue_colors) for (auto& l : m.lamps) if (l.on < 0) l.on = 0x7F;
    std::stable_sort(m.lamps.begin(), m.lamps.end(), [](const Lamp& a, const Lamp& b) { return a.deck < b.deck; });
    return m;
}
Mapping Mapping::load(const fs::path& p, std::vector<std::string>& err)
{
    Bytes b = slurp(p);
    const std::string name = p.filename().u8string();
    if (b.empty()) { err.push_back(name + ": cannot be read or is empty"); return {}; }
    return parse(std::string(b.begin(), b.end()), name, err);
}
std::vector<fs::path> Mapping::files(const fs::path& dir)
{
    std::vector<fs::path> v;
    std::error_code e;
    for (fs::directory_iterator i(dir, e), end; !e && i != end; i.increment(e)) if (i->path().extension() == ".txt" && i->path().filename().u8string()[0] != '_') v.push_back(i->path());
    std::sort(v.begin(), v.end());
    return v;
}

// ---- Was fehlt ----
static bool has(const Mapping& m, std::initializer_list<Act> acts) { for (auto& a : m.at) for (Act x : acts) if (a.act == x) return true; return false; }
static std::string list(std::initializer_list<std::pair<bool, const char*>> v) { std::string s; for (auto& [ok, n] : v) if (!ok) s += (s.empty() ? "" : ", ") + std::string(n); return s; }
std::string Mapping::needed() const
{
    return list({{has(*this, {Act::PLAY}), "play"}, {has(*this, {Act::CUE}), "cue"}, {has(*this, {Act::TEMPO}), "tempo"}, {has(*this, {Act::FADER}), "fader"}, {has(*this, {Act::LOAD, Act::BROWSE_PRESS}), "load"}});
}
std::string Mapping::missing() const
{
    bool deck34 = false;
    for (auto& a : at) deck34 |= a.act == Act::PLAY && a.deck >= 2;
    return list({{jog_hid || has(*this, {Act::JOG_TURN}), "jog wheels"}, {deck34, "decks 3 and 4"}, {has(*this, {Act::BROWSE_TURN}), "browse knob"}, {has(*this, {Act::TRIM}), "trim"}, {has(*this, {Act::HIGH, Act::MID, Act::LOW}), "EQ"},
                 {has(*this, {Act::CROSSFADER}), "crossfader"}, {has(*this, {Act::HEADPHONES}), "headphone cue"}, {has(*this, {Act::SYNC}), "sync"}, {has(*this, {Act::HOT_CUE}), "hot cues"}, {has(*this, {Act::LOOP_IN, Act::LOOP_TOGGLE, Act::BEAT_LOOP}), "loops"},
                 {has(*this, {Act::BEAT_JUMP}), "beat jump"}, {has(*this, {Act::SLIP}), "slip"}, {has(*this, {Act::MASTER_TEMPO}), "Master Tempo button"}, {has(*this, {Act::KEY_SYNC}), "Key Sync"}, {has(*this, {Act::FX_ON, Act::FX_TOGGLE}), "Beat FX"}, {has(*this, {Act::COLOR}), "Color FX"},
                 {!lamps.empty(), "lamps"}, {std::any_of(lamps.begin(), lamps.end(), [](const Lamp& l) { return l.show == Show::LEVEL || l.show == Show::LEVEL_ABOVE; }), "level meters"}, {jog_displays, jog_info ? "waveform and cover on the jog displays" : "jog displays"}, {fx_display, "Beat FX display"}});
}

// ---- Mitlesen ----
std::string MidiMonitor::flush(double now, bool force)
{
    if (st_ < 0 || (!force && now - t_ < 0.4)) return "";
    char b[80];
    snprintf(b, sizeof b, low_ >= 0 ? "%02X %02X+%02X" : "%02X %02X", st_, n_, low_ - n_);
    std::string s = b;
    s.resize(std::max<size_t>(s.size(), 12), ' ');
    s += low_ >= 0 ? "# knob, two messages, upper half: " : "# knob, values:";
    if (low_ >= 0) s.pop_back();
    const size_t k = v_.size();
    for (size_t i = 0; i < k; i++) {
        if (k > 12 && i == 8) { s += " ..."; i = k - 3; }
        snprintf(b, sizeof b, " %02X", v_[i]);
        s += b;
    }
    st_ = n_ = low_ = -1;
    v_.clear();
    return s + "\n";
}
std::string MidiMonitor::midi(uint8_t st, uint8_t n, uint8_t v, double now)
{
    const int t = st & 0xF0;
    char b[80];
    if (t == 0xB0) {
        std::string s;
        if (st == st_ && n == n_ + 0x20 && (low_ == n || v_.size() == 1)) { low_ = n; t_ = now; return s; }        // zweite Hälfte des Reglers
        if (st != st_ || n != n_) { s = flush(now, true); st_ = st; n_ = n; }
        v_.push_back(v); t_ = now;
        return s;
    }
    std::string s = flush(now, true);
    if (t == 0x90 && v) snprintf(b, sizeof b, "%02X %02X       # pressed, value %02X\n", st, n, v);
    else if (t == 0x90 || t == 0x80) snprintf(b, sizeof b, "            # %02X %02X released\n", 0x90 | (st & 15), n);
    else snprintf(b, sizeof b, "            # %02X %02X %02X, cannot be used in the file\n", st, n, v);
    return s + b;
}

std::string Mapping::label(const Assign& a)
{
    for (auto& i : ACTS) if (i.act == a.act) {
        std::string s = i.name;
        char b[40];
        if (i.val != NO) { snprintf(b, sizeof b, " %g", a.val); s += b; }
        if (i.deck) { snprintf(b, sizeof b, a.deck > 3 ? ", chosen deck" : ", deck %d", a.deck + 1); s += b; }
        return s;
    }
    return "";
}

std::string NameMonitor::midi(uint8_t st, uint8_t n, uint8_t v, double now)
{
    if (st >= 0xF0) return "";
    const int t = st & 0xF0, ch = st & 15;
    const bool knob = t == 0xB0, on = t != 0x80 && v;
    char b[120];
    const Assign& a = t == 0x80 || t == 0x90 || knob ? m_.find(shift_, knob, ch, n & 127) : m_.at[0];
    if (!(t == 0x80 || t == 0x90 || knob) || a.act == Act::NONE) {
        snprintf(b, sizeof b, "%02X %02X", t == 0x80 ? 0x90 | ch : st, n);
        // Das untere Byte eines Reglers und jede weitere Meldung desselben Reglers sagen nichts Neues
        if ((!knob && !on) || (knob && !seen_.insert(b).second)) return "";
        return std::string("  ??   ") + b + "  not in the controller file\n";
    }
    if (a.act == Act::SHIFT) shift_ = on;
    if (a.part == 2) return "";
    if (!knob) {
        if (!on) return "";
        seen_.insert(Mapping::label(a));
        return "  ok   " + Mapping::label(a) + "\n";
    }
    auto [it, fresh] = moves_.insert({Mapping::slot(shift_, true, ch, n), Move{&a, now, v, v, v, 0}});
    Move& m = it->second;
    m.last = now;
    m.lo = std::min(m.lo, (int)v);
    m.hi = std::max(m.hi, (int)v);
    m.v = v;
    if (a.back) { const int d = a.back == 0x7F ? (v >= 64 ? v - 128 : v) : a.back == 0x3F ? v - 64 : (v >= 64 ? 64 - v : v); m.sum += a.reversed ? -d : d; }
    return "";
}
std::string NameMonitor::flush(double now)
{
    std::string s;
    for (auto it = moves_.begin(); it != moves_.end();) {
        const Move& m = it->second;
        if (now - m.last < 0.4) { ++it; continue; }
        const std::string name = Mapping::label(*m.a);
        char b[120];
        if (m.a->back) snprintf(b, sizeof b, "  %s %ld steps\n", m.sum < 0 ? "backward" : "forward", labs(m.sum));
        else snprintf(b, sizeof b, "  now at %.0f %%%s\n", (m.a->reversed ? 127 - m.v : m.v) / 1.27, m.lo <= 1 && m.hi >= 126 ? ", whole way" : "");
        s += "  ok   " + name + b;
        seen_.insert(name);
        it = moves_.erase(it);
    }
    return s;
}
std::string NameMonitor::open() const
{
    static const std::set<Act> need = {Act::TEMPO, Act::TRIM, Act::HIGH, Act::MID, Act::LOW, Act::FADER, Act::COLOR, Act::CROSSFADER, Act::MASTER_LEVEL, Act::HP_MIX, Act::HP_LEVEL, Act::FX_LEVEL,
        Act::BROWSE_TURN, Act::BROWSE_PRESS, Act::JOG_TURN, Act::JOG_TOUCH, Act::PLAY, Act::CUE, Act::SYNC, Act::LOOP_IN, Act::LOOP_OUT, Act::HEADPHONES, Act::HOT_CUE, Act::SHIFT};
    std::vector<std::string> v;
    for (auto& a : m_.at) {
        // Deck 3 und 4 haben eigene Mixer-Kanäle, die Deck-Tasten sind dieselben wie bei 1 und 2
        const bool mixer = a.act == Act::TRIM || a.act == Act::HIGH || a.act == Act::MID || a.act == Act::LOW || a.act == Act::FADER || a.act == Act::COLOR || a.act == Act::HEADPHONES;
        if (!need.count(a.act) || a.part == 2 || (a.deck > 1 && !mixer)) continue;
        const std::string s = Mapping::label(a);
        if (!seen_.count(s) && std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s);
    }
    std::sort(v.begin(), v.end());
    std::string s;
    for (auto& x : v) s += (s.empty() ? "" : " | ") + x;
    return s;
}
