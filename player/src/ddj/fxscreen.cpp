#include "fxscreen.h"
#include <cmath>
#include <cstdlib>

static const uint8_t HEAD[10] = {0xF0, 0x00, 0x40, 0x05, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00};

// ASCII, niedrigstes Bit zuerst, in 7-Bit-Bytes zerlegt; der Name beginnt mit einem zusätzlichen 0-Bit
static void pack(Bytes& m, const std::string& s, int lead, int cap)
{
    size_t at = m.size();
    m.resize(at + cap, 0);
    int bit = lead;
    for (char c : s) {
        if ((bit + 8 + 6) / 7 > cap) break;
        for (int i = 0; i < 8; i++, bit++) if ((uint8_t)c >> i & 1) m[at + bit / 7] |= (uint8_t)(1 << bit % 7);
    }
}
Bytes FxScreen::name_msg(const std::string& s)
{
    Bytes m(HEAD, HEAD + 10);
    for (uint8_t b : {0x0A, 0x00, 0x28, 0x00, 0x26, 0x00}) m.push_back(b);
    pack(m, s, 1, 37);
    m.push_back(0xF7);
    return m;
}
Bytes FxScreen::beat_msg(const std::string& s)
{
    Bytes m(HEAD, HEAD + 10);
    m.push_back(0x0B);
    pack(m, s, 0, 6);
    m.push_back(0xF7);
    return m;
}
Bytes FxScreen::bpm_msg(double bpm)
{
    int v = bpm > 0 ? (int)lround(bpm * 100) : 0;
    if (v > 0xFFFF) v = 0xFFFF;
    Bytes m(HEAD, HEAD + 10);
    for (int b : {0x0C, 0, 0, v >> 12 & 15, v >> 8 & 15, v >> 4 & 15, v & 15, 0, 0, 0xF7}) m.push_back((uint8_t)b);
    return m;
}
void FxScreen::update(double now, const std::string& name, const std::string& beat, double bpm)
{
    int v = (int)lround(bpm * 100);
    if (name == name_ && beat == beat_ && abs(v - bpm_) < 5 && now - last_ < 2) return;
    for (Bytes m : {name_msg(name), beat_msg(beat), bpm_msg(bpm)}) {
        if (flx_) { m[6] = 0x04; m[7] = 0x01; }     // Kopf des DDJ-FLX10, der Rest ist gleich
        send_(m.data(), (int)m.size());
    }
    name_ = name; beat_ = beat; bpm_ = v; last_ = now;
}
