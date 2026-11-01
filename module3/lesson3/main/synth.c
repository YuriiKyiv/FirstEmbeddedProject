#include "synth.h"

static bool any_timed(const synth_t *s)
{
    for (int i = 0; i < SYNTH_KEYS; i++) {
        if (s->timed[i] > 0) {
            return true;
        }
    }
    return false;
}

// Запускає натискання клавіші негайно.
static void start_timed(synth_t *s, int key, uint8_t ticks)
{
    s->timed[key] = ticks;
    if (key == s->current) {
        s->retrigger = true;
    }
}

void synth_reset(synth_t *s)
{
    for (int i = 0; i < SYNTH_KEYS; i++) {
        s->timed[i] = 0;
    }
    s->queue_len = 0;
    s->queue_ticks = 0;
    s->current = -1;
    s->retrigger = false;
}

void synth_init(synth_t *s, player_output_t out, const uint16_t freqs[SYNTH_KEYS])
{
    s->out = out;
    for (int i = 0; i < SYNTH_KEYS; i++) {
        s->freqs[i] = freqs[i];
    }
    synth_reset(s);
}

void synth_press(synth_t *s, int key, uint8_t ticks)
{
    if (key < 0 || key >= SYNTH_KEYS || ticks == 0) {
        return;
    }
    if (any_timed(s)) {
        // Попереднє натискання ще грає: ставимо в чергу, щоб жодна нота не загубилася.
        if (s->queue_len < SYNTH_QUEUE) {
            s->queue[s->queue_len++] = (uint8_t)key;
            s->queue_ticks = ticks;
        }
        return;
    }
    start_timed(s, key, ticks);
}

static uint8_t timed_mask(const synth_t *s)
{
    uint8_t mask = 0;
    for (int i = 0; i < SYNTH_KEYS; i++) {
        if (s->timed[i] > 0) {
            mask |= (uint8_t)(1u << i);
        }
    }
    return mask;
}

bool synth_has_input(const synth_t *s, uint8_t held_mask)
{
    return ((held_mask | timed_mask(s)) & ((1u << SYNTH_KEYS) - 1)) != 0;
}

int synth_tick(synth_t *s, uint8_t held_mask)
{
    if (s->retrigger) {
        // Тік тиші між двома однаковими нотами; сама нота ввімкнеться наступним
        // тіком і прозвучить повну тривалість натискання.
        s->retrigger = false;
        if (s->current >= 0) {
            s->out.tone_off(s->out.ctx);
            s->current = -1;
        }
        return -1;
    }

    uint8_t mask = (uint8_t)(held_mask | timed_mask(s));

    // Натискання з клавіатури «тримаються» задану кількість тіків.
    for (int i = 0; i < SYNTH_KEYS; i++) {
        if (s->timed[i] > 0) {
            s->timed[i]--;
        }
    }
    // Поточне натискання дограло: з наступного тіка грає перше з черги.
    if (!any_timed(s) && s->queue_len > 0) {
        int next = s->queue[0];
        for (int i = 1; i < s->queue_len; i++) {
            s->queue[i - 1] = s->queue[i];
        }
        s->queue_len--;
        start_timed(s, next, s->queue_ticks);
    }

    int wanted = -1;
    for (int i = 0; i < SYNTH_KEYS; i++) {
        if (mask & (1u << i)) {
            wanted = i;
            break;
        }
    }

    if (wanted != s->current) {
        if (wanted < 0) {
            s->out.tone_off(s->out.ctx);
        } else {
            s->out.tone_on(s->out.ctx, s->freqs[wanted]);
        }
        s->current = wanted;
    }
    return s->current;
}
