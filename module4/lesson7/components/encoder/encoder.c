#include "encoder.h"

#include <stdint.h>
#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/queue.h"

#define EVENT_QUEUE_LEN     16
#define BUTTON_POLL_US      5000
#define BUTTON_STABLE_POLLS 4 /* 20 ms of an unchanged level */

/* Both contacts are open (pulled high) while the knob rests in a detent. */
#define STATE_DETENT 0x3

/*
 * Quadrature step for a transition, indexed by (previous << 2) | current,
 * where a state is (A << 1) | B. Clockwise is 11 -> 01 -> 00 -> 10 -> 11.
 * Invalid transitions (both bits changed, or none) count as 0, so contact
 * bounce cancels itself out as a +1/-1 pair.
 */
static const int8_t s_step[16] = {
     0, -1, +1,  0,
    +1,  0,  0, -1,
    -1,  0,  0, +1,
     0, +1, -1,  0,
};

static encoder_config_t s_cfg;
static QueueHandle_t s_queue;
static uint8_t s_prev_state;
static int8_t s_steps;

static bool s_button_pressed;
static uint8_t s_button_polls;

static uint8_t read_state(void)
{
    return (uint8_t)((gpio_get_level(s_cfg.pin_a) << 1) | gpio_get_level(s_cfg.pin_b));
}

static void rotation_isr(void *arg)
{
    uint8_t state = read_state();
    s_steps += s_step[(s_prev_state << 2) | state];
    s_prev_state = state;
    if (state != STATE_DETENT) {
        return;
    }

    /* A detent is 4 steps; accept 2+ so one missed edge does not lose it. */
    BaseType_t woken = pdFALSE;
    if (s_steps >= 2 || s_steps <= -2) {
        enc_event_t ev = s_steps > 0 ? ENC_CW : ENC_CCW;
        xQueueSendFromISR(s_queue, &ev, &woken);
    }
    s_steps = 0;
    portYIELD_FROM_ISR(woken);
}

static void button_poll_cb(void *arg)
{
    bool pressed = gpio_get_level(s_cfg.pin_sw) == 0;
    if (pressed == s_button_pressed) {
        s_button_polls = 0;
        return;
    }
    if (++s_button_polls < BUTTON_STABLE_POLLS) {
        return;
    }
    s_button_pressed = pressed;
    s_button_polls = 0;
    if (pressed) {
        enc_event_t ev = ENC_PRESS;
        xQueueSend(s_queue, &ev, 0);
    }
}

esp_err_t encoder_init(const encoder_config_t *cfg)
{
    if (s_queue) {
        return ESP_ERR_INVALID_STATE;
    }
    s_cfg = *cfg;
    s_queue = xQueueCreate(EVENT_QUEUE_LEN, sizeof(enc_event_t));
    if (!s_queue) {
        return ESP_ERR_NO_MEM;
    }

    const gpio_config_t rotation_pins = {
        .pin_bit_mask = (1ULL << cfg->pin_a) | (1ULL << cfg->pin_b),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    const gpio_config_t button_pin = {
        .pin_bit_mask = 1ULL << cfg->pin_sw,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&rotation_pins);
    if (err == ESP_OK) {
        err = gpio_config(&button_pin);
    }
    if (err != ESP_OK) {
        return err;
    }
    s_prev_state = read_state();

    err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) { /* already installed is fine */
        return err;
    }
    err = gpio_isr_handler_add(cfg->pin_a, rotation_isr, NULL);
    if (err == ESP_OK) {
        err = gpio_isr_handler_add(cfg->pin_b, rotation_isr, NULL);
    }
    if (err != ESP_OK) {
        return err;
    }

    const esp_timer_create_args_t timer_args = {
        .callback = button_poll_cb,
        .name = "enc_button",
    };
    esp_timer_handle_t timer;
    err = esp_timer_create(&timer_args, &timer);
    if (err != ESP_OK) {
        return err;
    }
    return esp_timer_start_periodic(timer, BUTTON_POLL_US);
}

bool encoder_get_event(enc_event_t *ev, TickType_t timeout)
{
    return xQueueReceive(s_queue, ev, timeout) == pdTRUE;
}
