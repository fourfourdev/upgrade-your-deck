#include "jogscreen.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace jog {
static Reports split(int deck, uint8_t type, const Bytes& d, Model m)
{
    Reports v;
    const size_t size = m == Model::FLX10 ? 128 : 64, room = size - 6;
    size_t n = d.empty() ? 1 : (d.size() + room - 1) / room;
    for (size_t i = 0; i < n; i++) {
        Report r(size, 0);
        r[0] = (uint8_t)(deck << 4); r[1] = type;
        r[2] = (uint8_t)(i + 1); r[3] = (uint8_t)((i + 1) >> 8);
        r[4] = (uint8_t)n; r[5] = (uint8_t)(n >> 8);
        size_t o = i * room;
        if (o < d.size()) memcpy(&r[6], &d[o], std::min(room, d.size() - o));
        v.push_back(r);
    }
    return v;
}
static void ms3(uint8_t* p, uint32_t ms) { p[0] = (uint8_t)ms; p[1] = (uint8_t)(ms >> 8); p[2] = (uint8_t)(ms >> 16 & 0x7F); }
static void clock(uint8_t* p, uint32_t ms) { p[0] = (uint8_t)std::min(255u, ms / 60000); p[1] = (uint8_t)(ms / 1000 % 60); p[2] = (uint8_t)(ms % 1000); p[3] = (uint8_t)(ms % 1000 >> 8); }

Reports wave(int deck, const Bytes& w, Model m)
{
    static const uint8_t C[8][4] = {{0x77, 0x9d, 0x5f, 0xd7}, {0x97, 0x6c, 0x1f, 0x96}, {0x97, 0x6c, 0x1f, 0x96}, {0x95, 0x5c, 0x1c, 0x7e},
                                    {0x55, 0x0c, 0xdd, 0x15}, {0x77, 0x03, 0x9f, 0x0c}, {0x11, 0x0b, 0x17, 0x14}, {0x4e, 0x0a, 0x13, 0x13}};
    Bytes d(73 * 58, 0);
    if (w.size() >= 1200 * 6) {
        int mx = 1;
        for (int i = 0; i < 1200; i++) for (int k = 3; k < 6; k++) mx = std::max<int>(mx, w[i * 6 + k]);
        d[0] = 0x80;
        for (int i = 0; i < 600; i++) {
            const uint8_t *a = &w[i * 12], *b = a + 6;
            int h = std::max({a[3], a[4], a[5], b[3], b[4], b[5]}), f = std::max(a[5], b[5]), l = std::max(a[0], b[0]), t = std::max(a[2], b[2]);
            int c = l ? clampv((t * 8 + l - 1) / l - 1, 0, 7) : 0;
            uint8_t* o = &d[1 + i * 7];
            memcpy(o, C[c], 4);
            o[4] = (uint8_t)std::max(1, h * 40 / mx);
            o[5] = (uint8_t)std::max(1, f * 40 / mx);
        }
    }
    return split(deck, 0x2C, d, m);
}

Reports grid(int deck, const std::vector<Beat>& beats, Model m)
{
    if (beats.empty()) return split(deck, 0x2F, {}, m);
    size_t n = std::min<size_t>(beats.size(), 65535);
    Bytes d{(uint8_t)n, (uint8_t)(n >> 8)};
    for (size_t i = 0; i < n; i++) { uint32_t t = beats[i].ms; d.insert(d.end(), {(uint8_t)beats[i].n, (uint8_t)t, (uint8_t)(t >> 8), (uint8_t)(t >> 16)}); }
    return split(deck, 0x2F, d, m);
}

Reports cover(int deck, const Bytes& j, Model m)
{
    if (j.empty() || j.size() > 65535) return split(deck, 0x2B, {}, m);
    Bytes d{(uint8_t)j.size(), (uint8_t)(j.size() >> 8)};
    d.insert(d.end(), j.begin(), j.end());
    return split(deck, 0x2B, d, m);
}

Reports cues(int deck, uint32_t dur, const Hot hot[8], Model m)
{
    Bytes d(116, 0);
    if (dur) clock(&d[0], dur);
    for (int i = 0; i < 8; i++) if (hot[i].on) { d[4 + i * 6] = 1; d[5 + i * 6] = hot[i].color; clock(&d[6 + i * 6], hot[i].ms); }
    return split(deck, 0x30, d, m);
}

Reports marks(int deck, uint32_t dur, Model m)
{
    Bytes d;
    if (dur) {
        static const uint8_t M[5] = {0x9e, 0x2f, 0x27, 0x01, 0x00};
        d.resize(56, 0);
        clock(&d[0], dur);
        d[4] = 0x0a;
        for (int i = 0; i < 10; i++) memcpy(&d[6 + i * 5], M, 5);
    }
    return split(deck, 0x2D, d, m);
}

// ---- Nur DDJ-FLX10 ----
Reports big_cover(int deck, const Bytes& j)
{
    if (j.empty() || j.size() > 0xFFFFFF) return split(deck, 0x33, {}, Model::FLX10);
    Bytes d{(uint8_t)j.size(), (uint8_t)(j.size() >> 8), (uint8_t)(j.size() >> 16)};
    d.insert(d.end(), j.begin(), j.end());
    return split(deck, 0x33, d, Model::FLX10);
}
Reports overview(int deck, const Bytes& w)
{
    Bytes d{0x80};
    d.insert(d.end(), w.begin(), w.end());
    return split(deck, 0x37, d, Model::FLX10);
}
Reports detail(int deck, const Bytes& w)
{
    const uint32_t n = (uint32_t)(std::min<size_t>(w.size() / 3, 65535 * 40));      // die Teile werden mit 16 Bit gezählt
    Bytes d{(uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24)};
    d.insert(d.end(), w.begin(), w.begin() + n * 3);
    return split(deck, 0x38, d, Model::FLX10);
}
// Zeilen zu 32 Byte: Farbe, Text. Die erste ist die Überschrift. Im Mitschnitt war nur Pad A belegt, die Plätze der übrigen sind daraus geschlossen
Reports pads(int deck, const Hot hot[8])
{
    Bytes d(366, 0);
    memcpy(&d[1], "HOT CUE", 7);
    for (int i = 0; i < 8; i++) if (hot[i].on) {
        char t[24];
        const int n = snprintf(t, sizeof t, "%c %02u:%02u", 'A' + i, (unsigned)std::min(99u, hot[i].ms / 60000), (unsigned)(hot[i].ms / 1000 % 60));
        d[32 + i * 32] = hot[i].color;
        memcpy(&d[33 + i * 32], t, n);
    }
    return split(deck, 0x39, d, Model::FLX10);
}
// 2E, 3B, 3C und 3E: Bedeutung offen, wie rekordbox
Reports hello(int deck)
{
    const Model F = Model::FLX10;
    const Hot none[8];
    Reports v;
    for (const Reports& r : {split(deck, 0x3E, {}, F), wave(deck, {}, F), grid(deck, {}, F), cues(deck, 0, none, F), marks(deck, 0, F), pads(deck, none), split(deck, 0x2E, {}, F),
                             split(deck, 0x3B, Bytes(5 * 122, 0), F), split(deck, 0x3C, {0x09}, F), cover(deck, {}, F), big_cover(deck, {})})
        v.insert(v.end(), r.begin(), r.end());
    return v;
}

Report live(int deck, const Live& s, Model m)
{
    const bool flx = m == Model::FLX10;
    Report r(flx ? 128 : 64, 0);
    r[0] = (uint8_t)(deck << 4); r[1] = 0x21;
    r[2] = (uint8_t)(0x18 | (s.paused_off_cue ? 2 : 0));
    r[3] = (uint8_t)(0x08 | (s.on_air ? 2 : 0) | (s.touched ? 0x10 : 0));
    r[4] = (uint8_t)(s.range << 4 | 1);
    r[5] = (uint8_t)((s.sync ? 0x10 : 0) | 1 | (s.master ? 0x80 : 0));
    r[9] = s.loaded ? (uint8_t)(0xB4 | (s.master ? 2 : 0) | (s.loop_set ? 8 : 0)) : 0x10;
    r[10] = s.loop_on ? s.loop_len : 0;
    clock(&r[11], s.pos_ms); clock(&r[15], s.dur_ms);
    int b = (int)(s.bpm * 10 + 0.5), o = (int)(s.orig_bpm * 10 + 0.5), p = (int)lround(s.pct * 100);
    r[21] = (uint8_t)(b / 10); r[22] = (uint8_t)(b % 10 << 4);
    r[23] = (uint8_t)p; r[24] = (uint8_t)(p >> 8);
    ms3(&r[25], s.in_ms); if (!s.loop_on) r[27] |= 0x80;
    ms3(&r[28], s.out_ms);
    ms3(&r[31], s.cue_ms); ms3(&r[55], s.cue_ms);
    r[38] = (uint8_t)(o / 10); r[39] = (uint8_t)(o % 10 << 4);
    if (flx) {                                  // was der DDJ-FLX10 anders bekommt
        const int h = (int)lround(s.bpm * 100);
        r[2] = 0;
        r[3] = (uint8_t)(0x08 | (s.fader_up ? 2 : 0) | (s.touched ? 0x10 : 0));
        r[4] = (uint8_t)(s.range << 4 | (s.master_tempo ? 4 : 0));
        r[7] = deck & 1 ? 2 : 1;                // linke und rechte Seite
        r[8] = 0x80;
        if (s.master) r[9] &= (uint8_t)~2;
        r[21] = (uint8_t)std::min(255, h / 100); r[22] = (uint8_t)(h / 10 % 10 << 4); r[49] = (uint8_t)(h % 10 << 4);
        r[38] = r[39] = 0;
        r[43] = r[44] = 0xFF;
    }
    r[58] = s.loaded; r[60] = s.key; r[61] = (uint8_t)(0x0d + s.shift);
    return r;
}
}

// Tonart: C-Dur 1, A-Moll 2, Des-Dur 3, B-Moll 4 … jeweils Dur und parallele Moll-Tonart nebeneinander
uint8_t jog::key_code(const std::string& k)
{
    int n = 0;
    size_t i = 0;
    while (i < k.size() && isdigit((unsigned char)k[i])) n = n * 10 + k[i++] - '0';
    int half = -1;                              // Halbtöne der Dur-Tonart über C
    bool minor = false;
    if (n >= 1 && n <= 12 && i < k.size()) { minor = k[i] == 'A' || k[i] == 'a'; half = ((n - 8) * 7 % 12 + 12) % 12; }
    else if (!n && !k.empty() && k[0] >= 'A' && k[0] <= 'G') {
        static const int N[7] = {9, 11, 0, 2, 4, 5, 7};
        half = N[k[0] - 'A'];
        for (i = 1; i < k.size(); i++) { if (k[i] == '#') half++; else if (k[i] == 'b') half--; else if (k[i] == 'm') minor = true; }
        half = ((half + (minor ? 3 : 0)) % 12 + 12) % 12;
    }
    return half < 0 ? 0x80 : (uint8_t)(0x81 + half * 2 + minor);
}

uint8_t jog::key_shift(uint8_t c, int n)
{
    if (c < 0x81 || c > 0x98) return c;
    int k = c - 0x81;
    return (uint8_t)(0x81 + ((k / 2 + n) % 12 + 12) % 12 * 2 + k % 2);
}
std::string jog::key_name(uint8_t c)
{
    if (c < 0x81 || c > 0x98) return "";
    int k = c - 0x81;
    return std::to_string((k / 2 * 7 + 7) % 12 + 1) + (k % 2 ? "A" : "B");
}
// Passend heißt: im Camelot-Rad derselbe Platz oder der Nachbar mit gleichem Buchstaben. Zwischen Dur und Moll wären das bis zu 6 Halbtöne;
// ab 3 zählt darum auch der Nachbar mit dem anderen Buchstaben, dort unterscheidet sich ebenfalls nur ein Ton der Leiter.
int jog::key_match(uint8_t c, uint8_t m)
{
    if (c < 0x81 || c > 0x98 || m < 0x81 || m > 0x98) return 0;
    auto at = [](uint8_t x) { return (x - 0x81) / 2 * 7 % 12; };
    for (bool wide : {false, true}) for (int a = 0; a <= 2; a++) for (int s : {a, -a}) {
        uint8_t k = key_shift(c, s);
        int d = (at(k) - at(m) + 12) % 12;
        if (d == 0 || ((wide || k % 2 == m % 2) && (d == 1 || d == 11))) return s;
    }
    return 0;
}
