#include "ssd1306.h"

#include <string.h>
#include "ssd1306_font.h"

#define CTRL_CMD  0x00 /* following bytes are commands */
#define CTRL_DATA 0x40 /* following bytes are display RAM */

#define FB(d) (&(d)->buf[1])

static const uint8_t s_init_seq[] = {
    CTRL_CMD,
    0xAE,       /* display off */
    0xD5, 0x80, /* clock divide ratio / oscillator */
    0xA8, 0x3F, /* multiplex ratio: 64 rows */
    0xD3, 0x00, /* display offset */
    0x40,       /* start line 0 */
    0x8D, 0x14, /* charge pump on */
    0x20, 0x00, /* horizontal addressing mode */
    0xA1,       /* segment remap: column 127 -> SEG0 */
    0xC8,       /* COM scan direction: remapped */
    0xDA, 0x12, /* COM pins for 128x64 */
    0x81, 0xCF, /* contrast */
    0xD9, 0xF1, /* pre-charge period */
    0xDB, 0x40, /* VCOMH deselect level */
    0xA4,       /* output follows RAM */
    0xA6,       /* normal (not inverted) */
    0x2E,       /* scrolling off */
    0xAF,       /* display on */
};

esp_err_t ssd1306_init(ssd1306_t *d, uint8_t addr)
{
    esp_err_t err;
    if (!d->i2c) {
        err = i2c_bus_add_device(addr, 0, &d->i2c);
        if (err != ESP_OK) {
            return err;
        }
    }
    err = i2c_bus_probe(addr);
    if (err != ESP_OK) {
        return err;
    }
    err = i2c_bus_write(d->i2c, s_init_seq, sizeof(s_init_seq));
    if (err != ESP_OK) {
        return err;
    }
    ssd1306_clear(d);
    return ssd1306_flush(d);
}

void ssd1306_clear(ssd1306_t *d)
{
    memset(FB(d), 0, sizeof(d->buf) - 1);
}

void ssd1306_pixel(ssd1306_t *d, int x, int y, bool on)
{
    if (x < 0 || x >= SSD1306_WIDTH || y < 0 || y >= SSD1306_HEIGHT) {
        return;
    }
    uint8_t *p = &FB(d)[x + (y / 8) * SSD1306_WIDTH];
    uint8_t mask = (uint8_t)(1u << (y & 7));
    if (on) {
        *p |= mask;
    } else {
        *p &= (uint8_t)~mask;
    }
}

void ssd1306_hline(ssd1306_t *d, int x, int y, int w)
{
    for (int i = 0; i < w; i++) {
        ssd1306_pixel(d, x + i, y, true);
    }
}

void ssd1306_invert_rect(ssd1306_t *d, int x, int y, int w, int h)
{
    for (int yy = y; yy < y + h; yy++) {
        for (int xx = x; xx < x + w; xx++) {
            if (xx < 0 || xx >= SSD1306_WIDTH || yy < 0 || yy >= SSD1306_HEIGHT) {
                continue;
            }
            FB(d)[xx + (yy / 8) * SSD1306_WIDTH] ^= (uint8_t)(1u << (yy & 7));
        }
    }
}

void ssd1306_fill_rect(ssd1306_t *d, int x, int y, int w, int h, bool on)
{
    for (int yy = y; yy < y + h; yy++) {
        for (int xx = x; xx < x + w; xx++) {
            ssd1306_pixel(d, xx, yy, on);
        }
    }
}

void ssd1306_rect(ssd1306_t *d, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    ssd1306_fill_rect(d, x, y, w, 1, true);
    ssd1306_fill_rect(d, x, y + h - 1, w, 1, true);
    ssd1306_fill_rect(d, x, y, 1, h, true);
    ssd1306_fill_rect(d, x + w - 1, y, 1, h, true);
}

bool ssd1306_dither_at(int x, int y, int level)
{
    /* Bayer matrix: thresholds spread so that every level is an even texture. */
    static const uint8_t bayer[4][4] = {
        { 0,  8,  2, 10},
        {12,  4, 14,  6},
        { 3, 11,  1,  9},
        {15,  7, 13,  5},
    };
    return bayer[y & 3][x & 3] < level;
}

void ssd1306_fade_rect(ssd1306_t *d, int x, int y, int w, int h, int level)
{
    for (int yy = y; yy < y + h; yy++) {
        for (int xx = x; xx < x + w; xx++) {
            if (!ssd1306_dither_at(xx, yy, level)) {
                ssd1306_pixel(d, xx, yy, false);
            }
        }
    }
}

/* Shade of a sprite character on the 0..16 dither scale, -1 if transparent. */
static int art_level(char c)
{
    switch (c) {
    case '#':
        return 16;
    case '%':
        return 12;
    case ':':
        return 8;
    case ',':
        return 4;
    case '_':
        return 0;
    default:
        return -1;
    }
}

void ssd1306_art(ssd1306_t *d, int x, int y, const char *const *rows, int row_count)
{
    for (int r = 0; r < row_count; r++) {
        for (int c = 0; rows[r][c] != '\0'; c++) {
            int level = art_level(rows[r][c]);
            if (level >= 0) {
                ssd1306_pixel(d, x + c, y + r, ssd1306_dither_at(x + c, y + r, level));
            }
        }
    }
}

void ssd1306_art_erase(ssd1306_t *d, int x, int y, const char *const *rows, int row_count)
{
    for (int r = 0; r < row_count; r++) {
        for (int c = 0; rows[r][c] != '\0'; c++) {
            if (art_level(rows[r][c]) >= 0) {
                ssd1306_pixel(d, x + c, y + r, false);
            }
        }
    }
}

void ssd1306_art_outlined(ssd1306_t *d, int x, int y, const char *const *rows, int row_count)
{
    static const int8_t rim[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (int i = 0; i < 4; i++) {
        ssd1306_art_erase(d, x + rim[i][0], y + rim[i][1], rows, row_count);
    }
    ssd1306_art(d, x, y, rows, row_count);
}

static void draw_char(ssd1306_t *d, int x, int y, char c, int scale)
{
    if (c < 0x20 || c > 0x7E) {
        c = '?';
    }
    const uint8_t *glyph = s_font5x7[c - 0x20];
    for (int col = 0; col < 5; col++) {
        for (int row = 0; row < 7; row++) {
            if (!(glyph[col] & (1u << row))) {
                continue;
            }
            for (int dy = 0; dy < scale; dy++) {
                for (int dx = 0; dx < scale; dx++) {
                    ssd1306_pixel(d, x + col * scale + dx, y + row * scale + dy, true);
                }
            }
        }
    }
}

void ssd1306_text(ssd1306_t *d, int x, int y, const char *s, int scale)
{
    if (scale < 1) {
        scale = 1;
    }
    for (; *s; s++) {
        draw_char(d, x, y, *s, scale);
        x += SSD1306_CHAR_W * scale;
    }
}

esp_err_t ssd1306_flush(ssd1306_t *d)
{
    /* Address the whole panel, then stream the frame buffer. */
    static const uint8_t window[] = {
        CTRL_CMD,
        0x21, 0, SSD1306_WIDTH - 1,      /* column range */
        0x22, 0, SSD1306_HEIGHT / 8 - 1, /* page range */
    };
    esp_err_t err = i2c_bus_write(d->i2c, window, sizeof(window));
    if (err != ESP_OK) {
        return err;
    }
    d->buf[0] = CTRL_DATA;
    return i2c_bus_write(d->i2c, d->buf, sizeof(d->buf));
}
