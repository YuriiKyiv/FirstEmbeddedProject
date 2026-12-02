/*
 * Weather station logger: BME280 + DS1307 + SSD1306 on one I2C bus, a rotary
 * encoder for the menu and a UART command line.
 *
 * Everything below runs in the main task, so the application state needs no
 * locking: the encoder and UART components hand over events through queues.
 */

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bme280.h"
#include "ds1307.h"
#include "encoder.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "history.h"
#include "i2c_bus.h"
#include "scene.h"
#include "sound.h"
#include "ssd1306.h"
#include "uart_cmd.h"

/* Wiring */
#define PIN_I2C_SDA 8
#define PIN_I2C_SCL 9
#define I2C_FREQ_HZ 400000
#define PIN_ENC_A   4
#define PIN_ENC_B   5
#define PIN_ENC_SW  6
#define PIN_BUZZER  7 /* passive piezo buzzer */

/* Behaviour */
#define UI_IDLE_TIMEOUT_S    30
#define DEFAULT_INTERVAL_IDX 2 /* 10 s */

#define US_PER_S       1000000LL
#define RTC_POLL_US    250000 /* 4 Hz, so the displayed seconds never skip */
#define SENSOR_POLL_US US_PER_S
#define LOOP_TICK_MS   20

/* DUMP prints this many rows per pass of the main loop, so that a long dump
   (1000 rows take about 5 s at 115200 baud) does not hold up logging, the
   display or the knob. */
#ifndef DUMP_ROWS_PER_PASS
#define DUMP_ROWS_PER_PASS 16
#endif

/* Animation: everything on screen is timed in frames. */
#define FRAME_US         50000 /* 20 frames per second */
#define SPLASH_FRAMES    70    /* title screen, unless the knob ends it sooner */
#define FADE_FRAMES      5     /* a new screen dissolves in through dither levels */
#define SLIDE_FRAMES     4     /* a menu name slides in from the side */
#define TOAST_FRAMES     24    /* message box */
#define HIST_FADE_FRAMES 3     /* a record scrolled to dissolves in */

/* Weather shown in the scene */
#define RAIN_HUM_X100        8000   /* raining from 80 % RH */
#define CLOUDY_PRESS_PA      101500 /* a second cloud below 1015 hPa */
#define OVERCAST_PRESS_PA    100000 /* a third below 1000 hPa */
#define NIGHT_FROM_HOUR      20
#define NIGHT_UNTIL_HOUR     6

/* Screen layout, in pixels */
#define X_CENTER (SSD1306_WIDTH / 2)
#define Y_CLOCK  17 /* date and time on the main screen */
#define Y_RULE   54
#define Y_BOTTOM 56

static const char *TAG = "meteo";

typedef enum {
    UI_BROWSE,   /* rotating through the menu; the body previews the item */
    UI_HIST,     /* scrolling through logged records */
    UI_INTERVAL, /* choosing the logging interval */
    UI_TIME,     /* editing the clock field by field */
    UI_CLEAR,    /* confirming erasure of the log */
    UI_SPLASH,   /* title screen after power-up */
} ui_mode_t;

typedef enum {
    MENU_MAIN,
    MENU_HISTORY,
    MENU_INTERVAL,
    MENU_SET_TIME,
    MENU_CLEAR_LOG,
    MENU_COUNT,
} menu_item_t;

typedef enum {
    RTC_OK,
    RTC_STOPPED, /* oscillator halted: the time was never set */
    RTC_ERROR,   /* no answer on the bus, or garbage in the registers */
} rtc_state_t;

typedef enum {
    FIELD_YEAR,
    FIELD_MONTH,
    FIELD_DAY,
    FIELD_HOUR,
    FIELD_MIN,
    FIELD_SEC,
    FIELD_COUNT,
} time_field_t;

static const char *const s_mode_names[] = {"BROWSE", "HIST", "INTERVAL", "TIME", "CLEAR", "SPLASH"};
static const char *const s_menu_names[MENU_COUNT] = {
    "MAIN", "HISTORY", "INTERVAL", "SET TIME", "CLEAR LOG",
};
static const uint16_t s_intervals_s[] = {1, 5, 10, 30, 60, 300, 600, 1800, 3600};
#define INTERVAL_COUNT (sizeof(s_intervals_s) / sizeof(s_intervals_s[0]))

static ssd1306_t s_oled;
static ds1307_t s_rtc;
static bme280_t s_bme;

static struct {
    ui_mode_t mode;
    menu_item_t menu;
    int64_t last_input_us;

    /* Animation clock and the effects in flight, all in frames */
    uint32_t frame;
    uint32_t mode_frame;  /* when the current mode was entered */
    uint32_t input_frame; /* last knob event: restarts cursor blinking */
    uint32_t hist_frame;  /* when the history view moved to another record */
    uint32_t slide_frame; /* when the menu name started sliding in... */
    int slide_dir;        /* ...and from which side: +1 right, -1 left */
    const char *toast;    /* message box text, NULL when none */
    uint32_t toast_frame;

    bool display_ok;
    rtc_state_t rtc;
    ds1307_time_t now;    /* valid while rtc == RTC_OK */
    esp_err_t sensor_err; /* ESP_OK while the sensor delivers data */
    bme280_data_t meas;   /* valid while sensor_err == ESP_OK */

    uint8_t interval_idx;
    int64_t next_log_us;

    /* DUMP in progress */
    bool dumping;
    size_t dump_pos;   /* next record to print, 0 = oldest */
    unsigned dump_row; /* rows printed so far: the CSV idx column */

    /* Per-mode editing state */
    size_t hist_pos; /* 0 = newest record */
    uint8_t edit_interval_idx;
    ds1307_time_t edit_time;
    time_field_t edit_field;
    bool clear_yes;
} app = {
    .mode = UI_SPLASH,
    .rtc = RTC_ERROR,
    .sensor_err = ESP_ERR_NOT_FOUND,
    .interval_idx = DEFAULT_INTERVAL_IDX,
};

/* ---------------------------------------------------------------- helpers */

static bool sensor_ok(void)
{
    return app.sensor_err == ESP_OK;
}

static const char *rtc_state_text(void)
{
    return app.rtc == RTC_STOPPED ? "RTC STOPPED" : "RTC ERROR";
}

/* Step `v` by `dir` inside lo..hi, wrapping around at the ends. */
static int wrap(int v, int dir, int lo, int hi)
{
    int n = hi - lo + 1;
    return lo + (v - lo + dir + n) % n;
}

/* Format hundredths as a decimal, e.g. -5 -> "-0.05". */
static const char *fmt_x100(char *buf, size_t n, int v)
{
    snprintf(buf, n, "%s%d.%02d", v < 0 ? "-" : "", abs(v) / 100, abs(v) % 100);
    return buf;
}

static const char *fmt_datetime(char *buf, size_t n, const ds1307_time_t *t)
{
    snprintf(buf, n, "%04u-%02u-%02u %02u:%02u:%02u",
             t->year, t->month, t->day, t->hour, t->min, t->sec);
    return buf;
}

static const char *fmt_interval(char *buf, size_t n, uint16_t seconds)
{
    if (seconds < 60) {
        snprintf(buf, n, "%u s", seconds);
    } else if (seconds < 3600) {
        snprintf(buf, n, "%u min", seconds / 60);
    } else {
        snprintf(buf, n, "%u h", seconds / 3600);
    }
    return buf;
}

static const char *fmt_readings(char *buf, size_t n, const record_t *r)
{
    char t[16];
    snprintf(buf, n, "T=%s C H=%u.%02u %% P=%u.%u hPa",
             fmt_x100(t, sizeof(t), r->temp_x100),
             (unsigned)r->hum_x100 / 100, (unsigned)r->hum_x100 % 100,
             (unsigned)r->press_x10 / 10, (unsigned)r->press_x10 % 10);
    return buf;
}

/* The current readings in the fixed-point form the history stores. */
static record_t current_record(void)
{
    return (record_t){
        .timestamp = app.rtc == RTC_OK ? ds1307_to_unix(&app.now) : 0,
        .temp_x100 = (int16_t)app.meas.temp_x100,
        .hum_x100 = (uint16_t)app.meas.hum_x100,
        .press_x10 = (uint16_t)((app.meas.press_pa + 5) / 10),
    };
}

/* ------------------------------------------------------------- peripherals */

static void poll_display(void)
{
    if (app.display_ok) {
        return;
    }
    if (ssd1306_init(&s_oled, SSD1306_I2C_ADDR) == ESP_OK) {
        ESP_LOGI(TAG, "display: OK");
        app.display_ok = true;
    }
}

static void poll_rtc(void)
{
    ds1307_time_t t;
    esp_err_t err = ds1307_get_time(&s_rtc, &t);
    rtc_state_t state = err == ESP_OK               ? RTC_OK
                        : err == DS1307_ERR_STOPPED ? RTC_STOPPED
                                                    : RTC_ERROR;
    if (state != app.rtc) {
        app.rtc = state;
        if (state == RTC_OK) {
            ESP_LOGI(TAG, "RTC: OK");
        } else if (state == RTC_STOPPED) {
            ESP_LOGW(TAG, "RTC STOPPED: the time has not been set");
        } else {
            ESP_LOGE(TAG, "RTC ERROR (%s)", esp_err_to_name(err));
            sound_play(SOUND_ERROR);
        }
    }
    if (state == RTC_OK) {
        app.now = t;
    }
}

static void poll_sensor(void)
{
    esp_err_t err = ESP_OK;
    if (!sensor_ok()) {
        err = bme280_init(&s_bme, BME280_I2C_ADDR);
    }
    bme280_data_t meas;
    if (err == ESP_OK) {
        err = bme280_read(&s_bme, &meas);
    }

    if (err != app.sensor_err) {
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "sensor: OK");
        } else if (err == ESP_ERR_NOT_SUPPORTED) {
            ESP_LOGE(TAG, "SENSOR ERROR: chip id 0x%02X is not a BME280 (0x%02X)",
                     s_bme.chip_id, BME280_CHIP_ID);
        } else {
            ESP_LOGE(TAG, "SENSOR ERROR (%s)", esp_err_to_name(err));
        }
        if (err != ESP_OK) {
            sound_play(SOUND_ERROR);
        }
        app.sensor_err = err;
    }
    if (err == ESP_OK) {
        app.meas = meas;
    }
}

/* Pop up a message box for a moment, over whatever screen is showing. */
static void show_toast(const char *text)
{
    app.toast = text;
    app.toast_frame = app.frame;
}

static esp_err_t set_clock(const ds1307_time_t *t)
{
    char buf[24];
    esp_err_t err = ds1307_set_time(&s_rtc, t);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "clock set to %s", fmt_datetime(buf, sizeof(buf), t));
        poll_rtc();
        show_toast("TIME SET!");
        sound_play(SOUND_OK);
    } else {
        ESP_LOGE(TAG, "clock not set (%s)", esp_err_to_name(err));
        show_toast("RTC ERROR");
        sound_play(SOUND_ERROR);
    }
    return err;
}

static void set_interval(uint8_t idx, int64_t now)
{
    char buf[16];
    app.interval_idx = idx;
    app.next_log_us = now + s_intervals_s[idx] * US_PER_S;
    ESP_LOGI(TAG, "log interval: %s", fmt_interval(buf, sizeof(buf), s_intervals_s[idx]));
    show_toast("SAVED!");
    sound_play(SOUND_OK);
}

static void clear_history(void)
{
    history_clear();
    app.hist_pos = 0;
    ESP_LOGI(TAG, "history cleared");
    show_toast("LOG CLEARED!");
    sound_play(SOUND_ERASE);
}

/* ----------------------------------------------------------------- logging */

static void add_record(void)
{
    if (!sensor_ok()) {
        ESP_LOGW(TAG, "record skipped: SENSOR ERROR");
        return;
    }
    record_t r = current_record();
    bool overwrote_oldest = history_count() == history_capacity();
    history_add(&r);
    /* Every record just moved one place towards "oldest": keep a running
       dump pointed at the record it was about to print. */
    if (overwrote_oldest && app.dumping && app.dump_pos > 0) {
        app.dump_pos--;
    }
    /* Keep the history view on the record the user is looking at. */
    if (app.mode == UI_HIST && app.hist_pos + 1 < history_count()) {
        app.hist_pos++;
    }
    scene_jump(app.frame);
    if (app.mode == UI_BROWSE && app.menu == MENU_MAIN) { /* only where the robot is seen hopping */
        sound_play(SOUND_COIN);
    }

    char buf[48];
    ESP_LOGI(TAG, "record %u/%u: ts=%" PRIu32 " %s",
             (unsigned)history_count(), (unsigned)history_capacity(),
             (uint32_t)r.timestamp, fmt_readings(buf, sizeof(buf), &r));
}

static void log_if_due(int64_t now)
{
    if (now < app.next_log_us) {
        return;
    }
    int64_t interval = s_intervals_s[app.interval_idx] * US_PER_S;
    app.next_log_us += interval;
    if (app.next_log_us <= now) { /* first record, or the loop fell behind */
        app.next_log_us = now + interval;
    }
    add_record();
}

/* --------------------------------------------------------------- rendering */

#define ROWS(a)      ((int)(sizeof(a) / sizeof((a)[0])))
#define ART(x, y, a) ssd1306_art(&s_oled, x, y, a, ROWS(a))
/* With a black rim, for a sprite drawn over a shaded background. */
#define OUTLINED(x, y, a) ssd1306_art_outlined(&s_oled, x, y, a, ROWS(a))

/*
 * Menu icons, 16 pixels wide. One character per pixel, as in scene.c:
 * '#' white, ':' dithered grey, '_' black, '.' transparent.
 */
static const char *const ICON_HISTORY[] = {
    "..############..",
    "..#__________#..",
    "..#_########_#..",
    "..#__________#..",
    "..#_######___#..",
    "..#__________#..",
    "..#_########_#..",
    "..#__________#..",
    "..#_#####____#..",
    "..#__________#..",
    "..#_########_#..",
    "..#__________#..",
    "..############..",
};

static const char *const ICON_INTERVAL[] = {
    "..############..",
    "...#________#...",
    "...#_::::::_#...",
    "....#_::::_#....",
    ".....#_::_#.....",
    "......#__#......",
    "......#__#......",
    ".....#_:__#.....",
    "....#__:___#....",
    "...#__:::___#...",
    "...#_::::::_#...",
    "..############..",
};

/* An empty dial: the hands are drawn over it. */
static const char *const ICON_CLOCK[] = {
    ".....######.....",
    "...##______##...",
    "..#__________#..",
    ".#____________#.",
    ".#____________#.",
    "#______________#",
    "#______________#",
    "#______________#",
    ".#____________#.",
    ".#____________#.",
    "..#__________#..",
    "...##______##...",
    ".....######.....",
};

static const char *const ICON_BOMB[] = {
    "..........#.....",
    ".........#......",
    "......####......",
    "....########....",
    "...##########...",
    "..###_#######:..",
    "..##_#######::..",
    "..#########:::..",
    "..########::::..",
    "...######::::...",
    "....####::::....",
    "......::::......",
};

static const char *const BOMB_SPARK[] = {
    "#.#",
    ".#.",
    "#.#",
};

static const char *const ARROW_UP[] = {
    "...#...",
    "..###..",
    ".#####.",
    "#######",
};

static const char *const ARROW_DOWN[] = {
    "#######",
    ".#####.",
    "..###..",
    "...#...",
};

/* True for the first half of every `period` frames. */
static bool blink(uint32_t period)
{
    return app.frame % period < period / 2;
}

/* Error texts flash like an arcade warning, but stay readable. */
static bool alarm_visible(void)
{
    return (app.frame / 5) % 4 != 3;
}

/* A cursor that is solid right after the knob moved, then starts blinking. */
static bool cursor_visible(void)
{
    return ((app.frame - app.input_frame) / 6) % 2 == 0;
}

static void draw_centered_at(int center_x, int y, const char *s, int scale)
{
    int w = (int)strlen(s) * SSD1306_CHAR_W * scale;
    ssd1306_text(&s_oled, center_x - w / 2, y, s, scale);
}

static void draw_centered(int y, const char *s, int scale)
{
    draw_centered_at(X_CENTER, y, s, scale);
}

/* Game-style status bar: three captions with the value under each. */
static void draw_hud(int y, const record_t *r)
{
    static const char *const captions[3] = {"TEMP C", "HUM %", "P hPa"};
    static const uint8_t centers[3] = {21, 64, 107};
    char values[3][12];

    for (int i = 0; i < 3; i++) {
        draw_centered_at(centers[i], y, captions[i], 1);
    }
    if (r == NULL) { /* nothing to show under the captions */
        return;
    }
    fmt_x100(values[0], sizeof(values[0]), r->temp_x100);
    snprintf(values[1], sizeof(values[1]), "%u.%02u",
             (unsigned)r->hum_x100 / 100, (unsigned)r->hum_x100 % 100);
    snprintf(values[2], sizeof(values[2]), "%u.%u",
             (unsigned)r->press_x10 / 10, (unsigned)r->press_x10 % 10);
    for (int i = 0; i < 3; i++) {
        draw_centered_at(centers[i], y + 8, values[i], 1);
    }
}

/* Bottom line while browsing: "<  NAME  >". A new name slides in from the
   side the knob was turned to; the arrows nudge outwards in time. */
static void draw_menu_bar(void)
{
    static const int8_t offsets[SLIDE_FRAMES] = {48, 24, 10, 3};
    uint32_t sliding = app.frame - app.slide_frame;
    int dx = sliding < SLIDE_FRAMES ? app.slide_dir * offsets[sliding] : 0;
    int nudge = blink(16) ? 0 : 1;

    ssd1306_hline(&s_oled, 0, Y_RULE, SSD1306_WIDTH);
    draw_centered_at(X_CENTER + dx, Y_BOTTOM, s_menu_names[app.menu], 1);
    /* The arrows cover anything that slid underneath them. */
    ssd1306_fill_rect(&s_oled, 0, Y_BOTTOM, 10, 8, false);
    ssd1306_fill_rect(&s_oled, SSD1306_WIDTH - 10, Y_BOTTOM, 10, 8, false);
    ssd1306_text(&s_oled, 1 - nudge, Y_BOTTOM, "<", 1);
    ssd1306_text(&s_oled, SSD1306_WIDTH - SSD1306_CHAR_W - 1 + nudge, Y_BOTTOM, ">", 1);
}

/* Bottom line inside a menu item: what the knob does here. */
static void draw_hint(const char *hint)
{
    ssd1306_hline(&s_oled, 0, Y_RULE, SSD1306_WIDTH);
    draw_centered(Y_BOTTOM, hint, 1);
}

static void draw_splash(void)
{
    /* The logo drops in from above and bounces once before settling. */
    static const int8_t drop[] = {-21, -13, -6, 0, 5, 3, 1, 2};
    enum { LOGO_Y = 2, GROUND_Y = 59 };
    const uint32_t landed = ROWS(drop);
    uint32_t f = app.frame - app.mode_frame;

    enum { LOGO_H = 3 * SSD1306_CHAR_H - 3, SOLID_ROWS = 9 };
    int logo_y = f < landed ? drop[f] : LOGO_Y;
    draw_centered(logo_y, "METEO", 3);
    /* The letters shade from white at the top to mid grey at the bottom. */
    for (int row = SOLID_ROWS; row < LOGO_H; row++) {
        int level = 16 - 8 * (row - SOLID_ROWS + 1) / (LOGO_H - SOLID_ROWS);
        ssd1306_fade_rect(&s_oled, 0, logo_y + row, SSD1306_WIDTH, 1, level);
    }
    scene_draw_sun(&s_oled, 116, 0, app.frame);
    if (f >= landed) {
        draw_centered(26, "S T A T I O N", 1);
    }
    if (f >= landed + 4 && blink(12)) {
        draw_centered(36, "PUSH START", 1);
    }
    /* The robot runs across the bottom and comes round again. */
    scene_draw_ground(&s_oled, GROUND_Y, 0);
    int robot_x = (int)(f * 2 % (SSD1306_WIDTH + 2 * SCENE_ROBOT_W)) - SCENE_ROBOT_W;
    scene_draw_robot(&s_oled, robot_x, GROUND_Y - SCENE_ROBOT_H, f);
}

static scene_weather_t current_weather(void)
{
    scene_weather_t w = {.clouds = 1};
    w.night = app.rtc == RTC_OK &&
              (app.now.hour >= NIGHT_FROM_HOUR || app.now.hour < NIGHT_UNTIL_HOUR);
    if (!sensor_ok()) {
        return w; /* the robot waits for the sensor */
    }
    w.walking = true;
    w.snow = app.meas.temp_x100 < 0;
    w.rain = !w.snow && app.meas.hum_x100 >= RAIN_HUM_X100;
    w.clouds = app.meas.press_pa < OVERCAST_PRESS_PA ? 3
               : app.meas.press_pa < CLOUDY_PRESS_PA ? 2
                                                     : 1;
    return w;
}

static void draw_main(void)
{
    char buf[24];
    if (sensor_ok()) {
        record_t r = current_record();
        draw_hud(0, &r);
    } else {
        draw_hud(0, NULL);
        if (alarm_visible()) {
            draw_centered(8, "SENSOR ERROR", 1);
        }
    }

    if (app.rtc == RTC_OK) {
        draw_centered(Y_CLOCK, fmt_datetime(buf, sizeof(buf), &app.now), 1);
    } else if (alarm_visible()) {
        draw_centered(Y_CLOCK, rtc_state_text(), 1);
    }

    scene_weather_t weather = current_weather();
    scene_draw(&s_oled, &weather, app.frame);
}

/* Paint a rectangle in a shade: dither level 0 (black) .. 16 (white). */
static void fill_shade(int x, int y, int w, int h, int level)
{
    ssd1306_fill_rect(&s_oled, x, y, w, h, true);
    ssd1306_fade_rect(&s_oled, x, y, w, h, level);
}

/* An inventory-style slot: a grey tile in a white frame with the menu item's
   icon bobbing inside. Each icon also has a small animation of its own. */
static void draw_icon_slot(void)
{
    enum { X_SLOT = 2, Y_SLOT = 4, W_SLOT = 24, H_SLOT = 25, X_ICON = 6 };
    static const int8_t bob[4] = {0, 1, 2, 1};
    int y = Y_SLOT + 4 + bob[(app.frame / 4) % 4];
    uint32_t step = app.frame / 5;

    fill_shade(X_SLOT, Y_SLOT, W_SLOT, H_SLOT, 4);
    ssd1306_rect(&s_oled, X_SLOT, Y_SLOT, W_SLOT, H_SLOT);

    switch (app.menu) {
    case MENU_HISTORY:
        OUTLINED(X_ICON, y, ICON_HISTORY);
        /* The lines of the page go dark one after another, as if being read. */
        ssd1306_fill_rect(&s_oled, X_ICON + 4, y + 2 + 2 * (int)(step % 5), 8, 1, false);
        break;
    case MENU_INTERVAL:
        OUTLINED(X_ICON, y, ICON_INTERVAL);
        /* A grain of sand drops through the neck. */
        ssd1306_pixel(&s_oled, X_ICON + 8, y + 5 + (int)(app.frame / 2 % 4), true);
        break;
    case MENU_SET_TIME: {
        /* A short fixed hand and a long one sweeping round the dial. */
        static const int8_t sweep[8][2] = {
            {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1},
        };
        enum { X_HUB = X_ICON + 7, HUB_ROW = 6 };
        const int8_t *dir = sweep[step % 8];
        int reach = dir[0] != 0 && dir[1] != 0 ? 3 : 4; /* diagonals are longer per step */
        OUTLINED(X_ICON, y, ICON_CLOCK);
        for (int i = 0; i <= reach; i++) {
            ssd1306_pixel(&s_oled, X_HUB + dir[0] * i, y + HUB_ROW + dir[1] * i, true);
        }
        ssd1306_pixel(&s_oled, X_HUB, y + HUB_ROW - 1, true);
        ssd1306_pixel(&s_oled, X_HUB, y + HUB_ROW - 2, true);
        break;
    }
    case MENU_CLEAR_LOG:
        OUTLINED(X_ICON, y + 1, ICON_BOMB);
        if (blink(6)) { /* the fuse sputters */
            ART(X_ICON + 10, y - 2, BOMB_SPARK);
        }
        break;
    default:
        break;
    }
}

/* Body shown while a menu item other than MAIN is selected but not opened:
   its icon, what the item holds, and an invitation to press. */
static void draw_preview(void)
{
    enum { X_TEXT = 30, Y_TITLE = 6, Y_VALUE = 18 };
    char buf[24];

    draw_icon_slot();
    switch (app.menu) {
    case MENU_HISTORY:
    case MENU_CLEAR_LOG: {
        ssd1306_text(&s_oled, X_TEXT, Y_TITLE,
                     app.menu == MENU_HISTORY ? "RECORDS" : "ERASE RECORDS", 1);
        snprintf(buf, sizeof(buf), "%u", (unsigned)history_count());
        ssd1306_text(&s_oled, X_TEXT, Y_VALUE, buf, 2);
        int x_total = X_TEXT + (int)strlen(buf) * SSD1306_CHAR_W * 2 + 2;
        snprintf(buf, sizeof(buf), "/%u", (unsigned)history_capacity());
        ssd1306_text(&s_oled, x_total, Y_VALUE + 7, buf, 1);
        break;
    }
    case MENU_INTERVAL:
        ssd1306_text(&s_oled, X_TEXT, Y_TITLE, "LOG EVERY", 1);
        ssd1306_text(&s_oled, X_TEXT, Y_VALUE,
                     fmt_interval(buf, sizeof(buf), s_intervals_s[app.interval_idx]), 2);
        break;
    case MENU_SET_TIME:
        ssd1306_text(&s_oled, X_TEXT, Y_TITLE, "CLOCK", 1);
        if (app.rtc == RTC_OK) {
            snprintf(buf, sizeof(buf), "%04u-%02u-%02u", app.now.year, app.now.month, app.now.day);
            ssd1306_text(&s_oled, X_TEXT, Y_VALUE, buf, 1);
            snprintf(buf, sizeof(buf), "%02u:%02u:%02u", app.now.hour, app.now.min, app.now.sec);
            ssd1306_text(&s_oled, X_TEXT, Y_VALUE + 10, buf, 1);
        } else if (alarm_visible()) {
            ssd1306_text(&s_oled, X_TEXT, Y_VALUE + 4, rtc_state_text(), 1);
        }
        break;
    default:
        break;
    }
    if (blink(16)) {
        draw_centered(42, "PUSH START", 1);
    }
}

/* Nothing logged yet: the robot paces up and down an empty road. */
static void draw_history_empty(void)
{
    enum { Y_ROAD = 38, BEAT = 60 };
    uint32_t t = app.frame % (2 * BEAT);
    int offset = (int)(t < BEAT ? t : 2 * BEAT - t);

    draw_centered(8, "NO RECORDS", 1);
    fill_shade(0, Y_ROAD + 5, SSD1306_WIDTH, 6, 4); /* soil under the road */
    scene_draw_ground(&s_oled, Y_ROAD, 0);
    scene_draw_robot(&s_oled, X_CENTER - BEAT / 2 - SCENE_ROBOT_W / 2 + offset,
                     Y_ROAD - SCENE_ROBOT_H, app.frame);
}

static void draw_history(void)
{
    enum { Y_BAR = 9, H_BAR = 2, Y_WHEN = 13, Y_BOX = 24, H_BOX = 23, MIN_THUMB = 6 };
    char buf[24];
    size_t count = history_count();
    if (count == 0) {
        draw_history_empty();
        draw_hint("TURN:SCROLL PUSH:BACK");
        return;
    }
    if (app.hist_pos >= count) {
        app.hist_pos = count - 1;
    }
    record_t r;
    history_get(count - 1 - app.hist_pos, &r);

    snprintf(buf, sizeof(buf), "RECORD %u/%u", (unsigned)app.hist_pos + 1, (unsigned)count);
    ssd1306_text(&s_oled, 0, 0, buf, 1);
    /* Bobbing arrows show which way there is more to see. */
    int bob = blink(10) ? 0 : 1;
    if (app.hist_pos > 0) {
        ART(111, 1 - bob, ARROW_UP);
    }
    if (app.hist_pos + 1 < count) {
        ART(120, 2 + bob, ARROW_DOWN);
    }

    /* Scroll bar: grey track, white thumb, the newest record at the left. */
    int thumb_w = SSD1306_WIDTH / (int)count;
    if (thumb_w < MIN_THUMB) {
        thumb_w = MIN_THUMB;
    }
    int thumb_x = count > 1 ? (int)((SSD1306_WIDTH - thumb_w) * app.hist_pos / (count - 1)) : 0;
    fill_shade(0, Y_BAR, SSD1306_WIDTH, H_BAR, 8);
    ssd1306_fill_rect(&s_oled, thumb_x, Y_BAR, thumb_w, H_BAR, true);

    if (r.timestamp != 0) {
        ds1307_time_t t;
        ds1307_from_unix(r.timestamp, &t);
        draw_centered(Y_WHEN, fmt_datetime(buf, sizeof(buf), &t), 1);
    } else {
        draw_centered(Y_WHEN, "TIME UNKNOWN", 1);
    }
    ssd1306_rect(&s_oled, 0, Y_BOX, SSD1306_WIDTH, H_BOX);
    draw_hud(Y_BOX + 4, &r);

    /* A record just scrolled to dissolves in. */
    uint32_t f = app.frame - app.hist_frame;
    if (f < HIST_FADE_FRAMES) {
        ssd1306_fade_rect(&s_oled, 0, Y_WHEN, SSD1306_WIDTH, Y_BOX + H_BOX - Y_WHEN,
                          (int)(16 * (f + 1) / (HIST_FADE_FRAMES + 1)));
    }
    draw_hint("TURN:SCROLL PUSH:BACK");
}

static void draw_interval_edit(void)
{
    enum { SCALE = 2, Y_VALUE = 18, Y_METER = 41, H_METER = 7, W_BLOCK = 10, GAP = 2 };
    const int count = (int)INTERVAL_COUNT;
    char buf[16];
    int nudge = blink(8) ? 0 : 2;

    draw_centered(4, "LOG INTERVAL", 1);
    draw_centered(Y_VALUE, fmt_interval(buf, sizeof(buf), s_intervals_s[app.edit_interval_idx]),
                  SCALE);
    /* An arrow on each side that still has values to offer. */
    if (app.edit_interval_idx > 0) {
        ssd1306_text(&s_oled, 6 - nudge, Y_VALUE, "<", SCALE);
    }
    if (app.edit_interval_idx + 1 < count) {
        ssd1306_text(&s_oled, SSD1306_WIDTH - 16 + nudge, Y_VALUE, ">", SCALE);
    }

    /* Power meter: one block per choice, white up to the selected one (which
       pulses), dark grey beyond it. */
    int x = (SSD1306_WIDTH - (count * (W_BLOCK + GAP) - GAP)) / 2;
    for (int i = 0; i < count; i++) {
        int level = i < app.edit_interval_idx    ? 16
                    : i > app.edit_interval_idx  ? 4
                    : cursor_visible()           ? 16
                                                 : 8;
        fill_shade(x, Y_METER, W_BLOCK, H_METER, level);
        x += W_BLOCK + GAP;
    }
    draw_hint("TURN:CHANGE  PUSH:OK");
}

static void draw_time_edit(void)
{
    enum {
        SCALE = 2, CELL = SSD1306_CHAR_W * SCALE, H_ROW = 16,
        X_DATE = 4, Y_DATE = 14, X_TIME = 16, Y_TIME = 34,
        DIM_LEVEL = 12, /* shade of the fields not being edited */
    };
    /* Where each field sits inside "YYYY-MM-DD" / "HH:MM:SS". */
    static const struct {
        uint8_t on_time_row, first_char, chars;
    } fields[FIELD_COUNT] = {
        [FIELD_YEAR] = {0, 0, 4}, [FIELD_MONTH] = {0, 5, 2}, [FIELD_DAY] = {0, 8, 2},
        [FIELD_HOUR] = {1, 0, 2}, [FIELD_MIN] = {1, 3, 2},   [FIELD_SEC] = {1, 6, 2},
    };
    const ds1307_time_t *t = &app.edit_time;
    char rows[2][16];
    char field[8];

    draw_centered(0, "SET TIME", 1);
    snprintf(rows[0], sizeof(rows[0]), "%04u-%02u-%02u", t->year, t->month, t->day);
    snprintf(rows[1], sizeof(rows[1]), "%02u:%02u:%02u", t->hour, t->min, t->sec);
    ssd1306_text(&s_oled, X_DATE, Y_DATE, rows[0], SCALE);
    ssd1306_text(&s_oled, X_TIME, Y_TIME, rows[1], SCALE);
    /* Everything greys out, then the field being edited is redrawn in white. */
    ssd1306_fade_rect(&s_oled, 0, Y_DATE, SSD1306_WIDTH, Y_TIME + H_ROW - Y_DATE, DIM_LEVEL);

    int row = fields[app.edit_field].on_time_row;
    int chars = fields[app.edit_field].chars;
    int x = (row ? X_TIME : X_DATE) + fields[app.edit_field].first_char * CELL;
    int y = row ? Y_TIME : Y_DATE;
    snprintf(field, sizeof(field), "%.*s", chars, &rows[row][fields[app.edit_field].first_char]);
    ssd1306_fill_rect(&s_oled, x - 1, y - 1, chars * CELL, H_ROW, false);
    ssd1306_text(&s_oled, x, y, field, SCALE);
    if (cursor_visible()) {
        ssd1306_invert_rect(&s_oled, x - 1, y - 1, chars * CELL, H_ROW);
    }
    draw_hint("TURN:CHANGE PUSH:NEXT");
}

/* A strip of warning tape: diagonal white and grey stripes crawling sideways. */
static void draw_hazard_tape(int y)
{
    enum { H_TAPE = 4, STRIPE = 4 };
    for (int yy = y; yy < y + H_TAPE; yy++) {
        for (int x = 0; x < SSD1306_WIDTH; x++) {
            bool white = ((uint32_t)(x + yy) + app.frame / 2) / STRIPE % 2 == 0;
            ssd1306_pixel(&s_oled, x, yy, white || ssd1306_dither_at(x, yy, 6));
        }
    }
}

static void draw_clear_confirm(void)
{
    enum { SCALE = 2, CELL = SSD1306_CHAR_W * SCALE, X_NO = 30, X_YES = 76, Y = 28, H_BOX = 18 };
    char buf[24];
    int x = app.clear_yes ? X_YES : X_NO;
    int chars = app.clear_yes ? 3 : 2;
    int other_x = app.clear_yes ? X_NO : X_YES;
    int other_chars = app.clear_yes ? 2 : 3;

    draw_hazard_tape(0);
    draw_centered(7, "CLEAR LOG?", 1);
    snprintf(buf, sizeof(buf), "%u records", (unsigned)history_count());
    draw_centered(16, buf, 1);
    ssd1306_text(&s_oled, X_NO, Y, "NO", SCALE);
    ssd1306_text(&s_oled, X_YES, Y, "YES", SCALE);
    /* The chosen answer is a white block, the other one fades to grey. */
    ssd1306_invert_rect(&s_oled, x - 3, Y - 2, chars * CELL + 4, H_BOX);
    ssd1306_fade_rect(&s_oled, other_x - 3, Y - 2, other_chars * CELL + 4, H_BOX, 8);
    /* A pointing cursor that pokes at the selected answer. */
    ssd1306_text(&s_oled, x - 17 + (blink(8) ? 0 : 2), Y, ">", SCALE);
    draw_hazard_tape(48);
    draw_hint("TURN:SELECT  PUSH:OK");
}

/* A newly entered screen dissolves in: each frame lets through a denser
   dither pattern of its pixels, until all of them show. */
static void draw_fade(void)
{
    uint32_t f = app.frame - app.mode_frame;
    if (f >= FADE_FRAMES) {
        return;
    }
    int level = (int)(16 * (f + 1) / (FADE_FRAMES + 1));
    ssd1306_fade_rect(&s_oled, 0, 0, SSD1306_WIDTH, SSD1306_HEIGHT, level);
}

/* Message box with a double border over a backdrop dimmed to half
   brightness; the screen flashes as it appears. */
static void draw_toast(void)
{
    enum { PAD = 8, H = 19 };
    if (app.toast == NULL) {
        return;
    }
    uint32_t f = app.frame - app.toast_frame;
    if (f >= TOAST_FRAMES) { /* the main loop is about to retire it */
        return;
    }
    int w = (int)strlen(app.toast) * SSD1306_CHAR_W + 2 * PAD;
    int x = X_CENTER - w / 2;
    int y = (SSD1306_HEIGHT - H) / 2;
    ssd1306_fade_rect(&s_oled, 0, 0, SSD1306_WIDTH, SSD1306_HEIGHT, 8);
    ssd1306_fill_rect(&s_oled, x - 2, y - 2, w + 4, H + 4, false);
    ssd1306_rect(&s_oled, x, y, w, H);
    ssd1306_rect(&s_oled, x + 2, y + 2, w - 4, H - 4);
    ssd1306_text(&s_oled, x + PAD + 1, y + 6, app.toast, 1);
    if (f < 2) {
        ssd1306_invert_rect(&s_oled, 0, 0, SSD1306_WIDTH, SSD1306_HEIGHT);
    }
}

static void render(void)
{
    if (!app.display_ok) {
        return;
    }
    ssd1306_clear(&s_oled);
    switch (app.mode) {
    case UI_SPLASH:
        draw_splash();
        break;
    case UI_BROWSE:
        if (app.menu == MENU_MAIN) {
            draw_main();
        } else {
            draw_preview();
        }
        draw_menu_bar();
        break;
    case UI_HIST:
        draw_history();
        break;
    case UI_INTERVAL:
        draw_interval_edit();
        break;
    case UI_TIME:
        draw_time_edit();
        break;
    case UI_CLEAR:
        draw_clear_confirm();
        break;
    }
    draw_fade();
    draw_toast();
    if (ssd1306_flush(&s_oled) != ESP_OK) {
        ESP_LOGE(TAG, "display: not responding");
        app.display_ok = false; /* poll_display() will bring it back */
    }
}

/* ---------------------------------------------------------- user interface */

static void set_mode(ui_mode_t mode)
{
    app.mode = mode;
    app.mode_frame = app.frame; /* starts the fade-in */
    ESP_LOGI(TAG, "ui: %s", s_mode_names[mode]);
}

static void open_menu_item(void)
{
    if (app.menu == MENU_MAIN) { /* already on screen: nothing to open */
        sound_play(SOUND_BUMP);
        return;
    }
    sound_open(app.menu);
    switch (app.menu) {
    case MENU_HISTORY:
        app.hist_pos = 0;
        set_mode(UI_HIST);
        break;
    case MENU_INTERVAL:
        app.edit_interval_idx = app.interval_idx;
        set_mode(UI_INTERVAL);
        break;
    case MENU_SET_TIME:
        /* Start from the current time, or from a sane default without one. */
        app.edit_time = app.rtc == RTC_OK
                            ? app.now
                            : (ds1307_time_t){.year = 2026, .month = 1, .day = 1};
        app.edit_field = FIELD_YEAR;
        set_mode(UI_TIME);
        break;
    case MENU_CLEAR_LOG:
        app.clear_yes = false;
        set_mode(UI_CLEAR);
        break;
    default:
        break;
    }
}

static void adjust_time_field(int dir)
{
    ds1307_time_t *t = &app.edit_time;
    switch (app.edit_field) {
    case FIELD_YEAR:
        t->year = (uint16_t)wrap(t->year, dir, DS1307_YEAR_MIN, DS1307_YEAR_MAX);
        break;
    case FIELD_MONTH:
        t->month = (uint8_t)wrap(t->month, dir, 1, 12);
        break;
    case FIELD_DAY:
        t->day = (uint8_t)wrap(t->day, dir, 1, ds1307_days_in_month(t->year, t->month));
        break;
    case FIELD_HOUR:
        t->hour = (uint8_t)wrap(t->hour, dir, 0, 23);
        break;
    case FIELD_MIN:
        t->min = (uint8_t)wrap(t->min, dir, 0, 59);
        break;
    case FIELD_SEC:
        t->sec = (uint8_t)wrap(t->sec, dir, 0, 59);
        break;
    default:
        break;
    }
    /* Changing the year or month can leave the day past the month's end. */
    uint8_t last_day = ds1307_days_in_month(t->year, t->month);
    if (t->day > last_day) {
        t->day = last_day;
    }
}

static void on_encoder(enc_event_t ev)
{
    int64_t now = esp_timer_get_time();
    int dir = ev == ENC_CW ? 1 : ev == ENC_CCW ? -1 : 0;
    bool press = ev == ENC_PRESS;

    app.last_input_us = now;
    app.input_frame = app.frame;

    switch (app.mode) {
    case UI_SPLASH: /* any touch of the knob starts the "game" */
        set_mode(UI_BROWSE);
        sound_play(SOUND_START);
        break;

    case UI_BROWSE:
        if (press) {
            open_menu_item();
        } else {
            app.menu = (menu_item_t)wrap(app.menu, dir, 0, MENU_COUNT - 1);
            app.slide_dir = dir;
            app.slide_frame = app.frame;
            sound_menu(app.menu);
        }
        break;

    case UI_HIST: /* clockwise goes back in time */
        if (press) {
            set_mode(UI_BROWSE);
            sound_play(SOUND_BACK);
        } else if (dir > 0 && app.hist_pos + 1 < history_count()) {
            app.hist_pos++;
            app.hist_frame = app.frame;
            sound_play(SOUND_TICK);
        } else if (dir < 0 && app.hist_pos > 0) {
            app.hist_pos--;
            app.hist_frame = app.frame;
            sound_play(SOUND_TICK);
        } else {
            sound_play(SOUND_BUMP); /* no record further that way */
        }
        break;

    case UI_INTERVAL:
        if (press) {
            set_interval(app.edit_interval_idx, now);
            set_mode(UI_BROWSE);
        } else if (dir > 0 && app.edit_interval_idx + 1 < INTERVAL_COUNT) {
            app.edit_interval_idx++;
            sound_step(app.edit_interval_idx);
        } else if (dir < 0 && app.edit_interval_idx > 0) {
            app.edit_interval_idx--;
            sound_step(app.edit_interval_idx);
        } else {
            sound_play(SOUND_BUMP); /* end of the list */
        }
        break;

    case UI_TIME:
        if (!press) {
            adjust_time_field(dir);
            sound_play(SOUND_TICK);
        } else if (app.edit_field + 1 < FIELD_COUNT) {
            app.edit_field++;
            sound_play(SOUND_NEXT);
        } else { /* seconds confirmed: commit */
            set_clock(&app.edit_time);
            set_mode(UI_BROWSE);
        }
        break;

    case UI_CLEAR:
        if (!press) {
            app.clear_yes = !app.clear_yes;
            sound_play(app.clear_yes ? SOUND_WARN : SOUND_TICK);
        } else {
            if (app.clear_yes) {
                clear_history();
            } else {
                sound_play(SOUND_BACK);
            }
            set_mode(UI_BROWSE);
        }
        break;
    }
}

/* Return to the main screen after a period without input. */
static void check_idle(int64_t now)
{
    bool at_home = app.mode == UI_BROWSE && app.menu == MENU_MAIN;
    if (at_home || app.mode == UI_SPLASH ||
        now - app.last_input_us < UI_IDLE_TIMEOUT_S * US_PER_S) {
        return;
    }
    ESP_LOGI(TAG, "ui: idle for %d s, back to main screen", UI_IDLE_TIMEOUT_S);
    app.menu = MENU_MAIN;
    set_mode(UI_BROWSE);
    sound_play(SOUND_IDLE);
}

/* ----------------------------------------------------------- UART commands */

static void cmd_get(void)
{
    char when[24];
    char readings[48];
    if (app.rtc == RTC_OK) {
        fmt_datetime(when, sizeof(when), &app.now);
    } else {
        strlcpy(when, rtc_state_text(), sizeof(when));
    }
    if (sensor_ok()) {
        record_t r = current_record();
        fmt_readings(readings, sizeof(readings), &r);
    } else {
        strlcpy(readings, "SENSOR ERROR", sizeof(readings));
    }
    uart_cmd_printf("%s %s\r\n", when, readings);
}

static void cmd_set(const uart_cmd_t *cmd)
{
    const ds1307_time_t t = {
        .year = cmd->year, .month = cmd->month, .day = cmd->day,
        .hour = cmd->hour, .min = cmd->min, .sec = cmd->sec,
    };
    esp_err_t err = set_clock(&t);
    if (err == ESP_OK) {
        uart_cmd_printf("OK\r\n");
    } else if (err == ESP_ERR_INVALID_ARG) {
        uart_cmd_printf("ERR: no such date/time (years %d-%d)\r\n", DS1307_YEAR_MIN, DS1307_YEAR_MAX);
    } else {
        uart_cmd_printf("ERR: RTC ERROR\r\n");
    }
}

/* Start a dump; dump_step() prints the rows from the main loop. */
static void cmd_dump(void)
{
    uart_cmd_printf("idx,timestamp,datetime,temp_C,hum_pct,press_hPa\r\n");
    app.dumping = true;
    app.dump_pos = 0;
    app.dump_row = 0;
}

static void dump_step(void)
{
    for (int i = 0; i < DUMP_ROWS_PER_PASS; i++) {
        record_t r;
        if (!history_get(app.dump_pos, &r)) { /* past the newest record */
            app.dumping = false;
            return;
        }
        char when[24] = ""; /* left empty when the time was unknown */
        char temp[16];
        if (r.timestamp != 0) {
            ds1307_time_t t;
            ds1307_from_unix(r.timestamp, &t);
            fmt_datetime(when, sizeof(when), &t);
        }
        uart_cmd_printf("%u,%" PRIu32 ",%s,%s,%u.%02u,%u.%u\r\n",
                        app.dump_row, (uint32_t)r.timestamp, when,
                        fmt_x100(temp, sizeof(temp), r.temp_x100),
                        (unsigned)r.hum_x100 / 100, (unsigned)r.hum_x100 % 100,
                        (unsigned)r.press_x10 / 10, (unsigned)r.press_x10 % 10);
        app.dump_pos++;
        app.dump_row++;
    }
}

static void on_uart(const uart_cmd_t *cmd)
{
    switch (cmd->type) {
    case UART_CMD_HELP:
        uart_cmd_print_help();
        break;
    case UART_CMD_GET:
        cmd_get();
        break;
    case UART_CMD_SET:
        cmd_set(cmd);
        break;
    case UART_CMD_DUMP:
        cmd_dump();
        break;
    case UART_CMD_CLEAR:
        clear_history();
        uart_cmd_printf("OK\r\n");
        break;
    case UART_CMD_BAD_ARGS:
        uart_cmd_printf("ERR: bad arguments, try HELP\r\n");
        break;
    case UART_CMD_UNKNOWN:
        uart_cmd_printf("ERR: unknown command, try HELP\r\n");
        break;
    }
}

/* -------------------------------------------------------------------- main */

static void log_bus_scan(void)
{
    static const struct {
        uint8_t addr;
        const char *name;
    } devices[] = {
        {SSD1306_I2C_ADDR, "SSD1306"},
        {DS1307_I2C_ADDR, "DS1307"},
        {BME280_I2C_ADDR, "BME280"},
    };
    for (size_t i = 0; i < sizeof(devices) / sizeof(devices[0]); i++) {
        bool found = i2c_bus_probe(devices[i].addr) == ESP_OK;
        ESP_LOG_LEVEL(found ? ESP_LOG_INFO : ESP_LOG_ERROR, TAG, "I2C 0x%02X %s: %s",
                      devices[i].addr, devices[i].name, found ? "found" : "NOT FOUND");
    }
}

void app_main(void)
{
    const encoder_config_t encoder_cfg = {
        .pin_a = PIN_ENC_A,
        .pin_b = PIN_ENC_B,
        .pin_sw = PIN_ENC_SW,
    };

    /* Absent I2C devices are not fatal: they are reported on screen and in
       the log, and picked up when they appear. */
    ESP_ERROR_CHECK(i2c_bus_init(PIN_I2C_SDA, PIN_I2C_SCL, I2C_FREQ_HZ));
    log_bus_scan();
    poll_display();
    ESP_ERROR_CHECK(ds1307_init(&s_rtc, DS1307_I2C_ADDR));
    poll_rtc();
    poll_sensor();
    ESP_ERROR_CHECK(history_init(HISTORY_DEFAULT_CAPACITY));
    ESP_ERROR_CHECK(encoder_init(&encoder_cfg));
    ESP_ERROR_CHECK(uart_cmd_init());
    ESP_ERROR_CHECK(sound_init(PIN_BUZZER));
    sound_play(SOUND_BOOT);
    ESP_LOGI(TAG, "ready: %u-record history, type HELP for commands",
             (unsigned)history_capacity());

    int64_t next_rtc_us = 0;
    int64_t next_sensor_us = 0;
    int64_t next_frame_us = 0;
    for (;;) {
        /* Sleep here until the knob moves, the next frame is due or the tick
           expires. A running dump paces the loop by itself, waiting for the
           UART to drain. */
        enc_event_t ev;
        int64_t until_frame_us = next_frame_us - esp_timer_get_time();
        TickType_t wait = 0;
        if (!app.dumping && until_frame_us > 0) {
            /* Rounded up to whole ticks, so the loop sleeps rather than spins. */
            const int64_t tick_us = portTICK_PERIOD_MS * 1000;
            int64_t ticks = (until_frame_us + tick_us - 1) / tick_us;
            wait = ticks < pdMS_TO_TICKS(LOOP_TICK_MS) ? (TickType_t)ticks : pdMS_TO_TICKS(LOOP_TICK_MS);
        }
        while (encoder_get_event(&ev, wait)) {
            on_encoder(ev);
            wait = 0;
        }

        uart_cmd_t cmd;
        while (uart_cmd_poll(&cmd)) {
            on_uart(&cmd);
        }

        int64_t now = esp_timer_get_time();
        if (now >= next_rtc_us) {
            next_rtc_us = now + RTC_POLL_US;
            poll_rtc();
        }
        if (now >= next_sensor_us) {
            next_sensor_us = now + SENSOR_POLL_US;
            poll_display();
            poll_sensor();
        }
        /* The screen is redrawn once per frame and never in between: a
           flush takes about 24 ms of bus time. */
        bool frame_due = now >= next_frame_us;
        if (frame_due) {
            /* Stay on the frame grid; start afresh only after falling a whole
               frame behind (a long DUMP pass, a slow bus). */
            next_frame_us += FRAME_US;
            if (next_frame_us <= now) {
                next_frame_us = now + FRAME_US;
            }
            app.frame++;
            if (app.mode == UI_SPLASH && app.frame - app.mode_frame >= SPLASH_FRAMES) {
                set_mode(UI_BROWSE);
            }
            if (app.toast != NULL && app.frame - app.toast_frame >= TOAST_FRAMES) {
                app.toast = NULL;
            }
        }
        log_if_due(now);
        check_idle(now);
        if (app.dumping) {
            dump_step();
        }

        if (frame_due) {
            render();
        }
    }
}
