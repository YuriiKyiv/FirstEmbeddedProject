#include "buzzer.h"

#include <stdbool.h>
#include "driver/ledc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define PWM_MODE       LEDC_LOW_SPEED_MODE
#define PWM_TIMER      LEDC_TIMER_0
#define PWM_CHANNEL    LEDC_CHANNEL_0
#define PWM_RESOLUTION LEDC_TIMER_10_BIT
#define PWM_DUTY_ON    512 /* 50 % of 2^10: the loudest a square wave gets */

static SemaphoreHandle_t s_lock; /* guards the melody state and the PWM */
static esp_timer_handle_t s_timer;
static const buzzer_note_t *s_notes;
static size_t s_count;
static size_t s_next;

static void silence(void)
{
    ledc_set_duty(PWM_MODE, PWM_CHANNEL, 0);
    ledc_update_duty(PWM_MODE, PWM_CHANNEL);
}

/* Sound the next note and arm the timer for its end. Call with s_lock held. */
static void play_next(void)
{
    if (s_next >= s_count) {
        silence();
        return;
    }
    const buzzer_note_t *note = &s_notes[s_next++];
    bool audible = note->freq_hz >= BUZZER_FREQ_MIN_HZ && note->freq_hz <= BUZZER_FREQ_MAX_HZ;
    if (audible && ledc_set_freq(PWM_MODE, PWM_TIMER, note->freq_hz) == ESP_OK) {
        ledc_set_duty(PWM_MODE, PWM_CHANNEL, PWM_DUTY_ON);
        ledc_update_duty(PWM_MODE, PWM_CHANNEL);
    } else {
        silence(); /* a pause, or a pitch the timer cannot produce */
    }
    esp_timer_start_once(s_timer, (uint64_t)note->ms * 1000);
}

static void note_ended_cb(void *arg)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    play_next();
    xSemaphoreGive(s_lock);
}

esp_err_t buzzer_init(int gpio)
{
    if (s_lock) {
        return ESP_ERR_INVALID_STATE;
    }
    const ledc_timer_config_t timer_cfg = {
        .speed_mode = PWM_MODE,
        .duty_resolution = PWM_RESOLUTION,
        .timer_num = PWM_TIMER,
        .freq_hz = 1000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    const ledc_channel_config_t channel_cfg = {
        .gpio_num = gpio,
        .speed_mode = PWM_MODE,
        .channel = PWM_CHANNEL,
        .timer_sel = PWM_TIMER,
        .duty = 0, /* silent until a melody starts */
    };
    const esp_timer_create_args_t timer_args = {
        .callback = note_ended_cb,
        .name = "buzzer",
    };

    esp_err_t err = ledc_timer_config(&timer_cfg);
    if (err == ESP_OK) {
        err = ledc_channel_config(&channel_cfg);
    }
    if (err == ESP_OK) {
        err = esp_timer_create(&timer_args, &s_timer);
    }
    if (err != ESP_OK) {
        return err;
    }
    s_lock = xSemaphoreCreateMutex();
    return s_lock ? ESP_OK : ESP_ERR_NO_MEM;
}

void buzzer_play(const buzzer_note_t *notes, size_t count)
{
    if (!s_lock) {
        return; /* not initialised: stay quiet rather than crash */
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_timer_stop(s_timer); /* fails harmlessly when nothing is playing */
    s_notes = notes;
    s_count = notes ? count : 0;
    s_next = 0;
    play_next();
    xSemaphoreGive(s_lock);
}

void buzzer_stop(void)
{
    buzzer_play(NULL, 0);
}
