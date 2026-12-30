/* Mouse and keyboard play for Toy Story 2 (SLES-02406): free mouse camera, laser along the
 * view, crosshair and key names on screen. The guest patches are the ones tested in the
 * launcher; this file applies them and feeds them the mouse. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <windows.h>
#include <SDL3/SDL.h>

#include "psx_cycles.h"
#include "cpu_state.h"
#include "mod_plugins.h"
#include "patches.h"
#include "menu.h"

#define CAM_MODE   0x800B25B0u
#define MODE_AIM    8
#define CAMERA     0x800BA430u
#define FIGURE     0x800B2570u
#define MAILBOX    0x80067BC0u   /* wanted yaw|pitch, taken over by the game */
#define FRAMES     0x8000C504u   /* counts while the follow camera runs */
#define SHOT       0x8000C508u
#define SHOT_ON    0x8000C50Cu
#define SPRINT_ON  0x8000C514u
#define SPRINT     0x8000CF00u   /* routine of the sprint hook */
#define SENSITIVITY 1.0   /* 4096 counts = one turn */
#define PITCH_RATIO 0.7   /* up and down slower than sideways, as in third person shooters */

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define TITLES     0x8000C500u   /* counts while the title menu is drawn */
#define TEXT_DATA  0x8000C800u   /* table and words of the on-screen key names */
#define LEVEL_HOOK 0x800DC444u   /* level title card: position of the line with the key name */

/* What the launcher chose; without it (game started by hand) the defaults apply. */
static struct {
    int mouse, invert, crosshair, skip_intro, smooth, sprint, level_shift, n_text, n_pokes;
    double sensitivity;
    SDL_Scancode sprint_key;
    uint32_t text[1024];
    struct { uint32_t at; uint16_t value; } pokes[256];
} cfg;

static int env_int(const char* name, int fallback)
{
    const char* v = getenv(name);
    return v && *v ? atoi(v) : fallback;
}

/* A shot sets this (see patches.h, routine at 8000C420). The laser flies to the crosshair
 * without touching Buzz; only when he stands still he turns towards it, smoothly. While he
 * runs he keeps running where the keys say. */
#define SHOT_FIRED 0x8000C518u
static void face_the_shot(int following)
{
    static int turning, wrote; static uint32_t last_x, last_z; static int still, frame;
    if (psx_mod_read_word(SHOT_FIRED)) { psx_mod_write_word(SHOT_FIRED, 0); turning = 30; wrote = -1; }
    const uint32_t x = psx_mod_read_word(FIGURE), z = psx_mod_read_word(FIGURE + 8);
    const int dx = (int32_t)(x - last_x), dz = (int32_t)(z - last_z);
    if ((int)psx_mod_read_word(FRAMES) != frame) {
        frame = (int)psx_mod_read_word(FRAMES);
        still = abs(dx) < 100 && abs(dz) < 100 ? still + 1 : 0;
        last_x = x; last_z = z;
    }
    if (!turning) return;
    --turning;
    if (!following || still < 3) return;
    const int want = psx_mod_read_half(CAMERA + 0x28) & 0xFFF;
    const int have = psx_mod_read_half(FIGURE + 0x0E) & 0xFFF;
    if (wrote >= 0 && have != wrote) { turning = 0; return; }   /* the game steers him again */
    int diff = ((want - have + 2048) & 0xFFF) - 2048;
    int step = diff / 4;
    if (!step) step = diff;
    psx_mod_write_half(FIGURE + 0x0E, (uint16_t)((have + step) & 0xFFF));
    psx_mod_write_half(FIGURE + 0x48, (uint16_t)((have + step) & 0xFFF));
    wrote = (have + step) & 0xFFF;
}

static void load_config(void)
{
    static int done;
    if (done) return;
    done = 1;
    cfg.mouse = env_int("TS2_MOUSE", 1);
    cfg.invert = env_int("TS2_INVERT", 0);
    cfg.crosshair = env_int("TS2_CROSSHAIR", 1);
    cfg.skip_intro = env_int("TS2_SKIP_INTRO", 1);
    cfg.smooth = env_int("TS2_SMOOTH", 1);
    cfg.sensitivity = SENSITIVITY * env_int("TS2_MOUSE_SPEED", 10) / 10.0;
    /* extra speed while sprinting, in 1/16384 */
    int percent = env_int("TS2_SPRINT_PERCENT", 35);
    cfg.sprint = (percent < 0 ? 0 : percent > 100 ? 100 : percent) * 16384 / 100;
    const char* key = getenv("TS2_SPRINT_KEY");
    cfg.sprint_key = key && *key ? SDL_GetScancodeFromName(key) : SDL_SCANCODE_LSHIFT;

    const char* path = getenv("TS2_PROMPTS");   /* int32 shift, then the words for TEXT_DATA */
    FILE* f = path ? fopen(path, "rb") : NULL;
    if (f) {
        int32_t shift;
        if (fread(&shift, 4, 1, f) == 1) {
            cfg.level_shift = shift;
            cfg.n_text = (int)fread(cfg.text, 4, COUNT(cfg.text), f);
        }
        fclose(f);
    }
    path = getenv("TS2_MODS");                  /* lines "address:value" (hex:decimal) */
    f = path ? fopen(path, "r") : NULL;
    if (f) {
        unsigned at; int value;
        while (cfg.n_pokes < (int)COUNT(cfg.pokes) && fscanf(f, " %x:%d", &at, &value) == 2)
            if (at >= 0x10000 && at < 0x1FFFFF) {
                cfg.pokes[cfg.n_pokes].at = 0x80000000u | at;
                cfg.pokes[cfg.n_pokes++].value = (uint16_t)value;
            }
        fclose(f);
    }
}

/* The launcher's loading picture goes away once the title menu is drawn. */
static void tell_launcher_ready(void)
{
    static HANDLE event; static uint32_t first; static int seen;
    if (seen) return;
    const uint32_t n = psx_mod_read_word(TITLES);
    if (!first) { first = n + 1; return; }
    if (n + 1 == first) return;
    if (!event) event = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"ToyStoryCore.TitleReady");
    if (event) SetEvent(event);
    seen = 1;
}

static void apply_patches(void)
{
    for (unsigned c = 0; c < COUNT(caves); ++c) {
        const uint32_t at = caves[c].at;
        const uint32_t* w = caves[c].w;
        unsigned n = caves[c].n;
        if (at == TEXT_DATA && cfg.n_text) { w = cfg.text; n = (unsigned)cfg.n_text; }
        unsigned same = 0;
        while (same < n && psx_mod_read_word(at + 4 * same) == w[same]) ++same;
        if (same == n) continue;
        for (unsigned i = same; i < n; ++i)
            psx_mod_write_code_word(at + 4 * i, w[i]);
    }
    /* Boot videos: the game goes straight to the title screen. */
    unsigned v;
    for (v = 0; v < COUNT(intro); ++v)
        if (psx_mod_read_word(intro[v].at) != intro[v].old) break;
    if (v == COUNT(intro) && cfg.skip_intro)
        for (v = 0; v < COUNT(intro); ++v)
            psx_mod_write_code_word(intro[v].at, intro[v].now);

    /* 50 pictures a second instead of 25: the main loop waits for one VBlank, not two.
     * The game logic works with elapsed time; [timing] guest_cycle_scale gives it the CPU time. */
    if (cfg.smooth && psx_mod_read_word(smooth.at) == smooth.old)
        psx_mod_write_code_word(smooth.at, smooth.now);
    /* Twice the CPU time of the console is too little in busy places (stairwell in Andy's
     * house): the picture fell back to 25 there. Four holds 50, but only while the follow camera
     * runs: during start-up the BIOS hangs with a black window at four. */
    if (cfg.smooth) {
        static uint32_t seen; static int level;
        const uint32_t frames = psx_mod_read_word(FRAMES);
        if (frames != seen && frames - seen < 4) level = 50;
        else if (level) --level;
        seen = frames;
        const uint32_t now = psx_guest_cycle_scale_config(), want = level ? 4u : 2u;
        if (now > 1u && now != want) psx_guest_cycle_scale_set(want);
    }

    /* Camera and laser: only once the whole original code is in memory. */
    unsigned i;
    for (i = 0; i < COUNT(jumps); ++i)
        if (psx_mod_read_word(jumps[i].at) != jumps[i].old) break;
    if (i == COUNT(jumps))
        for (i = COUNT(jumps); i-- > 0;)
            psx_mod_write_code_word(jumps[i].at, jumps[i].now);
    /* Text drawers; the menu ones are reloaded together with the menu. */
    for (unsigned h = 0; h < COUNT(hooks); ++h) {
        /* Is the expected routine there? Compared by checksum (FNV-1a) of its first four words. */
        uint32_t sum = 0x811C9DC5u;
        for (unsigned k = 0; k < 4; ++k) sum = (sum ^ psx_mod_read_word(hooks[h].at + 4 * k)) * 0x01000193u;
        if (sum != hooks[h].check) continue;
        uint32_t first = hooks[h].first;
        if (hooks[h].at == LEVEL_HOOK && cfg.n_text)
            first = 0x26100000u | (uint16_t)(-475 + cfg.level_shift);
        psx_mod_write_code_word(hooks[h].at + 4, hooks[h].second);
        psx_mod_write_code_word(hooks[h].at, first);
    }
}

/* Walking speed: the game asks 800497E4 how far the stick is pushed (16384 = fully) and
 * scales Buzz's top speed with it. While sprinting SPRINT_ON holds the extra share (in 1/16384);
 * the routine below adds it, and raises the hard limit (20(s1)) by the same. */
static const uint32_t sprint_code[] = {
    0x27BDFFE8, 0xAFBF0010,              /* addiu sp,-24; sw ra,16(sp)            */
    0x0C0125F9, 0x00000000,              /* jal 800497E4                          */
    0x3C088001, 0x8D09C514, 0x8FBF0010,  /* t1 = SPRINT_ON; lw ra                 */
    0x1120000B, 0x00490018, 0x00005012,  /* if (t1) t2 = v0 * t1                  */
    0x8E2B0014, 0x000A5383, 0x01690018,  /*         t3 = 20(s1); t2 >>= 14        */
    0x004A1021, 0x00005012, 0x00000000,  /*         v0 += t2; t2 = t3 * t1        */
    0x000A5383, 0x016A5821, 0xAE2B0014,  /*         20(s1) = t3 + (t2 >> 14)      */
    0x03E00008, 0x27BD0018,              /* jr ra                                 */
};

/* Widescreen: the game decides what to draw at all with tests made for a 4:3 picture, in
 * every level. Whatever they drop is missing at the left and right edge of a wider picture
 * (a flat grey area). These are changes to the level code, so they hold for every map. */
static void widen_world(void)
{
    /* The four object collectors skip what lies beside the view (|x| > depth + radius):
     * that branch is removed. The renderer still rejects each face that is off screen, and
     * the tests for behind the camera, too far, above and below stay. */
    static const uint32_t beside[] = {0x8001EF50u, 0x8001F15Cu, 0x800202F8u, 0x800203DCu, 0x80020674u};
    const char* aspect = getenv("TS2_ASPECT");
    unsigned w = 0, h = 0;
    if (!aspect || sscanf(aspect, "%u:%u", &w, &h) != 2 || w * 3 <= h * 4) return;
    const int margin = (int)(256.0 * (3.0 * w / (4.0 * h) - 1.0) + 0.5);   /* 16:9: 85 */

    for (unsigned i = 0; i < COUNT(beside); ++i)
        if ((psx_mod_read_word(beside[i]) >> 16) == 0x04A0u)               /* bltz a1 */
            psx_mod_write_code_word(beside[i], 0);

    /* Rooms seen through doors and windows: the walk starts from the screen rectangle
     * 0..512 and builds each room's side planes around it. Both get the wider picture. */
    const struct { uint32_t at, old, now; } view[] = {
        {0x80029CF0u, 0x00002821u, 0x24050000u | (uint16_t)(-margin)},        /* left edge   */
        {0x80029D08u, 0x24060200u, 0x24060000u | (uint16_t)(512 + margin)},   /* right edge  */
        {0x80029E9Cu, 0x2463FF00u, 0x24630000u | (uint16_t)(-256 - margin)},  /* left plane  */
        {0x80029EE8u, 0x2463FF00u, 0x24630000u | (uint16_t)(-256 + margin)},  /* right plane */
        /* moving things use a cone of their own: |x| - radius < depth * s6 / 16384 */
        {0x80044580u, 0x24164000u, 0x24160000u | (uint16_t)(16384 * (256 + margin) / 256)},
    };
    for (unsigned i = 0; i < COUNT(view); ++i)
        if (psx_mod_read_word(view[i].at) == view[i].old)
            psx_mod_write_code_word(view[i].at, view[i].now);
}

static void apply_extras(void)
{
    widen_world();
    /* No auto-aim: a shot goes where Buzz and the camera point, not at the nearest enemy.
     * The laser routine skips its target search (the same path as with no enemy around). */
    if (psx_mod_read_word(0x8007EB48u) == 0x110000B9u)
        psx_mod_write_code_word(0x8007EB48u, 0x0801FB8Cu);

    if (psx_mod_read_word(0x8004A49Cu) == 0x0C0125F9u) {
        for (unsigned i = 0; i < COUNT(sprint_code); ++i)
            psx_mod_write_code_word(SPRINT + 4 * i, sprint_code[i]);
        psx_mod_write_code_word(0x8004A49Cu, 0x0C000000u | ((SPRINT & 0x0FFFFFFFu) >> 2));
    }
}

/* The laser starts at Buzz's arm, the crosshair lies on the camera's view; both meet far ahead. */
static int aim_pitch(void)
{
    const double dx = (int32_t)psx_mod_read_word(FIGURE) - (double)(int32_t)psx_mod_read_word(CAMERA);
    const double dz = (int32_t)psx_mod_read_word(FIGURE + 8) - (double)(int32_t)psx_mod_read_word(CAMERA + 8);
    const double behind = sqrt(dx * dx + dz * dz);
    int tilt = psx_mod_read_half(CAMERA + 0x20) & 0xFFF;
    if (tilt > 2048) tilt -= 4096;
    const double pi = 3.14159265358979323846;
    const double view = tilt * pi / 2048;
    const double far_ = behind + 60000 + (tilt < 0 ? -tilt : 0) * 300;
    const double down = (int32_t)psx_mod_read_word(CAMERA + 4) + far_ * tan(view)
                      - ((int32_t)psx_mod_read_word(FIGURE + 4) - 10074.0);
    return (int)lround(-atan2(down, far_ - behind - 6113) * 2048 / pi);
}

/* A small click-through window in the middle of the game window. */
static void crosshair(SDL_Window* game, int show)
{
    static HWND mark;
    if (!mark) {
        if (!show) return;
        mark = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW |
                               WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP,
                               0, 0, 20, 20, NULL, NULL, GetModuleHandleW(NULL), NULL);
        if (!mark) return;
        /* ring + dot: the window region is the shape */
        HRGN ring = CreateEllipticRgn(0, 0, 21, 21), hole = CreateEllipticRgn(3, 3, 18, 18);
        HRGN dot = CreateEllipticRgn(8, 8, 13, 13);
        CombineRgn(ring, ring, hole, RGN_DIFF);
        CombineRgn(ring, ring, dot, RGN_OR);
        SetWindowRgn(mark, ring, FALSE);
        DeleteObject(hole); DeleteObject(dot);
        SetClassLongPtrW(mark, GCLP_HBRBACKGROUND, (LONG_PTR)GetStockObject(WHITE_BRUSH));
        SetLayeredWindowAttributes(mark, 0, 210, LWA_ALPHA);
    }
    if (!show) { if (IsWindowVisible(mark)) ShowWindow(mark, SW_HIDE); return; }
    HWND h = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(game),
                                          SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    RECT r; POINT p;
    if (!h || !GetClientRect(h, &r)) return;
    p.x = r.right / 2 - 10; p.y = r.bottom / 2 - 10;
    ClientToScreen(h, &p);
    SetWindowPos(mark, HWND_TOPMOST, p.x, p.y, 20, 20, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    HDC dc = GetDC(mark); RECT all = {0, 0, 20, 20};
    FillRect(dc, &all, (HBRUSH)GetStockObject(WHITE_BRUSH));
    ReleaseDC(mark, dc);
}

static void pc_vblank(void)
{
    static uint32_t frames; static int since_frame = 1000, since_taken; static uint32_t taken;
    static double yaw, pitch;

    load_config();
    tell_launcher_ready();
    apply_patches();
    apply_extras();
    const int in_menu = menu_vblank();
    /* Mods: values written while a level runs. */
    if (since_frame < 10)
        for (int i = 0; i < cfg.n_pokes; ++i)
            psx_mod_write_half(cfg.pokes[i].at, cfg.pokes[i].value);

    const uint32_t now = psx_mod_read_word(FRAMES);
    if (now != frames) { frames = now; since_frame = 0; } else if (since_frame < 1000) ++since_frame;
    const int mode = (int16_t)psx_mod_read_half(CAM_MODE);
    SDL_Window* window = SDL_GetKeyboardFocus();
    const int following = since_frame < 10 && mode != MODE_AIM;   /* jumps included */

    if (following) {
        const uint32_t cam_yaw = psx_mod_read_half(CAMERA + 0x28) & 0xFFF;
        psx_mod_write_word(SHOT, cam_yaw | ((uint32_t)(aim_pitch() & 0xFFFF) << 16));
    }
    psx_mod_write_word(SHOT_ON, following && (window != NULL || env_int("TS2_TEST_SHOT", 0)));
    face_the_shot(following);

    /* The mouse stays in the game window the whole time the game is in front, in menus and
     * the aim view too. Alt+Tab or the Windows key leave as usual; F1 (developer panel) frees it. */
    static SDL_Window* grabbed;
    const bool* keys = SDL_GetKeyboardState(NULL);
    SDL_Window* target = !cfg.mouse || in_menu ? NULL : window;   /* the menu has its pointer */
    if (target != grabbed) {
        if (grabbed) SDL_SetWindowRelativeMouseMode(grabbed, false);
        SDL_GetRelativeMouseState(NULL, NULL);
        ClipCursor(NULL);
        grabbed = target;
        yaw = pitch = 0;
    }
    if (grabbed) {
        if (!SDL_GetWindowRelativeMouseMode(grabbed))
            SDL_SetWindowRelativeMouseMode(grabbed, true);
        /* Windows forgets the confinement now and then (full screen change, overlays). */
        HWND h = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(grabbed),
                                              SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
        RECT r;
        if (h && GetClientRect(h, &r) && r.right > 0) {
            MapWindowPoints(h, NULL, (POINT*)&r, 2);
            ClipCursor(&r);
        }
    }
    static int sprinting;
    int held = window != NULL && keys[cfg.sprint_key];
    if (window && cfg.sprint_key == SDL_SCANCODE_LSHIFT) held |= keys[SDL_SCANCODE_RSHIFT];
    if (window && cfg.sprint_key == SDL_SCANCODE_UNKNOWN) held = 0;
    if (env_int("TS2_TEST_SPRINT", 0)) held = 1;
    /* Turbo shoes from level 10: the sprint gets another 55 % on top. */
    const int extra = cfg.sprint + (menu_level() >= 10 ? 55 * 16384 / 100 : 0);
    if (window || held != sprinting || env_int("TS2_TEST_SPRINT", 0)) psx_mod_write_word(SPRINT_ON, held ? extra : 0);
    sprinting = held;

    if (window) crosshair(window, following && cfg.crosshair && !in_menu);
    else crosshair(NULL, 0);

    float mx = 0, my = 0;
    SDL_PumpEvents();   /* take the movement of this very moment, not of the last frame */
    SDL_GetRelativeMouseState(&mx, &my);
    /* Not tied to the camera mode: jumping is mode 1 and the camera still takes the mouse.
     * Where nothing collects it, the check below drops it. */
    if (!grabbed) return;

    const uint32_t want = psx_mod_read_word(MAILBOX), done = psx_mod_read_word(MAILBOX + 4);
    if (want == done || done != taken) since_taken = 0; else ++since_taken;
    taken = done;
    /* Nothing collects it (pause, film): drop the movement instead of jumping later. */
    if (since_taken > 8) { psx_mod_write_word(MAILBOX, done); since_taken = 0; return; }
    yaw += mx * cfg.sensitivity; pitch += (cfg.invert ? -my : my) * cfg.sensitivity * PITCH_RATIO;
    const int sy = (int)yaw, sp = (int)pitch;
    if (!sy && !sp) return;
    yaw -= sy; pitch -= sp;
    psx_mod_write_word(MAILBOX, ((want + sy) & 0xFFFFu) | ((uint32_t)(((int32_t)want >> 16) + sp) << 16));
}

/* Widescreen: the framework only allows it when a mod asks for it, before the window opens. */
static void pc_activate(void)
{
    const char* aspect = getenv("TS2_ASPECT");
    unsigned w = 0, h = 0;
    if (aspect && sscanf(aspect, "%u:%u", &w, &h) == 2 && w * 3 > h * 4)
        (void)psx_mod_set_fixed_display_aspect(w, h);
}

PSX_MOD_CONSTRUCTOR(register_pc_controls)
{
    (void)psx_mod_register_activation_plugin("toystory2.pc-controls", pc_activate);
    (void)psx_mod_register_vblank_plugin("toystory2.pc-controls", pc_vblank);
}
