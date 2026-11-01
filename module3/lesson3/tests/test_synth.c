// Перевірка синтезатора на хості. Журнал подій той самий, що й у test_player.c:
// "+<Гц>" — tone_on, "-" — tone_off, "." — без змін; один запис на тік.
#include <stdio.h>
#include <string.h>

#include "synth.h"

static char g_log[256];
static int g_failures;

static void log_on(void *ctx, uint32_t freq_hz)
{
    (void)ctx;
    char buf[16];
    snprintf(buf, sizeof buf, "+%u", (unsigned)freq_hz);
    strcat(g_log, buf);
}

static void log_off(void *ctx)
{
    (void)ctx;
    strcat(g_log, "-");
}

static const player_output_t g_out = { log_on, log_off, NULL };
static const uint16_t g_freqs[SYNTH_KEYS] = { 262, 294, 330 };

// Один тік із заданою маскою кнопок; дописує "." якщо подій не було.
static int tick(synth_t *s, uint8_t held)
{
    size_t before = strlen(g_log);
    int cur = synth_tick(s, held);
    if (strlen(g_log) == before) {
        strcat(g_log, ".");
    }
    strcat(g_log, " ");
    return cur;
}

static void check(const char *name, const char *expected)
{
    if (strcmp(g_log, expected) != 0) {
        printf("FAIL %s\n  очікувано: \"%s\"\n  отримано:  \"%s\"\n", name, expected, g_log);
        g_failures++;
    } else {
        printf("ok   %s\n", name);
    }
    g_log[0] = '\0';
}

int main(void)
{
    synth_t s;
    synth_init(&s, g_out, g_freqs);

    // 1. Кнопка C утримується три тіки, потім відпущена: один tone_on, один tone_off.
    int c1 = tick(&s, 1u << 0); tick(&s, 1u << 0); tick(&s, 1u << 0); int c4 = tick(&s, 0); tick(&s, 0);
    check("утримання кнопки = одна нота", "+262 . . - . ");
    if (c1 != 0 || c4 != -1) {
        printf("FAIL synth_tick має повертати індекс клавіші (0, -1), а не %d, %d\n", c1, c4);
        g_failures++;
    }

    // 2. Перехід з C на D без відпускання: частота змінюється без тиші.
    tick(&s, 1u << 0); tick(&s, 1u << 1); tick(&s, 0);
    check("зміна клавіші на льоту", "+262 +294 - ");

    // 3. Кілька кнопок одночасно: звучить нижча (C), після відпускання C — E.
    tick(&s, (1u << 0) | (1u << 2)); tick(&s, 1u << 2); tick(&s, 0);
    check("пріоритет нижчої ноти", "+262 +330 - ");

    // 4. Дві однакові ноти поспіль: між ними має бути відпускання, і воно чутне.
    tick(&s, 1u << 1); tick(&s, 1u << 1); tick(&s, 0); tick(&s, 1u << 1); tick(&s, 0);
    check("повтор тієї ж ноти через відпускання", "+294 . - +294 - ");

    // 5. Зайві біти маски не є натисканням і не вмикають звук.
    bool a = synth_has_input(0);
    bool b = synth_has_input(1u << 1);
    bool x = synth_has_input(1u << 3);
    int stray = tick(&s, 1u << 3);
    check("зайвий біт маски ігнорується", ". ");
    if (a || !b || x || stray != -1) {
        printf("FAIL synth_has_input: %d %d %d, зайвий біт -> %d (очікувано 0 1 0, -1)\n", a, b, x, stray);
        g_failures++;
    } else {
        printf("ok   synth_has_input\n");
    }

    // 6. Після synth_reset та сама клавіша знову вмикає звук (інакше після демо
    //    утримання кнопки, яка звучала до нього, мовчало б).
    tick(&s, 1u << 2);
    g_log[0] = '\0';
    synth_reset(&s);
    tick(&s, 1u << 2); tick(&s, 0);
    check("після reset нота вмикається знову", "+330 - ");

    if (g_failures) {
        printf("%d перевірок не пройшло\n", g_failures);
        return 1;
    }
    printf("усі перевірки синтезатора пройдено\n");
    return 0;
}
