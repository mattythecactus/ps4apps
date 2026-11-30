/* Lumen 1.04 — original PS4 homebrew shelf. OpenOrbis + SDL2.
   Wide title scan + 3D game-case tiles from each title's icon0.png.
   Not a clone of any other manager. */
#include <SDL2/SDL.h>
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <dirent.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_FAILURE_STRINGS
#include <stb/stb_image.h>

#define W 1920
#define H 1080
#define ASSETS "/app0/assets/"
#define MAX_TITLES 96
#define SELF_TID "DASH00001"
#define IW 160
#define IH 160

#define C_BG     0x0A0C10
#define C_GLASS  0x141820
#define C_PANEL  0x1A1F28
#define C_LINE   0x2A3140
#define C_TEXT   0xF2F0EA
#define C_DIM    0x8B93A3
#define C_MUTE   0x5A6270
#define C_GOLD   0xE8B86D
#define C_TEAL   0x7EC8C5
#define C_PLANK  0x1A1612
#define C_PLANK2 0x2A241C

static uint32_t *fb, *bgb, *T;
static SDL_Window *win;
static SDL_Surface *wsurf, *fbs;

static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline uint32_t mix(uint32_t a, uint32_t b, float t) {
    t = clampf(t, 0, 1);
    int r = (int)(((a >> 16) & 255) * (1 - t) + ((b >> 16) & 255) * t);
    int g = (int)(((a >> 8) & 255) * (1 - t) + ((b >> 8) & 255) * t);
    int bl = (int)((a & 255) * (1 - t) + (b & 255) * t);
    return (r << 16) | (g << 8) | bl;
}
static inline uint32_t shade(uint32_t c, float s) {
    s = clampf(s, 0, 1.6f);
    int r = (int)clampf(((c >> 16) & 255) * s, 0, 255);
    int g = (int)clampf(((c >> 8) & 255) * s, 0, 255);
    int b = (int)clampf((c & 255) * s, 0, 255);
    return (r << 16) | (g << 8) | b;
}
static inline void px(int x, int y, uint32_t c, float a) {
    if ((unsigned)x >= W || (unsigned)y >= H || a <= 0.004f) return;
    uint32_t *p = &T[y * W + x];
    if (a >= 0.996f) { *p = c; return; }
    uint32_t d = *p;
    int ia = (int)(a * 256);
    int r = ((d >> 16) & 255) + (((((c >> 16) & 255) - (int)((d >> 16) & 255)) * ia) >> 8);
    int g = ((d >> 8) & 255) + (((((c >> 8) & 255) - (int)((d >> 8) & 255)) * ia) >> 8);
    int b = (d & 255) + ((((c & 255) - (int)(d & 255)) * ia) >> 8);
    *p = (r << 16) | (g << 8) | b;
}
static void rect(int x, int y, int w, int h, uint32_t c, float a) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > W) w = W - x;
    if (y + h > H) h = H - y;
    if (w <= 0 || h <= 0) return;
    for (int j = y; j < y + h; j++) {
        if (a >= 0.996f) { uint32_t *p = &T[j * W + x]; for (int i = 0; i < w; i++) p[i] = c; }
        else for (int i = x; i < x + w; i++) px(i, j, c, a);
    }
}
static float sd_rr(float X, float Y, float cx, float cy, float hw, float hh, float r) {
    float qx = fabsf(X - cx) - (hw - r), qy = fabsf(Y - cy) - (hh - r);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    float in = fmaxf(qx, qy); if (in > 0) in = 0;
    return sqrtf(ox * ox + oy * oy) + in - r;
}
static void rrect(float x, float y, float w, float h, float r, uint32_t c, float a, float t) {
    float cx = x + w / 2, cy = y + h / 2, hw = w / 2, hh = h / 2;
    for (int j = (int)y - 1; j <= (int)(y + h) + 1; j++) {
        if (j < 0 || j >= H) continue;
        for (int i = (int)x - 1; i <= (int)(x + w) + 1; i++) {
            float d = sd_rr(i + 0.5f, j + 0.5f, cx, cy, hw, hh, r);
            float cv = t > 0 ? clampf(0.5f - (fabsf(d + t * 0.5f) - t * 0.5f), 0, 1) : clampf(0.5f - d, 0, 1);
            if (cv > 0) px(i, j, c, cv * a);
        }
    }
}

typedef struct { unsigned char *bmp; int w, h, xo, yo; float adv; } Glyph;
typedef struct { Glyph g[96]; } Font;
enum { F_CAP, F_LBL, F_BODY, F_TITLE, F_HERO, NF };
static Font fonts[NF];
static unsigned char *readfile(const char *p, long *n) {
    FILE *f = fopen(p, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); long s = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc((size_t)s + 1); if (!b) { fclose(f); return 0; }
    if (fread(b, 1, (size_t)s, f) != (size_t)s) {}
    b[s] = 0; fclose(f); if (n) *n = s; return b;
}
static void font_bake(Font *F, stbtt_fontinfo *fi, float pxh) {
    float sc = stbtt_ScaleForPixelHeight(fi, pxh * 1.28f);
    for (int c = 32; c < 127; c++) {
        Glyph *g = &F->g[c - 32]; int adv, lsb;
        stbtt_GetCodepointHMetrics(fi, c, &adv, &lsb); g->adv = adv * sc;
        g->bmp = stbtt_GetCodepointBitmap(fi, 0, sc, c, &g->w, &g->h, &g->xo, &g->yo);
    }
}
static void fonts_init(void) {
    static stbtt_fontinfo m, s;
    unsigned char *mb = readfile(ASSETS "Inter-Medium.ttf", 0);
    unsigned char *sb = readfile(ASSETS "Inter-SemiBold.ttf", 0);
    if (!mb || !sb) return;
    stbtt_InitFont(&m, mb, 0); stbtt_InitFont(&s, sb, 0);
    font_bake(&fonts[F_CAP], &s, 13);
    font_bake(&fonts[F_LBL], &m, 16);
    font_bake(&fonts[F_BODY], &m, 20);
    font_bake(&fonts[F_TITLE], &s, 28);
    font_bake(&fonts[F_HERO], &s, 52);
}
static float text_w(int f, const char *s) {
    float w = 0; Font *F = &fonts[f];
    for (; *s; s++) { int c = (unsigned char)*s; if (c < 32 || c > 126) c = '?'; w += F->g[c - 32].adv; }
    return w;
}
static void text(int f, float x, float y, const char *s, uint32_t col, float a) {
    Font *F = &fonts[f];
    for (; *s; s++) {
        int c = (unsigned char)*s; if (c < 32 || c > 126) c = '?';
        Glyph *g = &F->g[c - 32];
        if (g->bmp) {
            int gx = (int)(x + 0.5f) + g->xo, gy = (int)y + g->yo;
            for (int j = 0; j < g->h; j++) for (int i = 0; i < g->w; i++) {
                unsigned char v = g->bmp[j * g->w + i];
                if (v) px(gx + i, gy + j, col, a * v / 255.0f);
            }
        }
        x += g->adv;
    }
}
static void text_c(int f, float xc, float y, const char *s, uint32_t c, float a) {
    text(f, xc - text_w(f, s) / 2, y, s, c, a);
}
static void text_fit(int f, float x, float y, float maxw, const char *s, uint32_t c, float a) {
    char b[200]; snprintf(b, sizeof b, "%s", s);
    if (text_w(f, b) <= maxw) { text(f, x, y, b, c, a); return; }
    int n = (int)strlen(b);
    while (n > 1) {
        b[--n] = 0;
        char t[208]; snprintf(t, sizeof t, "%s...", b);
        if (text_w(f, t) <= maxw) { text(f, x, y, t, c, a); return; }
    }
}

typedef struct {
    char tid[12];
    char name[96];
    char note[112];
    char iconpath[256];
    uint32_t *icon;
    uint32_t avg, cover;
    int real, has_art;
} Title;

static Title titles[MAX_TITLES];
static int ntitle, scanned, roots_ok;
static char toast[128];
static uint32_t toast_until;
enum { SCR_SHELF, SCR_SETTINGS, SCR_ABOUT };
static int screen = SCR_SHELF, rail = 0, focus = 0, zone = 1;
static int set_row, user_id;

static void set_toast(const char *s) {
    snprintf(toast, sizeof toast, "%s", s);
    toast_until = SDL_GetTicks() + 2800;
}
static int exists(const char *p) {
    struct stat st; return p && p[0] && stat(p, &st) == 0;
}
static int is_tid(const char *s) {
    int n = 0;
    for (; s[n]; n++) if (!isalnum((unsigned char)s[n])) return 0;
    return n == 9;
}
static int tid_from_name(const char *name, char *tid) {
    char buf[80]; snprintf(buf, sizeof buf, "%s", name);
    char *dash = strchr(buf, '-');
    if (dash) *dash = 0;
    if (!is_tid(buf)) return 0;
    snprintf(tid, 12, "%s", buf);
    return 1;
}

static int sfo_get(const char *path, const char *key, char *out, int outn) {
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    unsigned char hdr[20];
    if (fread(hdr, 1, 20, f) != 20) { fclose(f); return 0; }
    if (hdr[0] || hdr[1] != 'P' || hdr[2] != 'S' || hdr[3] != 'F') { fclose(f); return 0; }
    uint32_t key_off = hdr[8] | (hdr[9] << 8) | (hdr[10] << 16) | (hdr[11] << 24);
    uint32_t data_off = hdr[12] | (hdr[13] << 8) | (hdr[14] << 16) | (hdr[15] << 24);
    uint32_t nent = hdr[16] | (hdr[17] << 8) | (hdr[18] << 16) | (hdr[19] << 24);
    if (nent > 128) { fclose(f); return 0; }
    for (uint32_t i = 0; i < nent; i++) {
        unsigned char e[16];
        if (fseek(f, 20 + (long)i * 16, SEEK_SET) != 0) break;
        if (fread(e, 1, 16, f) != 16) break;
        uint16_t ko = e[0] | (e[1] << 8);
        uint32_t len = e[4] | (e[5] << 8) | (e[6] << 16) | (e[7] << 24);
        uint32_t doff = e[12] | (e[13] << 8) | (e[14] << 16) | (e[15] << 24);
        char name[48]; memset(name, 0, sizeof name);
        if (fseek(f, (long)key_off + ko, SEEK_SET) != 0) continue;
        if (fread(name, 1, sizeof name - 1, f) == 0) continue;
        if (strcmp(name, key) != 0) continue;
        if (len >= (uint32_t)outn) len = (uint32_t)outn - 1;
        if (fseek(f, (long)data_off + doff, SEEK_SET) != 0) break;
        memset(out, 0, (size_t)outn);
        fread(out, 1, len, f);
        fclose(f);
        return 1;
    }
    fclose(f);
    return 0;
}

static const uint32_t FALLBACK[] = {
    0x2B3A4A, 0x3A2C28, 0x24363A, 0x3A3324, 0x2C2838, 0x24382C, 0x383024, 0x283328
};

static int find_sfo(const char *tid, const char *hint, char *out, int n) {
    char c[12][256]; int k = 0;
    if (hint && hint[0]) {
        snprintf(c[k++], 256, "%s/sce_sys/param.sfo", hint);
        snprintf(c[k++], 256, "%s/param.sfo", hint);
    }
    snprintf(c[k++], 256, "/user/app/%s/sce_sys/param.sfo", tid);
    snprintf(c[k++], 256, "/user/appmeta/%s/sce_sys/param.sfo", tid);
    snprintf(c[k++], 256, "/user/appmeta/%s/param.sfo", tid);
    snprintf(c[k++], 256, "/mnt/ext0/user/app/%s/sce_sys/param.sfo", tid);
    snprintf(c[k++], 256, "/mnt/ext0/user/appmeta/%s/param.sfo", tid);
    snprintf(c[k++], 256, "/mnt/ext1/user/app/%s/sce_sys/param.sfo", tid);
    snprintf(c[k++], 256, "/system_data/priv/appmeta/%s/param.sfo", tid);
    snprintf(c[k++], 256, "/mnt/sandbox/pfsmnt/%s-app0/sce_sys/param.sfo", tid);
    snprintf(c[k++], 256, "/user/data/%s/sce_sys/param.sfo", tid);
    for (int i = 0; i < k; i++) if (exists(c[i])) { snprintf(out, n, "%s", c[i]); return 1; }
    return 0;
}
static int find_icon(const char *tid, const char *hint, char *out, int n) {
    char c[14][256]; int k = 0;
    if (hint && hint[0]) {
        snprintf(c[k++], 256, "%s/sce_sys/icon0.png", hint);
        snprintf(c[k++], 256, "%s/icon0.png", hint);
    }
    snprintf(c[k++], 256, "/user/app/%s/sce_sys/icon0.png", tid);
    snprintf(c[k++], 256, "/user/appmeta/%s/icon0.png", tid);
    snprintf(c[k++], 256, "/user/appmeta/%s/sce_sys/icon0.png", tid);
    snprintf(c[k++], 256, "/mnt/ext0/user/app/%s/sce_sys/icon0.png", tid);
    snprintf(c[k++], 256, "/mnt/ext0/user/appmeta/%s/icon0.png", tid);
    snprintf(c[k++], 256, "/mnt/ext1/user/app/%s/sce_sys/icon0.png", tid);
    snprintf(c[k++], 256, "/system_data/priv/appmeta/%s/icon0.png", tid);
    snprintf(c[k++], 256, "/mnt/sandbox/pfsmnt/%s-app0/sce_sys/icon0.png", tid);
    snprintf(c[k++], 256, "/user/data/%s/sce_sys/icon0.png", tid);
    for (int usb = 0; usb < 8 && k < 14; usb++)
        snprintf(c[k++], 256, "/mnt/usb%d/user/app/%s/sce_sys/icon0.png", usb, tid);
    for (int i = 0; i < k; i++) if (exists(c[i])) { snprintf(out, n, "%s", c[i]); return 1; }
    return 0;
}

static void paint_fallback_icon(Title *t, int idx) {
    t->icon = (uint32_t *)malloc((size_t)IW * IH * 4);
    if (!t->icon) return;
    uint32_t a = FALLBACK[idx % 8], b = mix(a, C_GOLD, 0.25f);
    t->cover = t->avg = a;
    for (int y = 0; y < IH; y++) for (int x = 0; x < IW; x++) {
        float u = x / (float)(IW - 1), v = y / (float)(IH - 1);
        uint32_t c = mix(a, b, 0.35f + 0.4f * u * (1 - v));
        if (((x + y + idx * 13) / 18) & 1) c = mix(c, 0x0B0D12, 0.18f);
        float dx = u - 0.5f, dy = v - 0.42f;
        if (dx * dx + dy * dy < 0.045f) c = mix(c, C_TEXT, 0.22f);
        t->icon[y * IW + x] = c;
    }
}

static void load_icon(Title *t, const char *path, int idx) {
    t->has_art = 0;
    if (path && path[0]) {
        int w = 0, h = 0, n = 0;
        unsigned char *p = stbi_load(path, &w, &h, &n, 4);
        if (p && w > 0 && h > 0) {
            t->icon = (uint32_t *)malloc((size_t)IW * IH * 4);
            if (t->icon) {
                unsigned ar = 0, ag = 0, ab = 0;
                for (int y = 0; y < IH; y++) for (int x = 0; x < IW; x++) {
                    int sx = x * w / IW, sy = y * h / IH;
                    unsigned char *q = p + ((sy * w + sx) * 4);
                    t->icon[y * IW + x] = (q[0] << 16) | (q[1] << 8) | q[2];
                    ar += q[0]; ag += q[1]; ab += q[2];
                }
                int pix = IW * IH;
                t->avg = ((ar / pix) << 16) | ((ag / pix) << 8) | (ab / pix);
                t->cover = t->avg;
                t->has_art = 1;
                snprintf(t->iconpath, sizeof t->iconpath, "%s", path);
            }
            stbi_image_free(p);
            return;
        }
        if (p) stbi_image_free(p);
    }
    paint_fallback_icon(t, idx);
}

static Title *add_title(const char *tid, const char *name, const char *note, const char *hint, int real) {
    if (ntitle >= MAX_TITLES) return 0;
    if (strcmp(tid, SELF_TID) == 0) return 0;
    for (int i = 0; i < ntitle; i++) {
        if (strcmp(titles[i].tid, tid) == 0) {
            if (real && !titles[i].real) titles[i].real = 1;
            if (name && name[0] && titles[i].name[0] == 0) snprintf(titles[i].name, sizeof titles[i].name, "%s", name);
            if (!titles[i].has_art) {
                char ip[256];
                if (find_icon(tid, hint, ip, sizeof ip)) load_icon(&titles[i], ip, i);
            }
            return &titles[i];
        }
    }
    Title *t = &titles[ntitle];
    memset(t, 0, sizeof *t);
    snprintf(t->tid, sizeof t->tid, "%s", tid);
    snprintf(t->name, sizeof t->name, "%s", name && name[0] ? name : tid);
    snprintf(t->note, sizeof t->note, "%s", note ? note : "");
    t->real = real;
    char ip[256];
    find_icon(tid, hint, ip, sizeof ip);
    load_icon(t, ip, ntitle);
    ntitle++;
    return t;
}

static void add_placeholders(void) {
    static const char *rows[][3] = {
        {"SHELF001", "North Quay", "Preview case — not installed"},
        {"SHELF002", "Amber Line", "Preview case — not installed"},
        {"SHELF003", "Kite Field", "Preview case — not installed"},
        {"SHELF004", "Iron Garden", "Preview case — not installed"},
        {"SHELF005", "Low Tide", "Preview case — not installed"},
        {"SHELF006", "Maple Switch", "Preview case — not installed"},
    };
    for (int i = 0; i < 6; i++) add_title(rows[i][0], rows[i][1], rows[i][2], 0, 0);
}

static void scan_root(const char *root) {
    DIR *d = opendir(root); if (!d) return;
    roots_ok++;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char tid[12];
        if (!tid_from_name(e->d_name, tid)) continue;
        char hint[320], sfo[320], name[96], note[112];
        snprintf(hint, sizeof hint, "%s/%s", root, e->d_name);
        if (!find_sfo(tid, hint, sfo, sizeof sfo) || !sfo_get(sfo, "TITLE", name, (int)sizeof name))
            snprintf(name, sizeof name, "%s", tid);
        snprintf(note, sizeof note, "Found in %s", root);
        add_title(tid, name, note, hint, 1);
    }
    closedir(d);
}

static int name_cmp(const void *a, const void *b) {
    const Title *x = (const Title *)a, *y = (const Title *)b;
    return strcasecmp(x->name, y->name);
}

static void shelf_load(void) {
    for (int i = 0; i < ntitle; i++) { free(titles[i].icon); titles[i].icon = 0; }
    ntitle = 0; scanned = 0; roots_ok = 0;
    static const char *roots[] = {
        "/user/app",
        "/user/appmeta",
        "/user/data",
        "/mnt/ext0/user/app",
        "/mnt/ext0/user/appmeta",
        "/mnt/ext0/user/data",
        "/mnt/ext1/user/app",
        "/mnt/ext1/user/appmeta",
        "/system_data/priv/appmeta",
        "/mnt/sandbox/pfsmnt",
        "/data/app",
        "/mnt/disc/app",
    };
    for (int i = 0; i < (int)(sizeof roots / sizeof roots[0]); i++) scan_root(roots[i]);
    char usb[64];
    for (int u = 0; u < 8; u++) {
        snprintf(usb, sizeof usb, "/mnt/usb%d/user/app", u); scan_root(usb);
        snprintf(usb, sizeof usb, "/mnt/usb%d/user/appmeta", u); scan_root(usb);
        snprintf(usb, sizeof usb, "/mnt/usb%d/user/data", u); scan_root(usb);
    }
    if (ntitle == 0) add_placeholders();
    else { qsort(titles, (size_t)ntitle, sizeof titles[0], name_cmp); scanned = ntitle; }
    if (focus >= ntitle) focus = ntitle ? ntitle - 1 : 0;
}

static void try_launch(const Title *t) {
    if (!t->real) { set_toast("Preview case — live launch is for scanned titles"); return; }
    LncAppParam p;
    memset(&p, 0, sizeof p);
    p.size = sizeof(LncAppParam);
    p.user_id = (uint32_t)user_id;
    p.LaunchAppCheck_flag = LaunchApp_None;
    typedef int32_t (*launch_fn)(const char *, const char *[], LncAppParam *);
    int r = ((launch_fn)sceSystemServiceLaunchApp)(t->tid, NULL, &p);
    char m[96];
    if (r == 0) snprintf(m, sizeof m, "Opening %s", t->name);
    else snprintf(m, sizeof m, "Launch returned %d", r);
    set_toast(m);
}

static void build_bg(void) {
    T = bgb;
    for (int y = 0; y < H; y++) {
        float t = y / (float)(H - 1);
        uint32_t c = ((int)(9 + t * 12) << 16) | ((int)(11 + t * 8) << 8) | (int)(16 + (1 - t) * 10);
        rect(0, y, W, 1, c, 1);
    }
    for (int y = 70; y < 380; y++)
        rect(0, y, 7, 1, C_GOLD, 0.16f * (1.f - fabsf((y - 220) / 180.f)));
}

static void rail_icon(float cx, float cy, int kind, int on) {
    uint32_t c = on ? C_GOLD : C_DIM;
    if (kind == 0) {
        rect((int)cx - 12, (int)cy - 14, 8, 22, c, 1);
        rect((int)cx - 4, (int)cy - 16, 16, 24, mix(c, C_TEXT, 0.2f), 1);
    } else if (kind == 1) {
        rect((int)cx - 14, (int)cy - 8, 28, 3, c, 1);
        rect((int)cx - 14, (int)cy - 1, 20, 3, c, 0.8f);
        rect((int)cx - 14, (int)cy + 6, 24, 3, c, 0.6f);
    } else {
        rrect(cx - 11, cy - 14, 22, 26, 5, c, 0, 2);
        rect((int)cx - 1, (int)cy - 6, 3, 3, c, 1);
        rect((int)cx - 1, (int)cy - 1, 3, 11, c, 1);
    }
}

static uint32_t icon_at(const Title *t, float u, float v) {
    if (!t->icon) return t->cover ? t->cover : FALLBACK[0];
    int x = (int)clampf(u * (IW - 1), 0, IW - 1);
    int y = (int)clampf(v * (IH - 1), 0, IH - 1);
    return t->icon[y * IW + x];
}

/* Standing Blu-ray-style case: spine, front art, top/right thickness, shelf shadow. */
static void draw_case(float x, float y, float w, float h, const Title *t, int on) {
    float spine = fmaxf(16, w * 0.09f);
    float depth = fmaxf(10, w * 0.07f);
    float fy = y + depth;
    float fh = h - depth - 14;
    int sx = (int)x, sy = (int)fy, sh = (int)fh;
    int fx = (int)(x + spine);
    int fw = (int)(w - spine - depth * 0.35f);
    if (fw < 8 || sh < 8) return;

    rect((int)(x + 10), (int)(y + h - 16), (int)(w - 8), 14, 0x000000, on ? 0.42f : 0.28f);

    uint32_t topc = shade(t->avg ? t->avg : t->cover, 1.15f);
    for (int i = 0; i < (int)depth; i++) {
        float k = i / depth;
        rect(fx + i, (int)(y + i), fw - (int)(depth * 0.2f), 1, mix(topc, C_TEXT, 0.08f + 0.12f * k), 1);
    }
    uint32_t edge = shade(t->avg ? t->avg : t->cover, 0.55f);
    for (int i = 0; i < (int)depth; i++)
        rect(fx + fw + i - 1, sy + (int)(i * 0.45f), 2, sh - (int)(i * 0.2f), mix(edge, C_LINE, 0.2f), 1);

    uint32_t sp = shade(t->avg ? t->avg : t->cover, 0.38f);
    rect(sx, sy, (int)spine, sh, sp, 1);
    rect(sx + 2, sy + 6, 3, sh - 12, 0xFFFFFF, 0.10f);
    rect(sx + (int)spine - 2, sy, 2, sh, 0x000000, 0.35f);

    if (on) {
        for (int k = 4; k >= 1; k--)
            rect(fx - k * 3, sy - k * 3, fw + k * 6, sh + k * 6, C_GOLD, 0.04f * k);
    }

    for (int j = 0; j < sh; j++) {
        float v = sh > 1 ? j / (float)(sh - 1) : 0;
        float gloss = (j < sh / 6) ? 0.10f : 0;
        for (int i = 0; i < fw; i++) {
            float u = fw > 1 ? i / (float)(fw - 1) : 0;
            uint32_t c = icon_at(t, u, v);
            float lit = 0.70f + 0.30f * u - 0.08f * v;
            if (on) lit += 0.05f;
            c = shade(c, lit);
            if (gloss) c = mix(c, 0xFFFFFF, gloss * (1 - u * 0.3f));
            px(fx + i, sy + j, c, 1);
        }
    }
    rect(fx, sy, fw, 2, 0xFFFFFF, 0.18f);
    rect(fx, sy + sh - 2, fw, 2, 0x000000, 0.35f);
    if (on) {
        rect(fx - 2, sy - 2, fw + 4, 3, C_GOLD, 0.95f);
        rect(fx - 2, sy + sh - 1, fw + 4, 3, C_GOLD, 0.95f);
        rect(fx - 2, sy, 3, sh, C_GOLD, 0.85f);
        rect(fx + fw - 1, sy, 3, sh, C_GOLD, 0.85f);
    }
    if (!t->has_art) {
        text_c(F_CAP, fx + fw / 2.f, sy + sh * 0.78f, t->tid, C_TEXT, 0.7f);
        if (!t->real) text_c(F_CAP, fx + fw / 2.f, sy + sh * 0.88f, "PREVIEW", C_TEAL, 0.85f);
    }
}

static void draw_shelf(void) {
    memcpy(fb, bgb, (size_t)W * H * 4); T = fb;
    text(F_HERO, 40, 70, "Lumen", C_TEXT, 1);
    text(F_LBL, 200, 64, "CASE SHELF", C_DIM, 1);
    if (scanned > 0) {
        char b[80]; snprintf(b, sizeof b, "%d titles   %d roots open   v1.04", scanned, roots_ok);
        text(F_LBL, 200, 88, b, C_TEAL, 1);
    } else {
        text(F_LBL, 200, 88, "No TITLE_ID folders yet — preview cases   v1.04", C_MUTE, 1);
    }

    rrect(24, 140, 84, 300, 18, C_GLASS, 0.86f, 0);
    rrect(24, 140, 84, 300, 18, C_LINE, 0.5f, 1);
    const char *labs[3] = { "Shelf", "Setup", "About" };
    for (int i = 0; i < 3; i++) {
        float cy = 192 + i * 86;
        int on = (zone == 0 && rail == i);
        if (on) rrect(34, cy - 26, 64, 52, 12, C_PANEL, 1, 0);
        rail_icon(66, cy - 6, i, on);
        text_c(F_CAP, 66, cy + 20, labs[i], on ? C_GOLD : C_MUTE, 1);
    }

    if (screen == SCR_SETTINGS) {
        rrect(140, 140, 1720, 800, 20, C_GLASS, 0.8f, 0);
        text(F_TITLE, 180, 200, "Setup", C_TEXT, 1);
        text(F_BODY, 180, 246, "v1.04  —  scan is live; nothing here writes settings.", C_DIM, 1);
        const char *rows[] = {
            "Look: standing game cases with icon0 art",
            "Scan: /user/app  /mnt/ext0  /mnt/usb*  /user/data  appmeta  pfsmnt",
            "Launch: sceSystemServiceLaunchApp on scanned TITLE_IDs",
            "Triangle: rescan   L1/R1: jump the shelf"
        };
        for (int i = 0; i < 4; i++) {
            int on = set_row == i;
            rrect(180, 300 + i * 70, 1540, 58, 10, on ? C_PANEL : C_BG, on ? 0.9f : 0.3f, 0);
            if (on) rrect(180, 300 + i * 70, 1540, 58, 10, C_GOLD, 0.65f, 1.5f);
            text(F_BODY, 208, 336 + i * 70, rows[i], on ? C_TEXT : C_DIM, 1);
        }
    } else if (screen == SCR_ABOUT) {
        rrect(140, 140, 1720, 800, 20, C_GLASS, 0.8f, 0);
        text(F_TITLE, 180, 200, "About Lumen", C_TEXT, 1);
        text(F_BODY, 180, 260, "Original homebrew shelf. TITLE_ID DASH00001   VERSION 1.04", C_GOLD, 1);
        text(F_BODY, 180, 310, "Lists installed TITLE_IDs from internal HDD, extended storage, and USB app folders.", C_DIM, 1);
        text(F_BODY, 180, 350, "Cases use each title's own icon0.png. No copied manager UI or code.", C_DIM, 1);
        text(F_BODY, 180, 420, "Inter typeface — SIL Open Font License.", C_MUTE, 1);
    } else {
        /* shelf plank */
        rect(130, 668, 1760, 36, C_PLANK, 1);
        rect(130, 668, 1760, 6, C_PLANK2, 1);
        rect(130, 698, 1760, 6, 0x000000, 0.35f);

        if (ntitle <= 0) {
            text(F_TITLE, 180, 400, "Shelf is empty", C_TEXT, 1);
        } else {
            float tw = 236, th = 360, gap = 36;
            float origin = 150;
            if (ntitle * (tw + gap) > 1700) origin = 150 - focus * (tw + gap) + 480;
            for (int i = 0; i < ntitle; i++) {
                int on = (zone == 1 && i == focus);
                float s = on ? 1.10f : 0.94f;
                float dw = tw * s, dh = th * s;
                float x = origin + i * (tw + gap);
                float y = 250 - (on ? 18 : 0);
                if (x > 1920 || x + dw < 120) continue;
                draw_case(x - (dw - tw) / 2, y - (dh - th) / 2, dw, dh, &titles[i], on);
            }
            const Title *t = &titles[focus];
            rrect(130, 760, 1760, 220, 16, C_GLASS, 0.82f, 0);
            text(F_TITLE, 170, 812, t->name, C_TEXT, 1);
            text(F_BODY, 170, 854, t->tid, C_GOLD, 1);
            text(F_BODY, 170, 894, t->note, C_DIM, 1);
            if (t->has_art) text_fit(F_LBL, 170, 932, 1600, t->iconpath, C_MUTE, 1);
            else text(F_LBL, 170, 932, t->real ? "No icon0.png — color case" : "Preview case", C_MUTE, 1);
            text(F_LBL, 170, 960, t->real ? "X opens this title" : "X is preview-only until a real TITLE_ID is scanned", C_MUTE, 1);
        }
    }

    text(F_CAP, 40, 1046, "D-PAD / STICK  move     X  open     O  back     TRIANGLE  rescan     OPTIONS  setup     L1 R1  jump", C_MUTE, 1);
    if (SDL_GetTicks() < toast_until && toast[0]) {
        float tw = text_w(F_BODY, toast) + 48;
        rrect(960 - tw / 2, 994, tw, 44, 10, C_PANEL, 0.95f, 0);
        rrect(960 - tw / 2, 994, tw, 44, 10, C_GOLD, 0.55f, 1);
        text_c(F_BODY, 960, 1022, toast, C_TEXT, 1);
    }
}

static void present(void) { SDL_BlitSurface(fbs, NULL, wsurf, NULL); SDL_UpdateWindowSurface(win); }

enum { B_X = 0, B_O, B_SQ, B_TRI, B_L1, B_R1, B_SHARE, B_OPT, B_L3, B_R3, B_UP = 13, B_DN, B_LT, B_RT };

static float axis(SDL_Joystick *j, int a) {
    if (!j) return 0;
    float v = SDL_JoystickGetAxis(j, a) / 32767.0f;
    float dz = 0.28f;
    if (fabsf(v) < dz) return 0;
    return (v > 0 ? v - dz : v + dz) / (1 - dz);
}
static void go_screen(int s) {
    screen = s;
    if (s == SCR_SHELF) { zone = 1; rail = 0; }
    else zone = 0;
    if (s == SCR_SETTINGS) set_row = 0;
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    sceSystemServiceHideSplashScreen();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK) != 0) { for (;;) {} }
    win = SDL_CreateWindow("Lumen", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, W, H, 0);
    if (!win) for (;;) {}
    wsurf = SDL_GetWindowSurface(win);
    fb = malloc((size_t)W * H * 4); bgb = malloc((size_t)W * H * 4); T = fb;
    if (!fb || !bgb) for (;;) {}
    fbs = SDL_CreateRGBSurfaceWithFormatFrom(fb, W, H, 32, W * 4, SDL_PIXELFORMAT_RGB888);
    fonts_init();
    if (sceUserServiceGetInitialUser(&user_id) != 0) user_id = 0;
    shelf_load();
    build_bg();
    SDL_Joystick *pad = SDL_NumJoysticks() > 0 ? SDL_JoystickOpen(0) : 0;
    if (scanned > 0) { char m[64]; snprintf(m, sizeof m, "Found %d titles", scanned); set_toast(m); }
    else set_toast("Preview cases ready — plug storage if the shelf is empty");

    Uint32 last = SDL_GetTicks();
    int held[17] = {0};
    Uint32 rep = 0;
    float stick_acc = 0;
    for (;;) {
        Uint32 now = SDL_GetTicks();
        float dt = (now - last) / 1000.0f; if (dt > 0.1f) dt = 0.1f; last = now;
        int pr[17] = {0};
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) goto out;
            if (ev.type == SDL_JOYBUTTONDOWN && ev.jbutton.button < 17) {
                pr[ev.jbutton.button] = 1; held[ev.jbutton.button] = 1; rep = now + 320;
            }
            if (ev.type == SDL_JOYBUTTONUP && ev.jbutton.button < 17) held[ev.jbutton.button] = 0;
        }
        int dx = 0, dy = 0;
        if (pr[B_LT]) dx = -1; if (pr[B_RT]) dx = 1;
        if (pr[B_UP]) dy = -1; if (pr[B_DN]) dy = 1;
        if (!dx && !dy && now > rep && (held[B_LT] || held[B_RT] || held[B_UP] || held[B_DN])) {
            rep = now + 90;
            dx = held[B_LT] ? -1 : held[B_RT] ? 1 : 0;
            dy = held[B_UP] ? -1 : held[B_DN] ? 1 : 0;
        }
        float lx = axis(pad, 0), ly = axis(pad, 1);
        stick_acc += (fabsf(lx) > fabsf(ly) ? lx : ly) * dt * 9;
        if (stick_acc > 1) { stick_acc -= 1; if (fabsf(lx) > fabsf(ly)) dx = 1; else dy = 1; }
        if (stick_acc < -1) { stick_acc += 1; if (fabsf(lx) > fabsf(ly)) dx = -1; else dy = -1; }

        if (pr[B_OPT]) go_screen(screen == SCR_SETTINGS ? SCR_SHELF : SCR_SETTINGS);
        if (pr[B_TRI]) { shelf_load(); set_toast(scanned ? "Rescanned titles" : "Rescan found no titles"); }

        if (screen == SCR_SHELF) {
            if (zone == 0) {
                rail = (rail + dy + 3) % 3;
                if (dx > 0 && rail == 0) zone = 1;
                if (pr[B_X]) {
                    if (rail == 0) zone = 1;
                    else if (rail == 1) go_screen(SCR_SETTINGS);
                    else go_screen(SCR_ABOUT);
                }
            } else {
                if (pr[B_L1]) { focus -= 5; if (focus < 0) focus = 0; }
                if (pr[B_R1]) { focus += 5; if (focus >= ntitle) focus = ntitle - 1; }
                if (dx) { focus += dx; if (focus < 0) { focus = 0; zone = 0; rail = 0; } if (focus >= ntitle) focus = ntitle - 1; }
                if (dy < 0) { zone = 0; rail = 0; }
                if (pr[B_X] && ntitle) try_launch(&titles[focus]);
                if (pr[B_O]) { zone = 0; rail = 0; }
            }
        } else if (screen == SCR_SETTINGS) {
            set_row = (set_row + dy + 4) % 4;
            if (pr[B_X]) set_toast("Setup is a stub");
            if (pr[B_O]) go_screen(SCR_SHELF);
        } else {
            if (pr[B_O] || pr[B_X]) go_screen(SCR_SHELF);
        }

        draw_shelf();
        present();
        Uint32 el = SDL_GetTicks() - now;
        if (el < 16) SDL_Delay(16 - (int)el);
    }
out:
    SDL_Quit();
    return 0;
}
