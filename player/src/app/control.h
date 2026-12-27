// Übersetzt Tasten, Regler und Jogteller in Bedienung des Players. Was welche Nachricht bedeutet, steht in der Datei des Controllers.
#pragma once
#include <atomic>
#include "mapping.h"
#include "player.h"

class Control {
public:
    explicit Control(Player& p) : p_(p) {}
    void use(const Mapping* m);                         // vor dem Verbinden
    void midi(uint8_t st, uint8_t d1, uint8_t d2);
    void hid(const uint8_t* r, int n, double t);        // Jogteller über HID: 64 Byte ohne Berichtsnummer
    const char* wheels() const { return midi_jog_ ? "MIDI" : hid_jog_ ? "HID" : ""; }      // worüber die Teller zuletzt kamen; leer = noch nicht bewegt
private:
    void jog(int deck, double t, int steps, bool touch);
    void knob(Act a, int deck, float x);
    struct Down { const Assign* a = nullptr; int deck = 0; };
    Player& p_;
    const Mapping* m_ = nullptr;
    uint8_t cc_[16][128] = {{0}};
    bool cfx_[6] = {false}, touch_[DECKS] = {false};
    int last_[2] = {-1, -1};
    std::atomic<bool> midi_jog_{false}, hid_jog_{false};
    int shift_ = 0;                                     // so viele SHIFT-Tasten sind gedrückt
    std::vector<Down> down_ = std::vector<Down>(2 * 16 * 128);          // gedrückte Tasten: das Loslassen gehört zur selben Bedienung und zum selben Deck
    float pos_[(int)Act::FX_LEVEL + 1][DECKS];          // Stellung der Endlosregler
    double rest_[DECKS] = {0};
};
int color_fx_index(int type);                   // Nummer der Taste wie in der Controller-Datei; -1 = kein Effekt
