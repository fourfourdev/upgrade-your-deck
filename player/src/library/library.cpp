#include "library.h"
#include <algorithm>
#include <cstring>
#include <set>

namespace {
struct Buf {
    const Bytes& b;
    bool ok(size_t o, size_t n) const { return o <= b.size() && n <= b.size() - o; }
    uint8_t u8(size_t o) const { return ok(o, 1) ? b[o] : 0; }
    uint16_t le16(size_t o) const { return ok(o, 2) ? (uint16_t)(b[o] | b[o + 1] << 8) : 0; }
    uint32_t le32(size_t o) const { return ok(o, 4) ? b[o] | b[o + 1] << 8 | b[o + 2] << 16 | (uint32_t)b[o + 3] << 24 : 0; }
    uint16_t be16(size_t o) const { return ok(o, 2) ? (uint16_t)(b[o] << 8 | b[o + 1]) : 0; }
    uint32_t be32(size_t o) const { return ok(o, 4) ? (uint32_t)b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3] : 0; }
};

void put_utf8(std::string& s, uint32_t c)
{
    if (c < 0x80) s += (char)c;
    else if (c < 0x800) { s += (char)(0xC0 | c >> 6); s += (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { s += (char)(0xE0 | c >> 12); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
    else { s += (char)(0xF0 | c >> 18); s += (char)(0x80 | (c >> 12 & 63)); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
}

// DeviceSQL: kurze ASCII-Texte (Länge im ersten Byte), lange ASCII- oder UTF-16LE-Texte
std::string dstr(const Buf& p, size_t o)
{
    std::string s;
    uint8_t k = p.u8(o);
    if (!p.ok(o, 1)) return s;
    if (k & 1) {
        size_t n = k >> 1;
        if (n > 1 && p.ok(o, n)) s.assign((const char*)&p.b[o + 1], n - 1);
    } else {
        size_t n = p.le16(o + 1);
        if (n < 4 || !p.ok(o, n)) return s;
        if (k & 0x60) s.assign((const char*)&p.b[o + 4], n - 4);
        else if ((k & 0x90) == 0x90)
            for (size_t i = o + 4; i + 1 < o + n; i += 2) {
                uint32_t c = p.le16(i);
                if (!c) break;
                const uint32_t d = c >= 0xD800 && c < 0xDC00 && i + 3 < o + n ? p.le16(i + 2) : 0;
                if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); i += 2; }
                else if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;         // halbes Zeichen
                put_utf8(s, c);
            }
    }
    while (!s.empty() && !s.back()) s.pop_back();
    return utf8(s);
}

std::vector<size_t> rows(const Buf& p, uint32_t type)
{
    std::vector<size_t> out;
    size_t ps = p.le32(4);
    uint32_t nt = p.le32(8);
    if (ps < 512 || ps > 65536) return out;
    for (uint32_t t = 0; t < nt && t < 64; t++) {
        size_t tp = 0x1C + t * 16;
        if (p.le32(tp) != type) continue;
        uint32_t pg = p.le32(tp + 8), last = p.le32(tp + 12);
        std::set<uint32_t> seen;
        while (seen.insert(pg).second && p.ok(pg * ps, ps)) {
            size_t base = pg * ps;
            if (!(p.u8(base + 0x1B) & 0x40)) {
                uint32_t n = (p.le16(base + 0x18) | p.u8(base + 0x1A) << 16) & 0x1FFF;
                size_t c = base + ps;
                for (uint32_t g = 0; g < (n + 15) / 16 && c > base + 0x2C; g++) {
                    c -= 4;
                    uint16_t present = p.le16(c);
                    for (uint32_t e = 0; e < std::min(16u, n - g * 16) && c > base + 0x2A; e++) {
                        c -= 2;
                        size_t r = base + 0x28 + p.le16(c);
                        if (present >> e & 1 && r < base + ps) out.push_back(r);
                    }
                }
            }
            if (pg == last) break;
            pg = p.le32(base + 12);
        }
    }
    return out;
}
}

bool Library::open(const std::string& root)
{
    root_ = root;
    while (!root_.empty() && (root_.back() == '/' || root_.back() == '\\')) root_.pop_back();
    tracks_.clear(); nodes_.clear();
    stamp_ = 0;
    Bytes raw = slurp(upath(root_ + "/PIONEER/rekordbox/export.pdb"));
    if (raw.size() < 4096) return false;
    for (uint8_t b : raw) stamp_ = (stamp_ ^ b) * 1099511628211ull;
    Buf p{raw};
    std::map<uint32_t, std::string> artist, key, art;
    for (size_t r : rows(p, 2)) {
        uint16_t sub = p.le16(r);
        artist[p.le32(r + 4)] = dstr(p, r + (sub & 4 ? p.le16(r + 10) : p.u8(r + 9)));
    }
    for (size_t r : rows(p, 5)) key[p.le32(r)] = dstr(p, r + 8);
    for (size_t r : rows(p, 0x0D)) art[p.le32(r)] = dstr(p, r + 4);
    for (size_t r : rows(p, 0)) {
        TrackInfo t;
        auto s = [&](int i) { return dstr(p, r + p.le16(r + 0x5E + i * 2)); };
        t.id = p.le32(r + 0x48);
        t.bpm = p.le32(r + 0x38) / 100.0;
        t.dur = p.le16(r + 0x54);
        t.title = s(17); t.path = s(20); t.anlz = s(14); t.added = s(10);
        t.artist = artist[p.le32(r + 0x44)];
        t.key = key[p.le32(r + 0x20)];
        t.art = art[p.le32(r + 0x1C)];
        if (t.title.empty()) t.title = s(19);
        t.root = root_;
        if (t.id && !t.path.empty()) tracks_[t.id] = t;
    }
    for (size_t r : rows(p, 7)) {
        Node n;
        n.parent = p.le32(r); n.sort = p.le32(r + 8); n.id = p.le32(r + 12); n.folder = p.le32(r + 16) != 0;
        n.name = dstr(p, r + 20);
        nodes_[n.id] = n;
    }
    std::map<uint32_t, std::map<uint32_t, uint32_t>> ent;
    for (size_t r : rows(p, 8)) ent[p.le32(r + 8)][p.le32(r)] = p.le32(r + 4);
    for (auto& [pl, es] : ent) {
        auto n = nodes_.find(pl);
        if (n == nodes_.end()) continue;
        for (auto& [i, t] : es) if (tracks_.count(t)) n->second.tracks.push_back(t);
    }
    return !tracks_.empty();
}

std::vector<const Node*> Library::children(uint32_t parent) const
{
    std::vector<const Node*> v;
    for (auto& [i, n] : nodes_) if (n.parent == parent) v.push_back(&n);
    std::stable_sort(v.begin(), v.end(), [](auto a, auto b) { return a->sort < b->sort; });
    return v;
}

void Library::renumber(const std::function<uint32_t(TrackInfo&)>& f)
{
    std::map<uint32_t, TrackInfo> v;
    std::map<uint32_t, uint32_t> to;
    for (auto& [id, t] : tracks_) { const uint32_t n = to[id] = f(t); t.id = n; v[n] = std::move(t); }
    tracks_ = std::move(v);
    for (auto& [i, n] : nodes_) for (auto& t : n.tracks) t = to[t];
}

Bytes Library::cover(const TrackInfo& t, bool big)
{
    if (t.art.empty()) return {};
    if (big) {
        std::string m = t.art;
        size_t d = m.rfind('.');
        if (d != std::string::npos) { m.insert(d, "_m"); Bytes b = slurp(upath(t.root + m)); if (!b.empty()) return b; }
    }
    return slurp(upath(t.root + t.art));
}

Anlz Library::anlz(const TrackInfo& t) { return t.anlz.empty() ? Anlz{} : read_anlz(t.root + t.anlz); }

static void read_tags(const Bytes& raw, Anlz& a)
{
    Buf p{raw};
    if (raw.size() < 12 || memcmp(raw.data(), "PMAI", 4)) return;
    for (size_t o = p.be32(4); p.ok(o, 12);) {
        std::string k((const char*)&raw[o], 4);
        size_t lh = p.be32(o + 4), lt = p.be32(o + 8);
        if (lt < 12 || lh > lt || !p.ok(o, lt)) break;
        auto body = [&] { return Bytes(raw.begin() + o + lh, raw.begin() + o + lt); };
        if (k == "PQTZ" && a.beats.empty())
            for (uint32_t i = 0, n = p.be32(o + 20); i < n && o + lh + i * 8 + 8 <= o + lt; i++)
                a.beats.push_back({p.be16(o + lh + i * 8), p.be16(o + lh + i * 8 + 2), p.be32(o + lh + i * 8 + 4)});
        else if (k == "PWV4") a.pwv4 = body();
        else if (k == "PWV5") a.pwv5 = body();
        else if (k == "PWV6") a.pwv6 = body();
        else if (k == "PWV7") a.pwv7 = body();
        else if (k == "PCO2") {
            bool mem = p.be32(o + 12) == 0;
            size_t e = o + lh;
            for (int i = 0, n = p.be16(o + 16); i < n && e + 0x1C <= o + lt; i++) {
                size_t ll = p.be32(e + 8);
                if (ll < 0x1C) break;
                Cue c;
                c.memory = mem; c.hot = (int)p.be32(e + 12); c.type = p.u8(e + 16); c.ms = p.be32(e + 20);
                if (c.type == 2) c.loop_ms = p.be32(e + 24);
                if (ll >= 0x2C) {
                    size_t cp = e + 0x2C + p.be32(e + 0x28);
                    if (cp + 4 <= e + ll) { c.colored = true; c.code = p.u8(cp); c.r = p.u8(cp + 1); c.g = p.u8(cp + 2); c.b = p.u8(cp + 3); }
                }
                a.cues.push_back(c);
                e += ll;
            }
        }
        o += lt;
    }
}

Anlz read_anlz(const std::string& dat)
{
    Anlz a;
    std::string base = dat.substr(0, dat.rfind('.'));
    int n = 0;
    for (const char* e : {".DAT", ".EXT", ".2EX"}) { const Bytes b = slurp(upath(base + e)); if (!b.empty() && e[1] != '2') n++; read_tags(b, a); }
    a.whole = n == 2;
    return a;
}
