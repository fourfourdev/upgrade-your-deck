#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <setupapi.h>
extern "C" {
#include <hidsdi.h>
}
#include <algorithm>
#include <cstdarg>
#include <cstring>
#include <deque>
#include <iostream>
#include <memory>
#include <set>
#include <sstream>
#include <mutex>
#include <thread>
#include "../../app/diagnose.h"
#include "../../app/mapping.h"
#include "asio_out.h"
#include "diag_win.h"

namespace {
std::string form(const char* f, ...)
{
    char b[600];
    va_list a;
    va_start(a, f);
    vsnprintf(b, sizeof b, f, a);
    va_end(a);
    return b;
}
std::string hex(const uint8_t* m, int n)
{
    std::string s;
    for (int i = 0; i < n; i++) s += form(i ? " %02X" : "%02X", m[i]);
    return s;
}
std::string upper(std::string s) { for (auto& c : s) c = (char)toupper((unsigned char)c); return s; }

// ---- Rohdaten: jede Nachricht mit Zeit, sofort auf der Platte ----
struct Raw {
    FILE* f = nullptr;
    double t0 = now_s();
    std::mutex m;
    void line(double t, const std::string& s, bool flush = true)
    {
        std::lock_guard<std::mutex> l(m);
        if (!f) return;
        fprintf(f, "%10.4f  %s\n", t - t0, s.c_str());
        if (flush) fflush(f);
    }
    void flush() { std::lock_guard<std::mutex> l(m); if (f) fflush(f); }
} raw;
Diagnose* D;

// ---- MIDI: der Callback legt nur ab, abgearbeitet wird in pump() ----
constexpr int NSX = 16;
struct Event { double t; DWORD m; MIDIHDR* h; };
struct Midi {
    HMIDIIN in = nullptr;
    MIDIHDR sx[NSX]{};
    char buf[NSX][1024];
    std::mutex m;
    std::vector<Event> q;
    std::string sysex;                                  // lange Nachrichten kommen in mehreren Stücken
    bool closing = false;
} M;
void CALLBACK midi_cb(HMIDIIN, UINT msg, DWORD_PTR, DWORD_PTR p1, DWORD_PTR)
{
    if (msg != MIM_DATA && msg != MIM_LONGDATA && msg != MIM_ERROR) return;
    std::lock_guard<std::mutex> l(M.m);
    if (M.closing) return;
    M.q.push_back({now_s(), msg == MIM_LONGDATA ? 0 : (DWORD)p1, msg == MIM_LONGDATA ? (MIDIHDR*)p1 : nullptr});
}
int midi_find(const std::string& part, std::string* name = nullptr)
{
    for (UINT i = 0; i < midiInGetNumDevs(); i++) {
        MIDIINCAPSA c;
        if (midiInGetDevCapsA(i, &c, sizeof c) || !strstr(upper(c.szPname).c_str(), upper(part).c_str())) continue;
        if (name) *name = c.szPname;
        return (int)i;
    }
    return -1;
}
bool midi_open(int i)
{
    M.closing = false;
    if (midiInOpen(&M.in, (UINT)i, (DWORD_PTR)midi_cb, 0, CALLBACK_FUNCTION)) { M.in = nullptr; return false; }
    for (int k = 0; k < NSX; k++) {
        M.sx[k] = {};
        M.sx[k].lpData = M.buf[k];
        M.sx[k].dwBufferLength = sizeof M.buf[k];
        midiInPrepareHeader(M.in, &M.sx[k], sizeof M.sx[k]);
        midiInAddBuffer(M.in, &M.sx[k], sizeof M.sx[k]);
    }
    return midiInStart(M.in) == MMSYSERR_NOERROR;
}
void midi_close()
{
    if (!M.in) return;
    { std::lock_guard<std::mutex> l(M.m); M.closing = true; M.q.clear(); }
    midiInStop(M.in);
    midiInReset(M.in);
    for (auto& h : M.sx) midiInUnprepareHeader(M.in, &h, sizeof h);
    midiInClose(M.in);
    M.in = nullptr;
}
NameMonitor* N = nullptr;                               // nur im freien Modus
void show_name(double t, const std::string& s)
{
    std::istringstream in(s);
    for (std::string l; std::getline(in, l);) { printf("%s\n", l.c_str()); raw.line(t, "NAME" + l); }
}
void pump()
{
    std::vector<Event> v;
    { std::lock_guard<std::mutex> l(M.m); v.swap(M.q); }
    for (auto& e : v) {
        if (!e.h) {
            const uint8_t st = (uint8_t)e.m, a = (uint8_t)(e.m >> 8), b = (uint8_t)(e.m >> 16);
            if (st == 0xFE || st == 0xF8) continue;     // Lebenszeichen und Takt kommen ständig
            raw.line(e.t, form("midi  %02X %02X %02X", st, a, b), false);
            D->midi(st, a, b, e.t);
            if (N) show_name(e.t, N->midi(st, a, b, e.t));
            continue;
        }
        if (!e.h->dwBytesRecorded) continue;
        M.sysex.append(e.h->lpData, e.h->dwBytesRecorded);
        if ((uint8_t)M.sysex.back() == 0xF7 || M.sysex.size() > 65536) {
            raw.line(e.t, "sysex " + hex((const uint8_t*)M.sysex.data(), (int)std::min<size_t>(M.sysex.size(), 4096)), false);
            D->sysex((const uint8_t*)M.sysex.data(), (int)std::min<size_t>(M.sysex.size(), 512));
            M.sysex.clear();
        }
        if (M.in) midiInAddBuffer(M.in, e.h, sizeof *e.h);
    }
}

// ---- HID: nur lesen ----
struct Hid {
    HANDLE h = INVALID_HANDLE_VALUE;
    int id = 0, len = 0;
    std::string what;
    std::atomic<long> reports{0};
    std::atomic<bool> stop{false};
    std::thread th;
};
std::vector<std::unique_ptr<Hid>> H;
void hid_read(Hid* d)
{
    OVERLAPPED o{};
    o.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    Bytes b((size_t)d->len);
    double last = 0;
    while (!d->stop) {
        DWORD n = 0;
        ResetEvent(o.hEvent);
        if (!ReadFile(d->h, b.data(), (DWORD)b.size(), nullptr, &o) && GetLastError() != ERROR_IO_PENDING) break;       // abgezogen
        while (WaitForSingleObject(o.hEvent, 200) == WAIT_TIMEOUT && !d->stop) {}
        if (d->stop) { CancelIo(d->h); GetOverlappedResult(d->h, &o, &n, TRUE); break; }
        if (!GetOverlappedResult(d->h, &o, &n, FALSE)) break;
        d->reports++;
        const double t = now_s();
        // Bis zu 1000 Berichte je Sekunde: geschrieben wird, was sich geändert hat, höchstens alle 5 ms
        const bool changed = D->hid(d->id, b.data(), (int)n);
        if (changed && t - last >= 0.005) { last = t; raw.line(t, form("hid%d  ", d->id) + hex(b.data(), (int)n), false); }
    }
    CloseHandle(o.hEvent);
}
void hid_open(FILE* info)
{
    GUID g;
    HidD_GetHidGuid(&g);
    HDEVINFO di = SetupDiGetClassDevsA(&g, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    SP_DEVICE_INTERFACE_DATA ifd{};
    ifd.cbSize = sizeof ifd;
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(di, nullptr, &g, i, &ifd); i++) {
        alignas(8) char buf[1024];
        auto* d = (SP_DEVICE_INTERFACE_DETAIL_DATA_A*)buf;
        d->cbSize = sizeof *d;
        if (!SetupDiGetDeviceInterfaceDetailA(di, &ifd, d, sizeof buf, nullptr, nullptr)) continue;
        const std::string path = upper(d->DevicePath);
        if (path.find("VID_2B73") == std::string::npos && path.find("VID_08E4") == std::string::npos) continue;         // Pioneer DJ/AlphaTheta, früher Pioneer
        auto x = std::make_unique<Hid>();
        x->id = (int)H.size() + 1;
        x->h = CreateFileA(d->DevicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        const size_t v = path.find("VID_");
        x->what = path.substr(v, path.find('#', v) - v);
        if (x->h == INVALID_HANDLE_VALUE) { fprintf(info, "hid        = %s cannot be opened, error %lu\n", x->what.c_str(), GetLastError()); continue; }
        PHIDP_PREPARSED_DATA pp;
        HIDP_CAPS c{};
        if (HidD_GetPreparsedData(x->h, &pp)) { HidP_GetCaps(pp, &c); HidD_FreePreparsedData(pp); }
        x->len = c.InputReportByteLength;
        fprintf(info, "hid%d       = %s, usage %04X:%04X, reports in %d, out %d, feature %d bytes\n", x->id, x->what.c_str(), c.UsagePage, c.Usage, c.InputReportByteLength, c.OutputReportByteLength, c.FeatureReportByteLength);
        if (x->len <= 0) { CloseHandle(x->h); continue; }
        x->th = std::thread(hid_read, x.get());
        H.push_back(std::move(x));
    }
    SetupDiDestroyDeviceInfoList(di);
}
void hid_close()
{
    for (auto& x : H) x->stop = true;
    for (auto& x : H) { if (x->th.joinable()) x->th.join(); CloseHandle(x->h); }
    H.clear();
}
// USB-Nummern ohne den hinteren Teil, der die Seriennummer enthalten kann
std::string usb_list(FILE* info)
{
    std::set<std::string> seen;
    std::string first;
    HDEVINFO di = SetupDiGetClassDevsA(nullptr, "USB", nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    SP_DEVINFO_DATA dd{};
    dd.cbSize = sizeof dd;
    for (DWORD i = 0; SetupDiEnumDeviceInfo(di, i, &dd); i++) {
        char id[400] = "", name[600] = "";
        wchar_t wide[200] = L"";
        if (!SetupDiGetDeviceInstanceIdA(di, &dd, id, sizeof id, nullptr)) continue;
        std::string s = upper(id);
        if (s.find("VID_2B73") == std::string::npos && s.find("VID_08E4") == std::string::npos) continue;
        s = s.substr(0, s.rfind('\\'));
        SetupDiGetDeviceRegistryPropertyW(di, &dd, SPDRP_DEVICEDESC, nullptr, (PBYTE)wide, sizeof wide - sizeof *wide, nullptr);
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, name, sizeof name, nullptr, nullptr);
        if (seen.insert(s).second) fprintf(info, "usb        = %s  (%s)\n", s.c_str(), name);
        const size_t v = s.find("VID_"), p = s.find("PID_");
        if (first.empty() && p != std::string::npos) first = s.substr(v + 4, 4) + ":" + s.substr(p + 4, 4);
    }
    SetupDiDestroyDeviceInfoList(di);
    return first;
}
// Standard-Anfrage „Wer bist du?“. Geht nur auf ausdrücklichen Wunsch raus, sonst sendet die Aufnahme nichts.
void ask_identity(const std::string& name)
{
    for (UINT i = 0; i < midiOutGetNumDevs(); i++) {
        MIDIOUTCAPSA c;
        if (midiOutGetDevCapsA(i, &c, sizeof c) || name != c.szPname) continue;
        HMIDIOUT o;
        if (midiOutOpen(&o, i, 0, 0, CALLBACK_NULL)) break;
        uint8_t b[] = {0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7};
        MIDIHDR h{};
        h.lpData = (char*)b;
        h.dwBufferLength = sizeof b;
        midiOutPrepareHeader(o, &h, sizeof h);
        midiOutLongMsg(o, &h, sizeof h);
        for (int k = 0; k < 200 && !(h.dwFlags & MHDR_DONE); k++) Sleep(1);
        midiOutUnprepareHeader(o, &h, sizeof h);
        midiOutClose(o);
        raw.line(now_s(), "SENT  " + hex(b, sizeof b));
        printf("     Sent the standard question \"who are you?\". An answer shows up as a system message.\n");
        return;
    }
    printf("     The MIDI output of the controller could not be opened, nothing was sent.\n");
}
bool save(const std::string& path, const std::string& s)
{
    FILE* f = _wfopen(upath(path).c_str(), L"wb");
    if (!f) return false;
    const bool ok = fwrite(s.data(), 1, s.size(), f) == s.size();
    return fclose(f) == 0 && ok;
}
}

int diagnose_run(const std::string& part, const std::string& root, const std::string& data, std::atomic<bool>& quit, bool free)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    const Bytes sb = slurp(upath(root + "/diagnose/steps.txt"));
    std::vector<std::string> err;
    auto steps = Diagnose::parse(std::string(sb.begin(), sb.end()), err);
    for (auto& e : err) printf("  diagnose\\steps.txt, %s\n", e.c_str());
    if (steps.empty()) { printf("  diagnose\\steps.txt is missing or empty.\n"); return 1; }

    if (free) steps = Diagnose::parse("[Free recording]\nfree | Everything, in any order\n", err);

    DiagInfo info;
    const std::string want = part.empty() ? "DDJ" : part;
    int dev = midi_find(want, &info.midi);
    if (dev < 0) {
        printf("  No controller with \"%s\" in its MIDI name found. Connected MIDI inputs:\n", want.c_str());
        for (UINT i = 0; i < midiInGetNumDevs(); i++) { MIDIINCAPSA c; if (!midiInGetDevCapsA(i, &c, sizeof c)) printf("    %s\n", c.szPname); }
        printf("  Connect it, switch it on, or name it: player.exe --diagnose PART-OF-THE-NAME\n");
        return 1;
    }
    info.name = info.midi;
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::string safe = info.midi;
    for (auto& c : safe) if (!isalnum((unsigned char)c) && c != '-') c = '_';
    const std::string dir = data + form("/diagnose/%04d-%02d-%02d_%02d%02d%02d_", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond) + safe;
    std::error_code ec;
    fs::create_directories(upath(dir), ec);
    raw.f = _wfopen(upath(dir + "/raw.txt").c_str(), L"w");
    FILE* inf = _wfopen(upath(dir + "/device.txt").c_str(), L"w");
    if (!raw.f || !inf) { printf("  Cannot write to %s\n", dir.c_str()); return 1; }

    fprintf(inf, "recorded   = %04d-%02d-%02d %02d:%02d\nmidi       = %s\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, info.midi.c_str());
    for (UINT i = 0; i < midiInGetNumDevs(); i++) { MIDIINCAPSA c; if (!midiInGetDevCapsA(i, &c, sizeof c)) fprintf(inf, "midi in    = %s\n", c.szPname); }
    for (UINT i = 0; i < midiOutGetNumDevs(); i++) { MIDIOUTCAPSA c; if (!midiOutGetDevCapsA(i, &c, sizeof c)) fprintf(inf, "midi out   = %s\n", c.szPname); }
    info.usb = usb_list(inf);
    char names[2048] = "";
    asio_names(names, sizeof names);
    std::istringstream an(names);
    for (std::string a; std::getline(an, a);) {         // andere Audiogeräte des Rechners gehen niemanden etwas an
        bool dj = false;
        for (const char* x : {"DDJ", "DJM", "XDJ", "CDJ", "PIONEER", "ALPHATHETA"}) dj |= upper(a).find(x) != std::string::npos;
        if (dj) fprintf(inf, "audio      = %s\n", a.c_str());
        if (info.audio.empty() && (upper(a).find(upper(info.midi)) != std::string::npos || (part.size() > 2 && upper(a).find(upper(part)) != std::string::npos))) info.audio = a;
    }
    fflush(inf);

    Diagnose d(std::move(steps));
    D = &d;
    std::unique_ptr<NameMonitor> names_of;
    if (free) {
        for (auto& f : Mapping::files(upath(root + "/controllers"))) {
            std::vector<std::string> bad;
            Mapping m = Mapping::load(f, bad);
            if (bad.empty() && info.midi.find(m.midi) != std::string::npos) names_of = std::make_unique<NameMonitor>(std::move(m));
        }
        if (!names_of) { printf("  There is no controller file for %s yet. Start without --free.\n", info.midi.c_str()); fclose(raw.f); fclose(inf); return 1; }
        N = names_of.get();
    }
    if (!midi_open(dev)) { printf("  %s is in use. Close rekordbox, Serato, the player and every other DJ program, then start again.\n", info.midi.c_str()); fclose(raw.f); fclose(inf); return 1; }
    hid_open(inf);
    fflush(inf);

    auto store = [&] {
        raw.flush();
        const bool ok = save(dir + "/result.txt", "# " + info.midi + "\n" + d.report());
        return save(dir + "/controller-draft.txt", d.draft(info)) && ok;
    };
    printf("\n  Recording %s\n  Folder: %s\n\n", info.midi.c_str(), fs::absolute(upath(dir), ec).lexically_normal().u8string().c_str());
    if (free) {
        printf("  Press and move whatever you like, in any order, one after the other. The name shows up here.\n");
        printf("  Name is right: go on. Name is wrong: type what you really pressed, then Enter.\n");
        printf("  Enter alone = what is still missing      q and Enter = finish\n\n");
    } else {
    printf("  Do what the line says. After a button or a knob it goes on by itself.\n");
    printf("  Your controller does not have it? Press Enter. Never use another button instead.\n");
    printf("  Enter = next (also if nothing happens)   b = back, repeat the last step   g 40 = go to step 40\n");
    printf("  any other text = note for this step      i = ask the controller for its identity   q = finish\n");
    printf("  Everything is saved after every step.\n");
    }
    if (H.empty()) printf("\n  No HID part found, only MIDI is recorded.\n");

    // Eigener Faden, weil das Lesen der Tastatur wartet; er endet mit dem Programm
    static std::mutex km;
    static std::deque<std::string> keys;
    std::thread([] { std::string s; while (std::getline(std::cin, s)) { std::lock_guard<std::mutex> l(km); keys.push_back(s); } std::lock_guard<std::mutex> l(km); keys.push_back("q"); }).detach();

    std::string section;
    auto show = [&] {
        if (d.finished() || free) return;
        const DiagStep& s = d.step();
        if (s.part != section) { section = s.part; printf("\n  --- %s ---\n", section.c_str()); }
        raw.line(now_s(), form("STEP  %d  ", d.at() + 1) + s.text);
        printf("\n  %3d/%d  %s\n", d.at() + 1, d.count(), s.text.c_str());
    };
    auto answer = [&](int i) { const std::string h = d.heard(i); printf("           -> %s\n", h.empty() ? "nothing arrived" : h.c_str()); };
    auto move = [&](int to) { answer(d.at()); d.go(to, now_s()); if (!store()) printf("  WARNING: the files could not be written. Is the disk full?\n"); show(); };
    d.go(0, now_s());
    show();

    bool there = true;
    double next_look = now_s() + 1, next_flush = now_s() + 0.5;
    while (!quit && !d.finished()) {
        pump();
        std::string k;
        bool typed = false;
        { std::lock_guard<std::mutex> l(km); if (!keys.empty()) { k = keys.front(); keys.pop_front(); typed = true; } }
        if (typed) {
            while (!k.empty() && isspace((unsigned char)k.back())) k.pop_back();
            if (free && k.empty()) { const std::string o = N->open(); printf("  Still missing: %s\n", o.empty() ? "nothing, you are done. Type q and Enter." : o.c_str()); }
            else if (free && k != "q" && k != "Q") { d.note(k); raw.line(now_s(), "NOTE  " + k); printf("       noted\n"); store(); }
            else if (k.empty()) move(d.at() + 1);
            else if (k == "q" || k == "Q") break;
            else if (k == "b" || k == "B") move(std::max(0, d.at() - 1));
            else if (k == "i" || k == "I") ask_identity(info.midi);
            else if ((k[0] == 'g' || k[0] == 'G') && k.size() > 2 && k[1] == ' ' && atoi(k.c_str() + 2) > 0) move(std::min(atoi(k.c_str() + 2), d.count()) - 1);
            else { d.note(k); raw.line(now_s(), "NOTE  " + k); printf("     noted\n"); }
        } else if (there && d.done(now_s())) move(d.at() + 1);
        const double now = now_s();
        if (N) show_name(now, N->flush(now));
        if (now >= next_flush) { next_flush = now + 0.5; raw.flush(); }
        if (now >= next_look) {                         // Kabel gezogen oder Gerät aus: warten und neu verbinden
            next_look = now + 1;
            const int i = midi_find(info.midi);
            if (there && i < 0) {
                there = false;
                midi_close();
                hid_close();
                raw.line(now, "LOST  the controller is gone");
                printf("\n  The controller is gone. Check cable and power, the recording waits.\n");
            } else if (!there && i >= 0 && midi_open(i)) {
                there = true;
                hid_open(inf);
                raw.line(now, "BACK  the controller is back");
                printf("  It is back. This step starts again.\n");
                d.go(d.at(), now);
                show();
            }
        }
        Sleep(5);
    }
    pump();
    N = nullptr;
    const bool ok = store();
    const double secs = now_s() - raw.t0;
    for (auto& x : H) fprintf(inf, "hid%d       = %ld reports in %.0f s\n", x->id, x->reports.load(), secs);
    fflush(inf);
    hid_close();
    midi_close();
    // Erst jetzt den Treiber laden: hängt er, ist alles andere schon gesichert
    if (!info.audio.empty()) {
        char b[2048] = "";
        asio_info(info.audio.c_str(), b, sizeof b);
        fprintf(inf, "%s", b);
    } else fprintf(inf, "# no ASIO driver with a matching name is installed\n");
    fclose(inf);
    raw.flush();
    printf("\n  %s\n  %s\n", ok ? "Saved. Copy this whole folder before you leave:" : "NOT everything could be saved. Folder:", fs::absolute(upath(dir), ec).lexically_normal().u8string().c_str());
    if (const int n = d.silent()) printf("  %d steps got no answer, see result.txt.\n", n);
    return ok ? 0 : 1;
}
