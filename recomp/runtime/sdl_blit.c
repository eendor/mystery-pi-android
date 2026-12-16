// Native versions of SDL 1.2 software blitters that games link statically.
// They run per pixel and dominate frame time when executed as translated x86,
// so the recompiler replaces them (native_hooks.json) with these. Each one
// reproduces the original loop exactly, reading the guest's SDL_BlitInfo and
// SDL_PixelFormat structures.
#include "recomp_runtime.h"
#include "win32_abi.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// SDL_BlitInfo (1.2): s_pixels 0, s_width 4, s_height 8, s_skip 12, d_pixels 16,
// d_width 20, d_height 24, d_skip 28, aux_data 32, src 36, table 40, dst 44.
// SDL_PixelFormat: palette 0, BitsPerPixel 4, BytesPerPixel 5, Rloss..Aloss 6-9,
// Rshift..Ashift 10-13, Rmask..Amask 16-28, colorkey 32, alpha 36.
typedef struct {
    uint32_t bpp;
    uint32_t loss[4], shift[4], mask[4];
    uint32_t alpha;
} Format;

static void read_format(uint32_t at, Format *f) {
    f->bpp = recomp_read8(at + 5);
    for (int i = 0; i < 4; ++i) {
        f->loss[i] = recomp_read8(at + 6 + i) & 31u;
        f->shift[i] = recomp_read8(at + 10 + i) & 31u;
        f->mask[i] = recomp_read32(at + 16 + 4 * i);
    }
    f->alpha = recomp_read8(at + 36);
}

static inline uint32_t read_pixel(const uint8_t *p, uint32_t bpp) {
    switch (bpp) {
        case 2: { uint16_t v; memcpy(&v, p, 2); return v; }
        case 3: return (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0];
        case 4: { uint32_t v; memcpy(&v, p, 4); return v; }
        default: return 0;
    }
}

static inline void write_rgba(uint8_t *p, const Format *f, uint32_t r, uint32_t g, uint32_t b, uint32_t a) {
    switch (f->bpp) {
        case 2: {
            uint16_t v = (uint16_t)((r >> f->loss[0]) << f->shift[0] | (g >> f->loss[1]) << f->shift[1] |
                                    (b >> f->loss[2]) << f->shift[2] | (a >> f->loss[3]) << f->shift[3]);
            memcpy(p, &v, 2);
            break;
        }
        case 3:
            p[f->shift[0] >> 3] = (uint8_t)r;
            p[f->shift[1] >> 3] = (uint8_t)g;
            p[f->shift[2] >> 3] = (uint8_t)b;
            break;
        case 4: {
            uint32_t v = (r >> f->loss[0]) << f->shift[0] | (g >> f->loss[1]) << f->shift[1] |
                         (b >> f->loss[2]) << f->shift[2] | (a >> f->loss[3]) << f->shift[3];
            memcpy(p, &v, 4);
            break;
        }
        default: break;
    }
}

// The DUFFS_LOOP in SDL runs eight pixels for a width of 0.
static inline int32_t duff_count(int32_t width) {
    if (width > 0) return width;
    int32_t n = (width + 7) / 8;
    return n > 0 ? n * 8 : 8;
}

// BlitNtoN: any RGB format to any other, with the source's per-surface alpha
// written into a destination alpha channel.
bool sdl_blit_n_to_n(Cpu *cpu) {
    uint32_t info = recomp_read32(cpu->esp + 4);
    uint32_t src = recomp_read32(info + 0), src_skip = recomp_read32(info + 12);
    uint32_t dst = recomp_read32(info + 16), dst_skip = recomp_read32(info + 28);
    int32_t width = (int32_t)recomp_read32(info + 20);
    uint32_t height = recomp_read32(info + 24);
    Format sf, df;
    read_format(recomp_read32(info + 36), &sf);
    read_format(recomp_read32(info + 44), &df);
    uint32_t alpha = df.mask[3] ? sf.alpha : 0;
    int32_t count = duff_count(width);
    while (height--) {
        uint8_t *s = recomp_ptr(src), *d = recomp_ptr(dst);
        if (sf.bpp == 4 && df.bpp == 4) {
            for (int32_t x = 0; x < count; ++x, s += 4, d += 4) {
                uint32_t p; memcpy(&p, s, 4);
                uint32_t r = (p & sf.mask[0]) >> sf.shift[0] << sf.loss[0];
                uint32_t g = (p & sf.mask[1]) >> sf.shift[1] << sf.loss[1];
                uint32_t b = (p & sf.mask[2]) >> sf.shift[2] << sf.loss[2];
                uint32_t v = (r >> df.loss[0]) << df.shift[0] | (g >> df.loss[1]) << df.shift[1] |
                             (b >> df.loss[2]) << df.shift[2] | (alpha >> df.loss[3]) << df.shift[3];
                memcpy(d, &v, 4);
            }
        } else {
            for (int32_t x = 0; x < count; ++x, s += sf.bpp, d += df.bpp) {
                uint32_t p = read_pixel(s, sf.bpp);
                uint32_t r = (p & sf.mask[0]) >> sf.shift[0] << sf.loss[0];
                uint32_t g = (p & sf.mask[1]) >> sf.shift[1] << sf.loss[1];
                uint32_t b = (p & sf.mask[2]) >> sf.shift[2] << sf.loss[2];
                write_rgba(d, &df, r, g, b, alpha);
            }
        }
        src += (uint32_t)count * sf.bpp + src_skip;
        dst += (uint32_t)count * df.bpp + dst_skip;
    }
    cpu->esp += 4;   // cdecl return
    return true;
}

// DUFFS_LOOP4 pixel count: the switch enters at width & 3 (0 runs a full
// group of four) and the do/while runs the remaining (width + 3) / 4 - 1
// groups, so a width of 0 still blends four pixels.
static inline int32_t duff4_count(int32_t width) {
    int32_t n = (width + 3) / 4, first = (width & 3) ? (width & 3) : 4;
    return first + 4 * (n > 1 ? n - 1 : 0);
}

// BlitNtoNPixelAlpha as built into the Mystery P.I. engines' SDL: per-pixel
// alpha, scaled by the source surface alpha when that is below 255. The
// blend is dC + (((uint32)(sC - dC) * A) >> 8) in 32-bit unsigned arithmetic,
// exactly as the x86 does (a negative difference wraps; the result is then
// reassembled without masking, like the original).
bool sdl_blit_n_to_n_pixel_alpha(Cpu *cpu) {
    uint32_t info = recomp_read32(cpu->esp + 4);
    uint32_t src = recomp_read32(info + 0), src_skip = recomp_read32(info + 12);
    uint32_t dst = recomp_read32(info + 16), dst_skip = recomp_read32(info + 28);
    int32_t width = (int32_t)recomp_read32(info + 20);
    uint32_t height = recomp_read32(info + 24);
    Format sf, df;
    read_format(recomp_read32(info + 36), &sf);
    read_format(recomp_read32(info + 44), &df);
    uint32_t surface = sf.alpha;
    bool scaled = surface != 255u;
    if (scaled && !surface) { cpu->esp += 4; return true; }
    int32_t count = duff4_count(width);
    while (height--) {
        const uint8_t *s = recomp_ptr(src);
        uint8_t *d = recomp_ptr(dst);
        for (int32_t x = 0; x < count; ++x, s += sf.bpp, d += df.bpp) {
            uint32_t p = read_pixel(s, sf.bpp);
            uint32_t a = (p & sf.mask[3]) >> sf.shift[3] << sf.loss[3];
            if (!a) continue;
            if (scaled) a = (a * surface) >> 8;
            uint32_t sr = (p & sf.mask[0]) >> sf.shift[0] << sf.loss[0];
            uint32_t sg = (p & sf.mask[1]) >> sf.shift[1] << sf.loss[1];
            uint32_t sb = (p & sf.mask[2]) >> sf.shift[2] << sf.loss[2];
            uint32_t q = read_pixel(d, df.bpp);
            uint32_t dr = (q & df.mask[0]) >> df.shift[0] << df.loss[0];
            uint32_t dg = (q & df.mask[1]) >> df.shift[1] << df.loss[1];
            uint32_t db = (q & df.mask[2]) >> df.shift[2] << df.loss[2];
            uint32_t da = (q & df.mask[3]) >> df.shift[3] << df.loss[3];
            dr += ((sr - dr) * a) >> 8;
            dg += ((sg - dg) * a) >> 8;
            db += ((sb - db) * a) >> 8;
            write_rgba(d, &df, dr, dg, db, da);
        }
        src += (uint32_t)count * sf.bpp + src_skip;
        dst += (uint32_t)count * df.bpp + dst_skip;
    }
    cpu->esp += 4;   // cdecl return
    return true;
}
