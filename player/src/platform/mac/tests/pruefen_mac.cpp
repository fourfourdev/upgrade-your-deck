// Prüft den Zerleger für MIDI. Läuft auf jedem System, braucht kein Gerät.
#include <cstdio>
#include <cstdlib>
#include <string>
#include "../midi_parse.h"

static int fails = 0;
static std::string run(const std::vector<std::vector<uint8_t>>& packets)
{
    MidiParser z;
    std::string s;
    char b[40];
    for (auto& p : packets) z.feed(p.data(), p.size(), [&](uint8_t a, uint8_t c, uint8_t d) { snprintf(b, sizeof b, "%02X %02X %02X|", a, c, d); s += b; }, [&](const uint8_t* m, int n) { snprintf(b, sizeof b, "sx%d %02X %02X|", n, m[0], m[n - 1]); s += b; });
    return s;
}
static void check(const char* what, const std::string& got, const std::string& want)
{
    printf("  %s  %s\n", got == want ? "ok    " : "FEHLER", what);
    if (got != want) { printf("          %s statt %s\n", got.c_str(), want.c_str()); fails++; }
}
int main()
{
    puts("MIDI zerlegen");
    check("eine Taste", run({{0x90, 0x0B, 0x7F}}), "90 0B 7F|");
    check("mehrere Nachrichten in einem Paket", run({{0xB0, 0x00, 0x40, 0xB0, 0x20, 0x01, 0x90, 0x0B, 0x00}}), "B0 00 40|B0 20 01|90 0B 00|");
    check("Running Status", run({{0xB0, 0x00, 0x40, 0x20, 0x01}}), "B0 00 40|B0 20 01|");
    check("über zwei Pakete verteilt", run({{0x90, 0x0B}, {0x7F}}), "90 0B 7F|");
    check("Nachricht mit einem Wert", run({{0xD0, 0x11, 0xC1, 0x02}}), "D0 11 00|C1 02 00|");
    check("Lebenszeichen mittendrin", run({{0x90, 0xFE, 0x0B, 0xF8, 0x7F}}), "90 0B 7F|");
    check("SysEx in einem Paket", run({{0xF0, 0x00, 0x40, 0x05, 0xF7, 0x90, 0x0B, 0x7F}}), "sx5 F0 F7|90 0B 7F|");
    check("SysEx über drei Pakete, mit Takt darin", run({{0xF0, 0x00}, {0x40, 0xF8, 0x05}, {0x06, 0xF7}}), "sx6 F0 F7|");
    check("abgebrochenes SysEx", run({{0xF0, 0x00, 0x90, 0x0B, 0x7F}}), "90 0B 7F|");
    check("Werte ohne Statusbyte", run({{0x0B, 0x7F}, {0xF7}}), "");
    srand(1);
    std::vector<std::vector<uint8_t>> junk;
    for (int i = 0; i < 20000; i++) { std::vector<uint8_t> p(rand() % 300); for (auto& b : p) b = (uint8_t)rand(); junk.push_back(p); }
    run(junk);
    puts("  ok      20000 Pakete mit Zufallswerten: kein Absturz");
    puts(fails ? "NICHT BESTANDEN" : "BESTANDEN");
    return fails ? 1 : 0;
}
