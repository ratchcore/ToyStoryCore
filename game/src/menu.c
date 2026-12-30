/* Modern start menu for Toy Story 2 (SLES-02406). It is drawn over the game's own title menu and
 * can be used with the mouse. The game stays in charge: the menu sets the selection and the
 * result of the game's own menu routine, so starting, options, memory card and film viewer run
 * exactly as before. Two own pages add the volumes, the keys and the picture settings. The
 * "Drücke Enter" screen before it is drawn in the same style and takes a click, and so is the
 * pause menu in a level: a see-through panel over the game.
 *
 * Optional picture: menu_hintergrund.bmp next to the program (1146x864, with the four entries
 * and the hint already in it). Without it a starry sky and own lettering are drawn. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <windows.h>
#include <SDL3/SDL.h>

#include "cpu_state.h"
#include "mod_plugins.h"
#include "host_overlay.h"
#include "savestate.h"
#include <time.h>
#include "menu.h"

void psx_gl_overlay_image(const uint32_t* px, int ow, int oh, int ww, int wh);   /* GL renderer */

/* The game's title menu (overlay code, routine at 800D8D78). */
#define CALL_AT    0x800D9084u   /* draws the first entry, once per picture */
#define CALL_OLD   0x0C035DCEu   /* jal 800D7738 */
#define RESULT     0x800E68ACu   /* 0 open, 2 start, 3 options, 4 memory card, 5 films */
#define LEAVING    0x800E68D8u   /* countdown after accepting */
#define CONTINUE   0x800A1808u   /* set: the first entry reads "Spiel fortsetzen" */
#define VOL_MUSIC  0x800C19CDu   /* 0..10 */
#define VOL_SOUND  0x800C19CEu

/* Own routine in free guest memory, called instead of CALL_OLD (see the list below). */
#define CAVE       0x8000D000u
#define M_COUNT    0x8000D0C0u   /* pictures of the title menu */
#define M_SEL      0x8000D0C4u   /* height of the selected entry: 120, 140, 160, 180 */
#define M_WANT     0x8000D0C8u   /* height to select */
#define M_HOLD     0x8000D0CCu   /* keep the idle demo from starting */
#define M_APPLY    0x8000D0D0u   /* hand the volumes to the sound chip */
#define M_TEST     0x8000D0F0u   /* TS2_MENU_TEST only: x | y<<16 in 0..999, then clicks */

static const uint32_t cave_code[] = {
    0x3C088001,              /*  lui t0,0x8001                   */
    0x8D09D0C0, 0x8D0AD0C8, 0x8D0BD0CC, /* lw t1,count; t2,want; t3,hold */
    0x25290001, 0xAD09D0C0,  /*  count++                         */
    0x11400003, 0x00000000,  /*  beq t2,zero,+3                  */
    0x0140A021, 0xAD00D0C8,  /*  s4 = want; want = 0             */
    0x11600002, 0x00000000,  /*  beq t3,zero,+2                  */
    0x24150040,              /*  s5 = 64 (idle time)             */
    0xAD14D0C4,              /*  sel = s4                        */
    0x8D0AD0D0, 0x00000000,  /*  lw t2,apply                     */
    0x11400011, 0x00000000,  /*  beq t2,zero,done                */
    0xAD00D0D0,              /*  apply = 0                       */
    0xAD04D0D4, 0xAD05D0D8, 0xAD06D0DC, 0xAD1FD0E0, /* save a0-a2, ra */
    0x3C09800C, 0x912419CD, 0x912519CE, /* a0 = music; a1 = sound */
    0x0C01CCE7, 0x00000000,  /*  jal 8007339C                    */
    0x3C088001,
    0x8D04D0D4, 0x8D05D0D8, 0x8D06D0DC, 0x8D1FD0E0,
    0x00000000,
    0x08035DCE, 0x00000000,  /*  done: j 800D7738                */
};

/* The screen before it ("Drücke Start", routine at 800DA2C4). Accepting it: RESULT = 2. */
#define T_CALL_AT  0x800DA3BCu   /* once per picture */
#define T_CALL_OLD 0x0C011B64u   /* jal 80046D90 */
#define T_CAVE     0x8000D100u
#define T_COUNT    0x8000D0E4u
#define T_HOLD     0x8000D0E8u   /* keep the idle demo from starting */
#define T_READY    0x8000D0ECu   /* the screen waits for the player */

static const uint32_t title_code[] = {
    0x3C088001,              /*  lui t0,0x8001                   */
    0x8D09D0E4, 0x8D0AD0E8,  /*  lw t1,count; lw t2,hold         */
    0x25290001, 0xAD09D0E4,  /*  count++                         */
    0xAD11D0EC,              /*  ready = s1                      */
    0x11400002, 0x00000000,  /*  beq t2,zero,+2                  */
    0x24100040,              /*  s0 = 64 (idle time)             */
    0x08011B64, 0x00000000,  /*  j 80046D90                      */
};

/* The pause menu in a level: its logic runs at 80074648, once per picture. */
#define P_AT      0x80074648u
#define P_OLD0    0x3C02800Au   /* lui v0,0x800A */
#define P_OLD1    0x94421868u   /* lhu v0,6248(v0) */
#define P_CAVE    0x8000D200u
#define P_COUNT   0x8000D2C0u
#define P_VOLREQ  0x8000D2C4u   /* show these volumes now: */
#define P_MUSIC   0x8000D2C8u
#define P_SOUND   0x8000D2CCu
#define P_PAD     0x8000D2D0u   /* buttons to press once */
#define PAUSED    0x800A14DCu   /* half */
#define P_CURSOR  0x800A194Cu   /* half */
#define P_SUB     0x800A1A0Cu   /* half: 0 entries, 2 volume, 3 "leave level?" */
#define CAMERA_FLAGS 0x800C19CCu   /* bit 6: the camera is "active" */
#define PAD_CROSS 16384u

static const uint32_t pause_code[] = {
    0x3C088001, 0x8D09D2C0, 0x8D0AD2C4, 0x25290001, 0xAD09D2C0,   /* count++ */
    0x11400009, 0x00000000,                                        /* volumes asked for? */
    0x8D0BD2C8, 0x8D0CD2CC, 0xAF8B03C8, 0xAF8C03BC,                /* the game's two sliders */
    0x240B0002, 0x3C0C800A, 0xA58B1A0C, 0xAD00D2C4,                /* volume page: applies them */
    0x8D0AD2D0, 0x00000000, 0x1140000A, 0x00000000,                /* a button to press? */
    0x3C0B800A, 0x956C1868, 0x956D15CC, 0x018A6025, 0xA56C1868,
    0x01407027, 0x01AE6824, 0xA56D15CC, 0xAD00D2D0,                /* set now, clear "before" */
    0x3C02800A, 0x94421868, 0x0801D194, 0x00000000,                /* the two replaced words */
};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REF_W 1146
#define REF_H 864
#define MAX_W 1920

enum { PAGE_TITLE = 4, PAGE_MAIN = 0, PAGE_OPTIONS = 1, PAGE_VIDEO = 2, PAGE_KEYS = 3,
       PAGE_PAUSE = 5, PAGE_CONFIRM = 6, PAGE_STATES = 7, PAGE_SKINS = 8 };
#define ST_SLOTS SAVESTATE_SLOTS                     /* the slots of F7 */
#define ST_CARD  ST_SLOTS                            /* the game's memory card screen */
#define ST_BACK  (ST_SLOTS + 1)
enum { ROW_LINK, ROW_SLIDER, ROW_CHOICE, ROW_OFF };
typedef struct { const char* name; int kind; char value[64]; int level; } Row;

/* Shared between the emulation thread (state, input) and the drawing thread. */
static volatile int m_active, m_page, m_sel, m_hover = -1, m_continue, m_leaving;
static volatile int m_music, m_sound, m_dirty = 1;
static volatile int m_paused;       /* the pages belong to the pause menu */
static volatile int m_camera, m_confirm_quit;
static volatile LONG m_view_w = 1920, m_view_h = 1080;   /* size of the last drawn picture */

/* ---------------------------------------------------------------- picture settings */
static PsxHostVideoSettings video;

static void video_file(char* out, size_t n)
{
    const char* base = SDL_GetBasePath();
    snprintf(out, n, "%sgrafik.ini", base ? base : "");
}

static void video_save(void)
{
    char path[1024]; video_file(path, sizeof path);
    FILE* f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "fullscreen=%d\ntexture_filter=%d\nantialiasing=%d\nscanlines=%d\nstrength=%d\n",
            video.fullscreen, video.texture_filter, video.present_linear, video.scanlines,
            video.scanline_strength_pct);
    fclose(f);
}

/* What was chosen in the menu earlier wins over the launcher's defaults. */
static void video_load(void)
{
    static int done;
    if (done) return;
    done = 1;
    psx_video_current(&video);
    char path[1024]; video_file(path, sizeof path);
    FILE* f = fopen(path, "r");
    if (!f) return;
    char key[32]; int v, changed = 0;
    while (fscanf(f, " %31[a-z_]=%d", key, &v) == 2) {
        if (!strcmp(key, "fullscreen") && v >= 0 && v <= 1) video.fullscreen = v, changed = 1;
        else if (!strcmp(key, "texture_filter") && v >= 0 && v <= 3) video.texture_filter = v, changed = 1;
        else if (!strcmp(key, "antialiasing") && v >= 0 && v <= 1) video.present_linear = v, changed = 1;
        else if (!strcmp(key, "scanlines") && v >= 0 && v <= 1) video.scanlines = v, changed = 1;
        else if (!strcmp(key, "strength") && v >= 0 && v <= 100) video.scanline_strength_pct = v;
    }
    fclose(f);
    if (changed) psx_video_apply_live(&video);
}

/* ---------------------------------------------------------------- save states (as with F7) */
static uint32_t st_thumb[ST_SLOTS][SAVESTATE_THUMB_W * SAVESTATE_THUMB_H];
static char st_when[ST_SLOTS][32];
static int st_used[ST_SLOTS], st_pic[ST_SLOTS];
static volatile int m_loaded;   /* a state was asked for: the counters in guest memory jump */

static void states_read(void)
{
    for (int i = 0; i < ST_SLOTS; ++i) {
        st_used[i] = savestate_slot_exists(i) && savestate_slot_compatible(i, NULL, 0);
        st_pic[i] = st_used[i] && savestate_read_thumb(i, st_thumb[i], SAVESTATE_THUMB_W, SAVESTATE_THUMB_H);
        st_when[i][0] = 0;
        int64_t t;
        if (st_used[i] && savestate_slot_mtime(i, &t)) {
            const time_t when = (time_t)t;
            const struct tm* tm = localtime(&when);
            if (tm) strftime(st_when[i], sizeof st_when[i], "%d.%m.  %H:%M", tm);
        }
    }
}

/* ---------------------------------------------------------------- pages */
#define SKIN_LEVEL 10            /* from this level on the red robot can be worn */
static volatile int x_level;     /* Buzz's level, see below */
static int skin_red(void);

static int rows_of(int page, Row* r)
{
    int n = 0;
#define ADD(nm, k) (r[n].name = (nm), r[n].kind = (k), r[n].value[0] = 0, r[n].level = 0, n++)
    if (page == PAGE_STATES) {
        for (int i = 0; i < ST_SLOTS; ++i) ADD("", st_used[i] ? ROW_LINK : ROW_OFF);
        ADD("Memory Card (Original)", ROW_LINK);
        ADD("Zurück", ROW_LINK);
    } else if (page == PAGE_OPTIONS) {
        ADD("Grafik", ROW_LINK);
        ADD("Musik-Lautstärke", ROW_SLIDER); r[n - 1].level = m_music;
        ADD("Effekt-Lautstärke", ROW_SLIDER); r[n - 1].level = m_sound;
        ADD("Steuerung", ROW_LINK);
        ADD("Vibration", ROW_OFF); strcpy(r[n - 1].value, "nur mit Controller");
        ADD("Bildschirm zentrieren", ROW_OFF); strcpy(r[n - 1].value, "am PC nicht nötig");
        ADD("Original-Optionen des Spiels", ROW_LINK);
        ADD("Zurück", ROW_LINK);
    } else if (page == PAGE_PAUSE) {
        ADD("Fortfahren", ROW_LINK);
        ADD("Kamera", ROW_CHOICE); strcpy(r[n - 1].value, m_camera ? "Aktiv" : "Passiv");
        ADD("Musik-Lautstärke", ROW_SLIDER); r[n - 1].level = m_music;
        ADD("Effekt-Lautstärke", ROW_SLIDER); r[n - 1].level = m_sound;
        ADD("Grafik", ROW_LINK);
        ADD("Steuerung", ROW_LINK);
        ADD("Skins", ROW_LINK);
        ADD("Level verlassen", ROW_LINK);
        ADD("Spiel beenden", ROW_LINK);
    } else if (page == PAGE_SKINS) {
        const int red = skin_red();
        ADD(red ? "Buzz Lightyear" : "Buzz Lightyear  \xC2\xB7  ausgew\xC3\xA4hlt", ROW_LINK);
        if (x_level >= SKIN_LEVEL)
            ADD(red ? "Roter Roboter  \xC2\xB7  ausgew\xC3\xA4hlt" : "Roter Roboter", ROW_LINK);
        else { ADD("Roter Roboter", ROW_OFF); snprintf(r[n - 1].value, sizeof r[n - 1].value, "ab Level %d", SKIN_LEVEL); }
        ADD("Zurück", ROW_LINK);
    } else if (page == PAGE_CONFIRM) {
        ADD("Nein, weiterspielen", ROW_LINK);
        ADD(m_confirm_quit ? "Ja, Spiel beenden" : "Ja, Level verlassen", ROW_LINK);
    } else if (page == PAGE_VIDEO) {
        static const char* filter[] = {"Pixelig", "Weich (bilinear)", "Stabil", "Geglättet (xBR)"};
        ADD("Anzeige", ROW_CHOICE); strcpy(r[n - 1].value, video.fullscreen ? "Vollbild" : "Fenster");
        ADD("Texturfilter", ROW_CHOICE); strcpy(r[n - 1].value, filter[video.texture_filter & 3]);
        ADD("Bild glätten", ROW_CHOICE); strcpy(r[n - 1].value, video.present_linear ? "An" : "Aus");
        ADD("Scanlines", ROW_CHOICE);
        if (video.scanlines) snprintf(r[n - 1].value, 64, "%d %%", video.scanline_strength_pct);
        else strcpy(r[n - 1].value, "Aus");
        ADD("Auflösung", ROW_OFF); strcpy(r[n - 1].value, "folgt später");
        ADD("Schatten und Licht", ROW_OFF); strcpy(r[n - 1].value, "folgt später");
        ADD("Sichtweite", ROW_OFF); strcpy(r[n - 1].value, "folgt später");
        ADD("Zurück", ROW_LINK);
    } else if (page == PAGE_KEYS) {
        ADD("Zurück", ROW_LINK);
    }
#undef ADD
    return n;
}

/* ---------------------------------------------------------------- layout (buffer pixels) */
typedef struct { float s, ox, oy; int w, h; } View;

static View view_for(int w, int h)
{
    View v;
    v.w = w; v.h = h;
    v.s = (float)w / REF_W > (float)h / REF_H ? (float)w / REF_W : (float)h / REF_H;
    v.ox = (w - REF_W * v.s) / 2;
    v.oy = h / 2.0f - 500 * v.s;          /* the entries stay in the middle of a wide picture */
    if (v.oy > 0) v.oy = 0;
    if (v.oy < h - REF_H * v.s) v.oy = h - REF_H * v.s;
    return v;
}

typedef struct { int x, y, w, h; } Box;
static const int item_y[4] = {485, 545, 605, 668};
static const int item_x[4][2] = {{312, 856}, {408, 756}, {348, 833}, {310, 888}};

static Box main_box(View v, int i)   /* 0..3 entries, 4 quit */
{
    Box b;
    if (i == 4) {
        b.w = (int)(v.h * 0.20f); b.h = (int)(v.h * 0.055f);
        b.x = v.w - b.w - (int)(v.h * 0.03f); b.y = v.h - b.h - (int)(v.h * 0.03f);
        return b;
    }
    b.x = (int)(v.ox + (item_x[i][0] - 30) * v.s); b.w = (int)((item_x[i][1] - item_x[i][0] + 60) * v.s);
    b.y = (int)(v.oy + (item_y[i] - 30) * v.s); b.h = (int)(60 * v.s);
    return b;
}

static float row_step(View v, int n) { float s = v.h * 0.64f / n; return s > v.h * 0.085f ? v.h * 0.085f : s; }

static Box row_box(View v, int page, int i, int n)
{
    Box b;
    if (page == PAGE_STATES) {
        if (i < ST_SLOTS) {   /* four by three cards */
            const int gap = (int)(v.h * 0.018f);
            b.w = (int)(v.h * 0.295f); b.h = (int)(v.h * 0.218f);
            b.x = (v.w - 4 * b.w - 3 * gap) / 2 + i % 4 * (b.w + gap);
            b.y = (int)(v.h * 0.175f) + i / 4 * (b.h + gap);
        } else {
            b.w = (int)(v.h * 0.46f); b.h = (int)(v.h * 0.062f);
            b.x = v.w / 2 + (i == ST_CARD ? -b.w - (int)(v.h * 0.015f) : (int)(v.h * 0.015f));
            b.y = (int)(v.h * 0.875f);
        }
        return b;
    }
    b.w = (int)(v.h * 1.12f); if (b.w > v.w - 40) b.w = v.w - 40;
    b.x = (v.w - b.w) / 2;
    if (page == PAGE_KEYS) { b.y = (int)(v.h * 0.845f); b.h = (int)(v.h * 0.07f); return b; }
    if (page == PAGE_CONFIRM) { b.w = (int)(v.h * 0.72f); b.x = (v.w - b.w) / 2; b.h = (int)(v.h * 0.08f); b.y = (int)(v.h * 0.47f + i * v.h * 0.11f); return b; }
    if (page == PAGE_SKINS) {   /* low down, so that Buzz stays in sight */
        b.w = (int)(v.h * 0.72f); b.x = (v.w - b.w) / 2; b.h = (int)(v.h * 0.072f); b.y = (int)(v.h * 0.66f + i * v.h * 0.085f); return b;
    }
    b.h = (int)(row_step(v, n) * 0.9f);
    b.y = (int)(v.h * 0.21f + i * row_step(v, n));
    return b;
}

static Box slider_box(Box row) { Box b = {row.x + (int)(row.w * 0.56f), row.y, (int)(row.w * 0.31f), row.h}; return b; }
static int inside(Box b, int x, int y) { return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h; }

/* ---------------------------------------------------------------- drawing */
static uint32_t* canvas;          /* BGRA, top down */
static uint32_t* sky;             /* background of the own pages */
static uint32_t* art;             /* menu_hintergrund.bmp */
static int canvas_w, canvas_h;

static uint32_t mix(uint32_t under, uint32_t over, int a)   /* a 0..255, keeps see-through */
{
    if (a <= 0) return under;
    if (a >= 255) return 0xFF000000u | over;
    const uint32_t ua = under >> 24;
    const uint32_t oa = a + ua * (255 - a) / 255;              /* what is covered now */
    const uint32_t k = ua >= 255 ? (uint32_t)a : a * 255u / oa; /* share of the new colour */
    const uint32_t r = ((under >> 16 & 255) * (255 - k) + (over >> 16 & 255) * k) / 255;
    const uint32_t g = ((under >> 8 & 255) * (255 - k) + (over >> 8 & 255) * k) / 255;
    const uint32_t b = ((under & 255) * (255 - k) + (over & 255) * k) / 255;
    return oa << 24 | r << 16 | g << 8 | b;
}

static void blend(int x, int y, uint32_t c, int a)
{
    if (x >= 0 && y >= 0 && x < canvas_w && y < canvas_h) canvas[y * canvas_w + x] = mix(canvas[y * canvas_w + x], c, a);
}

static void rounded(Box b, int radius, uint32_t fill, int alpha, uint32_t edge, int edge_alpha)
{
    if (radius > b.h / 2) radius = b.h / 2;
    for (int y = 0; y < b.h; ++y)
        for (int x = 0; x < b.w; ++x) {
            float dx = x < radius ? radius - x - 0.5f : x >= b.w - radius ? x - (b.w - radius) + 0.5f : 0;
            float dy = y < radius ? radius - y - 0.5f : y >= b.h - radius ? y - (b.h - radius) + 0.5f : 0;
            float d = dx > 0 && dy > 0 ? radius - sqrtf(dx * dx + dy * dy)
                    : (float)(x < b.w - 1 - x ? x : b.w - 1 - x) < (float)(y < b.h - 1 - y ? y : b.h - 1 - y)
                          ? (float)(x < b.w - 1 - x ? x : b.w - 1 - x) : (float)(y < b.h - 1 - y ? y : b.h - 1 - y);
            if (d < 0) continue;
            blend(b.x + x, b.y + y, d < 2 ? edge : fill, d < 2 ? edge_alpha : alpha);
        }
}

static void box_blur(unsigned char* a, unsigned char* tmp, int w, int h, int r)
{
    for (int y = 0; y < h; ++y) {
        int sum = 0;
        for (int x = -r; x <= r; ++x) sum += x < 0 || x >= w ? 0 : a[y * w + x];
        for (int x = 0; x < w; ++x) {
            tmp[y * w + x] = (unsigned char)(sum / (2 * r + 1));
            sum += (x + r + 1 < w ? a[y * w + x + r + 1] : 0) - (x - r >= 0 ? a[y * w + x - r] : 0);
        }
    }
    for (int x = 0; x < w; ++x) {
        int sum = 0;
        for (int y = -r; y <= r; ++y) sum += y < 0 || y >= h ? 0 : tmp[y * w + x];
        for (int y = 0; y < h; ++y) {
            a[y * w + x] = (unsigned char)(sum / (2 * r + 1));
            sum += (y + r + 1 < h ? tmp[(y + r + 1) * w + x] : 0) - (y - r >= 0 ? tmp[(y - r) * w + x] : 0);
        }
    }
}

/* Text of height `size`; align -1 left of x, 0 centred on x, 1 ending at x; y is the middle.
 * glow 0..255 adds a halo in the same colour. */
static void text(int x, int y, int size, int align, uint32_t colour, int glow, const char* utf8)
{
    wchar_t s[256];
    const int len = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, s, 256) - 1;
    if (len <= 0 || size < 4) return;
    HDC dc = CreateCompatibleDC(NULL);
    HFONT font = CreateFontW(-size, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                             CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, 0, L"Bahnschrift");
    HGDIOBJ old_font = SelectObject(dc, font);
    SIZE ext; GetTextExtentPoint32W(dc, s, len, &ext);
    const int pad = size / 2, w = ext.cx + 2 * pad, h = ext.cy + 2 * pad;
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB}};
    void* bits = NULL;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    unsigned char* a = bmp ? (unsigned char*)malloc((size_t)w * h * 3) : NULL;
    if (a) {
        HGDIOBJ old_bmp = SelectObject(dc, bmp);
        memset(bits, 0, (size_t)w * h * 4);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        TextOutW(dc, pad, pad, s, len);
        GdiFlush();
        for (int i = 0; i < w * h; ++i) a[i] = ((uint32_t*)bits)[i] & 255;
        const int left = (align < 0 ? x : align > 0 ? x - ext.cx : x - ext.cx / 2) - pad, top = y - h / 2;
        if (glow) {
            unsigned char *halo = a + w * h, *tmp = halo + w * h;
            memcpy(halo, a, (size_t)w * h);
            box_blur(halo, tmp, w, h, size / 7 + 1);
            box_blur(halo, tmp, w, h, size / 7 + 1);
            for (int j = 0; j < h; ++j)
                for (int i = 0; i < w; ++i) {
                    int v = halo[j * w + i] * glow / 110;
                    blend(left + i, top + j, colour, v > 255 ? 255 : v);
                }
        }
        const int shadow = size / 18 + 1;
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) blend(left + i + shadow, top + j + shadow, 0x05030F, a[j * w + i] * 3 / 4);
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) blend(left + i, top + j, colour, a[j * w + i]);
        SelectObject(dc, old_bmp);
        free(a);
    }
    if (bmp) DeleteObject(bmp);
    SelectObject(dc, old_font);
    DeleteObject(font);
    DeleteDC(dc);
}

/* Arrow head of the example picture, pointing right (dir 1) or left (-1), tip at x. */
static void arrow(float x, float y, float size, int dir)
{
    const float len = size, half = size * 0.55f, glow = size * 0.35f;
    const float ax = x - dir * len, pts[3][2] = {{ax, y - half}, {x, y}, {ax, y + half}};
    for (int py = (int)(y - half - glow); py <= (int)(y + half + glow); ++py)
        for (int px = (int)(fminf(ax, x) - glow); px <= (int)(fmaxf(ax, x) + glow); ++px) {
            float best = 1e9f;
            for (int k = 0; k < 3; ++k) {
                const float *p = pts[k], *q = pts[(k + 1) % 3];
                const float vx = q[0] - p[0], vy = q[1] - p[1];
                float t = ((px - p[0]) * vx + (py - p[1]) * vy) / (vx * vx + vy * vy);
                t = t < 0 ? 0 : t > 1 ? 1 : t;
                const float d = hypotf(px - p[0] - t * vx, py - p[1] - t * vy);
                if (d < best) best = d;
            }
            const float core = size * 0.055f;
            if (best < core) blend(px, py, 0xCDEBFF, 255);
            else if (best < glow) { const float f = 1 - (best - core) / (glow - core); blend(px, py, 0x2F86FF, (int)(230 * f * f)); }
        }
}

static uint32_t rnd(uint32_t* s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }

static void make_sky(void)
{
    uint32_t seed = 20261229u;
    for (int y = 0; y < canvas_h; ++y)
        for (int x = 0; x < canvas_w; ++x) {
            const float u = (float)x / canvas_w, v = (float)y / canvas_h;
            /* two soft purple bands across a deep blue sky */
            const float a = v - 0.95f + u * 1.3f, b = v - 0.15f - u * 0.45f;
            const float wave = 0.5f + 0.25f * sinf(u * 17 + v * 9) + 0.25f * sinf(u * 41 - v * 33);
            const float neb = (expf(-a * a * 28) + 0.6f * expf(-b * b * 40)) * wave;
            const int r = (int)(8 + 4 * v + 70 * neb), g = (int)(10 + 8 * v + 30 * neb), bl = (int)(34 + 22 * v + 95 * neb);
            canvas[y * canvas_w + x] = 0xFF000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)bl;
        }
    const int stars = canvas_w * canvas_h / 1400;
    for (int i = 0; i < stars; ++i) {
        const int x = rnd(&seed) % canvas_w, y = rnd(&seed) % canvas_h, k = rnd(&seed) % 1000;
        const int a = 40 + rnd(&seed) % 140;
        blend(x, y, 0xDDE6FF, a);
        if (k < 40) { blend(x + 1, y, 0xDDE6FF, a); blend(x, y + 1, 0xDDE6FF, a); blend(x + 1, y + 1, 0xDDE6FF, a); }
        if (k < 4) for (int d = 1; d < 7; ++d) { const int f = 180 - 28 * d; blend(x + d, y, 0xFFFFFF, f); blend(x - d, y, 0xFFFFFF, f); blend(x, y + d, 0xFFFFFF, f); blend(x, y - d, 0xFFFFFF, f); }
    }
    memcpy(sky, canvas, (size_t)canvas_w * canvas_h * 4);
}

/* Take the yellow lettering of entry i (and its glow) out of the picture: the marked dots are
 * filled from their neighbours, ring by ring. */
static void art_erase_entry(int i)
{
    enum { X0 = 300, X1 = 870, H = 70, W = X1 - X0, R = 6 };
    static unsigned char seed[H][W], mask[H][W];
    const int y0 = item_y[i] - H / 2;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const uint32_t c = art[(y0 + y) * REF_W + X0 + x];
            const int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
            seed[y][x] = y > 9 && y < H - 9 && r > 120 && g > 90 && r - b > 45 && g - b > 25;
        }
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            for (int j = -R; j <= R && !mask[y][x]; ++j)
                for (int k = -R; k <= R; ++k)
                    if (y + j >= 0 && y + j < H && x + k >= 0 && x + k < W && seed[y + j][x + k]) { mask[y][x] = 1; break; }
    for (int pass = 0; pass < 80; ++pass) {
        static unsigned char done[H][W];
        int left = 0;
        memset(done, 0, sizeof done);
        for (int y = 1; y < H - 1; ++y)
            for (int x = 1; x < W - 1; ++x) {
                if (!mask[y][x]) continue;
                unsigned r = 0, g = 0, b = 0, n = 0;
                for (int j = -1; j <= 1; ++j)
                    for (int k = -1; k <= 1; ++k)
                        if (!mask[y + j][x + k]) {
                            const uint32_t c = art[(y0 + y + j) * REF_W + X0 + x + k];
                            r += c >> 16 & 255; g += c >> 8 & 255; b += c & 255; ++n;
                        }
                if (!n) { left = 1; continue; }
                art[(y0 + y) * REF_W + X0 + x] = 0xFF000000u | (r / n) << 16 | (g / n) << 8 | b / n;
                done[y][x] = 1;
            }
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                if (done[y][x]) mask[y][x] = 0;
        if (!left) break;
    }
}

static void load_art(void)
{
    static int done;
    if (done) return;
    done = 1;
    const char* base = SDL_GetBasePath();
    char path[1024];
    snprintf(path, sizeof path, "%smenu_hintergrund.bmp", base ? base : "");
    SDL_Surface* file = SDL_LoadBMP(path);
    if (!file) return;
    SDL_Surface* s = SDL_ConvertSurface(file, SDL_PIXELFORMAT_ARGB8888);
    SDL_DestroySurface(file);
    if (s && s->w == REF_W && s->h == REF_H) {
        art = (uint32_t*)malloc((size_t)REF_W * REF_H * 4);
        if (art)
            for (int y = 0; y < REF_H; ++y)
                memcpy(art + y * REF_W, (const char*)s->pixels + y * s->pitch, REF_W * 4);
    }
    if (s) SDL_DestroySurface(s);
    if (art) art_erase_entry(2);
}

static void draw_art(View v, uint32_t* out)
{
    for (int y = 0; y < v.h; ++y) {
        float fy = (y - v.oy) / v.s; fy = fy < 0 ? 0 : fy > REF_H - 1.001f ? REF_H - 1.001f : fy;
        const int iy = (int)fy, wy = (int)((fy - iy) * 255);
        for (int x = 0; x < v.w; ++x) {
            float fx = (x - v.ox) / v.s; fx = fx < 0 ? 0 : fx > REF_W - 1.001f ? REF_W - 1.001f : fx;
            const int ix = (int)fx, wx = (int)((fx - ix) * 255);
            const uint32_t* p = art + iy * REF_W + ix;
            out[y * v.w + x] = mix(mix(p[0], p[1], wx), mix(p[REF_W], p[REF_W + 1], wx), wy);
        }
    }
}

#define YELLOW 0xFFD81Fu

static void draw_main(View v, uint32_t* art_scaled)
{
    static const char* name[4] = {"SPIEL STARTEN", "OPTIONEN", "SPEICHERSTAND", "FILMBETRACHTER"};
    const int sel = m_sel, size = (int)(58 * v.s);
    if (art_scaled) {
        memcpy(canvas, art_scaled, (size_t)v.w * v.h * 4);
        /* the lettering is part of the picture: the chosen line lights up */
        const Box b = main_box(v, sel);
        for (int y = b.y < 0 ? 0 : b.y; y < b.y + b.h && y < v.h; ++y)
            for (int x = b.x < 0 ? 0 : b.x; x < b.x + b.w && x < v.w; ++x) {
                const uint32_t c = canvas[y * v.w + x];
                const int r = c >> 16 & 255, g = c >> 8 & 255, bl = c & 255;
                if (r > 170 && g > 130 && bl < 150 && r - bl > 80) blend(x, y, 0xFFFBE0, 190);
            }
        text((int)(v.ox + 573 * v.s), (int)(v.oy + item_y[2] * v.s), size, 0, sel == 2 ? 0xFFF6C8 : YELLOW,
             sel == 2 ? 170 : 90, name[2]);
        if (m_continue) {
            Box first = main_box(v, 0);
            rounded(first, first.h / 2, 0x0B0A26, 250, 0x0B0A26, 250);
            text(v.w / 2, first.y + first.h / 2, size, 0, sel == 0 ? 0xFFF6C8 : YELLOW, sel == 0 ? 170 : 90, "SPIEL FORTSETZEN");
        }
    } else {
        memcpy(canvas, sky, (size_t)v.w * v.h * 4);
        text(v.w / 2, (int)(v.h * 0.2f), (int)(v.h * 0.13f), 0, YELLOW, 120, "TOY STORY 2");
        for (int i = 0; i < 4; ++i)
            text((int)(v.ox + 573 * v.s), (int)(v.oy + item_y[i] * v.s), size, 0, i == sel ? 0xFFF6C8 : YELLOW,
                 i == sel ? 180 : 60, i == 0 && m_continue ? "SPIEL FORTSETZEN" : name[i]);
        text((int)(v.ox + 573 * v.s), (int)(v.oy + 757 * v.s), (int)(46 * v.s), 0, YELLOW, 60,
             "SPACE  \xE2\x80\x93  ANNEHMEN");
    }
    const float ay = v.oy + item_y[sel] * v.s;
    arrow(v.ox + 200 * v.s, ay, 48 * v.s, 1);
    arrow(v.ox + 976 * v.s, ay, 48 * v.s, -1);
    const Box quit = main_box(v, 4);
    const int over = m_hover == 4;
    rounded(quit, quit.h / 2, 0x0B0A26, over ? 230 : 150, over ? YELLOW : 0x4A6FD0, over ? 255 : 170);
    text(quit.x + quit.w / 2, quit.y + quit.h / 2, quit.h * 11 / 20, 0, over ? YELLOW : 0xC9D6FF, 0, "BEENDEN");
}

/* The keys as the launcher wrote them, in words a player knows. */
static void key_name(const char* action, const char* fallback, char* out, size_t n)
{
    static const struct { const char *in, *de; } words[] = {
        {"Space", "Leertaste"}, {"Return", "Enter"}, {"Escape", "Esc"}, {"Mouse1", "Linke Maustaste"},
        {"Mouse2", "Rechte Maustaste"}, {"Mouse3", "Mittlere Maustaste"}, {"Backspace", "Rücktaste"},
    };
    char found[128] = "";
    const char* base = SDL_GetBasePath();
    char path[1024];
    snprintf(path, sizeof path, "%skeybinds.ini", base ? base : "");
    FILE* f = fopen(path, "r");
    if (f) {
        char line[256], key[32], val[128];
        while (fgets(line, sizeof line, f))
            if (sscanf(line, " %31[a-z0-9_] = %127[^\r\n]", key, val) == 2 && !strcmp(key, action)) {
                strcpy(found, val);
                break;
            }
        fclose(f);
    }
    if (!found[0]) snprintf(found, sizeof found, "%s", fallback);
    out[0] = 0;
    for (char* t = strtok(found, ","); t; t = strtok(NULL, ",")) {
        while (*t == ' ') ++t;
        const char* w = t;
        for (unsigned i = 0; i < COUNT(words); ++i)
            if (!strcmp(t, words[i].in)) w = words[i].de;
        if (out[0]) strncat(out, "  oder  ", n - strlen(out) - 1);
        strncat(out, w, n - strlen(out) - 1);
    }
}

static void draw_keys(View v)
{
    static const struct { const char *what, *action, *fallback; } keys[] = {
        {"Vorwärts", "up", "W"}, {"Rückwärts", "down", "S"}, {"Links", "left", "A"}, {"Rechts", "right", "D"},
        {"Springen / Annehmen", "cross", "Space"}, {"Laser schießen", "square", "Mouse1"},
        {"Drehangriff", "circle", "Q"}, {"Zielen / Zurück", "triangle", "E"}, {"Pause", "start", "Return"},
    };
    const Box r = row_box(v, PAGE_VIDEO, 0, 8);
    const float step = v.h * 0.052f;
    float y = v.h * 0.215f;
    char value[256];
    Box panel = {r.x, (int)(v.h * 0.18f), r.w, (int)(v.h * 0.645f)};
    rounded(panel, (int)(v.h * 0.025f), 0x0B0A26, 190, 0x4A6FD0, 150);
    for (unsigned i = 0; i < COUNT(keys) + 3; ++i, y += step) {
        const char* what;
        if (i < COUNT(keys)) { what = keys[i].what; key_name(keys[i].action, keys[i].fallback, value, sizeof value); }
        else if (i == COUNT(keys)) { what = "Umsehen"; strcpy(value, "Maus bewegen"); }
        else if (i == COUNT(keys) + 1) {
            what = "Sprinten";
            const char* k = getenv("TS2_SPRINT_KEY");
            strcpy(value, !k || !*k || !strcmp(k, "Left Shift") ? "Umschalttaste (Shift)" : k);
        } else { what = "Entwickler-Modus  ·  Speicherstände"; strcpy(value, "F1  ·  F7"); }
        text(r.x + (int)(r.w * 0.06f), (int)y, (int)(v.h * 0.033f), -1, 0xC9D6FF, 0, what);
        text(r.x + (int)(r.w * 0.94f), (int)y, (int)(v.h * 0.033f), 1, YELLOW, 0, value);
    }
}

static void draw_card(View v, Box b, int i)
{
    const int on = i == m_sel, used = st_used[i];
    rounded(b, (int)(v.h * 0.02f), on ? 0x1D1B55 : 0x0B0A26, on ? 240 : used ? 200 : 110,
            on ? YELLOW : 0x4A6FD0, on ? 255 : used ? 140 : 60);
    const int ph = b.h * 68 / 100, pw = ph * 4 / 3, px = b.x + (b.w - pw) / 2, py = b.y + b.h * 6 / 100;
    if (used && st_pic[i])
        for (int y = 0; y < ph; ++y)
            for (int x = 0; x < pw; ++x)
                blend(px + x, py + y, st_thumb[i][y * SAVESTATE_THUMB_H / ph * SAVESTATE_THUMB_W +
                                                  x * SAVESTATE_THUMB_W / pw] & 0xFFFFFF, 255);
    else
        text(b.x + b.w / 2, py + ph / 2, b.h * 13 / 100, 0, 0x6C749C, 0, used ? "ohne Bild" : "leer");
    char line[64];
    snprintf(line, sizeof line, "Platz %d    %s", i + 1, st_when[i]);
    text(b.x + b.w / 2, b.y + b.h * 87 / 100, b.h * 12 / 100, 0, on ? YELLOW : used ? 0xE4EAFF : 0x6C749C,
         on ? 60 : 0, line);
}

static void draw_page(View v, int page)
{
    Row r[16];
    const int n = rows_of(page, r);
    const int see_through = page == PAGE_PAUSE || page == PAGE_CONFIRM || page == PAGE_SKINS;
    if (see_through) {   /* the game stays visible, darkened, behind a panel */
        for (int i = 0; i < v.w * v.h; ++i) canvas[i] = 0x78060516u;
        const Box first = row_box(v, page, 0, n), last = row_box(v, page, n - 1, n);
        const int pad = (int)(v.h * 0.035f);
        Box panel = {first.x - pad, (int)(v.h * (page == PAGE_PAUSE ? 0.045f : page == PAGE_SKINS ? 0.625f : 0.25f)), first.w + 2 * pad, 0};
        panel.h = last.y + last.h + pad - panel.y;
        rounded(panel, (int)(v.h * 0.04f), 0x0E0B30, 253, 0x4A8CFF, 240);
    } else
        memcpy(canvas, sky, (size_t)v.w * v.h * 4);
    text(v.w / 2, (int)(v.h * (page == PAGE_CONFIRM ? 0.34f : 0.11f)), (int)(v.h * (page == PAGE_CONFIRM ? 0.062f : 0.078f)), 0, YELLOW, 130,
         page == PAGE_OPTIONS ? "OPTIONEN" : page == PAGE_VIDEO ? "GRAFIK" : page == PAGE_KEYS ? "STEUERUNG"
         : page == PAGE_STATES ? "SPEICHERSTAND" : page == PAGE_SKINS ? "SKINS" : page == PAGE_PAUSE ? "PAUSE" : m_confirm_quit ? "SPIEL BEENDEN?" : "LEVEL VERLASSEN?");
    if (page == PAGE_CONFIRM)
        text(v.w / 2, (int)(v.h * 0.41f), (int)(v.h * 0.03f), 0, 0xC9D6FF, 0,
             "Nicht gespeicherter Fortschritt geht verloren.");
    if (page == PAGE_KEYS) draw_keys(v);
    for (int i = 0; i < n; ++i) {
        const Box b = row_box(v, page, i, n);
        const int on = i == m_sel, off = r[i].kind == ROW_OFF, size = b.h * 46 / 100, mid = b.y + b.h / 2;
        const uint32_t colour = off ? 0x6C749C : on ? YELLOW : 0xE4EAFF;
        if (page == PAGE_STATES && i < ST_SLOTS) { draw_card(v, b, i); continue; }
        rounded(b, b.h / 2, on ? 0x1D1B55 : 0x0B0A26, on ? 235 : 170, on ? YELLOW : 0x4A6FD0, on ? 255 : 110);
        const int centred = r[i].kind == ROW_LINK;
        text(centred ? b.x + b.w / 2 : b.x + (int)(b.w * 0.05f), mid, size, centred ? 0 : -1, colour, on ? 70 : 0, r[i].name);
        if (r[i].kind == ROW_OFF) text(b.x + (int)(b.w * 0.95f), mid, size * 4 / 5, 1, colour, 0, r[i].value);
        if (r[i].kind == ROW_CHOICE) {
            const float cx = b.x + b.w * 0.73f;
            text((int)cx, mid, size, 0, on ? 0xFFF6C8 : YELLOW, 0, r[i].value);
            arrow(cx - b.w * 0.19f, (float)mid, b.h * 0.3f, -1);
            arrow(cx + b.w * 0.19f, (float)mid, b.h * 0.3f, 1);
        }
        if (r[i].kind == ROW_SLIDER) {
            const Box s = slider_box(b);
            for (int k = 0; k < 10; ++k) {
                Box seg = {s.x + k * s.w / 10, b.y + b.h * 3 / 10, s.w / 10 - s.w / 80 - 1, b.h * 4 / 10};
                rounded(seg, seg.h / 5, k < r[i].level ? YELLOW : 0x2A2F66, 255, k < r[i].level ? 0xFFF0A0 : 0x4A55A0, 255);
            }
            char num[8]; snprintf(num, sizeof num, "%d", r[i].level);
            text(b.x + (int)(b.w * 0.95f), mid, size, 1, colour, 0, num);
            text(s.x - (int)(b.w * 0.025f), mid, size * 3 / 2, 0, colour, 0, "\xE2\x88\x92");
            text(s.x + s.w + (int)(b.w * 0.015f), mid, size * 3 / 2, 0, colour, 0, "+");
        }
    }
    text(v.w / 2, (int)(v.h * 0.965f), (int)(v.h * 0.027f), 0, see_through ? 0xC9D6FF : 0x8E9BD0, 0,
         page == PAGE_STATES ? "Maus oder W/S und A/D  ·  Leertaste: laden  ·  E oder rechte Maustaste: zurück  ·  im Spiel speichert F7"
                             : "Maus oder W/S und A/D  ·  Leertaste: wählen  ·  E oder rechte Maustaste: zurück");
}

/* The "press start" screen: the upper part of the picture (above its lettering) or the sky,
 * with the name of the game below. */
static void draw_title_base(View v)
{
    memcpy(canvas, sky, (size_t)v.w * v.h * 4);
    if (art) {
        const float s = (float)v.w / REF_W;
        const int end = (int)(440 * s) < v.h * 76 / 100 ? (int)(440 * s) : v.h * 76 / 100;
        const int fade = v.h / 6;
        for (int y = 0; y < end; ++y) {
            const float fy = y / s;
            const int iy = (int)fy, wy = (int)((fy - iy) * 255);
            const int a = y > end - fade ? (end - y) * 255 / fade : 255;
            for (int x = 0; x < v.w; ++x) {
                float fx = x / s; fx = fx > REF_W - 1.001f ? REF_W - 1.001f : fx;
                const int ix = (int)fx, wx = (int)((fx - ix) * 255);
                const uint32_t* p = art + iy * REF_W + ix;
                blend(x, y, mix(mix(p[0], p[1], wx), mix(p[REF_W], p[REF_W + 1], wx), wy), a);
            }
        }
    }
    text(v.w / 2, (int)(v.h * (art ? 0.76f : 0.42f)), (int)(v.h * 0.17f), 0, YELLOW, 150, "TOY STORY 2");
}

static void draw_title(View v, int phase)
{
    static uint32_t* base;
    static int base_w, base_h;
    if (v.w != base_w || v.h != base_h || !base) {
        free(base);
        base = (uint32_t*)malloc((size_t)v.w * v.h * 4);
        if (!base) { base_w = 0; return; }
        base_w = v.w; base_h = v.h;
        draw_title_base(v);
        memcpy(base, canvas, (size_t)v.w * v.h * 4);
    }
    memcpy(canvas, base, (size_t)v.w * v.h * 4);
    const int wave = phase < 6 ? phase : 12 - phase;   /* 0..6: the prompt breathes */
    Box b = {(int)(v.w / 2 - v.h * 0.40f), (int)(v.h * 0.875f), (int)(v.h * 0.80f), (int)(v.h * 0.078f)};
    rounded(b, b.h / 2, 0x0B0A26, 150 + wave * 14, 0x4A8CFF, 110 + wave * 24);
    text(v.w / 2, b.y + b.h / 2, b.h / 2, 0, wave > 3 ? 0xFFF6C8 : YELLOW, 40 + wave * 26,
         "KLICKEN ODER ENTER DRÜCKEN");
}

/* The picture for a window of ww x wh, redrawn only when something changed. */
static const uint32_t* render(int ww, int wh, int* out_w, int* out_h)
{
    static uint32_t* art_scaled;
    static long long state = -1;
    if (ww < 64 || wh < 64) return NULL;
    int w = ww > MAX_W ? MAX_W : ww, h = (int)((long long)wh * w / ww);
    if (w != canvas_w || h != canvas_h) {
        free(canvas); free(sky); free(art_scaled); art_scaled = NULL;
        canvas = (uint32_t*)malloc((size_t)w * h * 4);
        sky = (uint32_t*)malloc((size_t)w * h * 4);
        canvas_w = w; canvas_h = h;
        if (!canvas || !sky) { canvas_w = canvas_h = 0; return NULL; }
        make_sky();
        load_art();
        if (art && (art_scaled = (uint32_t*)malloc((size_t)w * h * 4))) draw_art(view_for(w, h), art_scaled);
        state = -1;
    }
    InterlockedExchange(&m_view_w, w);
    InterlockedExchange(&m_view_h, h);
    const int phase = m_page == PAGE_TITLE ? (int)(GetTickCount64() / 110 % 12) : 0;
    const long long now = (long long)phase << 28 | (long long)m_page | (long long)m_sel << 4 | (long long)(m_hover + 1) << 8 |
                          (long long)m_continue << 12 | (long long)m_music << 16 | (long long)m_sound << 20 |
                          (long long)m_camera << 24 | (long long)m_confirm_quit << 25 | (long long)m_paused << 26;
    if (now != state || m_dirty) {
        state = now; m_dirty = 0;
        const View v = view_for(w, h);
        if (m_page == PAGE_TITLE) draw_title(v, phase);
        else if (m_page == PAGE_MAIN) draw_main(v, art_scaled);
        else draw_page(v, m_page);
    }
    *out_w = w; *out_h = h;
    return canvas;
}

/* ------------------------------------------------------------------ HUD */
/* Own level display (lives, energy, coins, laser charge) instead of the game's four. The game
 * still decides when each one shows (same timers and slide-in); only its drawing is skipped. */
void psx_gl_overlay_image_rect(const uint32_t* px, int ow, int oh, int ww, int wh, int x, int y);

#define H_CAVE    0x8000D300u
#define H_COUNT   0x8000D340u   /* pictures of the game's HUD routine */
#define H_AT      0x80075B0Cu   /* lives: bgtz s3 (skip drawing) */
#define H_OLD     0x1E60000Bu
#define LIVES     0x800B260Au
#define ENERGY    0x800B2606u   /* 0..14 */
#define COINS     0x800B260Eu
#define CHARGE    0x800A1784u   /* up to 60 while charging, then negative while recovering */
#define SHOWN     0x800C2E88u   /* per element: slide position, 0 = hidden */
#define SLIDE     0x80098210u
#define BEAM      0x800A15D8u   /* laser charge while the button is held, 0..64 */
#define BEAM_AT   0x800763DCu   /* beq s4 (skip the old laser gauge) */

enum { E_LIVES, E_ENERGY, E_COINS, E_LASER, E_COUNT };
/* Height on screen as part of the picture height; corner 0 top left, 1 top right, 2 bottom left, 3 bottom right. */
static const struct { const char* file; float height; int corner; int cw, ch, cx, cy; } hud_el[E_COUNT] = {
    /* cw,ch = size of the cut-out in the source picture, cx,cy = its origin (dl/hudgen.py) */
    {"hud_leben",   0.095f, 0, 1018, 380, 164, 192},
    {"hud_energie", 0.160f, 1,  524, 620, 394,  70},
    {"hud_muenzen", 0.095f, 2,  926, 396, 214, 180},
    {"hud_laser",   0.170f, 3,  948, 630, 208, 110},
};
static volatile int h_on, h_value[E_COUNT], h_off[E_COUNT];   /* h_off: -64..0, 1 = hidden */

typedef struct { uint32_t* px; int w, h; } Pic;

static Pic hud_load(const char* name)
{
    Pic p = {0, 0, 0};
    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, path, MAX_PATH);
    while (n && path[n - 1] != '\\') --n;
    snprintf(path + n, sizeof path - n, "%s.hud", name);
    FILE* f = fopen(path, "rb");
    if (!f) return p;
    int32_t size[2];
    if (fread(size, 4, 2, f) == 2 && size[0] > 0 && size[0] <= 2048 && size[1] > 0 && size[1] <= 2048) {
        p.px = malloc((size_t)size[0] * size[1] * 4);
        if (p.px && fread(p.px, 4, (size_t)size[0] * size[1], f) == (size_t)size[0] * size[1]) {
            p.w = size[0]; p.h = size[1];
        } else { free(p.px); p.px = 0; }
    }
    fclose(f);
    return p;
}

/* Smooth resize, colours weighted by their cover so that edges stay clean. */
static void hud_scale(const Pic* src, uint32_t* dst, int w, int h)
{
    for (int y = 0; y < h; ++y) {
        const int y0 = y * src->h / h, y1 = (y + 1) * src->h / h > y0 ? (y + 1) * src->h / h : y0 + 1;
        for (int x = 0; x < w; ++x) {
            const int x0 = x * src->w / w, x1 = (x + 1) * src->w / w > x0 ? (x + 1) * src->w / w : x0 + 1;
            unsigned a = 0, r = 0, g = 0, b = 0, n = 0;
            for (int j = y0; j < y1; ++j)
                for (int i = x0; i < x1; ++i, ++n) {
                    const uint32_t c = src->px[j * src->w + i], al = c >> 24;
                    a += al; r += (c >> 16 & 255) * al; g += (c >> 8 & 255) * al; b += (c & 255) * al;
                }
            dst[y * w + x] = a ? (a / n) << 24 | (r / a) << 16 | (g / a) << 8 | b / a : 0;
        }
    }
}

/* Darken the part of the picture a bar has not filled (coordinates of the canvas). */
static void hud_dim(int x0, int y0, int x1, int y1)
{
    for (int y = y0 < 0 ? 0 : y0; y < y1 && y < canvas_h; ++y)
        for (int x = x0 < 0 ? 0 : x0; x < x1 && x < canvas_w; ++x) {
            uint32_t* p = &canvas[y * canvas_w + x];
            const uint32_t c = *p;
            *p = (c & 0xFF000000u) | ((c >> 16 & 255) * 22 / 100) << 16 | ((c >> 8 & 255) * 22 / 100) << 8 |
                 ((c & 255) * 24 / 100);
        }
}

/* Draw element e with the given value into its own canvas of height h. */
static const uint32_t* hud_render(int e, int value, int h, int* out_w)
{
    static Pic pic[E_COUNT]; static int tried[E_COUNT];
    static uint32_t* buf[E_COUNT]; static int bw[E_COUNT], bh[E_COUNT], last[E_COUNT];
    if (!tried[e]) { tried[e] = 1; pic[e] = hud_load(hud_el[e].file); }
    if (!pic[e].px) return NULL;
    const int w = h * pic[e].w / pic[e].h;
    *out_w = w;
    if (buf[e] && bw[e] == w && bh[e] == h && last[e] == value) return buf[e];
    if (bw[e] != w || bh[e] != h) { free(buf[e]); buf[e] = malloc((size_t)w * h * 4); bw[e] = w; bh[e] = h; }
    if (!buf[e]) return NULL;
    last[e] = value;
    hud_scale(&pic[e], buf[e], w, h);

    uint32_t* const was = canvas; const int was_w = canvas_w, was_h = canvas_h;
    canvas = buf[e]; canvas_w = w; canvas_h = h;
    const float k = (float)w / hud_el[e].cw;
#define SX(v) ((int)(((v) - hud_el[e].cx) * k + 0.5f))
#define SY(v) ((int)(((v) - hud_el[e].cy) * k + 0.5f))
    char num[16];
    if (e == E_LIVES) {
        snprintf(num, sizeof num, "%d", value);
        text(SX(988), SY(378), (int)(190 * k), 0, 0xFFF3D0, 90, num);
        for (int i = value < 0 ? 0 : value; i < 5; ++i)   /* one diamond per life */
            hud_dim(SX(372 + 65 * i), SY(416), SX(430 + 65 * i), SY(471));
    } else if (e == E_ENERGY) {
        const int level = value < 0 ? 0 : value > 14 ? 15 : value + 1;
        hud_dim(SX(836), SY(156), SX(890), SY(600 - 442 * level / 15));
    } else if (e == E_COINS) {
        snprintf(num, sizeof num, "%02d", value);
        text(SX(890), SY(378), (int)(175 * k), 0, 0xFFE9A0, 90, num);
    } else {
        snprintf(num, sizeof num, "%d%%", value);
        hud_dim(SX(268 + 660 * value / 100), SY(182), SX(932), SY(249));
        text(SX(1006), SY(216), (int)(46 * k), 0, 0xFFF3D0, 60, num);
    }
#undef SX
#undef SY
    canvas = was; canvas_w = was_w; canvas_h = was_h;
    return buf[e];
}

/* Where element e goes inside the picture area (px,py,pw,ph) of the window. */
static const uint32_t* hud_place(int e, int px, int py, int pw, int ph, int* x, int* y, int* w, int* h)
{
    if (h_off[e] > 0) return NULL;
    *h = (int)(ph * hud_el[e].height);
    if (*h < 8) return NULL;
    const uint32_t* img = hud_render(e, h_value[e], *h, w);
    if (!img) return NULL;
    const int margin = ph / 40, corner = hud_el[e].corner;
    const int slide = -h_off[e] * (*h + margin) / 64;   /* comes in from above or below */
    *x = corner & 1 ? px + pw - *w - margin : px + margin;
    *y = corner & 2 ? py + ph - *h - margin + slide : py + margin - slide;
    return img;
}

static void hud_picture_area(int ww, int wh, int* px, int* py, int* pw, int* ph)
{
    unsigned a = 4, b = 3;
    const char* aspect = getenv("TS2_ASPECT");
    if (aspect) sscanf(aspect, "%u:%u", &a, &b);
    if (!a || !b) { a = 4; b = 3; }
    *pw = ww; *ph = (int)((long long)ww * b / a);
    if (*ph > wh) { *ph = wh; *pw = (int)((long long)wh * a / b); }
    *px = (ww - *pw) / 2; *py = (wh - *ph) / 2;
}

/* ---------------------------------------------------------------- levels */
/* Buzz levels up from 1 to 50. Experience comes from two things only: coins picked up and
 * enemies defeated. The total is kept in level_stand.txt next to the program. */
#define KILL_CAVE  0x8000D360u
#define KILL_COUNT 0x8000D3A0u
#define KILL_AT    0x8006D9CCu   /* jal 80069804: an object's health has run out */
#define KILL_OLD   0x0C01A601u
/* The total also lives in free guest memory, so that a save state (F7) carries it along. */
#define XP_SAVED   0x8000D3A4u
#define XP_MARK    0x8000D3A8u
#define XP_MAGIC   0x58503031u
#define XP_COIN    10
#define XP_KILL    50
#define LEVEL_MAX  50

static volatile int x_level = 1, x_have, x_need = 100, x_gain, x_up, x_serial = 1;
static int x_total = -1;
static volatile int x_shown;   /* experience named below the bar */

/* The look: Buzz as the game draws him, or our red robot (a texture pack), which level
 * SKIN_LEVEL unlocks. Without a choice yet the robot is worn once it is there. */
void gpu_hd_textures_set_hidden(int hidden);
static int skin_choice = -2;   /* -2 not read yet, -1 none, 0 Buzz, 1 robot */
static int skin_red(void);
static void skin_pick(int red);

static int xp_step(int level) { return 100 + 20 * (level - 1); }   /* from this level to the next */

static void xp_split(void)
{
    int level = 1, rest = x_total;
    while (level < LEVEL_MAX && rest >= xp_step(level)) rest -= xp_step(level++);
    x_level = level;
    x_need = xp_step(level);
    x_have = level < LEVEL_MAX ? rest : x_need;
    ++x_serial;
}

static void xp_path(char* path)
{
    const char* test = getenv("TS2_XP_DATEI");
    if (test) { snprintf(path, MAX_PATH, "%s", test); return; }
    DWORD n = GetModuleFileNameA(NULL, path, MAX_PATH);
    while (n && path[n - 1] != '\\') --n;
    snprintf(path + n, MAX_PATH - n, "level_stand.txt");
}

static void skin_path(char* path)
{
    xp_path(path);
    const size_t n = strlen(path);
    snprintf(path + n, MAX_PATH - n, ".skin");
}

static int skin_red(void)
{
    if (skin_choice == -2) {
        char path[MAX_PATH + 8];
        skin_path(path);
        FILE* f = fopen(path, "r");
        skin_choice = -1;
        if (f) { if (fscanf(f, "%d", &skin_choice) != 1) skin_choice = -1; fclose(f); }
    }
    return x_level >= SKIN_LEVEL && skin_choice != 0;
}

static void skin_pick(int red)
{
    char path[MAX_PATH + 8];
    skin_path(path);
    skin_choice = red != 0;
    FILE* f = fopen(path, "w");
    if (f) { fprintf(f, "%d\n", skin_choice); fclose(f); }
    m_dirty = 1;
}

static void xp_load(void)
{
    char path[MAX_PATH];
    xp_path(path);
    x_total = 0;
    FILE* f = fopen(path, "r");
    if (f) {
        if (fscanf(f, "%d", &x_total) != 1 || x_total < 0) x_total = 0;
        fclose(f);
    }
    xp_split();
}

static void xp_store(void)
{
    char path[MAX_PATH], temp[MAX_PATH + 4];
    xp_path(path);
    snprintf(temp, sizeof temp, "%s.neu", path);
    FILE* f = fopen(temp, "w");
    if (!f) return;
    const int ok = fprintf(f, "%d\n", x_total) > 0;
    if (!fclose(f) && ok) MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING);
}

static void xp_install(void)
{
    /* Count only objects that are characters (bit 2 of byte 26 of their kind), not crates. */
    static const uint32_t code[] = {
        0x8C880094, 0x00000000, 0x9108001A, 0x00000000, 0x31080002,   /* kind of a0 */
        0x11000006, 0x00000000,                                        /* no character: skip */
        0x3C088001, 0x8D09D3A0, 0x00000000, 0x25290001, 0xAD09D3A0,   /* count++ */
        0x0801A601, 0x00000000,                                        /* j 80069804 */
    };
    if (psx_mod_read_word(KILL_AT) != KILL_OLD) return;
    for (unsigned i = 0; i < COUNT(code); ++i) psx_mod_write_code_word(KILL_CAVE + 4 * i, code[i]);
    psx_mod_write_word(KILL_COUNT, 0);
    psx_mod_write_code_word(KILL_AT, 0x0C000000u | ((KILL_CAVE & 0x0FFFFFFFu) >> 2));
}

/* From level 5: pink laser shots, the fully charged one golden, and a sound of our own when
 * the level is reached. Only the look changes, not the damage. */
#define POWER_LEVEL 5
#define TURBO_LEVEL 10
#define WINGS_LEVEL 15
#define LASER_FLAG  0x8000D3ACu   /* 1 from POWER_LEVEL on */
#define LASER_CAVE  0x8000D3C0u
#define SHOT_COUNT 0x8000D450u   /* golden shots made so far */
#define LASER_AT    0x8007F010u   /* the new shot has its colour and width */
#define LASER_OLD   0x27A40018u   /* addiu a0,sp,24 */
#define SHOTS       0x800B2798u   /* 4 entries of 44 bytes: +36 time left, +40 R,G,B, +43 width */

static void shot_sound(void);
static void level_reached(int before);

static void laser_vblank(void)
{
    /* Entry in s3. Red (128,0,0) becomes pink, yellow (128,128,0) gold and wider; green stays. */
    static const uint32_t code[] = {
        0x3C088001, 0x8D08D3AC, 0x00000000, 0x11000017, 0x00000000,   /* flag off: end */
        0x92680028, 0x92690029, 0x00000000, 0x11000012, 0x00000000,   /* no red: end */
        0x15200005, 0x240A0060,                                        /* green part: gold */
        0x24090028, 0xA2690029, 0x0800350B, 0xA26A002A,               /* pink */
        0x24090050, 0xA2690029, 0x240A0004, 0xA26A002A,               /* gold */
        0x240A0070, 0xA26A002B,                                        /* wider */
        0x3C088001, 0x8D09D450, 0x00000000, 0x25290001, 0xAD09D450,   /* count the golden shot */
        0x0801FC06, 0x27A40018,                                        /* j 8007F018 */
    };
    static unsigned tick;
    ++tick;
    if (psx_mod_read_word(LASER_AT) == LASER_OLD) {
        for (unsigned i = 0; i < COUNT(code); ++i) psx_mod_write_code_word(LASER_CAVE + 4 * i, code[i]);
        psx_mod_write_word(LASER_FLAG, 0);
        psx_mod_write_code_word(LASER_AT, 0x08000000u | ((LASER_CAVE & 0x0FFFFFFFu) >> 2));
    }
    if (psx_mod_read_word(LASER_AT) != (0x08000000u | ((LASER_CAVE & 0x0FFFFFFFu) >> 2))) return;
    /* A loaded save state brings the routine of the program version it was saved with. */
    for (unsigned i = 0; i < COUNT(code); ++i)
        if (psx_mod_read_word(LASER_CAVE + 4 * i) != code[i]) psx_mod_write_code_word(LASER_CAVE + 4 * i, code[i]);
    psx_mod_write_word(LASER_FLAG, x_level >= POWER_LEVEL);
    /* The routine counts every golden shot as it is made, so none is missed: one that hits
     * something at once is gone before the next picture. */
    static uint32_t heard; static int listening;
    const uint32_t made = psx_mod_read_word(SHOT_COUNT);
    if (listening && made - heard >= 1 && made - heard <= 4) shot_sound();
    heard = made; listening = 1;
    for (int i = 0; i < 4; ++i) {   /* the golden shot shimmers */
        const uint32_t e = SHOTS + 44 * i;
        const int now = (int16_t)psx_mod_read_half(e + 36);
        if (now <= 0 || psx_mod_read_byte(e + 40) != 128 ||
            psx_mod_read_byte(e + 42) != 4) continue;
        const int bright = tick & 4;
        psx_mod_write_byte(e + 41, bright ? 92 : 68);
        psx_mod_write_byte(e + 43, bright ? 128 : 104);
    }
}

/* Play 16 bit mono at 44100 Hz; each sound has its own stream. */
static void play_sound(SDL_AudioStream** stream, const int16_t* pcm, uint32_t bytes, const char* test)
{
    if (test) {   /* automated test: the sound as a WAV file */
        FILE* f = fopen(test, "wb");
        if (f) {
            const uint32_t head[] = {0x46464952u, bytes + 36, 0x45564157u, 0x20746D66u, 16, 0x00010001u,
                                     44100, 88200, 0x00100002u, 0x61746164u, bytes};
            fwrite(head, 4, COUNT(head), f);
            fwrite(pcm, 1, bytes, f);
            fclose(f);
        }
    }
    if (!*stream) {
        const SDL_AudioSpec spec = {SDL_AUDIO_S16, 1, 44100};
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
        *stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
        if (!*stream) return;
    }
    SDL_ClearAudioStream(*stream);
    SDL_PutAudioStreamData(*stream, pcm, (int)bytes);
    SDL_ResumeAudioStreamDevice(*stream);
}

/* A rising four-note fanfare, made here: no sound of the game or anyone else. */
static void power_sound(void)
{
    enum { RATE = 44100, LEN = RATE * 13 / 10 };
    static SDL_AudioStream* stream;
    static int16_t pcm[LEN];
    static const float note[] = {523.25f, 659.25f, 783.99f, 1046.5f};   /* C E G C */
    const int volume = psx_mod_read_byte(VOL_SOUND);
    const float gain = 0.34f * (volume > 10 ? 10 : volume) / 10.0f;
    float phase = 0, high = 0;
    for (int i = 0; i < LEN; ++i) {
        const float t = (float)i / RATE;
        const int n = t < 0.36f ? (int)(t / 0.12f) : 3;
        const float f = note[n] * (n == 3 ? 1.0f + 0.006f * sinf(t * 44.0f) : 1.0f);
        phase += f / RATE; high += 2.0f * f / RATE;
        const float env = n < 3 ? 1.0f - 0.35f * fmodf(t, 0.12f) / 0.12f : expf(-(t - 0.36f) * 2.6f);
        const float tail = i > LEN - RATE / 20 ? (float)(LEN - i) / (RATE / 20) : 1.0f;
        const float v = sinf(6.2831853f * phase) + 0.35f * sinf(6.2831853f * high) +
                        (phase - floorf(phase) < 0.5f ? 0.18f : -0.18f);
        pcm[i] = (int16_t)(v / 1.53f * env * tail * (i < 200 ? i / 200.0f : 1.0f) * gain * 32767.0f);
    }
    play_sound(&stream, pcm, sizeof pcm, getenv("TS2_TON_DATEI"));
}

/* What a new level brings. Turbo shoes make the sprint much faster (pc_controls.c asks
 * menu_level), with the wings Buzz glides while the jump button is held. */
#define GLIDE_FALL 350   /* fastest sinking while gliding, same unit as SPEED_Y */
static volatile int un_level, un_left, un_serial;
int menu_level(void) { return x_level; }

static void level_reached(int before)
{
    static const int at[] = {POWER_LEVEL, TURBO_LEVEL, WINGS_LEVEL};
    for (int i = 2; i >= 0; --i)
        if (before < at[i] && x_level >= at[i]) {
            power_sound();
            if (i) { un_level = at[i]; un_left = 6 * 50; ++un_serial; }
            return;
        }
}

/* The charged shot: a bright beam falling in pitch, a hiss and a deep thump, made here too. */
static void shot_sound(void)
{
    enum { RATE = 44100, LEN = RATE * 85 / 100 };
    static SDL_AudioStream* stream;
    static int16_t pcm[LEN];
    const int volume = psx_mod_read_byte(VOL_SOUND);
    const float gain = 0.38f * (volume > 10 ? 10 : volume) / 10.0f;
    float beam = 0, ring = 0, thump = 0, hiss = 0;
    uint32_t noise = 0x2545F491u;
    for (int i = 0; i < LEN; ++i) {
        const float t = (float)i / RATE;
        beam += (180.0f + 2200.0f * expf(-t * 7.0f)) / RATE;
        ring += 90.0f / RATE;
        thump += (45.0f + 110.0f * expf(-t * 14.0f)) / RATE;
        noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5;
        hiss += 0.35f * (((int32_t)noise / 2147483648.0f) - hiss);
        const float saw = 2.0f * (beam - floorf(beam)) - 1.0f;
        const float v = (0.55f * saw + 0.45f * sinf(6.2831853f * beam * 1.5f)) *
                            (0.7f + 0.3f * sinf(6.2831853f * ring)) * expf(-t * 3.2f) +
                        0.8f * sinf(6.2831853f * thump) * expf(-t * 7.0f) + 0.9f * hiss * expf(-t * 11.0f);
        const float fade = (i < 80 ? i / 80.0f : 1.0f) * (i > LEN - RATE / 10 ? (float)(LEN - i) / (RATE / 10) : 1.0f);
        pcm[i] = (int16_t)(tanhf(v) * fade * gain * 32767.0f);
    }
    play_sound(&stream, pcm, sizeof pcm, getenv("TS2_SCHUSSTON_DATEI"));
}

static void xp_vblank(void)
{
    static int coins = -1, unsaved;
    static uint32_t kills; static int have_kills;
    if (x_total < 0) xp_load();
    if (x_gain && !--x_gain) ++x_serial;
    if (x_up && !--x_up) ++x_serial;
    if (unsaved && !--unsaved) xp_store();
    xp_install();
    const int ingame = psx_mod_read_word(KILL_AT) == (0x0C000000u | ((KILL_CAVE & 0x0FFFFFFFu) >> 2));
    if (ingame && psx_mod_read_word(XP_MARK) == XP_MAGIC) {
        /* Only this routine changes the value, so a difference means a save state was loaded. */
        const int saved = (int)psx_mod_read_word(XP_SAVED);
        if (saved >= 0 && saved != x_total) {
            x_total = saved;
            x_gain = x_up = 0;
            coins = -1; have_kills = 0;
            xp_split();
            xp_store(); unsaved = 0;
        }
    } else if (ingame) {   /* fresh start, or a state from before this: keep what there is */
        psx_mod_write_word(XP_SAVED, (uint32_t)x_total);
        psx_mod_write_word(XP_MARK, XP_MAGIC);
    }
    int won = 0;
    const uint32_t k = psx_mod_read_word(KILL_COUNT);
    /* A jump of many at once is a loaded save state, not play. */
    if (have_kills && k > kills && k - kills <= 5) won += (int)(k - kills) * XP_KILL;
    kills = k; have_kills = psx_mod_read_word(KILL_AT) != KILL_OLD;
    const int c = h_on ? (int16_t)psx_mod_read_half(COINS) : -1;
    if (coins >= 0 && c > coins && c - coins <= 5) won += (c - coins) * XP_COIN;
    coins = c;
    if (!won || x_level >= LEVEL_MAX) return;
    static int shown;
    const int before = x_level;
    shown = x_gain ? shown + won : won;
    x_total += won;
    if (ingame) psx_mod_write_word(XP_SAVED, (uint32_t)x_total);
    x_gain = 90;
    xp_split();
    if (x_level > before) x_up = 200;
    level_reached(before);
    if (!unsaved) unsaved = 100;
    if (x_level > before) { xp_store(); unsaved = 0; }
    x_shown = shown;
}

/* The level display at the top centre, from the player's template (dl/hudgen_level.py):
 * hud_level = panel with an empty bar, hud_level_voll = the filled bar alone. Numbers are drawn
 * here. Template coordinates, cut-out origin (76,44), 1714 wide. */
static const char* xp_rank(int level)
{
    return level >= 50 ? "LEGENDE" : level >= 35 ? "ELITE" : level >= 20 ? "VETERAN" : level >= 10 ? "RANGER"
         : level >= 5 ? "KADETT" : level >= 2 ? "LEHRLING" : "REKRUT";
}

static const uint32_t* xp_render(int pw, int ph, int* out_w, int* out_h)
{
    static Pic empty, full; static int tried;
    static uint32_t *buf, *scaled, *bar; static int bw, bh, panel_h, last;
    if (!tried) { tried = 1; empty = hud_load("hud_level"); full = hud_load("hud_level_voll"); }
    if (!empty.px || !full.px) return NULL;
    const int w = ph * 54 / 100, ph_panel = w * empty.h / empty.w, h = ph_panel * 140 / 100;
    if (ph_panel < 40 || w > pw || h > ph) return NULL;
    *out_w = w; *out_h = h;
    if (buf && bw == w && bh == h && last == x_serial) return buf;
    if (bw != w || bh != h) {
        free(buf); free(scaled); free(bar);
        buf = malloc((size_t)w * h * 4);
        scaled = malloc((size_t)w * ph_panel * 4);
        bar = malloc((size_t)w * ph_panel * 4);
        bw = w; bh = h; panel_h = ph_panel;
        if (scaled) hud_scale(&empty, scaled, w, ph_panel);
        if (bar) hud_scale(&full, bar, w, ph_panel);
    }
    if (!buf || !scaled || !bar) return NULL;
    last = x_serial;
    memset(buf, 0, (size_t)w * h * 4);
    memcpy(buf, scaled, (size_t)w * panel_h * 4);

    uint32_t* const was = canvas; const int was_w = canvas_w, was_h = canvas_h;
    canvas = buf; canvas_w = w; canvas_h = h;
    const float k = (float)w / 1714.0f;
#define LX(v) ((int)(((v) - 76) * k + 0.5f))
#define LY(v) ((int)(((v) - 44) * k + 0.5f))
    const float frac = x_level >= LEVEL_MAX ? 1.0f : (float)x_have / x_need;
    const float fill = 169.0f + 1527.0f * frac;   /* right end of the filled part */
    for (int y = LY(250); y <= LY(304) && y < panel_h; ++y) {
        const float ty = y / k + 44;
        const int end = frac >= 1.0f ? w : LX(fill + (276.5f - ty) * 30.0f / 49.0f);
        for (int x = 0; x < end && x < w && frac > 0; ++x)
            blend(x, y, bar[y * w + x] & 0xFFFFFF, (int)(bar[y * w + x] >> 24));
    }
    if (frac > 0 && frac < 1.0f) {   /* spark at the end of the filled part */
        const int cx = LX(fill), cy = LY(276), r = (int)(40 * k) + 1;
        for (int y = -r; y <= r; ++y)
            for (int x = -r; x <= r; ++x) {
                const float d = sqrtf((float)(x * x + y * y)) / r;
                if (d < 1.0f) blend(cx + x, cy + y, 0xE8FFC0, (int)(230 * (1 - d) * (1 - d)));
            }
    }
    char s[64];
    snprintf(s, sizeof s, "%02d", x_level);
    text(LX(932), LY(158), (int)(70 * k), 0, 0xFFD98A, 60, s);
    if (x_level < LEVEL_MAX) snprintf(s, sizeof s, "RANG: %s  //  NOCH %d XP", xp_rank(x_level), x_need - x_have);
    else snprintf(s, sizeof s, "RANG: LEGENDE  //  MAXIMUM");
    text(LX(1708), LY(206), (int)(36 * k), 1, 0xC8E8D8, 0, s);
    if (x_level < LEVEL_MAX) snprintf(s, sizeof s, "%d / %d XP", x_have, x_need);
    else snprintf(s, sizeof s, "MAX");
    text(LX(932), LY(355), (int)(56 * k), 0, 0xF2F8FF, 0, s);
    snprintf(s, sizeof s, "%d%%", (int)(frac * 100));
    text(LX(932), LY(404), (int)(32 * k), 0, 0x8CF08C, 0, s);
    if (x_up) text(w / 2, panel_h + (h - panel_h) / 2, (int)(92 * k), 0, 0xFFD23C, 130, "LEVEL UP!");
    else if (x_gain) {
        snprintf(s, sizeof s, "+%d XP", x_shown);
        text(w / 2, panel_h + (h - panel_h) / 2, (int)(86 * k), 0, 0xA6FF9C, 120, s);
    }
#undef LX
#undef LY
    canvas = was; canvas_w = was_w; canvas_h = was_h;
    return buf;
}

/* ---------------------------------------------------------------- developer mode (F1) */
enum { D_LEVEL, D_XP, D_GOD, D_LIVES, D_COINS, D_UNLOCK, D_CLOSE, D_ROWS };
static volatile int d_open, d_sel, d_god, d_lives, d_unlocked, d_serial = 1;
static volatile LONG d_req_row = -1, d_req_dir;          /* done once per picture */
static volatile int d_x, d_y, d_w, d_h, d_ww, d_wh;      /* where the panel is in the window */
#define D_TITLE 0.155f                                   /* parts of the panel height */
#define D_STEP  0.110f

static void dev_act(int row, int dir)
{
    if (row == D_CLOSE) { d_open = 0; return; }
    d_req_dir = dir; InterlockedExchange(&d_req_row, row);
}

static void dev_key(int scancode)
{
    ++d_serial;
    switch (scancode) {
    case SDL_SCANCODE_W: case SDL_SCANCODE_UP: d_sel = (d_sel + D_ROWS - 1) % D_ROWS; break;
    case SDL_SCANCODE_S: case SDL_SCANCODE_DOWN: d_sel = (d_sel + 1) % D_ROWS; break;
    case SDL_SCANCODE_A: case SDL_SCANCODE_LEFT: if (d_sel != D_CLOSE) dev_act(d_sel, -1); break;
    case SDL_SCANCODE_D: case SDL_SCANCODE_RIGHT: if (d_sel != D_CLOSE) dev_act(d_sel, 1); break;
    case SDL_SCANCODE_SPACE: case SDL_SCANCODE_RETURN: dev_act(d_sel, 1); break;
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_E: case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_F1:
        d_open = 0; break;
    default: break;
    }
}

static void dev_pointer(SDL_WindowID id, float mx, float my, int click)
{
    SDL_Window* win = SDL_GetWindowFromID(id);
    int ww = 0, wh = 0;
    if (!win || !SDL_GetWindowSize(win, &ww, &wh) || ww <= 0 || wh <= 0 || d_h <= 0) return;
    const float x = mx * d_ww / ww - d_x, y = my * d_wh / wh - d_y;
    const int row = y < D_TITLE * d_h ? -1 : (int)((y - D_TITLE * d_h) / (D_STEP * d_h));
    if (x < 0 || x >= d_w || row < 0 || row >= D_ROWS) return;
    if (row != d_sel) { d_sel = row; ++d_serial; }
    if (click) { dev_act(row, row == D_LEVEL && x < d_w * 0.73f ? -1 : 1); ++d_serial; }
}

static int dev_input(const SDL_Event* e)
{
    if (e->type == SDL_EVENT_KEY_DOWN) {
        const int k = e->key.scancode;
        if (k >= SDL_SCANCODE_F2 && k <= SDL_SCANCODE_F12) return 0;   /* save states and the like */
        const int step = k == SDL_SCANCODE_A || k == SDL_SCANCODE_D || k == SDL_SCANCODE_W ||
                         k == SDL_SCANCODE_S || (k >= SDL_SCANCODE_RIGHT && k <= SDL_SCANCODE_UP);
        if (!e->key.repeat || step) dev_key(k);
        return 1;
    }
    if (e->type == SDL_EVENT_MOUSE_MOTION) { dev_pointer(e->motion.windowID, e->motion.x, e->motion.y, 0); return 1; }
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        if (e->button.button == SDL_BUTTON_LEFT) dev_pointer(e->button.windowID, e->button.x, e->button.y, 1);
        else if (e->button.button == SDL_BUTTON_RIGHT) d_open = 0;
        return 1;
    }
    if (e->type == SDL_EVENT_MOUSE_WHEEL) { if (d_sel != D_CLOSE) dev_act(d_sel, e->wheel.y > 0 ? 1 : -1); return 1; }
    if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        const int b = e->gbutton.button;
        dev_key(b == SDL_GAMEPAD_BUTTON_DPAD_UP ? SDL_SCANCODE_UP : b == SDL_GAMEPAD_BUTTON_DPAD_DOWN ? SDL_SCANCODE_DOWN
                : b == SDL_GAMEPAD_BUTTON_DPAD_LEFT ? SDL_SCANCODE_LEFT : b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT ? SDL_SCANCODE_RIGHT
                : b == SDL_GAMEPAD_BUTTON_SOUTH ? SDL_SCANCODE_RETURN : b == SDL_GAMEPAD_BUTTON_EAST ? SDL_SCANCODE_ESCAPE : 0);
        return 1;
    }
    return 0;
}

static void dev_set_level(int level)
{
    level = level < 1 ? 1 : level > LEVEL_MAX ? LEVEL_MAX : level;
    const int before = x_level;
    int total = 0;
    for (int l = 1; l < level; ++l) total += xp_step(l);
    x_total = total;
    x_gain = x_up = 0;
    xp_split();
    level_reached(before);
}

static void dev_vblank(void)
{
    const LONG row = InterlockedExchange(&d_req_row, -1);
    if (!h_on) { d_open = 0; }
    if (getenv("TS2_DEV_TEST")) {   /* automated test: a key number written by the test */
        const uint32_t key = psx_mod_read_word(0x8000D3B0u);
        if (key && key < 512) {
            psx_mod_write_word(0x8000D3B0u, 0);
            if (key == SDL_SCANCODE_F1 && !d_open) { d_open = h_on; d_sel = 0; ++d_serial; }
            else if (d_open) dev_key((int)key);
        }
    }
    if (x_total >= 0 && row >= 0) {
        const int before = x_total;
        if (row == D_LEVEL) dev_set_level(x_level + d_req_dir);
        else if (row == D_XP && x_level < LEVEL_MAX) {
            const int level = x_level;
            x_total += 50;
            xp_split();
            x_shown = 50; x_gain = 90;
            if (x_level > level) x_up = 200;
            level_reached(level);
        } else if (row == D_GOD) d_god = !d_god;
        else if (row == D_LIVES) d_lives = !d_lives;
        else if (row == D_COINS) {   /* more than five at once gives no experience */
            const int c = (int16_t)psx_mod_read_half(COINS);
            psx_mod_write_half(COINS, (uint16_t)(c + 10 > 99 ? 99 : c + 10));
        } else if (row == D_UNLOCK) {
            for (int i = 0; i < 16; ++i) psx_mod_write_byte(0x800C19D7u + i, 0x1F);
            d_unlocked = 1;
        }
        if (x_total != before) {
            if (psx_mod_read_word(XP_MARK) == XP_MAGIC) psx_mod_write_word(XP_SAVED, (uint32_t)x_total);
            xp_store();
        }
        ++d_serial;
    }
    if (h_on && d_god) psx_mod_write_half(ENERGY, 14);
    if (h_on && d_lives && (int16_t)psx_mod_read_half(LIVES) < 5) psx_mod_write_half(LIVES, 5);
}

/* A panel with cut corners, like the game's new display. */
static void cut_box(Box b, int cut, uint32_t fill, int alpha, uint32_t left, uint32_t right)
{
    for (int y = 0; y < b.h; ++y) {
        const int dy = y < b.h - 1 - y ? y : b.h - 1 - y, in = dy < cut ? cut - dy : 0;
        for (int x = in; x < b.w - in; ++x) {
            const int edge = x < in + 2 || x >= b.w - in - 2 || dy < 2;
            const float t = (float)x / b.w;
            const uint32_t line = (uint32_t)((left >> 16 & 255) * (1 - t) + (right >> 16 & 255) * t) << 16 |
                                  (uint32_t)((left >> 8 & 255) * (1 - t) + (right >> 8 & 255) * t) << 8 |
                                  (uint32_t)((left & 255) * (1 - t) + (right & 255) * t);
            blend(b.x + x, b.y + y, edge ? line : fill, edge ? 255 : alpha);
        }
    }
}

static const uint32_t* dev_render(int ph, int* out_w, int* out_h)
{
    static uint32_t* buf; static int bw, bh, last;
    const int h = ph * 62 / 100, w = ph * 66 / 100;
    if (h < 100) return NULL;
    *out_w = w; *out_h = h;
    if (buf && bw == w && bh == h && last == d_serial + x_serial * 1000) return buf;
    if (bw != w || bh != h) { free(buf); buf = malloc((size_t)w * h * 4); bw = w; bh = h; }
    if (!buf) return NULL;
    last = d_serial + x_serial * 1000;
    memset(buf, 0, (size_t)w * h * 4);
    uint32_t* const was = canvas; const int was_w = canvas_w, was_h = canvas_h;
    canvas = buf; canvas_w = w; canvas_h = h;
    const Box all = {0, 0, w, h};
    cut_box(all, h / 14, 0x151E30, 238, 0x5CE68A, 0xE8B454);
    text(w / 2, h * 8 / 100, h * 7 / 100, 0, 0xF2F8FF, 70, "ENTWICKLER-MODUS");
    for (int y = h * 13 / 100; y < h * 13 / 100 + 2; ++y)
        for (int x = w / 8; x < w * 7 / 8; ++x) blend(x, y, x < w / 2 ? 0x5CE68A : 0xE8B454, 200);
    static const char* name[D_ROWS] = {"Level", "+50 XP", "Unverwundbar", "Unendliche Leben",
                                       "+10 Münzen (ohne XP)", "Alle Level freischalten", "Schließen"};
    for (int i = 0; i < D_ROWS; ++i) {
        const Box r = {w * 5 / 100, (int)(h * (D_TITLE + i * D_STEP)), w * 90 / 100, (int)(h * D_STEP * 0.86f)};
        const int on = i == d_sel, mid = r.y + r.h / 2, size = r.h * 52 / 100;
        cut_box(r, r.h / 2, on ? 0x1F4A3C : 0x0C1322, on ? 245 : 200, on ? 0x8CFF9C : 0x3C5A66,
                on ? 0xFFD98A : 0x3C5A66);
        text(r.x + r.w * 7 / 100, mid, size, -1, on ? 0xFFFFFF : 0xC8D8E4, on ? 60 : 0, name[i]);
        char v[32] = "";
        if (i == D_LEVEL) snprintf(v, sizeof v, "\xE2\x80\xB9  %02d  \xE2\x80\xBA", x_level);
        else if (i == D_XP) snprintf(v, sizeof v, x_level < LEVEL_MAX ? "%d / %d" : "MAX", x_have, x_need);
        else if (i == D_GOD) snprintf(v, sizeof v, d_god ? "AN" : "AUS");
        else if (i == D_LIVES) snprintf(v, sizeof v, d_lives ? "AN" : "AUS");
        else if (i == D_UNLOCK && d_unlocked) snprintf(v, sizeof v, "erledigt");
        const int lit = (i == D_GOD && d_god) || (i == D_LIVES && d_lives);
        if (v[0]) text(r.x + r.w * 93 / 100, mid, size, 1, lit ? 0x8CFF9C : 0xFFD98A, 0, v);
    }
    text(w / 2, h * 96 / 100, h * 33 / 1000, 0, 0x8FA8B8, 0,
         "W/S wählen  ·  A/D ändern  ·  Leertaste  ·  F1 zu");
    canvas = was; canvas_w = was_w; canvas_h = was_h;
    return buf;
}

/* ------------------------------------------------------------- power-up */
/* A pickup on the desk in Andy's room: for 60 seconds Buzz can jump three times. The pickup is
 * drawn by us over the picture (it does not hide behind things); the jump itself is the game's. */
/* Andy's house is told by words of its own code and data (found by comparing levels 1 to 3). */
static int in_andys_house(void)
{
    return psx_mod_read_word(0x800D2FE4u) == 0x3C02800Du && psx_mod_read_word(0x800D3AD0u) == 0x3C01800Du &&
           psx_mod_read_word(0x800C9E78u) == 0x00FF0006u;
}
#define PHASE      0x800B25FCu   /* 0 ground, 1 jump, 2 fall, 5 double jump, 6 fall after it */
#define ANIM_STEP  0x800B25F2u   /* picture of Buzz's current movement, counts up */
#define AIR_TIME   0x800A1708u   /* game pictures of falling; 80 = long fall pose and hard landing */
#define BUZZ_STEP  0x800B25EEu   /* and 800B25F2 */
#define BUZZ_ANIM  0x800B2600u   /* and 800B2602 */
#define SPEED_Y    0x800B25DCu   /* Buzz's vertical speed, negative = up, +256 a picture */
#define PAD_HELD   0x800A15CCu   /* the game's buttons held, 1 = down */
#define JUMP3_SPEED 2200
#define CAM        0x800BA430u   /* +0 position, +0x20 pitch, +0x28 yaw (4096 a turn) */
#define BUZZ       0x800B2570u
#define PU_LEFT    0x8000D454u   /* pictures the effect still lasts; in guest memory for F7 */
#define PU_MARK    0x8000D458u
#define PU_MAGIC   0x50553301u
#define PU_TIME    (60 * 50)
#define PU_X       179612
#define PU_Y       (-7600)       /* half a Buzz above the desk */
#define PU_Z       (-151333)
#define PU_RADIUS  5200.0

static volatile int pu_show, pu_left, pu_tick;
static float pu_aspect = 9.0f / 16.0f;   /* picture height / width, for the projection */
static void pickup_sound(int ending)
{
    enum { RATE = 44100, LEN = RATE * 9 / 10 };
    static SDL_AudioStream* stream;
    static int16_t pcm[LEN];
    const int volume = psx_mod_read_byte(VOL_SOUND);
    const float gain = 0.34f * (volume > 10 ? 10 : volume) / 10.0f;
    const int len = ending ? RATE * 45 / 100 : LEN;
    float phase = 0;
    for (int i = 0; i < len; ++i) {
        const float t = (float)i / RATE;
        float f, env;
        if (ending) { f = t < 0.2f ? 660.0f : 440.0f; env = 1.0f - fmodf(t, 0.2f) / 0.26f; }
        else if (t < 0.45f) {   /* three springs, each higher: one, two, three */
            const int n = (int)(t / 0.15f); const float u = (t - n * 0.15f) / 0.15f;
            f = (320.0f + 170.0f * n) * (1.0f + 1.1f * u * u); env = 1.0f - 0.6f * u;
        } else {   /* and a sparkle */
            static const float note[] = {1318.5f, 1568.0f, 2093.0f};
            f = note[(int)(t / 0.05f) % 3]; env = expf(-(t - 0.45f) * 6.0f);
        }
        phase += f / RATE;
        const float v = sinf(6.2831853f * phase) + 0.3f * sinf(12.5663706f * phase);
        const float fade = (i < 150 ? i / 150.0f : 1.0f) * (i > len - 900 ? (float)(len - i) / 900 : 1.0f);
        pcm[i] = (int16_t)(v / 1.3f * env * fade * gain * 32767.0f);
    }
    play_sound(&stream, pcm, (size_t)len * 2, getenv("TS2_SPRUNGTON_DATEI"));
}

/* Gliding shows Buzz's own wings: they are out in the first pictures of the game's animation
 * number WINGS_ANIM, so that picture is held. Only the look changes; the phase of the jump stays,
 * or the held button would make the game jump again and again. */
#define WINGS_ANIM 8
#define WINGS_STEP 6
/* While he shoots the game draws his upper half from a second set of animations (number + 26),
 * and those have no wings. While gliding the branch at SHOT_POSE skips that; the shot itself
 * is not touched. */
#define SHOT_POSE      0x8007AA7Cu
#define SHOT_POSE_OLD  0x18400019u   /* blez v0: not shooting */
#define SHOT_POSE_SKIP 0x10000019u   /* always */
static void shot_pose(int skip)
{
    const uint32_t now = psx_mod_read_word(SHOT_POSE), want = skip ? SHOT_POSE_SKIP : SHOT_POSE_OLD;
    if (now != want && now == (skip ? SHOT_POSE_OLD : SHOT_POSE_SKIP)) psx_mod_write_code_word(SHOT_POSE, want);
}

static int wings_glide(void)
{
    if (!h_on || x_level < WINGS_LEVEL) return 0;
    const uint16_t phase = psx_mod_read_half(PHASE);
    if (phase == 0 || phase == 4 || phase > 6) return 0;   /* only in the air: jump and fall */
    const int32_t fall = (int32_t)psx_mod_read_word(SPEED_Y);
    if (fall <= 0 || !(psx_mod_read_half(PAD_HELD) & PAD_CROSS)) return 0;   /* rising or standing */
    if (fall > GLIDE_FALL) psx_mod_write_word(SPEED_Y, GLIDE_FALL);
    /* A glide is no long fall: without this the game keeps switching to its falling pose and
     * lets him land on all fours. */
    if ((int32_t)psx_mod_read_word(AIR_TIME) > 1) psx_mod_write_word(AIR_TIME, 1);
    for (int part = 0; part < 2; ++part) {   /* upper and lower half of the figure */
        /* Only jump and fall pictures are replaced; shooting and being hit keep their own. */
        const uint16_t anim = psx_mod_read_half(BUZZ_ANIM + 2 * part);
        if (anim > 12 || !(0x113Eu >> anim & 1)) continue;   /* 1..5, 8, 12 */
        psx_mod_write_half(BUZZ_ANIM + 2 * part, WINGS_ANIM);
        psx_mod_write_half(BUZZ_STEP + 4 * part, WINGS_STEP);
    }
    return 1;
}

static void wings_vblank(void)
{
    if (un_left) --un_left;
    shot_pose(wings_glide());
}

static void powerup_vblank(void)
{
    static int armed, used;
    pu_show = 0; pu_left = 0;
    if (!h_on) return;   /* not in a level, or paused: the time stands */
    if (psx_mod_read_word(PU_MARK) != PU_MAGIC) { psx_mod_write_word(PU_MARK, PU_MAGIC); psx_mod_write_word(PU_LEFT, 0); }
    int left = (int)psx_mod_read_word(PU_LEFT);
    if (left < 0 || left > PU_TIME) left = 0;
    if (!in_andys_house()) { psx_mod_write_word(PU_LEFT, 0); armed = 0; return; }
    ++pu_tick;
    if (left) {
        if (!--left) pickup_sound(1);
        const uint16_t phase = psx_mod_read_half(PHASE);
        /* The third jump is our own: a fresh press of the jump button after the double jump.
         * Waiting for the game to jump again only worked when the button happened to be held. */
        static int doubled, held;
        const int down = (psx_mod_read_half(PAD_HELD) & PAD_CROSS) != 0, pressed = down && !held;
        held = down;
        if (phase == 0 || phase == 1) { doubled = 0; used = 0; }   /* on the ground; 3 is still falling */
        else {
            if (!used && (phase == 5 || doubled)) ++doubled;   /* pictures since the double jump */
            if (doubled > 6 && !used && pressed) {
                psx_mod_write_half(PHASE, 5);
                psx_mod_write_half(ANIM_STEP, 0);   /* the jump movement from its start */
                psx_mod_write_word(SPEED_Y, (uint32_t)-JUMP3_SPEED);
                used = 1;
            }
        }
        psx_mod_write_word(PU_LEFT, left);
        pu_left = left;
        armed = 0;
        return;
    }
    psx_mod_write_word(PU_LEFT, 0);
    const double bx = (int32_t)psx_mod_read_word(BUZZ), by = (int32_t)psx_mod_read_word(BUZZ + 4),
                 bz = (int32_t)psx_mod_read_word(BUZZ + 8);
    const double flat = hypot(bx - PU_X, bz - PU_Z), high = fabs(by - 7000 - PU_Y);
    /* Only after he was away from it once: a save state made on the spot shows it first. */
    static double last_x, last_z;
    if (hypot(bx - last_x, bz - last_z) > 8000) armed = 0;   /* he was put somewhere else (save state) */
    last_x = bx; last_z = bz;
    if (flat > 9000) armed = 1;
    if (armed && flat < 5500 && high < 9000) {
        psx_mod_write_word(PU_LEFT, PU_TIME);
        pu_left = PU_TIME; armed = 0; used = 0;
        pickup_sound(0);
        return;
    }
    pu_show = 1;   /* drawn by the hook, into the game's own drawing list */
}

/* The medal is a small 3D model of our own, handed to the game's own drawing list, so walls and
 * furniture hide it like anything else. World list: word at (frame + 708 + table[depth]). */
#define OT_TABLE   0x800B6598u   /* per depth step 0..399: offset into the world list */
#define PK_BUF     0x8000D800u   /* packets, one buffer per picture buffer */
#define PK_SIZE    0x1380u
#define M_MAX      150
typedef struct { float p[4][3]; uint32_t c[4]; int n, flat; float flip; } Face;
static Face m_face[M_MAX]; static int m_faces;

static void face(int n, const float (*p)[3], const uint32_t* c)
{
    if (m_faces >= M_MAX) return;
    Face* f = &m_face[m_faces++];
    f->n = n;
    for (int i = 0; i < n; ++i) { memcpy(f->p[i], p[i], 12); f->c[i] = c[i]; }
}
/* a flat shape in the plane z, lit from above (c1 top, c2 bottom) */
static void plate(int n, const float* xy, float z, uint32_t c1, uint32_t c2)
{
    float p[4][3]; uint32_t c[4];
    for (int i = 0; i < n; ++i) {
        p[i][0] = xy[2 * i]; p[i][1] = xy[2 * i + 1]; p[i][2] = z;
        const float t = (xy[2 * i + 1] + 100) / 200;
        c[i] = mix(0xFF000000u | c1, c2, (int)(t < 0 ? 0 : t > 1 ? 255 : t * 255)) & 0xFFFFFF;
    }
    face(n, (const float (*)[3])p, c);
}
/* part of a ring (quads): centre, radii outside and inside (x and y), in the plane z */
static void band(int seg, float cx, float cy, float ox, float oy, float ix, float iy, float z, uint32_t c1, uint32_t c2)
{
    for (int i = 0; i < seg; ++i) {
        const float a = i * 6.2831853f / seg, b = (i + 1) * 6.2831853f / seg;
        const float q[8] = {cx + ox * cosf(a), cy + oy * sinf(a), cx + ox * cosf(b), cy + oy * sinf(b),
                            cx + ix * cosf(a), cy + iy * sinf(a), cx + ix * cosf(b), cy + iy * sinf(b)};
        plate(4, q, z, c1, c2);
    }
}
static void bar(float x1, float y1, float x2, float y2, float w, float z, uint32_t c1, uint32_t c2)
{
    const float dx = x2 - x1, dy = y2 - y1, l = sqrtf(dx * dx + dy * dy), nx = -dy / l * w, ny = dx / l * w;
    const float q[8] = {x1 + nx, y1 + ny, x2 + nx, y2 + ny, x1 - nx, y1 - ny, x2 - nx, y2 - ny};
    plate(4, q, z, c1, c2);
}
static void model_build(void)
{
    if (m_faces) return;
    /* the medal: golden ring with a blue inner edge, eight spikes, some thickness */
    for (int side = -1; side <= 1; side += 2) {
        band(16, 0, 0, 100, 100, 84, 84, 11.0f * side, 0xF0B75A, 0x8A5420);
        band(16, 0, 0, 84, 84, 74, 74, 10.0f * side, 0x86B4E0, 0x2E4670);
    }
    for (int i = 0; i < 16; ++i) {   /* outer wall */
        const float a = i * 6.2831853f / 16, b = (i + 1) * 6.2831853f / 16;
        const float p[4][3] = {{100 * cosf(a), 100 * sinf(a), -11}, {100 * cosf(b), 100 * sinf(b), -11},
                               {100 * cosf(a), 100 * sinf(a), 11}, {100 * cosf(b), 100 * sinf(b), 11}};
        const uint32_t col = sinf(a) < -0.3f ? 0xD89A45 : sinf(a) > 0.3f ? 0x6A3E18 : 0xA86C2C;
        const uint32_t c[4] = {col, col, col, col};
        face(4, p, c);
    }
    for (int i = 0; i < 8; ++i) {
        const float a = i * 6.2831853f / 8;
        const float tip[2] = {124 * cosf(a), 124 * sinf(a)};
        const float q[6] = {tip[0], tip[1], 98 * cosf(a - 0.15f), 98 * sinf(a - 0.15f),
                            98 * cosf(a + 0.15f), 98 * sinf(a + 0.15f)};
        plate(3, q, 0, 0xFFD27A, 0xA86C2C);
    }
    /* two winged sneakers */
    static const float at[2][2] = {{-24, -14}, {18, -40}};
    for (int k = 0; k < 2; ++k) {
        const float x = at[k][0], y = at[k][1], z = -2.0f - k;
        const float leg[8] = {x - 16, y - 22, x + 1, y - 22, x - 18, y + 8, x + 4, y + 4};
        const float foot[8] = {x - 18, y + 6, x + 6, y + 2, x - 18, y + 16, x + 30, y + 18};
        const float sole[8] = {x - 19, y + 16, x + 30, y + 17, x - 19, y + 23, x + 28, y + 25};
        const float toe[6] = {x + 8, y + 9, x + 30, y + 18, x + 10, y + 18};
        const float w1[6] = {x - 14, y - 10, x - 40, y - 34, x - 16, y - 24};
        const float w2[6] = {x - 15, y - 2, x - 38, y - 18, x - 16, y - 14};
        const float w3[6] = {x - 15, y + 4, x - 33, y - 4, x - 16, y - 7};
        plate(4, leg, z, 0xE9A556, 0x9A5A22); plate(4, foot, z - 0.2f, 0xE9A556, 0x9A5A22);
        plate(4, sole, z - 0.4f, 0xF4F0E6, 0xB8B0A0); plate(3, toe, z - 0.6f, 0xFFFFFF, 0xD8D0C0);
        plate(3, w1, z - 0.3f, 0xFFFFFF, 0xC0C8D8); plate(3, w2, z - 0.5f, 0xFFFFFF, 0xC0C8D8);
        plate(3, w3, z - 0.7f, 0xFFFFFF, 0xC0C8D8);
    }
    for (int s = -1; s <= 1; s += 2) {   /* arrows up */
        const float head[6] = {56.0f * s, -4, 56.0f * s - 14, 16, 56.0f * s + 14, 16};
        const float stem[8] = {56.0f * s - 6, 15, 56.0f * s + 6, 15, 56.0f * s - 6, 40, 56.0f * s + 6, 40};
        plate(3, head, -1, 0xFFD27A, 0xA86C2C); plate(4, stem, -1, 0xFFD27A, 0xA86C2C);
    }
    band(12, 0, 30, 36, 11, 28, 6, -1, 0xFFD27A, 0x8A5420);
    band(12, -4, 52, 36, 11, 28, 6, -2, 0xFFD27A, 0x8A5420);
    /* "3x" */
    bar(10, 36, 30, 36, 4, -6, 0xFFF0B0, 0xE09030); bar(28, 36, 28, 62, 4, -6.2f, 0xFFF0B0, 0xE09030);
    bar(14, 49, 29, 49, 4, -6.4f, 0xFFF0B0, 0xE09030); bar(10, 62, 30, 62, 4, -6.6f, 0xFFF0B0, 0xE09030);
    bar(37, 46, 55, 64, 3.5f, -6, 0xFFF0B0, 0xE09030); bar(55, 46, 37, 64, 3.5f, -6.2f, 0xFFF0B0, 0xE09030);
}

/* Called by the game once a picture, from the hook at its display routine. */
static void powerup_draw(struct CPUState* cpu, uint32_t address)
{
    (void)cpu; (void)address;
    if (!pu_show) return;
    model_build();
    const uint32_t frame = psx_mod_read_word(0x800A1850u);
    const int w = (int16_t)psx_mod_read_half(frame + 4), h = (int16_t)psx_mod_read_half(frame + 6);
    if (w < 256 || h < 200) return;
    static uint32_t frames[2];
    const int buffer = frames[0] == frame ? 0 : frames[1] == frame ? 1 : frames[0] ? (frames[1] = frame, 1) : (frames[0] = frame, 0);
    const double pi = 3.14159265358979323846;
    int pitch = psx_mod_read_half(CAM + 0x20) & 0xFFF;
    if (pitch > 2048) pitch -= 4096;
    const double a = pitch * pi / 2048, b = (psx_mod_read_half(CAM + 0x28) & 0xFFF) * pi / 2048;
    const double cx = (int32_t)psx_mod_read_word(CAM), cy = (int32_t)psx_mod_read_word(CAM + 4),
                 cz = (int32_t)psx_mod_read_word(CAM + 8);
    const double fx = 0.672 * pu_aspect * w, fy = 0.6408 * h;
    const double turn = pu_tick * 0.045, ct = cos(turn), st = sin(turn), back = ct < 0 ? -1 : 1;
    const double lift = 500 * sin(pu_tick * 0.09), unit = PU_RADIUS / 110.0;
    struct { double depth; int i; short x[4], y[4]; int shade; } out[M_MAX];
    int n = 0;
    double mid = 0;
    for (int i = 0; i < m_faces; ++i) {
        const Face* f = &m_face[i];
        double sum = 0; int ok = 1;
        for (int v = 0; v < f->n; ++v) {
            /* seen from behind, the emblem is mirrored back so that it still reads "3x" */
            const double mx = f->p[v][0] * back * unit, my = f->p[v][1] * unit, mz = f->p[v][2] * back * unit;
            const double dx = PU_X + mx * ct + mz * st - cx, dy = PU_Y + lift + my - cy, dz = PU_Z - mx * st + mz * ct - cz;
            const double x = dx * cos(b) - dz * sin(b), z = dx * sin(b) + dz * cos(b);
            const double depth = z * cos(a) + dy * sin(a), down = dy * cos(a) - z * sin(a);
            if (depth < 6000) { ok = 0; break; }
            const double px = w * 0.5 + fx * x / depth, py = h * 0.502 + fy * down / depth;
            if (px < -500 || px > w + 500 || py < -400 || py > h + 400) { ok = 0; break; }
            out[n].x[v] = (short)lround(px); out[n].y[v] = (short)lround(py);
            sum += depth;
        }
        if (!ok) continue;
        out[n].depth = sum / f->n; out[n].i = i; out[n].shade = 150 + (int)(106 * fabs(ct));
        mid += out[n].depth; ++n;
    }
    if (!n) return;
    mid /= n;
    for (int i = 1; i < n; ++i)   /* farthest first */
        for (int j = i; j > 0 && out[j].depth > out[j - 1].depth; --j) {
            const __typeof__(out[0]) t = out[j]; out[j] = out[j - 1]; out[j - 1] = t;
        }
    /* The game sorts a face by its middle, one step per 128 of depth, 0..399. The big faces of the
     * desk would cover the medal that stands on them, so it gets a lead of 40 steps (about its own
     * size). Far away it stays on the last steps instead of vanishing. */
    int step = (int)(mid / 128.0);
    if (step > 399) step = 399;
    step -= 40;
    if (step < 1) step = 1;
    const uint32_t entry = frame + 708 + psx_mod_read_half(OT_TABLE + 4 * step);
    const uint32_t start = PK_BUF + buffer * PK_SIZE;
    uint32_t at = start, prev = 0;
    for (int k = 0; k < n; ++k) {
        const Face* f = &m_face[out[k].i];
        const int words = 2 * f->n;
        if (at + 4 + 4 * words > start + PK_SIZE) break;
        if (prev) psx_mod_write_word(prev, (psx_mod_read_word(prev) & 0xFF000000u) | (at & 0xFFFFFFu));
        psx_mod_write_word(at, (uint32_t)words << 24);
        for (int v = 0; v < f->n; ++v) {
            const uint32_t c = f->c[v], s = (uint32_t)out[k].shade;
            const uint32_t bgr = ((c >> 16 & 255) * s >> 8) | ((c >> 8 & 255) * s >> 8) << 8 | ((c & 255) * s >> 8) << 16;
            psx_mod_write_word(at + 4 + 8 * v, (v ? 0u : (f->n == 4 ? 0x38000000u : 0x30000000u)) | bgr);
            psx_mod_write_word(at + 8 + 8 * v, (uint16_t)out[k].x[v] | (uint32_t)(uint16_t)out[k].y[v] << 16);
        }
        prev = at; at += 4 + 4 * words;
    }
    if (!prev) return;
    const uint32_t head = psx_mod_read_word(entry);
    psx_mod_write_word(prev, (psx_mod_read_word(prev) & 0xFF000000u) | (head & 0xFFFFFFu));
    psx_mod_write_word(entry, (head & 0xFF000000u) | (start & 0xFFFFFFu));
}

/* Above the timer: which ability the new level brought. */
static const uint32_t* unlock_image(int px, int py, int pw, int ph, int* x, int* y, int* w, int* h)
{
    static uint32_t* buf; static int bw, bh, drawn;
    if (!un_left) return NULL;
    const int W = ph * 78 / 100, H = ph * 120 / 1000;
    if (H < 24) return NULL;
    if (bw != W || bh != H) { free(buf); buf = malloc((size_t)W * H * 4); bw = W; bh = H; drawn = 0; }
    if (!buf) return NULL;
    if (drawn != un_serial) {
        drawn = un_serial;
        memset(buf, 0, (size_t)W * H * 4);
        uint32_t* const was = canvas; const int was_w = canvas_w, was_h = canvas_h;
        canvas = buf; canvas_w = W; canvas_h = H;
        const Box all = {0, 0, W, H};
        const int turbo = un_level == TURBO_LEVEL;
        cut_box(all, H / 4, 0x151E30, 230, 0x5CE68A, 0xE8B454);
        text(W / 2, H * 30 / 100, H * 36 / 100, 0, 0xFFD23C, 110, turbo ? "TURBO-SCHUHE UND ROTER SKIN" : "FL\xC3\x9CGEL FREIGESCHALTET");
        text(W / 2, H * 72 / 100, H * 26 / 100, 0, 0xF2F8FF, 30,
             turbo ? "Sprint-Taste: viel schneller  \xC2\xB7  Skin: Pause, dann Skins" : "Sprungtaste in der Luft halten, um zu gleiten");
        canvas = was; canvas_w = was_w; canvas_h = was_h;
    }
    *x = px + (pw - W) / 2; *y = py + ph * 740 / 1000; *w = W; *h = H;
    return buf;
}

/* Bottom middle: how long the effect still lasts. */
static const uint32_t* timer_render(const Pic* icon, int ph, int* out_w, int* out_h)
{
    static uint32_t* buf; static int bw, bh;
    const int w = ph * 60 / 100, h = ph * 90 / 1000;
    if (h < 24) return NULL;
    if (bw != w || bh != h) { free(buf); buf = malloc((size_t)w * h * 4); bw = w; bh = h; }
    if (!buf) return NULL;
    memset(buf, 0, (size_t)w * h * 4);
    uint32_t* const was = canvas; const int was_w = canvas_w, was_h = canvas_h;
    canvas = buf; canvas_w = w; canvas_h = h;
    const Box all = {0, 0, w, h};
    const int ending = pu_left < 500;
    cut_box(all, h / 4, 0x151E30, 225, ending ? 0xFF8A5C : 0x5CE68A, 0xE8B454);
    const int side = h * 88 / 100;
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            const uint32_t p = icon->px[y * icon->h / side * icon->w + x * icon->w / side];
            if (p >> 24) blend(h / 6 + x, (h - side) / 2 + y, p & 0xFFFFFF, p >> 24);
        }
    const int left = h / 6 + side + h / 5, right = w - h / 3;
    char sec[16];
    snprintf(sec, sizeof sec, "%d s", (pu_left + 49) / 50);
    text(left, h * 34 / 100, h * 40 / 100, -1, 0xF2F8FF, 40, "DREIFACHSPRUNG");
    text(right, h * 34 / 100, h * 40 / 100, 1, ending ? 0xFF8A5C : 0xFFD98A, 0, sec);
    for (int y = h * 64 / 100; y < h * 80 / 100; ++y)
        for (int x = left; x < right; ++x) {
            const int full = x - left < (long long)(right - left) * pu_left / PU_TIME;
            blend(x, y, full ? (ending ? 0xFF8A5C : 0x8CFF9C) : 0x2A3650, full ? 255 : 220);
        }
    canvas = was; canvas_w = was_w; canvas_h = was_h;
    *out_w = w; *out_h = h;
    return buf;
}

static const Pic* pickup_icon(void)
{
    static Pic icon; static int tried;
    if (!tried) { tried = 1; icon = hud_load("power_jump"); }
    return icon.px ? &icon : NULL;
}

/* Both pieces of the power-up for a picture area; which one is there, if any. */
static const uint32_t* powerup_image(int px, int py, int pw, int ph, int* x, int* y, int* w, int* h)
{
    const Pic* icon = pickup_icon();
    pu_aspect = (float)ph / pw;
    if (!icon) return NULL;
    if (pu_left) {
        const uint32_t* t = timer_render(icon, ph, w, h);
        if (t) { *x = px + (pw - *w) / 2; *y = py + ph * 885 / 1000; }
        return t;
    }
    return NULL;
}

static void hud_draw(int ww, int wh)
{
    if (!h_on) return;
    int px, py, pw, ph;
    hud_picture_area(ww, wh, &px, &py, &pw, &ph);
    for (int e = 0; e < E_COUNT; ++e) {
        int x, y, w, h;
        const uint32_t* img = hud_place(e, px, py, pw, ph, &x, &y, &w, &h);
        if (img) psx_gl_overlay_image_rect(img, w, h, ww, wh, x, y);
    }
    int w, h, ux, uy;
    const uint32_t* up = powerup_image(px, py, pw, ph, &ux, &uy, &w, &h);
    if (up) psx_gl_overlay_image_rect(up, w, h, ww, wh, ux, uy);
    const uint32_t* un = unlock_image(px, py, pw, ph, &ux, &uy, &w, &h);
    if (un) psx_gl_overlay_image_rect(un, w, h, ww, wh, ux, uy);
    const uint32_t* bar = xp_render(pw, ph, &w, &h);
    if (bar) psx_gl_overlay_image_rect(bar, w, h, ww, wh, px + (pw - w) / 2, py + ph / 80);
    const uint32_t* dev = d_open ? dev_render(ph, &w, &h) : NULL;
    if (dev) {
        d_x = px + (pw - w) / 2; d_y = py + ph * 30 / 100; d_w = w; d_h = h; d_ww = ww; d_wh = wh;
        psx_gl_overlay_image_rect(dev, w, h, ww, wh, d_x, d_y);
    }
}

static void hud_install(void)
{
    /* The "do not draw" branches become unconditional; the first one also counts. Each place
     * is checked on its own, so that a loaded save state gets what it does not have yet. */
    static const struct { uint32_t at, mask, old; } branch[] = {
        {0x80075D08u, 0xFFFF0000u, 0x1E600000u},   /* energy */
        {0x80075FFCu, 0xFFFF0000u, 0x1E600000u},   /* coins */
        {0x8007611Cu, 0xFFFF0000u, 0x1E600000u},   /* spin gauge */
        {0x800763DCu, 0xFFFF0000u, 0x12800000u},   /* laser gauge */
    };
    static const uint32_t code[] = {
        0x3C088001, 0x8D09D340, 0x00000000, 0x25290001, 0xAD09D340,   /* count++ */
        0x0801D6CF, 0x00000000,                                        /* j 80075B3C */
    };
    if (psx_mod_read_word(H_AT) == H_OLD) {
        for (unsigned i = 0; i < COUNT(code); ++i) psx_mod_write_code_word(H_CAVE + 4 * i, code[i]);
        psx_mod_write_word(H_COUNT, 0);
        psx_mod_write_code_word(H_AT, 0x08000000u | ((H_CAVE & 0x0FFFFFFFu) >> 2));
    }
    if (psx_mod_read_word(H_AT) != (0x08000000u | ((H_CAVE & 0x0FFFFFFFu) >> 2))) return;
    for (unsigned i = 0; i < COUNT(branch); ++i) {
        const uint32_t w = psx_mod_read_word(branch[i].at);
        if ((w & branch[i].mask) == branch[i].old)
            psx_mod_write_code_word(branch[i].at, 0x10000000u | (w & 0xFFFFu));
    }
    if (psx_mod_read_word(0x80076280u) == 0x0C011838u)   /* the gun picture beside that gauge */
        psx_mod_write_code_word(0x80076280u, 0);
}

/* Slide position of the game's element i: -64..0, 1 = hidden. */
static int hud_slide(int i)
{
    const uint16_t t = psx_mod_read_half(SHOWN + 2 * i);
    return t ? ((int16_t)psx_mod_read_half(SLIDE + 2 * (t > 1024 ? 1024 : t)) >> 8) - 64 : 1;
}

static void hud_vblank(void)
{
    static uint32_t last; static int since = 1000;
    static int tried, ready;
    if (!tried) { tried = 1; Pic p = hud_load(hud_el[0].file); ready = p.px != 0; free(p.px); }
    if (!ready) return;   /* without the pictures the game's own display stays */
    hud_install();
    const uint32_t count = psx_mod_read_word(H_COUNT);
    if (count != last) since = 0; else if (since < 1000) ++since;
    last = count;
    h_on = since < 8 && !psx_mod_read_half(PAUSED);
    if (!h_on) return;
    for (int e = 0; e < E_LASER; ++e) h_off[e] = hud_slide(e);
    h_value[E_LIVES] = (int16_t)psx_mod_read_half(LIVES);
    h_value[E_ENERGY] = (int16_t)psx_mod_read_half(ENERGY);
    h_value[E_COINS] = (int16_t)psx_mod_read_half(COINS);
    /* The laser panel stands for two gauges of the game: the charged shot (element 4) and the
     * charged spin attack (element 3), which goes negative while it recovers. */
    const int spin = (int32_t)psx_mod_read_word(CHARGE);
    int percent = spin > 0 ? spin * 100 / 60 : spin < 0 ? 100 + spin * 100 / 260
                : (int)psx_mod_read_word(BEAM) * 100 / 64;
    h_value[E_LASER] = percent < 0 ? 0 : percent > 100 ? 100 : percent;
    h_off[E_LASER] = hud_slide(spin ? 3 : 4);
}

/* Automated test (TS2_HUD_BILD): the display on its own, 1920x1080, see-through. */
static void hud_dump(const char* path)
{
    uint32_t* all = calloc(1920 * 1080, 4);
    if (!all) return;
    for (int e = 0; h_on && e < E_COUNT; ++e) {
        int x, y, w, h;
        const uint32_t* img = hud_place(e, 0, 0, 1920, 1080, &x, &y, &w, &h);
        for (int j = 0; img && j < h; ++j)
            for (int i = 0; i < w; ++i)
                if (x + i >= 0 && x + i < 1920 && y + j >= 0 && y + j < 1080 && img[j * w + i] >> 24)
                    all[(y + j) * 1920 + x + i] = img[j * w + i];
    }
    int bw, bh, ux, uy;
    const uint32_t* up = h_on ? powerup_image(0, 0, 1920, 1080, &ux, &uy, &bw, &bh) : NULL;
    for (int j = 0; up && j < bh; ++j)
        for (int i = 0; i < bw; ++i)
            if (ux + i >= 0 && ux + i < 1920 && uy + j >= 0 && uy + j < 1080 && up[j * bw + i] >> 24)
                all[(uy + j) * 1920 + ux + i] = up[j * bw + i];
    up = h_on ? unlock_image(0, 0, 1920, 1080, &ux, &uy, &bw, &bh) : NULL;
    for (int j = 0; up && j < bh; ++j)
        for (int i = 0; i < bw; ++i)
            if (up[j * bw + i] >> 24) all[(uy + j) * 1920 + ux + i] = up[j * bw + i];
    const uint32_t* bar = h_on ? xp_render(1920, 1080, &bw, &bh) : NULL;
    for (int j = 0; bar && j < bh; ++j)
        for (int i = 0; i < bw; ++i)
            if (bar[j * bw + i] >> 24) all[(1080 / 80 + j) * 1920 + (1920 - bw) / 2 + i] = bar[j * bw + i];
    const uint32_t* dev = h_on && d_open ? dev_render(1080, &bw, &bh) : NULL;
    for (int j = 0; dev && j < bh; ++j)
        for (int i = 0; i < bw; ++i)
            if (dev[j * bw + i] >> 24) all[(1080 * 30 / 100 + j) * 1920 + (1920 - bw) / 2 + i] = dev[j * bw + i];
    SDL_Surface* s = SDL_CreateSurfaceFrom(1920, 1080, SDL_PIXELFORMAT_ARGB8888, all, 1920 * 4);
    if (s) { SDL_SaveBMP(s, path); SDL_DestroySurface(s); }
    free(all);
}

static void overlay_draw(int ww, int wh, void* ctx)
{
    (void)ctx;
    int w, h;
    if (!m_active) { hud_draw(ww, wh); return; }
    const uint32_t* px = render(ww, wh, &w, &h);
    if (px) psx_gl_overlay_image(px, w, h, ww, wh);
}

/* ---------------------------------------------------------------- actions */
static int m_back_row;   /* row of the main page to return to */

static void go(int page, int sel) { m_page = page; m_sel = sel; m_hover = -1; m_dirty = 1; }

static void open_states(void)
{
    states_read();
    int first = ST_BACK;
    for (int i = ST_SLOTS - 1; i >= 0; --i)
        if (st_used[i]) first = i;
    m_back_row = 2;
    go(PAGE_STATES, first);
}

/* Next entry of the list that can be chosen. */
static void states_step(int d)
{
    int i = m_sel;
    do i = (i + d + ST_BACK + 1) % (ST_BACK + 1); while (i < ST_SLOTS && !st_used[i]);
    m_sel = i; m_dirty = 1;
}

static void title_accept(void)
{
    if (psx_mod_read_word(RESULT)) return;
    psx_mod_write_word(RESULT, 2);
    psx_mod_write_word(LEAVING, 23);
    m_leaving = 1;
}

/* Accept entry i of the game's own menu. */
static void game_accept(int i)
{
    if (psx_mod_read_word(RESULT)) return;
    psx_mod_write_word(M_WANT, 120 + 20 * i);
    psx_mod_write_word(RESULT, (uint32_t)(i + 2));
    psx_mod_write_word(LEAVING, 23);
    m_leaving = 1;
}

static void set_volume(uint32_t at, int level)
{
    level = level < 0 ? 0 : level > 10 ? 10 : level;
    psx_mod_write_byte(at, (uint8_t)level);
    if (at == VOL_MUSIC) m_music = level; else m_sound = level;
    if (!m_paused) { psx_mod_write_word(M_APPLY, 1); return; }
    psx_mod_write_word(P_MUSIC, (uint32_t)m_music);
    psx_mod_write_word(P_SOUND, (uint32_t)m_sound);
    psx_mod_write_word(P_VOLREQ, 1);
}

/* Which volume a row of a page sets; 0 none. */
static uint32_t volume_of(int page, int row)
{
    const int first = page == PAGE_OPTIONS ? 1 : page == PAGE_PAUSE ? 2 : -10;
    return row == first ? VOL_MUSIC : row == first + 1 ? VOL_SOUND : 0;
}

/* Let the game do what its own pause menu entry does. */
static void pause_press(int sub, int cursor)
{
    psx_mod_write_half(P_SUB, (uint16_t)sub);
    psx_mod_write_half(P_CURSOR, (uint16_t)cursor);
    psx_mod_write_word(P_PAD, PAD_CROSS);
}

static void change(int row, int dir)
{
    if (m_page == PAGE_STATES) { states_step(dir); return; }
    const uint32_t volume = volume_of(m_page, row);
    if (volume) set_volume(volume, (volume == VOL_MUSIC ? m_music : m_sound) + dir);
    else if (m_page == PAGE_PAUSE && row == 1) {
        psx_mod_write_byte(CAMERA_FLAGS, (uint8_t)(psx_mod_read_byte(CAMERA_FLAGS) ^ 0x40));
        m_camera = !m_camera; m_dirty = 1;
    }
    else if (m_page == PAGE_VIDEO) {
        psx_video_current(&video);
        if (row == 0) video.fullscreen = !video.fullscreen;
        else if (row == 1) video.texture_filter = (video.texture_filter + dir + 4) % 4;
        else if (row == 2) video.present_linear = !video.present_linear;
        else if (row == 3) {   /* off, 20, 40, 60 % */
            int k = video.scanlines ? (video.scanline_strength_pct + 10) / 20 : 0;
            if (k > 3) k = 3;
            k = (k + dir + 4) % 4;
            video.scanlines = k > 0;
            if (k) video.scanline_strength_pct = 20 * k;
        } else return;
        psx_video_apply_live(&video);
        video_save();
        m_dirty = 1;
    }
}

static void back(void)
{
    if (m_page == PAGE_OPTIONS) go(PAGE_MAIN, m_back_row);
    else if (m_page == PAGE_VIDEO) go(m_paused ? PAGE_PAUSE : PAGE_OPTIONS, m_paused ? 4 : 0);
    else if (m_page == PAGE_KEYS) go(m_paused ? PAGE_PAUSE : PAGE_OPTIONS, m_paused ? 5 : 3);
    else if (m_page == PAGE_CONFIRM) go(PAGE_PAUSE, m_confirm_quit ? 8 : 7);
    else if (m_page == PAGE_SKINS) go(PAGE_PAUSE, 6);
    else if (m_page == PAGE_PAUSE) pause_press(0, 0);
    else if (m_page == PAGE_STATES) go(PAGE_MAIN, 2);
}

static void quit_game(void)
{
    SDL_Event e; SDL_zero(e); e.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&e);
}

static void activate(int row)
{
    if (m_page == PAGE_TITLE) { title_accept(); return; }
    if (m_page == PAGE_MAIN) {
        if (row == 4) quit_game();
        else if (row == 1) { m_back_row = 1; go(PAGE_OPTIONS, 0); }
        else if (row == 2) open_states();
        else game_accept(row);
        return;
    }
    Row r[16];
    const int n = rows_of(m_page, r);
    if (row < 0 || row >= n || r[row].kind == ROW_OFF) return;
    if (m_page == PAGE_STATES) {
        if (row == ST_CARD) { go(PAGE_MAIN, 2); game_accept(2); }
        else if (row == ST_BACK) back();
        else if (savestate_request_load(row)) m_loaded = 1;
        return;
    }
    if (r[row].kind != ROW_LINK) { change(row, 1); return; }
    if (m_page == PAGE_PAUSE) {
        if (row == 0) pause_press(0, 0);
        else if (row == 4) go(PAGE_VIDEO, 0);
        else if (row == 5) go(PAGE_KEYS, 0);
        else if (row == 6) go(PAGE_SKINS, skin_red());
        else { m_confirm_quit = row == 8; go(PAGE_CONFIRM, 0); }
        return;
    }
    if (m_page == PAGE_SKINS) {
        if (row == 2) back();
        else skin_pick(row);
        return;
    }
    if (m_page == PAGE_CONFIRM) {
        if (row == 0) back();
        else if (m_confirm_quit) quit_game();
        else pause_press(3, 1);
        return;
    }
    if (m_page == PAGE_OPTIONS) {
        if (row == 0) go(PAGE_VIDEO, 0);
        else if (row == 3) go(PAGE_KEYS, 0);
        else if (row == 6) { go(PAGE_MAIN, 1); game_accept(1); }
        else back();
    } else back();
}

/* Which entry lies under a point of the drawn picture; -1 none. */
static int hit(int x, int y)
{
    const View v = view_for((int)m_view_w, (int)m_view_h);
    if (m_page == PAGE_MAIN) {
        for (int i = 4; i >= 0; --i)
            if (inside(main_box(v, i), x, y)) return i;
        return -1;
    }
    Row r[16];
    const int n = rows_of(m_page, r);
    for (int i = 0; i < n; ++i)
        if (inside(row_box(v, m_page, i, n), x, y) && r[i].kind != ROW_OFF) return i;
    return -1;
}

static void pointer(int x, int y, int click)
{
    if (m_page == PAGE_TITLE) { if (click) title_accept(); return; }
    const int i = hit(x, y);
    if (i != m_hover) { m_hover = i; m_dirty = 1; }
    if (i < 0) return;
    if (i != m_sel && !(m_page == PAGE_MAIN && i == 4)) {
        m_sel = i; m_dirty = 1;
        if (m_page == PAGE_MAIN) psx_mod_write_word(M_WANT, 120 + 20 * i);
    }
    if (!click) return;
    if (m_page != PAGE_MAIN) {
        Row r[16];
        const int n = rows_of(m_page, r);
        const Box b = row_box(view_for((int)m_view_w, (int)m_view_h), m_page, i, n);
        if (r[i].kind == ROW_SLIDER) {
            const Box s = slider_box(b);
            const uint32_t at = volume_of(m_page, i);
            const int level = at == VOL_MUSIC ? m_music : m_sound;
            if (x >= s.x && x < s.x + s.w) set_volume(at, (x - s.x) * 10 / s.w + 1);
            else set_volume(at, level + (x < s.x ? -1 : 1));
            return;
        }
        if (r[i].kind == ROW_CHOICE) { change(i, x < b.x + (int)(b.w * 0.73f) ? -1 : 1); return; }
    }
    activate(i);
}

static void pointer_window(SDL_WindowID id, float x, float y, int click)
{
    SDL_Window* w = SDL_GetWindowFromID(id);
    int ww = 0, wh = 0;
    if (!w || !SDL_GetWindowSize(w, &ww, &wh) || ww <= 0 || wh <= 0) return;
    pointer((int)(x * m_view_w / ww), (int)(y * m_view_h / wh), click);
}

static int m_mouse_ready;   /* pictures since the menu appeared: a held button does nothing */

static int input_sink(const void* event, void* ctx)
{
    (void)ctx;
    const SDL_Event* e = (const SDL_Event*)event;
    if (d_open) return dev_input(e);
    if (!m_active && h_on && e->type == SDL_EVENT_KEY_DOWN && e->key.scancode == SDL_SCANCODE_F1) {
        if (!e->key.repeat) { d_sel = 0; d_open = 1; ++d_serial; }
        return 1;
    }
    if (!m_active || m_leaving) return 0;
    if (m_page == PAGE_MAIN && (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e->type == SDL_EVENT_KEY_DOWN)) {
        int key = 0;
        if (e->type == SDL_EVENT_KEY_DOWN) key = e->key.scancode;
        else if (e->gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP) key = SDL_SCANCODE_UP;
        else if (e->gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) key = SDL_SCANCODE_DOWN;
        else if (e->gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH || e->gbutton.button == SDL_GAMEPAD_BUTTON_START) key = SDL_SCANCODE_RETURN;
        const int up = key == SDL_SCANCODE_W || key == SDL_SCANCODE_UP;
        if (up || key == SDL_SCANCODE_S || key == SDL_SCANCODE_DOWN) {
            m_sel = (m_sel + (up ? 3 : 1)) % 4; m_dirty = 1;
            psx_mod_write_word(M_WANT, 120 + 20 * m_sel);
            return 1;
        }
        if (key == SDL_SCANCODE_SPACE || key == SDL_SCANCODE_RETURN) {
            if (e->type != SDL_EVENT_KEY_DOWN || !e->key.repeat) activate(m_sel);
            return 1;
        }
        return 0;
    }
    if (m_page != PAGE_TITLE && e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {   /* the game's pad is held back */
        const int b = e->gbutton.button;
        if (b == SDL_GAMEPAD_BUTTON_START) { if (m_paused) pause_press(0, 0); }
        else if (b == SDL_GAMEPAD_BUTTON_EAST || b == SDL_GAMEPAD_BUTTON_NORTH) back();
        else if (b == SDL_GAMEPAD_BUTTON_SOUTH) activate(m_sel);
        else if (b == SDL_GAMEPAD_BUTTON_DPAD_LEFT) change(m_sel, -1);
        else if (b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) change(m_sel, 1);
        else if (b == SDL_GAMEPAD_BUTTON_DPAD_UP || b == SDL_GAMEPAD_BUTTON_DPAD_DOWN) {
            Row r[16];
            const int n = rows_of(m_page, r), d = b == SDL_GAMEPAD_BUTTON_DPAD_UP ? -1 : 1;
            int i = m_sel;
            do i = (i + d + n) % n; while (r[i].kind == ROW_OFF && i != m_sel);
            m_sel = i; m_dirty = 1;
        }
        return 1;
    }
    if (e->type == SDL_EVENT_MOUSE_MOTION) { pointer_window(e->motion.windowID, e->motion.x, e->motion.y, 0); return 1; }
    if (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        if (m_mouse_ready < 10) return 1;
        if (e->button.button == SDL_BUTTON_LEFT) pointer_window(e->button.windowID, e->button.x, e->button.y, 1);
        else if (e->button.button == SDL_BUTTON_RIGHT) back();
        return 1;
    }
    if (e->type == SDL_EVENT_MOUSE_WHEEL && m_page != PAGE_MAIN && m_page != PAGE_TITLE) {
        change(m_sel, e->wheel.y > 0 ? 1 : -1);
        return 1;
    }
    if (m_page == PAGE_TITLE) {   /* Enter goes to the game as Start; the space bar works too */
        if (e->type == SDL_EVENT_KEY_DOWN && e->key.scancode == SDL_SCANCODE_SPACE && !e->key.repeat) title_accept();
        return 0;
    }
    if (e->type != SDL_EVENT_KEY_DOWN) return 0;
    Row r[16];
    const int n = rows_of(m_page, r);
    switch (e->key.scancode) {
    case SDL_SCANCODE_W: case SDL_SCANCODE_UP:
    case SDL_SCANCODE_S: case SDL_SCANCODE_DOWN: {
        const int d = e->key.scancode == SDL_SCANCODE_W || e->key.scancode == SDL_SCANCODE_UP ? -1 : 1;
        int i = m_sel;
        do i = (i + d + n) % n; while (r[i].kind == ROW_OFF && i != m_sel);
        m_sel = i; m_dirty = 1;
        return 1;
    }
    case SDL_SCANCODE_A: case SDL_SCANCODE_LEFT: change(m_sel, -1); return 1;
    case SDL_SCANCODE_D: case SDL_SCANCODE_RIGHT: change(m_sel, 1); return 1;
    case SDL_SCANCODE_SPACE: case SDL_SCANCODE_RETURN:
        if (!e->key.repeat) activate(m_sel);
        return 1;
    case SDL_SCANCODE_ESCAPE:
        if (!e->key.repeat) { if (m_paused) pause_press(0, 0); else back(); }
        return 1;
    case SDL_SCANCODE_E: case SDL_SCANCODE_BACKSPACE:
        if (!e->key.repeat) back();
        return 1;
    default:
        return 0;
    }
}

/* Is something still held that can accept or close the pause menu? */
static int closing_held(void)
{
    static const SDL_Scancode keys[] = { SDL_SCANCODE_SPACE, SDL_SCANCODE_RETURN, SDL_SCANCODE_ESCAPE,
                                         SDL_SCANCODE_E, SDL_SCANCODE_BACKSPACE };
    static const SDL_GamepadButton pad[] = { SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST,
                                             SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_START };
    const bool* down = SDL_GetKeyboardState(NULL);
    for (unsigned i = 0; i < COUNT(keys); ++i)
        if (down[keys[i]]) return 1;
    if (SDL_GetMouseState(NULL, NULL) & (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK)) return 1;
    int n = 0, held = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n; ++i) {
        SDL_Gamepad* g = SDL_GetGamepadFromID(ids[i]);   /* only those the game has open */
        for (unsigned b = 0; g && b < COUNT(pad); ++b)
            held |= SDL_GetGamepadButton(g, pad[b]);
    }
    SDL_free(ids);
    return held;
}

/* ---------------------------------------------------------------- once per picture */
static void install(void)
{
    if (psx_mod_read_word(CALL_AT) == CALL_OLD && psx_mod_read_word(0x800D9068u) == 0x24040078u &&
        psx_mod_read_word(0x800D908Cu) == 0x2404008Cu) {
        for (unsigned i = 0; i < COUNT(cave_code); ++i)
            psx_mod_write_code_word(CAVE + 4 * i, cave_code[i]);
        for (uint32_t at = M_COUNT; at <= M_APPLY; at += 4) psx_mod_write_word(at, 0);
        psx_mod_write_code_word(CALL_AT, 0x0C000000u | ((CAVE & 0x0FFFFFFFu) >> 2));
    }
    if (psx_mod_read_word(P_AT) == P_OLD0 && psx_mod_read_word(P_AT + 4) == P_OLD1) {
        for (unsigned i = 0; i < COUNT(pause_code); ++i)
            psx_mod_write_code_word(P_CAVE + 4 * i, pause_code[i]);
        for (uint32_t at = P_COUNT; at <= P_PAD; at += 4) psx_mod_write_word(at, 0);
        psx_mod_write_code_word(P_AT + 4, 0);
        psx_mod_write_code_word(P_AT, 0x08000000u | ((P_CAVE & 0x0FFFFFFFu) >> 2));
    }
    if (psx_mod_read_word(T_CALL_AT) == T_CALL_OLD && psx_mod_read_word(0x800DA3B0u) == 0x24A53944u &&
        psx_mod_read_word(0x800DA3B8u) == 0x240400CCu) {
        for (unsigned i = 0; i < COUNT(title_code); ++i)
            psx_mod_write_code_word(T_CAVE + 4 * i, title_code[i]);
        for (uint32_t at = T_COUNT; at <= T_READY; at += 4) psx_mod_write_word(at, 0);
        psx_mod_write_code_word(T_CALL_AT, 0x0C000000u | ((T_CAVE & 0x0FFFFFFFu) >> 2));
    }
}

int menu_vblank(void)
{
    static uint32_t last; static int since = 1000, was_active, cursor_shown, test_clicks;
    static int registered;
    const char* off = getenv("TS2_MODERN_MENU");
    if (!registered) {
        registered = 1;
        psx_host_set_input_sink(input_sink, NULL);
        psx_host_overlay_set_draw_cb(overlay_draw, NULL);
    }
    hud_vblank();
    xp_vblank();
    laser_vblank();
    dev_vblank();
    wings_vblank();
    powerup_vblank();
    gpu_hd_textures_set_hidden(!skin_red());
    const char* hud_path = getenv("TS2_HUD_BILD");
    static int hud_n;
    if (hud_path && ++hud_n % 25 == 0) hud_dump(hud_path);
    if (off && *off == '0') return 0;   /* the game's own menus; the display stays ours */
    video_load();
    install();

    int fresh = 0;
    if (m_loaded) { fresh = 1; m_loaded = 0; }   /* the loaded memory brings other counter values */
    const int hooked = psx_mod_read_word(CALL_AT) == (0x0C000000u | ((CAVE & 0x0FFFFFFFu) >> 2));
    const uint32_t count = hooked ? psx_mod_read_word(M_COUNT) : 0;
    if (hooked && count != last) since = 0; else if (since < 1000) ++since;
    last = count;
    if (fresh) since = 1000;
    const int in_entries = hooked && since < 8;
    static uint32_t t_last; static int t_since = 1000;
    const int t_hooked = psx_mod_read_word(T_CALL_AT) == (0x0C000000u | ((T_CAVE & 0x0FFFFFFFu) >> 2));
    const uint32_t t_count = t_hooked ? psx_mod_read_word(T_COUNT) : 0;
    if (t_hooked && t_count != t_last) t_since = 0; else if (t_since < 1000) ++t_since;
    t_last = t_count;
    if (fresh) t_since = 1000;
    const int in_title = !in_entries && t_hooked && t_since < 8 && psx_mod_read_word(T_READY);
    static uint32_t p_last; static int p_since = 1000;
    const int p_hooked = psx_mod_read_word(P_AT) == (0x08000000u | ((P_CAVE & 0x0FFFFFFFu) >> 2));
    const uint32_t p_count = p_hooked ? psx_mod_read_word(P_COUNT) : 0;
    if (p_hooked && p_count != p_last) p_since = 0; else if (p_since < 1000) ++p_since;
    p_last = p_count;
    if (fresh) p_since = 1000;
    const int in_pause = !in_entries && !in_title && p_hooked && p_since < 8 && psx_mod_read_half(PAUSED);
    const int active = in_entries || in_title || in_pause;

    if (active) {
        if (!was_active || in_title != (m_page == PAGE_TITLE) || in_pause != m_paused) {
            m_page = in_title ? PAGE_TITLE : in_pause ? PAGE_PAUSE : PAGE_MAIN;
            m_paused = in_pause; m_sel = 0;
            m_hover = -1; m_leaving = 0; m_mouse_ready = 0; m_dirty = 1;
        }
        if (m_mouse_ready < 1000) ++m_mouse_ready;
        const int sel = ((int)psx_mod_read_word(M_SEL) - 120) / 20;
        if (m_page == PAGE_MAIN && !psx_mod_read_word(M_WANT) && sel >= 0 && sel < 4) m_sel = sel;
        m_continue = psx_mod_read_word(CONTINUE) != 0;
        m_camera = (psx_mod_read_byte(CAMERA_FLAGS) & 0x40) != 0;
        m_music = psx_mod_read_byte(VOL_MUSIC);
        m_sound = psx_mod_read_byte(VOL_SOUND);
        if (m_paused || !psx_mod_read_word(RESULT)) m_leaving = 0;
        /* While the player is busy here, the idle demo must not start. */
        float mx = 0, my = 0;
        static float px, py; static int busy;
        SDL_GetMouseState(&mx, &my);
        if (mx != px || my != py || (m_page != PAGE_MAIN && m_page != PAGE_TITLE)) busy = 600;
        px = mx; py = my;
        if (busy > 0) --busy;
        if (!in_pause) psx_mod_write_word(in_title ? T_HOLD : M_HOLD, busy > 0);
        if (!SDL_CursorVisible()) { SDL_ShowCursor(); cursor_shown = 1; }

        if (getenv("TS2_MENU_TEST") && psx_mod_read_word(M_TEST + 12)) {   /* automated test: a key */
            SDL_Event e; memset(&e, 0, sizeof e);
            e.type = SDL_EVENT_KEY_DOWN; e.key.scancode = (SDL_Scancode)psx_mod_read_word(M_TEST + 12);
            psx_mod_write_word(M_TEST + 12, 0);
            m_active = 1;
            input_sink(&e, NULL);
        }
        if (getenv("TS2_MENU_TEST")) {   /* automated test: pointer and picture without a window */
            const uint32_t at = psx_mod_read_word(M_TEST), clicks = psx_mod_read_word(M_TEST + 4);
            if (psx_mod_read_word(M_TEST + 8)) {   /* set last by the test */
                pointer((int)((at & 0xFFFF) * m_view_w / 1000), (int)((at >> 16) * m_view_h / 1000), (int)clicks != test_clicks);
                test_clicks = (int)clicks;
                psx_mod_write_word(M_TEST + 8, 0);
            }
        }
    } else if (was_active) {
        m_page = PAGE_MAIN; m_paused = 0;
        if (cursor_shown) { SDL_HideCursor(); cursor_shown = 0; }
    }
    /* On the own pages the game gets nothing from keyboard and pad. After the pause menu that
     * lasts until the keys are let go, or Buzz would jump or the pause open again. */
    static int letting_go;
    const int own = active && m_page != PAGE_TITLE;
    if ((own && (m_paused || m_page == PAGE_MAIN)) || d_open) letting_go = 1;
    else if (letting_go) letting_go = closing_held();
    psx_host_set_ui_capture(own || d_open || letting_go);
    m_active = active;
    was_active = active;

    const char* dump = getenv("TS2_MENU_BILD");   /* automated test: write the picture out */
    if (active && dump) {
        static int n;
        if (++n % 25 == 0) {
            int w, h; m_dirty = 1;
            const uint32_t* p = render(1920, 1080, &w, &h);
            SDL_Surface* s = p ? SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ARGB8888, (void*)p, w * 4) : NULL;
            if (s) { SDL_SaveBMP(s, dump); SDL_DestroySurface(s); }
        }
    }
    return active || d_open;   /* the mouse pointer is free while a panel is open */
}

PSX_MOD_CONSTRUCTOR(register_powerup)
{   /* the first word of our display routine at H_CAVE: once a picture, while the game draws */
    (void)psx_mod_register_instruction_plugin("toystory2.pc-controls", H_CAVE, 0x3C088001u, powerup_draw);
}
