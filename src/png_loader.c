#include "kitsu.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

typedef struct {
    int w;
    int h;
    uint8_t *rgba; /* non-premultiplied RGBA32 */
} raw_rgba_t;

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

static bool load_png_rgba(const char *path, raw_rgba_t *out) {
    memset(out, 0, sizeof(*out));
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return false; }
    long fsz = ftell(f);
    if (fsz <= 32 || fsz > 16 * 1024 * 1024) { fclose(f); return false; }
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
        free(file_buf);
        return false;
    }

    int w = 0, h = 0, bpp = 0, color_type = 0;
    uint8_t *idat = NULL;
    size_t idat_len = 0, idat_cap = 0;
    bool ihdr_seen = false;

    size_t pos = 8;
    while (pos + 12 <= (size_t)fsz) {
        uint32_t len = read_be32(file_buf + pos);
        const uint8_t *type = file_buf + pos + 4;
        if (pos + 12 + (size_t)len > (size_t)fsz) break;
        const uint8_t *data = file_buf + pos + 8;

        if (memcmp(type, "IHDR", 4) == 0 && len >= 13) {
            w = (int)read_be32(data);
            h = (int)read_be32(data + 4);
            uint8_t bit_depth = data[8];
            color_type = data[9];
            uint8_t comp = data[10], filt = data[11], inter = data[12];
            if (w <= 0 || h <= 0 || w > 2048 || h > 2048 ||
                bit_depth != 8 || comp != 0 || filt != 0 || inter != 0 ||
                (color_type != 2 && color_type != 6)) {
                free(idat);
                free(file_buf);
                return false;
            }
            bpp = (color_type == 6) ? 4 : 3;
            ihdr_seen = true;
        } else if (memcmp(type, "IDAT", 4) == 0 && len > 0) {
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

    if (!ihdr_seen || !idat || idat_len == 0) {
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
            default: cur[x] = val; break;
            }
        }

        for (int x = 0; x < w; x++) {
            size_t si = (size_t)x * (size_t)bpp;
            size_t di = ((size_t)y * (size_t)w + (size_t)x) * 4;
            rgba[di + 0] = cur[si + 0];
            rgba[di + 1] = cur[si + 1];
            rgba[di + 2] = cur[si + 2];
            rgba[di + 3] = (bpp == 4) ? cur[si + 3] : 255;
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
    case STATE_IDLE:     *r = 139; *g = 92;  *b = 246; break;
    case STATE_MUSIC:    *r = 236; *g = 72;  *b = 153; break;
    case STATE_THINKING: *r = 245; *g = 158; *b = 11;  break;
    case STATE_TALKING:  *r = 6;   *g = 182; *b = 212; break;
    default:             *r = 139; *g = 92;  *b = 246; break;
    }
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
        if (y0 < 0) y0 = 0;
        if (y1 >= src->h) y1 = src->h - 1;

        for (int x = 0; x < sz; x++) {
            float fx = ((float)x + 0.5f) * (float)src->w / (float)sz - 0.5f;
            int x0 = (int)floorf(fx);
            int x1 = x0 + 1;
            float wx = fx - (float)x0;
            if (x0 < 0) x0 = 0;
            if (x1 >= src->w) x1 = src->w - 1;

            const uint8_t *p00 = src->rgba + ((size_t)y0 * (size_t)src->w + (size_t)x0) * 4;
            const uint8_t *p10 = src->rgba + ((size_t)y0 * (size_t)src->w + (size_t)x1) * 4;
            const uint8_t *p01 = src->rgba + ((size_t)y1 * (size_t)src->w + (size_t)x0) * 4;
            const uint8_t *p11 = src->rgba + ((size_t)y1 * (size_t)src->w + (size_t)x1) * 4;

            float w00 = (1.0f - wx) * (1.0f - wy);
            float w10 = wx * (1.0f - wy);
            float w01 = (1.0f - wx) * wy;
            float w11 = wx * wy;

            uint8_t r = (uint8_t)(p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11);
            uint8_t g = (uint8_t)(p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11);
            uint8_t b = (uint8_t)(p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11);
            uint8_t a = (uint8_t)(p00[3] * w00 + p10[3] * w10 + p01[3] * w01 + p11[3] * w11);

            dst[y * sz + x] = premul_argb(r, g, b, a);
        }
    }
}

static void generate_procedural_frame(uint32_t *dst, kitsu_state_t st, int frame_idx) {
    const int sz = KITSU_SPRITE_SIZE;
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
                        uint32_t sa = 95;
                        uint32_t inv = 255u - sa;
                        uint32_t dr = (dst_px >> 16) & 0xFF;
                        uint32_t dg = (dst_px >> 8) & 0xFF;
                        uint32_t db = dst_px & 0xFF;
                        uint32_t nr = (rr * sa + dr * inv) / 255u;
                        uint32_t ng = (rg * sa + dg * inv) / 255u;
                        uint32_t nb = (rb * sa + db * inv) / 255u;
                        buf[y * sz + x] = (da << 24) | (nr << 16) | (ng << 8) | nb;
                    }
                }
            }
        }
    }

    /* Animated 2-FPS badge indicator in bottom-left of sprite */
    if (st == STATE_THINKING) {
        for (int i = 0; i < 3; i++) {
            float bx = 18.0f + (float)i * 8.0f;
            float by = (float)sz - 16.0f + ((frame_idx == (i % 2)) ? -2.5f : 0.0f);
            uint8_t a = (frame_idx == (i % 2)) ? 245 : 140;
            blend_dot(buf, sz, bx, by, 2.7f, rr, rg, rb, a);
        }
    } else if (st == STATE_MUSIC) {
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
    const char *names[STATE_COUNT] = {"idle", "music", "thinking", "talking"};
    const char *alt_names[STATE_COUNT] = {"idle", "music", "thinking", "chatting"};
    const char *dir = (base_dir && base_dir[0]) ? base_dir : ".";

    for (int s = 0; s < STATE_COUNT; s++) {
        raw_rgba_t raw0 = {0}, raw1 = {0};
        char path[512];
        bool ok0 = false, ok1 = false;

        const char *cands0[4] = {
            "%s/assets/sprites/%s_0.png",
            "%s/themes/navi_lain/assets/sprites/%s.png",
            "%s/assets/sprites/%s.png",
            "%s/assets/sprites/idle.png"
        };
        for (int c = 0; c < 4 && !ok0; c++) {
            const char *nm = (c == 0) ? names[s] : alt_names[s];
            if (c == 3) {
                snprintf(path, sizeof(path), cands0[c], dir);
            } else {
                snprintf(path, sizeof(path), cands0[c], dir, nm);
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
