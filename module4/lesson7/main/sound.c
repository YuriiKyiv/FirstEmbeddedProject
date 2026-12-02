#include "sound.h"

#include "buzzer.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

/* Pitches in Hz. */
enum {
    REST = 0,
    A4 = 440,
    C5 = 523, D5 = 587, E5 = 659, G5 = 784, A5 = 880, B5 = 988,
    C6 = 1047, D6 = 1175, E6 = 1319, G6 = 1568, A6 = 1760,
    BUZZ = 150, /* a low growl for bad news */
};

/* ------------------------------------------------------------ sound effects */

static const buzzer_note_t SFX_BOOT[] = {{C5, 90}, {E5, 90}, {G5, 90}, {C6, 90}, {G5, 90}, {C6, 220}};
static const buzzer_note_t SFX_START[] = {{G5, 60}, {C6, 60}, {E6, 60}, {G6, 140}};
static const buzzer_note_t SFX_TICK[] = {{G6, 15}};
static const buzzer_note_t SFX_BUMP[] = {{BUZZ, 40}};
static const buzzer_note_t SFX_NEXT[] = {{E6, 40}};
static const buzzer_note_t SFX_BACK[] = {{E5, 50}, {C5, 90}};
static const buzzer_note_t SFX_OK[] = {{G5, 70}, {C6, 70}, {E6, 150}};
static const buzzer_note_t SFX_WARN[] = {{A5, 60}, {REST, 30}, {A5, 60}};
static const buzzer_note_t SFX_ERASE[] = {{A5, 45}, {E5, 45}, {A4, 45}, {330, 45}, {220, 45}, {BUZZ, 160}};
static const buzzer_note_t SFX_COIN[] = {{B5, 30}, {E6, 80}};
static const buzzer_note_t SFX_ERROR[] = {{BUZZ, 140}, {REST, 70}, {BUZZ, 140}};
static const buzzer_note_t SFX_IDLE[] = {{C5, 50}, {A4, 110}};

static const struct {
    const buzzer_note_t *notes;
    size_t count;
} s_sounds[SOUND_COUNT] = {
    [SOUND_BOOT] = {SFX_BOOT, COUNT(SFX_BOOT)},     [SOUND_START] = {SFX_START, COUNT(SFX_START)},
    [SOUND_TICK] = {SFX_TICK, COUNT(SFX_TICK)},     [SOUND_BUMP] = {SFX_BUMP, COUNT(SFX_BUMP)},
    [SOUND_NEXT] = {SFX_NEXT, COUNT(SFX_NEXT)},     [SOUND_BACK] = {SFX_BACK, COUNT(SFX_BACK)},
    [SOUND_OK] = {SFX_OK, COUNT(SFX_OK)},           [SOUND_WARN] = {SFX_WARN, COUNT(SFX_WARN)},
    [SOUND_ERASE] = {SFX_ERASE, COUNT(SFX_ERASE)},  [SOUND_COIN] = {SFX_COIN, COUNT(SFX_COIN)},
    [SOUND_ERROR] = {SFX_ERROR, COUNT(SFX_ERROR)},  [SOUND_IDLE] = {SFX_IDLE, COUNT(SFX_IDLE)},
};

/* ------------------------------------------------- one voice for each screen */

/* Menu items climb a pentatonic scale, so the ear tells where the knob is. */
static const buzzer_note_t MENU_NOTES[] = {{C5, 35}, {D5, 35}, {E5, 35}, {G5, 35}, {A5, 35}};

/* A screen opens with its own note, then answers it higher up. */
static const buzzer_note_t OPEN_MAIN[] = {{C5, 50}, {G5, 50}, {C6, 110}};
static const buzzer_note_t OPEN_HISTORY[] = {{D5, 50}, {A5, 50}, {D6, 110}};
static const buzzer_note_t OPEN_INTERVAL[] = {{E5, 50}, {B5, 50}, {E6, 110}};
static const buzzer_note_t OPEN_SET_TIME[] = {{G5, 50}, {D6, 50}, {G6, 110}};
/* ...except the dangerous one, which sounds an alarm. */
static const buzzer_note_t OPEN_CLEAR[] = {{A5, 90}, {REST, 50}, {A5, 90}, {REST, 50}, {A5, 160}};

static const struct {
    const buzzer_note_t *notes;
    size_t count;
} s_open[] = {
    {OPEN_MAIN, COUNT(OPEN_MAIN)},         {OPEN_HISTORY, COUNT(OPEN_HISTORY)},
    {OPEN_INTERVAL, COUNT(OPEN_INTERVAL)}, {OPEN_SET_TIME, COUNT(OPEN_SET_TIME)},
    {OPEN_CLEAR, COUNT(OPEN_CLEAR)},
};

static const buzzer_note_t STEP_NOTES[] = {
    {C5, 30}, {D5, 30}, {E5, 30}, {G5, 30}, {A5, 30}, {C6, 30}, {D6, 30}, {E6, 30}, {G6, 30}, {A6, 30},
};

/* Index into a table, held at its ends. */
static size_t clamp_index(int i, size_t count)
{
    return i < 0 ? 0 : (size_t)i >= count ? count - 1 : (size_t)i;
}

esp_err_t sound_init(int buzzer_gpio)
{
    return buzzer_init(buzzer_gpio);
}

void sound_play(sound_t sound)
{
    if (sound < SOUND_COUNT) {
        buzzer_play(s_sounds[sound].notes, s_sounds[sound].count);
    }
}

void sound_menu(int item)
{
    buzzer_play(&MENU_NOTES[clamp_index(item, COUNT(MENU_NOTES))], 1);
}

void sound_open(int item)
{
    size_t i = clamp_index(item, COUNT(s_open));
    buzzer_play(s_open[i].notes, s_open[i].count);
}

void sound_step(int step)
{
    buzzer_play(&STEP_NOTES[clamp_index(step, COUNT(STEP_NOTES))], 1);
}
