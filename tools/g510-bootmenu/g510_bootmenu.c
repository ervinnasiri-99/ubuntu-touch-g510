#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <math.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/reboot.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#include "g510_font.h"
#include "g510_logos_sdf.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define W 720
#define H 1600

static uint32_t g_buf[W * H];
static stbtt_fontinfo g_font;

static inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float smoothstep(float e0, float e1, float x) {
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
static inline float ease_out_back(float t) {
    t = clampf(t, 0.0f, 1.0f);
    float c1 = 1.70158f, c3 = c1 + 1.0f;
    float u = t - 1.0f;
    return 1.0f + c3 * u * u * u + c1 * u * u;
}
static inline float ease_in_out_cubic(float t) {
    t = clampf(t, 0.0f, 1.0f);
    return t < 0.5f ? 4.0f * t * t * t : 1.0f - powf(-2.0f * t + 2.0f, 3.0f) / 2.0f;
}

static inline void blend_px(int x, int y, uint8_t r, uint8_t g, uint8_t b, float a) {
    if (x < 0 || x >= W || y < 0 || y >= H || a <= 0.002f) return;
    if (a >= 0.998f) {
        g_buf[y * W + x] = 0xFF000000U | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
        return;
    }
    uint32_t dst = g_buf[y * W + x];
    uint8_t dr = (dst >> 16) & 0xFF, dg = (dst >> 8) & 0xFF, db = dst & 0xFF;
    uint8_t nr = (uint8_t)(dr + (r - dr) * a);
    uint8_t ng = (uint8_t)(dg + (g - dg) * a);
    uint8_t nb = (uint8_t)(db + (b - db) * a);
    g_buf[y * W + x] = 0xFF000000U | ((uint32_t)nr << 16) | ((uint32_t)ng << 8) | nb;
}

static inline float sd_rounded_box(float px, float py, float bx, float by, float r) {
    float qx = fabsf(px) - bx + r;
    float qy = fabsf(py) - by + r;
    float ox = qx > 0.0f ? qx : 0.0f;
    float oy = qy > 0.0f ? qy : 0.0f;
    float in = (qx > qy ? qx : qy);
    return sqrtf(ox * ox + oy * oy) + (in < 0.0f ? in : 0.0f) - r;
}

static inline float sd_circle(float px, float py, float cx, float cy, float r) {
    float dx = px - cx, dy = py - cy;
    return sqrtf(dx * dx + dy * dy) - r;
}

static inline float smin(float a, float b, float k) {
    float h = clampf(0.5f + 0.5f * (b - a) / k, 0.0f, 1.0f);
    return lerpf(b, a, h) - k * h * (1.0f - h);
}

/* Bilinear sample of official SVG Euclidean Signed Distance Field */
static inline float sample_sdf(const int8_t *grid, float u, float v) {
    float gx = u * (SDF_GRID - 1);
    float gy = v * (SDF_GRID - 1);
    if (gx < 0.0f || gy < 0.0f || gx >= SDF_GRID - 1 || gy >= SDF_GRID - 1)
        return 32.0f;
    int x0 = (int)gx, y0 = (int)gy;
    float fx = gx - x0, fy = gy - y0;
    float v00 = (float)grid[y0 * SDF_GRID + x0];
    float v10 = (float)grid[y0 * SDF_GRID + x0 + 1];
    float v01 = (float)grid[(y0 + 1) * SDF_GRID + x0];
    float v11 = (float)grid[(y0 + 1) * SDF_GRID + x0 + 1];
    float top = v00 + (v10 - v00) * fx;
    float bot = v01 + (v11 - v01) * fx;
    return (top + (bot - top) * fy) / SDF_SCALE;
}

static void fill_rrect(float x, float y, float w, float h, float r, uint8_t cr, uint8_t cg, uint8_t cb, float alpha) {
    int x0 = (int)floorf(x - 2), x1 = (int)ceilf(x + w + 2);
    int y0 = (int)floorf(y - 2), y1 = (int)ceilf(y + h + 2);
    if (x0 < 0) x0 = 0;
    if (x1 >= W) x1 = W - 1;
    if (y0 < 0) y0 = 0;
    if (y1 >= H) y1 = H - 1;
    float cx = x + w * 0.5f, cy = y + h * 0.5f;
    for (int py = y0; py <= y1; py++) {
        for (int px = x0; px <= x1; px++) {
            float d = sd_rounded_box(px - cx, py - cy, w * 0.5f, h * 0.5f, r);
            float a = clampf(0.5f - d, 0.0f, 1.0f) * alpha;
            if (a > 0.0f) blend_px(px, py, cr, cg, cb, a);
        }
    }
}

static void draw_circle(float cx, float cy, float r, uint8_t cr, uint8_t cg, uint8_t cb, float alpha) {
    int x0 = (int)floorf(cx - r - 2), x1 = (int)ceilf(cx + r + 2);
    int y0 = (int)floorf(cy - r - 2), y1 = (int)ceilf(cy + r + 2);
    if (x0 < 0) x0 = 0;
    if (x1 >= W) x1 = W - 1;
    if (y0 < 0) y0 = 0;
    if (y1 >= H) y1 = H - 1;
    for (int py = y0; py <= y1; py++) {
        for (int px = x0; px <= x1; px++) {
            float d = sd_circle(px, py, cx, cy, r);
            float a = clampf(0.5f - d, 0.0f, 1.0f) * alpha;
            if (a > 0.0f) blend_px(px, py, cr, cg, cb, a);
        }
    }
}

/* TrueType Anti-Aliased Text Renderer (stb_truetype) */
static float measure_ttf(const char *s, float px_h) {
    float scale = stbtt_ScaleForPixelHeight(&g_font, px_h);
    float width = 0.0f;
    for (int i = 0; s[i]; i++) {
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&g_font, (unsigned char)s[i], &adv, &lsb);
        width += adv * scale;
        if (s[i + 1])
            width += stbtt_GetCodepointKernAdvance(&g_font, (unsigned char)s[i], (unsigned char)s[i + 1]) * scale;
    }
    return width;
}

static void draw_ttf(const char *s, float x, float y, float px_h, uint8_t r, uint8_t g, uint8_t b, float alpha, int centered) {
    if (alpha <= 0.005f) return;
    float scale = stbtt_ScaleForPixelHeight(&g_font, px_h);
    int ascent, descent, lineGap;
    stbtt_GetFontVMetrics(&g_font, &ascent, &descent, &lineGap);
    float baseline = y + ascent * scale;
    float cur_x = centered ? (x - measure_ttf(s, px_h) * 0.5f) : x;

    for (int i = 0; s[i]; i++) {
        int cp = (unsigned char)s[i];
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&g_font, cp, &adv, &lsb);
        int x0, y0, x1, y1;
        stbtt_GetCodepointBitmapBox(&g_font, cp, scale, scale, &x0, &y0, &x1, &y1);
        int bw = x1 - x0, bh = y1 - y0;
        if (bw > 0 && bh > 0) {
            unsigned char *bmp = (unsigned char *)malloc((size_t)(bw * bh));
            if (bmp) {
                stbtt_MakeCodepointBitmap(&g_font, bmp, bw, bh, bw, scale, scale, cp);
                int dst_x = (int)roundf(cur_x) + x0;
                int dst_y = (int)roundf(baseline) + y0;
                for (int row = 0; row < bh; row++) {
                    for (int col = 0; col < bw; col++) {
                        float cov = (bmp[row * bw + col] / 255.0f) * alpha;
                        if (cov > 0.004f)
                            blend_px(dst_x + col, dst_y + row, r, g, b, cov);
                    }
                }
                free(bmp);
            }
        }
        cur_x += adv * scale;
        if (s[i + 1])
            cur_x += stbtt_GetCodepointKernAdvance(&g_font, cp, (unsigned char)s[i + 1]) * scale;
    }
}

/* Official SVG SDF Morph Animation: Android Bugdroid -> Selected OS (Ubuntu / Debian / Windows / Android) */
static void render_morph_frame(int target_os, float t) {
    memset(g_buf, 0, sizeof(g_buf));
    const int8_t *dst_grids[2] = { SDF_UBUNTU, SDF_WINDOWS };
    const char *names[2] = { "Ubuntu Touch", "Windows 10 ARM64" };
    if (target_os < 0 || target_os > 1) target_os = 0;

    float cx = W * 0.5f, cy = H * 0.45f;
    float mt = ease_in_out_cubic(t);
    float box_r = 148.0f * (1.0f + 0.07f * sinf(mt * (float)M_PI));
    float rot = (target_os == 3) ? (0.14f * sinf(mt * 2.0f * (float)M_PI))
                                 : lerpf(-0.55f, 0.0f, ease_out_back(clampf((t - 0.12f) / 0.88f, 0.0f, 1.0f)));
    float cs = cosf(rot), sn = sinf(rot);

    int x0 = (int)(cx - box_r - 8), x1 = (int)(cx + box_r + 8);
    int y0 = (int)(cy - box_r - 8), y1 = (int)(cy + box_r + 8);
    float px_per_cell = (2.0f * box_r) / (float)SDF_GRID;

    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            float dx = (x - cx) / box_r;
            float dy = (y - cy) / box_r;
            float u_src = dx * 0.5f + 0.5f;
            float v_src = dy * 0.5f + 0.5f;
            float rx = dx * cs - dy * sn;
            float ry = dx * sn + dy * cs;
            float u_dst = rx * 0.5f + 0.5f;
            float v_dst = ry * 0.5f + 0.5f;

            float d_src = sample_sdf(SDF_ANDROID, u_src, v_src) * px_per_cell;
            float d_dst = sample_sdf(dst_grids[target_os], u_dst, v_dst) * px_per_cell;

            float d = lerpf(d_src, d_dst, mt);
            float mid = sinf(mt * (float)M_PI);
            if (mid > 0.01f && target_os != 3) {
                float d_liq = smin(d_src + 16.0f * mt, d_dst + 16.0f * (1.0f - mt), 20.0f);
                d = lerpf(d, d_liq, mid * 0.50f);
            }
            float a = clampf(0.5f - d, 0.0f, 1.0f);
            if (a > 0.0f) blend_px(x, y, 255, 255, 255, a);
        }
    }

    float txt_a = smoothstep(0.50f, 0.95f, t);
    float txt_y = lerpf(cy + 178.0f, cy + 154.0f, txt_a);
    draw_ttf(names[target_os], cx, txt_y, 28.0f, 142, 142, 147, txt_a, 1);
    draw_ttf("G510  -  by Ervin", cx, 1485.0f, 21.0f, 99, 99, 102, 0.95f, 1);
}

static void render_menu_frame(int selected_os, int focus_idx, float toggle_anim[4], float intro_t, int countdown_sec) {
    memset(g_buf, 0, sizeof(g_buf));
    float e = ease_out_back(intro_t);
    float y_shift = (1.0f - e) * 36.0f;
    float alpha = clampf(intro_t * 1.6f, 0.0f, 1.0f);

    draw_ttf("Operating System Selection", W * 0.5f, 148.0f + y_shift * 0.3f, 28.0f, 255, 255, 255, alpha, 1);

    /* Top iOS Modal Card (#1C1C1E) */
    float cy0 = 224.0f + y_shift * 0.5f;
    fill_rrect(64, cy0, 592, 376, 28, 28, 28, 30, alpha);
    /* Minimal iOS Blue Dual-Phone Outline */
    fill_rrect(324, cy0 + 36, 44, 76, 9, 10, 132, 255, alpha);
    fill_rrect(328, cy0 + 40, 36, 68, 6, 28, 28, 30, alpha);
    fill_rrect(352, cy0 + 58, 44, 76, 9, 10, 132, 255, alpha);
    fill_rrect(356, cy0 + 62, 36, 68, 6, 28, 28, 30, alpha);
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            draw_circle(365.0f + c * 9.0f, cy0 + 74.0f + r * 9.0f, 2.2f, 10, 132, 255, alpha);

    draw_ttf("Choose Your Operating System", W * 0.5f, cy0 + 154, 30.0f, 255, 255, 255, alpha, 1);
    draw_ttf("Tap an OS or use the volume buttons to select,", W * 0.5f, cy0 + 202, 21.0f, 174, 174, 178, alpha, 1);
    draw_ttf("confirm your choice by pressing power or Confirm.", W * 0.5f, cy0 + 230, 21.0f, 174, 174, 178, alpha, 1);
    fill_rrect(88, cy0 + 296, 544, 2, 1, 56, 56, 58, alpha);

    char confirm_lbl[32];
    if (countdown_sec > 0) snprintf(confirm_lbl, sizeof(confirm_lbl), "Confirm (%ds)", countdown_sec);
    else snprintf(confirm_lbl, sizeof(confirm_lbl), "Confirm");
    draw_ttf(confirm_lbl, W * 0.5f, cy0 + 320, 30.0f, 10, 132, 255, alpha, 1);

    const char *labels[2] = {
        "Boot into Ubuntu Touch",
        "Boot into Windows 10 ARM64"
    };
    float row_y = 716.0f + y_shift;
    for (int i = 0; i < 2; i++) {
        uint8_t bg = (focus_idx == i) ? 42 : 28;
        fill_rrect(64, row_y, 592, 96, 24, bg, bg, bg + 2, alpha);
        draw_ttf(labels[i], 96, row_y + 32, 27.0f, 255, 255, 255, alpha, 0);

        float ta = clampf(toggle_anim[i], 0.0f, 1.0f);
        uint8_t tr = (uint8_t)lerpf(58, 48, ta);
        uint8_t tg = (uint8_t)lerpf(58, 209, ta);
        uint8_t tb = (uint8_t)lerpf(60, 88, ta);
        fill_rrect(540, row_y + 22, 88, 52, 26, tr, tg, tb, alpha);
        float knob_x = lerpf(566.0f, 602.0f, ease_out_back(ta));
        draw_circle(knob_x, row_y + 48.0f, 22.0f, 255, 255, 255, alpha);
        row_y += 124.0f;
    }

    /* Bottom Action Card (focus_idx 2 = Restart, 3 = Fastboot Mode, 4 = Shut Down) */
    float ay = 1020.0f + y_shift * 1.2f;
    fill_rrect(64, ay, 592, 216, 24, 28, 28, 30, alpha);
    if (focus_idx >= 2 && focus_idx <= 4) {
        float hy = ay + (focus_idx - 2) * 72.0f;
        fill_rrect(72, hy + 4, 576, 64, 18, 48, 48, 52, alpha);
    }
    draw_ttf("Restart", 96, ay + 21, 27.0f, 10, 132, 255, alpha, 0);
    fill_rrect(96, ay + 72, 536, 2, 1, 56, 56, 58, alpha);
    draw_ttf("Fastboot Mode", 96, ay + 93, 27.0f, 10, 132, 255, alpha, 0);
    fill_rrect(96, ay + 144, 536, 2, 1, 56, 56, 58, alpha);
    draw_ttf("Shut Down", 96, ay + 165, 27.0f, 10, 132, 255, alpha, 0);

    draw_ttf("G510  -  by Ervin", W * 0.5f, 1485.0f, 21.0f, 99, 99, 102, alpha, 1);
    (void)selected_os;
}

static void save_ppm(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) {
        uint8_t rgb[3] = { (g_buf[i] >> 16) & 0xFF, (g_buf[i] >> 8) & 0xFF, g_buf[i] & 0xFF };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void blit_fb(uint8_t *fb_mem, uint32_t stride) {
    for (int y = 0; y < H; y++)
        memcpy(fb_mem + y * stride, &g_buf[y * W], W * 4);
}

int main(int argc, char **argv) {
    stbtt_InitFont(&g_font, G510_FONT_TTF, 0);

    if (argc >= 3 && strcmp(argv[1], "--dump-preview") == 0) {
        char path[256];
        float ta[4] = {1.0f, 0.0f, 0.0f, 0.0f};
        render_menu_frame(0, 0, ta, 1.0f, 5);
        snprintf(path, sizeof(path), "%s/menu_ios.ppm", argv[2]);
        save_ppm(path);

        render_morph_frame(0, 0.0f);
        snprintf(path, sizeof(path), "%s/official_android.ppm", argv[2]);
        save_ppm(path);

        render_morph_frame(0, 0.55f);
        snprintf(path, sizeof(path), "%s/official_morph_mid.ppm", argv[2]);
        save_ppm(path);

        render_morph_frame(0, 1.0f);
        snprintf(path, sizeof(path), "%s/official_ubuntu.ppm", argv[2]);
        save_ppm(path);

        render_morph_frame(1, 1.0f);
        snprintf(path, sizeof(path), "%s/official_debian.ppm", argv[2]);
        save_ppm(path);

        render_morph_frame(2, 1.0f);
        snprintf(path, sizeof(path), "%s/official_windows.ppm", argv[2]);
        save_ppm(path);
        return 0;
    }

    int fb = open("/dev/fb0", O_RDWR);
    if (fb < 0) fb = open("/dev/graphics/fb0", O_RDWR);
    if (fb < 0) return 0;

    struct fb_fix_screeninfo finfo;
    struct fb_var_screeninfo vinfo;
    ioctl(fb, FBIOGET_FSCREENINFO, &finfo);
    ioctl(fb, FBIOGET_VSCREENINFO, &vinfo);
    uint8_t *fb_mem = mmap(NULL, finfo.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb, 0);
    if (fb_mem == MAP_FAILED) return 0;

    struct pollfd pfds[16];
    int abs_max_x[16], abs_max_y[16];
    int nfds = 0;
    for (int i = 0; i < 16; i++) {
        char dev[32];
        snprintf(dev, sizeof(dev), "/dev/input/event%d", i);
        int fd = open(dev, O_RDONLY | O_NONBLOCK);
        if (fd >= 0) {
            pfds[nfds].fd = fd;
            pfds[nfds].events = POLLIN;
            struct input_absinfo ai = {0};
            abs_max_x[nfds] = (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ai) == 0 && ai.maximum > 0) ? ai.maximum : W;
            abs_max_y[nfds] = (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ai) == 0 && ai.maximum > 0) ? ai.maximum : H;
            nfds++;
        }
    }

    int auto_os = -1;
    if (argc >= 3 && strcmp(argv[1], "--auto") == 0) {
        if (strcmp(argv[2], "ubuntu-touch") == 0 || strcmp(argv[2], "0") == 0) auto_os = 0;
        else if (strcmp(argv[2], "windows-arm64") == 0 || strcmp(argv[2], "windows") == 0 || strcmp(argv[2], "1") == 0) auto_os = 1;
    }

    int selected_os = (auto_os >= 0) ? auto_os : 0, focus_idx = selected_os, confirmed = (auto_os >= 0) ? 1 : 0;
    float toggle_anim[4] = {1.0f, 0.0f, 0.0f, 0.0f};
    float intro_t = 0.0f;
    int touch_y = 0, touch_down = 0;
    int user_interacted = 0;
    struct timespec t_start, t_now;
    clock_gettime(CLOCK_MONOTONIC, &t_start);

    while (!confirmed) {
        intro_t = clampf(intro_t + 0.055f, 0.0f, 1.0f);
        for (int i = 0; i < 4; i++) {
            float target = (i == selected_os) ? 1.0f : 0.0f;
            toggle_anim[i] += (target - toggle_anim[i]) * 0.26f;
        }
        int cd = 0;
        if (!user_interacted) {
            clock_gettime(CLOCK_MONOTONIC, &t_now);
            int elapsed = (int)(t_now.tv_sec - t_start.tv_sec);
            cd = 5 - elapsed;
            if (cd <= 0) { confirmed = 1; break; }
        }
        render_menu_frame(selected_os, focus_idx, toggle_anim, intro_t, cd);
        blit_fb(fb_mem, finfo.line_length);
        ioctl(fb, FBIOPAN_DISPLAY, &vinfo);

        if (poll(pfds, (nfds_t)nfds, 16) > 0) {
            for (int i = 0; i < nfds; i++) {
                if (!(pfds[i].revents & POLLIN)) continue;
                struct input_event ev;
                while (read(pfds[i].fd, &ev, sizeof(ev)) == sizeof(ev)) {
                    if (ev.type == EV_KEY && ev.value == 1) {
                        user_interacted = 1;
                        if (ev.code == KEY_VOLUMEDOWN) {
                            focus_idx = (focus_idx + 1) % 5;
                            if (focus_idx < 2) selected_os = focus_idx;
                        } else if (ev.code == KEY_VOLUMEUP) {
                            focus_idx = (focus_idx + 4) % 5;
                            if (focus_idx < 2) selected_os = focus_idx;
                        } else if (ev.code == KEY_POWER) {
                            if (focus_idx < 2) confirmed = 1;
                            else if (focus_idx == 2) { sync(); reboot(RB_AUTOBOOT); }
                            else if (focus_idx == 3) { sync(); syscall(SYS_reboot, 0xfee1dead, 672274793, 0xa1b2c3d4, "bootloader"); }
                            else if (focus_idx == 4) { sync(); reboot(RB_POWER_OFF); }
                        }
                    } else if (ev.type == EV_ABS) {
                        if (ev.code == ABS_MT_POSITION_Y) {
                            touch_y = (int)((long long)ev.value * H / abs_max_y[i]);
                            touch_down = 1;
                        } else if (ev.code == ABS_MT_TRACKING_ID && ev.value >= 0) {
                            touch_down = 1;
                        } else if (ev.code == ABS_MT_TRACKING_ID && ev.value == -1 && touch_down) {
                            touch_down = 0;
                            user_interacted = 1;
                            if (touch_y >= 515 && touch_y <= 605) confirmed = 1;
                            else if (touch_y >= 716 && touch_y < 964) {
                                int idx = (touch_y - 716) / 124;
                                if (idx >= 0 && idx < 2) { selected_os = idx; focus_idx = idx; }
                            } else if (touch_y >= 1020 && touch_y < 1092) { sync(); reboot(RB_AUTOBOOT); }
                            else if (touch_y >= 1092 && touch_y < 1164) { sync(); syscall(SYS_reboot, 0xfee1dead, 672274793, 0xa1b2c3d4, "bootloader"); }
                            else if (touch_y >= 1164 && touch_y <= 1240) { sync(); reboot(RB_POWER_OFF); }
                        }
                    } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH && ev.value == 0 && touch_down) {
                        touch_down = 0;
                        user_interacted = 1;
                        if (touch_y >= 515 && touch_y <= 605) confirmed = 1;
                        else if (touch_y >= 716 && touch_y < 964) {
                            int idx = (touch_y - 716) / 124;
                            if (idx >= 0 && idx < 2) { selected_os = idx; focus_idx = idx; }
                        } else if (touch_y >= 1020 && touch_y < 1092) { sync(); reboot(RB_AUTOBOOT); }
                        else if (touch_y >= 1092 && touch_y < 1164) { sync(); syscall(SYS_reboot, 0xfee1dead, 672274793, 0xa1b2c3d4, "bootloader"); }
                        else if (touch_y >= 1164 && touch_y <= 1240) { sync(); reboot(RB_POWER_OFF); }
                    }
                }
            }
        }
    }

    /* 60 FPS Official SVG SDF Vector Morph Animation (Android -> Selected OS) */
    for (int f = 0; f <= 48; f++) {
        render_morph_frame(selected_os, (float)f / 48.0f);
        blit_fb(fb_mem, finfo.line_length);
        ioctl(fb, FBIOPAN_DISPLAY, &vinfo);
        usleep(16000);
    }

    const char *os_ids[] = {"ubuntu-touch", "windows-arm64"};
    FILE *out = fopen("/run/g510-boot-choice", "w");
    if (out) { fprintf(out, "%s\n", os_ids[selected_os]); fclose(out); }

    munmap(fb_mem, finfo.smem_len);
    close(fb);
    return selected_os;
}
