#include "kitsu.h"
#include "font_es.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline uint32_t premul(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    uint32_t pr = ((uint32_t)r * a + 127u) / 255u;
    uint32_t pg = ((uint32_t)g * a + 127u) / 255u;
    uint32_t pb = ((uint32_t)b * a + 127u) / 255u;
    return ((uint32_t)a << 24) | (pr << 16) | (pg << 8) | pb;
}

static inline void blend_pixel(uint32_t *dst, uint32_t src) {
    uint32_t sa = (src >> 24) & 0xFF;
    if (sa == 0) return;
    if (sa == 255) {
        *dst = src;
        return;
    }
    uint32_t inv = 255u - sa;
    uint32_t d = *dst;
    uint32_t da = (d >> 24) & 0xFF;
    uint32_t dr = (d >> 16) & 0xFF;
    uint32_t dg = (d >> 8) & 0xFF;
    uint32_t db = d & 0xFF;

    uint32_t sr = (src >> 16) & 0xFF;
    uint32_t sg = (src >> 8) & 0xFF;
    uint32_t sb = src & 0xFF;

    uint32_t na = sa + (da * inv + 127u) / 255u;
    uint32_t nr = sr + (dr * inv + 127u) / 255u;
    uint32_t ng = sg + (dg * inv + 127u) / 255u;
    uint32_t nb = sb + (db * inv + 127u) / 255u;
    if (na > 255) na = 255;
    if (nr > 255) nr = 255;
    if (ng > 255) ng = 255;
    if (nb > 255) nb = 255;
    *dst = (na << 24) | (nr << 16) | (ng << 8) | nb;
}

static void state_accent(kitsu_state_t st, uint8_t *r, uint8_t *g, uint8_t *b) {
    switch (st) {
    case STATE_MUSIC:    *r = 236; *g = 93;  *b = 163; break;
    case STATE_THINKING: *r = 245; *g = 158; *b = 11;  break;
    case STATE_TALKING:  *r = 56;  *g = 189; *b = 248; break;
    default:             *r = 139; *g = 92;  *b = 246; break;
    }
}

static float sd_rounded_box(float px, float py, float cx, float cy, float hx, float hy, float rad) {
    float dx = fabsf(px - cx) - (hx - rad);
    float dy = fabsf(py - cy) - (hy - rad);
    float ox = dx > 0.0f ? dx : 0.0f;
    float oy = dy > 0.0f ? dy : 0.0f;
    float inside = dx > dy ? dx : dy;
    if (inside > 0.0f) inside = 0.0f;
    return sqrtf(ox * ox + oy * oy) + inside - rad;
}

static void draw_rounded_bubble(
    uint32_t *buf, int sw, int sh,
    int x, int y, int w, int h, int rad,
    uint8_t br, uint8_t bg, uint8_t bb
) {
    float cx = (float)x + (float)w * 0.5f;
    float cy = (float)y + (float)h * 0.5f;
    float hx = (float)w * 0.5f;
    float hy = (float)h * 0.5f;

    int x0 = x - 2, x1 = x + w + 12;
    int y0 = y - 2, y1 = y + h + 4;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= sw) x1 = sw - 1;
    if (y1 >= sh) y1 = sh - 1;

    for (int py = y0; py <= y1; py++) {
        for (int px = x0; px <= x1; px++) {
            float d = sd_rounded_box((float)px + 0.5f, (float)py + 0.5f, cx, cy, hx, hy, (float)rad);
            if (d <= 0.5f) {
                if (d >= -1.6f) {
                    float edge_a = (d <= -0.5f) ? 1.0f : (0.5f - d);
                    if (edge_a < 0.0f) edge_a = 0.0f;
                    uint8_t a = (uint8_t)(edge_a * 220.0f);
                    blend_pixel(&buf[py * sw + px], premul(br, bg, bb, a));
                } else {
                    blend_pixel(&buf[py * sw + px], premul(22, 24, 34, 240));
                }
            } else if (d <= 2.8f) {
                float sa = (1.0f - (d - 0.5f) / 2.3f) * 70.0f;
                if (sa > 0.0f) {
                    blend_pixel(&buf[py * sw + px], premul(0, 0, 0, (uint8_t)sa));
                }
            }
        }
    }

    /* Small pointer triangle on the right pointing towards sprite */
    int tail_y = y + h / 2;
    int tail_x = x + w - 1;
    for (int dy = -6; dy <= 6; dy++) {
        int ty = tail_y + dy;
        if (ty < 0 || ty >= sh) continue;
        int len = 8 - (abs(dy) * 8) / 7;
        for (int dx = 0; dx < len; dx++) {
            int tx = tail_x + dx;
            if (tx < 0 || tx >= sw) continue;
            bool is_border = (dx >= len - 2) || (abs(dy) >= 5);
            if (is_border) {
                buf[ty * sw + tx] = premul(br, bg, bb, 220);
            } else {
                buf[ty * sw + tx] = premul(22, 24, 34, 240);
            }
        }
    }
}

static void draw_glyph(uint32_t *buf, int sw, int sh, int gx, int gy, uint32_t cp, uint32_t col) {
    const uint8_t *rows = font_es_lookup(cp);
    for (int r = 0; r < 16; r++) {
        int py = gy + r;
        if (py < 0 || py >= sh) continue;
        uint8_t bits = rows[r];
        for (int c = 0; c < 8; c++) {
            if (bits & (0x80 >> c)) {
                int px = gx + c;
                if (px >= 0 && px < sw) {
                    blend_pixel(&buf[py * sw + px], col);
                }
            }
        }
    }
}

typedef struct {
    uint32_t cps[48];
    int len;
} text_line_t;

static int wrap_utf8_lines(const char *text, int max_chars, text_line_t *lines, int max_lines) {
    if (!text || !text[0]) return 0;

    uint32_t all[512];
    int n = 0;
    const char *p = text;
    while (*p != '\0' && n < 511) {
        uint32_t cp = font_utf8_next(&p);
        if (cp == '\r') continue;
        all[n++] = cp;
    }

    int line_count = 0;
    int i = 0;
    while (i < n && line_count < max_lines) {
        while (i < n && all[i] == ' ') i++;
        if (i >= n) break;

        int end = i;
        int last_space = -1;
        while (end < n && (end - i) < max_chars) {
            if (all[end] == '\n') break;
            if (all[end] == ' ') last_space = end;
            end++;
        }

        if (end < n && all[end] != '\n' && all[end] != ' ' && last_space > i) {
            end = last_space;
        }

        text_line_t *ln = &lines[line_count];
        ln->len = 0;
        for (int k = i; k < end && ln->len < 47; k++) {
            ln->cps[ln->len++] = all[k];
        }
        while (ln->len > 0 && ln->cps[ln->len - 1] == ' ') ln->len--;

        /* If last allowed line still has remaining text, add ellipsis */
        if (line_count == max_lines - 1 && end < n && ln->len >= 3) {
            ln->cps[ln->len - 1] = 0x2026;
        }

        line_count++;
        i = end;
        if (i < n && all[i] == '\n') i++;
    }
    return line_count;
}

void render_compose_frame(
    uint32_t *dst_pixels,
    int surf_w,
    int surf_h,
    const kitsu_sprites_t *sp,
    kitsu_state_t state,
    int frame_idx,
    bool bubble_visible,
    const char *bubble_text,
    kitsu_rect_t *out_sprite_rect,
    kitsu_rect_t *out_bubble_rect
) {
    memset(dst_pixels, 0, (size_t)surf_w * (size_t)surf_h * sizeof(uint32_t));

    const int sp_sz = KITSU_SPRITE_SIZE;
    int sx = surf_w - sp_sz;
    int sy = surf_h - sp_sz;

    if (out_sprite_rect) {
        out_sprite_rect->x = sx;
        out_sprite_rect->y = sy;
        out_sprite_rect->w = sp_sz;
        out_sprite_rect->h = sp_sz;
    }
    if (out_bubble_rect) {
        memset(out_bubble_rect, 0, sizeof(*out_bubble_rect));
    }

    int fi = (frame_idx & 1);
    int si = (state >= 0 && state < STATE_COUNT) ? (int)state : 0;
    const uint32_t *src_sp = sp->frames[si][fi];

    for (int y = 0; y < sp_sz; y++) {
        int dy = sy + y;
        if (dy < 0 || dy >= surf_h) continue;
        for (int x = 0; x < sp_sz; x++) {
            int dx = sx + x;
            if (dx < 0 || dx >= surf_w) continue;
            dst_pixels[dy * surf_w + dx] = src_sp[y * sp_sz + x];
        }
    }

    if (bubble_visible && bubble_text && bubble_text[0] != '\0') {
        const int max_chars = 38; /* 38 * 8px = 304px */
        text_line_t lines[4];
        int nlines = wrap_utf8_lines(bubble_text, max_chars, lines, 4);
        if (nlines > 0) {
            int max_len = 0;
            for (int l = 0; l < nlines; l++) {
                if (lines[l].len > max_len) max_len = lines[l].len;
            }
            int pad_x = 14;
            int pad_y = 10;
            int text_w = max_len * 8;
            int text_h = nlines * 18;
            int bw = text_w + pad_x * 2;
            if (bw < 110) bw = 110;
            if (bw > sx - 16) bw = sx - 16;
            int bh = text_h + pad_y * 2;
            if (bh > surf_h - 8) bh = surf_h - 8;

            int bx = sx - bw - 12;
            if (bx < 2) bx = 2;
            int by = sy + (sp_sz - bh) / 2;
            if (by < 4) by = 4;
            if (by + bh > surf_h - 4) by = surf_h - 4 - bh;

            uint8_t ar, ag, ab;
            state_accent(state, &ar, &ag, &ab);
            draw_rounded_bubble(dst_pixels, surf_w, surf_h, bx, by, bw, bh, 12, ar, ag, ab);

            uint32_t white = premul(248, 250, 252, 255);
            for (int l = 0; l < nlines; l++) {
                int tx = bx + pad_x;
                int ty = by + pad_y + l * 18 + 1;
                for (int c = 0; c < lines[l].len; c++) {
                    draw_glyph(dst_pixels, surf_w, surf_h, tx + c * 8, ty, lines[l].cps[c], white);
                }
            }

            if (out_bubble_rect) {
                out_bubble_rect->x = bx;
                out_bubble_rect->y = by;
                out_bubble_rect->w = bw + 10;
                out_bubble_rect->h = bh;
            }
        }
    }
}
