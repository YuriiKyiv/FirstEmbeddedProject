#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** One note of a melody; freq_hz == 0 is a pause. */
typedef struct {
    uint16_t freq_hz;
    uint16_t ms;
} buzzer_note_t;

/* Range a note may have: limits of the PWM timer at the resolution used. */
#define BUZZER_FREQ_MIN_HZ 100
#define BUZZER_FREQ_MAX_HZ 10000

/**
 * Set up a passive (generator-less) piezo buzzer on `gpio`: the pin outputs a
 * square wave of the note's frequency.
 */
esp_err_t buzzer_init(int gpio);

/**
 * Start playing a melody and return at once; the notes are sequenced in the
 * background. A melody already playing is cut off. `notes` is not copied and
 * must stay valid while it plays, so use static arrays.
 */
void buzzer_play(const buzzer_note_t *notes, size_t count);

void buzzer_stop(void);

#ifdef __cplusplus
}
#endif
