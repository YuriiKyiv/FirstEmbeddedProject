// Перевірка автомата плеєра на хості. Замість LEDC — журнал подій:
// "+<Гц>" — tone_on, "-" — tone_off, "." — нічого не змінилося.
// Один запис журналу на один виклик player_tick().
#include <stdio.h>
#include <string.h>

#include "melody.h"
#include "player.h"

static char g_log[512];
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

// Крутить плеєр до завершення (або до max_ticks), записує, що сталося
// в кожному тіку, і повертає кількість тіків, у яких player_tick() дав true.
static int run(player_t *p, int max_ticks)
{
    int alive = 0;
    g_log[0] = '\0';
    for (int i = 0; i < max_ticks; i++) {
        size_t before = strlen(g_log);
        bool more = player_tick(p);
        if (strlen(g_log) == before) {
            strcat(g_log, ".");
        }
        strcat(g_log, " ");
        if (!more) {
            break;
        }
        alive++;
    }
    return alive;
}

static void check(const char *name, const char *expected, int alive, int expected_alive)
{
    if (strcmp(g_log, expected) != 0 || alive != expected_alive) {
        printf("FAIL %s\n  очікувано: \"%s\" (true x%d)\n  отримано:  \"%s\" (true x%d)\n",
               name, expected, expected_alive, g_log, alive);
        g_failures++;
    } else {
        printf("ok   %s\n", name);
    }
}

int main(void)
{
    player_t p;
    player_init(&p, g_out);

    // 1. Три однакові ноти: кожна звучить ticks-1 тіків і має тік тиші в кінці,
    //    тому E E E чути як три окремі ноти, а не один довгий звук.
    static const player_note_t same[] = { {330, 2}, {330, 2}, {330, 4} };
    player_start(&p, same, 3);
    int alive = run(&p, 32);
    check("однакові сусідні ноти розділені тишею",
          "+330 - +330 - +330 . . - . ", alive, 8);

    // 2. Пауза (freq 0) не вмикає звук; після паузи звук вмикається знову.
    static const player_note_t rest[] = { {262, 2}, {PLAYER_REST, 2}, {294, 2} };
    player_start(&p, rest, 3);
    alive = run(&p, 32);
    check("пауза між нотами",
          "+262 - . . +294 - . ", alive, 6);

    // 3. Нота довжиною 1 тік звучить увесь тік без тиші; наступна одразу
    //    перемикає частоту. Остання нота теж отримує повний тік, і лише
    //    наступний тік вимикає звук ("-") і повертає false.
    static const player_note_t shorts[] = { {262, 1}, {294, 1} };
    player_start(&p, shorts, 2);
    alive = run(&p, 32);
    check("ноти по одному тіку без розриву",
          "+262 +294 - ", alive, 2);

    // 4. ticks = 0 поводиться як 1.
    static const player_note_t zero[] = { {440, 0} };
    player_start(&p, zero, 1);
    alive = run(&p, 32);
    check("нульова тривалість = один тік", "+440 - ", alive, 1);

    // 5. player_stop посеред ноти вимикає звук; далі тіки нічого не роблять.
    static const player_note_t longnote[] = { {392, 10} };
    player_start(&p, longnote, 1);
    g_log[0] = '\0';
    player_tick(&p);
    player_stop(&p);
    strcat(g_log, " ");
    bool more = player_tick(&p);
    check("зупинка посеред ноти", "+392- ", more ? 1 : 0, 0);
    if (player_is_playing(&p)) {
        printf("FAIL після stop плеєр має бути зупинений\n");
        g_failures++;
    }

    // 6. Порожня мелодія не грає взагалі.
    player_start(&p, NULL, 0);
    alive = run(&p, 4);
    check("порожня мелодія", ". ", alive, 0);

    // 7. player_tick повертає true рівно стільки разів, скільки тіків у нотах:
    //    2+2+4 = 8. Після природного кінця подальші тіки мовчать і дають false.
    player_start(&p, same, 3);
    int total = 0;
    while (player_tick(&p)) {
        total++;
    }
    g_log[0] = '\0';
    bool again = player_tick(&p) || player_tick(&p);
    if (total != 8 || again || g_log[0] != '\0') {
        printf("FAIL тривалість мелодії: очікувано 8 тіків true, отримано %d; після кінця: %s \"%s\"\n",
               total, again ? "true" : "false", g_log);
        g_failures++;
    } else {
        printf("ok   тривалість мелодії = сума тривалостей нот, після кінця тиша\n");
    }

    // 8. Повторний старт після природного кінця (так робить main.c) і старт
    //    посеред ноти, що звучить: старий звук вимикається до нової ноти.
    player_start(&p, same, 3);
    alive = run(&p, 32);
    g_log[0] = '\0';
    player_start(&p, longnote, 1);
    player_tick(&p);                 // +392
    player_start(&p, shorts, 2);     // звук ще йде -> "-"
    player_tick(&p);                 // +262
    check("перезапуск після кінця та посеред ноти", "+392-+262", 0, 0);

    // 9. Справжня партитура: 160 тіків нот + 40 тіків паузи = 200 тіків (10 с),
    //    остання нота — пауза, а всі частоти в межах 262..523 Гц.
    player_start(&p, melody_jingle_bells, melody_jingle_bells_len);
    total = 0;
    while (player_tick(&p)) {
        total++;
    }
    const player_note_t *last = &melody_jingle_bells[melody_jingle_bells_len - 1];
    bool freqs_ok = true;
    for (size_t i = 0; i < melody_jingle_bells_len; i++) {
        uint16_t f = melody_jingle_bells[i].freq_hz;
        if (f != PLAYER_REST && (f < 262 || f > 523)) {
            freqs_ok = false;
        }
    }
    if (total != 200 || last->freq_hz != PLAYER_REST || last->ticks != 40 || !freqs_ok) {
        printf("FAIL партитура: %d тіків (очікувано 200), остання нота %u Гц x%u\n",
               total, last->freq_hz, last->ticks);
        g_failures++;
    } else {
        printf("ok   партитура Jingle Bells: 200 тіків, завершується паузою 2 с\n");
    }

    if (g_failures) {
        printf("%d перевірок не пройшло\n", g_failures);
        return 1;
    }
    printf("усі перевірки плеєра пройдено\n");
    return 0;
}
