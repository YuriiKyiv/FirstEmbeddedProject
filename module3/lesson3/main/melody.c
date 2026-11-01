#include "melody.h"

// Перетворення мілісекунд у тіки з перевіркою на етапі компіляції, що значення
// вміщується в uint8_t (до 255 тіків = 12.75 с): інакше розмір масиву
// від'ємний, і компілятор видає помилку замість мовчазного переповнення.
#define T(ms) ((uint8_t)(sizeof(char[((ms) / PLAYER_TICK_MS <= 255) ? 1 : -1]) * ((ms) / PLAYER_TICK_MS)))

// Темп 120 BPM: чвертка = 500 мс
#define EIGHTH         T(250)
#define QUARTER        T(500)
#define DOTTED_QUARTER T(750)
#define HALF           T(1000)
#define WHOLE          T(2000)

// Частоти нот четвертої октави (Гц, округлені)
#define NOTE_C4 262
#define NOTE_D4 294
#define NOTE_E4 330
#define NOTE_F4 349
#define NOTE_G4 392
#define NOTE_A4 440
#define NOTE_B4 494
#define NOTE_C5 523

const player_note_t melody_jingle_bells[] = {
    {NOTE_E4, QUARTER}, {NOTE_E4, QUARTER}, {NOTE_E4, HALF},
    {NOTE_E4, QUARTER}, {NOTE_E4, QUARTER}, {NOTE_E4, HALF},
    {NOTE_E4, QUARTER}, {NOTE_G4, QUARTER}, {NOTE_C4, DOTTED_QUARTER},
    {NOTE_D4, EIGHTH},  {NOTE_E4, WHOLE},
    {PLAYER_REST, WHOLE},   // тиша перед повтором
};

const size_t melody_jingle_bells_len =
    sizeof(melody_jingle_bells) / sizeof(melody_jingle_bells[0]);
