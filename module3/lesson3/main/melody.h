// Партитура для плеєра: масив нот у тіках по PLAYER_TICK_MS.
#ifndef MELODY_H
#define MELODY_H

#include <stddef.h>

#include "player.h"

// Jingle Bells, перша фраза: E E E | E E E | E G C D E, у кінці — пауза 2 с.
extern const player_note_t melody_jingle_bells[];
extern const size_t melody_jingle_bells_len;

#endif // MELODY_H
