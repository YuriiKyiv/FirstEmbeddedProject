#include "uart_cmd.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define CMD_UART       UART_NUM_0
#define RX_BUFFER_SIZE 1024
#define CMD_QUEUE_LEN  4
#define TASK_STACK     4096
#define TASK_PRIORITY  5

static QueueHandle_t s_queue;

static bool is_space(char c)
{
    return isspace((unsigned char)c) != 0;
}

static bool word_is(const char *word, size_t len, const char *name)
{
    return strlen(name) == len && strncasecmp(word, name, len) == 0;
}

static uart_cmd_type_t parse_set_args(const char *args, uart_cmd_t *out)
{
    int y, mo, d, h, mi, s;
    char extra;
    if (sscanf(args, "%d-%d-%d %d:%d:%d %c", &y, &mo, &d, &h, &mi, &s, &extra) != 6) {
        return UART_CMD_BAD_ARGS;
    }
    if (y < 0 || y > 9999 || mo < 0 || mo > 99 || d < 0 || d > 99 ||
        h < 0 || h > 99 || mi < 0 || mi > 99 || s < 0 || s > 99) {
        return UART_CMD_BAD_ARGS;
    }
    out->year = (uint16_t)y;
    out->month = (uint8_t)mo;
    out->day = (uint8_t)d;
    out->hour = (uint8_t)h;
    out->min = (uint8_t)mi;
    out->sec = (uint8_t)s;
    return UART_CMD_SET;
}

bool uart_cmd_parse(const char *line, uart_cmd_t *out)
{
    static const struct {
        const char *name;
        uart_cmd_type_t type;
    } plain[] = {
        {"HELP", UART_CMD_HELP},
        {"GET", UART_CMD_GET},
        {"DUMP", UART_CMD_DUMP},
        {"CLEAR", UART_CMD_CLEAR},
    };

    memset(out, 0, sizeof(*out));
    while (is_space(*line)) {
        line++;
    }
    size_t len = 0;
    while (line[len] && !is_space(line[len])) {
        len++;
    }
    if (len == 0) {
        return false;
    }
    const char *args = line + len;
    while (is_space(*args)) {
        args++;
    }

    out->type = UART_CMD_UNKNOWN;
    if (word_is(line, len, "SET")) {
        out->type = parse_set_args(args, out);
        return true;
    }
    for (size_t i = 0; i < sizeof(plain) / sizeof(plain[0]); i++) {
        if (word_is(line, len, plain[i].name)) {
            out->type = *args ? UART_CMD_BAD_ARGS : plain[i].type;
            break;
        }
    }
    return true;
}

static void put(const char *s, size_t len)
{
    uart_write_bytes(CMD_UART, s, len);
}

static void reader_task(void *arg)
{
    char line[UART_CMD_LINE_MAX];
    size_t len = 0;

    for (;;) {
        char c;
        if (uart_read_bytes(CMD_UART, &c, 1, portMAX_DELAY) != 1) {
            continue;
        }
        if (c == '\r' || c == '\n') {
            if (len == 0) {
                continue; /* blank line, or the LF of a CRLF pair */
            }
            put("\r\n", 2);
            line[len] = '\0';
            len = 0;
            uart_cmd_t cmd;
            if (uart_cmd_parse(line, &cmd)) {
                xQueueSend(s_queue, &cmd, pdMS_TO_TICKS(100));
            }
        } else if (c == '\b' || c == 0x7F) {
            if (len > 0) {
                len--;
                put("\b \b", 3);
            }
        } else if (c >= 0x20 && c < 0x7F && len < sizeof(line) - 1) {
            line[len++] = c;
            put(&c, 1);
        }
    }
}

esp_err_t uart_cmd_init(void)
{
    if (s_queue) {
        return ESP_ERR_INVALID_STATE;
    }
    const uart_config_t cfg = {
        .baud_rate = UART_CMD_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    /* Reconfiguring the port drops whatever log output is still in its FIFO. */
    uart_wait_tx_idle_polling(CMD_UART);
    esp_err_t err = uart_driver_install(CMD_UART, RX_BUFFER_SIZE, 0, 0, NULL, 0);
    if (err != ESP_OK) {
        return err;
    }
    err = uart_param_config(CMD_UART, &cfg);
    if (err != ESP_OK) {
        return err;
    }

    s_queue = xQueueCreate(CMD_QUEUE_LEN, sizeof(uart_cmd_t));
    if (!s_queue) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(reader_task, "uart_cmd", TASK_STACK, NULL, TASK_PRIORITY, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

bool uart_cmd_poll(uart_cmd_t *out)
{
    return xQueueReceive(s_queue, out, 0) == pdTRUE;
}

void uart_cmd_printf(const char *fmt, ...)
{
    char buf[128];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0) {
        return;
    }
    if ((size_t)n >= sizeof(buf)) {
        n = sizeof(buf) - 1;
    }
    put(buf, (size_t)n);
}

void uart_cmd_print_help(void)
{
    static const char help[] =
        "Commands:\r\n"
        "  HELP                      this list\r\n"
        "  GET                       current time and readings\r\n"
        "  SET YYYY-MM-DD HH:MM:SS   set the clock\r\n"
        "  DUMP                      history as CSV\r\n"
        "  CLEAR                     erase history\r\n";
    put(help, sizeof(help) - 1);
}
