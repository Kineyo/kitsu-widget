#include "kitsu.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

typedef struct {
    int w;
    int h;
    uint8_t *rgba; /* non-premultiplied RGBA32 */
} raw_rgba_t;

typedef struct {
    uint32_t duration_ms[STATE_COUNT];
    int sheet_frames[STATE_COUNT];
    int max_height;
    int fps;
} assistant_anim_meta_t;

static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

static uint8_t paeth_pred(uint8_t a, uint8_t b, uint8_t c) {
    int p = (int)a + (int)b - (int)c;
    int pa = abs(p - (int)a);
    int pb = abs(p - (int)b);
    int pc = abs(p - (int)c);
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

static bool is_dir_exists(const char *path) {
    if (!path || !path[0]) return false;
    struct stat st;
    return (stat(path, &st) == 0 && S_ISDIR(st.st_mode));
}

static int clamp_int(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static bool load_png_rgba(const char *path, raw_rgba_t *out) {
    memset(out, 0, sizeof(*out));
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return false; }
    long fsz = ftell(f);
    if (fsz <= 32 || fsz > 32 * 1024 * 1024) { fclose(f); return false; }
    rewind(f);

    uint8_t *file_buf = malloc((size_t)fsz);
    if (!file_buf) { fclose(f); return false; }
    if (fread(file_buf, 1, (size_t)fsz, f) != (size_t)fsz) {
        free(file_buf);
        fclose(f);
        return false;
    }
    fclose(f);

    static const uint8_t png_sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (memcmp(file_buf, png_sig, 8) != 0) {
        fprintf(stderr, "[kitsu-png] WARN: Firma PNG invalida (%s)\n", path);
        free(file_buf);
        return false;
    }

    int w = 0, h = 0, bpp = 0, color_type = 0;
    uint8_t *idat = NULL;
    size_t idat_len = 0, idat_cap = 0;
    bool ihdr_seen = false;

    uint8_t palette[256][3];
    uint8_t pal_alpha[256];
    int palette_len = 0;
    bool has_trns_key = false;
    uint16_t trns_r = 0, trns_g = 0, trns_b = 0;
    memset(palette, 0, sizeof(palette));
    memset(pal_alpha, 255, sizeof(pal_alpha));

    size_t pos = 8;
    while (pos + 12 <= (size_t)fsz) {
        uint32_t len = read_be32(file_buf + pos);
        const uint8_t *type = file_buf + pos + 4;
        if ((uint64_t)pos + 12ULL + (uint64_t)len > (uint64_t)fsz) break;
        const uint8_t *data = file_buf + pos + 8;

        if (memcmp(type, "IHDR", 4) == 0 && len >= 13) {
            w = (int)read_be32(data);
            h = (int)read_be32(data + 4);
            uint8_t bit_depth = data[8];
            color_type = data[9];
            uint8_t comp = data[10], filt = data[11], inter = data[12];
            bool ct_ok = (color_type == 0 || color_type == 2 || color_type == 3 ||
                          color_type == 4 || color_type == 6);
            if (w <= 0 || h <= 0 || w > 8192 || h > 4096 ||
                (uint64_t)w * (uint64_t)h > 8192ULL * 4096ULL ||
                bit_depth != 8 || comp != 0 || filt != 0 || inter != 0 || !ct_ok) {
                fprintf(stderr,
                        "[kitsu-png] WARN: PNG no soportado (%dx%d depth=%u ct=%d inter=%u: %s)\n",
                        w, h, (unsigned)bit_depth, color_type, (unsigned)inter, path);
                free(idat);
                free(file_buf);
                return false;
            }
            if (color_type == 6) bpp = 4;
            else if (color_type == 2) bpp = 3;
            else if (color_type == 4) bpp = 2;
            else bpp = 1;
            ihdr_seen = true;
        } else if (ihdr_seen && memcmp(type, "PLTE", 4) == 0 && len >= 3 && (len % 3) == 0) {
            palette_len = (int)(len / 3);
            if (palette_len > 256) palette_len = 256;
            for (int i = 0; i < palette_len; i++) {
                palette[i][0] = data[i * 3 + 0];
                palette[i][1] = data[i * 3 + 1];
                palette[i][2] = data[i * 3 + 2];
            }
        } else if (ihdr_seen && memcmp(type, "tRNS", 4) == 0 && len > 0) {
            if (color_type == 3) {
                size_t n = len > 256 ? 256 : len;
                for (size_t i = 0; i < n; i++) {
                    pal_alpha[i] = data[i];
                }
            } else if (color_type == 0 && len >= 2) {
                trns_r = (uint16_t)(((uint16_t)data[0] << 8) | data[1]);
                has_trns_key = true;
            } else if (color_type == 2 && len >= 6) {
                trns_r = (uint16_t)(((uint16_t)data[0] << 8) | data[1]);
                trns_g = (uint16_t)(((uint16_t)data[2] << 8) | data[3]);
                trns_b = (uint16_t)(((uint16_t)data[4] << 8) | data[5]);
                has_trns_key = true;
            }
        } else if (memcmp(type, "IDAT", 4) == 0 && len > 0) {
            if ((uint64_t)idat_len + (uint64_t)len > (uint64_t)fsz * 2ULL) {
                free(idat);
                free(file_buf);
                return false;
            }
            if (idat_len + len > idat_cap) {
                size_t ncap = idat_cap ? idat_cap * 2 : 65536;
                while (ncap < idat_len + len) ncap *= 2;
                uint8_t *nb = realloc(idat, ncap);
                if (!nb) { free(idat); free(file_buf); return false; }
                idat = nb;
                idat_cap = ncap;
            }
            memcpy(idat + idat_len, data, len);
            idat_len += len;
        } else if (memcmp(type, "IEND", 4) == 0) {
            break;
        }
        pos += 12 + (size_t)len;
    }
    free(file_buf);

    if (!ihdr_seen || !idat || idat_len == 0 || (color_type == 3 && palette_len == 0)) {
        fprintf(stderr, "[kitsu-png] WARN: PNG incompleto o sin IHDR/IDAT/PLTE (%s)\n", path);
        free(idat);
        return false;
    }

    size_t stride = (size_t)w * (size_t)bpp;
    uLongf raw_cap = (uLongf)((stride + 1) * (size_t)h);
    uint8_t *raw = malloc(raw_cap);
    if (!raw) { free(idat); return false; }

    int zrc = uncompress(raw, &raw_cap, idat, (uLong)idat_len);
    free(idat);
    if (zrc != Z_OK || raw_cap < (uLongf)((stride + 1) * (size_t)h)) {
        fprintf(stderr, "[kitsu-png] WARN: Error zlib (%d) decodificando %s\n", zrc, path);
        free(raw);
        return false;
    }

    uint8_t *recon = calloc((size_t)h, stride);
    uint8_t *rgba = malloc((size_t)w * (size_t)h * 4);
    if (!recon || !rgba) {
        free(recon);
        free(rgba);
        free(raw);
        return false;
    }

    for (int y = 0; y < h; y++) {
        const uint8_t *src_row = raw + (size_t)y * (stride + 1);
        uint8_t ftype = src_row[0];
        const uint8_t *in = src_row + 1;
        uint8_t *cur = recon + (size_t)y * stride;
        const uint8_t *prev = (y > 0) ? (recon + (size_t)(y - 1) * stride) : NULL;

        for (size_t x = 0; x < stride; x++) {
            uint8_t a = (x >= (size_t)bpp) ? cur[x - (size_t)bpp] : 0;
            uint8_t b = prev ? prev[x] : 0;
            uint8_t c = (prev && x >= (size_t)bpp) ? prev[x - (size_t)bpp] : 0;
            uint8_t val = in[x];
            switch (ftype) {
            case 0: cur[x] = val; break;
            case 1: cur[x] = (uint8_t)(val + a); break;
            case 2: cur[x] = (uint8_t)(val + b); break;
            case 3: cur[x] = (uint8_t)(val + (((int)a + (int)b) >> 1)); break;
            case 4: cur[x] = (uint8_t)(val + paeth_pred(a, b, c)); break;
            default:
                fprintf(stderr, "[kitsu-png] WARN: Filtro PNG invalido (%u) en %s\n", (unsigned)ftype, path);
                free(recon);
                free(rgba);
                free(raw);
                return false;
            }
        }

        for (int x = 0; x < w; x++) {
            size_t si = (size_t)x * (size_t)bpp;
            size_t di = ((size_t)y * (size_t)w + (size_t)x) * 4;
            if (color_type == 6) {
                rgba[di + 0] = cur[si + 0];
                rgba[di + 1] = cur[si + 1];
                rgba[di + 2] = cur[si + 2];
                rgba[di + 3] = cur[si + 3];
            } else if (color_type == 2) {
                rgba[di + 0] = cur[si + 0];
                rgba[di + 1] = cur[si + 1];
                rgba[di + 2] = cur[si + 2];
                rgba[di + 3] = (has_trns_key && cur[si + 0] == trns_r &&
                                cur[si + 1] == trns_g && cur[si + 2] == trns_b) ? 0 : 255;
            } else if (color_type == 4) {
                rgba[di + 0] = cur[si + 0];
                rgba[di + 1] = cur[si + 0];
                rgba[di + 2] = cur[si + 0];
                rgba[di + 3] = cur[si + 1];
            } else if (color_type == 0) {
                rgba[di + 0] = cur[si];
                rgba[di + 1] = cur[si];
                rgba[di + 2] = cur[si];
                rgba[di + 3] = (has_trns_key && cur[si] == trns_r) ? 0 : 255;
            } else { /* color_type == 3 */
                uint8_t idx = cur[si];
                if (idx < palette_len) {
                    rgba[di + 0] = palette[idx][0];
                    rgba[di + 1] = palette[idx][1];
                    rgba[di + 2] = palette[idx][2];
                    rgba[di + 3] = pal_alpha[idx];
                } else {
                    rgba[di + 0] = 0;
                    rgba[di + 1] = 0;
                    rgba[di + 2] = 0;
                    rgba[di + 3] = 0;
                }
            }
        }
    }

    free(recon);
    free(raw);
    out->w = w;
    out->h = h;
    out->rgba = rgba;
    return true;
}

static inline uint32_t premul_argb(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    uint32_t pr = ((uint32_t)r * a + 127u) / 255u;
    uint32_t pg = ((uint32_t)g * a + 127u) / 255u;
    uint32_t pb = ((uint32_t)b * a + 127u) / 255u;
    return ((uint32_t)a << 24) | (pr << 16) | (pg << 8) | pb;
}

static void state_ring_color(kitsu_state_t st, uint8_t *r, uint8_t *g, uint8_t *b) {
    switch (st) {
    case STATE_IDLE:          *r = 139; *g = 92;  *b = 246; break;
    case STATE_MUSIC:         *r = 236; *g = 72;  *b = 153; break;
    case STATE_MUSIC_CODING:  *r = 236; *g = 72;  *b = 153; break;
    case STATE_VIDEO:         *r = 99;  *g = 102; *b = 241; break;
    case STATE_CODING:        *r = 16;  *g = 185; *b = 129; break;
    case STATE_TALKING:       *r = 6;   *g = 182; *b = 212; break;
    default:                  *r = 139; *g = 92;  *b = 246; break;
    }
}

static inline uint32_t bilerp_premul_argb(
    const uint8_t *p00, const uint8_t *p10,
    const uint8_t *p01, const uint8_t *p11,
    float wx, float wy
) {
    float w00 = (1.0f - wx) * (1.0f - wy);
    float w10 = wx * (1.0f - wy);
    float w01 = (1.0f - wx) * wy;
    float w11 = wx * wy;

    float a00 = (float)p00[3] / 255.0f;
    float a10 = (float)p10[3] / 255.0f;
    float a01 = (float)p01[3] / 255.0f;
    float a11 = (float)p11[3] / 255.0f;

    float fa = (float)p00[3] * w00 + (float)p10[3] * w10 + (float)p01[3] * w01 + (float)p11[3] * w11;
    float fr = (float)p00[0] * a00 * w00 + (float)p10[0] * a10 * w10 + (float)p01[0] * a01 * w01 + (float)p11[0] * a11 * w11;
    float fg = (float)p00[1] * a00 * w00 + (float)p10[1] * a10 * w10 + (float)p01[1] * a01 * w01 + (float)p11[1] * a11 * w11;
    float fb = (float)p00[2] * a00 * w00 + (float)p10[2] * a10 * w10 + (float)p01[2] * a01 * w01 + (float)p11[2] * a11 * w11;

    uint32_t ia = (uint32_t)lroundf(fa);
    uint32_t ir = (uint32_t)lroundf(fr);
    uint32_t ig = (uint32_t)lroundf(fg);
    uint32_t ib = (uint32_t)lroundf(fb);
    if (ia > 255u) ia = 255u;
    if (ir > ia) ir = ia;
    if (ig > ia) ig = ia;
    if (ib > ia) ib = ia;
    return (ia << 24) | (ir << 16) | (ig << 8) | ib;
}

static void scale_to_argb_frame(const raw_rgba_t *src, uint32_t *dst, int y_shift) {
    const int sz = KITSU_SPRITE_SIZE;
    for (int y = 0; y < sz; y++) {
        int sy_px = y - y_shift;
        if (sy_px < 0 || sy_px >= sz) {
            for (int x = 0; x < sz; x++) dst[y * sz + x] = 0;
            continue;
        }
        float fy = ((float)sy_px + 0.5f) * (float)src->h / (float)sz - 0.5f;
        int y0 = (int)floorf(fy);
        int y1 = y0 + 1;
        float wy = fy - (float)y0;
        if (y0 < 0) { y0 = 0; wy = 0.0f; }
        else if (y0 >= src->h) { y0 = src->h - 1; wy = 0.0f; }
        if (y1 >= src->h) y1 = src->h - 1;

        for (int x = 0; x < sz; x++) {
            float fx = ((float)x + 0.5f) * (float)src->w / (float)sz - 0.5f;
            int x0 = (int)floorf(fx);
            int x1 = x0 + 1;
            float wx = fx - (float)x0;
            if (x0 < 0) { x0 = 0; wx = 0.0f; }
            else if (x0 >= src->w) { x0 = src->w - 1; wx = 0.0f; }
            if (x1 >= src->w) x1 = src->w - 1;

            const uint8_t *p00 = src->rgba + ((size_t)y0 * (size_t)src->w + (size_t)x0) * 4;
            const uint8_t *p10 = src->rgba + ((size_t)y0 * (size_t)src->w + (size_t)x1) * 4;
            const uint8_t *p01 = src->rgba + ((size_t)y1 * (size_t)src->w + (size_t)x0) * 4;
            const uint8_t *p11 = src->rgba + ((size_t)y1 * (size_t)src->w + (size_t)x1) * 4;

            dst[y * sz + x] = bilerp_premul_argb(p00, p10, p01, p11, wx, wy);
        }
    }
}

static bool scale_subrect_aspect(
    const raw_rgba_t *src,
    int src_x, int src_y, int src_w, int src_h,
    int max_w, int max_h,
    kitsu_anim_frame_t *out
) {
    if (!src || !src->rgba || !out) return false;
    if (src_x < 0) src_x = 0;
    if (src_y < 0) src_y = 0;
    if (src_x + src_w > src->w) src_w = src->w - src_x;
    if (src_y + src_h > src->h) src_h = src->h - src_y;
    if (src_w <= 0 || src_h <= 0 || max_w <= 0 || max_h <= 0) return false;

    float sx_ratio = (float)max_w / (float)src_w;
    float sy_ratio = (float)max_h / (float)src_h;
    float scale = (sx_ratio < sy_ratio) ? sx_ratio : sy_ratio;

    int dw = (int)lroundf((float)src_w * scale);
    int dh = (int)lroundf((float)src_h * scale);
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    if (dw > max_w) dw = max_w;
    if (dh > max_h) dh = max_h;

    uint32_t *pixels = calloc((size_t)dw * (size_t)dh, sizeof(uint32_t));
    if (!pixels) return false;

    int max_x = src_x + src_w - 1;
    int max_y = src_y + src_h - 1;

    for (int y = 0; y < dh; y++) {
        float fy = (float)src_y + ((float)y + 0.5f) * (float)src_h / (float)dh - 0.5f;
        int y0 = (int)floorf(fy);
        int y1 = y0 + 1;
        float wy = fy - (float)y0;
        if (y0 < src_y) { y0 = src_y; wy = 0.0f; }
        else if (y0 > max_y) { y0 = max_y; wy = 0.0f; }
        if (y1 > max_y) y1 = max_y;

        for (int x = 0; x < dw; x++) {
            float fx = (float)src_x + ((float)x + 0.5f) * (float)src_w / (float)dw - 0.5f;
            int x0 = (int)floorf(fx);
            int x1 = x0 + 1;
            float wx = fx - (float)x0;
            if (x0 < src_x) { x0 = src_x; wx = 0.0f; }
            else if (x0 > max_x) { x0 = max_x; wx = 0.0f; }
            if (x1 > max_x) x1 = max_x;

            const uint8_t *p00 = src->rgba + ((size_t)y0 * (size_t)src->w + (size_t)x0) * 4;
            const uint8_t *p10 = src->rgba + ((size_t)y0 * (size_t)src->w + (size_t)x1) * 4;
            const uint8_t *p01 = src->rgba + ((size_t)y1 * (size_t)src->w + (size_t)x0) * 4;
            const uint8_t *p11 = src->rgba + ((size_t)y1 * (size_t)src->w + (size_t)x1) * 4;

            pixels[(size_t)y * (size_t)dw + (size_t)x] = bilerp_premul_argb(p00, p10, p01, p11, wx, wy);
        }
    }

    out->w = dw;
    out->h = dh;
    out->pixels = pixels;
    return true;
}

static void generate_procedural_frame_sized(uint32_t *dst, int sz, kitsu_state_t st, int frame_idx) {
    uint8_t rr, rg, rb;
    state_ring_color(st, &rr, &rg, &rb);
    float cx = (sz - 1) * 0.5f;
    float cy = (sz - 1) * 0.5f + (frame_idx ? -1.5f : 0.0f);
    float outer_r = sz * 0.44f;

    for (int y = 0; y < sz; y++) {
        for (int x = 0; x < sz; x++) {
            float dx = (float)x - cx;
            float dy = (float)y - cy;
            float d = sqrtf(dx * dx + dy * dy);
            if (d > outer_r + 2.0f) {
                dst[y * sz + x] = 0;
            } else if (d > outer_r - 3.5f) {
                float edge = 1.0f - fabsf(d - (outer_r - 1.0f)) / 3.0f;
                if (edge < 0.0f) edge = 0.0f;
                if (edge > 1.0f) edge = 1.0f;
                uint8_t a = (uint8_t)(edge * (frame_idx ? 255.0f : 210.0f));
                dst[y * sz + x] = premul_argb(rr, rg, rb, a);
            } else {
                dst[y * sz + x] = premul_argb(24, 26, 36, 245);
            }
        }
    }
}

static void generate_procedural_frame(uint32_t *dst, kitsu_state_t st, int frame_idx) {
    generate_procedural_frame_sized(dst, KITSU_SPRITE_SIZE, st, frame_idx);
}

static void blend_dot(uint32_t *buf, int sz, float cx, float cy, float rad, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    int x0 = (int)floorf(cx - rad - 1), x1 = (int)ceilf(cx + rad + 1);
    int y0 = (int)floorf(cy - rad - 1), y1 = (int)ceilf(cy + rad + 1);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= sz) x1 = sz - 1;
    if (y1 >= sz) y1 = sz - 1;

    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            float d = sqrtf(((float)x - cx) * ((float)x - cx) + ((float)y - cy) * ((float)y - cy));
            if (d <= rad + 0.8f) {
                float cov = (d <= rad - 0.5f) ? 1.0f : (rad + 0.8f - d) / 1.3f;
                if (cov < 0.0f) cov = 0.0f;
                uint32_t sa = (uint32_t)((float)a * cov);
                uint32_t inv = 255u - sa;
                uint32_t dst_px = buf[y * sz + x];
                uint32_t da = (dst_px >> 24) & 0xFF;
                uint32_t dr = (dst_px >> 16) & 0xFF;
                uint32_t dg = (dst_px >> 8) & 0xFF;
                uint32_t db = dst_px & 0xFF;
                uint32_t sr = (r * sa + 127u) / 255u;
                uint32_t sg = (g * sa + 127u) / 255u;
                uint32_t sb = (b * sa + 127u) / 255u;
                uint32_t na = sa + (da * inv + 127u) / 255u;
                uint32_t nr = sr + (dr * inv + 127u) / 255u;
                uint32_t ng = sg + (dg * inv + 127u) / 255u;
                uint32_t nb = sb + (db * inv + 127u) / 255u;
                if (na > 255) na = 255;
                if (nr > 255) nr = 255;
                if (ng > 255) ng = 255;
                if (nb > 255) nb = 255;
                buf[y * sz + x] = (na << 24) | (nr << 16) | (ng << 8) | nb;
            }
        }
    }
}

static void decorate_frame_overlay(uint32_t *buf, kitsu_state_t st, int frame_idx) {
    const int sz = KITSU_SPRITE_SIZE;
    uint8_t rr, rg, rb;
    state_ring_color(st, &rr, &rg, &rb);

    /* Subtle 2-FPS ring accent pulse on frame 1 */
    if (frame_idx == 1) {
        float cx = (sz - 1) * 0.5f;
        float cy = (sz - 1) * 0.5f - 2.0f;
        float r_ring = sz * 0.435f;
        for (int y = 0; y < sz; y++) {
            for (int x = 0; x < sz; x++) {
                float d = sqrtf(((float)x - cx) * ((float)x - cx) + ((float)y - cy) * ((float)y - cy));
                if (fabsf(d - r_ring) <= 1.6f) {
                    uint32_t dst_px = buf[y * sz + x];
                    uint32_t da = (dst_px >> 24) & 0xFF;
                    if (da > 20) {
                        uint32_t sa = 95u;
                        uint32_t inv = 255u - sa;
                        uint32_t dr = (dst_px >> 16) & 0xFFu;
                        uint32_t dg = (dst_px >> 8) & 0xFFu;
                        uint32_t db = dst_px & 0xFFu;
                        uint32_t pr = ((uint32_t)rr * da + 127u) / 255u;
                        uint32_t pg = ((uint32_t)rg * da + 127u) / 255u;
                        uint32_t pb = ((uint32_t)rb * da + 127u) / 255u;
                        uint32_t nr = (pr * sa + dr * inv + 127u) / 255u;
                        uint32_t ng = (pg * sa + dg * inv + 127u) / 255u;
                        uint32_t nb = (pb * sa + db * inv + 127u) / 255u;
                        if (nr > da) nr = da;
                        if (ng > da) ng = da;
                        if (nb > da) nb = da;
                        buf[y * sz + x] = (da << 24) | (nr << 16) | (ng << 8) | nb;
                    }
                }
            }
        }
    }

    /* Animated 2-FPS badge indicator in bottom-left of sprite */
    if (st == STATE_MUSIC || st == STATE_MUSIC_CODING) {
        float h1 = frame_idx ? 9.0f : 5.0f;
        float h2 = frame_idx ? 5.0f : 10.0f;
        float h3 = frame_idx ? 11.0f : 6.0f;
        float hs[3] = {h1, h2, h3};
        for (int i = 0; i < 3; i++) {
            float bx = 17.0f + (float)i * 6.0f;
            for (float dy = 0.0f; dy < hs[i]; dy += 1.5f) {
                blend_dot(buf, sz, bx, (float)sz - 12.0f - dy, 1.8f, rr, rg, rb, 235);
            }
        }
    } else if (st == STATE_TALKING) {
        float r0 = frame_idx ? 4.2f : 2.8f;
        blend_dot(buf, sz, 20.0f, (float)sz - 18.0f, r0, rr, rg, rb, 230);
        blend_dot(buf, sz, 30.0f, (float)sz - 18.0f, frame_idx ? 2.5f : 4.0f, rr, rg, rb, 210);
    }
}

void sprites_load_all(kitsu_sprites_t *sp, const char *base_dir) {
    const char *names[STATE_COUNT] = {
        "idle", "music", "video", "coding", "music_coding",
        "collab_laptop", "collab_phone", "collab_book",
        "dragged", "falling", "walking", "talking"
    };
    const char *state_pngs[STATE_COUNT] = {
        "4_static", "1_music", "2_video", "7_coding", "6_music_coding",
        "5_1_collab_laptop", "5_2_collab_phone", "5_3_collab_book",
        "dragged", "falling", "walking", "4_2_static_talking"
    };
    const char *alt_names[STATE_COUNT] = {
        "idle", "music", "hover", "grammar", "music",
        "idle", "hover", "idle",
        "hover", "hover", "idle", "chatting"
    };
    const char *dir = (base_dir && base_dir[0]) ? base_dir : ".";

    for (int s = 0; s < STATE_COUNT; s++) {
        raw_rgba_t raw0 = {0}, raw1 = {0};
        char path[512];
        bool ok0 = false, ok1 = false;

        for (int c = 0; c < 6 && !ok0; c++) {
            switch (c) {
            case 0: snprintf(path, sizeof(path), "%s/assets/sprites/%s_0.png", dir, names[s]); break;
            case 1: snprintf(path, sizeof(path), "%s/assets/sprites/%s.png", dir, names[s]); break;
            case 2: snprintf(path, sizeof(path), "%s/assets/states/%s.png", dir, state_pngs[s]); break;
            case 3: snprintf(path, sizeof(path), "%s/assets/sprites/%s.png", dir, alt_names[s]); break;
            case 4: snprintf(path, sizeof(path), "%s/themes/navi_lain/assets/sprites/%s.png", dir, alt_names[s]); break;
            default: snprintf(path, sizeof(path), "%s/assets/sprites/idle.png", dir); break;
            }
            ok0 = load_png_rgba(path, &raw0);
        }

        snprintf(path, sizeof(path), "%s/assets/sprites/%s_1.png", dir, names[s]);
        ok1 = load_png_rgba(path, &raw1);

        if (ok0) {
            scale_to_argb_frame(&raw0, sp->frames[s][0], 0);
            if (ok1) {
                scale_to_argb_frame(&raw1, sp->frames[s][1], 0);
            } else {
                scale_to_argb_frame(&raw0, sp->frames[s][1], -2);
                decorate_frame_overlay(sp->frames[s][1], (kitsu_state_t)s, 1);
            }
            decorate_frame_overlay(sp->frames[s][0], (kitsu_state_t)s, 0);
        } else {
            generate_procedural_frame(sp->frames[s][0], (kitsu_state_t)s, 0);
            generate_procedural_frame(sp->frames[s][1], (kitsu_state_t)s, 1);
            decorate_frame_overlay(sp->frames[s][0], (kitsu_state_t)s, 0);
            decorate_frame_overlay(sp->frames[s][1], (kitsu_state_t)s, 1);
        }

        free(raw0.rgba);
        free(raw1.rgba);
    }
}

static void load_anim_meta(const char *assistant_dir, int default_max_h, assistant_anim_meta_t *meta) {
    meta->duration_ms[STATE_IDLE]          = 450;
    meta->duration_ms[STATE_MUSIC]         = 180;
    meta->duration_ms[STATE_VIDEO]         = 300;
    meta->duration_ms[STATE_CODING]        = 220;
    meta->duration_ms[STATE_MUSIC_CODING]  = 180;
    meta->duration_ms[STATE_COLLAB_LAPTOP] = 350;
    meta->duration_ms[STATE_COLLAB_PHONE]  = 350;
    meta->duration_ms[STATE_COLLAB_BOOK]   = 450;
    meta->duration_ms[STATE_DRAGGED]       = 140;
    meta->duration_ms[STATE_FALLING]       = 100;
    meta->duration_ms[STATE_WALKING]       = 120;
    meta->duration_ms[STATE_TALKING]       = 140;
    for (int s = 0; s < STATE_COUNT; s++) {
        meta->sheet_frames[s] = 0;
    }
    meta->max_height = clamp_int(default_max_h, 96, 260);
    meta->fps = 0;

    if (!assistant_dir || !assistant_dir[0]) return;

    char json_path[544];
    snprintf(json_path, sizeof(json_path), "%s/anim.json", assistant_dir);
    FILE *f = fopen(json_path, "rb");
    if (!f) return;

    char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';

    const char *ms_keys[STATE_COUNT] = {
        "idle_static_ms", "music_ms", "video_ms", "coding_ms", "music_coding_ms",
        "collab_laptop_ms", "collab_phone_ms", "collab_book_ms",
        "dragged_ms", "falling_ms", "walking_ms", "talking_ms"
    };
    const char *fr_keys[STATE_COUNT] = {
        "idle_static_frames", "music_frames", "video_frames", "coding_frames", "music_coding_frames",
        "collab_laptop_frames", "collab_phone_frames", "collab_book_frames",
        "dragged_frames", "falling_frames", "walking_frames", "talking_frames"
    };
    for (int s = 0; s < STATE_COUNT; s++) {
        int val = 0;
        if (json_extract_int(buf, ms_keys[s], &val)) {
            meta->duration_ms[s] = (uint32_t)clamp_int(val, 40, 2000);
        }
        if (json_extract_int(buf, fr_keys[s], &val) && val > 1) {
            meta->sheet_frames[s] = clamp_int(val, 2, KITSU_MAX_ANIM_FRAMES);
        }
    }

    int mh = 0;
    if (json_extract_int(buf, "max_height", &mh)) {
        meta->max_height = clamp_int(mh, 96, 260);
    }

    int anim_fps = 0;
    if (json_extract_int(buf, "fps", &anim_fps) && anim_fps > 0) {
        meta->fps = clamp_int(anim_fps, 5, 60);
    }
}

static int try_load_numbered_pattern(
    const char *dir,
    bool subdir,
    const char *name,
    int start_idx,
    int max_w,
    int max_h,
    kitsu_anim_seq_t *seq
) {
    int loaded = 0;
    char path[768];
    for (int i = 0; i < KITSU_MAX_ANIM_FRAMES; i++) {
        if (subdir) {
            snprintf(path, sizeof(path), "%s/%s/%d.png", dir, name, start_idx + i);
        } else {
            snprintf(path, sizeof(path), "%s/%s_%d.png", dir, name, start_idx + i);
        }
        raw_rgba_t raw = {0};
        if (!load_png_rgba(path, &raw)) {
            break;
        }
        bool ok = scale_subrect_aspect(&raw, 0, 0, raw.w, raw.h, max_w, max_h, &seq->frames[loaded]);
        free(raw.rgba);
        if (ok) {
            loaded++;
        } else {
            break;
        }
    }
    return loaded;
}

static int try_load_spritesheet(
    const char *dir,
    const char *name,
    int hint_frames,
    int max_w,
    int max_h,
    kitsu_anim_seq_t *seq
) {
    const char *suffixes[2] = {"sheet", "strip"};
    char path[768];

    for (int si = 0; si < 2; si++) {
        snprintf(path, sizeof(path), "%.511s/%s_%s.png", dir, name, suffixes[si]);
        raw_rgba_t raw = {0};
        if (!load_png_rgba(path, &raw)) continue;

        int nframes = hint_frames;
        if (nframes <= 1) {
            if (raw.w > raw.h && raw.h > 0) {
                nframes = raw.w / raw.h;
            } else {
                nframes = 1;
            }
        }
        if (nframes < 1) nframes = 1;
        if (nframes > KITSU_MAX_ANIM_FRAMES) nframes = KITSU_MAX_ANIM_FRAMES;

        int fw = raw.w / nframes;
        if (fw < 1) {
            nframes = 1;
            fw = raw.w;
        }

        int loaded = 0;
        for (int i = 0; i < nframes; i++) {
            int sx = i * fw;
            int sw = (i == nframes - 1) ? (raw.w - sx) : fw;
            if (scale_subrect_aspect(&raw, sx, 0, sw, raw.h, max_w, max_h, &seq->frames[loaded])) {
                loaded++;
            }
        }
        free(raw.rgba);
        if (loaded > 0) return loaded;
    }
    return 0;
}

static int load_assistant_state_from_dir(
    const char *dir,
    const char *name,
    const char *alt_name,
    int hint_frames,
    int max_w,
    int max_h,
    kitsu_anim_seq_t *seq
) {
    if (!dir || !dir[0]) return 0;

    const char *names_to_try[2] = {name, (alt_name && strcmp(alt_name, name) != 0) ? alt_name : NULL};

    /* Caso A: secuencia numerada (<name>_0.png, <name>_1.png, <name>/0.png, etc.) */
    for (int ni = 0; ni < 2; ni++) {
        const char *nm = names_to_try[ni];
        if (!nm) continue;
        int n = try_load_numbered_pattern(dir, false, nm, 0, max_w, max_h, seq);
        if (n > 0) return n;
        n = try_load_numbered_pattern(dir, false, nm, 1, max_w, max_h, seq);
        if (n > 0) return n;
        n = try_load_numbered_pattern(dir, true, nm, 0, max_w, max_h, seq);
        if (n > 0) return n;
        n = try_load_numbered_pattern(dir, true, nm, 1, max_w, max_h, seq);
        if (n > 0) return n;
    }

    /* Caso B: spritesheet horizontal (<name>_sheet.png / <name>_strip.png) */
    for (int ni = 0; ni < 2; ni++) {
        const char *nm = names_to_try[ni];
        if (!nm) continue;
        int n = try_load_spritesheet(dir, nm, hint_frames, max_w, max_h, seq);
        if (n > 0) return n;
    }

    /* Caso C: PNG estático por estado */
    for (int ni = 0; ni < 2; ni++) {
        const char *nm = names_to_try[ni];
        if (!nm) continue;
        char path[768];
        snprintf(path, sizeof(path), "%.511s/%s.png", dir, nm);
        raw_rgba_t raw = {0};
        if (load_png_rgba(path, &raw)) {
            bool ok = scale_subrect_aspect(&raw, 0, 0, raw.w, raw.h, max_w, max_h, &seq->frames[0]);
            free(raw.rgba);
            if (ok) return 1;
        }
    }

    return 0;
}

static void resolve_assistant_dirs(
    const char *base_dir,
    const kitsu_config_t *cfg,
    char dirs[7][512],
    int *out_count,
    char *primary_out,
    size_t primary_cap
) {
    char user_states[512] = "";
    char user_dir[512] = "";
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    if (xdg && xdg[0]) {
        snprintf(user_states, sizeof(user_states), "%.480s/kitsu/states", xdg);
        snprintf(user_dir, sizeof(user_dir), "%.480s/kitsu-widget/assistant", xdg);
    } else if (home && home[0]) {
        snprintf(user_states, sizeof(user_states), "%.480s/.config/kitsu/states", home);
        snprintf(user_dir, sizeof(user_dir), "%.480s/.config/kitsu-widget/assistant", home);
    }

    char repo_states[512];
    char repo_dir[512];
    snprintf(repo_states, sizeof(repo_states), "%.490s/assets/states", base_dir);
    snprintf(repo_dir, sizeof(repo_dir), "%.490s/assets/assistant", base_dir);

    const char *env_states = getenv("KITSU_STATES_DIR");
    const char *env_dir = getenv("KITSU_ASSISTANT_DIR");
    const char *cfg_dir = (cfg && cfg->assistant_dir[0]) ? cfg->assistant_dir : NULL;
    const char *raw_cands[7] = {
        (env_states && env_states[0]) ? env_states : NULL,
        (env_dir && env_dir[0]) ? env_dir : NULL,
        cfg_dir,
        repo_states,
        user_states[0] ? user_states : NULL,
        user_dir[0] ? user_dir : NULL,
        repo_dir
    };

    int cnt = 0;
    for (int i = 0; i < 7; i++) {
        if (!raw_cands[i] || !raw_cands[i][0]) continue;
        bool dup = false;
        for (int j = 0; j < cnt; j++) {
            if (strcmp(dirs[j], raw_cands[i]) == 0) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            snprintf(dirs[cnt], 512, "%.511s", raw_cands[i]);
            cnt++;
        }
    }
    *out_count = cnt;

    primary_out[0] = '\0';
    for (int i = 0; i < cnt; i++) {
        if (is_dir_exists(dirs[i])) {
            snprintf(primary_out, primary_cap, "%.*s", (int)(primary_cap - 1), dirs[i]);
            return;
        }
    }
    if (cnt > 0) {
        snprintf(primary_out, primary_cap, "%.*s", (int)(primary_cap - 1), dirs[0]);
    }
}

void assets_destroy(kitsu_assets_t *assets) {
    if (!assets) return;
    for (int s = 0; s < STATE_COUNT; s++) {
        for (int i = 0; i < KITSU_MAX_ANIM_FRAMES; i++) {
            free(assets->assistant[s].frames[i].pixels);
            assets->assistant[s].frames[i].pixels = NULL;
            assets->assistant[s].frames[i].w = 0;
            assets->assistant[s].frames[i].h = 0;
        }
        assets->assistant[s].frame_count = 0;
        assets->assistant[s].has_custom_frames = false;
        free(assets->assistant_blinks[s].pixels);
        assets->assistant_blinks[s].pixels = NULL;
        assets->assistant_blinks[s].w = 0;
        assets->assistant_blinks[s].h = 0;
        assets->has_state_blink[s] = false;
        free(assets->assistant_talkings[s].pixels);
        assets->assistant_talkings[s].pixels = NULL;
        assets->assistant_talkings[s].w = 0;
        assets->assistant_talkings[s].h = 0;
        assets->has_state_talking[s] = false;
    }
    free(assets->assistant_blink.pixels);
    assets->assistant_blink.pixels = NULL;
    assets->assistant_blink.w = 0;
    assets->assistant_blink.h = 0;
    assets->has_blink = false;
    assets->assistant_source_dir[0] = '\0';
    assets->assistant_anim_fps = 0;
}

static bool load_named_frame_from_dirs(
    char cand_dirs[7][512], int cand_count,
    const char *n1, const char *n2,
    int max_w, int max_h,
    kitsu_anim_frame_t *out
) {
    const char *names[2] = { n1, n2 };
    for (int ci = 0; ci < cand_count; ci++) {
        if (!is_dir_exists(cand_dirs[ci])) continue;
        for (int ni = 0; ni < 2; ni++) {
            if (!names[ni] || !names[ni][0]) continue;
            char path[768];
            snprintf(path, sizeof(path), "%.511s/%s.png", cand_dirs[ci], names[ni]);
            raw_rgba_t raw = {0};
            if (load_png_rgba(path, &raw)) {
                bool ok = scale_subrect_aspect(&raw, 0, 0, raw.w, raw.h, max_w, max_h, out);
                free(raw.rgba);
                if (ok) return true;
            }
        }
    }
    return false;
}

void assets_load_all(kitsu_assets_t *assets, const char *base_dir, const kitsu_config_t *cfg) {
    if (!assets) return;
    const char *dir = (base_dir && base_dir[0]) ? base_dir : ".";

    sprites_load_all(&assets->widget, dir);

    char cand_dirs[7][512];
    int cand_count = 0;
    char primary_dir[512];
    resolve_assistant_dirs(dir, cfg, cand_dirs, &cand_count, primary_dir, sizeof(primary_dir));
    snprintf(assets->assistant_source_dir, sizeof(assets->assistant_source_dir), "%s", primary_dir);

    int default_max_h = (cfg && cfg->assistant_max_h > 0) ? cfg->assistant_max_h : 220;
    assistant_anim_meta_t meta;
    load_anim_meta(primary_dir, default_max_h, &meta);
    assets->assistant_anim_fps = meta.fps;

    int max_w = KITSU_ASSISTANT_MAX_W;
    int max_h = meta.max_height;
    if (max_h > KITSU_ASSISTANT_MAX_H) max_h = KITSU_ASSISTANT_MAX_H;

    const char *names[STATE_COUNT] = {
        "4_static", "1_music", "2_video", "7_coding", "6_music_coding",
        "5_1_collab_laptop", "5_2_collab_phone", "5_3_collab_book",
        "dragged", "falling", "walking", "4_2_static_talking"
    };
    const char *alt_names[STATE_COUNT] = {
        "idle", "music", "video", "coding", "music_coding",
        "collab_laptop", "collab_phone", "collab_book",
        "drag", "fall", "walk", "talking"
    };
    const char *blink_names1[STATE_COUNT] = {
        "4_1_static_blink", "1_1_music_blink", "2_1_video_blink", "7_1_coding_blink", "6_1_music_coding_blink",
        NULL, NULL, NULL, NULL, NULL, NULL, NULL
    };
    const char *blink_names2[STATE_COUNT] = {
        "idle_blink", "music_blink", "video_blink", "coding_blink", "music_coding_blink",
        NULL, NULL, NULL, NULL, NULL, NULL, NULL
    };
    const char *talk_names1[STATE_COUNT] = {
        "4_2_static_talking", "1_2_music_talking", "2_2_video_talking",
        "7_2_coding_talking", "6_2_music_coding_talking",
        "4_2_static_talking", "4_2_static_talking", "4_2_static_talking",
        NULL, NULL, NULL, "4_2_static_talking"
    };
    const char *talk_names2[STATE_COUNT] = {
        "talking", "music_talking", "video_talking",
        "coding_talking", "music_coding_talking",
        "talking", "talking", "talking",
        NULL, NULL, NULL, "chatting"
    };

    for (int s = 0; s < STATE_COUNT; s++) {
        kitsu_anim_seq_t *seq = &assets->assistant[s];
        seq->frame_duration_ms = meta.duration_ms[s];
        seq->frame_count = 0;
        seq->has_custom_frames = false;

        int loaded = 0;
        for (int ci = 0; ci < cand_count && loaded == 0; ci++) {
            if (!is_dir_exists(cand_dirs[ci])) continue;
            loaded = load_assistant_state_from_dir(
                cand_dirs[ci], names[s], alt_names[s],
                meta.sheet_frames[s], max_w, max_h, seq
            );
        }

        /* Caso D: fallbacks seguros con alpha transparente */
        if (loaded == 0) {
            char fb_dirs[5][512];
            int fb_cnt = 0;
            if (primary_dir[0] && is_dir_exists(primary_dir)) {
                snprintf(fb_dirs[fb_cnt++], 512, "%.511s", primary_dir);
            }
            snprintf(fb_dirs[fb_cnt++], 512, "%.490s/assets/assistant", dir);
            snprintf(fb_dirs[fb_cnt++], 512, "%.470s/themes/navi_lain/assets/sprites", dir);
            snprintf(fb_dirs[fb_cnt++], 512, "%.485s/assets/sprites", dir);

            for (int fi = 0; fi < fb_cnt && loaded == 0; fi++) {
                char path[768];
                const char *tries[4] = {names[s], alt_names[s], "4_static", "idle"};
                for (int ti = 0; ti < 4 && loaded == 0; ti++) {
                    snprintf(path, sizeof(path), "%.511s/%s.png", fb_dirs[fi], tries[ti]);
                    raw_rgba_t raw = {0};
                    if (load_png_rgba(path, &raw)) {
                        if (scale_subrect_aspect(&raw, 0, 0, raw.w, raw.h, max_w, max_h, &seq->frames[0])) {
                            loaded = 1;
                        }
                        free(raw.rgba);
                    }
                }
            }
        }

        if (loaded == 0) {
            int p_sz = clamp_int(max_h, 96, KITSU_ASSISTANT_MAX_W);
            uint32_t *pix = calloc((size_t)p_sz * (size_t)p_sz, sizeof(uint32_t));
            if (pix) {
                generate_procedural_frame_sized(pix, p_sz, (kitsu_state_t)s, 0);
                seq->frames[0].w = p_sz;
                seq->frames[0].h = p_sz;
                seq->frames[0].pixels = pix;
                loaded = 1;
            }
        }

        seq->frame_count = loaded;
        seq->has_custom_frames = (loaded > 1);

        assets->has_state_blink[s] = false;
        if (blink_names1[s] || blink_names2[s]) {
            assets->has_state_blink[s] = load_named_frame_from_dirs(
                cand_dirs, cand_count, blink_names1[s], blink_names2[s],
                max_w, max_h, &assets->assistant_blinks[s]
            );
        }

        assets->has_state_talking[s] = false;
        if (talk_names1[s] || talk_names2[s]) {
            assets->has_state_talking[s] = load_named_frame_from_dirs(
                cand_dirs, cand_count, talk_names1[s], talk_names2[s],
                max_w, max_h, &assets->assistant_talkings[s]
            );
        }
    }

    /* Parpadeo global opcional (4_1_static_blink.png / idle_blink.png / blink.png) */
    assets->has_blink = load_named_frame_from_dirs(
        cand_dirs, cand_count, "4_1_static_blink", "idle_blink",
        max_w, max_h, &assets->assistant_blink
    );
    if (!assets->has_blink) {
        assets->has_blink = load_named_frame_from_dirs(
            cand_dirs, cand_count, "blink", NULL,
            max_w, max_h, &assets->assistant_blink
        );
    }

    fprintf(stderr,
            "[kitsu-assets] Asistente (%s: idle=%d music=%d video=%d code=%d mc=%d drag=%d fall=%d walk=%d blink=%d)\n",
            assets->assistant_source_dir,
            assets->assistant[STATE_IDLE].frame_count,
            assets->assistant[STATE_MUSIC].frame_count,
            assets->assistant[STATE_VIDEO].frame_count,
            assets->assistant[STATE_CODING].frame_count,
            assets->assistant[STATE_MUSIC_CODING].frame_count,
            assets->assistant[STATE_DRAGGED].frame_count,
            assets->assistant[STATE_FALLING].frame_count,
            assets->assistant[STATE_WALKING].frame_count,
            assets->has_blink ? 1 : 0);
}
