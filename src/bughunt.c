/*============================================================================
 *  BUGHUNT 3D  -  a first-person raycasting shooter for the MCB1700
 *
 *  Story: you are Antivirus Unit A-718, trapped INSIDE the LPC1768.
 *  Bugs have infested the chip. Squash every bug in a sector to bring the
 *  firewall down, then escape through the exit. Three sectors:
 *     1. BOOT SECTOR    2. MEMORY HEAP    3. KERNEL CORE (boss: MEGABUG)
 *
 *  Controls:  UP / DOWN    walk forward / back
 *             LEFT / RIGHT turn
 *             SELECT       fire
 *             INT0 button  pause menu (resume, save, load, map, quit)
 *
 *  How the 3D works (raycasting, as in Wolfenstein 3D):
 *   The level is a 16x16 grid. For each of 80 screen columns (4 px wide)
 *   a ray is cast from the player through that column using the DDA
 *   (Digital Differential Analyzer) grid-stepping algorithm until it hits a
 *   wall. The wall slice height is VIEW_H / distance, so near walls look
 *   tall and far walls short. Distances are measured perpendicular to the
 *   camera plane to avoid the "fisheye" distortion.
 *   Enemies and pickups are "billboard" sprites projected with the inverse
 *   camera matrix and clipped column-by-column with a depth buffer (zbuf).
 *
 *  Performance trick (worth a section in the report):
 *   The LCD is driven over SPI, so drawing all 320x168 pixels every frame
 *   would be slow. Instead the renderer remembers each column's wall top,
 *   bottom and colour from the previous frame and only redraws the pixels
 *   that CHANGED ("delta" / dirty-column rendering). Columns a sprite was
 *   drawn on are marked dirty so they are fully redrawn next frame.
 *
 *  Save/load: see save.c (written to the chip's flash with IAP).
 *===========================================================================*/
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "LPC17xx.h"
#include "GLCD.h"
#include "KBD.h"
#include "LED.h"
#include "gfx.h"
#include "save.h"
#include "bughunt.h"

/*------------------------------- layout -----------------------------------*/
#define MAP_W       16
#define MAP_H       16
#define NUM_LEVELS  3
#define VIEW_Y      24                    /* 3D view starts below top HUD   */
#define VIEW_H      168                   /* 3D view height (lines 1..7)    */
#define COL_W       4                     /* pixels per ray column          */
#define NUM_RAYS    (SCREEN_W / COL_W)    /* 80 rays                        */
#define MAX_EN      SAVE_MAX_ENEMIES
#define MAX_IT      SAVE_MAX_ITEMS

#define RGB(r,g,b)  ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

#define C_CEIL      RGB(12, 12, 36)       /* dark "silicon" ceiling          */
#define C_FLOOR     RGB(10, 56, 28)       /* PCB-green floor                 */
#define C_HUD       Black

/*------------------------------- levels -----------------------------------*/
/*  #,B,P = walls (blue chip, gold bus, purple cache)   E = exit door
 *  S = start   X = bug   M = MEGABUG (boss)   a = ammo   h = health        */
static const char *const LEVELS[NUM_LEVELS][MAP_H] = {
  { /* 1: BOOT SECTOR */
    "################",
    "#S...#.....a...#",
    "#....#..X......#",
    "#.##.#.####.##.#",
    "#.#..........#.#",
    "#.#.BBBB.BBB.#.#",
    "#...B..h...B...#",
    "###.B.X....B.###",
    "#...B......B...#",
    "#.#.BBB..BBB.#.#",
    "#.#....X.....#.#",
    "#.##.####.##.#.#",
    "#......a.....#.#",
    "#.PPPPP...X..#.#",
    "#............#E#",
    "################" },
  { /* 2: MEMORY HEAP */
    "################",
    "#S..P.....P..X.#",
    "#...P..a..P....#",
    "#...PPP.PPP..PP#",
    "#.X............#",
    "#BBB..BBBB..BBB#",
    "#.....B..B...h.#",
    "#..X..B..B..X..#",
    "#.....BBBB.....#",
    "#PP..........PP#",
    "#a...PPPPPP....#",
    "#....P....P..X.#",
    "#.X..P.h..P....#",
    "#....P....P....#",
    "#.........P...E#",
    "################" },
  { /* 3: KERNEL CORE */
    "################",
    "#S.....#......h#",
    "#......#.X.....#",
    "#.BB...#...BB..#",
    "#.B..a.....B...#",
    "#.B....PPP.B.X.#",
    "#......P.P.....#",
    "####...P.P...###",
    "#..X...P.P.....#",
    "#......PPP..a..#",
    "#.BBB.......BB.#",
    "#...B...M...B..#",
    "#.h.B.......B..#",
    "#...BBB...BBB.X#",
    "#.............E#",
    "################" }
};
static const char *const LEVEL_NAME[NUM_LEVELS] = {
    "BOOT SECTOR", "MEMORY HEAP", "KERNEL CORE"
};

/*------------------------------- game state -------------------------------*/
typedef struct {
    float   x, y;
    int8_t  hp;          /* <= 0 : dying/dead                               */
    uint8_t boss;
    int16_t hurt_ms;     /* white flash after being shot                    */
    int16_t cool_ms;     /* bite cooldown                                   */
    int16_t dying_ms;    /* short death animation                           */
} Enemy;

typedef struct {
    float   x, y;
    uint8_t health;      /* 1 = health pack, 0 = ammo crate                 */
    uint8_t taken;
} Item;

static uint8_t map[MAP_H][MAP_W];          /* 0 empty, 1-3 walls, 9 exit     */
static Enemy   en[MAX_EN];
static Item    it[MAX_IT];
static int     n_en, n_it, bugs_left;
static int     level, hp, ammo, score, exit_open, level_done;
static float   px, py, ang;                /* player position & heading     */
static float   dirx, diry, plx, ply;       /* direction & camera plane      */

static char    msg[21];                    /* temporary HUD message          */
static int32_t msg_ms;
static int32_t hurt_ms, recoil_ms;
static uint32_t high_score;

/* renderer memory (for delta rendering) */
static uint8_t  ptop[NUM_RAYS], pbot[NUM_RAYS], dirty[NUM_RAYS];
static uint16_t pcol[NUM_RAYS];
static float    zbuf[NUM_RAYS];
static uint8_t  spr_now[NUM_RAYS], spr_last[NUM_RAYS];
static int      gun_state, gun_last;
static char     hud_top[21], hud_l8[21], hud_l9[21];
static uint16_t hud_l8_bg;

/*============================== helpers ===================================*/
static uint16_t shade(uint16_t c, int lvl)
{
    while (lvl-- > 0) c = (uint16_t)((c >> 1) & 0x7BEF);   /* halve R,G,B   */
    return c;
}

static uint16_t wall_color(uint8_t t)
{
    switch (t) {
        case 1:  return RGB(40, 100, 220);                  /* chip blue      */
        case 2:  return RGB(220, 170, 40);                  /* bus gold       */
        case 3:  return RGB(160, 70, 220);                  /* cache purple   */
        case 9:  return exit_open ? RGB(40, 240, 90) : RGB(230, 30, 30);
        default: return White;
    }
}

static void set_msg(const char *s)
{
    strncpy(msg, s, 20);
    msg[20] = '\0';
    msg_ms = 2200;
}

static void update_dir(void)
{
    dirx = cosf(ang);
    diry = sinf(ang);
    plx  = -diry * 0.66f;                   /* camera plane: 66 deg FOV      */
    ply  =  dirx * 0.66f;
}

static void invalidate_view(void)
{
    memset(dirty, 1, sizeof dirty);
    memset(hud_top, 0, sizeof hud_top);
    memset(hud_l8, 0, sizeof hud_l8);
    memset(hud_l9, 0, sizeof hud_l9);
}

/*============================== levels ====================================*/
static void load_level(int n)
{
    int x, y;
    level = n;
    n_en = n_it = 0;
    exit_open = 0;
    level_done = 0;
    for (y = 0; y < MAP_H; y++) {
        for (x = 0; x < MAP_W; x++) {
            char c = LEVELS[n][y][x];
            map[y][x] = 0;
            switch (c) {
                case '#': map[y][x] = 1; break;
                case 'B': map[y][x] = 2; break;
                case 'P': map[y][x] = 3; break;
                case 'E': map[y][x] = 9; break;
                case 'S': px = x + 0.5f; py = y + 0.5f; break;
                case 'X': case 'M':
                    if (n_en < MAX_EN) {
                        Enemy *e = &en[n_en++];
                        e->x = x + 0.5f; e->y = y + 0.5f;
                        e->boss = (c == 'M');
                        e->hp = e->boss ? 8 : 2;
                        e->hurt_ms = e->cool_ms = e->dying_ms = 0;
                    }
                    break;
                case 'a': case 'h':
                    if (n_it < MAX_IT) {
                        Item *i = &it[n_it++];
                        i->x = x + 0.5f; i->y = y + 0.5f;
                        i->health = (c == 'h');
                        i->taken = 0;
                    }
                    break;
                default: break;
            }
        }
    }
    bugs_left = n_en;
    ang = 0.0f;
    /* face into the level: try the four directions, pick an open one */
    if (map[(int)py][(int)(px + 1)] != 0) ang = 1.5708f;
    update_dir();
}

static void count_bugs(void)
{
    int i;
    bugs_left = 0;
    for (i = 0; i < n_en; i++) if (en[i].hp > 0) bugs_left++;
    exit_open = (bugs_left == 0);
}

/*============================== save / load ===============================*/
static int do_save(void)
{
    SaveData s;
    int i;
    memset(&s, 0, sizeof s);
    s.has_game   = 1;
    s.high_score = high_score;
    s.level = level; s.hp = hp; s.ammo = ammo; s.score = score;
    s.px = px; s.py = py; s.ang = ang;
    for (i = 0; i < MAX_EN; i++) {
        s.ex[i]  = (i < n_en) ? en[i].x : 0;
        s.ey[i]  = (i < n_en) ? en[i].y : 0;
        s.ehp[i] = (int8_t)((i < n_en && en[i].hp > 0) ? en[i].hp : 0);
    }
    for (i = 0; i < MAX_IT; i++)
        s.taken[i] = (uint8_t)((i < n_it) ? it[i].taken : 1);
    return save_write(&s);
}

static int do_load(void)
{
    SaveData s;
    int i;
    if (!save_read(&s) || !s.has_game || s.level < 0 || s.level >= NUM_LEVELS)
        return 0;
    load_level(s.level);                    /* rebuild map, then overwrite   */
    hp = s.hp; ammo = s.ammo; score = s.score;
    px = s.px; py = s.py; ang = s.ang;
    for (i = 0; i < n_en; i++) {
        en[i].x = s.ex[i]; en[i].y = s.ey[i]; en[i].hp = s.ehp[i];
        en[i].dying_ms = 0;
    }
    for (i = 0; i < n_it; i++) it[i].taken = s.taken[i];
    count_bugs();
    update_dir();
    return 1;
}

static void store_high_score(void)
{
    SaveData s;
    if (score <= (int)high_score) return;
    high_score = (uint32_t)score;
    if (!save_read(&s)) { memset(&s, 0, sizeof s); }
    s.high_score = high_score;
    save_write(&s);
}

/*============================== rendering =================================*/
static void vfill(int col, int y0, int y1, uint16_t c)
{
    if (y1 > y0)
        fill_rect((uint16_t)(col * COL_W), (uint16_t)(VIEW_Y + y0),
                  COL_W, (uint16_t)(y1 - y0), c);
}

/* Cast one ray per column, draw walls with delta rendering, fill zbuf.    */
static void render_walls(void)
{
    int i;
    for (i = 0; i < NUM_RAYS; i++) {
        float camx = 2.0f * (i + 0.5f) / NUM_RAYS - 1.0f;
        float rdx = dirx + plx * camx, rdy = diry + ply * camx;
        int   mx = (int)px, my = (int)py, stepx, stepy, side = 0, guard;
        float ddx = (rdx == 0.0f) ? 1e30f : fabsf(1.0f / rdx);
        float ddy = (rdy == 0.0f) ? 1e30f : fabsf(1.0f / rdy);
        float sdx, sdy, dist;
        int   h, top, bot, lvl;
        uint8_t t = 1;
        uint16_t c;

        if (rdx < 0) { stepx = -1; sdx = (px - mx) * ddx; }
        else         { stepx =  1; sdx = (mx + 1.0f - px) * ddx; }
        if (rdy < 0) { stepy = -1; sdy = (py - my) * ddy; }
        else         { stepy =  1; sdy = (my + 1.0f - py) * ddy; }

        for (guard = 0; guard < 64; guard++) {         /* DDA grid walk   */
            if (sdx < sdy) { sdx += ddx; mx += stepx; side = 0; }
            else           { sdy += ddy; my += stepy; side = 1; }
            if (mx < 0 || my < 0 || mx >= MAP_W || my >= MAP_H) break;
            if (map[my][mx]) { t = map[my][mx]; break; }
        }
        dist = side ? (sdy - ddy) : (sdx - ddx);        /* perpendicular   */
        if (dist < 0.05f) dist = 0.05f;
        zbuf[i] = dist;

        h   = (int)(VIEW_H / dist);
        top = VIEW_H / 2 - h / 2;  if (top < 0) top = 0;
        bot = VIEW_H / 2 + h / 2;  if (bot > VIEW_H) bot = VIEW_H;

        lvl = side + (dist > 5.0f) + (dist > 9.0f);     /* simple lighting */
        {   /* where on the wall the ray hit (0..1) -> circuit-board detail */
            float wx = side ? (px + dist * rdx) : (py + dist * rdy);
            wx -= floorf(wx);
            c = wall_color(t);
            if (wx < 0.06f || wx > 0.94f)                 c = shade(c, 1);         /* panel seam  */
            else if (t == 1 && wx > 0.46f && wx < 0.54f)  c = RGB(0, 210, 255);    /* glowing trace */
            else if (t == 2 && (fabsf(wx - 0.3f) < 0.04f || fabsf(wx - 0.7f) < 0.04f))
                                                          c = RGB(255, 230, 120);  /* bright bus lines */
            else if (t == 9 && wx > 0.3f && wx < 0.7f)    c = exit_open ? RGB(180, 255, 200) : RGB(255, 120, 120);
            c = shade(c, lvl > 3 ? 3 : lvl);
        }

        if (dirty[i]) {                                 /* full redraw     */
            vfill(i, 0, top, C_CEIL);
            vfill(i, top, bot, c);
            vfill(i, bot, VIEW_H, C_FLOOR);
            dirty[i] = 0;
        } else {                                        /* delta redraw    */
            if (top > ptop[i]) vfill(i, ptop[i], top, C_CEIL);     /* wall shrank */
            if (bot < pbot[i]) vfill(i, bot, pbot[i], C_FLOOR);
            if (c != pcol[i]) {
                vfill(i, top, bot, c);                  /* colour changed  */
            } else {
                if (top < ptop[i]) vfill(i, top, ptop[i], c);      /* wall grew  */
                if (bot > pbot[i]) vfill(i, pbot[i], bot, c);
            }
        }
        ptop[i] = (uint8_t)top; pbot[i] = (uint8_t)bot; pcol[i] = c;
    }
}

/* ---- sprites ---- */
typedef struct { float dist, scr, size; int kind, idx; } Spr;   /* kind 0 enemy, 1 item */
static Spr spr[MAX_EN + MAX_IT];
static int n_spr;

static int project(float ox, float oy, float *tdist, float *scr)
{
    float sx = ox - px, sy = oy - py;
    float inv = 1.0f / (plx * diry - dirx * ply);
    float tx  = inv * (diry * sx - dirx * sy);
    float ty  = inv * (-ply * sx + plx * sy);
    if (ty < 0.25f) return 0;                           /* behind camera   */
    *tdist = ty;
    *scr   = (NUM_RAYS / 2.0f) * (1.0f + tx / ty);      /* column (float)  */
    return 1;
}

/* Build the sprite list, sort far-to-near, and mark the columns covered. */
static void prepare_sprites(void)
{
    int i, j;
    n_spr = 0;
    for (i = 0; i < n_en; i++) {
        Enemy *e = &en[i];
        if (e->hp <= 0 && e->dying_ms <= 0) continue;
        if (project(e->x, e->y, &spr[n_spr].dist, &spr[n_spr].scr)) {
            spr[n_spr].kind = 0; spr[n_spr].idx = i;
            spr[n_spr].size = e->boss ? 1.5f : 0.9f;
            n_spr++;
        }
    }
    for (i = 0; i < n_it; i++) {
        if (it[i].taken) continue;
        if (project(it[i].x, it[i].y, &spr[n_spr].dist, &spr[n_spr].scr)) {
            spr[n_spr].kind = 1; spr[n_spr].idx = i; spr[n_spr].size = 0.5f;
            n_spr++;
        }
    }
    for (i = 1; i < n_spr; i++) {                       /* insertion sort  */
        Spr k = spr[i];
        for (j = i - 1; j >= 0 && spr[j].dist < k.dist; j--) spr[j + 1] = spr[j];
        spr[j + 1] = k;
    }
    memset(spr_now, 0, sizeof spr_now);
    for (i = 0; i < n_spr; i++) {
        float w = (VIEW_H / spr[i].dist) * spr[i].size / COL_W;
        int l = (int)(spr[i].scr - w / 2), r = (int)(spr[i].scr + w / 2);
        if (l < 0) l = 0;
        if (r > NUM_RAYS - 1) r = NUM_RAYS - 1;
        for (j = l; j <= r; j++) spr_now[j] = 1;
    }
    for (i = 0; i < NUM_RAYS; i++)                      /* erase old sprite */
        if (spr_now[i] || spr_last[i]) dirty[i] = 1;
}

static int clampv(int v) { return v < 0 ? 0 : (v > VIEW_H ? VIEW_H : v); }

static void draw_sprites(void)
{
    static const float prof[8] = { 0.35f, 0.7f, 0.9f, 1.0f, 1.0f, 0.9f, 0.7f, 0.35f };
    int s, c;
    for (s = 0; s < n_spr; s++) {
        Spr *p = &spr[s];
        float hgt = VIEW_H / p->dist;                   /* full wall height */
        float w   = hgt * p->size / COL_W;              /* width in columns */
        float left = p->scr - w / 2;
        int   l = (int)left, r = (int)(p->scr + w / 2);
        if (l < 0) l = 0;
        if (r > NUM_RAYS - 1) r = NUM_RAYS - 1;

        for (c = l; c <= r; c++) {
            float u = (c + 0.5f - left) / w;            /* 0..1 across     */
            if (u < 0 || u >= 1 || p->dist >= zbuf[c]) continue;   /* hidden */

            if (p->kind == 0) {                         /* ---- a BUG ---- */
                Enemy *e = &en[p->idx];
                float hb = hgt * p->size * 0.6f;        /* body height     */
                int   cy = VIEW_H / 2 + (int)(hgt * 0.5f - hb * 0.55f);  /* on floor */
                float f  = prof[(int)(u * 8)];
                uint16_t body = e->boss ? RGB(230, 40, 40) : RGB(60, 220, 70);
                uint16_t eye  = e->boss ? Yellow : Red;
                if (e->hp <= 0) body = RGB(120, 120, 120);       /* dying   */
                else if (e->hurt_ms > 0) body = White;           /* hit     */
                /* legs */
                if ((u > 0.12f && u < 0.2f) || (u > 0.46f && u < 0.54f) || (u > 0.8f && u < 0.88f))
                    vfill(c, clampv(cy), clampv(cy + (int)(hb * 0.55f)), RGB(20, 60, 20));
                /* body (rounded by the profile table) */
                vfill(c, clampv(cy - (int)(hb * f / 2)), clampv(cy + (int)(hb * f / 2)), body);
                /* glowing eyes */
                if (e->hp > 0 && ((u > 0.24f && u < 0.4f) || (u > 0.6f && u < 0.76f)))
                    vfill(c, clampv(cy - (int)(hb * 0.25f)), clampv(cy - (int)(hb * 0.08f)), eye);
            } else {                                    /* ---- an ITEM --- */
                Item *t = &it[p->idx];
                int y0 = VIEW_H / 2 + (int)(hgt * 0.22f);
                int y1 = VIEW_H / 2 + (int)(hgt * 0.48f);
                if (t->health) {
                    int band0 = (y0 + y1) / 2 - (int)(hgt * 0.04f);
                    int band1 = (y0 + y1) / 2 + (int)(hgt * 0.04f);
                    if (u > 0.4f && u < 0.6f) vfill(c, clampv(y0), clampv(y1), Red);
                    else {
                        vfill(c, clampv(y0), clampv(y1), White);
                        vfill(c, clampv(band0), clampv(band1), Red);
                    }
                } else {
                    vfill(c, clampv(y0), clampv(y1), RGB(230, 190, 30));
                    if (u > 0.3f && u < 0.7f)
                        vfill(c, clampv(y0), clampv(y0 + (int)(hgt * 0.06f)), RGB(120, 90, 10));
                }
            }
        }
    }
    memcpy(spr_last, spr_now, sizeof spr_last);
}

/* Gun at the bottom centre + crosshair. Recoil pushes the gun down. */
#define GUN_X0  144
#define GUN_W   32
static void draw_gun(void)
{
    int dy = (recoil_ms > 0) ? 6 : 0;
    int base = VIEW_Y + VIEW_H;
    int c0 = GUN_X0 / COL_W, c1 = (GUN_X0 + GUN_W) / COL_W, c;

    gun_state = (recoil_ms > 0);
    if (gun_state != gun_last)                          /* gun moved: clean */
        for (c = c0 - 1; c <= c1; c++) dirty[c] = 1;
    gun_last = gun_state;

    if (recoil_ms > 0)                                  /* muzzle flash    */
        fill_rect(GUN_X0 + 10, (uint16_t)(base - 40 + dy), 12, 10, Yellow);
    fill_rect(GUN_X0 + 12, (uint16_t)(base - 30 + dy), 8, 18, RGB(150, 150, 160));   /* barrel */
    fill_rect(GUN_X0 + 4,  (uint16_t)(base - 14 + dy), 24, (uint16_t)(14 - dy), RGB(70, 70, 80)); /* body */
    fill_rect(GUN_X0 + 14, (uint16_t)(base - 30 + dy), 4, 3, RGB(0, 230, 255));        /* sight  */

    /* crosshair */
    fill_rect(156, VIEW_Y + VIEW_H / 2 - 1, 9, 2, White);
    fill_rect(159, VIEW_Y + VIEW_H / 2 - 4, 2, 8, White);
}

static void draw_hud(void)
{
    char t[40], a[40], b[40];
    uint16_t bg8 = (hurt_ms > 0) ? Red : C_HUD;

    sprintf(t, "%-12s BUGS:%d ", LEVEL_NAME[level], bugs_left);
    sprintf(a, " HP:%-3d     AMMO:%-2d ", hp < 0 ? 0 : hp, ammo);
    if (msg_ms > 0) sprintf(b, "%-20s", msg);
    else            sprintf(b, " SCORE:%-6d       ", score);
    t[20] = a[20] = b[20] = '\0';

    if (strcmp(t, hud_top)) { draw_text(0, 0, FONT_BIG, exit_open ? Green : Yellow, C_HUD, t); strcpy(hud_top, t); }
    if (strcmp(a, hud_l8) || bg8 != hud_l8_bg) {
        draw_text(8, 0, FONT_BIG, hp > 30 ? White : Red, bg8, a);
        strcpy(hud_l8, a); hud_l8_bg = bg8;
    }
    if (strcmp(b, hud_l9)) { draw_text(9, 0, FONT_BIG, msg_ms > 0 ? Cyan : White, C_HUD, b); strcpy(hud_l9, b); }
}

static void render(void)
{
    prepare_sprites();
    render_walls();
    draw_sprites();
    draw_gun();
    draw_hud();
}

/*============================== gameplay ==================================*/
static int blocked(float x, float y)
{
    uint8_t v;
    if (x < 0 || y < 0 || x >= MAP_W || y >= MAP_H) return 1;
    v = map[(int)y][(int)x];
    if (v == 9 && exit_open) level_done = 1;            /* walked into exit */
    return v != 0;
}

static void try_move(float nx, float ny)
{
    const float m = 0.22f;                              /* body radius      */
    if (!blocked(nx + (nx > px ? m : -m), py)) px = nx;
    if (!blocked(px, ny + (ny > py ? m : -m))) py = ny;
}

static void shoot(void)
{
    int i, best = -1;
    float bestd = 1e9f, d, scr;

    if (ammo <= 0) { set_msg("  OUT OF AMMO!"); return; }
    ammo--;
    recoil_ms = 90;
    LED_Out(0xFF);

    for (i = 0; i < n_en; i++) {
        Enemy *e = &en[i];
        float half;
        if (e->hp <= 0) continue;
        if (!project(e->x, e->y, &d, &scr)) continue;
        half = ((VIEW_H / d) * (e->boss ? 1.5f : 0.9f) / COL_W) / 2 + 0.5f;
        if (fabsf(scr - NUM_RAYS / 2.0f) <= half && d < zbuf[NUM_RAYS / 2] && d < bestd) {
            bestd = d; best = i;
        }
    }
    if (best >= 0) {
        Enemy *e = &en[best];
        e->hp--;
        e->hurt_ms = 120;
        if (e->hp <= 0) {
            e->dying_ms = 300;
            score += e->boss ? 1000 : 100;
            count_bugs();
            if (e->boss)            set_msg(" MEGABUG DESTROYED!");
            else if (bugs_left > 0) set_msg("    BUG SQUASHED!");
            if (bugs_left == 0) set_msg(" FIREWALL DOWN! EXIT");
        }
    }
}

static void update(uint32_t dt, uint32_t held)
{
    float rot = 0.0026f * dt, mv = 0.0028f * dt;
    int i;

    if (held & KBD_LEFT)  { ang -= rot; update_dir(); }
    if (held & KBD_RIGHT) { ang += rot; update_dir(); }
    if (held & KBD_UP)    try_move(px + dirx * mv,        py + diry * mv);
    if (held & KBD_DOWN)  try_move(px - dirx * mv * 0.7f, py - diry * mv * 0.7f);

    /* pickups */
    for (i = 0; i < n_it; i++) {
        Item *t = &it[i];
        float dx = t->x - px, dy = t->y - py;
        if (t->taken || dx * dx + dy * dy > 0.3f) continue;
        if (t->health) {
            if (hp >= 100) continue;                    /* leave it for later */
            hp += 30; if (hp > 100) hp = 100;
            set_msg("  +30 HEALTH");
        } else {
            ammo += 12; if (ammo > 99) ammo = 99;
            set_msg("  +12 AMMO");
        }
        t->taken = 1;
        score += 10;
    }

    /* enemies */
    for (i = 0; i < n_en; i++) {
        Enemy *e = &en[i];
        float dx = px - e->x, dy = py - e->y, d = sqrtf(dx * dx + dy * dy);
        if (e->hurt_ms > 0) e->hurt_ms -= (int16_t)dt;
        if (e->cool_ms > 0) e->cool_ms -= (int16_t)dt;
        if (e->hp <= 0) { if (e->dying_ms > 0) e->dying_ms -= (int16_t)dt; continue; }

        if (d < 9.0f && d > 0.65f) {                    /* chase the player */
            float sp = (e->boss ? 0.0011f : 0.0016f) * dt;
            float nx = e->x + dx / d * sp, ny = e->y + dy / d * sp;
            if (!map[(int)e->y][(int)nx]) e->x = nx;
            if (!map[(int)ny][(int)e->x]) e->y = ny;
        }
        if (d < 0.9f && e->cool_ms <= 0) {              /* bite!            */
            hp -= e->boss ? 20 : 8;
            e->cool_ms = 750;
            hurt_ms = 180;
            LED_Out(0xAA);
        }
    }

    if (msg_ms > 0)    msg_ms -= dt;
    if (hurt_ms > 0)   hurt_ms -= dt;
    if (recoil_ms > 0) { recoil_ms -= dt; if (recoil_ms <= 0) LED_Out(0); }
}

/*============================== screens ===================================*/
/* small menu used by the title, pause and game-over screens */
static int pick(const char *items[], int n, int line0, uint16_t bg)
{
    int sel = 0, i;
    uint32_t k;
    for (;;) {
        for (i = 0; i < n; i++) {
            char buf[40];
            sprintf(buf, "   %-17s", items[i]);
            buf[20] = '\0';
            if (i == sel) draw_text(line0 + i, 0, FONT_BIG, Black, Green, buf);
            else          draw_text(line0 + i, 0, FONT_BIG, Green, bg, buf);
        }
        k = joy_wait();
        if (k & KBD_UP)   sel = (sel + n - 1) % n;
        if (k & KBD_DOWN) sel = (sel + 1) % n;
        if (k & (KBD_SELECT | KBD_RIGHT)) return sel;
    }
}

static void wait_any(void)
{
    delay_ms(600);
    joy_pressed();
    joy_wait();
}

static void show_map(void)
{
    int x, y, i;
    const int cs = 10, ox = 80, oy = 32;
    GLCD_Clear(Black);
    draw_text(0, 0, FONT_BIG, Cyan, Black, "  SECTOR MAP        ");
    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++)
            if (map[y][x])
                fill_rect((uint16_t)(ox + x * cs), (uint16_t)(oy + y * cs), cs, cs,
                          shade(wall_color(map[y][x]), 1));
    for (i = 0; i < n_it; i++)
        if (!it[i].taken)
            fill_rect((uint16_t)(ox + it[i].x * cs - 2), (uint16_t)(oy + it[i].y * cs - 2), 4, 4,
                      it[i].health ? White : Yellow);
    for (i = 0; i < n_en; i++)
        if (en[i].hp > 0)
            fill_rect((uint16_t)(ox + en[i].x * cs - 3), (uint16_t)(oy + en[i].y * cs - 3), 6, 6,
                      en[i].boss ? Red : Green);
    fill_rect((uint16_t)(ox + px * cs - 3), (uint16_t)(oy + py * cs - 3), 6, 6, Cyan);
    fill_rect((uint16_t)(ox + (px + dirx * 0.6f) * cs - 1), (uint16_t)(oy + (py + diry * 0.6f) * cs - 1), 3, 3, White);
    draw_text(29, 1, FONT_SMALL, LightGrey, Black, "You = cyan   Bugs = green/red   any key: back");
    wait_any();
}

/* returns 0 = resume, 1 = quit */
static int pause_menu(void)
{
    static const char *items[] = { "RESUME", "SAVE GAME", "LOAD GAME", "SECTOR MAP", "QUIT TO MENU" };
    for (;;) {
        int c;
        GLCD_Clear(Black);
        draw_text(1, 0, FONT_BIG, Yellow, Black, "      PAUSED        ");
        c = pick(items, 5, 3, Black);
        if (c == 0) break;
        if (c == 1) {
            draw_text(9, 0, FONT_BIG, Cyan, Black, " Writing to flash...");
            draw_text(9, 0, FONT_BIG, Cyan, Black,
                      do_save() ? "  GAME SAVED!       " : "  SAVE FAILED       ");
            delay_ms(900);
        }
        if (c == 2) {
            if (do_load()) { set_msg("   GAME LOADED"); break; }
            draw_text(9, 0, FONT_BIG, Red, Black, "  NO SAVED GAME     ");
            delay_ms(900);
        }
        if (c == 3) show_map();
        if (c == 4) return 1;
    }
    GLCD_Clear(Black);
    invalidate_view();
    return 0;
}

static void level_intro(void)
{
    char b[40];
    GLCD_Clear(Black);
    sprintf(b, "    SECTOR %d of %d   ", level + 1, NUM_LEVELS);
    draw_text(3, 0, FONT_BIG, Cyan, Black, b);
    sprintf(b, "   %-17s", LEVEL_NAME[level]);
    draw_text(5, 0, FONT_BIG, Yellow, Black, b);
    if (level == NUM_LEVELS - 1)
        draw_text(18, 3, FONT_SMALL, Red, Black, "WARNING: MEGABUG DETECTED IN THE KERNEL");
    draw_text(20, 3, FONT_SMALL, LightGrey, Black, "Squash every bug to drop the firewall,");
    draw_text(21, 3, FONT_SMALL, LightGrey, Black, "then reach the exit door.");
    delay_ms(1800);
    GLCD_Clear(Black);
    invalidate_view();
}

/* returns 1 = start playing, 0 = back to Game Center */
static int title_screen(void)
{
    static const char *menu_new[]  = { "NEW GAME", "BACK" };
    static const char *menu_both[] = { "CONTINUE", "NEW GAME", "BACK" };
    SaveData s;
    int has_save, c;
    char b[54];

    has_save = save_read(&s) && s.has_game;
    high_score = save_read(&s) ? s.high_score : 0;

    GLCD_Clear(Black);
    fill_rect(0, 0, 320, 4, Green);
    draw_text(1, 0, FONT_BIG, Green, Black, "    BUGHUNT  3D     ");
    draw_text(7, 2, FONT_SMALL, Cyan, Black, "Something is crawling inside the CPU...");
    draw_text(9, 2, FONT_SMALL, LightGrey, Black, "You are Antivirus Unit A-718. Bugs have");
    draw_text(10, 2, FONT_SMALL, LightGrey, Black, "infested the LPC1768. Clean 3 sectors and");
    draw_text(11, 2, FONT_SMALL, LightGrey, Black, "destroy the MEGABUG hiding in the kernel.");
    sprintf(b, "HIGH SCORE: %lu", (unsigned long)high_score);
    draw_text(13, 2, FONT_SMALL, Yellow, Black, b);
    draw_text(27, 1, FONT_SMALL, LightGrey, Black, "UP/DOWN move  LEFT/RIGHT turn  SELECT fire");
    draw_text(28, 1, FONT_SMALL, LightGrey, Black, "INT0 button: pause / save / load / map");
    fill_rect(0, 236, 320, 4, Green);

    if (has_save) {
        c = pick(menu_both, 3, 5, Black);
        if (c == 0) return do_load() ? 1 : 0;
        if (c == 2) return 0;
    } else {
        c = pick(menu_new, 2, 5, Black);
        if (c == 1) return 0;
    }
    hp = 100; ammo = 30; score = 0;
    load_level(0);
    return 1;
}

static void end_screen(int won)
{
    char b[40];
    store_high_score();
    GLCD_Clear(won ? RGB(0, 40, 0) : RGB(60, 0, 0));
    draw_text(2, 0, FONT_BIG, won ? Green : Red, won ? RGB(0, 40, 0) : RGB(60, 0, 0),
              won ? "   SYSTEM  CLEAN!   " : "   SYSTEM  CRASH    ");
    draw_text(4, 0, FONT_BIG, White, won ? RGB(0, 40, 0) : RGB(60, 0, 0),
              won ? " The chip is safe.  " : " The bugs got you.  ");
    sprintf(b, "  SCORE: %-10d ", score);
    draw_text(6, 0, FONT_BIG, Yellow, won ? RGB(0, 40, 0) : RGB(60, 0, 0), b);
    sprintf(b, "  BEST : %-10lu ", (unsigned long)high_score);
    draw_text(7, 0, FONT_BIG, Yellow, won ? RGB(0, 40, 0) : RGB(60, 0, 0), b);
    draw_text(29, 1, FONT_SMALL, LightGrey, won ? RGB(0, 40, 0) : RGB(60, 0, 0), "any key: continue");
    LED_Out(won ? 0xFF : 0x00);
    wait_any();
    LED_Out(0);
}

/*============================== main loop =================================*/
void bughunt_run(void)
{
    uint32_t last, now, dt, held, pressed;

    if (!title_screen()) return;

    while (1) {
        level_intro();
        last = millis();
        memset(spr_last, 0, sizeof spr_last);
        gun_last = -1;

        while (!level_done) {
            now = millis();
            dt  = now - last;
            if (dt > 80) dt = 80;                       /* avoid big jumps  */
            last = now;

            held = joy_held();
            pressed = joy_pressed();
            if (int0_pressed()) {
                if (pause_menu()) return;
                last = millis();
                continue;
            }
            if (pressed & KBD_SELECT) shoot();
            update(dt, held);
            render();

            if (hp <= 0) {                              /* game over        */
                static const char *opts[] = { "LOAD SAVED GAME", "QUIT TO MENU" };
                end_screen(0);
                GLCD_Clear(Black);
                draw_text(1, 0, FONT_BIG, Red, Black, "     GAME OVER      ");
                if (pick(opts, 2, 4, Black) == 0 && do_load()) {
                    GLCD_Clear(Black);
                    invalidate_view();
                    last = millis();
                    continue;
                }
                return;
            }
            while (millis() - now < 33) { }             /* ~30 fps cap      */
        }

        /* sector cleared */
        score += hp * 5;                                /* health bonus     */
        if (level + 1 >= NUM_LEVELS) { end_screen(1); return; }
        load_level(level + 1);
        set_msg("  SECTOR CLEARED!");
    }
}
