// Controller unter macOS: MIDI über CoreMIDI, bei DDJ-1000 und DDJ-FLX10 dazu Jog-Displays und Teller über IOKit (HID).
// Dieselbe Schnittstelle wie unter Windows. Noch mit keinem Controller ausprobiert.
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/CoreMIDI.h>
#include <IOKit/hid/IOHIDManager.h>
#include <pthread.h>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include "../win/ddj_win.h"
#include "ctl_mac.h"
#include "midi_parse.h"

namespace {
std::string text(CFStringRef s)
{
    char b[256] = "";
    if (!s || !CFStringGetCString(s, b, sizeof b, kCFStringEncodingUTF8)) return "";
    return b;
}
std::string name_of(MIDIEndpointRef e)
{
    CFStringRef s = nullptr;
    if (MIDIObjectGetStringProperty(e, kMIDIPropertyDisplayName, &s) != noErr || !s) return "";
    std::string r = text(s);
    CFRelease(s);
    return r;
}
MIDIClientRef client()                                  // ein Client für alles; entsteht im Hauptfaden
{
    static MIDIClientRef c = 0;
    if (!c) MIDIClientCreate(CFSTR("Upgrade Your Deck"), nullptr, nullptr, &c);
    return c;
}
MIDIEndpointRef find_source(const std::string& part)
{
    client();
    for (ItemCount i = 0; i < MIDIGetNumberOfSources(); i++) { MIDIEndpointRef e = MIDIGetSource(i); if (e && name_of(e).find(part) != std::string::npos) return e; }
    return 0;
}
MIDIEndpointRef find_dest(const std::string& part)
{
    for (ItemCount i = 0; i < MIDIGetNumberOfDestinations(); i++) { MIDIEndpointRef e = MIDIGetDestination(i); if (e && name_of(e).find(part) != std::string::npos) return e; }
    return 0;
}
template <class F> void each_packet(const MIDIPacketList* l, F f)
{
    const MIDIPacket* p = &l->packet[0];
    for (UInt32 i = 0; i < l->numPackets; i++, p = MIDIPacketNext(p)) f(p->data, (size_t)p->length);
}

DdjHooks H;
MIDIPortRef in_port, out_port;
MIDIEndpointRef src, dst;
std::atomic<bool> quit{false};
std::mutex out_m, hid_m;
MidiParser parser;

// Der MIDI-Callback darf nichts senden: er legt nur ab, ein eigener Faden arbeitet ab
struct Item { uint8_t m[3]; Bytes sx; };
std::mutex qm;
std::condition_variable qc;
std::vector<Item> qu;
std::thread worker, reader;

void in_cb(const MIDIPacketList* l, void*, void*)
{
    {
        std::lock_guard<std::mutex> g(qm);
        each_packet(l, [](const uint8_t* p, size_t n) {
            parser.feed(p, n, [](uint8_t a, uint8_t b, uint8_t c) { qu.push_back({{a, b, c}, {}}); }, [](const uint8_t* m, int k) { qu.push_back({{0, 0, 0}, Bytes(m, m + k)}); });
        });
    }
    qc.notify_one();
}
void work()
{
    boost_thread("Pro Audio");
    std::vector<Item> v;
    while (!quit) {
        { std::unique_lock<std::mutex> l(qm); qc.wait_for(l, std::chrono::milliseconds(200), [] { return !qu.empty() || quit; }); v.swap(qu); }
        for (auto& i : v) { if (i.sx.empty()) H.midi(i.m[0], i.m[1], i.m[2]); else H.sysex(i.sx.data(), (int)i.sx.size()); }
        v.clear();
    }
}

// ---- HID ----
IOHIDDeviceRef dev;
uint8_t hid_buf[256];
int number(IOHIDDeviceRef d, CFStringRef key)
{
    int v = 0;
    CFTypeRef r = IOHIDDeviceGetProperty(d, key);
    if (r && CFGetTypeID(r) == CFNumberGetTypeID()) CFNumberGetValue((CFNumberRef)r, kCFNumberIntType, &v);
    return v;
}
// Alle HID-Geräte, die zu vid/pid passen (0 = alle). Der Manager selbst wird nicht geöffnet, das Auflisten braucht keine Freigabe.
std::vector<IOHIDDeviceRef> hid_find(int vid, int pid)
{
    std::vector<IOHIDDeviceRef> v;
    IOHIDManagerRef m = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDOptionsTypeNone);
    if (!m) return v;
    IOHIDManagerSetDeviceMatching(m, nullptr);
    if (CFSetRef s = IOHIDManagerCopyDevices(m)) {
        std::vector<const void*> all((size_t)CFSetGetCount(s));
        if (!all.empty()) CFSetGetValues(s, all.data());
        for (auto x : all) {
            IOHIDDeviceRef d = (IOHIDDeviceRef)x;
            if (vid && (number(d, CFSTR(kIOHIDVendorIDKey)) != vid || number(d, CFSTR(kIOHIDProductIDKey)) != pid)) continue;
            CFRetain(d);
            v.push_back(d);
        }
        CFRelease(s);
    }
    CFRelease(m);
    return v;
}
void hid_cb(void*, IOReturn r, void*, IOHIDReportType, uint32_t, uint8_t* p, CFIndex n)
{
    const double t = now_s();
    if (r != kIOReturnSuccess) return;
    if (n == 65) { p++; n = 64; }                       // mit vorangestellter Berichtsnummer
    if (n == 64) H.hid(p, 64, t);
}
void read_hid()
{
    boost_thread("Pro Audio");
    IOHIDDeviceRegisterInputReportCallback(dev, hid_buf, sizeof hid_buf, hid_cb, nullptr);
    IOHIDDeviceScheduleWithRunLoop(dev, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);
    while (!quit) if (CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.2, false) == kCFRunLoopRunFinished) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    IOHIDDeviceUnscheduleFromRunLoop(dev, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);
    IOHIDDeviceRegisterInputReportCallback(dev, hid_buf, sizeof hid_buf, nullptr, nullptr);
}
}

void boost_thread(const char*) { pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0); }

void ctl_pump(double s)
{
    client();
    const double end = now_s() + s;
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, s, false);
    const double left = end - now_s();                  // ohne Quellen kehrt der Aufruf sofort zurück
    if (left > 0) std::this_thread::sleep_for(std::chrono::duration<double>(left));
}

bool ddj_present(const std::string& midi) { return find_source(midi) != 0; }

bool ddj_open(const DdjPort& p, DdjHooks h, std::string& err)
{
    H = std::move(h);
    quit = false;
    parser = MidiParser();
    src = find_source(p.midi);
    dst = find_dest(p.midi);
    if (!src || !dst) { err = p.name + " not found"; return false; }
    if (MIDIInputPortCreate(client(), CFSTR("in"), in_cb, nullptr, &in_port) != noErr || MIDIOutputPortCreate(client(), CFSTR("out"), &out_port) != noErr) { err = p.name + ": macOS did not open the MIDI port"; ddj_close(); return false; }
    if (p.vid) {
        auto all = hid_find(p.vid, p.pid);
        for (auto d : all) {
            // manche Geräte melden sich mit mehreren HID-Teilen; gebraucht wird der mit 64 Byte in beide Richtungen
            const bool fits = number(d, CFSTR(kIOHIDMaxInputReportSizeKey)) >= 64 && number(d, CFSTR(kIOHIDMaxOutputReportSizeKey)) >= 64;
            if (!dev && (fits || all.size() == 1) && IOHIDDeviceOpen(d, kIOHIDOptionsTypeNone) == kIOReturnSuccess) dev = d;
            else CFRelease(d);
        }
        if (!dev) { err = "Jog displays not reachable"; ddj_close(); return false; }
        reader = std::thread(read_hid);
    }
    worker = std::thread(work);
    if (MIDIPortConnectSource(in_port, src, nullptr) != noErr) { err = p.name + ": macOS did not connect the MIDI input"; ddj_close(); return false; }
    return true;
}

static void send(const uint8_t* m, int n)
{
    std::lock_guard<std::mutex> l(out_m);
    if (!out_port || !dst || n <= 0) return;
    std::vector<uint32_t> store((sizeof(MIDIPacketList) + (size_t)n + 64) / 4 + 1);
    auto* list = (MIDIPacketList*)store.data();
    MIDIPacket* p = MIDIPacketListInit(list);
    if (MIDIPacketListAdd(list, store.size() * 4, p, 0, (ByteCount)n, m)) MIDISend(out_port, dst, list);
}
void ddj_midi(uint8_t s, uint8_t a, uint8_t b) { const uint8_t m[3] = {s, a, b}; send(m, 3); }
void ddj_sysex(const uint8_t* m, int n) { send(m, n); }

bool ddj_report(const Bytes& r)
{
    std::lock_guard<std::mutex> l(hid_m);
    return dev && IOHIDDeviceSetReport(dev, kIOHIDReportTypeOutput, 0, r.data(), (CFIndex)r.size()) == kIOReturnSuccess;
}

void ddj_close()
{
    if (in_port && src) MIDIPortDisconnectSource(in_port, src);
    quit = true;
    qc.notify_all();
    if (worker.joinable()) worker.join();
    if (reader.joinable()) reader.join();
    { std::lock_guard<std::mutex> l(hid_m); if (dev) { IOHIDDeviceClose(dev, kIOHIDOptionsTypeNone); CFRelease(dev); dev = nullptr; } }
    {
        std::lock_guard<std::mutex> l(out_m);
        if (in_port) MIDIPortDispose(in_port);
        if (out_port) MIDIPortDispose(out_port);
        in_port = out_port = 0;
        src = dst = 0;
    }
    std::lock_guard<std::mutex> l(qm);
    qu.clear();
}

void usb_list()
{
    std::map<std::string, int> seen;
    for (auto d : hid_find(0, 0)) {
        const int page = number(d, CFSTR(kIOHIDPrimaryUsagePageKey)), vid = number(d, CFSTR(kIOHIDVendorIDKey)), pid = number(d, CFSTR(kIOHIDProductIDKey));
        CFTypeRef nm = IOHIDDeviceGetProperty(d, CFSTR(kIOHIDProductKey));
        std::string name = nm && CFGetTypeID(nm) == CFStringGetTypeID() ? text((CFStringRef)nm) : "";
        // Tastaturen, Trackpads und die eingebauten Teile des Mac gehören nicht in das Protokoll
        if (vid != 0x05AC && vid && page >= 0xFF00) {
            char b[400];
            snprintf(b, sizeof b, "# usb = %04X:%04X            %s (HID, %d bytes in, %d bytes out)", vid, pid, name.c_str(), number(d, CFSTR(kIOHIDMaxInputReportSizeKey)), number(d, CFSTR(kIOHIDMaxOutputReportSizeKey)));
            if (!seen[b]++) printf("%s\n", b);
        }
        CFRelease(d);
    }
}

// ---- Mithören ----
namespace {
MIDIPortRef ear_port;
std::vector<std::pair<MIDIEndpointRef, MidiParser*>> ears;     // je Eingang ein eigener Zerleger
std::function<void(uint8_t, uint8_t, uint8_t)> on_midi;
std::function<void(int)> on_sysex;
void ear_cb(const MIDIPacketList* l, void*, void* con)
{
    auto* z = (MidiParser*)con;
    each_packet(l, [z](const uint8_t* p, size_t n) { z->feed(p, n, [](uint8_t a, uint8_t b, uint8_t c) { on_midi(a, b, c); }, [](const uint8_t*, int k) { on_sysex(k); }); });
}
}
int midi_listen(const std::string& part, std::function<void(uint8_t, uint8_t, uint8_t)> midi, std::function<void(int)> sysex)
{
    on_midi = std::move(midi); on_sysex = std::move(sysex);
    // nur ein Eingang, kein Ausgang: es kann nichts gesendet werden
    if (!ear_port && MIDIInputPortCreate(client(), CFSTR("monitor"), ear_cb, nullptr, &ear_port) != noErr) { printf("# macOS did not open MIDI\n"); return 0; }
    for (ItemCount i = 0; i < MIDIGetNumberOfSources() && ears.size() < 8; i++) {
        MIDIEndpointRef e = MIDIGetSource(i);
        const std::string n = e ? name_of(e) : "";
        if (!e || n.find(part) == std::string::npos) continue;
        auto* z = new MidiParser();
        if (MIDIPortConnectSource(ear_port, e, z) != noErr) { delete z; printf("# %s cannot be opened\n", n.c_str()); continue; }
        ears.push_back({e, z});
        printf("# midi = %s\n", n.c_str());
    }
    return (int)ears.size();
}
void midi_listen_end()
{
    for (auto& e : ears) MIDIPortDisconnectSource(ear_port, e.first);
    if (ear_port) MIDIPortDispose(ear_port);
    ear_port = 0;
    ears.clear();                                       // die Zerleger bleiben liegen: ein letzter Callback könnte noch laufen
}
