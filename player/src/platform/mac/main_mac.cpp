// Startpunkt unter macOS. Aufbau wie src/app/main.cpp (Windows), mit zwei Unterschieden:
//  - ohne Controller läuft der Player trotzdem: Ton über den normalen Ausgang des Mac, bedient über die Seite /test
//  - Hot Cues werden noch nie auf den Stick geschrieben, er wird nur gelesen
#include <signal.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#if defined(__x86_64__)
#include <xmmintrin.h>
#endif
#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>
#include "../../app/control.h"
#include "../../app/jogout.h"
#include "../../ddj/fxscreen.h"
#include "../../ddj/handshake.h"
#include "../../ddj/joginfo.h"
#include "../../ddj/leds.h"
#include "../../ui/server.h"
#include "../win/asio_out.h"
#include "../win/ddj_win.h"
#include "ctl_mac.h"
#include "screens_mac.h"
#include "test_page.h"

static std::atomic<bool> g_quit{false};
static Player* g_player;
static double g_rate = 44100;

static void nap(double s) { if (s > 0) std::this_thread::sleep_for(std::chrono::duration<double>(s)); }
static double block_time(int n)         // Zeit des Blocks, vom Zittern der Aufrufe befreit
{
    static double t = 0;
    static int before = 0;                      // der normale Mac-Ausgang ruft mit wechselnden Längen auf
    const double now = now_s(), want = t + before / g_rate, e = now - want;
    before = n;
    return t = std::fabs(e) > 0.05 ? now : want + e * 0.02;
}
static void render(float* out, int nch, int n)
{
#if defined(__x86_64__)
    _mm_setcsr(_mm_getcsr() | 0x8040);          // winzige Zahlen sofort als 0 rechnen
#elif defined(__aarch64__)
    uint64_t f;
    __asm__ volatile("mrs %0, fpcr" : "=r"(f));
    __asm__ volatile("msr fpcr, %0" : : "r"(f | (1ull << 24)));
#endif
    if (nch == 4) g_player->audio(out, n, block_time(n));
    else memset(out, 0, sizeof(float) * nch * n);
}

// Sticks liegen unter /Volumes. Verbietet macOS den Zugriff, steht der Grund in why.
static std::string find_stick(std::string& why)
{
    std::error_code e;
    why.clear();
    for (fs::directory_iterator i("/Volumes", e), end; !e && i != end; i.increment(e)) {
        std::error_code x;
        if (i->is_symlink(x)) continue;         // die eigene Festplatte
        const std::string r = i->path().string();
        if (access((r + "/PIONEER/rekordbox/export.pdb").c_str(), R_OK) == 0) return r;
        if (errno == EPERM || errno == EACCES) why = "macOS blocks access to " + r + ". Allow it for Terminal in System Settings, Privacy & Security, Files & Folders, Removable Volumes, then start again.";
    }
    return "";
}
static std::string exe_dir()
{
    char b[4096] = "";
#ifdef __APPLE__
    uint32_t n = sizeof b;
    if (_NSGetExecutablePath(b, &n)) return ".";
#else
    if (readlink("/proc/self/exe", b, sizeof b - 1) < 0) return ".";
#endif
    std::error_code e;
    fs::path p = fs::canonical(b, e);
    return (e ? fs::path(b) : p).parent_path().string();
}
static std::string clock_text(const char* format)
{
    char b[64];
    time_t t = time(nullptr);
    struct tm l;
    localtime_r(&t, &l);
    strftime(b, sizeof b, format, &l);
    return b;
}

// Zeigt, was angeschlossene Controller schicken, in der Schreibweise der Controller-Dateien. Sendet nichts, auch keine Freischaltung.
static int midi_monitor(const std::string& part)
{
    static std::mutex m;
    static MidiMonitor mon;
    auto put = [](const std::string& s) { if (!s.empty()) { fputs(s.c_str(), stdout); fflush(stdout); } };
    printf("# Shows the messages of your controller the way a controller file needs them. Nothing is sent. Ctrl+C quits.\n\n[device]\n");
    ctl_pump(0.5);                              // CoreMIDI braucht einen Moment, bis alle Geräte da sind
    asio_list();
    usb_list();
    if (!midi_listen(part, [&](uint8_t a, uint8_t b, uint8_t c) { std::lock_guard<std::mutex> l(m); put(mon.midi(a, b, c, now_s())); },
                     [&](int n) { std::lock_guard<std::mutex> l(m); put("            # system message, " + std::to_string(n) + " bytes, cannot be used in the file\n"); })) {
        printf("# No MIDI input%s found. Is the controller connected and switched on?\n", part.empty() ? "" : (" with \"" + part + "\" in its name").c_str());
        return 1;
    }
    printf("\n# Now press one button or turn one knob at a time.\n[controls]\n");
    fflush(stdout);
    while (!g_quit) { { std::lock_guard<std::mutex> l(m); put(mon.flush(now_s())); } ctl_pump(0.05); }
    midi_listen_end();
    { std::lock_guard<std::mutex> l(m); put(mon.flush(now_s(), true)); }
    return 0;
}
// In den Controller-Dateien steht der Name des ASIO-Treibers. Unter macOS heißt das Audiogerät ohne diesen Zusatz
static std::string mac_audio(std::string s)
{
    const std::string tail = " ASIO";
    if (s.size() > tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0) s.resize(s.size() - tail.size());
    return s;
}
static Bytes unhex(const std::string& s) { Bytes b; for (size_t i = 0; i + 1 < s.size(); i += 2) b.push_back((uint8_t)strtoul(s.substr(i, 2).c_str(), nullptr, 16)); return b; }

int main(int argc, char** argv)
{
    if (argc > 1 && std::string(argv[1]) == "--screens") return screens_main(argc - 2, argv + 2);
    signal(SIGPIPE, SIG_IGN);                   // ein geschlossenes Browserfenster darf den Player nicht beenden
    for (int s : {SIGINT, SIGTERM}) signal(s, [](int) { g_quit = true; });

    // Im Paket liegt web neben player, im Quellordner eine Ebene darüber (build)
    std::string root = exe_dir();
    { std::error_code e; if (!fs::exists(root + "/web", e)) root += "/.."; }
    std::string stick, web = root + "/web", data = root + "/data", joglog, only;
    int port = 8790;
    bool dry = false, check = false, computer = false;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i], v = i + 1 < argc ? argv[i + 1] : "";
        if (a == "--no-ddj") dry = true;
        else if (a == "--stick") { stick = v; i++; }
        else if (a == "--stick-read-only") {}   // unter macOS immer
        else if (a == "--computer-audio") computer = true;
        else if (a == "--port") { port = atoi(v.c_str()); i++; }
        else if (a == "--web") { web = v; i++; }
        else if (a == "--data") { data = v; i++; }
        else if (a == "--controller") { only = v; i++; }
        else if (a == "--check-controllers") check = true;
        else if (a == "--midi-monitor") return midi_monitor(v);
        else if (a == "--jog-log") { joglog = v; i++; }
        else { printf("Options: --stick /Volumes/NAME  --port 8790  --no-ddj  --computer-audio  --web FOLDER  --data FOLDER\n         --controller FILE  --check-controllers  --midi-monitor [PART OF THE NAME]\n         --screens list | check | ask | swap | keep\n"); return a == "--help" ? 0 : 2; }
    }
    // Je Controller eine Datei. Was fehlerhaft ist, wird mit Zeile und Grund gemeldet und ausgelassen.
    const fs::path folder = fs::absolute(upath(web)).parent_path() / "controllers";
    std::vector<Mapping> maps;
    std::vector<std::string> map_err;
    for (auto& f : only.empty() ? Mapping::files(folder) : std::vector<fs::path>{upath(only)}) {
        const size_t n = map_err.size();
        Mapping m = Mapping::load(f, map_err);
        if (map_err.size() == n) maps.push_back(std::move(m));
    }
    if (check) {
        for (auto& e : map_err) printf("%s\n", e.c_str());
        for (auto& m : maps) {
            printf("%s: OK, %s, %d controls, %d lamps\n", m.file.c_str(), m.name.c_str(), m.controls(), (int)m.lamps.size());
            if (!m.needed().empty()) printf("  still needed: %s\n", m.needed().c_str());
            if (!m.missing().empty()) printf("  runs without: %s\n", m.missing().c_str());
        }
        if (maps.empty() && map_err.empty()) printf("No controller files found in %s\n", folder.string().c_str());
        return map_err.empty() && !maps.empty() ? 0 : 1;
    }
    std::error_code ec;
    fs::create_directories(upath(data), ec);
    FILE* log = fopen((data + "/player.log").c_str(), "a");
    std::mutex log_m;
    auto say = [&](const std::string& s) {
        std::lock_guard<std::mutex> l(log_m);
        printf("%s\n", s.c_str());
        fflush(stdout);
        if (log) { fprintf(log, "%s  %s\n", clock_text("%Y-%m-%d %H:%M:%S").c_str(), s.c_str()); fflush(log); }
    };

    Player pl(g_rate, data);
    g_player = &pl;
    pl.log = say;
    for (size_t i = 0; i < map_err.size(); i++) { if (i < 20) say("Controller file " + map_err[i]); else { say("and " + std::to_string(map_err.size() - i) + " more"); break; } }
    std::atomic<const Mapping*> dev{nullptr};
    std::atomic<bool> linked{false};            // ein Controller ist verbunden
    std::atomic<bool> hand{false};              // Bedienung über /test und /sim erlaubt, weil keiner verbunden ist
    Control ctl(pl);
    JogOut jogs(pl);
    Handshake hs([](const uint8_t* m, int n) { if (n == 3) ddj_midi(m[0], m[1], m[2]); else ddj_sysex(m, n); });
    FxScreen fxs([&](const uint8_t* m, int n) { if (linked) ddj_sysex(m, n); });
    Leds leds([&](uint8_t a, uint8_t b, uint8_t c) { if (linked) ddj_midi(a, b, c); });
    JogInfo info([&](uint8_t a, uint8_t b, uint8_t c) { if (linked) ddj_midi(a, b, c); });
    std::mutex sim_m;
    auto use = [&](const Mapping& m) { std::lock_guard<std::mutex> l(sim_m); dev = &m; ctl.use(&m); leds.use(m.lamps, m.scale); info.reset(); jogs.use(m.model); hs.use(m.model); fxs.use(m.model); };
    auto lacks = [&](const Mapping& m) {
        if (std::string s = m.needed(); !s.empty()) say(m.name + ": the controller file still needs " + s);
        if (std::string s = m.missing(); !s.empty()) say(m.name + " runs without: " + s);
    };
    auto by_hand = [&] {                        // /test und /sim sprechen die Sprache des DDJ-1000
        for (auto& m : maps) if (m.name == "DDJ-1000" || !only.empty()) { use(m); hand = true; return; }
        say("controllers/ddj-1000.txt is missing, the test page cannot be used");
    };
    if (dry) { by_hand(); pl.ddj_ok = true; }
    auto ready = [&] { const Mapping* d = dev; return dry || (linked && d && (!d->unlock || hs.unlocked())); };
    std::atomic<long> reports{0}, jog_err{0};
    std::string audio_name = "none";            // unter log_m

    ServerHooks sh;
    sh.state = [&] { return pl.state_json(now_s()); };
    sh.get = [&](const std::string& p) -> HttpReply {
        uint32_t id = (uint32_t)strtoul(p.c_str() + std::min(p.size(), p.rfind('/') + 1), nullptr, 10);
        HttpReply r;
        if (p == "/browse") r.body = pl.browse_json();
        else if (p.rfind("/track/", 0) == 0) r.body = pl.track_json(id);
        else if (p.rfind("/mini/", 0) == 0) r.body = pl.mini_json(id);
        else if (p.rfind("/cover/", 0) == 0) { Bytes b = pl.cover(id); r.type = "image/jpeg"; r.body.assign(b.begin(), b.end()); }
        else if (p == "/fx") r.body = "{\"name\":" + jstr(pl.fx.name()) + ",\"value\":" + jstr(pl.fx.value()) + ",\"on\":" + (pl.fx.is_on() ? "true" : "false") + ",\"target\":" + std::to_string(pl.mix.fx_target) + ",\"bpm\":" + std::to_string(pl.fx_bpm(now_s())) + "}";
        else if (p == "/test") { r.type = "text/html; charset=utf-8"; r.body = TEST_PAGE; }
        else if (p == "/status") {
            int playing = 0;
            for (auto& d : pl.deck) playing += d->playing;
            char b[400];
            snprintf(b, sizeof b, "{\"ddj\":%s,\"hand\":%s,\"blocks\":%ld,\"late\":%ld,\"over\":%ld,\"load\":%.4f,\"load_max\":%.4f,\"gap_max\":%.4f,\"reports\":%ld,\"jog_err\":%ld,\"master\":%.3f,\"playing\":%d,\"tracks\":", linked || dry ? "true" : "false", hand ? "true" : "false",
                     (long)g_asio.blocks, (long)g_asio.late, (long)g_asio.over, (double)g_asio.load, (double)g_asio.load_max, (double)g_asio.gap_max, reports.load(), jog_err.load(), pl.mix.met.master[0].exchange(0), playing);
            size_t tracks;
            { std::lock_guard<std::mutex> l(pl.mx); tracks = pl.lib.tracks().size(); }
            std::lock_guard<std::mutex> l(log_m);
            r.body = b + std::to_string(tracks) + ",\"audio\":" + jstr(audio_name) + "}";
        } else r.code = 404;
        if (r.body.empty() && r.code == 200) { r.code = 404; r.type = "text/plain"; r.body = "not found"; }
        return r;
    };
    sh.post = [&](const std::string& p, const std::string& b) {
        double now = now_s();
        if (p == "/lib") {
            std::string k = json_field(b, "kind");
            int v = atoi(json_field(b, "val").c_str());
            if (k == "turn") pl.browse_key(Browse::TURN, v);
            else if (k == "load") pl.browse_key(Browse::PRESS, clampv(v, 1, 4));
            else if (k == "back") pl.browse_key(Browse::BACK, 0);
            else if (k == "view") pl.browse_key(Browse::VIEW, 0);
        } else if (p == "/ui") {
            std::string o = json_field(b, "open");
            if (!o.empty()) pl.settings.show(o == "true", now);
            for (const char* k : {"look", "theme", "farbe", "wave", "phase", "phase2", "ms", "view"}) { std::string v = json_field(b, k); if (!v.empty()) pl.settings.set(k, v, now); }
        } else if (p == "/quit") g_quit = true;
        else if (p == "/sim") {                 // ohne Controller: Nachrichten einspeisen, als kämen sie vom Gerät
            std::lock_guard<std::mutex> l(sim_m);
            if (!hand) return;
            Bytes m = unhex(json_field(b, "midi")), h = unhex(json_field(b, "hid"));
            for (size_t i = 0; i + 2 < m.size(); i += 3) ctl.midi(m[i], m[i + 1], m[i + 2]);
            if (h.size() == 64) ctl.hid(h.data(), 64, now);
        }
    };
    if (!server_start(port, web, sh)) { say("The player is already running (port " + std::to_string(port) + " is in use)."); return 1; }
    say("Player started, screens: http://127.0.0.1:" + std::to_string(port) + "/?deck=1 and ?deck=2");

    std::thread jog([&] {
        FILE* f = joglog.empty() ? nullptr : fopen(joglog.c_str(), "wb");
        double pace = now_s();
        if (!dry) boost_thread("Pro Audio");
        while (!g_quit) {
            Report r;
            const Mapping* d = dev;
            if (!ready() || !d || !d->jog_displays) { nap(0.02); jogs.reset(); continue; }
            if (!jogs.next(now_s(), r)) { nap(0.001); continue; }
            if (dry) {
                if (f) { double t = now_s(); fwrite(&t, 8, 1, f); fwrite(r.data(), 1, r.size(), f); fflush(f); }
                pace += 0.001;
                double w = pace - now_s();
                if (w > 0.002) nap(w); else if (w < -0.05) pace = now_s();
            } else if (!ddj_report(r)) { jog_err++; nap(0.005); }
            reports++;
        }
        if (f) fclose(f);
    });
    std::thread sim;
    if (dry) sim = std::thread([&] {            // Audio in Echtzeit rechnen, aber nirgends ausgeben
        static float buf[256 * 4];
        double t = now_s(), per = 256 / g_rate;
        while (!g_quit) {
            double a = now_s();
            render(buf, 4, 256);
            double u = now_s() - a;
            g_asio.blocks = g_asio.blocks + 1;
            g_asio.load = g_asio.load + (u / per - g_asio.load) * 0.01;
            if (u / per > g_asio.load_max) g_asio.load_max = u / per;
            if (u > per) g_asio.over = g_asio.over + 1;
            t += per;
            double w = t - now_s();
            if (w > 0) nap(w); else if (w < -0.2) t = now_s();
        }
    });

    bool audio = false, had_lock = false, first = true;
    double next_try = 0, next_log = now_s() + 30, next_stick = 0, next_look = 0, since = 0;
    std::string last_err, last_why;
    long l_late = 0, l_over = 0, seen_blocks = 0;
    double seen_t = 0;
    auto sound = [&](const std::string& part, const int* outs, std::string& err) {      // leerer Name = normaler Ausgang des Mac
        char name[120] = "";
        float rate = 0;
        int blk = 0;
        const int e = asio_open(part.c_str(), outs, 4, render, &rate, &blk, name, sizeof name);
        if (e == -2) err = part + " has too few audio outputs";
        else if (e) err = part.empty() ? "macOS has no audio output" : part + " was not found as an audio device";
        else if (rate != g_rate) { asio_close(); err = part + " is not running at 44.1 kHz"; }
        else if (asio_start()) { asio_close(); err = "The audio output did not start"; }
        else {
            audio = true; seen_t = now_s();
            { std::lock_guard<std::mutex> l(log_m); audio_name = name; }
            say(std::string("Audio through ") + name + ", " + std::to_string(blk) + " frames" + (part.empty() ? " (normal Mac output, without headphone cue)" : ""));
        }
        return audio;
    };
    auto silence = [&] { if (audio) asio_close(); audio = false; std::lock_guard<std::mutex> l(log_m); audio_name = "none"; };
    static const int FRONT[4] = {0, 1, 2, 3};
    while (!g_quit) {
        double now = now_s();
        if (now >= next_stick && pl.lib.tracks().empty()) {
            next_stick = now + 2;
            std::string why, s = stick.empty() ? find_stick(why) : stick;
            if (pl.open_stick(s)) say("USB stick " + s + " " + std::to_string(pl.lib.tracks().size()) + " Tracks");
            else if (!why.empty()) { { std::lock_guard<std::mutex> l(pl.mx); pl.note = "macOS blocks access to the USB stick"; } if (why != last_why) say(why); }
            last_why = why;
        }
        if (!dry && linked && now >= next_look) {       // abgezogen? Dann über den Mac weiter
            next_look = now + 1;
            const Mapping* d = dev;
            if (!ddj_present(d->midi)) {
                say(d->name + " disconnected");
                silence();
                linked = false; pl.ddj_ok = false; had_lock = false;
                ddj_close();
                first = true; next_try = 0;
            }
        }
        // Bleibt die Ausgabe stehen (umgestellt, Mac hat geschlafen), kommt kein Aufruf mehr: neu öffnen statt stumm bleiben
        if (!dry && audio) {
            if (g_asio.blocks != seen_blocks) { seen_blocks = g_asio.blocks; seen_t = now; }
            else if (now - seen_t > 3) { say("Audio stopped. Opening it again"); silence(); since = now; next_try = now + 0.5; }
        }
        if (!dry && now >= next_try && (!linked || !audio)) {
            next_try = now + 3;
            std::string err;
            if (!linked) {
                const Mapping* found = nullptr;                 // passen mehrere, zählt der genauere Name
                for (auto& m : maps) if (ddj_present(m.midi) && (!found || m.midi.size() > found->midi.size())) found = &m;
                if (found) {
                    const bool was = hand;
                    { std::lock_guard<std::mutex> l(sim_m); hand = false; }
                    use(*found);
                    hs.reset();
                    DdjHooks h{[&](uint8_t a, uint8_t b, uint8_t c) { ctl.midi(a, b, c); }, [&](const uint8_t* m, int n) { if (dev.load()->unlock) hs.sysex(m, n); }, [&](const uint8_t* r, int n, double t) { ctl.hid(r, n, t); }};
                    const bool hid = found->jog_hid || found->jog_displays;
                    if (ddj_open({found->name, found->midi, hid ? found->vid : 0, found->pid}, h, err)) {
                        silence();
                        linked = true; pl.ddj_ok = true; since = now;
                        if (was) for (auto& f : pl.mix.par.fader) f = 0;        // ab jetzt zählen die echten Fader
                        say(found->name + " connected (" + found->file + ")"); lacks(*found);
                    } else if (was) by_hand();
                }
                if (!linked && !hand && first) {
                    by_hand();
                    if (!since) for (auto& f : pl.mix.par.fader) f = 1;         // nach dem Abziehen bleiben die Fader, wo sie waren: kein Deck wird plötzlich laut
                    say("No known controller connected. The player runs without one, buttons: http://127.0.0.1:" + std::to_string(port) + "/test");
                }
                first = false;
            }
            if (!audio) {
                const Mapping* d = dev;
                if (!linked || computer) sound("", FRONT, err);
                else if (!sound(mac_audio(d->audio), d->outs, err) && now - since > 9) {   // das Audiogerät darf etwas später erscheinen als MIDI
                    say(err + ". Using the normal Mac output instead.");
                    sound("", FRONT, err = "");
                }
            }
            { std::lock_guard<std::mutex> l(pl.mx); if (!pl.lib.tracks().empty()) pl.note = err; }
            if (!err.empty() && err != last_err) say(err);
            last_err = err;
        }
        if (linked && dev.load()->unlock) hs.tick(now);
        if (linked && ready() && !had_lock) { had_lock = true; leds.reset(); info.reset(); if (dev.load()->unlock) say("Jog displays unlocked"); }
        if (const Mapping* d = dev; linked && d && d->jog_hid && d->model == Model::FLX10) { static std::string via; if (via != ctl.wheels()) { via = ctl.wheels(); say("Jog wheels come over " + via); } }
        pl.tick(now);
        DeckLeds dl[DECKS + 2];                 // die letzten beiden: das links und das rechts gewählte Deck
        for (int i = 0; i < 4; i++) {
            Deck& k = *pl.deck[i];
            DeckView v = pl.view(i);
            dl[i].shown = pl.layer(i & 1) == i; dl[i].loaded = k.loaded; dl[i].playing = k.playing; dl[i].at_cue = k.at_cue; dl[i].hp = pl.mix.par.cue[i] != 0;
            dl[i].loop = k.loop_on; dl[i].loop_beats = pl.loop_beats(i); dl[i].slip = k.slip; dl[i].slipping = k.slipping; dl[i].quantize = k.quantize; dl[i].vinyl = k.vinyl; dl[i].reverse = k.reverse;
            dl[i].sync = pl.synced(i); dl[i].master = pl.master() == i && k.playing; dl[i].master_tempo = k.master_tempo; dl[i].key_sync = pl.key_synced(i);
            dl[i].level = pl.mix.met.ch[i].exchange(0);
            for (int h = 0; h < 8; h++) dl[i].pad[h] = k.loaded && k.hot[h] >= 0 ? v.color[h] : 0;
        }
        for (int s = 0; s < 2; s++) dl[DECKS + s] = dl[pl.layer(s)];
        if (linked && ready()) {
            FxLeds fl;
            fl.on = pl.fx.is_on(); fl.autobpm = pl.fx.manual() == 0;
            fl.color = color_fx_index(pl.mix.par.ch[0].cfx_type);
            leds.update(now, dl, fl);
            if (dev.load()->jog_info) for (int i = 0; i < DECKS; i++) info.update(now, i, JogOut::live(pl, i, pl.view(i)), dl[i].master_tempo);
            if (dev.load()->fx_display) fxs.update(now, pl.fx.name(), pl.fx.value(), pl.fx_bpm(now));
        }
        if (now >= next_log) {                  // Aussetzer sofort sichtbar machen, sonst alle 5 Minuten ein Lebenszeichen
            bool bad = g_asio.late != l_late || g_asio.over != l_over;
            static int quiet = 0;
            if (bad || quiet++ % 10 == 0) {
                char b[200];
                snprintf(b, sizeof b, "Audio: %ld blocks, %ld dropouts, %ld computed late, load %.1f %% (peak %.1f %%), displays: %ld reports, %ld errors", (long)g_asio.blocks, (long)g_asio.late, (long)g_asio.over, g_asio.load * 100, g_asio.load_max * 100, reports.load(), jog_err.load());
                say(b);
            }
            l_late = g_asio.late; l_over = g_asio.over;
            next_log = now + 30;
        }
        if (dry) nap(0.02); else ctl_pump(0.02);
    }
    say("Player stopped");
    if (sim.joinable()) sim.join();
    jog.join();
    silence();
    if (linked) { linked = false; ddj_close(); }
    if (log) fclose(log);
    fflush(stdout);
    _exit(0);                                   // die Verbindungen der Monitore laufen noch; alles Wichtige ist zu
}
