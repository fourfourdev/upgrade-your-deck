#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <setupapi.h>
extern "C" {
#include <hidsdi.h>
}
#include <avrt.h>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include "ddj_win.h"

namespace {
DdjHooks H;
HMIDIIN hin;
HMIDIOUT hout;
HANDLE hid_r = INVALID_HANDLE_VALUE, hid_w = INVALID_HANDLE_VALUE;
std::atomic<bool> quit{false};
std::mutex out_m;
constexpr int NSX = 8;
MIDIHDR sx[NSX];
char sxb[NSX][512];

// Der MIDI-Callback darf nichts senden: er legt nur ab, ein eigener Faden arbeitet ab
std::mutex qm;
std::condition_variable qc;
std::vector<std::pair<DWORD, MIDIHDR*>> qu;
std::thread worker, reader;

void CALLBACK in_cb(HMIDIIN, UINT msg, DWORD_PTR, DWORD_PTR p1, DWORD_PTR)
{
    if (msg != MIM_DATA && msg != MIM_LONGDATA) return;
    { std::lock_guard<std::mutex> l(qm); qu.push_back(msg == MIM_DATA ? std::make_pair((DWORD)p1, (MIDIHDR*)nullptr) : std::make_pair(0ul, (MIDIHDR*)p1)); }
    qc.notify_one();
}
void work()
{
    std::vector<std::pair<DWORD, MIDIHDR*>> v;
    while (!quit) {
        { std::unique_lock<std::mutex> l(qm); qc.wait_for(l, std::chrono::milliseconds(200), [] { return !qu.empty(); }); v.swap(qu); }
        for (auto& [m, h] : v) {
            if (!h) { H.midi((uint8_t)m, (uint8_t)(m >> 8), (uint8_t)(m >> 16)); continue; }
            if (h->dwBytesRecorded) { H.sysex((const uint8_t*)h->lpData, (int)h->dwBytesRecorded); if (!quit) midiInAddBuffer(hin, h, sizeof *h); }
        }
        v.clear();
    }
}
HANDLE hid_open(const DdjPort& p)
{
    char id[24];
    snprintf(id, sizeof id, "vid_%04x&pid_%04x", p.vid, p.pid);
    GUID g;
    HidD_GetHidGuid(&g);
    HDEVINFO di = SetupDiGetClassDevsA(&g, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    SP_DEVICE_INTERFACE_DATA ifd{};
    ifd.cbSize = sizeof ifd;
    HANDLE h = INVALID_HANDLE_VALUE;
    for (DWORD i = 0; h == INVALID_HANDLE_VALUE && SetupDiEnumDeviceInterfaces(di, nullptr, &g, i, &ifd); i++) {
        alignas(8) char buf[1024];
        auto* d = (SP_DEVICE_INTERFACE_DETAIL_DATA_A*)buf;
        d->cbSize = sizeof *d;
        if (!SetupDiGetDeviceInterfaceDetailA(di, &ifd, d, sizeof buf, nullptr, nullptr)) continue;
        if (strstr(d->DevicePath, id))
            h = CreateFileA(d->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    }
    SetupDiDestroyDeviceInfoList(di);
    return h;
}
void read_hid()
{
    boost_thread("Pro Audio");
    OVERLAPPED o{};
    o.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    uint8_t b[65];
    while (!quit) {
        DWORD n = 0;
        ResetEvent(o.hEvent);
        if (!ReadFile(hid_r, b, sizeof b, nullptr, &o) && GetLastError() != ERROR_IO_PENDING) { Sleep(200); continue; }
        while (WaitForSingleObject(o.hEvent, 200) == WAIT_TIMEOUT && !quit) {}
        if (quit) { CancelIo(hid_r); break; }
        double t = now_s();
        if (GetOverlappedResult(hid_r, &o, &n, FALSE) && n == 65) H.hid(b + 1, 64, t);
    }
    CloseHandle(o.hEvent);
}
}

void boost_thread(const char* task)
{
    DWORD i = 0;
    HANDLE h = AvSetMmThreadCharacteristicsA(task, &i);
    if (h) AvSetMmThreadPriority(h, AVRT_PRIORITY_HIGH);
}

static int find_in(const std::string& part)
{
    for (UINT i = 0; i < midiInGetNumDevs(); i++) { MIDIINCAPSA c; if (!midiInGetDevCapsA(i, &c, sizeof c) && strstr(c.szPname, part.c_str())) return (int)i; }
    return -1;
}
bool ddj_present(const std::string& midi) { return find_in(midi) >= 0; }
bool ddj_open(const DdjPort& p, DdjHooks h, std::string& err)
{
    H = std::move(h);
    quit = false;
    int in = find_in(p.midi), out = -1;
    for (UINT i = 0; i < midiOutGetNumDevs(); i++) { MIDIOUTCAPSA c; if (!midiOutGetDevCapsA(i, &c, sizeof c) && strstr(c.szPname, p.midi.c_str())) { out = (int)i; break; } }
    if (in < 0 || out < 0) { err = p.name + " not found"; return false; }
    if (midiOutOpen(&hout, (UINT)out, 0, 0, CALLBACK_NULL) || midiInOpen(&hin, (UINT)in, (DWORD_PTR)in_cb, 0, CALLBACK_FUNCTION)) { err = p.name + " is in use (is rekordbox still open?)"; ddj_close(); return false; }
    if (p.vid && ((hid_r = hid_open(p)) == INVALID_HANDLE_VALUE || (hid_w = hid_open(p)) == INVALID_HANDLE_VALUE)) { err = "Jog displays not reachable"; ddj_close(); return false; }
    for (int i = 0; i < NSX; i++) {
        sx[i].lpData = sxb[i];
        sx[i].dwBufferLength = sizeof sxb[i];
        midiInPrepareHeader(hin, &sx[i], sizeof sx[i]);
        midiInAddBuffer(hin, &sx[i], sizeof sx[i]);
    }
    worker = std::thread(work);
    if (p.vid) reader = std::thread(read_hid);
    midiInStart(hin);
    return true;
}

void ddj_midi(uint8_t s, uint8_t a, uint8_t b) { std::lock_guard<std::mutex> l(out_m); if (hout) midiOutShortMsg(hout, s | a << 8 | b << 16); }
void ddj_sysex(const uint8_t* m, int n)
{
    std::lock_guard<std::mutex> l(out_m);
    if (!hout) return;
    std::vector<char> b(m, m + n);
    MIDIHDR h{};
    h.lpData = b.data();
    h.dwBufferLength = (DWORD)n;
    midiOutPrepareHeader(hout, &h, sizeof h);
    midiOutLongMsg(hout, &h, sizeof h);
    for (int i = 0; i < 200 && !(h.dwFlags & MHDR_DONE); i++) Sleep(1);
    midiOutUnprepareHeader(hout, &h, sizeof h);
}
bool ddj_report(const Bytes& r)
{
    static OVERLAPPED o{};
    if (hid_w == INVALID_HANDLE_VALUE) return false;
    if (!o.hEvent) o.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    uint8_t b[129] = {0};                       // davor die Berichtsnummer 0
    if (r.size() >= sizeof b) return false;
    memcpy(b + 1, r.data(), r.size());
    ResetEvent(o.hEvent);
    DWORD n = 0;
    if (!WriteFile(hid_w, b, (DWORD)r.size() + 1, nullptr, &o) && GetLastError() != ERROR_IO_PENDING) return false;
    if (WaitForSingleObject(o.hEvent, 200) != WAIT_OBJECT_0) { CancelIo(hid_w); GetOverlappedResult(hid_w, &o, &n, TRUE); return false; }
    return GetOverlappedResult(hid_w, &o, &n, FALSE) != 0;
}
void ddj_close()
{
    quit = true;
    qc.notify_all();
    if (worker.joinable()) worker.join();
    if (reader.joinable()) reader.join();
    if (hin) { midiInStop(hin); midiInReset(hin); for (auto& h : sx) midiInUnprepareHeader(hin, &h, sizeof h); midiInClose(hin); hin = nullptr; }
    { std::lock_guard<std::mutex> l(out_m); if (hout) { midiOutClose(hout); hout = nullptr; } }
    for (HANDLE* h : {&hid_r, &hid_w}) if (*h != INVALID_HANDLE_VALUE) { CloseHandle(*h); *h = INVALID_HANDLE_VALUE; }
}

// ---- Mithören ----
namespace {
std::vector<HMIDIIN> ears;
MIDIHDR ear_h[8];
char ear_b[8][512];
std::function<void(uint8_t, uint8_t, uint8_t)> on_midi;
std::function<void(int)> on_sysex;
void CALLBACK ear_cb(HMIDIIN, UINT msg, DWORD_PTR, DWORD_PTR p1, DWORD_PTR)
{
    if (msg == MIM_DATA) on_midi((uint8_t)p1, (uint8_t)(p1 >> 8), (uint8_t)(p1 >> 16));
    if (msg == MIM_LONGDATA && ((MIDIHDR*)p1)->dwBytesRecorded) on_sysex((int)((MIDIHDR*)p1)->dwBytesRecorded);
}
}
int midi_listen(const std::string& part, std::function<void(uint8_t, uint8_t, uint8_t)> midi, std::function<void(int)> sysex)
{
    on_midi = std::move(midi); on_sysex = std::move(sysex);
    for (UINT i = 0; i < midiInGetNumDevs() && ears.size() < 8; i++) {
        MIDIINCAPSA c;
        if (midiInGetDevCapsA(i, &c, sizeof c) || !strstr(c.szPname, part.c_str())) continue;
        HMIDIIN h;
        if (midiInOpen(&h, i, (DWORD_PTR)ear_cb, 0, CALLBACK_FUNCTION)) { printf("# %s is in use by another program\n", c.szPname); continue; }
        MIDIHDR& b = ear_h[ears.size()];                // wird nur einmal gefüllt: dass es SysEx gibt, reicht als Auskunft
        b.lpData = ear_b[ears.size()]; b.dwBufferLength = sizeof ear_b[0];
        midiInPrepareHeader(h, &b, sizeof b);
        midiInAddBuffer(h, &b, sizeof b);
        midiInStart(h);
        ears.push_back(h);
        printf("# midi = %s\n", c.szPname);
    }
    return (int)ears.size();
}
void midi_listen_end()
{
    for (size_t i = 0; i < ears.size(); i++) { midiInStop(ears[i]); midiInReset(ears[i]); midiInUnprepareHeader(ears[i], &ear_h[i], sizeof ear_h[i]); midiInClose(ears[i]); }
    ears.clear();
}
