#include "player.h"

static void set_sound(player_t *p, uint32_t freq_hz)
{
    bool want_sound = (freq_hz != PLAYER_REST);

    if (want_sound) {
        // Нова нота: частота могла змінитися, тож tone_on викликаємо завжди.
        p->out.tone_on(p->out.ctx, freq_hz);
    } else if (p->sounding) {
        p->out.tone_off(p->out.ctx);
    }
    p->sounding = want_sound;
}

void player_init(player_t *p, player_output_t out)
{
    p->out = out;
    p->notes = NULL;
    p->count = 0;
    p->index = 0;
    p->ticks_left = 0;
    p->cur_ticks = 0;
    p->playing = false;
    p->sounding = false;
}

void player_start(player_t *p, const player_note_t *notes, size_t count)
{
    set_sound(p, PLAYER_REST);
    p->notes = notes;
    p->count = count;
    p->index = 0;
    p->ticks_left = 0;
    p->cur_ticks = 0;
    p->playing = (notes != NULL && count > 0);
}

void player_stop(player_t *p)
{
    set_sound(p, PLAYER_REST);
    p->playing = false;
    p->ticks_left = 0;
}

bool player_tick(player_t *p)
{
    if (!p->playing) {
        return false;
    }

    if (p->ticks_left == 0) {
        if (p->index >= p->count) {
            // Остання нота відіграла всі свої тіки: мелодію дограно.
            player_stop(p);
            return false;
        }
        // Завантажуємо наступну ноту.
        const player_note_t *note = &p->notes[p->index++];
        p->cur_ticks = (note->ticks == 0) ? 1 : note->ticks;
        p->ticks_left = p->cur_ticks;
        set_sound(p, note->freq_hz);
    } else if (p->ticks_left == 1 && p->cur_ticks > 1) {
        // Останній тік ноти — коротка тиша перед наступною нотою.
        set_sound(p, PLAYER_REST);
    }

    p->ticks_left--;
    return true;
}

bool player_is_playing(const player_t *p)
{
    return p->playing;
}
