// Неблокуючий плеєр нот для зумера: автомат станів, який просувається
// на один крок за кожен виклик player_tick(). Модуль не залежить від
// ESP-IDF і FreeRTOS, тому його можна зібрати й перевірити на хості.
#ifndef PLAYER_H
#define PLAYER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PLAYER_TICK_MS 50   // період виклику player_tick()
#define PLAYER_REST    0    // частота 0 = пауза

typedef struct {
    uint16_t freq_hz;  // частота ноти або PLAYER_REST
    uint8_t  ticks;    // тривалість у тіках по PLAYER_TICK_MS (0 рахується як 1)
} player_note_t;

// Вихід на «залізо». tone_on викликається на початку кожної ноти (навіть якщо
// частота та сама), tone_off — лише коли звук справді треба вимкнути.
typedef struct {
    void (*tone_on)(void *ctx, uint32_t freq_hz);
    void (*tone_off)(void *ctx);
    void *ctx;
} player_output_t;

typedef struct {
    player_output_t out;
    const player_note_t *notes;
    size_t count;
    size_t index;        // наступна нота, яку треба завантажити
    uint8_t ticks_left;  // скільки тіків лишилося в поточній ноті
    uint8_t cur_ticks;   // повна тривалість поточної ноти
    bool playing;
    bool sounding;       // чи зараз увімкнений звук
} player_t;

void player_init(player_t *p, player_output_t out);

// Починає мелодію з першої ноти. Перша нота зазвучить у наступному тіку.
void player_start(player_t *p, const player_note_t *notes, size_t count);

// Негайно вимикає звук і зупиняє відтворення.
void player_stop(player_t *p);

// Викликати раз на PLAYER_TICK_MS. Повертає true для кожного тіка мелодії
// і false на першому тіку після неї (тоді ж вимикає звук і зупиняється).
// Останній тік кожної ноти довжиною ≥ 2 тіків — тиша, щоб однакові сусідні
// ноти (E E E) не зливалися в один довгий звук.
bool player_tick(player_t *p);

bool player_is_playing(const player_t *p);

#endif // PLAYER_H
