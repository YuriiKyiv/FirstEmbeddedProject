// Синтезатор на кілька клавіш: кожній кнопці відповідає нота, нота звучить,
// поки кнопку тримають. Стан оновлюється раз на тік (PLAYER_TICK_MS), тому
// опитування кнопок на тіку водночас фільтрує брязкіт контактів.
// Модуль не залежить від ESP-IDF і перевіряється на хості.
#ifndef SYNTH_H
#define SYNTH_H

#include <stdbool.h>
#include <stdint.h>

#include "player.h"

#define SYNTH_KEYS 3   // C, D, E

typedef struct {
    player_output_t out;
    uint16_t freqs[SYNTH_KEYS];
    int      current;   // клавіша, що звучить, або -1
} synth_t;

void synth_init(synth_t *s, player_output_t out, const uint16_t freqs[SYNTH_KEYS]);

// Забути, що звучало: викликати, коли зумер забирає хтось інший (демо-плеєр),
// інакше повторне натискання тієї ж клавіші не ввімкне звук знову.
void synth_reset(synth_t *s);

// Викликати раз на тік. held_mask: біт i = кнопка клавіші i натиснута.
// Якщо натиснуто кілька клавіш, звучить та, що з меншим індексом (нижча нота).
// Повертає індекс клавіші, що звучить після цього тіка, або -1 для тиші.
int synth_tick(synth_t *s, uint8_t held_mask);

// Чи натиснута хоч одна клавіша (зайві біти маски не рахуються).
bool synth_has_input(uint8_t held_mask);

#endif // SYNTH_H
