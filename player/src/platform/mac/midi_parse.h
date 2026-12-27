// Zerlegt den Bytestrom von CoreMIDI in einzelne Nachrichten. Ohne Bezug zu macOS, damit es überall geprüft werden kann.
#pragma once
#include <cstdint>
#include <vector>

class MidiParser {
public:
    template <class Msg, class Sysex> void feed(const uint8_t* p, size_t n, Msg msg, Sysex sysex)
    {
        for (size_t i = 0; i < n; i++) {
            const uint8_t b = p[i];
            if (b >= 0xF8) continue;                    // Takt und Lebenszeichen dürfen überall dazwischen liegen
            if (b == 0xF0) { sx_.assign(1, b); in_sx_ = true; st_ = 0; continue; }
            if (in_sx_) {
                if (b < 0x80) { if (sx_.size() < MAX) sx_.push_back(b); continue; }
                in_sx_ = false;
                if (b == 0xF7) { sx_.push_back(b); sysex(sx_.data(), (int)sx_.size()); continue; }
            }                                           // SysEx abgebrochen: das neue Statusbyte zählt
            if (b >= 0x80) { st_ = b < 0xF0 ? b : 0; have_ = 0; continue; }
            if (!st_) continue;
            d_[have_++] = b;
            const int t = st_ & 0xF0, need = t == 0xC0 || t == 0xD0 ? 1 : 2;
            if (have_ < need) continue;
            have_ = 0;                                  // Statusbyte gilt weiter (Running Status)
            msg(st_, d_[0], (uint8_t)(need == 2 ? d_[1] : 0));
        }
    }
private:
    static constexpr size_t MAX = 4096;
    std::vector<uint8_t> sx_;
    bool in_sx_ = false;
    uint8_t st_ = 0, d_[2] = {0, 0};
    int have_ = 0;
};
