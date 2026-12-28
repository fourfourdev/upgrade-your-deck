// Startpunkt unter Windows: verbindet den Player mit Controller, ASIO und den Monitoren.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <xmmintrin.h>
#include <cstring>
#include <thread>
#include "../ddj/handshake.h"
#include "../ddj/joginfo.h"
#include "../ddj/leds.h"
#include "../ddj/fxscreen.h"
#include "../platform/win/asio_out.h"
#include "../platform/win/ddj_win.h"
#include "../platform/win/diag_win.h"
#include "../ui/server.h"
#include "control.h"
#include "jogout.h"
#include "link.h"

static std::atomic<bool> g_quit{false};
static Player* g_player;
static double g_rate = 44100;

static double block_time(int n)         // Zeit des Blocks, vom Zittern der Aufrufe befreit
{
    static double t = 0;
    double now = now_s(), e = now - (t + n / g_rate);
    return t = fabs(e) > 0.05 ? now : t + n / g_rate + e * 0.02;
}
static std::mutex g_render;                      // Treiber oder stille Uhr, nie beide
static std::atomic<double> g_asio_t{0};         // wann der Treiber zuletzt einen Block geholt hat
static void render_now(float* out, int n)
{
    _mm_setcsr(_mm_getcsr() | 0x8040);          // winzige Zahlen sofort als 0 rechnen
    g_player->audio(out, n, block_time(n));
}
static void render(float* out, int nch, int n)
{
    g_asio_t = now_s();
    std::unique_lock<std::mutex> l(g_render, std::try_to_lock);     // nie warten; belegt ist es nur im Moment des Wechsels
    if (nch == 4 && l) render_now(out, n);
    else memset(out, 0, sizeof(float) * nch * n);
}
static BOOL WINAPI on_ctrl(DWORD) { g_quit = true; Sleep(3000); return TRUE; }

// Hat Windows auf dem Laufwerk Fehler vermerkt (nach Abziehen ohne Auswerfen)? Dann nicht darauf schreiben.
static bool volume_ok(const std::string& root)
{
    std::error_code e;
    fs::path p = fs::absolute(upath(root + "/"), e).root_name();
    HANDLE h = CreateFileW((L"\\\\.\\" + p.wstring()).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_ACCESS_DENIED;        // feste Platten: ohne Adminrechte keine Auskunft
    ULONG f = 0;
    DWORD n = 0;
    const BOOL ok = DeviceIoControl(h, FSCTL_IS_VOLUME_DIRTY, nullptr, 0, &f, sizeof f, &n, nullptr);
    CloseHandle(h);
    return ok && !(f & VOLUME_IS_DIRTY);
}
static std::string find_stick()
{
    DWORD m = GetLogicalDrives();
    for (char c = 'D'; c <= 'Z'; c++) {
        std::string r = std::string(1, c) + ":";
        if (!(m >> (c - 'A') & 1)) continue;
        if (const UINT k = GetDriveTypeA((r + "\\").c_str()); k == DRIVE_CDROM || k == DRIVE_REMOTE) continue;     // ein Netzlaufwerk kann lange hängen
        std::error_code e;
        if (fs::exists(upath(r + "/PIONEER/rekordbox/export.pdb"), e)) return r;
    }
    return "";
}
// Kennung: die Nummer, die der Datenträger beim Formatieren bekam, bei einem Ordner auch dessen Pfad. Leer: nicht da.
// "?" vorn: Laufwerk ohne Nummer. Es wird gelesen, aber nie beschrieben, denn zwei Sticks wären nicht zu unterscheiden
static std::string stick_id(const std::string& root)
{
    std::error_code e;
    if (root.empty()) return "";
    if (!fs::exists(upath(root + "/"), e)) return "";
    fs::path p = fs::canonical(upath(root + "/"), e);
    if (e) p = fs::absolute(upath(root + "/"), e);      // manche virtuellen Laufwerke kennen keinen endgültigen Pfad
    DWORD nr = 0;
    if (!GetVolumeInformationW((p.root_name().wstring() + L"\\").c_str(), nullptr, 0, &nr, nullptr, nullptr, nullptr, 0) || !nr) return "?" + p.generic_u8string();
    char b[16];
    snprintf(b, sizeof b, "%04X-%04X", (unsigned)nr >> 16, (unsigned)nr & 0xFFFF);
    return b + p.relative_path().generic_u8string();
}
// Dasselbe und der Stand der Datenbank: ändert sich, wenn der Stick weg ist, ein anderer steckt oder rekordbox neu exportiert hat
static std::string stick_mark(const std::string& root)
{
    std::error_code e, f;
    const fs::path p = upath(root + "/PIONEER/rekordbox/export.pdb");
    const auto n = fs::file_size(p, e);
    const auto t = fs::last_write_time(p, f);
    const std::string id = e || f ? "" : stick_id(root);
    return id.empty() ? "" : id + "|" + std::to_string(n) + "|" + std::to_string(t.time_since_epoch().count());
}
static std::string exe_dir()
{
    wchar_t b[MAX_PATH];
    GetModuleFileNameW(nullptr, b, MAX_PATH);
    return fs::path(b).parent_path().u8string();
}
// Zeigt, was angeschlossene Controller schicken, in der Schreibweise der Controller-Dateien. Sendet nichts, auch keine Freischaltung.
static int midi_monitor(const std::string& part)
{
    static std::mutex m;
    static MidiMonitor mon;
    auto put = [](const std::string& s) { if (!s.empty()) { fputs(s.c_str(), stdout); fflush(stdout); } };
    printf("# Shows the messages of your controller the way a controller file needs them. Nothing is sent. Ctrl+C quits.\n\n[device]\n");
    asio_list();
    if (!midi_listen(part, [&](uint8_t a, uint8_t b, uint8_t c) { std::lock_guard<std::mutex> l(m); put(mon.midi(a, b, c, now_s())); },
                     [&](int n) { std::lock_guard<std::mutex> l(m); put("            # system message, " + std::to_string(n) + " bytes, cannot be used in the file\n"); })) {
        printf("# No free MIDI input%s found. Is the controller connected and every other DJ program closed?\n", part.empty() ? "" : (" with \"" + part + "\" in its name").c_str());
        return 1;
    }
    printf("\n# Now press one button or turn one knob at a time.\n[controls]\n");
    fflush(stdout);
    while (!g_quit) { { std::lock_guard<std::mutex> l(m); put(mon.flush(now_s())); } Sleep(50); }
    midi_listen_end();
    return 0;
}
static Bytes unhex(const std::string& s) { Bytes b; for (size_t i = 0; i + 1 < s.size(); i += 2) b.push_back((uint8_t)strtoul(s.substr(i, 2).c_str(), nullptr, 16)); return b; }

// Die Angaben beim Start als UTF-8. argv käme in der Schreibweise des Systems, dann scheitern Ordner wie C:\Users\Jörg
static std::vector<std::string> args_utf8()
{
    int n = 0;
    std::vector<std::string> o;
    LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n);
    for (int i = 0; w && i < n; i++) {
        const int len = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, nullptr, 0, nullptr, nullptr);
        std::string s(len > 0 ? len - 1 : 0, 0);
        if (len > 1) WideCharToMultiByte(CP_UTF8, 0, w[i], -1, &s[0], len, nullptr, nullptr);
        o.push_back(std::move(s));
    }
    if (w) LocalFree(w);
    return o;
}

int main()
{
    const std::vector<std::string> argv = args_utf8();
    const int argc = (int)argv.size();
    // Im ZIP liegt web neben player.exe, im Quellordner zwei Ebenen darüber (build/Release)
    std::string root = exe_dir();
    { std::error_code e; if (!fs::exists(upath(root + "/web"), e)) root += "/../.."; }
    std::string stick, web = root + "/web", data = root + "/data", joglog, only;
    int port = 8790;
    bool dry = false, stick_ro = false, check = false, diag = false, diag_free = false;
    std::string diag_part;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i], v = i + 1 < argc ? argv[i + 1] : "";
        if (a == "--version") { printf("%s\n", PLAYER_VERSION); return 0; }
        if (a == "--no-ddj") dry = true;
        else if (a == "--stick") { stick = v; i++; }
        else if (a == "--stick-read-only") stick_ro = true;
        else if (a == "--port") { port = atoi(v.c_str()); i++; }
        else if (a == "--web") { web = v; i++; }
        else if (a == "--data") { data = v; i++; }
        else if (a == "--controller") { only = v; i++; }
        else if (a == "--check-controllers") check = true;
        else if (a == "--midi-monitor") { SetConsoleCtrlHandler([](DWORD) -> BOOL { g_quit = true; Sleep(500); return TRUE; }, TRUE); return midi_monitor(v); }
        else if (a == "--free") diag_free = true;
        else if (a == "--diagnose") { diag = true; if (!v.empty() && v.rfind("--", 0) != 0) { diag_part = v; i++; } }
        else if (a == "--jog-log") { joglog = v; i++; }
        else { printf("Options: --stick D:  --port 8790  --stick-read-only  --no-ddj  --web FOLDER  --data FOLDER\n         --controller FILE  --check-controllers  --midi-monitor [PART OF THE NAME]  --diagnose [PART OF THE NAME] [--free]\n"); return a == "--help" ? 0 : 2; }
    }
    SetConsoleOutputCP(CP_UTF8);
    if (diag) {
        // Aufnahme eines Controllers, der Player selbst läuft dabei nicht. Schließen des Fensters: kurz warten, bis gesichert ist
        SetConsoleCtrlHandler([](DWORD) -> BOOL { g_quit = true; Sleep(2500); return TRUE; }, TRUE);
        const int r = diagnose_run(diag_part, root, data, g_quit, diag_free);
        fflush(stdout);
        TerminateProcess(GetCurrentProcess(), (UINT)r);         // der Faden für die Tastatur wartet noch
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
        for (auto& m : maps) printf("%s: OK, %s, %d controls, %d lamps\n", m.file.c_str(), m.name.c_str(), m.controls(), (int)m.lamps.size()), printf("%s%s", m.needed().empty() ? "" : ("  still needed: " + m.needed() + "\n").c_str(), m.missing().empty() ? "" : ("  runs without: " + m.missing() + "\n").c_str());
        if (maps.empty() && map_err.empty()) printf("No controller files found in %s\n", folder.u8string().c_str());
        return map_err.empty() && !maps.empty() ? 0 : 1;
    }
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    std::error_code ec;
    fs::create_directories(upath(data), ec);
    FILE* log = _wfopen(upath(data + "/player.log").c_str(), L"a");
    auto say = [&](const std::string& s) {
        SYSTEMTIME t;
        GetLocalTime(&t);
        printf("%s\n", s.c_str());
        fflush(stdout);
        if (log) { fprintf(log, "%04d-%02d-%02d %02d:%02d:%02d  %s\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, s.c_str()); fflush(log); }
    };

    // Ohne Fenster würde Windows den Player drosseln und den Rechner schlafen legen
    PROCESS_POWER_THROTTLING_STATE pt{PROCESS_POWER_THROTTLING_CURRENT_VERSION, PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION, 0};
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pt, sizeof pt);
    timeBeginPeriod(1);
    if (!dry) {
        SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
        SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
    }
    Player pl(g_rate, data);
    g_player = &pl;
    pl.log = say;
    pl.stick_ok = [](const std::string& r) { return volume_ok(r); };
    pl.stick_id = stick_id;
    // Auf den Stick geschrieben wird nur, wenn es jemand ausdrücklich eingeschaltet hat (Start.cmd -SaveCuesToStick on)
    std::string save_cues;
    { std::ifstream f(upath(data + "/save-cues-to-stick.txt")); f >> save_cues; }
    if (!stick_ro && save_cues == "on") {
        SYSTEMTIME t;
        GetLocalTime(&t);
        char b[40];
        snprintf(b, sizeof b, "/stick-backup/%04d-%02d-%02d_%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        pl.backup_dir = data + b;
        say("Saving hot cues to the stick is on, originals go to data" + std::string(b));
    }
    for (size_t i = 0; i < map_err.size(); i++) { if (i < 20) say("Controller file " + map_err[i]); else { say("and " + std::to_string(map_err.size() - i) + " more"); break; } }
    const Mapping* dev = nullptr;               // der angeschlossene Controller; wechselt nur unter dev_m und ohne offene Verbindung
    std::mutex dev_m;
    Control ctl(pl);
    JogOut jogs(pl);
    Handshake hs([](const uint8_t* m, int n) { if (n == 3) ddj_midi(m[0], m[1], m[2]); else ddj_sysex(m, n); });
    FxScreen fxs([&](const uint8_t* m, int n) { if (!dry) ddj_sysex(m, n); });
    Leds leds([&](uint8_t a, uint8_t b, uint8_t c) { if (!dry) ddj_midi(a, b, c); });
    JogInfo info([&](uint8_t a, uint8_t b, uint8_t c) { if (!dry) ddj_midi(a, b, c); });
    auto use = [&](const Mapping& m) { std::lock_guard<std::mutex> l(dev_m); dev = &m; ctl.use(&m); leds.use(m.lamps, m.scale); info.reset(); jogs.use(m.model); hs.use(m.model); fxs.use(m.model); };
    auto lacks = [&](const Mapping& m) {
        if (std::string s = m.needed(); !s.empty()) say(m.name + ": the controller file still needs " + s);
        if (std::string s = m.missing(); !s.empty()) say(m.name + " runs without: " + s);
    };
    if (dry) for (auto& m : maps) if (!dev && (!only.empty() || m.name == "DDJ-1000")) { use(m); lacks(m); }
    auto ready = [&] { return dry || (pl.ddj_ok && (!dev->unlock || hs.unlocked())); };
    std::mutex sim_m;
    std::atomic<long> reports{0}, jog_err{0};
    std::atomic<bool> jog_reset{false};
    std::atomic<bool> plugged{true};            // nur ohne DDJ: Tests ziehen den Controller ab
    auto find = [&](std::string& err) {
        const Mapping* found = nullptr;                 // passen mehrere, zählt der genauere Name
        std::string names;
        for (auto& m : maps) {
            names += (names.empty() ? "" : ", ") + m.name;
            if (ddj_present(m.midi) && (!found || m.midi.size() > found->midi.size())) found = &m;
        }
        if (!found) err = maps.empty() ? "No usable controller file, see data\\player.log" : names + " not found";
        return found;
    };
    LinkIo io;
    io.say = say;
    io.blocks = [] { return (long)g_asio.blocks; };
    io.lost = [] { return ddj_lost(); };
    io.present = [&] { return dry ? plugged.load() : dev && ddj_present(dev->midi); };
    io.reset = [&] { return !dry && asio_reset_wanted(); };
    io.connect = [&](std::string& err) {
        if (dry) { if (!plugged) err = "Controller not found"; else if (dev) use(*dev); return plugged.load(); }
        const Mapping* m = find(err);
        if (!m) return false;
        use(*m);
        DdjHooks h{[&](uint8_t a, uint8_t b, uint8_t c) { ctl.midi(a, b, c); }, [&](const uint8_t* x, int n) { if (dev->unlock) hs.sysex(x, n); }, [&](const uint8_t* x, int n, double t) { ctl.hid(x, n, t); }};
        const bool hid = m->jog_hid || m->jog_displays;
        if (!ddj_open({m->name, m->midi, hid ? m->vid : 0, m->pid}, h, err)) return false;
        say(m->name + " connected (" + m->file + ")");
        lacks(*m);
        return true;
    };
    io.disconnect = [&] { pl.ddj_ok = false; if (!dry) ddj_close(); std::lock_guard<std::mutex> l(sim_m); ctl.release(); };
    io.sound_on = [&](std::string& err) {
        if (dry) return true;
        float rate = 0;
        int blk = 0;
        char name[80] = "";
        if (int e = asio_open(dev->audio.c_str(), dev->outs, 4, render, &rate, &blk, name, sizeof name)) err = e == -1 ? dev->audio + " ASIO driver not found" : "The driver of the " + dev->name + " does not start";
        else if (rate != g_rate) { asio_close(); err = "The " + dev->name + " is not running at 44.1 kHz"; }
        else if (asio_start()) { asio_close(); err = "Audio output is in use: another program is playing through the " + dev->name; }
        else say(std::string("Audio through ") + name + ", " + std::to_string(blk) + " frames");
        return err.empty();
    };
    io.sound_off = [&] { if (!dry) asio_close(); };
    Link link(io);

    ServerHooks sh;
    sh.state = [&] { return pl.state_json(now_s()); };
    sh.get = [&](const std::string& p) -> HttpReply {
        uint32_t id = (uint32_t)strtoul(p.c_str() + std::min(p.size(), p.rfind('/') + 1), nullptr, 10);
        HttpReply r;
        if (p == "/browse") r.body = pl.browse_json();
        else if (p.rfind("/rows/", 0) == 0) r.body = pl.rows_json((int)std::min(id, 10000000u));
        else if (p.rfind("/track/", 0) == 0) r.body = pl.track_json(id);
        else if (p.rfind("/mini/", 0) == 0) r.body = pl.mini_json(id);
        else if (p.rfind("/cover/", 0) == 0) { Bytes b = pl.cover(id); r.type = "image/jpeg"; r.body.assign(b.begin(), b.end()); }
        else if (p == "/fx") r.body = "{\"name\":" + jstr(pl.fx.name()) + ",\"value\":" + jstr(pl.fx.value()) + ",\"on\":" + (pl.fx.is_on() ? "true" : "false") + ",\"target\":" + std::to_string(pl.mix.fx_target) + ",\"bpm\":" + std::to_string(pl.fx_bpm(now_s())) + "}";
        else if (p == "/status") {
            char b[400];
            snprintf(b, sizeof b, "{\"ddj\":%s,\"blocks\":%ld,\"late\":%ld,\"over\":%ld,\"load\":%.4f,\"load_max\":%.4f,\"gap_max\":%.4f,\"reports\":%ld,\"jog_err\":%ld,\"master\":%.3f,\"playing\":%d}", pl.ddj_ok ? "true" : "false", g_asio.blocks, g_asio.late,
                     g_asio.over, g_asio.load, g_asio.load_max, g_asio.gap_max, reports.load(), jog_err.load(), pl.mix.met.master[0].load(), [&] { int n = 0; for (int i = 0; i < 4; i++) n += pl.deck[i]->playing; return n; }());
            r.body = b;
            r.body.insert(r.body.size() - 1, ",\"version\":" + jstr(PLAYER_VERSION) + ",\"sound\":" + (link.ok() ? "true" : "false") + ",\"error\":" + jstr(link.message(now_s())));
        } else r.code = 404;
        if (r.body.empty() && r.code == 200) { r.code = 404; r.type = "text/plain"; r.body = "not found"; }
        return r;
    };
    sh.post = [&](const std::string& p, const std::string& b) {
        double now = now_s();
        if (p == "/lib") {
            std::string k = json_field(b, "kind");
            int v = atoi(json_field(b, "val").c_str());
            const uint32_t id = (uint32_t)strtoul(json_field(b, "id").c_str(), nullptr, 10);
            if (k == "turn") pl.browse_key(Browse::TURN, v);
            else if (k == "tap" || k == "open") pl.screen_tap(v, id, k == "open");
            else if (k == "load" && id) pl.screen_load(id, clampv(v, 1, 4));
            else if (k == "back") pl.screen_key(Browse::BACK, 0);
            else if (k == "view") pl.screen_key(Browse::VIEW, 0);
            else if (k == "bar") pl.screen_key(Browse::BAR, 0);
            else if (k == "jump") pl.screen_key(Browse::JUMP, v);
            else if (k == "find") pl.screen_find(url_text(json_field(b, "text")));
            else if (k == "sort") pl.screen_sort(json_field(b, "by"));
            else if (k == "fits") pl.screen_fits(json_field(b, "on") == "true");
            else if (k == "keep") pl.screen_keep();
        } else if (p == "/ui") {
            std::string o = json_field(b, "open");
            if (!o.empty()) pl.show_settings(o == "true");
            if (std::string w = json_field(b, "screen"); !w.empty()) pl.settings.screen(w);
            if (int z = atoi(json_field(b, "zoomstep").c_str())) pl.settings.zoom_step(z);
            for (auto& k : Settings::keys()) { std::string v = json_field(b, k); if (!v.empty()) pl.settings.set(k, v, now); }
        } else if (p == "/quit") g_quit = true;
        else if (p == "/sim" && dry) {          // Tests ohne DDJ: Nachrichten einspeisen, als kämen sie vom Gerät
            if (std::string c = json_field(b, "controller"); !c.empty()) plugged = c == "in";
            if (!link.linked()) return;
            std::lock_guard<std::mutex> l(sim_m);
            Bytes m = unhex(json_field(b, "midi")), h = unhex(json_field(b, "hid"));
            for (size_t i = 0; i + 2 < m.size(); i += 3) ctl.midi(m[i], m[i + 1], m[i + 2]);
            if (h.size() == 64) ctl.hid(h.data(), 64, now);
        }
    };
    if (!server_start(port, web, sh)) { say("The player is already running (port " + std::to_string(port) + " is in use)."); return 1; }
    say("Player started, version " PLAYER_VERSION ", screens: http://127.0.0.1:" + std::to_string(port) + "/?deck=1 and ?deck=2");

    std::thread jog([&] {
        FILE* f = joglog.empty() ? nullptr : _wfopen(upath(joglog).c_str(), L"wb");
        double pace = now_s();
        int bad = 0;                            // Fehler hintereinander
        while (!g_quit) {
            Report r;
            bool any = false;
            {
                std::lock_guard<std::mutex> l(dev_m);
                const bool on = ready() && dev && dev->jog_displays;
                if (!on || jog_reset.exchange(false)) jogs.reset();
                any = on && jogs.next(now_s(), r);
            }
            if (!any) { Sleep(ready() ? 1 : 20); continue; }
            if (dry) {
                if (f) { double t = now_s(); fwrite(&t, 8, 1, f); fwrite(r.data(), 1, r.size(), f); fflush(f); }
                pace += 0.001;
                double w = pace - now_s();
                if (w > 0.002) Sleep((DWORD)(w * 1000)); else if (w < -0.05) pace = now_s();
            } else if (ddj_report(r)) bad = 0;
            else {
                jog_err++;
                if (++bad == 200) say("The jog displays do not answer");
                Sleep(bad < 200 ? 5 : 1000);     // nicht endlos dagegen anschreiben
            }
            reports++;
        }
        if (f) fclose(f);
    });
    // Holt der Treiber keinen Ton mehr ab (Controller weg), laufen die Decks still weiter: nach dem Einstecken stimmt die Stelle.
    // Ohne DDJ rechnet derselbe Faden immer, in Echtzeit und ohne Ausgabe.
    std::thread clock([&] {
        static float buf[256 * 4];
        if (dry) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);     // Vorrang wie der Faden des Tontreibers, sonst messen Tests nur die übrige Last
        double t = now_s();
        const double per = 256 / g_rate;
        while (!g_quit) {
            double a = now_s();
            if (!dry && a - g_asio_t < 0.25) { Sleep(50); t = now_s(); continue; }
            { std::lock_guard<std::mutex> l(g_render); render_now(buf, 256); }
            if (dry && plugged && link.sound()) {
                double u = now_s() - a;
                g_asio.blocks++;
                g_asio.load += (u / per - g_asio.load) * 0.01;
                if (u / per > g_asio.load_max) g_asio.load_max = u / per;
                if (u > per) g_asio.over++;
            }
            t += per;
            double w = t - now_s();
            if (w > 0) Sleep((DWORD)(w * 1000)); else if (w < -0.2) t = now_s();
        }
    });
    // Öffnen und Schließen kann dauern oder hängen: eigener Faden, damit Bedienung und Screens weiterlaufen. Auch der Treiber läuft nur hier
    std::atomic<bool> link_done{false};
    std::thread linker([&] {
        while (!g_quit) {
            link.tick(now_s());
            pl.ddj_ok = link.linked();
            for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);      // manche ASIO-Treiber brauchen das
            Sleep(20);
        }
        link.close();
        link_done = true;
    });

    // Der Stick: eigener Faden, denn ein sterbender Stick kann jeden Zugriff lange aufhalten
    std::atomic<bool> stick_done{false};
    std::thread sticks([&] {
        SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, nullptr);       // keine Windows-Fenster wegen leerer Kartenleser
        std::string on, mark;
        int miss = 0;
        while (!g_quit) {
            int pause = 1000;
            try {
                if (!on.empty()) {
                    const std::string m = stick_mark(on);
                    if (m == mark) miss = 0;
                    else if (++miss < 2) pause = 300;                   // ein Wackler ist noch kein Abziehen
                    else {
                        say(m.empty() ? "USB stick " + on + " removed" : "USB stick " + on + " has changed, reading it again");
                        pl.close_stick(m.empty());
                        on.clear();
                    }
                }
                if (on.empty()) {
                    const std::string s = stick.empty() ? find_stick() : stick, id = stick_id(s), m = stick_mark(s);
                    if (pl.open_stick(id.empty() ? "" : s, id)) { on = s; mark = m; miss = 0; say("USB stick " + s + " " + std::to_string(pl.tracks()) + " Tracks"); }
                }
            } catch (const std::exception& e) { say(std::string("USB stick: ") + e.what()); }
            for (int i = 0; i < pause && !g_quit; i += 50) { Sleep(50); try { pl.check_files(0.01); } catch (const std::exception&) {} }
        }
        stick_done = true;
    });

    bool had_lock = false;
    double next_log = now_s() + 30;
    long l_late = 0, l_over = 0;
    while (!g_quit) {
        double now = now_s();
        pl.alert("controller", link.message(now));
        std::unique_lock<std::mutex> dl_dev(dev_m);
        if (pl.ddj_ok && !dry && dev->unlock) hs.tick(now);
        if (!ready()) had_lock = false;
        else if (!had_lock && dev && !dry) { had_lock = true; leds.reset(); info.reset(); if (dev->unlock) say("Jog displays unlocked"); }
        if (static std::string via; dev && dev->jog_hid && dev->model == Model::FLX10 && via != ctl.wheels()) { via = ctl.wheels(); say("Jog wheels come over " + via); }
        dl_dev.unlock();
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
        dl_dev.lock();
        if (ready()) {
            FxLeds fl;
            fl.on = pl.fx.is_on(); fl.autobpm = pl.fx.manual() == 0;
            fl.color = color_fx_index(pl.mix.par.ch[0].cfx_type);
            leds.update(now, dl, fl);
            if (dev && dev->jog_info) for (int i = 0; i < DECKS; i++) info.update(now, i, JogOut::live(pl, i, pl.view(i)), dl[i].master_tempo);
            if (dev && dev->fx_display) fxs.update(now, pl.fx.name(), pl.fx.value(), pl.fx_bpm(now));
        }
        dl_dev.unlock();
        if (now >= next_log) {                  // Aussetzer sofort sichtbar machen, sonst alle 5 Minuten ein Lebenszeichen
            bool bad = g_asio.late != l_late || g_asio.over != l_over;
            static int quiet = 0;
            if (bad || quiet++ % 10 == 0) {
                char b[200];
                snprintf(b, sizeof b, "Audio: %ld blocks, %ld dropouts, %ld computed late, load %.1f %% (peak %.1f %%), displays: %ld reports, %ld errors", g_asio.blocks, g_asio.late, g_asio.over, g_asio.load * 100, g_asio.load_max * 100, reports.load(), jog_err.load());
                say(b);
            }
            l_late = g_asio.late; l_over = g_asio.over;
            next_log = now + 30;
        }
        Sleep(20);
    }
    say("Player stopped");
    pl.settings.tick(now_s() + 9);              // was gerade erst verstellt wurde, noch sichern
    for (int i = 0; i < 250 && !link_done; i++) Sleep(10);      // hängt der Treiber, nicht darauf warten
    if (link_done) linker.join(); else linker.detach();
    for (int i = 0; i < 100 && !stick_done; i++) Sleep(10);
    if (stick_done) sticks.join(); else sticks.detach();
    clock.join();
    jog.join();
    if (log) fclose(log);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 0);   // die Verbindungen der Monitore laufen noch; alles Wichtige ist zu
}
