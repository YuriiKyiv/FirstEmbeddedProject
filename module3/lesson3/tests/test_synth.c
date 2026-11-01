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
    tick(&s, 1u << 0); tick(&s, 1u << 0); tick(&s, 1u << 0); tick(&s, 0); tick(&s, 0);
    check("утримання кнопки = одна нота", "+262 . . - . ");

    // 2. Перехід з C на D без відпускання: частота змінюється без тиші.
    tick(&s, 1u << 0); tick(&s, 1u << 1); tick(&s, 0);
    check("зміна клавіші на льоту", "+262 +294 - ");

    // 3. Кілька кнопок одночасно: звучить нижча (C), після відпускання C — E.
    tick(&s, (1u << 0) | (1u << 2)); tick(&s, 1u << 2); tick(&s, 0);
    check("пріоритет нижчої ноти", "+262 +330 - ");

    // 4. Натискання з клавіатури на 2 тіки: звучить два тіки, третій — тиша.
    synth_press(&s, 1, 2);
    int c1 = tick(&s, 0); int c2 = tick(&s, 0); int c3 = tick(&s, 0);
    check("натискання з клавіатури на 2 тіки", "+294 . - ");
    if (c1 != 1 || c2 != 1 || c3 != -1) {
        printf("FAIL synth_tick має повертати індекс клавіші (1,1,-1), а не %d,%d,%d\n", c1, c2, c3);
        g_failures++;
    }

    // 5. Повторне натискання тієї ж клавіші, поки вона звучить: перше натискання
    //    дограє свої 3 тіки, далі тік тиші, потім нота знову на повні 3 тіки.
    synth_press(&s, 0, 3);
    tick(&s, 0);
    synth_press(&s, 0, 3);
    for (int i = 0; i < 8; i++) tick(&s, 0);
    check("повтор тієї ж ноти чутно окремо", "+262 . . - +262 . . - . ");

    // 6. Клавіатурне натискання і фізична кнопка разом: тиша лише коли відпущено все.
    synth_press(&s, 2, 1);
    tick(&s, 1u << 2); tick(&s, 1u << 2); tick(&s, 0);
    check("клавіатура + кнопка", "+330 . - ");

    // 7. synth_has_input бачить і кнопки, і клавіатурні натискання, але не зайві біти.
    bool a = synth_has_input(&s, 0);
    bool c = synth_has_input(&s, 1u << 1);
    bool x = synth_has_input(&s, 1u << 3);
    synth_press(&s, 0, 1);
    bool b = synth_has_input(&s, 0);
    int stray = synth_tick(&s, 1u << 3);
    tick(&s, 0); tick(&s, 0);
    g_log[0] = '\0';
    if (a || !b || !c || x || stray != 0) {
        printf("FAIL synth_has_input: %d %d %d %d, зайвий біт -> %d (очікувано 0 1 1 0, 0)\n", a, b, c, x, stray);
        g_failures++;
    } else {
        printf("ok   synth_has_input\n");
    }

    // 8. Некоректна клавіша ігнорується.
    synth_press(&s, 7, 2);
    synth_press(&s, -1, 2);
    tick(&s, 0);
    check("некоректна клавіша ігнорується", ". ");

    // 9. Два символи в одному опитуванні ("cd"): жоден не губиться, D грає після C.
    synth_press(&s, 0, 2);
    synth_press(&s, 1, 2);
    for (int i = 0; i < 6; i++) tick(&s, 0);
    check("швидкий набір: натискання по черзі", "+262 . +294 . - . ");

    // 10. Після synth_reset та сама клавіша знову вмикає звук (інакше після демо
    //     утримання кнопки, яка звучала до нього, мовчало б).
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
