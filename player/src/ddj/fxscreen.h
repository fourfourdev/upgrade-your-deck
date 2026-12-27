// Kleines Beat-FX-Display im DDJ: Effektname, Beat-Wert, BPM (SysEx, aus eigenem Mitschnitt entschlüsselt).
#pragma once
#include <functional>
#include <string>
#include "jogscreen.h"

class FxScreen {
public:
    explicit FxScreen(std::function<void(const uint8_t*, int)> send) : send_(std::move(send)) {}
    void update(double now, const std::string& name, const std::string& beat, double bpm);      // schickt nur bei Änderung, sonst alle 2 s
    void use(Model m) { flx_ = m == Model::FLX10; last_ = -9; }
    static Bytes name_msg(const std::string& s);
    static Bytes beat_msg(const std::string& s);
    static Bytes bpm_msg(double bpm);
private:
    std::function<void(const uint8_t*, int)> send_;
    std::string name_, beat_;
    bool flx_ = false;
    int bpm_ = -1;
    double last_ = -9;
};
