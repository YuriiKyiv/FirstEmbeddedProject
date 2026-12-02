#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    ENC_CW,    /* one detent clockwise */
    ENC_CCW,   /* one detent counter-clockwise */
    ENC_PRESS, /* button pressed (debounced) */
} enc_event_t;

typedef struct {
    int pin_a;  /* CLK */
    int pin_b;  /* DT */
    int pin_sw; /* push button, active low */
} encoder_config_t;

/**
 * Start decoding. All three pins get internal pull-ups, so a bare encoder
 * with its common pin on GND works as well as a module.
 */
esp_err_t encoder_init(const encoder_config_t *cfg);

/** Wait up to `timeout` for the next event. Returns false on timeout. */
bool encoder_get_event(enc_event_t *ev, TickType_t timeout);

#ifdef __cplusplus
}
#endif
