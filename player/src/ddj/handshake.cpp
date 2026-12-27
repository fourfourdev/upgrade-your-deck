// Ablauf: Host 50 01 (alle 200 ms, auch später als Lebenszeichen) -> DDJ 11 02 -> Host 12 2A (Aufgabe) -> DDJ 13 2A (Lösung + Aufgabe)
// -> Host 14 38 (Lösung) -> DDJ 15 02. Danach drei Nachrichten für die Anzeigen und die Abfrage aller Reglerstellungen.
// Der DDJ-FLX10 stellt keine Aufgabe: Host 50 00 (alle 200 ms), einmal die Note 9F 70 00 (der DDJ meldet seine Einstellungen), dann dieselben Nachrichten.
#include "handshake.h"
#include <cstring>
#include <random>

namespace {
#define SX 0xF0, 0x00, 0x40, 0x05, 0x00, 0x00, 0x02, 0x00, 0x00
#define PIO 0x01, 0x0B, 'P', 'i', 'o', 'n', 'e', 'e', 'r', 'D', 'J', 0x02
#define RKB 0x0B, 'r', 'e', 'k', 'o', 'r', 'd', 'b', 'o', 'x'
const uint8_t PROBE[] = {SX, 0x50, 0x01, 0xF7}, ANNOUNCE[] = {SX, 0x11, 0x02, 0xF7}, ACK[] = {SX, 0x15, 0x02, 0xF7};
const uint8_t CHAL[] = {SX, 0x12, 0x2A, PIO, RKB, 0x03, 0x12};
const uint8_t DEV[] = {SX, 0x13, 0x2A, PIO, 0x09, 'D', 'D', 'J', '1', '0', '0', '0', 0x04, 0x0A};
const uint8_t RESP[] = {SX, 0x14, 0x38, PIO, RKB, 0x04, 0x0A};
const uint8_t VENDOR[] = {0x05, 0x16, 0x08, 0x07, 0x0A, 0x00, 0x08, 0x0E, 0x0E, 0x0A, 0x0C, 0x00, 0x09, 0x00, 0x03, 0x04, 0x07, 0x06, 0x00, 0x0B, 0x09, 0x00, 0xF7};
const uint8_t JOG1[54] = {SX, 0x00, 0x0A, 0x00, 0x28, 0x00, 0x26, 0x00, 0x24, 0x15, 0x32, 0x55, 0x48, 0x14, 0x21};
const uint8_t JOG2[] = {SX, 0x00, 0x0B, 0x35, 0x60, 0x14, 0x01, 0x00, 0x00, 0xF7};
const uint8_t JOG3[] = {SX, 0x00, 0x0C, 0x00, 0x00, 0x02, 0x0E, 0x0E, 0x00, 0x00, 0x00, 0xF7};
const uint8_t ASK[] = {SX, 0x03, 0x01, 0xF7};             // "melde alle Regler"

uint32_t fnv(const uint8_t* seed, int n, const uint8_t e[4])
{
    uint32_t h = 0x811C9DC5u, s = ((uint32_t)e[0] << 24 | e[1] << 16 | e[2] << 8 | e[3]) ^ 0x680131FBu;
    for (int i = 0; i < n; i++) h = (h ^ seed[i]) * 0x01000193u;
    for (int i = 24; i >= 0; i -= 8) h = (h ^ (s >> i & 255)) * 0x01000193u;
    return h;
}
}

// Kopf des FLX10: Byte 6 und 7 sind 04 01 statt 02 00
void Handshake::send(const uint8_t* m, int n)
{
    Bytes b(m, m + n);
    if (flx_) { b[6] = 0x04; b[7] = 0x01; }
    send_(b.data(), n);
}

void Handshake::enable()
{
    uint8_t j[sizeof(JOG1)];
    memcpy(j, JOG1, sizeof(j));
    j[sizeof(j) - 1] = 0xF7;
    send(j, sizeof(j)); send(JOG2, sizeof(JOG2)); send(JOG3, sizeof(JOG3));
    send(ASK, sizeof(ASK));
    unlocked_ = true;
}

void Handshake::sysex(const uint8_t* m, int n)
{
    if (flx_) return;
    if (n == (int)sizeof(ANNOUNCE) && !memcmp(m, ANNOUNCE, n)) {
        static std::mt19937 rng{std::random_device{}()};
        Bytes b(CHAL, CHAL + sizeof(CHAL));
        for (int i = 0; i < 16; i++) b.push_back(rng() & 15);
        b.push_back(0xF7);
        send_(b.data(), (int)b.size());
    } else if (n > (int)sizeof(DEV) + 18 && !memcmp(m, DEV, sizeof(DEV))) {
        const uint8_t* t = m + sizeof(DEV);
        uint8_t e[4];
        for (int i = 0; i < 4; i++) e[i] = (uint8_t)(t[10 + 2 * i] << 4 | t[11 + 2 * i]);
        uint32_t h = fnv(e, 4, e);
        Bytes b(RESP, RESP + sizeof(RESP));
        for (int i = 28; i >= 0; i -= 4) b.push_back(h >> i & 15);
        b.insert(b.end(), VENDOR, VENDOR + sizeof(VENDOR));
        send_(b.data(), (int)b.size());
    } else if (n == (int)sizeof(ACK) && !memcmp(m, ACK, n)) enable();
}

void Handshake::tick(double now)
{
    if (!start_) start_ = now;
    if (now - last_ < 0.2) return;
    last_ = now;
    if (flx_) {
        uint8_t alive[sizeof(PROBE)];
        memcpy(alive, PROBE, sizeof alive);
        alive[10] = 0;
        send(alive, sizeof alive);
        if (!hello_) { static const uint8_t N[] = {0x9F, 0x70, 0x00}; send_(N, 3); hello_ = true; }
        else if (!unlocked_ && now - start_ > 0.9) enable();
        return;
    }
    send_(PROBE, sizeof(PROBE));
    if (!unlocked_ && now - start_ > 5) enable();       // meldet sich nicht: war schon freigeschaltet
}
