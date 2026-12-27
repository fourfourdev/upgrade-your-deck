// Prüft den Zerleger für MIDI und die Zuordnung der Bildschirme. Läuft auf jedem System, braucht kein Gerät.
#include <cstdio>
#include <cstdlib>
#include <string>
#include "../midi_parse.h"
#include "../screens.h"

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
static Scr scr(const char* id, int x, int w, int h, bool main = false) { Scr s; s.id = id; s.x = x; s.w = w; s.h = h; s.main = main; return s; }
static std::string roles(const std::vector<Scr>& v) { std::string o; for (auto& s : v) o += s.id + "=" + std::to_string(s.role) + (s.window ? "w " : " "); return o; }
static void screens()
{
    puts("Bildschirme zuordnen");
    std::vector<Scr> v = {scr("mac", 0, 1512, 982, true), scr("R", 2536, 1024, 600), scr("L", 1512, 1024, 600)};
    guess_roles(v);
    check("zwei Zusatzbildschirme, von links nach rechts", roles(v), "mac=0w R=2 L=1 ");
    std::vector<Scr> one = {scr("mac", 0, 1512, 982, true)}, two = {one[0], scr("X", 1512, 1024, 600)}, four = {one[0], scr("big", 1512, 2560, 1440), scr("A", -1024, 1024, 600), scr("B", -2048, 1024, 600)};
    guess_roles(one); guess_roles(two); guess_roles(four);
    check("nur der Mac: Fenster", roles(one), "mac=3w ");
    check("ein Zusatzbildschirm: beide Seiten", roles(two), "mac=0w X=3 ");
    check("die kleinen zählen, der große bleibt frei", roles(four), "mac=0w big=0 A=2 B=1 ");
    const std::string text = write_roles(v);
    // zugeklappt: der Mac fehlt, alles liegt woanders, ein Deck-Bildschirm ist jetzt der Hauptbildschirm
    std::vector<Scr> shut = {scr("L", 0, 1024, 600, true), scr("R", 1024, 1024, 600)};
    check("zugeklappt gilt die Wahl weiter", use_roles(shut, read_roles(text)) ? roles(shut) : "fragt", "L=1 R=2 ");
    std::vector<Scr> less = {scr("mac", 0, 1512, 982, true), scr("L", 1512, 1024, 600)};
    check("ein Bildschirm fehlt: neu fragen", use_roles(less, read_roles(text)) ? "nimmt" : roles(less), "mac=0 L=0 ");
    check("kaputte Datei: neu fragen", use_roles(v, read_roles("1 full\n9 full L\nx\n2 schief R\n")) ? "nimmt" : "fragt", "fragt");
    next_role(v, 0);
    check("Klick tauscht mit dem, der die Rolle hat", roles(v), "mac=1w R=2 L=0 ");
    swap_sides(v);
    check("links und rechts tauschen", roles(v), "mac=2w R=1 L=0 ");
    std::vector<Scr> t = {scr("mac", 0, 1512, 982, true), scr("same", 2536, 1024, 600), scr("same", 1512, 1024, 600)};
    name_twins(t);
    check("zwei Bildschirme mit gleicher Kennung", roles(t), "mac=0 same#2=0 same=0 ");
    const Scr s = scr("L", 1512, 1024, 600);
    check("Fenster passt", std::string(fills(s, 1512, 0, 1024, 600) ? "1" : "0") + (fills(s, 0, 0, 1024, 600) ? "1" : "0") + (fills(s, 1512, 0, 800, 600) ? "1" : "0") + (fills(s, 1512, 37, 1024, 563) ? "1" : "0"), "1001");
}
int main()
{
    screens();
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
