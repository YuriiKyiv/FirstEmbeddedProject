#pragma once

#include "esp_err.h"

/*
 * The station's sound effects, in the spirit of an 8-bit console: every
 * screen has a note or a jingle of its own. All calls return at once; a new
 * sound cuts off the one that is playing.
 */

typedef enum {
    SOUND_BOOT,  /* power-up jingle over the title screen */
    SOUND_START, /* the title screen was dismissed */
    SOUND_TICK,  /* a value changed */
    SOUND_BUMP,  /* the knob has nowhere further to go */
    SOUND_NEXT,  /* moved on to the next field */
    SOUND_BACK,  /* left a screen without changing anything */
    SOUND_OK,    /* a setting was saved */
    SOUND_WARN,  /* the dangerous answer is selected */
    SOUND_ERASE, /* the log was cleared */
    SOUND_COIN,  /* a record was logged */
    SOUND_ERROR, /* a device stopped responding */
    SOUND_IDLE,  /* gave up waiting and returned to the main screen */
    SOUND_COUNT,
} sound_t;

esp_err_t sound_init(int buzzer_gpio);

void sound_play(sound_t sound);

/** The signature note of menu item `item` (0-based), as the knob passes it. */
void sound_menu(int item);

/** The fanfare of the screen behind menu item `item`, as it opens. */
void sound_open(int item);

/** A note of a rising scale: the larger the value picked, the higher. */
void sound_step(int step);
