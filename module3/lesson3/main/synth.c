#include "synth.h"

#define KEY_MASK ((uint8_t)((1u << SYNTH_KEYS) - 1))

void synth_reset(synth_t *s)
{
    s->current = -1;
}

void synth_init(synth_t *s, player_output_t out, const uint16_t freqs[SYNTH_KEYS])
{
    s->out = out;
    for (int i = 0; i < SYNTH_KEYS; i++) {
        s->freqs[i] = freqs[i];
    }
    synth_reset(s);
}

bool synth_has_input(uint8_t held_mask)
{
    return (held_mask & KEY_MASK) != 0;
}

int synth_tick(synth_t *s, uint8_t held_mask)
{
    int wanted = -1;
    for (int i = 0; i < SYNTH_KEYS; i++) {
        if (held_mask & (1u << i)) {
            wanted = i;
            break;
        }
    }

    if (wanted != s->current) {
        // Звук змінюємо лише тоді, коли змінилася клавіша: tone_on на кожну
        // нову ноту, tone_off — коли все відпущено.
        if (wanted < 0) {
            s->out.tone_off(s->out.ctx);
        } else {
            s->out.tone_on(s->out.ctx, s->freqs[wanted]);
        }
        s->current = wanted;
    }
    return s->current;
}
