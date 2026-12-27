// Tonausgabe über ASIO (Steinberg ASIO SDK, unter der GPLv3 genutzt). Übernommen aus dem Mixer des CDJ-Emulators.
#include <windows.h>
#include <objbase.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "asiosys.h"
#include "asio.h"
#include "asiodrivers.h"
#include "asio_out.h"

extern AsioDrivers *asioDrivers;
bool loadAsioDriver(char *name);

#define MAXCH 8
static ASIOBufferInfo bufs[MAXCH];
static ASIOSampleType stype[MAXCH];
static int nout, blk, opened;
static AsioRender render_cb;
static float *mix;
static ASIOCallbacks cbs;

static void convert(int c, int idx)
{
    void *dst = bufs[c].buffers[idx];
    const float *src = mix + c;
    for (int i = 0; i < blk; i++, src += nout) {
        float v = *src;
        if (v > 1.f) v = 1.f;
        if (v < -1.f) v = -1.f;
        switch (stype[c]) {
        case ASIOSTFloat32LSB: ((float *)dst)[i] = v; break;
        case ASIOSTInt16LSB: ((short *)dst)[i] = (short)(v * 32767.f); break;
        case ASIOSTInt24LSB: {
            int s = (int)(v * 8388607.f);
            unsigned char *p = (unsigned char *)dst + i * 3;
            p[0] = (unsigned char)s; p[1] = (unsigned char)(s >> 8); p[2] = (unsigned char)(s >> 16);
            break;
        }
        case ASIOSTInt32LSB: ((int *)dst)[i] = (int)(v * 2147483392.f); break;
        case ASIOSTInt32LSB24: ((int *)dst)[i] = (int)(v * 8388607.f); break;
        default: memset((char *)dst + i * 4, 0, 4); break;
        }
    }
}

AsioStat g_asio;
// Aussetzer erkennen: kommt der Treiber viel später als erwartet, war der Ton weg
static void asio_stat(double t, double used)
{
    static double last;
    double per = blk / 44100.0;
    if (last > 0 && t - last > per * 2.5) g_asio.late++;
    if (last > 0 && t - last > g_asio.gap_max) g_asio.gap_max = t - last;
    if (used > per) g_asio.over++;
    if (used / per > g_asio.load_max) g_asio.load_max = used / per;
    g_asio.load += (used / per - g_asio.load) * 0.01;
    last = t;
    g_asio.blocks++;
}

static void buffer_switch(long index, ASIOBool direct)
{
    (void)direct;
    LARGE_INTEGER a, b, f;
    QueryPerformanceCounter(&a);
    render_cb(mix, nout, blk);
    QueryPerformanceCounter(&b);
    QueryPerformanceFrequency(&f);
    asio_stat(a.QuadPart / (double)f.QuadPart, (b.QuadPart - a.QuadPart) / (double)f.QuadPart);
    for (int c = 0; c < nout; c++) convert(c, (int)index);
    ASIOOutputReady();
}

static ASIOTime *buffer_switch_ti(ASIOTime *t, long index, ASIOBool direct)
{
    buffer_switch(index, direct);
    return t;
}

static void rate_changed(ASIOSampleRate r) { fprintf(stderr, "[asio] sample rate changed to %.0f\n", r); }

static long asio_message(long sel, long value, void *m, double *opt)
{
    (void)m; (void)opt;
    switch (sel) {
    case kAsioSelectorSupported:
        return value == kAsioResetRequest || value == kAsioEngineVersion || value == kAsioResyncRequest ||
               value == kAsioLatenciesChanged || value == kAsioSupportsTimeInfo;
    case kAsioEngineVersion: return 2;
    case kAsioResetRequest: fprintf(stderr, "[asio] driver asks for a reset\n"); return 1;
    case kAsioResyncRequest: return 1;
    case kAsioLatenciesChanged: return 1;
    case kAsioSupportsTimeInfo: return 1;
    }
    return 0;
}

static AsioDrivers *drivers()
{
    if (!asioDrivers) asioDrivers = new AsioDrivers();
    return asioDrivers;
}

extern "C" void asio_list(void)
{
    char *names[32];
    char store[32][64];
    CoInitialize(NULL);
    for (int i = 0; i < 32; i++) names[i] = store[i];
    long n = drivers()->getDriverNames(names, 32);
    for (long i = 0; i < n; i++) printf("# audio = %s\n", names[i]);
}

extern "C" void asio_names(char *out, int len)
{
    char *names[32];
    char store[32][64];
    int at = 0;
    CoInitialize(NULL);
    for (int i = 0; i < 32; i++) names[i] = store[i];
    long n = drivers()->getDriverNames(names, 32);
    for (long i = 0; i < n && at < len; i++) at += snprintf(out + at, len - at, "%s\n", names[i]);
}

/* Auskunft über einen Treiber: Kanäle und Abtastraten. Spielt nichts und stellt nichts um. */
extern "C" void asio_info(const char *name, char *out, int len)
{
    ASIODriverInfo info;
    long nin = 0, no = 0, mn = 0, mx = 0, pref = 0, gran = 0;
    ASIOSampleRate sr = 0;
    int at = 0;
    CoInitialize(NULL);
    drivers();
    if (!loadAsioDriver((char *)name)) { snprintf(out, len, "asio       = %s cannot be loaded\n", name); return; }
    memset(&info, 0, sizeof(info));
    info.asioVersion = 2;
    info.sysRef = GetDesktopWindow();
    if (ASIOInit(&info) != ASE_OK) { snprintf(out, len, "asio       = %s does not start: %s\n", name, info.errorMessage); return; }
    ASIOGetChannels(&nin, &no);
    ASIOGetBufferSize(&mn, &mx, &pref, &gran);
    ASIOGetSampleRate(&sr);
    at += snprintf(out + at, len - at, "asio       = %s: %ld in, %ld out, now %.0f Hz, 44100 %s, 48000 %s, buffer %ld (%ld to %ld)\n", name, nin, no, sr,
                   ASIOCanSampleRate(44100.0) == ASE_OK ? "yes" : "NO", ASIOCanSampleRate(48000.0) == ASE_OK ? "yes" : "NO", pref, mn, mx);
    for (long c = 0; c < no && at < len; c++) {
        ASIOChannelInfo ci;
        memset(&ci, 0, sizeof(ci));
        ci.channel = c;
        ci.isInput = ASIOFalse;
        if (ASIOGetChannelInfo(&ci) == ASE_OK) at += snprintf(out + at, len - at, "asio out %ld = %s, sample type %ld\n", c + 1, ci.name, (long)ci.type);
    }
    ASIOExit();
}

extern "C" int asio_open(const char *part, const int *chs, int nch, AsioRender render, float *rate, int *block,
                         char *name_out, int name_len)
{
    char *names[32];
    char store[32][64];
    ASIODriverInfo info;
    long nin = 0, noutdev = 0, mn, mx, pref, gran;
    ASIOSampleRate sr = 0;
    int found = -1;

    CoInitialize(NULL);
    for (int i = 0; i < 32; i++) names[i] = store[i];
    long n = drivers()->getDriverNames(names, 32);
    for (long i = 0; i < n && found < 0; i++)
        if (strstr(names[i], part)) found = (int)i;
    if (found < 0) { fprintf(stderr, "[asio] no driver matching \"%s\" (--asio-list)\n", part); return -1; }
    if (!loadAsioDriver(names[found])) { fprintf(stderr, "[asio] cannot load %s\n", names[found]); return -1; }
    memset(&info, 0, sizeof(info));
    info.asioVersion = 2;
    info.sysRef = GetDesktopWindow();
    if (ASIOInit(&info) != ASE_OK) { fprintf(stderr, "[asio] init failed: %s\n", info.errorMessage); return -1; }
    ASIOGetChannels(&nin, &noutdev);
    ASIOGetBufferSize(&mn, &mx, &pref, &gran);
    ASIOGetSampleRate(&sr);
    fprintf(stderr, "[asio] rate now %.0f Hz; can 44100: %ld, can 48000: %ld\n", sr, (long)ASIOCanSampleRate(44100.0),
            (long)ASIOCanSampleRate(48000.0));
    if (sr != 44100.0 && ASIOCanSampleRate(44100.0) == ASE_OK && ASIOSetSampleRate(44100.0) == ASE_OK) sr = 44100.0;
    fprintf(stderr, "[asio] %s: %ld in / %ld out, buffer %ld (min %ld max %ld), %.0f Hz\n", names[found], nin,
            noutdev, pref, mn, mx, sr);
    int top = nch;
    for (int c = 0; c < nch && c < MAXCH; c++) if (chs[c] + 1 > top) top = chs[c] + 1;
    if (top > noutdev || nch > MAXCH) {
        fprintf(stderr, "[asio] the driver has only %ld outputs\n", noutdev);
        ASIOExit();
        return -1;
    }
    nout = nch;
    blk = (int)pref;
    for (int c = 0; c < nch; c++) {
        bufs[c].isInput = ASIOFalse;
        bufs[c].channelNum = chs[c];
        bufs[c].buffers[0] = bufs[c].buffers[1] = NULL;
    }
    cbs.bufferSwitch = buffer_switch;
    cbs.sampleRateDidChange = rate_changed;
    cbs.asioMessage = asio_message;
    cbs.bufferSwitchTimeInfo = buffer_switch_ti;
    if (ASIOCreateBuffers(bufs, nch, blk, &cbs) != ASE_OK) {
        fprintf(stderr, "[asio] cannot create buffers\n");
        ASIOExit();
        return -1;
    }
    for (int c = 0; c < nch; c++) {
        ASIOChannelInfo ci;
        memset(&ci, 0, sizeof(ci));
        ci.channel = chs[c];
        ci.isInput = ASIOFalse;
        ASIOGetChannelInfo(&ci);
        stype[c] = ci.type;
        fprintf(stderr, "[asio]   out %d: \"%s\", sample type %ld\n", (int)ci.channel + 1, ci.name, (long)ci.type);
    }
    mix = new float[(size_t)blk * nch];
    render_cb = render;
    *rate = (float)sr;
    *block = blk;
    if (name_out) snprintf(name_out, name_len, "%s", names[found]);
    opened = 1;
    return 0;
}

extern "C" int asio_start(void)
{
    ASIOError e;
    if (!opened) return -1;
    e = ASIOStart();
    if (e != ASE_OK) fprintf(stderr, "[asio] ASIOStart error %ld\n", (long)e);
    return e == ASE_OK ? 0 : -1;
}

extern "C" void asio_close(void)
{
    if (!opened) return;
    ASIOStop();
    ASIODisposeBuffers();
    ASIOExit();
    opened = 0;
}
