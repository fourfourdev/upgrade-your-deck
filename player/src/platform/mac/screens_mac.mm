// Bildschirme unter macOS. Fenster anderer Programme darf man ohne Freigabe nicht verschieben: liegt ein Deck-Fenster falsch,
// wird Chrome dafür an der richtigen Stelle neu geöffnet. Der Player läuft dabei weiter, der Ton ist nicht betroffen.
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include <atomic>
#include <cctype>
#include <cstring>
#include <fstream>
#include "screens.h"
#include "screens_mac.h"

extern char** environ;

namespace {
std::atomic<bool> stop{false};
void rest(double s) { if (CFRunLoopRunInMode(kCFRunLoopDefaultMode, s, false) == kCFRunLoopRunFinished) usleep((useconds_t)(s * 1e6)); }     // ohne Quellen kehrt die Schleife sofort zurück
void nap(double s) { const double end = CFAbsoluteTimeGetCurrent() + s; while (!stop && CFAbsoluteTimeGetCurrent() < end) rest(0.05); }     // nur mit laufender Schleife erfährt der Vorgang von neuen Bildschirmen

std::vector<Scr> screens()
{
    CGDirectDisplayID d[32];
    uint32_t n = 0;
    std::vector<Scr> v;
    if (CGGetActiveDisplayList(32, d, &n) != kCGErrorSuccess) return v;
    for (uint32_t i = 0; i < n; i++) {
        Scr s;
        const CGRect r = CGDisplayBounds(d[i]);
        s.x = (int)r.origin.x; s.y = (int)r.origin.y; s.w = (int)r.size.width; s.h = (int)r.size.height;
        s.main = CGDisplayIsMain(d[i]); s.builtin = CGDisplayIsBuiltin(d[i]); s.turn = (int)(CGDisplayRotation(d[i]) + 0.5);
        if (CFUUIDRef u = CGDisplayCreateUUIDFromDisplayID(d[i])) {
            CFStringRef t = CFUUIDCreateString(nullptr, u);
            char b[64] = "";
            if (t) { CFStringGetCString(t, b, sizeof b, kCFStringEncodingUTF8); CFRelease(t); }
            CFRelease(u);
            s.id = b;
        }
        if (s.id.empty()) s.id = "screen-" + std::to_string(CGDisplayVendorNumber(d[i])) + "-" + std::to_string(CGDisplayModelNumber(d[i])) + "-" + std::to_string(CGDisplaySerialNumber(d[i]));
        v.push_back(s);
    }
    name_twins(v);
    return v;
}
// Hinweise zu Einstellungen von macOS, je Zeile: Meldung|Abhilfe
void notes()
{
    CGDirectDisplayID d[32];
    uint32_t n = 0;
    bool mirror = false;
    if (CGGetOnlineDisplayList(32, d, &n) == kCGErrorSuccess) for (uint32_t i = 0; i < n; i++) mirror |= CGDisplayIsInMirrorSet(d[i]) != 0;
    if (mirror) printf("Your screens show the same picture (mirrored), so they cannot be used separately.|System Settings > Displays > select the screen > Use as: Extended display. Then start again.\n");
    if (n > 1 && ![NSScreen screensHaveSeparateSpaces]) printf("With this macOS setting only one screen can be full screen.|System Settings > Desktop & Dock > Mission Control > switch on \"Displays have separate Spaces\", then log out and in.\n");
}
std::string slurp_text(const std::string& f) { std::ifstream i(f); return std::string(std::istreambuf_iterator<char>(i), {}); }
bool save(const std::string& f, const std::vector<Scr>& v) { std::ofstream o(f, std::ios::trunc); o << write_roles(v); return o.good(); }
void print(const std::vector<Scr>& v)
{
    for (size_t i = 0; i < v.size(); i++) {
        char size[40];
        snprintf(size, sizeof size, "%d x %d%s", v[i].w, v[i].h, v[i].turn ? (", turned " + std::to_string(v[i].turn)).c_str() : "");
        printf("    %zu   %-24s %-26s %s%s\n", i + 1, size, role_name(v[i].role), v[i].main ? "main screen" : "", v[i].builtin ? (v[i].main ? ", built in" : "built in") : "");
    }
}

// ---- Fragen: die Nummer steht so lange groß auf jedem Bildschirm ----
struct Signs {
    std::vector<NSTextField*> text;
    std::vector<NSWindow*> win;
    explicit Signs(const std::vector<Scr>& v)
    {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        const CGFloat top = CGDisplayBounds(CGMainDisplayID()).size.height;     // AppKit zählt von unten
        for (auto& s : v) {
            const CGFloat w = 420, h = 190, x = s.main ? s.x + s.w - w - 30 : s.x + (s.w - w) / 2, y = s.main ? s.y + 50 : s.y + (s.h - h) / 2;      // auf dem Hauptbildschirm am Rand, das Terminal bleibt frei
            NSWindow* n = [[NSWindow alloc] initWithContentRect:NSMakeRect(x, top - y - h, w, h) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
            n.level = NSStatusWindowLevel; n.ignoresMouseEvents = YES; n.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces;
            NSTextField* t = [NSTextField labelWithString:@""];
            t.frame = NSMakeRect(10, 0, w - 20, h - 20); t.alignment = NSTextAlignmentCenter; t.font = [NSFont boldSystemFontOfSize:36]; t.textColor = NSColor.blackColor; t.maximumNumberOfLines = 3;
            [n.contentView addSubview:t];
            [n orderFrontRegardless];
            text.push_back(t); win.push_back(n);
        }
        show(v);
    }
    void show(const std::vector<Scr>& v)
    {
        NSColor* col[] = {[NSColor colorWithWhite:0.75 alpha:1], [NSColor colorWithRed:0.30 green:0.64 blue:1 alpha:1], [NSColor colorWithRed:1 green:0.69 blue:0.24 alpha:1], [NSColor colorWithRed:0.24 green:0.86 blue:0.59 alpha:1]};
        for (size_t i = 0; i < v.size() && i < win.size(); i++) {
            win[i].backgroundColor = col[v[i].role & 3];
            text[i].stringValue = [NSString stringWithFormat:@"%zu\n%s", i + 1, role_name(v[i].role)];
            [win[i] display];
        }
    }
    ~Signs() { for (auto* w : win) [w orderOut:nil]; }
};
bool line(std::string& out)                     // falsch: Eingabe zu Ende
{
    out.clear();
    while (!stop) {
        pollfd p{0, POLLIN, 0};
        if (poll(&p, 1, 0) > 0) { char c; if (read(0, &c, 1) != 1) return false; if (c == '\n') return true; out += c; }
        else rest(0.03);
    }
    return false;
}
int ask(const std::string& file)
{
    std::vector<Scr> v = screens();
    if (v.empty()) { printf("  No screen found.\n"); return 1; }
    if (!use_roles(v, read_roles(slurp_text(file)))) guess_roles(v);
    Signs signs(v);
    for (;;) {
        printf("\n  Which screen shows what? Every screen shows its number.\n\n");
        print(v);
        printf("\n  Enter = start like this    1 to %zu = change that screen    s = swap left and right    q = cancel\n  > ", v.size());
        fflush(stdout);
        std::string a;
        const bool more = line(a);
        a.erase(std::remove_if(a.begin(), a.end(), [](char c) { return isspace((unsigned char)c) != 0; }), a.end());
        if (stop || a == "q" || a == "Q") { printf("\n  Cancelled, nothing was changed.\n"); return 4; }
        if (a == "s" || a == "S") swap_sides(v);
        else if (const int n = atoi(a.c_str()); n >= 1 && n <= (int)v.size()) next_role(v, (size_t)n - 1);
        else if (a.empty()) break;
        else printf("  Please type a number, s, q or just Enter.\n");
        signs.show(v);
        if (!more) break;
    }
    if (!save(file, v)) { printf("  %s cannot be written.\n", file.c_str()); return 1; }
    printf("\n");
    return 0;
}

// ---- Fenster öffnen und an ihrem Platz halten ----
bool alive(int port)
{
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return false;
    timeval t{2, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    static const char Q[] = "GET /status HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
    char b[16] = "";
    const bool ok = connect(s, (sockaddr*)&a, sizeof a) == 0 && send(s, Q, sizeof Q - 1, 0) > 0 && recv(s, b, 12, 0) >= 9 && !strncmp(b, "HTTP/1.", 7);
    close(s);
    return ok;
}
struct Win { std::string name, id; bool window = false; pid_t pid = 0; double since = 0; int wrong = 0, tries = 0; bool closed = false, good = false; };
bool where(pid_t pid, CGRect& out)              // braucht keine Freigabe; das größte normale Fenster dieses Vorgangs, auch auf anderen Spaces
{
    CFArrayRef l = CGWindowListCopyWindowInfo(kCGWindowListOptionAll | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
    if (!l) return false;
    double best = 0;
    for (NSDictionary* w in (__bridge NSArray*)l) {
        if ([w[(__bridge NSString*)kCGWindowOwnerPID] intValue] != pid || [w[(__bridge NSString*)kCGWindowLayer] intValue] != 0) continue;
        CGRect r;
        if (CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(__bridge NSString*)kCGWindowBounds], &r) && r.size.width * r.size.height > best) { best = r.size.width * r.size.height; out = r; }
    }
    CFRelease(l);
    return best > 40000;
}
void shut(Win& w)
{
    if (w.pid <= 0) return;
    kill(w.pid, SIGTERM);
    for (int i = 0; i < 40; i++) { if (waitpid(w.pid, nullptr, WNOHANG) != 0) { w.pid = 0; return; } usleep(50000); }
    kill(w.pid, SIGKILL);
    waitpid(w.pid, nullptr, 0);
    w.pid = 0;
}
void open(Win& w, const Scr& s, const std::string& chrome, const std::string& data, int port)
{
    int x = s.x, y = s.y, cx = s.w, cy = s.h;
    const bool test = w.name == "test";
    if (w.window) {                             // der Hauptbildschirm bleibt benutzbar
        cx = test ? std::min(1440, s.w * 9 / 10) : (int)std::min(s.w * 0.8, s.h * 0.8 * 16 / 9);
        cy = test ? std::min(860, s.h * 85 / 100) : (int)(cx * (w.name == "both" ? 9 / 16.0 : 600 / 1024.0));
        x += (s.w - cx) / 2; y += (int)((s.h - cy) / 2.5);
    }
    std::vector<std::string> a = {chrome, "--user-data-dir=" + data + "/chrome/" + w.name, "--no-first-run", "--no-default-browser-check", "--disable-features=Translate", "--hide-crash-restore-bubble", "--use-mock-keychain",
                                  "--window-position=" + std::to_string(x) + "," + std::to_string(y), "--window-size=" + std::to_string(cx) + "," + std::to_string(cy)};
    if (!w.window) a.push_back("--kiosk");
    a.push_back("--app=http://127.0.0.1:" + std::to_string(port) + (test ? "/test" : "/?deck=" + w.name));
    std::vector<char*> p;
    for (auto& t : a) p.push_back(&t[0]);
    p.push_back(nullptr);
    posix_spawn_file_actions_t f;
    posix_spawn_file_actions_init(&f);
    posix_spawn_file_actions_addopen(&f, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&f, 2, "/dev/null", O_WRONLY, 0);
    if (posix_spawn(&w.pid, chrome.c_str(), &f, nullptr, p.data(), environ)) { w.pid = 0; w.closed = true; printf("Chrome could not be started\n"); }
    posix_spawn_file_actions_destroy(&f);
    w.since = CFAbsoluteTimeGetCurrent(); w.wrong = 0; w.good = false;
}
int keep(const std::string& file, const std::string& data, const std::string& chrome, int port, bool test)
{
    static const char* N[] = {"", "1", "2", "both"};
    std::vector<Win> win;
    bool on_main = false;
    CGDisplayRegisterReconfigurationCallback([](CGDirectDisplayID, CGDisplayChangeSummaryFlags, void*) {}, nullptr);     // ohne Anmeldung bleibt die Liste auf dem alten Stand
    std::vector<Scr> first = screens();
    if (!use_roles(first, read_roles(slurp_text(file)))) guess_roles(first);     // nichts gemerkt: nur ein Bildschirm da
    for (auto& s : first) if (s.role) { win.push_back({s.window && test ? "test" : N[s.role], s.id, s.window}); on_main |= s.window; }
    if (first.size() > 1 && ![NSScreen screensHaveSeparateSpaces]) printf("Displays have separate Spaces is off: macOS may turn the other screens black\n");
    if (test && !on_main) win.push_back({"test", "", true});         // ohne Controller: die Seite mit den Tasten
    std::string before;
    int same = 0, gone = 0, n = 0;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    while (!stop) {
        if (n++) nap(0.7);
        if (n % 7 == 0) { if (alive(port)) gone = 0; else if (++gone >= 3) break; }
        const std::vector<Scr> all = screens();
        std::string now;
        for (auto& s : all) now += s.id + " " + std::to_string(s.x) + "," + std::to_string(s.y) + "," + std::to_string(s.w) + "," + std::to_string(s.h) + "|";
        if (now != before) { if (!before.empty()) printf("Screens changed, %zu now\n", all.size()); before = now; same = 0; for (auto& w : win) w.tries = 0; if (n > 1) continue; }
        if (++same < 3 && n > 1) continue;                            // macOS ordnet noch
        for (auto& w : win) {
            if (w.pid > 0 && waitpid(w.pid, nullptr, WNOHANG) != 0) { w.pid = 0; w.closed = true; }      // von Hand geschlossen: nicht wieder aufmachen
            if (w.closed) continue;
            auto s = std::find_if(all.begin(), all.end(), [&](const Scr& x) { return w.id.empty() ? x.main : x.id == w.id; });
            if (s == all.end()) { if (w.pid) { printf("The screen for %s is gone\n", w.name.c_str()); shut(w); } continue; }
            if (!w.pid) { printf("Opening %s on %d,%d %d x %d\n", w.name.c_str(), s->x, s->y, s->w, s->h); open(w, *s, chrome, data, port); continue; }
            if (w.window || CFAbsoluteTimeGetCurrent() - w.since < 6) continue;
            CGRect r;
            if (!where(w.pid, r)) continue;
            if (fills(*s, (int)r.origin.x, (int)r.origin.y, (int)r.size.width, (int)r.size.height)) {
                if (!w.good) printf("%s fills its screen, %.0f,%.0f %.0f x %.0f\n", w.name.c_str(), r.origin.x, r.origin.y, r.size.width, r.size.height);
                w.good = true; w.wrong = 0;
                continue;
            }
            if (++w.wrong < 4 || w.tries >= 3) continue;
            w.tries++;
            printf("%s is at %.0f,%.0f %.0f x %.0f instead of %d,%d %d x %d, opening it again\n", w.name.c_str(), r.origin.x, r.origin.y, r.size.width, r.size.height, s->x, s->y, s->w, s->h);
            shut(w);
            open(w, *s, chrome, data, port);
        }
    }
    for (auto& w : win) shut(w);
    return 0;
}
}

int screens_main(int argc, char** argv)
{
    @autoreleasepool {
        std::string what = argc > 0 ? argv[0] : "", data = "data", chrome;
        int port = 8790;
        bool test = false;
        for (int i = 1; i < argc; i++) {
            const std::string a = argv[i], v = i + 1 < argc ? argv[i + 1] : "";
            if (a == "--test") test = true;
            else if (a == "--data") { data = v; i++; }
            else if (a == "--chrome") { chrome = v; i++; }
            else if (a == "--port") { port = atoi(v.c_str()); i++; }
        }
        const std::string file = data + "/screens.txt";
        for (int s : {SIGINT, SIGTERM}) signal(s, [](int) { stop = true; });
        if (what == "list") {
            for (auto& s : screens()) printf("%s  %d,%d  %d x %d  %s%sturned %d\n", s.id.c_str(), s.x, s.y, s.w, s.h, s.main ? "main  " : "", s.builtin ? "built in  " : "", s.turn);
            return 0;
        }
        if (what == "notes") { notes(); return 0; }
        if (what == "check") {                  // 0 = gemerkt und alle da, 3 = fragen, 5 = nur ein Bildschirm, nichts zu fragen
            std::vector<Scr> v = screens();
            if (!use_roles(v, read_roles(slurp_text(file)))) { printf("%zu screen%s found\n", v.size(), v.size() == 1 ? "" : "s"); return v.size() == 1 ? 5 : 3; }
            printf("%s\n", roles_text(v).c_str());
            return 0;
        }
        if (what == "ask") return ask(file);
        if (what == "swap") { std::vector<Scr> v = screens(); if (!use_roles(v, read_roles(slurp_text(file)))) return 3; swap_sides(v); return save(file, v) ? 0 : 1; }
        if (what == "keep" && !chrome.empty()) return keep(file, data, chrome, port, test);
        printf("--screens list | check | ask | swap | keep --chrome PROGRAM   [--data FOLDER] [--port 8790] [--test]\n");
        return 2;
    }
}
