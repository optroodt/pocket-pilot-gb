/*
 * POCKET PILOT - a tiny, forgiving 2D flight game for the original Game Boy.
 * Build with GBDK-2020 (see Makefile).
 *
 * Controls (in flight)
 *   UP / DOWN    pitch nose up / down   (can be inverted in the route menu)
 *   A (hold)     throttle up
 *   B (hold)     throttle down, brakes when on the ground at idle
 *   SELECT       landing gear up / down
 *   LEFT/RIGHT   away from your heading: bank and turn around
 *                toward your heading:   aileron roll
 *   START        pause (SELECT while paused returns to the menu)
 */
#include <gb/gb.h>
#include <gbdk/platform.h>
#include <stdint.h>
#include <string.h>
#include "gfx.h"

/* ------------------------------------------------------------------------ */
/* world constants                                                          */
/* ------------------------------------------------------------------------ */
#define FPS          12             /* fixed point shift for positions/speed */
#define GROUND_ROW   256            /* tile row of the ground surface         */
#define GROUND_Y     2048           /* = GROUND_ROW*8, world y of ground line */
#define GSY_LOW      104            /* screen y of ground when camera lowest  */
#define CAM_Y_MAX    (GROUND_Y - GSY_LOW)
#define PLANE_CY_MIN 60             /* camera keeps plane centre at least here */
#define WORLD_TILES  7900u
#define WORLD_PX     (WORLD_TILES * 8u)
#define EDGE_PX      1600u

#define SINK       3277   /* 0.80 px/frame : max sink when very slow   */
#define ALT_MAX    1200   /* pixels (= 30000 ft)                       */
#define CRASH_VY   (-5734) /* 1.4 px/frame descent = hard crash        */

#define ABS8(v) ((v) < 0 ? -(v) : (v))

/* ------------------------------------------------------------------------ */
/* airports                                                                 */
/* ------------------------------------------------------------------------ */
typedef struct {
    uint16_t rwy;          /* first runway tile column (runway is 64 tiles) */
    const char *name;
    const char *code;
    uint8_t map;           /* column on the route map */
} airport_t;

#define NUM_AP 8
static const airport_t airports[NUM_AP] = {
    {  328u, "LISBON",    "LIS",  1 },
    { 1847u, "MADRID",    "MAD",  5 },
    { 2859u, "LONDON",    "LON",  7 },
    { 3548u, "PARIS",     "PAR",  9 },
    { 4265u, "AMSTERDAM", "AMS", 11 },
    { 5334u, "FRANKFURT", "FRA", 13 },
    { 6656u, "BERLIN",    "BER", 16 },
    { 7481u, "VIENNA",    "VIE", 18 },
};
#define RWY_LEN 64

/* ------------------------------------------------------------------------ */
/* aircraft types                                                           */
/* speeds are px/frame with a 12 bit fraction (4096 = 1 px/frame = 100 kt)  */
/* ------------------------------------------------------------------------ */
typedef struct {
    const char *name;
    const char *tag;
    uint8_t thrust;      /* target speed per % throttle                      */
    uint8_t acc_air;     /* speed response (shift) in the air: higher = heavier */
    uint8_t acc_gnd;     /* ... on the ground (take-off run)                  */
    uint8_t lift_k;      /* 65280 / v_fly : lift fraction below lift-off speed */
    int16_t v_fly;       /* lift-off speed                                    */
    int16_t v_rot;       /* nose can rotate up                                */
    int16_t v_stall;     /* stall warning                                     */
    int16_t v_max;       /* top speed                                         */
    uint8_t pitch_rate;  /* frames per pitch step while holding up/down       */
    uint8_t alt_bonus;   /* extra speed per px of altitude (shift)            */
} plane_t;

#define NUM_PLANES PLANE_TYPES
static const plane_t planes[NUM_PLANES] = {
    { "BOEING 737",  "EASY ALL-ROUNDER",     106, 7, 6, 14, 4505, 3686, 3480, 14336,  9, 1 },
    { "BOEING 747",  "QUEEN OF THE SKIES",   104, 8, 7, 13, 4915, 4096, 3800, 14848, 12, 1 },
    { "AIRBUS A380", "DOUBLE-DECK GIANT",    100, 8, 7, 13, 4915, 4096, 3800, 14336, 13, 1 },
    { "CONCORDE",    "SUPERSONIC! (FAST)",   150, 7, 6, 11, 5734, 4710, 4300, 20480,  8, 2 },
};
static const uint8_t plane_low_up[NUM_PLANES] = PLANE_LOWS_GEARUP;
static const uint8_t plane_low_dn[NUM_PLANES] = PLANE_LOWS_GEARDN;
uint8_t ptype;
plane_t P;                     /* parameters of the selected plane, copied to RAM for speed */

#define V_FLY     (P.v_fly)
#define V_ROT     (P.v_rot)
#define V_STALL   (P.v_stall)
#define SPEED_MAX (P.v_max)

/* ------------------------------------------------------------------------ */
/* tables                                                                   */
/* ------------------------------------------------------------------------ */
/* sin/cos of 0,5,..,25 degrees * 256 */
static const uint8_t sin_tab[6] = { 0, 22, 44, 66, 88, 108 };
static const uint8_t cos_tab[6] = { 255, 255, 252, 247, 241, 232 };
/* horizontal speed factor (x127) during the 48-frame bank turn */
static const int8_t turn_vx[48] = {
    127,127,127,127,127,127,126,125,124,123,120,117,114,109,104,97,90,81,72,61,50,38,26,13,
    0,-13,-26,-38,-50,-61,-72,-81,-90,-97,-104,-109,-114,-117,-120,-123,-124,-125,-126,-127,-127,-127,-127,-127 };
static const uint8_t city_h[8] = { 2, 3, 4, 5, 6, 3, 4, 2 };
static const uint8_t eng_nr43[8] = { 0x77, 0x76, 0x75, 0x74, 0x67, 0x66, 0x65, 0x64 };

static uint8_t rnd_tab[256];

/* ------------------------------------------------------------------------ */
/* game state                                                               */
/* ------------------------------------------------------------------------ */
enum { ST_TITLE, ST_MENU, ST_FLIGHT, ST_RESULT };
enum { ANIM_NONE, ANIM_TURN, ANIM_ROLL };
enum { END_ARRIVED, END_BELLY, END_HARD, END_DIVE };

uint8_t state;
uint8_t origin = 4, dest = 3;     /* Amsterdam -> Paris */
uint8_t invert_pitch;

uint8_t keys, prev_keys, pressed;
uint8_t frame;

/* plane */
int32_t px;          /* world x (FPS fixed point)     */
int32_t palt;        /* altitude above ground (FPS)  */
int16_t speed;       /* px/frame (FPS)               */
int8_t  pitch;       /* -5..5, 5 degrees per step     */
int8_t  dir;         /* +1 = flying right, -1 = left  */
uint8_t throttle;    /* 0..100                        */
uint8_t gear;        /* 1 = down                      */
uint8_t on_ground;
uint8_t anim, anim_t;
int8_t  anim_dir;
uint8_t pitch_rep, thr_rep;
uint8_t stall, stall_t;
uint8_t landing_q;   /* 0 butter, 1 smooth, 2 firm */
uint8_t end_reason;
uint16_t flight_frames;
uint8_t flight_secs_frac;
uint16_t flight_secs;
uint8_t tut_step;
uint8_t near_msg_done;
uint8_t crash_t;
uint8_t arrive_t;
uint8_t paused;
uint8_t gear_lock;
uint8_t engine_on;
uint8_t warn;        /* 0 none, 1 gear, 2 stall, 3 pull up */
int8_t  nose_t;

/* derived each frame */
uint16_t plane_wx;   /* world x in pixels      */
int16_t  alt_px;     /* altitude in pixels     */
int16_t  plane_sx = 56;   /* plane centre on screen */
int16_t  plane_sy;
uint16_t cam_x;
int16_t  cam_y;

/* background streaming */
uint16_t cam_tx;
int16_t  cam_ty;
uint8_t  colbuf[20];
uint8_t  rowbuf[24];
uint8_t  ap_bucket[32];     /* airport index per 256-tile bucket, 0xFF = none */

/* plane sprite frame */
uint8_t cur_frame = 0xFF;
uint8_t buf_sel;

/* window / hud */
uint8_t hud_row;     /* window row where the HUD starts (0 or 1) */
uint8_t msg_t;       /* frames left for the message line          */
uint8_t tbuf[24];
char    sbuf[24];

/* effects */
uint8_t puff_t;
int16_t puff_x;
uint8_t shake;

/* sound */
uint8_t eng_level = 0xFF;
uint8_t eng_hold;
uint8_t chime_i, chime_t;
static const uint16_t chime_notes[5] = { 1797, 1849, 1881, 1923, 0 };

/* ------------------------------------------------------------------------ */
/* input: sampled in the vblank interrupt so no press is ever missed, even  */
/* when a game frame runs long                                              */
/* ------------------------------------------------------------------------ */
volatile uint8_t isr_keys, isr_pressed;

static void joy_isr(void) {
    uint8_t k = joypad();
    isr_pressed |= k & (uint8_t)~isr_keys;
    isr_keys = k;
}

static void read_input(void) {
    CRITICAL {
        prev_keys = keys;
        keys = isr_keys;
        pressed = isr_pressed;
        isr_pressed = 0;
    }
}

/* ------------------------------------------------------------------------ */
/* helpers                                                                  */
/* ------------------------------------------------------------------------ */
static void init_rnd(void) {
    uint16_t s = 0xACE1u;
    uint16_t i;
    for (i = 0; i < 256; i++) {
        s ^= s << 7;
        s ^= s >> 9;
        s ^= s << 8;
        rnd_tab[i] = (uint8_t)(s ^ (s >> 8));
    }
}

static uint8_t hash16(uint16_t a) {
    return rnd_tab[(uint8_t)a ^ rnd_tab[(uint8_t)(a >> 8)]];
}

static uint8_t hash2(uint16_t a, uint8_t b) {
    return rnd_tab[b ^ hash16(a)];
}

/* number -> sbuf, right aligned, width w, zero padded or space padded */
static char *num(uint16_t v, uint8_t w, uint8_t zero) {
    uint8_t i = w;
    sbuf[w] = 0;
    while (i) {
        i--;
        sbuf[i] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    if (!zero) {
        for (i = 0; i + 1 < w && sbuf[i] == '0'; i++) sbuf[i] = ' ';
    }
    return sbuf;
}

static void put_text(uint8_t x, uint8_t y, const char *s, uint8_t win) {
    uint8_t n = 0;
    while (s[n]) {
        tbuf[n] = (uint8_t)((uint8_t)s[n] - 32u + 128u);
        n++;
    }
    if (!n) return;
    if (win) set_win_tiles(x, y, n, 1, tbuf);
    else set_bkg_tiles(x, y, n, 1, tbuf);
}

static void put_center(uint8_t y, const char *s, uint8_t win) {
    put_text((uint8_t)((20u - strlen(s)) >> 1), y, s, win);
}

/* ------------------------------------------------------------------------ */
/* fast VRAM writers (safe while the LCD is on: one STAT check per byte)    */
/* ------------------------------------------------------------------------ */
uint16_t vr_dst;
const uint8_t *vr_src;
uint8_t vr_n;

/* copy vr_n (1..255) bytes from vr_src to VRAM at vr_dst */
static void vram_write(void) __naked {
__asm
    ld  hl, #_vr_dst
    ld  a, (hl+)
    ld  e, a
    ld  d, (hl)
    ld  hl, #_vr_n
    ld  c, (hl)
    ld  hl, #_vr_src
    ld  a, (hl+)
    ld  h, (hl)
    ld  l, a
1$:
    ldh a, (_STAT_REG)
    and a, #0x02
    jr  nz, 1$
    ld  a, (hl+)
    ld  (de), a
    inc de
    dec c
    jr  nz, 1$
    ret
__endasm;
}

/* write colbuf[0..16] down one column of the BG map starting at vr_dst,
   wrapping from the bottom of the 32x32 map back to the top */
static void vram_col17(void) __naked {
__asm
    ld  hl, #_vr_dst
    ld  a, (hl+)
    ld  e, a
    ld  d, (hl)
    ld  hl, #_colbuf
    ld  c, #17
1$:
    ldh a, (_STAT_REG)
    and a, #0x02
    jr  nz, 1$
    ld  a, (hl+)
    ld  (de), a
    ld  a, e
    add a, #0x20
    ld  e, a
    jr  nc, 2$
    inc d
    ld  a, d
    cp  a, #0x9C
    jr  nz, 2$
    ld  d, #0x98
2$:
    dec c
    jr  nz, 1$
    ret
__endasm;
}

static void vwrite(uint16_t dst, const uint8_t *src, uint8_t n) {
    vr_dst = dst; vr_src = src; vr_n = n;
    vram_write();
}

/* (v * c) >> 8 for 0 <= v < 32768, using two 8x8 multiplies */
static int16_t mul8(int16_t v, uint8_t c) {
    uint16_t u = (uint16_t)v;
    return (int16_t)((uint16_t)((uint8_t)(u >> 8)) * c + (((uint16_t)((uint8_t)u) * c) >> 8));
}

/* fixed point (12 bit fraction) -> integer pixels, via byte access */
static uint16_t fp_px(const int32_t *v) {
    const uint8_t *b = (const uint8_t *)v;
    if (b[3] & 0x80u) return 0;
    return ((uint16_t)b[3] << 12) | ((uint16_t)b[2] << 4) | (b[1] >> 4);
}

/* ------------------------------------------------------------------------ */
/* sound                                                                    */
/* ------------------------------------------------------------------------ */
static void snd_init(void) {
    NR52_REG = 0x80;
    NR50_REG = 0x77;
    NR51_REG = 0xFF;
}

static void snd_blip(uint16_t f, uint8_t env) {
    NR10_REG = 0x00;
    NR11_REG = 0x80;
    NR12_REG = env;
    NR13_REG = (uint8_t)f;
    NR14_REG = (uint8_t)(0x80u | (f >> 8));
}

static void snd_beep(uint16_t f) {
    NR21_REG = 0x80;
    NR22_REG = 0x71;
    NR23_REG = (uint8_t)f;
    NR24_REG = (uint8_t)(0x80u | (f >> 8));
}

static void snd_noise(uint8_t env, uint8_t poly, uint8_t hold) {
    NR41_REG = 0x00;
    NR42_REG = env;
    NR43_REG = poly;
    NR44_REG = 0x80;
    eng_hold = hold;
    eng_level = 0xFF;
}

static void snd_chime(void) { chime_i = 0; chime_t = 1; }

static void snd_update(void) {
    uint8_t lv;
    /* chime sequencer on channel 2 */
    if (chime_t) {
        if (--chime_t == 0) {
            if (chime_notes[chime_i]) {
                NR21_REG = 0x80;
                NR22_REG = 0xA3;
                NR23_REG = (uint8_t)chime_notes[chime_i];
                NR24_REG = (uint8_t)(0x80u | (chime_notes[chime_i] >> 8));
                chime_i++;
                chime_t = 9;
            }
        }
    }
    /* engine rumble on the noise channel */
    if (eng_hold) { eng_hold--; return; }
    lv = engine_on ? (uint8_t)((throttle >> 4) + (throttle >> 6)) : 0xFEu;
    if (lv > 7 && lv != 0xFE) lv = 7;
    if (lv == eng_level) return;
    eng_level = lv;
    if (lv == 0xFE) {
        NR42_REG = 0x00;
        NR44_REG = 0x80;
        return;
    }
    NR41_REG = 0x00;
    NR42_REG = (uint8_t)((2u + (lv >> 1)) << 4);
    NR43_REG = eng_nr43[lv];
    NR44_REG = 0x80;
}

/* ------------------------------------------------------------------------ */
/* world generation: which tile is at (tile column tx, height h)            */
/* h = 0 is the ground surface row, h > 0 above it, h < 0 below.             */
/* ------------------------------------------------------------------------ */
#define NO_AP 0x7FFF

static uint8_t near_ap;

static void init_buckets(void) {
    uint8_t b, i;
    for (b = 0; b < 32; b++) {
        ap_bucket[b] = 0xFF;
        for (i = 0; i < NUM_AP; i++) {
            uint16_t lo = airports[i].rwy - 128u, hi = airports[i].rwy + 191u;
            if ((lo >> 8) <= b && (hi >> 8) >= b) ap_bucket[b] = i;
        }
    }
}

static int16_t ap_offset(uint16_t tx) {
    uint8_t i = ap_bucket[(uint8_t)(tx >> 8) & 31u];
    int16_t d;
    if (i == 0xFF) return NO_AP;
    d = (int16_t)(tx - airports[i].rwy);
    if (d < -128 || d >= 192) return NO_AP;
    near_ap = i;
    return d;
}

static uint8_t sky_tile(uint8_t cxh, uint8_t tx, uint8_t h) {
    uint8_t r, w, o, ly;
    int8_t lx;
    if (h < 14) return T_SKY;
    r = rnd_tab[(h >> 2) ^ cxh];
    if (r & 3) return T_SKY;
    ly = h & 3u;
    if (ly == 0 || ly == 3) return T_SKY;
    w = (uint8_t)(3u + ((r >> 2) & 3u));
    o = (r >> 4) & 3u;
    if (o + w > 8) o = (uint8_t)(8u - w);
    lx = (int8_t)((tx & 7u) - o);
    if (lx < 0 || lx >= (int8_t)w) return T_SKY;
    if (ly == 2) return lx == 0 ? T_CLOUD_TL : (lx == (int8_t)(w - 1) ? T_CLOUD_TR : T_CLOUD_TM);
    return lx == 0 ? T_CLOUD_BL : (lx == (int8_t)(w - 1) ? T_CLOUD_BR : T_CLOUD_BM);
}

static uint8_t city_tile(uint16_t tx, int16_t h) {
    uint8_t r = hash16((tx >> 1) ^ 0x5A5Au);
    uint8_t hb, left;
    if ((r & 7u) == 0) return h == 1 ? T_BUSH : T_SKY;
    hb = city_h[(r >> 3) & 7u];
    if (h > hb) return T_SKY;
    left = !(tx & 1u);
    if (r & 0x80u) {
        if (h == hb) return left ? T_BLD_B_TL : T_BLD_B_TR;
        return left ? T_BLD_B_L : T_BLD_B_R;
    }
    if (h == hb) return left ? T_BLD_A_TL : T_BLD_A_TR;
    return left ? T_BLD_A_L : T_BLD_A_R;
}

static uint8_t country_tile(uint16_t tx, int16_t h) {
    uint8_t r = hash16(tx >> 2);
    uint8_t off = (r >> 3) & 3u;
    uint8_t lx = (uint8_t)(tx & 3u);
    uint8_t o;
    if (h > 2) return T_SKY;
    switch (r & 7u) {
    case 2:
        if (lx == off) return h == 1 ? T_TREE_B : T_TREE_T;
        break;
    case 3:
        if (lx == off) return h == 1 ? T_PINE_B : T_PINE_T;
        break;
    case 4:
        if (lx == 0) return h == 1 ? T_TREE_B : T_TREE_T;
        if (lx == 2) return h == 1 ? T_PINE_B : T_PINE_T;
        break;
    case 5:
        o = off > 2 ? 2 : off;
        if (lx == o) return h == 1 ? T_HOUSE_BL : T_HOUSE_TL;
        if (lx == o + 1u) return h == 1 ? T_HOUSE_BR : T_HOUSE_TR;
        break;
    case 6:
        if (lx == off && h == 1) return T_BUSH;
        break;
    case 7:
        if (lx == off) {
            if (r & 0x40u) return h == 1 ? T_MILL_B : T_MILL_T;
            return h == 1 ? T_TREE_B : T_TREE_T;
        }
        break;
    }
    return h == 1 ? T_GRASS_TIPS : T_SKY;
}

static uint8_t airport_tile(int16_t d, int16_t h) {
    /* terminal with the city name above it */
    if (d >= -32 && d <= -17) {
        if (h == 1) return d == -32 ? T_TERM_WALL_L : (d == -17 ? T_TERM_WALL_R : T_TERM_WALL);
        if (h == 2) return d == -32 ? T_TERM_ROOF_L : (d == -17 ? T_TERM_ROOF_R : T_TERM_ROOF);
        if (h == 3) {
            const char *nm = airports[near_ap].name;
            uint8_t len = (uint8_t)strlen(nm);
            int16_t st = -32 + ((16 - (int16_t)len) >> 1);
            if (d >= st - 1 && d <= st + (int16_t)len) {
                if (d == st - 1 || d == st + (int16_t)len) return 128u; /* sign border */
                return (uint8_t)((uint8_t)nm[d - st] - 32u + 128u);
            }
        }
        return T_SKY;
    }
    /* control tower */
    if (d == -13) {
        if (h <= 3) return T_TOWER_SHAFT;
        if (h == 4) return T_TOWER_CAB;
        if (h == 5) return T_TOWER_ANT;
        return T_SKY;
    }
    /* hangar */
    if (d >= 76 && d <= 78) {
        if (h == 1) return d == 76 ? T_HANGAR_BL : (d == 77 ? T_HANGAR_BM : T_HANGAR_BR);
        if (h == 2) return d == 76 ? T_HANGAR_TL : (d == 77 ? T_HANGAR_TM : T_HANGAR_TR);
        return T_SKY;
    }
    if (h == 1) {
        if (d >= -10 && d <= -2 && !(d & 1)) return T_RWY_LIGHT;
        if (d >= 0 && d < RWY_LEN && (d & 7) == 4) return T_RWY_LIGHT;
        if (d >= 65 && d <= 73 && (d & 1)) return T_RWY_LIGHT;
        if (d == 81) return T_WINDSOCK;
    }
    return T_SKY;
}

static uint8_t ground_tile(uint16_t tx, int16_t h, int16_t d) {
    if (h < 0) return T_DIRT;
    if (h == 0) {
        if (d != NO_AP) {
            if (d >= 0 && d < RWY_LEN) {
                if (d < 2 || d >= RWY_LEN - 2) return T_RWY_THR;
                return (d & 2) ? T_RWY_DASH : T_RWY;
            }
            if (d >= -34 && d < 84) return T_GRASS_FLAT;
        }
        return T_GRASS;
    }
    if (d != NO_AP) {
        if (d >= -34 && d < 84) return airport_tile(d, h);
        if (d < -36 || d >= 86) return city_tile(tx, h);
        return h == 1 ? T_GRASS_TIPS : T_SKY;
    }
    return country_tile(tx, h);
}

static uint8_t tile_at(uint16_t tx, int16_t ty) {
    int16_t h = GROUND_ROW - ty;
    if (h > 6) return sky_tile(hash16(tx >> 3), (uint8_t)tx, (uint8_t)h);
    return ground_tile(tx, h, ap_offset(tx));
}

/* ------------------------------------------------------------------------ */
/* background streaming                                                     */
/* ------------------------------------------------------------------------ */
static void draw_column(uint16_t tx) {
    uint8_t i, cxh = hash16(tx >> 3), lo = (uint8_t)tx;
    int16_t h = GROUND_ROW - cam_ty;
    int16_t d = NO_AP;
    if (h <= 22) d = ap_offset(tx);
    for (i = 0; i < 17; i++, h--) {
        if (h >= 14) {
            /* sky: one hash per 4-row cloud cell; cells without a cloud are skipped fast */
            uint8_t hh = (uint8_t)h;
            if (rnd_tab[(hh >> 2) ^ cxh] & 3u) { colbuf[i] = T_SKY; continue; }
            colbuf[i] = sky_tile(cxh, lo, hh);
        } else {
            colbuf[i] = h > 6 ? T_SKY : ground_tile(tx, h, d);
        }
    }
    vr_dst = 0x9800u + ((uint16_t)((uint8_t)cam_ty & 31u) << 5) + ((uint8_t)tx & 31u);
    vram_col17();
}

static void draw_row(int16_t ty) {
    uint8_t i, x0, n1;
    uint16_t base;
    for (i = 0; i < 21; i++) rowbuf[i] = tile_at(cam_tx + i, ty);
    x0 = (uint8_t)cam_tx & 31u;
    n1 = (uint8_t)(32u - x0);
    base = 0x9800u + ((uint16_t)((uint8_t)ty & 31u) << 5);
    if (n1 >= 21) {
        vwrite(base + x0, rowbuf, 21);
    } else {
        vwrite(base + x0, rowbuf, n1);
        vwrite(base, rowbuf + n1, (uint8_t)(21u - n1));
    }
}

static void bg_full_redraw(void) {
    uint8_t i;
    cam_tx = cam_x >> 3;
    cam_ty = cam_y >> 3;
    for (i = 0; i < 21; i++) draw_column(cam_tx + i);
}

static void bg_scroll(void) {
    uint16_t ntx = cam_x >> 3;
    int16_t nty = cam_y >> 3;
    int16_t dx = (int16_t)(ntx - cam_tx);
    int16_t dy = nty - cam_ty;
    if (dx > 3 || dx < -3 || dy > 3 || dy < -3) {
        bg_full_redraw();
        return;
    }
    while (cam_tx < ntx) { cam_tx++; draw_column(cam_tx + 20u); }
    while (cam_tx > ntx) { cam_tx--; draw_column(cam_tx); }
    while (cam_ty < nty) { cam_ty++; draw_row(cam_ty + 16); }
    while (cam_ty > nty) { cam_ty--; draw_row(cam_ty); }
}

/* ------------------------------------------------------------------------ */
/* sprites                                                                  */
/* ------------------------------------------------------------------------ */
#define OAM_PLANE  0
#define OAM_SHADOW 10
#define OAM_PUFF   12
#define OAM_EXPL   14

static void hide_sprites(uint8_t from, uint8_t to) {
    for (; from < to; from++) move_sprite(from, 0, 0);
}

/* frame id: group*32 + index ; group 0 = pitch, 1 = turn, 2 = roll.
   The new frame is uploaded into the hidden one of two VRAM buffers in two
   halves (one per game frame, done during vblank), then the sprites are
   switched over to it, so frame changes never tear and never cost a frame. */
uint8_t up_id = 0xFF, up_half;

static void plane_upload_part(uint8_t id, uint8_t part) {
    const uint8_t *src;
    uint8_t bank, base, save, grp = (id & 0x7Fu) >> 5;
#define FRAMESRC(k) \
        if (grp == 0) { src = k##_pitch_tiles; bank = BANK(k##_pitch_tiles); } \
        else if (grp == 1) { src = k##_turn_tiles; bank = BANK(k##_turn_tiles); } \
        else { src = k##_roll_tiles; bank = BANK(k##_roll_tiles); }
    switch (ptype) {
    case 1:  FRAMESRC(b747) break;
    case 2:  FRAMESRC(a380) break;
    case 3:  FRAMESRC(concorde) break;
    default: FRAMESRC(b737) break;
    }
    src += (uint16_t)(id & 31u) * PLANE_FRAME_BYTES + (uint16_t)part * 80u;
    base = buf_sel ? SPT_PLANE_A : SPT_PLANE_B;          /* the hidden buffer */
    save = CURRENT_BANK;
    SWITCH_ROM(bank);
    vwrite(0x8000u + ((uint16_t)base << 4) + (uint16_t)part * 80u, src, 80);
    SWITCH_ROM(save);
}

static void plane_show_hidden(uint8_t id) {
    uint8_t i, base;
    buf_sel ^= 1u;
    base = buf_sel ? SPT_PLANE_B : SPT_PLANE_A;
    for (i = 0; i < 10; i++) set_sprite_tile(OAM_PLANE + i, (uint8_t)(base + (i << 1)));
    cur_frame = id;
}

/* immediate version (menus, start of flight) */
static void plane_set_frame(uint8_t id) {
    if (id == cur_frame) return;
    if ((id & 0x7Fu) == (cur_frame & 0x7Fu)) { cur_frame = id; return; }
    plane_upload_part(id, 0);
    plane_upload_part(id, 1);
    plane_upload_part(id, 2);
    plane_upload_part(id, 3);
    plane_show_hidden(id);
    up_id = 0xFF;
}

/* incremental version used every frame in flight */
static void plane_frame_step(uint8_t id) {
    if (id == cur_frame) { up_id = 0xFF; return; }
    if ((id & 0x7Fu) == (cur_frame & 0x7Fu)) { cur_frame = id; up_id = 0xFF; return; }
    if (id != up_id) { up_id = id; up_half = 0; }
    plane_upload_part(id, up_half);
    if (++up_half == 4) { plane_show_hidden(id); up_id = 0xFF; }
}

/* place the 40x32 plane with its centre at (cx, cy) on screen */
int16_t pl_last_x = -999, pl_last_y;
uint8_t pl_last_flip;
static void plane_place(int16_t cx, int16_t cy, uint8_t flip) {
    uint8_t c, r, n;
    int16_t x0 = cx - 20, y0 = cy - 16, x, y;
    if (cx == pl_last_x && cy == pl_last_y && flip == pl_last_flip) return;
    pl_last_x = cx; pl_last_y = cy; pl_last_flip = flip;
    for (c = 0; c < 5; c++) {
        for (r = 0; r < 2; r++) {
            n = (uint8_t)(OAM_PLANE + (c << 1) + r);
            x = flip ? x0 + (int16_t)((4u - c) << 3) : x0 + (int16_t)(c << 3);
            y = y0 + (int16_t)(r << 4);
            set_sprite_prop(n, flip ? S_FLIPX : 0);
            if (x <= -8 || x >= 160 || y <= -16 || y >= 128) move_sprite(n, 0, 0);
            else move_sprite(n, (uint8_t)(x + 8), (uint8_t)(y + 16));
        }
    }
}

/* bit 7 of the id = mirrored (facing left). The mirror flag is applied
   together with the frame's tiles, so the two can never disagree. */
static uint8_t plane_frame_id(void) {
    uint8_t g = gear ? 1u : 0u;
    if (anim == ANIM_TURN)
        return (uint8_t)(32u + g * TURN_FRAMES + (anim_t >> 2)) | (anim_dir < 0 ? 0x80u : 0u);
    return (uint8_t)((anim == ANIM_ROLL) ? 64u + g * ROLL_FRAMES + (anim_t >> 2)
                                         : g * PITCH_COUNT + (uint8_t)(pitch - PITCH_MIN))
           | (dir < 0 ? 0x80u : 0u);
}

/* ------------------------------------------------------------------------ */
/* HUD (window layer)                                                       */
/* ------------------------------------------------------------------------ */
static void hud_invalidate(void);
static void hud_part(uint8_t part);
/* compose a 20-tile window line from text placed at column x, rest blank */
static void win_line(uint8_t row, const char *s, uint8_t x) {
    uint8_t i;
    for (i = 0; i < 20; i++) tbuf[i] = 128u;
    while (*s && x < 20) tbuf[x++] = (uint8_t)((uint8_t)*s++ - 32u + 128u);
    vwrite(0x9C00u + ((uint16_t)row << 5), tbuf, 20);
}

static void hud_static(void) {
    win_line(hud_row, "SPD      ALT      FT", 0);
    win_line((uint8_t)(hud_row + 1u), "THR", 0);
    hud_invalidate();
    if (state == ST_FLIGHT) { hud_part(0); hud_part(1); hud_part(2); hud_part(3); }
}

static void set_message(const char *s, uint8_t frames) {
    win_line(0, s, (uint8_t)((20u - strlen(s)) >> 1));
    if (hud_row != 1) {
        hud_row = 1;
        hud_static();
        move_win(7, 120);
    }
    msg_t = frames;
}

static void clear_message(void) {
    hud_row = 0;
    hud_static();
    move_win(7, 128);
    msg_t = 0;
}

uint16_t hud_spd, hud_alt, hud_dist;
uint8_t hud_thr, hud_gear, hud_warn;
static const uint16_t pow10[5] = { 10000u, 1000u, 100u, 10u, 1u };

/* fast decimal -> tiles in tbuf, right aligned, width w (1..5), blank padded */
static void fmt_num(uint16_t v, uint8_t w) {
    uint8_t i, k = 0, lead = 1;
    for (i = (uint8_t)(5u - w); i < 5; i++) {
        uint8_t c = 0;
        uint16_t p = pow10[i];
        while (v >= p) { v -= p; c++; }
        if (c || i == 4) lead = 0;
        tbuf[k++] = lead ? 128u : (uint8_t)(128u + 16u + c);   /* '0' = 48 -> 128+16 */
    }
}

static void hud_write(uint8_t x, uint8_t y, uint8_t n) {
    vwrite(0x9C00u + ((uint16_t)y << 5) + x, tbuf, n);
}

static void hud_text(uint8_t x, uint8_t y, const char *s) {
    uint8_t n = 0;
    while (s[n]) { tbuf[n] = (uint8_t)((uint8_t)s[n] - 32u + 128u); n++; }
    hud_write(x, y, n);
}

static void hud_invalidate(void) {
    hud_spd = hud_alt = hud_dist = 0xFFFF;
    hud_thr = hud_gear = hud_warn = 0xFF;
}

/* one part of the HUD per frame, and only when its value changed */
static void hud_part(uint8_t part) {
    uint8_t y1 = (uint8_t)(hud_row + 1u);
    uint16_t v;
    switch (part) {
    case 0:
        v = (uint16_t)(((uint16_t)speed >> 4) * 25u) >> 6;      /* knots */
        if (v != hud_spd) { hud_spd = v; fmt_num(v, 3); hud_write(4, hud_row, 3); }
        break;
    case 1:
        v = (uint16_t)alt_px * 25u;                             /* feet */
        if (v != hud_alt) { hud_alt = v; fmt_num(v, 5); hud_write(13, hud_row, 5); }
        break;
    case 2:
        if (throttle != hud_thr || gear != hud_gear) {
            uint8_t i, lvl = (uint8_t)(throttle / 5u);
            hud_thr = throttle; hud_gear = gear;
            for (i = 0; i < 5; i++) {
                uint8_t f = lvl >= 4 ? 4 : lvl;
                lvl -= f;
                tbuf[i] = (uint8_t)(128u + (uint8_t)("*&%$#"[f]) - 32u);
            }
            tbuf[5] = 128u; tbuf[6] = 128u;
            tbuf[7] = (uint8_t)(128u + (uint8_t)(gear ? ';' : '^') - 32u);
            tbuf[8] = 128u; tbuf[9] = 128u;
            hud_write(3, y1, 10);
        }
        break;
    default: {
        uint8_t w = (warn && (frame & 16u)) ? warn : 0;
        if (w) {
            if (w != hud_warn) {
                hud_warn = w; hud_dist = 0xFFFF;
                hud_text(13, y1, w == 1 ? "GEAR!  " : (w == 2 ? "STALL! " : "PULL UP"));
            }
        } else {
            const airport_t *ap = &airports[dest];
            uint16_t dc = (ap->rwy + 32u) << 3;
            uint16_t dpx = dc > plane_wx ? dc - plane_wx : plane_wx - dc;
            v = (dpx >> 6) | (dc > plane_wx ? 0x8000u : 0);
            if (hud_warn || v != hud_dist) {
                hud_warn = 0; hud_dist = v;
                tbuf[0] = (uint8_t)(ap->code[0] + 96u);
                tbuf[1] = (uint8_t)(ap->code[1] + 96u);
                tbuf[2] = (uint8_t)(ap->code[2] + 96u);
                tbuf[3] = (uint8_t)(128u + (uint8_t)(dc > plane_wx ? ']' : '[') - 32u);
                hud_write(13, y1, 4);
                fmt_num(dpx >> 6, 3);
                hud_write(17, y1, 3);
            }
        }
        break; }
    }
}

static void hud_update(void) { hud_part(frame & 3u); }

/* ------------------------------------------------------------------------ */
/* camera                                                                   */
/* ------------------------------------------------------------------------ */
static void update_camera(void) {
    int16_t cyw, target_sx;
    int16_t low = gear ? plane_low_dn[ptype] : plane_low_up[ptype];
    plane_wx = fp_px(&px);
    alt_px = (int16_t)fp_px(&palt);
    /* horizontal: lead the camera in the flying direction */
    target_sx = dir > 0 ? 52 : 108;
    if (anim == ANIM_TURN) target_sx = anim_dir > 0 ? 108 : 52;
    if (plane_sx < target_sx) plane_sx += (target_sx - plane_sx > 1) ? 2 : 1;
    else if (plane_sx > target_sx) plane_sx -= (plane_sx - target_sx > 1) ? 2 : 1;
    cam_x = plane_wx - (uint16_t)plane_sx;
    /* vertical */
    cyw = GROUND_Y - alt_px - (low + 1 - 16);
    cam_y = cyw - PLANE_CY_MIN;
    if (cam_y > CAM_Y_MAX) cam_y = CAM_Y_MAX;
    plane_sy = cyw - cam_y;
}

static void apply_scroll(void) {
    uint8_t sy = (uint8_t)cam_y;
    if (shake) {
        shake--;
        sy += (shake & 2u) ? 2 : (uint8_t)-2;
    }
    move_bkg((uint8_t)cam_x, sy);
}

/* ------------------------------------------------------------------------ */
/* effects sprites                                                          */
/* ------------------------------------------------------------------------ */
static void update_shadow(void) {
    int16_t gsy = GROUND_Y - cam_y;
    if (anim == ANIM_NONE && alt_px < 110 && gsy < 126 && state == ST_FLIGHT && !crash_t) {
        uint8_t t = alt_px < 40 ? SPT_SHADOW : SPT_SHADOW_S;
        uint8_t sx = (uint8_t)plane_sx;            /* OAM x = screen x + 8 -> centre - 8 + 8 */
        uint8_t sy = (uint8_t)gsy + 4u;            /* ellipse sits on the ground line */
        set_sprite_tile(OAM_SHADOW, t);
        set_sprite_tile(OAM_SHADOW + 1, (uint8_t)(t + 2u));
        move_sprite(OAM_SHADOW, sx, sy);
        move_sprite(OAM_SHADOW + 1, (uint8_t)(sx + 8u), sy);
    } else {
        hide_sprites(OAM_SHADOW, OAM_SHADOW + 2);
    }
}

static void update_puffs(void) {
    if (!puff_t) { hide_sprites(OAM_PUFF, OAM_PUFF + 2); return; }
    puff_t--;
    {
        uint8_t age = (uint8_t)(24u - puff_t);
        uint8_t sy = (uint8_t)(GROUND_Y - cam_y) + 4u - (age >> 3);
        int16_t x = puff_x - (int16_t)cam_x;
        uint8_t sx;
        if (x < 8 || x > 150 || (puff_t & 1u)) { hide_sprites(OAM_PUFF, OAM_PUFF + 2); return; }
        sx = (uint8_t)x;
        set_sprite_tile(OAM_PUFF, SPT_PUFF);
        set_sprite_tile(OAM_PUFF + 1, SPT_PUFF);
        move_sprite(OAM_PUFF, (uint8_t)(sx + 2u - (age >> 2)), sy);
        move_sprite(OAM_PUFF + 1, (uint8_t)(sx + 10u + (age >> 2)), (uint8_t)(sy - 2u));
    }
}

static void show_explosion(uint8_t f) {
    uint8_t c, r, n, base = (uint8_t)(SPT_EXPL + f * 16u);
    int16_t x0 = plane_sx - 16, y0 = plane_sy - 16;
    for (c = 0; c < 4; c++) {
        for (r = 0; r < 2; r++) {
            n = (uint8_t)(OAM_EXPL + (c << 1) + r);
            set_sprite_tile(n, (uint8_t)(base + (c << 2) + (r << 1)));
            set_sprite_prop(n, 0);
            move_sprite(n, (uint8_t)(x0 + (int16_t)(c << 3) + 8), (uint8_t)(y0 + (int16_t)(r << 4) + 16));
        }
    }
}

/* ------------------------------------------------------------------------ */
/* screens                                                                  */
/* ------------------------------------------------------------------------ */
static void screen_off(void) {
    DISPLAY_OFF;
    hide_sprites(0, 40);
    pl_last_x = -999;
    move_bkg(0, 0);
}

static void load_graphics(void) {
    uint8_t save = CURRENT_BANK;
    SWITCH_ROM(BANK(gfx_tiles_bank));
    set_bkg_data(BG_TILE_BASE, BG_TILE_COUNT, bg_tiles);
    set_sprite_data(SPT_EXTRA, SPR_TILE_COUNT, spr_tiles);
    SWITCH_ROM(save);
}

/* write one full 20-column line (text at column x, rest blank) */
static void menu_line(uint8_t row, uint8_t x, const char *s) {
    uint8_t i;
    for (i = 0; i < 20; i++) tbuf[i] = 128u;
    while (*s && x < 20) tbuf[x++] = (uint8_t)((uint8_t)*s++ - 32u + 128u);
    set_bkg_tiles(0, row, 20, 1, tbuf);
}

static void menu_item(uint8_t row, uint8_t on, const char *label, const char *val) {
    strcpy(sbuf, on ? " ] " : "   ");
    strcat(sbuf, label);
    while (strlen(sbuf) < 9) strcat(sbuf, " ");
    strcat(sbuf, val);
    menu_line(row, 0, sbuf);
}

static void draw_route_menu(uint8_t sel) {
    uint8_t i;
    uint16_t a = airports[origin].rwy, b = airports[dest].rwy, d;
    static char dl[20];
    /* route map */
    for (i = 0; i < 20; i++) tbuf[i] = 128u;
    tbuf[airports[origin].map] = (uint8_t)('@' + 96u);
    set_bkg_tiles(0, 2, 20, 1, tbuf);
    for (i = 1; i < 19; i++) tbuf[i] = (uint8_t)('=' + 96u);
    tbuf[0] = 128u; tbuf[19] = 128u;
    for (i = 0; i < NUM_AP; i++) tbuf[airports[i].map] = (uint8_t)('"' + 96u);
    set_bkg_tiles(0, 3, 20, 1, tbuf);
    for (i = 0; i < 20; i++) tbuf[i] = 128u;
    tbuf[airports[dest].map] = (uint8_t)('^' + 96u);
    set_bkg_tiles(0, 4, 20, 1, tbuf);
    /* aircraft */
    menu_item(6, sel == 0, "PLANE", planes[ptype].name);
    strcpy(sbuf, planes[ptype].tag);
    menu_line(11, (uint8_t)((20u - strlen(sbuf)) >> 1), sbuf);
    /* route */
    menu_item(13, sel == 1, "FROM", airports[origin].name);
    menu_item(14, sel == 2, "TO", airports[dest].name);
    d = a > b ? a - b : b - a;
    strcpy(dl, num(d >> 3, 3, 0));
    strcat(dl, " NM ");
    strcat(dl, b > a ? "EAST" : "WEST");
    menu_item(15, 0, "DIST", dl);
    menu_item(16, sel == 3, "PITCH", invert_pitch ? "UP:DIVE" : "UP:CLIMB");
}

static void menu_preview(void) {
    cur_frame = 0xFF;
    plane_set_frame((uint8_t)(PITCH_COUNT * 0u + (uint8_t)(0 - PITCH_MIN)));
    pl_last_x = -999;
    plane_place(80, 75, 0);
}

static uint8_t next_city(uint8_t c, int8_t step, uint8_t avoid) {
    do {
        c = (uint8_t)((c + NUM_AP + step) % NUM_AP);
    } while (c == avoid);
    return c;
}

static void run_menu(void) {
    uint8_t sel = 0;
    screen_off();
    move_win(7, 144);
    HIDE_WIN;
    fill_bkg_rect(0, 0, 20, 18, 128u);
    put_center(0, "POCKET PILOT", 0);
    fill_bkg_rect(5, 7, 10, 4, T_SKY);              /* preview window */
    put_text(1, 17, "[]:CHANGE  A:FLY!", 0);
    draw_route_menu(sel);
    menu_preview();
    SHOW_BKG; SHOW_SPRITES;
    DISPLAY_ON;
    while (1) {
        vsync();
        read_input();
        snd_update();
        if (pressed & J_UP) { sel = sel ? sel - 1u : 3u; snd_blip(1700, 0x81); draw_route_menu(sel); }
        if (pressed & J_DOWN) { sel = sel < 3 ? sel + 1u : 0u; snd_blip(1700, 0x81); draw_route_menu(sel); }
        if (pressed & (J_LEFT | J_RIGHT)) {
            int8_t st = (pressed & J_LEFT) ? -1 : 1;
            if (sel == 0) {
                ptype = (uint8_t)((ptype + NUM_PLANES + st) % NUM_PLANES);
                menu_preview();
            }
            else if (sel == 1) origin = next_city(origin, st, dest);
            else if (sel == 2) dest = next_city(dest, st, origin);
            else invert_pitch ^= 1u;
            snd_blip(1800, 0x81);
            draw_route_menu(sel);
        }
        if (pressed & (J_A | J_START)) {
            snd_blip(1900, 0xA2);
            state = ST_FLIGHT;
            return;
        }
    }
}

static void title_flyby(void) {
    /* fake flight for the title screen background */
    px += (int32_t)speed;
    update_camera();
    cam_y = GROUND_Y - 80;          /* show the ground above the title banner */
    plane_sy = GROUND_Y - alt_px - ((int16_t)plane_low_up[ptype] + 1 - 16) - cam_y;
    bg_scroll();
}

static void run_title(void) {
    uint8_t blink = 0;
    screen_off();
    dir = 1; anim = ANIM_NONE; gear = 0; pitch = 0;
    px = (int32_t)((uint32_t)(airports[origin].rwy - 150u) * 8u) << FPS;
    palt = (int32_t)26 << FPS;
    speed = 7000;
    plane_sx = 60;
    cur_frame = 0xFF;
    title_flyby();
    bg_full_redraw();
    apply_scroll();
    fill_win_rect(0, 0, 20, 7, 128u);
    put_center(1, "POCKET  PILOT", 1);
    put_center(3, planes[ptype].name, 1);
    move_win(7, 88);
    SHOW_BKG; SHOW_WIN; SHOW_SPRITES;
    DISPLAY_ON;
    while (1) {
        vsync();
        apply_scroll();
        read_input();
        title_flyby();
        plane_set_frame(plane_frame_id());
        plane_place(plane_sx, plane_sy + ((frame & 64u) ? 1 : 0), 0);
        if ((frame & 31u) == 0) {
            blink ^= 1u;
            put_center(5, blink ? "PRESS START" : "           ", 1);
        }
        frame++;
        if (pressed & (J_START | J_A)) {
            snd_blip(1900, 0xA2);
            state = ST_MENU;
            return;
        }
    }
}

static void show_result(void) {
    uint16_t d;
    screen_off();
    HIDE_WIN;
    engine_on = 0;
    fill_bkg_rect(0, 0, 20, 18, 128u);
    if (end_reason == END_ARRIVED) {
        put_center(2, "WELCOME TO", 0);
        strcpy(sbuf, airports[dest].name);
        strcat(sbuf, "!");
        put_center(4, sbuf, 0);
        put_text(2, 7, "LANDING", 0);
        put_text(11, 7, landing_q == 0 ? "BUTTER!" : (landing_q == 1 ? "SMOOTH" : "FIRM"), 0);
        put_text(2, 9, "STARS", 0);
        put_text(11, 9, landing_q == 0 ? "@ @ @" : (landing_q == 1 ? "@ @" : "@"), 0);
    } else {
        put_center(2, "CRASH!", 0);
        put_center(4, end_reason == END_BELLY ? "BELLY LANDING" : (end_reason == END_DIVE ? "NOSE DIVE" : "HARD LANDING"), 0);
        put_center(6, end_reason == END_BELLY ? "SELECT LOWERS GEAR" : "TIP: LAND GENTLY", 0);
    }
    put_text(2, 11, "TIME", 0);
    put_text(11, 11, num(flight_secs / 60u, 2, 0), 0);
    put_text(13, 11, ":", 0);
    put_text(14, 11, num(flight_secs % 60u, 2, 1), 0);
    d = airports[origin].rwy > airports[dest].rwy ? airports[origin].rwy - airports[dest].rwy : airports[dest].rwy - airports[origin].rwy;
    put_text(2, 12, "ROUTE", 0);
    put_text(11, 12, airports[origin].code, 0);
    put_text(14, 12, "]", 0);
    put_text(15, 12, airports[dest].code, 0);
    put_text(2, 13, "DIST", 0);
    put_text(11, 13, num(d >> 3, 3, 0), 0);
    put_text(15, 13, "NM", 0);
    if (end_reason == END_ARRIVED) put_text(2, 15, "A:FLY BACK", 0);
    else put_text(2, 15, "A:TRY AGAIN", 0);
    put_text(2, 16, "B:ROUTE MENU", 0);
    SHOW_BKG;
    DISPLAY_ON;
    if (end_reason == END_ARRIVED) snd_chime();
    read_input();
    while (1) {
        vsync();
        snd_update();
        read_input();
        if (pressed & J_A) {
            if (end_reason == END_ARRIVED) { uint8_t t = origin; origin = dest; dest = t; }
            state = ST_FLIGHT;
            return;
        }
        if (pressed & (J_B | J_START)) { state = ST_MENU; return; }
    }
}

/* ------------------------------------------------------------------------ */
/* flight                                                                   */
/* ------------------------------------------------------------------------ */
static void crash(uint8_t reason) {
    end_reason = reason;
    crash_t = 1;
    anim = ANIM_NONE;
    shake = 30;
    engine_on = 0;
    snd_noise(0xF6, 0x75, 90);
    hide_sprites(OAM_PLANE, OAM_PLANE + 10);
    hide_sprites(OAM_SHADOW, OAM_SHADOW + 2);
    palt = 0;
    speed = 0;
}

static uint8_t airport_here(int16_t *dd) {
    int16_t d = ap_offset(plane_wx >> 3);
    *dd = d;
    if (d == NO_AP) return 0xFF;
    return near_ap;
}

static void touchdown(int16_t raw_vy, int16_t vy) {
    int16_t d;
    uint8_t ap;
    palt = 0;
    if (!gear) { crash(END_BELLY); return; }
    if (pitch <= -4) { crash(END_DIVE); return; }
    if (raw_vy < CRASH_VY) { crash(END_HARD); return; }
    on_ground = 1;
    if (pitch < 0) pitch = 0;
    if (pitch > 2) pitch = 2;
    vy = -vy;
    landing_q = vy < 900 ? 0 : (vy < 1900 ? 1 : 2);
    puff_t = 24;
    puff_x = (int16_t)plane_wx - (int16_t)dir * 4;
    snd_noise(0x71, 0x31, 10);
    ap = airport_here(&d);
    if (ap != 0xFF && d >= 0 && d < RWY_LEN) {
        set_message(landing_q == 0 ? "BUTTER LANDING!" : (landing_q == 1 ? "NICE LANDING!" : "FIRM LANDING!"), 120);
    } else if (ap != 0xFF && d >= -34 && d < 84) {
        set_message("LANDED ON THE GRASS!", 120);
    } else if (ap != 0xFF) {
        set_message("OFF-AIRPORT LANDING!", 120);
    } else {
        set_message("LANDED IN A FIELD!", 120);
    }
}

static void start_flight(void) {
    uint16_t a = airports[origin].rwy, b = airports[dest].rwy;
    screen_off();
    memcpy(&P, &planes[ptype], sizeof(plane_t));
    dir = b > a ? 1 : -1;
    px = (int32_t)((uint32_t)(dir > 0 ? a + 3u : a + RWY_LEN - 3u) * 8u) << FPS;
    palt = 0;
    speed = 0;
    pitch = 0;
    throttle = 0;
    gear = 1;
    on_ground = 1;
    anim = ANIM_NONE;
    stall = 0;
    crash_t = 0;
    arrive_t = 0;
    paused = 0;
    warn = 0;
    tut_step = 0;
    near_msg_done = 0;
    flight_secs = 0;
    flight_secs_frac = 0;
    puff_t = 0;
    shake = 0;
    engine_on = 1;
    eng_level = 0xFF;
    plane_sx = dir > 0 ? 52 : 108;
    cur_frame = 0xFF;
    update_camera();
    bg_full_redraw();
    apply_scroll();
    hud_row = 0;
    hud_static();
    set_message("HOLD A: THROTTLE UP", 255);
    plane_set_frame(plane_frame_id());
    plane_place(plane_sx, plane_sy, dir < 0);
    SHOW_BKG; SHOW_WIN; SHOW_SPRITES;
    DISPLAY_ON;
}

static void flight_input(void) {
    uint8_t up = invert_pitch ? J_DOWN : J_UP;
    uint8_t dn = invert_pitch ? J_UP : J_DOWN;
    int8_t pmin, pmax;

    /* throttle */
    if (keys & J_A) { if (throttle < 100) throttle++; }
    if (keys & J_B) { if (throttle) throttle--; }

    /* landing gear */
    if (gear_lock) gear_lock--;
    if ((pressed & J_SELECT) && !gear_lock) {
        gear_lock = 10;                 /* ignore switch bounce */
        if (on_ground) {
            set_message("NOT ON THE GROUND!", 60);
            snd_blip(1200, 0x81);
        } else {
            gear ^= 1u;
            set_message(gear ? "GEAR DOWN" : "GEAR UP", 60);
            snd_blip(gear ? 1500 : 1650, 0xC2);
        }
    }

    /* turn / roll */
    if (!anim && (pressed & (J_LEFT | J_RIGHT))) {
        int8_t want = (pressed & J_RIGHT) ? 1 : -1;
        if (on_ground) {
            if (want != dir && speed < 1200) { dir = want; snd_blip(1600, 0x81); }
        } else if (alt_px >= 24) {
            anim = want != dir ? ANIM_TURN : ANIM_ROLL;
            anim_t = 0;
            anim_dir = dir;
            pitch = 0;
            snd_blip(anim == ANIM_TURN ? 1550 : 1750, 0x93);
        } else {
            set_message("TOO LOW!", 50);
        }
    }

    /* pitch */
    if (anim) { pitch_rep = 0; return; }
    if (keys & (up | dn)) {
        if (pitch_rep == 0) {
            if (keys & up) pitch++; else pitch--;
            pitch_rep = P.pitch_rate;
        } else {
            pitch_rep--;
        }
    } else {
        pitch_rep = 0;
    }
    if (on_ground) {
        pmin = 0;
        pmax = speed >= V_ROT ? 3 : 0;
    } else {
        pmin = PITCH_MIN; pmax = PITCH_MAX;
    }
    if (pitch < pmin) pitch = pmin;
    if (pitch > pmax) pitch = pmax;
}

static void flight_physics(void) {
    int16_t target, diff, vx, vy;
    uint8_t ap = (uint8_t)ABS8(pitch);
    uint8_t s = sin_tab[ap];

    /* --- airspeed --- */
    target = (int16_t)throttle * P.thrust;
    if (!on_ground) {
        if (pitch > 0) target -= (int16_t)s * 48;
        else target += (int16_t)s * 48;
        target += (alt_px > 1000 ? 1000 : alt_px) << P.alt_bonus;   /* thinner air: faster up high */
    } else {
        target -= 300;
    }
    if (gear) target -= 640;
    if (target < 0) target = 0;
    diff = target - speed;
    if (diff > 0) speed += (diff >> (on_ground ? P.acc_gnd : P.acc_air)) + 1;
    else if (diff < 0) speed -= ((-diff) >> P.acc_air) + 1;
    if (on_ground && throttle == 0) speed -= (keys & J_B) ? 70 : 20;
    if (speed > SPEED_MAX) speed = SPEED_MAX;
    if (speed < 0) speed = 0;

    /* --- horizontal motion --- */
    vx = mul8(speed, cos_tab[ap]);
    if (anim == ANIM_TURN) {
        int8_t f = turn_vx[anim_t];
        if (f >= 0) vx = mul8(vx, (uint8_t)(f << 1));
        else vx = -mul8(vx, (uint8_t)((-f) << 1));
        if (anim_dir < 0) vx = -vx;
    } else if (dir < 0) {
        vx = -vx;
    }
    px += vx;

    /* --- vertical motion --- */
    if (on_ground) {
        stall = 0;
        if (pitch > 0 && speed >= V_FLY) {
            on_ground = 0;
            palt = (int32_t)1 << FPS;
            if (tut_step < 2) tut_step = 2;
        }
        /* nose wheel comes down when slow */
        if (pitch > 0 && speed < V_ROT && ++nose_t > 8) { nose_t = 0; pitch--; }
        return;
    }
    vy = mul8(speed, s);
    if (speed < V_FLY) {
        uint8_t f = (uint8_t)mul8(speed, P.lift_k);   /* lift fraction 0..250 */
        vy = mul8(vy, f);
        if (pitch < 0) vy = -vy;
        vy -= (int16_t)((uint16_t)(uint8_t)(255u - f) * 13u);
    } else if (pitch < 0) {
        vy = -vy;
    }
    /* stall: warn and gently drop the nose (forgiving auto-recovery) */
    if (speed < V_STALL && !anim) {
        stall = 1;
        if (++stall_t >= 24) { stall_t = 0; if (pitch > -2) pitch--; }
    } else {
        stall = 0;
    }
    if (anim) vy = 0;
    {
        int16_t raw = vy;
        /* ground effect cushion: soft landings with the gear down */
        if (gear && vy < 0 && alt_px < 32) vy = -mul8(-vy, (uint8_t)((alt_px + 16) * 5));
        palt += vy;
        if (vy > 0 && palt > ((int32_t)ALT_MAX << FPS)) palt = (int32_t)ALT_MAX << FPS;
        if (palt <= 0) touchdown(raw, vy);
    }
}

static void flight_anim(void) {
    if (!anim) return;
    anim_t++;
    if (anim_t >= 48) {
        if (anim == ANIM_TURN) dir = -anim_dir;
        anim = ANIM_NONE;
        anim_t = 0;
    }
}

static void flight_logic(void) {
    int16_t d;
    uint8_t ap;
    uint16_t dc = (airports[dest].rwy + 32u) << 3;
    uint16_t dist = dc > plane_wx ? dc - plane_wx : plane_wx - dc;

    /* world edges: turn back automatically */
    if (!anim && ((plane_wx < EDGE_PX && dir < 0) || (plane_wx > WORLD_PX - EDGE_PX && dir > 0))) {
        if (on_ground) speed = 0;
        else if (alt_px >= 24) {
            anim = ANIM_TURN; anim_t = 0; anim_dir = dir; pitch = 0;
            set_message("TURNING BACK", 60);
        }
    }

    /* warnings */
    warn = 0;
    if (!on_ground) {
        if (stall) warn = 2;
        else if (!gear && pitch < 0 && (alt_px < 40 || (alt_px < 100 && dist < 1600u))) warn = 1;
        else if (pitch <= -4 && alt_px < 80) warn = 3;
    }
    if (warn && (frame & 31u) == 0) snd_beep(warn == 2 ? 1750 : 1850);

    /* tutorial hints */
    if (tut_step == 0 && speed > 2000) { tut_step = 1; set_message(invert_pitch ? "100KT: PRESS DOWN" : "100KT: PRESS UP", 255); }
    if (tut_step == 2) { tut_step = 3; set_message("AIRBORNE! SELECT:GEAR", 150); }
    /* approach guidance: start down roughly 6 px ahead per px of height */
    if (near_msg_done == 0 && !on_ground && alt_px > 40 &&
        dist < (uint16_t)alt_px * 5u + 500u) {
        near_msg_done = 1;
        strcpy(sbuf, "DESCEND NOW TO ");
        strcat(sbuf, airports[dest].code);
        set_message(sbuf, 180);
    }
    if (near_msg_done == 1 && !on_ground && !gear && dist < 1400u && alt_px < 160) {
        near_msg_done = 2;
        set_message("GEAR DOWN! (SELECT)", 150);
    }

    /* arrival: stopped anywhere on the destination airfield */
    if (on_ground && speed < 200) {
        ap = airport_here(&d);
        if (ap == dest && d >= -64 && d < 128) {
            if (++arrive_t == 1) set_message("ARRIVED! WELL DONE", 255);
            if (arrive_t > 90) { end_reason = END_ARRIVED; state = ST_RESULT; }
        } else if (++arrive_t == 60) {
            strcpy(sbuf, "TAXI/FLY ON TO ");
            strcat(sbuf, airports[dest].code);
            set_message(sbuf, 200);
        }
    } else {
        arrive_t = 0;
    }
}

static void run_flight(void) {
    start_flight();
    read_input();
    while (state == ST_FLIGHT) {
        vsync();
        apply_scroll();
        if (!crash_t && !paused) plane_frame_step(plane_frame_id());
        read_input();
        frame++;
        snd_update();

        if (crash_t) {
            crash_t++;
            if (crash_t < 40) show_explosion((crash_t - 1u) >> 3 > 3 ? 3 : (uint8_t)((crash_t - 1u) >> 3));
            if (crash_t == 40) set_message("CRASHED!", 255);
            if (crash_t > 120 || (crash_t > 50 && (pressed & (J_A | J_START)))) {
                hide_sprites(OAM_EXPL, OAM_EXPL + 8);
                state = ST_RESULT;
            }
            continue;
        }

        if (pressed & J_START) {
            paused ^= 1u;
            if (paused) {
                set_message("PAUSED SELECT:MENU", 255);
                engine_on = 0;
            } else {
                clear_message();
                engine_on = 1;
            }
        }
        if (paused) {
            if (pressed & J_SELECT) { state = ST_MENU; engine_on = 0; snd_update(); }
            continue;
        }

        flight_input();
        flight_physics();
        if (crash_t) continue;
        flight_anim();
        flight_logic();
        update_camera();
        bg_scroll();
        plane_place(plane_sx, plane_sy, (cur_frame & 0x80u) ? 1u : 0u);
        update_shadow();
        update_puffs();

        if (++flight_secs_frac >= 60) { flight_secs_frac = 0; flight_secs++; }
        if (msg_t && msg_t != 255) { if (--msg_t == 0) clear_message(); }
        
        if (msg_t == 255 && tut_step == 1 && !on_ground) clear_message();
        hud_update();
    }
    engine_on = 0;
    snd_update();
}

/* ------------------------------------------------------------------------ */
void main(void) {
    DISPLAY_OFF;
    init_rnd();
    init_buckets();
    snd_init();
    SPRITES_8x16;
    BGP_REG = 0xE4;      /* 0 white, 1 light, 2 dark, 3 black */
    OBP0_REG = 0xE0;     /* sprite colour 1 -> white, 2 dark, 3 black */
    OBP1_REG = 0xE4;
    load_graphics();
    hide_sprites(0, 40);
    CRITICAL { add_VBL(joy_isr); }
    set_interrupts(VBL_IFLAG);
    state = ST_TITLE;
    while (1) {
        switch (state) {
        case ST_TITLE:  run_title(); break;
        case ST_MENU:   run_menu(); break;
        case ST_FLIGHT: run_flight(); break;
        case ST_RESULT: show_result(); break;
        }
    }
}
