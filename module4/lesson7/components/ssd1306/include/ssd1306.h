#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "i2c_bus.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SSD1306_I2C_ADDR 0x3C
#define SSD1306_WIDTH    128
#define SSD1306_HEIGHT   64

/** Character cell of the built-in 5x7 font at scale 1. */
#define SSD1306_CHAR_W 6
#define SSD1306_CHAR_H 8

/**
 * Display instance. Must be zero-initialised (e.g. static storage) before the
 * first ssd1306_init().
 */
typedef struct {
    i2c_dev_t i2c;
    /* I2C control byte followed by the frame buffer, sent in one transfer. */
    uint8_t buf[1 + SSD1306_WIDTH * SSD1306_HEIGHT / 8];
} ssd1306_t;

/**
 * Probe and configure the panel, then blank it. May be called again to
 * recover a display that was unplugged.
 */
esp_err_t ssd1306_init(ssd1306_t *d, uint8_t addr);

/* Drawing works on the frame buffer only; nothing is shown until flush. */
void ssd1306_clear(ssd1306_t *d);
void ssd1306_pixel(ssd1306_t *d, int x, int y, bool on);
void ssd1306_hline(ssd1306_t *d, int x, int y, int w);
void ssd1306_invert_rect(ssd1306_t *d, int x, int y, int w, int h);
void ssd1306_fill_rect(ssd1306_t *d, int x, int y, int w, int h, bool on);
/** One-pixel outline of a rectangle. */
void ssd1306_rect(ssd1306_t *d, int x, int y, int w, int h);

/*
 * Ordered dithering fakes shades of grey on this 1-bit panel: of every 16
 * pixels, `level` are lit (0 = black ... 16 = white), laid out by a 4x4 Bayer
 * matrix. The pattern is fixed to the screen, not to what is drawn, so a
 * shaded shape can move without its texture shimmering.
 */

/** Whether the pixel at (x, y) is lit in a shade of the given level. */
bool ssd1306_dither_at(int x, int y, int level);

/**
 * Darken part of the image to a shade: lit pixels survive only where the
 * pattern of that level is lit. Level 16 changes nothing, 0 blanks the area.
 */
void ssd1306_fade_rect(ssd1306_t *d, int x, int y, int w, int h, int level);

/**
 * Draw a sprite written as text, one string per row. Each character is one
 * pixel:
 *   '#' white   '%' light grey   ':' mid grey   ',' dark grey   '_' black
 * and anything else is transparent. Greys are dithered.
 */
void ssd1306_art(ssd1306_t *d, int x, int y, const char *const *rows, int row_count);

/** Blacken every non-transparent pixel of a sprite: its silhouette. */
void ssd1306_art_erase(ssd1306_t *d, int x, int y, const char *const *rows, int row_count);

/**
 * Draw a sprite with a one-pixel black rim, so that it stands out in front
 * of whatever is behind it instead of merging with it.
 */
void ssd1306_art_outlined(ssd1306_t *d, int x, int y, const char *const *rows, int row_count);

/** Draw ASCII text with its top-left corner at (x, y); scale >= 1. */
void ssd1306_text(ssd1306_t *d, int x, int y, const char *s, int scale);

/** Send the frame buffer to the panel. */
esp_err_t ssd1306_flush(ssd1306_t *d);

#ifdef __cplusplus
}
#endif
