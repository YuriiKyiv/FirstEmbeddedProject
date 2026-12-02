#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "ssd1306.h"

/*
 * The animated playfield of the main screen: a little robot walking through
 * weather that mirrors the sensor readings. Everything is drawn from the
 * frame counter, so the caller just passes it in on every redraw.
 */

/* Rows of the screen the scene occupies. */
#define SCENE_TOP    26
#define SCENE_BOTTOM 53

typedef struct {
    bool night;     /* moon and stars instead of the sun */
    bool rain;
    bool snow;
    uint8_t clouds; /* how many drift across the sky */
    bool walking;   /* false: the robot stands still under a "!" */
} scene_weather_t;

void scene_draw(ssd1306_t *d, const scene_weather_t *weather, uint32_t frame);

/** Make the robot hop and a "+1" float up; call when a record is logged. */
void scene_jump(uint32_t frame);

/* Building blocks, reused by the title screen. */
void scene_draw_robot(ssd1306_t *d, int x, int y, uint32_t frame);
void scene_draw_sun(ssd1306_t *d, int x, int y, uint32_t frame);
/** Brick strip 5 rows high with its top edge at `y`, shifted left by `scroll`. */
void scene_draw_ground(ssd1306_t *d, int y, uint32_t scroll);

#define SCENE_ROBOT_W 11
#define SCENE_ROBOT_H 13
