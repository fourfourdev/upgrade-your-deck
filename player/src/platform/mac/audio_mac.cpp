// Tonausgabe unter macOS, mit derselben Schnittstelle wie asio_out.cpp unter Windows.
//  - normaler Mac-Ausgang (Name leer): miniaudio, Stereo, passt die Rate selbst an und folgt dem gewählten Ausgang
//  - Controller: CoreAudio direkt. miniaudio richtet sich nach einem einzelnen Stream; bei Geräten mit zwei Stereo-Streams
//    kämen so nur zwei Kanäle heraus und der Kopfhörer würde in den Master gemischt.
#pragma clang diagnostic ignored "-Wunused-function"
#define MA_API static
#define ma_atomic_global_lock ma_atomic_global_lock_out      // das einzige Globale von miniaudio; decode.cpp bringt es auch mit
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_ENABLE_ONLY_SPECIFIC_BACKENDS
#define MA_ENABLE_COREAUDIO
#define MINIAUDIO_IMPLEMENTATION
#include "../../../third_party/miniaudio.h"
#include <CoreAudio/CoreAudio.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#include "../../util.h"
#include "../win/asio_out.h"

AsioStat g_asio;

namespace {
constexpr int BLK = 256;
AsioRender render_cb;
double rate_now = 44100;

// Aussetzer erkennen: kommt der Treiber viel später als erwartet, war der Ton weg
double last_t;
void stat(double t, double used, int n)
{
    const double per = std::max(n, BLK) / rate_now;
    if (last_t > 0 && t - last_t > per * 2.5) g_asio.late = g_asio.late + 1;
    if (last_t > 0 && t - last_t > g_asio.gap_max) g_asio.gap_max = t - last_t;
    if (used > n / rate_now) g_asio.over = g_asio.over + 1;
    if (used * rate_now / n > g_asio.load_max) g_asio.load_max = used * rate_now / n;
    g_asio.load = g_asio.load + (used * rate_now / n - g_asio.load) * 0.01;
    last_t = t;
    g_asio.blocks = g_asio.blocks + 1;
}
float clip(float v) { return v > 1.f ? 1.f : v < -1.f ? -1.f : v; }

// ---- normaler Ausgang ----
ma_context ctx;
ma_device mad;
bool ma_on;
void ma_cb(ma_device*, void* out, const void*, ma_uint32 frames)
{
    static float b[BLK * 4];
    float* o = (float*)out;
    const double t = now_s();
    for (ma_uint32 at = 0; at < frames;) {
        const int n = (int)std::min<ma_uint32>(BLK, frames - at);
        render_cb(b, 4, n);
        for (int i = 0; i < n; i++, o += 2) { o[0] = clip(b[i * 4]); o[1] = clip(b[i * 4 + 1]); }      // nur der Master; Vorhören braucht vier Ausgänge
        at += n;
    }
    if (frames) stat(t, now_s() - t, (int)frames);
}
int open_default(float* rate, int* block, char* name, int len)
{
    if (ma_context_init(nullptr, 0, nullptr, &ctx) != MA_SUCCESS) return -1;
    ma_device_config c = ma_device_config_init(ma_device_type_playback);
    c.playback.format = ma_format_f32;
    c.playback.channels = 2;
    c.sampleRate = 44100;
    c.periodSizeInFrames = BLK;
    c.performanceProfile = ma_performance_profile_low_latency;
    c.dataCallback = ma_cb;
    if (ma_device_init(&ctx, &c, &mad) != MA_SUCCESS) { ma_context_uninit(&ctx); return -1; }
    ma_on = true;
    *rate = 44100;
    *block = (int)mad.playback.internalPeriodSizeInFrames;
    if (name) snprintf(name, len, "%s", mad.playback.name);
    return 0;
}

// ---- Controller ----
AudioDeviceID dev;
AudioDeviceIOProcID proc;
int chan[4];
std::vector<float> mix;

AudioObjectPropertyAddress addr(AudioObjectPropertySelector s, AudioObjectPropertyScope c = kAudioObjectPropertyScopeGlobal) { return {s, c, 0}; }
std::vector<AudioDeviceID> devices()
{
    auto a = addr(kAudioHardwarePropertyDevices);
    UInt32 n = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &a, 0, nullptr, &n) != noErr) return {};
    std::vector<AudioDeviceID> v(n / sizeof(AudioDeviceID));
    if (v.empty() || AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &n, v.data()) != noErr) return {};
    v.resize(n / sizeof(AudioDeviceID));
    return v;
}
std::string dev_name(AudioDeviceID d)
{
    auto a = addr(kAudioObjectPropertyName);
    CFStringRef s = nullptr;
    UInt32 n = sizeof s;
    char b[256] = "";
    if (AudioObjectGetPropertyData(d, &a, 0, nullptr, &n, &s) != noErr || !s) return "";
    CFStringGetCString(s, b, sizeof b, kCFStringEncodingUTF8);
    CFRelease(s);
    return b;
}
int outputs(AudioDeviceID d)
{
    auto a = addr(kAudioDevicePropertyStreamConfiguration, kAudioObjectPropertyScopeOutput);
    UInt32 n = 0;
    if (AudioObjectGetPropertyDataSize(d, &a, 0, nullptr, &n) != noErr || n < sizeof(UInt32)) return 0;
    std::vector<uint64_t> b(n / 8 + 1);
    auto* l = (AudioBufferList*)b.data();
    if (AudioObjectGetPropertyData(d, &a, 0, nullptr, &n, l) != noErr) return 0;
    int c = 0;
    for (UInt32 i = 0; i < l->mNumberBuffers; i++) c += (int)l->mBuffers[i].mNumberChannels;
    return c;
}
double nominal(AudioDeviceID d)
{
    auto a = addr(kAudioDevicePropertyNominalSampleRate);
    Float64 r = 0;
    UInt32 n = sizeof r;
    return AudioObjectGetPropertyData(d, &a, 0, nullptr, &n, &r) == noErr ? r : 0;
}
// CoreAudio gibt jeden Stream als eigenen Puffer aus Gleitkommazahlen; die Kanäle zählen über alle Puffer durch
OSStatus io(AudioObjectID, const AudioTimeStamp*, const AudioBufferList*, const AudioTimeStamp*, AudioBufferList* out, const AudioTimeStamp*, void*)
{
    const double t = now_s();
    int n = 0, first = 0;
    for (UInt32 i = 0; i < out->mNumberBuffers; i++) {
        AudioBuffer& b = out->mBuffers[i];
        if (b.mData) memset(b.mData, 0, b.mDataByteSize);
        if (!n && b.mData && b.mNumberChannels) n = (int)(b.mDataByteSize / sizeof(float) / b.mNumberChannels);
    }
    n = std::min(n, (int)mix.size() / 4);
    if (n <= 0) return noErr;
    render_cb(mix.data(), 4, n);
    for (UInt32 i = 0; i < out->mNumberBuffers; i++) {
        AudioBuffer& b = out->mBuffers[i];
        const int k = (int)b.mNumberChannels;
        float* o = (float*)b.mData;
        if (o && (size_t)n * k * sizeof(float) <= b.mDataByteSize)
            for (int c = 0; c < 4; c++) if (chan[c] >= first && chan[c] < first + k) for (int j = 0; j < n; j++) o[j * k + chan[c] - first] = clip(mix[j * 4 + c]);
        first += k;
    }
    stat(t, now_s() - t, n);
    return noErr;
}
int open_device(const std::string& part, const int* chs, float* rate, int* block, char* name, int len)
{
    int top = 0, have = 0;
    for (int i = 0; i < 4; i++) { chan[i] = chs[i]; top = std::max(top, chs[i] + 1); }
    dev = 0;
    for (auto d : devices()) if (dev_name(d).find(part) != std::string::npos && outputs(d) > have) { dev = d; have = outputs(d); }      // Ein- und Ausgang können getrennte Geräte sein
    if (!dev) return -1;
    if (have < top) { fprintf(stderr, "[audio] %s has only %d outputs, %d are needed\n", dev_name(dev).c_str(), have, top); dev = 0; return -2; }
    if (nominal(dev) != 44100) {
        auto a = addr(kAudioDevicePropertyNominalSampleRate);
        const Float64 want = 44100;
        AudioObjectSetPropertyData(dev, &a, 0, nullptr, sizeof want, &want);
        for (int i = 0; i < 100 && nominal(dev) != 44100; i++) std::this_thread::sleep_for(std::chrono::milliseconds(20));      // wird erst nach und nach wirksam
    }
    *rate = (float)nominal(dev);
    auto b = addr(kAudioDevicePropertyBufferFrameSize);
    UInt32 f = BLK, n = sizeof f;
    AudioObjectSetPropertyData(dev, &b, 0, nullptr, sizeof f, &f);
    if (AudioObjectGetPropertyData(dev, &b, 0, nullptr, &n, &f) != noErr) f = BLK;
    *block = (int)f;
    mix.assign((size_t)std::max<UInt32>(f, 8192) * 4, 0.f);
    if (name) snprintf(name, len, "%s", dev_name(dev).c_str());
    if (AudioDeviceCreateIOProcID(dev, io, nullptr, &proc) != noErr) { dev = 0; proc = nullptr; return -1; }
    return 0;
}
}

extern "C" void asio_list(void)
{
    for (auto d : devices()) if (int n = outputs(d)) printf("# audio = %s            (%d outputs, now at %.0f Hz)\n", dev_name(d).c_str(), n, nominal(d));
}
extern "C" int asio_open(const char* part, const int* chs, int nch, AsioRender render, float* rate, int* block, char* name, int len)
{
    if (nch != 4) return -1;
    render_cb = render;
    last_t = 0;
    return *part ? open_device(part, chs, rate, block, name, len) : open_default(rate, block, name, len);
}
extern "C" int asio_start(void)
{
    if (ma_on) return ma_device_start(&mad) == MA_SUCCESS ? 0 : -1;
    return dev && proc && AudioDeviceStart(dev, proc) == noErr ? 0 : -1;
}
extern "C" void asio_close(void)
{
    if (ma_on) { ma_device_uninit(&mad); ma_context_uninit(&ctx); ma_on = false; }
    if (dev && proc) { AudioDeviceStop(dev, proc); AudioDeviceDestroyIOProcID(dev, proc); }
    dev = 0;
    proc = nullptr;
}
