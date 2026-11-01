#include <fcntl.h>
#include <inttypes.h>
#include <unistd.h>

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/usb_serial_jtag.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "melody.h"
#include "player.h"
#include "synth.h"

#define BUZZER_PIN      GPIO_NUM_2
#define HEARTBEAT_PIN   GPIO_NUM_4
static const gpio_num_t s_key_pins[SYNTH_KEYS] = { GPIO_NUM_5, GPIO_NUM_6, GPIO_NUM_7 };
static const uint16_t   s_key_freqs[SYNTH_KEYS] = { 262, 294, 330 };
static const char       s_key_names[SYNTH_KEYS] = { 'C', 'D', 'E' };

#define LEDC_MODE       LEDC_LOW_SPEED_MODE
#define LEDC_TIMER      LEDC_TIMER_0
#define LEDC_CHANNEL    LEDC_CHANNEL_0
#define LEDC_DUTY_RES   LEDC_TIMER_10_BIT
#define LEDC_DUTY_ON    512

#define TICK_US         (PLAYER_TICK_MS * 1000)
#define HEARTBEAT_TICKS (500 / PLAYER_TICK_MS)
#define KEY_TAP_TICKS   (200 / PLAYER_TICK_MS)
#define SEQ_IDLE_TICKS  (1000 / PLAYER_TICK_MS)

static const char *TAG = "buzzer_synth";

static player_t s_player;
static synth_t  s_synth;
static uint32_t s_ticks;
static uint32_t s_pass;
static uint32_t s_pass_start;
static int64_t  s_max_tick_us;
static int      s_led_level;
static bool     s_replay_request;
static int      s_synth_current = -1;
static char     s_seq[96];
static size_t   s_seq_len;
static uint8_t  s_idle_ticks;

static void buzzer_tone_on(void *ctx, uint32_t freq_hz)
{
    (void)ctx;
    ESP_ERROR_CHECK(ledc_set_freq(LEDC_MODE, LEDC_TIMER, freq_hz));
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_MODE, LEDC_CHANNEL, LEDC_DUTY_ON));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_MODE, LEDC_CHANNEL));
    ESP_LOGI(TAG, "t=%" PRIu32 " мс  нота %" PRIu32 " Гц", s_ticks * PLAYER_TICK_MS, freq_hz);
}

static void buzzer_tone_off(void *ctx)
{
    (void)ctx;

    ESP_ERROR_CHECK(ledc_set_duty(LEDC_MODE, LEDC_CHANNEL, 0));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_MODE, LEDC_CHANNEL));
}

static void buzzer_init(void)
{
    ledc_timer_config_t timer = {
        .speed_mode      = LEDC_MODE,
        .timer_num       = LEDC_TIMER,
        .duty_resolution = LEDC_DUTY_RES,
        .freq_hz         = 440,
        .clk_cfg         = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    ledc_channel_config_t channel = {
        .speed_mode = LEDC_MODE,
        .channel    = LEDC_CHANNEL,
        .timer_sel  = LEDC_TIMER,
        .gpio_num   = BUZZER_PIN,
        .duty       = 0,
        .hpoint     = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
}

static void keys_init(void)
{
    uint64_t mask = 0;
    for (int i = 0; i < SYNTH_KEYS; i++) {
        mask |= 1ULL << s_key_pins[i];
    }
    gpio_config_t io = {
        .pin_bit_mask = mask,
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));
}

static uint8_t keys_read(void)
{
    uint8_t mask = 0;
    for (int i = 0; i < SYNTH_KEYS; i++) {
        if (gpio_get_level(s_key_pins[i]) == 0) {
            mask |= (uint8_t)(1u << i);
        }
    }
    return mask;
}

static void heartbeat_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << HEARTBEAT_PIN,
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));
    ESP_ERROR_CHECK(gpio_set_level(HEARTBEAT_PIN, 0));
}

static bool s_usb_console_ok;

static void console_init(void)
{

    int flags = fcntl(STDIN_FILENO, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK);
    }

    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    esp_err_t err = usb_serial_jtag_driver_install(&cfg);
    s_usb_console_ok = (err == ESP_OK);
    if (!s_usb_console_ok) {
        ESP_LOGW(TAG, "Драйвер USB-Serial-JTAG не встановлено (%s)", esp_err_to_name(err));
    }
}

static void console_handle(const uint8_t *buf, int n)
{
    for (int i = 0; i < n; i++) {
        switch (buf[i]) {
        case 'c': case 'C': synth_press(&s_synth, 0, KEY_TAP_TICKS); break;
        case 'd': case 'D': synth_press(&s_synth, 1, KEY_TAP_TICKS); break;
        case 'e': case 'E': synth_press(&s_synth, 2, KEY_TAP_TICKS); break;
        case 'p': case 'P': s_replay_request = true; break;
        default: break;
        }
    }
}

static void console_poll(void)
{
    uint8_t buf[16];
    int n = read(STDIN_FILENO, buf, sizeof buf);
    if (n > 0) {
        console_handle(buf, n);
    }
    if (s_usb_console_ok) {
        n = usb_serial_jtag_read_bytes(buf, sizeof buf, 0);
        if (n > 0) {
            console_handle(buf, n);
        }
    }
}

static void flush_sequence(void)
{
    if (s_seq_len > 0) {
        ESP_LOGI(TAG, "Зіграно: %s", s_seq);
        s_seq_len = 0;
    }
    s_idle_ticks = 0;
}

static void demo_start(void)
{
    flush_sequence();
    synth_reset(&s_synth);
    s_synth_current = -1;
    s_pass++;
    s_pass_start = s_ticks;
    ESP_LOGI(TAG, "Демо, прохід %" PRIu32 ": Jingle Bells", s_pass);
    player_start(&s_player, melody_jingle_bells, melody_jingle_bells_len);
    player_tick(&s_player);
}

static void synth_step(uint8_t held)
{
    int cur = synth_tick(&s_synth, held);
    if (cur != s_synth_current) {
        if (cur >= 0) {
            if (s_seq_len + 2 >= sizeof s_seq) {
                flush_sequence();
            }
            if (s_seq_len > 0) {
                s_seq[s_seq_len++] = ' ';
            }
            s_seq[s_seq_len++] = s_key_names[cur];
            s_seq[s_seq_len] = '\0';
        }
        s_synth_current = cur;
    }

    if (s_seq_len == 0) {
        return;
    }
    if (cur < 0 && !synth_has_input(&s_synth, held)) {
        if (++s_idle_ticks >= SEQ_IDLE_TICKS) {
            flush_sequence();
        }
    } else {
        s_idle_ticks = 0;
    }
}

static void on_tick(void *arg)
{
    (void)arg;
    int64_t started = esp_timer_get_time();
    s_ticks++;

    uint8_t held = keys_read();
    console_poll();
    bool want_synth = synth_has_input(&s_synth, held);

    if (s_ticks == 1) {
        demo_start();
    } else if (player_is_playing(&s_player) && want_synth) {
        player_stop(&s_player);
        ESP_LOGI(TAG, "Демо перервано: грає синтезатор");
    } else if (s_replay_request && !want_synth) {
        s_replay_request = false;
        demo_start();
    } else if (player_is_playing(&s_player)) {
        if (!player_tick(&s_player)) {
            ESP_LOGI(TAG, "Демо дограно за %" PRIu32 " тіків, найдовший тік %" PRId64 " мкс. "
                     "Синтезатор готовий: кнопки C/D/E або клавіші c, d, e; p — демо",
                     s_ticks - s_pass_start, s_max_tick_us);
        }
    } else {
        synth_step(held);
    }

    if (s_ticks % HEARTBEAT_TICKS == 0) {
        s_led_level = !s_led_level;
        gpio_set_level(HEARTBEAT_PIN, s_led_level);
    }

    int64_t spent = esp_timer_get_time() - started;
    if (spent > s_max_tick_us) {
        s_max_tick_us = spent;
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "Синтезатор на %d клавіші (C/D/E на GPIO%d/%d/%d), зумер на GPIO%d, тік %d мс",
             SYNTH_KEYS, s_key_pins[0], s_key_pins[1], s_key_pins[2], BUZZER_PIN, PLAYER_TICK_MS);

    buzzer_init();
    keys_init();
    heartbeat_init();
    console_init();

    player_output_t out = {
        .tone_on  = buzzer_tone_on,
        .tone_off = buzzer_tone_off,
        .ctx      = NULL,
    };
    player_init(&s_player, out);
    synth_init(&s_synth, out, s_key_freqs);

    const esp_timer_create_args_t tick_args = {
        .callback = on_tick,
        .arg      = NULL,
        .name     = "tick",
    };
    esp_timer_handle_t tick_timer;
    ESP_ERROR_CHECK(esp_timer_create(&tick_args, &tick_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(tick_timer, TICK_US));

    ESP_LOGI(TAG, "app_main() завершено; таймер працює далі");
}
