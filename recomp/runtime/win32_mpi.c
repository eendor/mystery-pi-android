// Entry points first needed by the Mystery P.I. games: ANSI forms of calls
// the runtime already has in wide form, fallbacks the games probe and give
// up on (OpenGL pixel formats, waveOut, MCI, joysticks), and zlib1.dll,
// which Lost in Los Angeles imports for its packed data file.
#include "recomp_runtime.h"
#include "win32_abi.h"

#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define RESULT(mod, fn, value, count) \
    WIN32_IMPORT(mod, fn) { return_stdcall(cpu, (uint32_t)(value), count); }

void imp_user32__CallWindowProcW(Cpu *cpu);
void imp_user32__MapVirtualKeyW(Cpu *cpu);

WIN32_IMPORT(user32, CallWindowProcA) { imp_user32__CallWindowProcW(cpu); }
WIN32_IMPORT(user32, MapVirtualKeyA)  { imp_user32__MapVirtualKeyW(cpu); }

// ToAscii: letters, digits, space, Enter and Backspace, as ToAsciiEx.
WIN32_IMPORT(user32, ToAscii) {
    uint32_t vk = ARG32(0), state = ARG32(2), out = ARG32(3);
    bool shift = state && (recomp_read8(state + 0x10) & 0x80u);
    uint32_t c = 0;
    if (vk >= 'A' && vk <= 'Z') c = shift ? vk : vk + 32u;
    else if ((vk >= '0' && vk <= '9') || vk == ' ') c = vk;
    else if (vk == 0x0d) c = '\r';
    else if (vk == 0x08) c = '\b';
    if (c && out) recomp_write16(out, (uint16_t)c);
    return_stdcall(cpu, c ? 1u : 0u, 5);
}

// Windows XP: major 5, minor 1, build 2600 in the high word.
RESULT(kernel32, GetVersion, 0x0A280105u, 0)
RESULT(user32, MessageBeep, 1, 1)
RESULT(user32, LoadImageA, 0, 6)
RESULT(user32, SetClassLongA, 0, 3)

// No OpenGL: the games fall back to their other renderer.
RESULT(gdi32, ChoosePixelFormat, 0, 2)
RESULT(gdi32, DescribePixelFormat, 0, 4)
RESULT(gdi32, SetPixelFormat, 0, 3)
RESULT(gdi32, SwapBuffers, 0, 1)

// No waveOut device (BASS plays the sound), no MCI, no joystick.
RESULT(winmm, waveOutOpen, 2, 6)            // MMSYSERR_BADDEVICEID
RESULT(winmm, waveOutClose, 5, 1)           // MMSYSERR_INVALHANDLE
RESULT(winmm, waveOutPrepareHeader, 5, 3)
RESULT(winmm, waveOutUnprepareHeader, 5, 3)
RESULT(winmm, waveOutWrite, 5, 3)
RESULT(winmm, mciSendCommandA, 263, 4)      // MCIERR_INVALID_DEVICE_NAME
RESULT(winmm, joyGetDevCapsA, 2, 3)         // MMSYSERR_BADDEVICEID

WIN32_IMPORT(winmm, waveOutGetErrorTextA) {
    uint32_t out = ARG32(1), size = ARG32(2);
    if (out && size) recomp_write8(out, 0);
    return_stdcall(cpu, 0, 3);
}

WIN32_IMPORT(kernel32, FormatMessageW) {
    uint32_t buffer = ARG32(4), size = ARG32(5), flags = ARG32(0);
    // FORMAT_MESSAGE_ALLOCATE_BUFFER would need a LocalAlloc'd result.
    if (!(flags & 0x100u) && buffer && size) recomp_write16(buffer, 0);
    return_stdcall(cpu, 0, 7);
}


// ---------------------------------------------------------------------------
// zlib1.dll (cdecl). Guest z_stream, 32-bit: next_in 0, avail_in 4,
// total_in 8, next_out 12, avail_out 16, total_out 20, msg 24, state 28,
// zalloc 32, zfree 36, opaque 40, data_type 44, adler 48, reserved 52.
// The guest's state field holds an index into a table of host streams.
// ---------------------------------------------------------------------------
#define MAX_ZSTREAMS 64
static z_stream *g_zstreams[MAX_ZSTREAMS];

static z_stream *zs_of(uint32_t gs) {
    uint32_t index = recomp_read32(gs + 28);
    return index && index <= MAX_ZSTREAMS ? g_zstreams[index - 1] : NULL;
}

static void zs_in(uint32_t gs, z_stream *z) {
    z->next_in = guest_ptr(recomp_read32(gs + 0));
    z->avail_in = recomp_read32(gs + 4);
    z->next_out = guest_ptr(recomp_read32(gs + 12));
    z->avail_out = recomp_read32(gs + 16);
}

static void zs_out(uint32_t gs, z_stream *z, uint32_t in0, uint32_t out0) {
    uint32_t used_in = recomp_read32(gs + 4) - z->avail_in;
    uint32_t used_out = recomp_read32(gs + 16) - z->avail_out;
    (void)in0; (void)out0;
    recomp_write32(gs + 0, recomp_read32(gs + 0) + used_in);
    recomp_write32(gs + 4, z->avail_in);
    recomp_write32(gs + 8, recomp_read32(gs + 8) + used_in);
    recomp_write32(gs + 12, recomp_read32(gs + 12) + used_out);
    recomp_write32(gs + 16, z->avail_out);
    recomp_write32(gs + 20, recomp_read32(gs + 20) + used_out);
    recomp_write32(gs + 24, 0);
    recomp_write32(gs + 44, (uint32_t)z->data_type);
    recomp_write32(gs + 48, (uint32_t)z->adler);
}

WIN32_IMPORT(zlib1, inflateInit_) {
    uint32_t gs = ARG32(0);
    unsigned slot = 0;
    while (slot < MAX_ZSTREAMS && g_zstreams[slot]) ++slot;
    z_stream *z = slot < MAX_ZSTREAMS ? calloc(1, sizeof(*z)) : NULL;
    if (!z) { return_cdecl(cpu, (uint32_t)Z_MEM_ERROR); return; }
    zs_in(gs, z);
    int r = inflateInit(z);
    if (r != Z_OK) { free(z); return_cdecl(cpu, (uint32_t)r); return; }
    g_zstreams[slot] = z;
    recomp_write32(gs + 8, 0);
    recomp_write32(gs + 20, 0);
    recomp_write32(gs + 24, 0);
    recomp_write32(gs + 28, slot + 1);
    recomp_write32(gs + 48, 1);
    return_cdecl(cpu, Z_OK);
}

WIN32_IMPORT(zlib1, inflate) {
    uint32_t gs = ARG32(0);
    z_stream *z = zs_of(gs);
    if (!z) { return_cdecl(cpu, (uint32_t)Z_STREAM_ERROR); return; }
    zs_in(gs, z);
    int r = inflate(z, (int)ARG32(1));
    zs_out(gs, z, 0, 0);
    return_cdecl(cpu, (uint32_t)r);
}

WIN32_IMPORT(zlib1, inflateReset) {
    uint32_t gs = ARG32(0);
    z_stream *z = zs_of(gs);
    if (!z) { return_cdecl(cpu, (uint32_t)Z_STREAM_ERROR); return; }
    int r = inflateReset(z);
    recomp_write32(gs + 8, 0);
    recomp_write32(gs + 20, 0);
    recomp_write32(gs + 24, 0);
    recomp_write32(gs + 48, 1);
    return_cdecl(cpu, (uint32_t)r);
}

WIN32_IMPORT(zlib1, inflateEnd) {
    uint32_t gs = ARG32(0);
    uint32_t index = recomp_read32(gs + 28);
    z_stream *z = zs_of(gs);
    if (!z) { return_cdecl(cpu, (uint32_t)Z_STREAM_ERROR); return; }
    inflateEnd(z);
    free(z);
    g_zstreams[index - 1] = NULL;
    recomp_write32(gs + 28, 0);
    return_cdecl(cpu, Z_OK);
}

WIN32_IMPORT(zlib1, uncompress) {
    uint32_t dest = ARG32(0), dest_len = ARG32(1), src = ARG32(2), src_len = ARG32(3);
    uLongf out = recomp_read32(dest_len);
    int r = uncompress(guest_ptr(dest), &out, guest_ptr(src), src_len);
    recomp_write32(dest_len, (uint32_t)out);
    return_cdecl(cpu, (uint32_t)r);
}

WIN32_IMPORT(zlib1, crc32) {
    uint32_t crc = ARG32(0), buf = ARG32(1), len = ARG32(2);
    uint32_t r = buf ? (uint32_t)crc32(crc, guest_ptr(buf), len) : 0;
    return_cdecl(cpu, r);
}

// ---------------------------------------------------------------------------
// Diagnostics: counts calls to hooked guest methods on objects of one class
// (by vtable) and logs the counts every few seconds. Always returns 0.
// ---------------------------------------------------------------------------
#include <android/log.h>
#include <time.h>
#define PROBE_SLOTS 32
static struct { uint32_t addr, count; } g_probe[PROBE_SLOTS];
int game_hook_probe(Cpu *cpu, uint32_t addr, uint32_t vtable) {
    if (!cpu->ecx || recomp_read32(cpu->ecx) != vtable) return 0;
    for (int i = 0; i < PROBE_SLOTS; ++i)
        if (g_probe[i].addr == addr || !g_probe[i].addr) { g_probe[i].addr = addr; ++g_probe[i].count; break; }
    static time_t last;
    time_t now = time(NULL);
    if (now - last >= 3) {
        last = now;
        char text[512]; int n = 0;
        for (int i = 0; i < PROBE_SLOTS && g_probe[i].addr; ++i) {
            n += snprintf(text + n, sizeof(text) - (size_t)n, " %x:%u", g_probe[i].addr, g_probe[i].count);
            g_probe[i].count = 0;
        }
        __android_log_print(ANDROID_LOG_INFO, "probe", "calls in 3s:%s", text);
    }
    return 0;
}

