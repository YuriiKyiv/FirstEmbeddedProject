#include "scene.h"

#define ROWS(a)         ((int)(sizeof(a) / sizeof((a)[0])))
#define ART(d, x, y, a) ssd1306_art(d, x, y, a, ROWS(a))

/* ----------------------------------------------------------------- sprites */

/*
 * One character per pixel, see ssd1306_art():
 *   '#' white   '%' light grey   ':' mid grey   ',' dark grey   '_' black
 *   '.' transparent
 * The greys are dithered. '_' keeps the background from showing through the
 * inside of a sprite.
 */

static const char *const ROBOT_WALK_A[SCENE_ROBOT_H] = {
    ".....#.....",
    ".....#.....",
    "..#######..",
    "..#_____#..",
    "..#_#_#_#..",
    "..#_____#..",
    "..#######..",
    "...#####...",
    ".#_#####_#.",
    ".#_#####_#.",
    "...#####...",
    "...#___#...",
    "..##___##..",
};

static const char *const ROBOT_WALK_B[SCENE_ROBOT_H] = {
    ".....#.....",
    ".....#.....",
    "..#######..",
    "..#_____#..",
    "..#_#_#_#..",
    "..#_____#..",
    "..#######..",
    "...#####...",
    ".#_#####...",
    ".#_#####_#.",
    "...#####_#.",
    "....#_#....",
    "...##_##...",
};

static const char *const ROBOT_JUMP[SCENE_ROBOT_H] = {
    ".....#.....",
    ".....#.....",
    "..#######..",
    "..#_____#..",
    "..#_#_#_#..",
    "..#_____#..",
    "..#######..",
    ".#_#####_#.",
    ".#_#####_#.",
    "...#####...",
    "...#####...",
    "..##___##..",
    "...........",
};

static const char *const SUN_A[] = {
    ".....#.....",
    ".#...#...#.",
    "..#.....#..",
    "....###....",
    "...#####...",
    "##.#####.##",
    "...#####...",
    "....###....",
    "..#.....#..",
    ".#...#...#.",
    ".....#.....",
};

static const char *const SUN_B[] = {
    "...........",
    ".....#.....",
    "..#.....#..",
    "....###....",
    "...#####...",
    ".#.#####.#.",
    "...#####...",
    "....###....",
    "..#.....#..",
    ".....#.....",
    "...........",
};

/* A lit crescent, with the rest of the disc in dark grey. */
static const char *const MOON[] = {
    "..###,..",
    ".###,,,.",
    "###,,,,,",
    "##,,,,,,",
    "##,,,,,,",
    "###,,,,,",
    ".###,,,.",
    "..###,..",
};

/* White on top, shaded underneath. */
static const char *const CLOUD[] = {
    "....###.........",
    "...#####..###...",
    ".##############.",
    "################",
    "##%%%%%%%%%%%%##",
    ".#::::::::::::#.",
};
#define CLOUD_W 16

static const char *const TREE[] = {
    "...###...",
    "..#%%%#..",
    ".#%%%%%#.",
    ".#%%%%%#.",
    "#%%%%%%%#",
    "#%%%%%%%#",
    ".#%%%%%#.",
    "..#####..",
    "....#....",
    "....#....",
    "....#....",
};

static const char *const BUSH[] = {
    "...##.....",
    ".##%%##.#.",
    "#%%%%%%#%#",
    "#%%%%%%%%#",
    "##########",
};

/* ------------------------------------------------------------------ layout */

#define GROUND_Y (SCENE_BOTTOM - 4) /* top edge of the brick strip */
#define ROBOT_X  24
#define SUN_X    114

/* Scenery repeats along the road with this period. */
#define WORLD_LOOP 192

/* Dither levels (out of 16) of the two ranges of hills behind the road. */
#define FAR_HILLS_LEVEL  4
#define NEAR_HILLS_LEVEL 8
#define SNOW_LINE        9 /* far peaks are white from this height up */

#define JUMP_FRAMES   10
#define BONUS_FRAMES  14 /* how long the "+1" stays up */
#define WALK_STEP     3  /* frames per leg swap */
#define EYE_ROW       4

static uint32_t s_distance;   /* pixels walked: scrolls ground and scenery */
static uint32_t s_last_frame; /* frame the scene was last advanced on */
static uint32_t s_jump_frame;
static bool s_jumping;

void scene_jump(uint32_t frame)
{
    s_jump_frame = frame;
    s_jumping = true;
}

/* With a black rim, for sprites that pass in front of something. */
#define OUTLINED(d, x, y, a) ssd1306_art_outlined(d, x, y, a, ROWS(a))

void scene_draw_sun(ssd1306_t *d, int x, int y, uint32_t frame)
{
    if ((frame / 8) % 2 == 0) {
        ART(d, x, y, SUN_A);
    } else {
        ART(d, x, y, SUN_B);
    }
}

void scene_draw_robot(ssd1306_t *d, int x, int y, uint32_t frame)
{
    if ((frame / WALK_STEP) % 2 == 0) {
        OUTLINED(d, x, y, ROBOT_WALK_A);
    } else {
        OUTLINED(d, x, y, ROBOT_WALK_B);
    }
}

void scene_draw_ground(ssd1306_t *d, int y, uint32_t scroll)
{
    ssd1306_hline(d, 0, y, SSD1306_WIDTH);
    /* Two courses of bricks, the lower one offset by half a brick. */
    for (int x = 0; x < SSD1306_WIDTH; x++) {
        uint32_t wx = (uint32_t)x + scroll;
        if (wx % 8 == 0) {
            ssd1306_pixel(d, x, y + 1, true);
            ssd1306_pixel(d, x, y + 2, true);
        }
        if (wx % 8 == 4) {
            ssd1306_pixel(d, x, y + 3, true);
            ssd1306_pixel(d, x, y + 4, true);
        }
    }
}

static void draw_sky(ssd1306_t *d, const scene_weather_t *w, uint32_t frame)
{
    static const uint8_t stars[][2] = {{8, 28}, {30, 33}, {52, 27}, {70, 31}, {90, 28}, {104, 34}};

    if (w->night) {
        ART(d, SUN_X + 2, SCENE_TOP + 1, MOON);
        for (uint32_t i = 0; i < (uint32_t)ROWS(stars); i++) {
            if ((frame / 6 + i * 3) % 5 != 0) { /* each one winks out in turn */
                ssd1306_pixel(d, stars[i][0], stars[i][1], true);
            }
        }
    } else {
        scene_draw_sun(d, SUN_X, SCENE_TOP, frame);
    }

    /* Clouds drift right to left at different speeds and wrap around; they
       pass in front of the sun, the moon and each other. */
    for (uint32_t i = 0; i < w->clouds; i++) {
        uint32_t span = SSD1306_WIDTH + 3 * CLOUD_W;
        int x = SSD1306_WIDTH + CLOUD_W - (int)((frame / (4 + 2 * i) + i * 67) % span);
        OUTLINED(d, x, SCENE_TOP + 1 + (int)(i % 2) * 4, CLOUD);
    }
}

/* Height of a row of peaks at position x along it: a triangle wave. */
static int ridge(uint32_t x, int period, int peak)
{
    int half = period / 2;
    int from_peak = (int)(x % (uint32_t)period) - half;
    if (from_peak < 0) {
        from_peak = -from_peak;
    }
    return peak - from_peak * peak / half;
}

/*
 * Two ranges of hills in different greys, scrolling slower than the road:
 * the nearer range at half its speed, the far one at a quarter. That
 * parallax is what gives the flat picture its depth.
 */
static void draw_hills(ssd1306_t *d)
{
    for (int x = 0; x < SSD1306_WIDTH; x++) {
        uint32_t far_x = (uint32_t)x + s_distance / 4;
        uint32_t near_x = (uint32_t)x + s_distance / 2;

        int far = ridge(far_x, 72, 12);
        int far_minor = ridge(far_x + 30, 44, 7);
        if (far_minor > far) {
            far = far_minor;
        }
        int near = ridge(near_x, 52, 6);

        for (int h = 0; h < far || h < near; h++) { /* h: height above the road */
            int y = GROUND_Y - 1 - h;
            bool lit = h < near        ? ssd1306_dither_at(x, y, NEAR_HILLS_LEVEL)
                       : h >= SNOW_LINE ? true
                                        : ssd1306_dither_at(x, y, FAR_HILLS_LEVEL);
            ssd1306_pixel(d, x, y, lit);
        }
    }
}

static void draw_scenery(ssd1306_t *d)
{
    /* Position along the road -> position on screen, entering from the right. */
    int tree_x = (int)((60 + WORLD_LOOP - s_distance % WORLD_LOOP) % WORLD_LOOP) - 20;
    int bush_x = (int)((150 + WORLD_LOOP - s_distance % WORLD_LOOP) % WORLD_LOOP) - 20;
    OUTLINED(d, tree_x, GROUND_Y - ROWS(TREE), TREE);
    OUTLINED(d, bush_x, GROUND_Y - ROWS(BUSH), BUSH);
}

static void draw_hero(ssd1306_t *d, const scene_weather_t *w, uint32_t frame)
{
    /* Height above the ground on each frame of a hop. */
    static const uint8_t arc[JUMP_FRAMES] = {3, 5, 7, 8, 9, 9, 8, 7, 5, 3};

    uint32_t since_jump = frame - s_jump_frame;
    if (s_jumping && since_jump >= BONUS_FRAMES) {
        s_jumping = false;
    }
    bool airborne = s_jumping && since_jump < JUMP_FRAMES;
    int y = GROUND_Y - SCENE_ROBOT_H - (airborne ? arc[since_jump] : 0);

    if (airborne) {
        OUTLINED(d, ROBOT_X, y, ROBOT_JUMP);
    } else if (w->walking) {
        scene_draw_robot(d, ROBOT_X, y, s_distance);
    } else {
        OUTLINED(d, ROBOT_X, y, ROBOT_WALK_A);
        if ((frame / 6) % 2 == 0) {
            /* On a black patch, so nothing drifting behind can hide it. */
            ssd1306_fill_rect(d, ROBOT_X + 2, y - 10, SSD1306_CHAR_W + 1, SSD1306_CHAR_H + 1, false);
            ssd1306_text(d, ROBOT_X + 3, y - 9, "!", 1);
        }
    }
    if (frame % 60 < 3) { /* blink */
        ssd1306_pixel(d, ROBOT_X + 4, y + EYE_ROW, false);
        ssd1306_pixel(d, ROBOT_X + 6, y + EYE_ROW, false);
    }

    if (s_jumping) {
        int bonus_y = GROUND_Y - SCENE_ROBOT_H - (int)since_jump;
        if (bonus_y < SCENE_TOP + 1) { /* its black patch starts a row higher */
            bonus_y = SCENE_TOP + 1;
        }
        int bonus_x = ROBOT_X + SCENE_ROBOT_W + 3;
        ssd1306_fill_rect(d, bonus_x - 1, bonus_y - 1, 2 * SSD1306_CHAR_W + 1, SSD1306_CHAR_H + 1, false);
        ssd1306_text(d, bonus_x, bonus_y, "+1", 1);
    }
}

static void draw_precipitation(ssd1306_t *d, const scene_weather_t *w, uint32_t frame)
{
    const uint32_t height = GROUND_Y - SCENE_TOP - 1;
    if (w->rain) { /* streaks slanting to the left */
        for (uint32_t i = 0; i < 12; i++) {
            int x = (int)((i * 37 + SSD1306_WIDTH - frame % SSD1306_WIDTH) % SSD1306_WIDTH);
            int y = SCENE_TOP + (int)((i * 13 + frame * 3) % height);
            ssd1306_pixel(d, x, y, true);
            ssd1306_pixel(d, x, y + 1, true);
        }
    }
    if (w->snow) { /* slow flakes that sway sideways */
        for (uint32_t i = 0; i < 10; i++) {
            int x = (int)((i * 29 + (frame / 6 + i) % 3) % SSD1306_WIDTH);
            int y = SCENE_TOP + (int)((i * 9 + frame / 2) % height);
            ssd1306_pixel(d, x, y, true);
        }
    }
}

void scene_draw(ssd1306_t *d, const scene_weather_t *w, uint32_t frame)
{
    /* One step per frame drawn. Frames spent on other screens do not count,
       so the road is where it was when the main screen comes back. */
    if (frame != s_last_frame) {
        if (w->walking) {
            s_distance++;
        }
        s_last_frame = frame;
    }

    /* Back to front. */
    draw_hills(d);
    draw_sky(d, w, frame);
    draw_scenery(d);
    scene_draw_ground(d, GROUND_Y, s_distance);
    draw_hero(d, w, frame);
    draw_precipitation(d, w, frame);
}
