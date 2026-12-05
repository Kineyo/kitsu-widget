#include "kitsu.h"
#include "font_es.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int frame_idx;
    bool use_blink;
    float offset_x;
    float offset_y;
    float scale_x;
    float scale_y;
} assistant_pose_t;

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
    case STATE_MUSIC:
    case STATE_MUSIC_CODING: *r = 236; *g = 93;  *b = 163; break;
    case STATE_VIDEO:        *r = 99;  *g = 102; *b = 241; break;
    case STATE_CODING:       *r = 16;  *g = 185; *b = 129; break;
    case STATE_TALKING:      *r = 56;  *g = 189; *b = 248; break;
    default:                 *r = 139; *g = 92;  *b = 246; break;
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
                blend_pixel(&buf[ty * sw + tx], premul(br, bg, bb, 220));
            } else {
                blend_pixel(&buf[ty * sw + tx], premul(22, 24, 34, 240));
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
    if (!text || !text[0] || !lines || max_chars < 1 || max_lines < 1) return 0;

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

        /* If last allowed line still has remaining non-whitespace text, add ellipsis */
        if (line_count == max_lines - 1 && end < n && ln->len >= 3) {
            bool has_more_text = false;
            for (int r = end; r < n; r++) {
                if (all[r] != ' ' && all[r] != '\n' && all[r] != '\t') {
                    has_more_text = true;
                    break;
                }
            }
            if (has_more_text) {
                ln->cps[ln->len - 1] = 0x2026;
            }
        }

        line_count++;
        i = end;
        if (i < n && all[i] == '\n') i++;
    }
    return line_count;
}

static void render_bubble(
    uint32_t *dst_pixels, int surf_w, int surf_h,
    kitsu_state_t state, const char *bubble_text,
    int max_lines, int anchor_x, int anchor_center_y,
    kitsu_rect_t *out_bubble_rect
) {
    int pad_x = 14;
    int pad_y = 10;
    int avail_w = anchor_x - 16;
    if (avail_w < 64) avail_w = 64;
    int max_chars = (avail_w - pad_x * 2) / 8;
    if (max_chars < 4) max_chars = 4;
    if (max_chars > 46) max_chars = 46;

    int max_fit_lines = (surf_h - 8 - pad_y * 2) / 18;
    if (max_fit_lines < 1) max_fit_lines = 1;
    if (max_lines > 6) max_lines = 6;
    if (max_lines > max_fit_lines) max_lines = max_fit_lines;

    text_line_t lines[6];
    int nlines = wrap_utf8_lines(bubble_text, max_chars, lines, max_lines);
    if (nlines <= 0) return;

    int max_len = 0;
    for (int l = 0; l < nlines; l++) {
        if (lines[l].len > max_len) max_len = lines[l].len;
    }
    int text_w = max_len * 8;
    int text_h = nlines * 18;
    int bw = text_w + pad_x * 2;
    if (bw < 110) bw = 110;
    if (bw > avail_w) bw = avail_w;
    if (bw < 64) bw = 64;
    int bh = text_h + pad_y * 2;
    if (bh > surf_h - 8) bh = surf_h - 8;

    int bx = anchor_x - bw - 12;
    if (bx < 2) bx = 2;
    int by = anchor_center_y - bh / 2;
    if (by < 4) by = 4;
    if (by + bh > surf_h - 4) by = surf_h - 4 - bh;

    uint8_t ar, ag, ab;
    state_accent(state, &ar, &ag, &ab);
    draw_rounded_bubble(dst_pixels, surf_w, surf_h, bx, by, bw, bh, 12, ar, ag, ab);

    uint32_t white = premul(248, 250, 252, 255);
    int max_gx = bx + bw - pad_x;
    int max_gy = by + bh - pad_y;
    for (int l = 0; l < nlines; l++) {
        int tx = bx + pad_x;
        int ty = by + pad_y + l * 18 + 1;
        if (ty + 16 > max_gy + 2) break;
        for (int c = 0; c < lines[l].len; c++) {
            int gx = tx + c * 8;
            if (gx + 8 > max_gx) break;
            draw_glyph(dst_pixels, surf_w, surf_h, gx, ty, lines[l].cps[c], white);
        }
    }

    if (out_bubble_rect) {
        out_bubble_rect->x = bx;
        out_bubble_rect->y = by;
        out_bubble_rect->w = bw + 10;
        out_bubble_rect->h = bh;
    }
}

static assistant_pose_t compute_assistant_pose(
    kitsu_state_t state,
    uint64_t anim_time_ms,
    const kitsu_anim_seq_t *seq,
    bool is_talking,
    float extra_lift_y,
    bool has_blink
) {
    assistant_pose_t pose = {
        .frame_idx = 0,
        .use_blink = false,
        .offset_x = 0.0f,
        .offset_y = 0.0f,
        .scale_x = 1.0f,
        .scale_y = 1.0f,
    };

    if (seq && seq->frame_count > 1) {
        uint32_t dur = seq->frame_duration_ms > 0 ? seq->frame_duration_ms : 200;
        pose.frame_idx = (int)((anim_time_ms / (uint64_t)dur) % (uint64_t)seq->frame_count);
    }

    bool in_physics = (state == STATE_DRAGGED || state == STATE_FALLING || state == STATE_WALKING);
    if (!in_physics && !is_talking && has_blink) {
        if ((anim_time_ms % 3600ULL) >= 3400ULL && (anim_time_ms % 3600ULL) <= 3530ULL) {
            pose.use_blink = true;
        }
    }

    double t = fmod((double)anim_time_ms * 0.001, 86400.0);
    switch (state) {
    case STATE_DRAGGED: {
        float swing = (float)(sin(t * 7.5) * 5.0);
        pose.offset_x = swing;
        pose.offset_y = extra_lift_y;
        pose.scale_x = 0.94f;
        pose.scale_y = 1.06f;
        break;
    }
    case STATE_FALLING: {
        float shake = (float)(sin(t * 22.0) * 2.0);
        pose.offset_x = shake;
        pose.offset_y = extra_lift_y;
        pose.scale_x = 0.92f;
        pose.scale_y = 1.08f;
        break;
    }
    case STATE_WALKING: {
        float step = (float)sin(t * 11.0);
        pose.offset_x = step * 3.0f;
        pose.offset_y = -fabsf(step) * 6.5f;
        pose.scale_x = 1.0f + step * 0.02f;
        pose.scale_y = 1.0f - fabsf(step) * 0.03f;
        break;
    }
    case STATE_MUSIC:
    case STATE_MUSIC_CODING: {
        float b = (float)fabs(sin(t * 6.283185307179586));
        pose.offset_y = -9.0f * b;
        pose.scale_y = 1.0f + 0.042f * b - 0.020f * (1.0f - b);
        pose.scale_x = 1.0f - 0.022f * b + 0.015f * (1.0f - b);
        pose.offset_x = (float)(3.5 * sin(t * 3.141592653589793));
        break;
    }
    case STATE_VIDEO:
    case STATE_COLLAB_LAPTOP: {
        float s = (float)(0.5 - 0.5 * cos(t * 1.5));
        pose.scale_y = 1.0f + 0.012f * s;
        pose.scale_x = 1.0f - 0.006f * s;
        pose.offset_y = -1.5f * s;
        break;
    }
    case STATE_CODING: {
        pose.offset_x = (float)(sin(t * 14.0) * 1.2);
        pose.offset_y = -2.0f;
        pose.scale_y = 1.012f;
        break;
    }
    case STATE_COLLAB_PHONE: {
        float s = (float)(0.5 - 0.5 * cos(t * 2.0));
        pose.offset_y = -2.0f * s;
        pose.offset_x = (float)(1.2 * sin(t * 1.2));
        break;
    }
    case STATE_COLLAB_BOOK: {
        float s = (float)(0.5 - 0.5 * cos(t * 1.2));
        pose.offset_y = -1.5f * s;
        pose.scale_y = 1.0f + 0.010f * s;
        break;
    }
    case STATE_TALKING: {
        float syl = (float)(0.5 + 0.5 * sin(t * 18.0) * (0.6 + 0.4 * sin(t * 4.3)));
        pose.offset_y = -5.5f * syl;
        pose.scale_y = 1.0f + 0.030f * syl;
        pose.scale_x = 1.0f - 0.015f * syl;
        break;
    }
    case STATE_IDLE:
    default: {
        float s = (float)(0.5 - 0.5 * cos(t * 1.9635));
        pose.scale_y = 1.0f + 0.018f * s;
        pose.scale_x = 1.0f - 0.008f * s;
        pose.offset_y = -2.0f * s;
        break;
    }
    }

    if (is_talking && !in_physics && state != STATE_TALKING) {
        float talk_mod = (float)(0.5 + 0.5 * sin(t * 16.0));
        pose.offset_y -= 4.0f * talk_mod;
        pose.scale_y += 0.025f * talk_mod;
        pose.scale_x -= 0.012f * talk_mod;
    }

    return pose;
}

static void draw_ground_shadow(
    uint32_t *dst, int sw, int sh,
    float cx, float cy, float rx, float ry, float max_alpha
) {
    if (!dst || sw <= 0 || sh <= 0 || rx <= 0.0f || ry <= 0.0f) return;
    int x0 = (int)floorf(cx - rx - 2.0f);
    int x1 = (int)ceilf(cx + rx + 2.0f);
    int y0 = (int)floorf(cy - ry - 2.0f);
    int y1 = (int)ceilf(cy + ry + 2.0f);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= sw) x1 = sw - 1;
    if (y1 >= sh) y1 = sh - 1;

    for (int y = y0; y <= y1; y++) {
        float dy = ((float)y + 0.5f - cy) / ry;
        for (int x = x0; x <= x1; x++) {
            float dx = ((float)x + 0.5f - cx) / rx;
            float d2 = dx * dx + dy * dy;
            if (d2 < 1.0f) {
                float falloff = (1.0f - d2);
                falloff = falloff * falloff;
                uint8_t a = (uint8_t)(max_alpha * falloff);
                if (a > 0) {
                    blend_pixel(&dst[y * sw + x], premul(8, 10, 18, a));
                }
            }
        }
    }
}

static inline uint32_t sample_premul_zero_border(const kitsu_anim_frame_t *fr, int x, int y) {
    if (x < 0 || x >= fr->w || y < 0 || y >= fr->h) return 0;
    return fr->pixels[(size_t)y * (size_t)fr->w + (size_t)x];
}

static inline int fp16_floor(int64_t v) {
    return (v >= 0) ? (int)(v >> 16) : -(int)(((-v) + 65535) >> 16);
}

static void blit_scaled_premul(
    uint32_t *dst, int sw, int sh,
    const kitsu_anim_frame_t *fr,
    float base_cx, float base_bottom,
    float scale_x, float scale_y
) {
    if (!dst || sw <= 0 || sh <= 0 || !fr || !fr->pixels ||
        fr->w <= 0 || fr->h <= 0 || scale_x <= 0.001f || scale_y <= 0.001f) return;

    float dst_w = (float)fr->w * scale_x;
    float dst_h = (float)fr->h * scale_y;
    int x0 = (int)floorf(base_cx - dst_w * 0.5f) - 1;
    int x1 = (int)ceilf(base_cx + dst_w * 0.5f) + 1;
    int y0 = (int)floorf(base_bottom - dst_h) - 1;
    int y1 = (int)ceilf(base_bottom) + 1;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= sw) x1 = sw - 1;
    if (y1 >= sh) y1 = sh - 1;
    if (x0 > x1 || y0 > y1) return;

    float half_w = (float)fr->w * 0.5f;
    float inv_sx = 1.0f / scale_x;
    float inv_sy = 1.0f / scale_y;

    int64_t step_x_fp = (int64_t)llroundf(inv_sx * 65536.0f);
    int64_t step_y_fp = (int64_t)llroundf(inv_sy * 65536.0f);
    int64_t sx_start_fp = (int64_t)llroundf((((float)x0 + 0.5f - base_cx) * inv_sx + half_w - 0.5f) * 65536.0f);
    int64_t sy_fp = (int64_t)llroundf((((float)y0 + 0.5f - base_bottom) * inv_sy + (float)fr->h - 0.5f) * 65536.0f);

    for (int dy = y0; dy <= y1; dy++, sy_fp += step_y_fp) {
        int iy0 = fp16_floor(sy_fp);
        int iy1 = iy0 + 1;
        if (iy1 < 0 || iy0 >= fr->h) continue;

        uint32_t wy = (uint32_t)(((sy_fp - ((int64_t)iy0 * 65536LL)) + 128) >> 8);
        uint32_t inv_wy = 256u - wy;

        int64_t sx_fp = sx_start_fp;
        uint32_t *dst_row = dst + (size_t)dy * (size_t)sw;

        for (int dx = x0; dx <= x1; dx++, sx_fp += step_x_fp) {
            int ix0 = fp16_floor(sx_fp);
            int ix1 = ix0 + 1;
            if (ix1 < 0 || ix0 >= fr->w) continue;

            uint32_t c00 = sample_premul_zero_border(fr, ix0, iy0);
            uint32_t c10 = sample_premul_zero_border(fr, ix1, iy0);
            uint32_t c01 = sample_premul_zero_border(fr, ix0, iy1);
            uint32_t c11 = sample_premul_zero_border(fr, ix1, iy1);

            if ((c00 | c10 | c01 | c11) == 0) continue;

            uint32_t wx = (uint32_t)(((sx_fp - ((int64_t)ix0 * 65536LL)) + 128) >> 8);
            uint32_t inv_wx = 256u - wx;

            uint32_t w00 = inv_wx * inv_wy;
            uint32_t w10 = wx * inv_wy;
            uint32_t w01 = inv_wx * wy;
            uint32_t w11 = wx * wy;

            uint32_t a = ((c00 >> 24) & 0xFFu) * w00 + ((c10 >> 24) & 0xFFu) * w10 +
                         ((c01 >> 24) & 0xFFu) * w01 + ((c11 >> 24) & 0xFFu) * w11;
            uint32_t ia = (a + 32768u) >> 16;
            if (ia == 0) continue;
            if (ia > 255u) ia = 255u;

            uint32_t r = ((c00 >> 16) & 0xFFu) * w00 + ((c10 >> 16) & 0xFFu) * w10 +
                         ((c01 >> 16) & 0xFFu) * w01 + ((c11 >> 16) & 0xFFu) * w11;
            uint32_t g = ((c00 >> 8)  & 0xFFu) * w00 + ((c10 >> 8)  & 0xFFu) * w10 +
                         ((c01 >> 8)  & 0xFFu) * w01 + ((c11 >> 8)  & 0xFFu) * w11;
            uint32_t b = (c00 & 0xFFu) * w00 + (c10 & 0xFFu) * w10 +
                         (c01 & 0xFFu) * w01 + (c11 & 0xFFu) * w11;

            uint32_t ir = (r + 32768u) >> 16; if (ir > ia) ir = ia;
            uint32_t ig = (g + 32768u) >> 16; if (ig > ia) ig = ia;
            uint32_t ib = (b + 32768u) >> 16; if (ib > ia) ib = ia;

            uint32_t src_px = (ia << 24) | (ir << 16) | (ig << 8) | ib;
            blend_pixel(&dst_row[dx], src_px);
        }
    }
}

void render_compose_frame(
    uint32_t *dst_pixels,
    int surf_w,
    int surf_h,
    const kitsu_assets_t *assets,
    kitsu_mode_t mode,
    kitsu_state_t state,
    int widget_frame_idx,
    uint64_t anim_time_ms,
    bool is_talking,
    float extra_lift_y,
    bool bubble_visible,
    const char *bubble_text,
    kitsu_rect_t *out_sprite_rect,
    kitsu_rect_t *out_bubble_rect
) {
    if (!dst_pixels || surf_w <= 0 || surf_h <= 0 || !assets) return;
    memset(dst_pixels, 0, (size_t)surf_w * (size_t)surf_h * sizeof(uint32_t));
    if (out_bubble_rect) {
        memset(out_bubble_rect, 0, sizeof(*out_bubble_rect));
    }

    int si = (state >= 0 && state < STATE_COUNT) ? (int)state : 0;

    if (mode == MODE_WIDGET) {
        const int sp_sz = KITSU_WIDGET_SPRITE_SIZE;
        int sx = surf_w - sp_sz;
        int rest_sy = surf_h - sp_sz;
        if (rest_sy < 0) rest_sy = 0;
        int lift_px = (int)lroundf(extra_lift_y);
        int sy = rest_sy + lift_px;
        if (sy < 0) sy = 0;
        if (sy > rest_sy) sy = rest_sy;

        /* Constant resting hitbox so input_region doesn't shift away from pointer on press */
        if (out_sprite_rect) {
            out_sprite_rect->x = sx;
            out_sprite_rect->y = rest_sy;
            out_sprite_rect->w = sp_sz;
            out_sprite_rect->h = sp_sz;
        }

        int fi = (widget_frame_idx & 1);
        const uint32_t *src_sp = assets->widget.frames[si][fi];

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
            render_bubble(
                dst_pixels, surf_w, surf_h, state, bubble_text,
                4, sx, sy + sp_sz / 2, out_bubble_rect
            );
        }
        return;
    }

    /* MODE_ASSISTANT */
    const kitsu_anim_seq_t *seq = &assets->assistant[si];
    bool state_has_blink = assets->has_state_blink[si] || (si == STATE_IDLE && assets->has_blink);
    assistant_pose_t pose = compute_assistant_pose(
        (kitsu_state_t)si, anim_time_ms, seq, is_talking, extra_lift_y, state_has_blink
    );

    const kitsu_anim_frame_t *rest_fr = (seq->frame_count > 0) ? &seq->frames[0] : NULL;
    const kitsu_anim_frame_t *draw_fr = rest_fr;
    if (seq->frame_count > 0 && pose.frame_idx >= 0 && pose.frame_idx < seq->frame_count) {
        draw_fr = &seq->frames[pose.frame_idx];
    }

    bool in_physics = (si == STATE_DRAGGED || si == STATE_FALLING || si == STATE_WALKING);
    if (is_talking && !in_physics) {
        bool open_mouth = ((anim_time_ms % 220ULL) < 110ULL);
        if (open_mouth) {
            if (assets->has_state_talking[si] && assets->assistant_talkings[si].pixels) {
                draw_fr = &assets->assistant_talkings[si];
            } else if (si == STATE_TALKING && assets->assistant[STATE_TALKING].frame_count > 0) {
                draw_fr = &assets->assistant[STATE_TALKING].frames[0];
            }
        }
    } else if (pose.use_blink) {
        if (assets->has_state_blink[si] && assets->assistant_blinks[si].pixels) {
            draw_fr = &assets->assistant_blinks[si];
        } else if (assets->has_blink && assets->assistant_blink.pixels) {
            draw_fr = &assets->assistant_blink;
        }
    }

    int rest_w = (rest_fr && rest_fr->w > 0) ? rest_fr->w : KITSU_ASSISTANT_MAX_W;
    int rest_h = (rest_fr && rest_fr->h > 0) ? rest_fr->h : KITSU_ASSISTANT_MAX_H;
    float base_cx = (float)surf_w - (float)KITSU_ASSISTANT_MAX_W * 0.5f - 12.0f;
    float base_bottom = (float)surf_h - 14.0f;

    int sx_rest = (int)lroundf(base_cx - (float)rest_w * 0.5f);
    int sy_rest = (int)lroundf(base_bottom - (float)rest_h);

    /* Constant resting hitbox (+6px margin) so input_region doesn't churn at 20 FPS */
    if (out_sprite_rect) {
        int rx = sx_rest - 6;
        int ry = sy_rest - 6;
        int rw = rest_w + 12;
        int rh = rest_h + 12;
        if (rx < 0) { rw += rx; rx = 0; }
        if (ry < 0) { rh += ry; ry = 0; }
        if (rx + rw > surf_w) rw = surf_w - rx;
        if (ry + rh > surf_h) rh = surf_h - ry;
        out_sprite_rect->x = rx;
        out_sprite_rect->y = ry;
        out_sprite_rect->w = rw > 0 ? rw : 0;
        out_sprite_rect->h = rh > 0 ? rh : 0;
    }

    float lift = 1.0f + pose.offset_y * 0.018f;
    if (lift < 0.25f) lift = 0.25f;
    if (lift > 1.0f) lift = 1.0f;
    float shadow_rx = (float)rest_w * 0.34f * lift;
    if (shadow_rx < 14.0f) shadow_rx = 14.0f;
    if (si != STATE_FALLING) {
        draw_ground_shadow(
            dst_pixels, surf_w, surf_h,
            base_cx + pose.offset_x * 0.5f, base_bottom + 2.0f,
            shadow_rx, 7.0f * lift, 82.0f * lift
        );
    }

    if (draw_fr) {
        blit_scaled_premul(
            dst_pixels, surf_w, surf_h, draw_fr,
            base_cx + pose.offset_x, base_bottom + pose.offset_y,
            pose.scale_x, pose.scale_y
        );
    }

    if (bubble_visible && bubble_text && bubble_text[0] != '\0') {
        render_bubble(
            dst_pixels, surf_w, surf_h, state, bubble_text,
            5, sx_rest - 6, sy_rest + rest_h / 3, out_bubble_rect
        );
    }
}
