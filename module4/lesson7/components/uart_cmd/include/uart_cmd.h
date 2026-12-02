#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UART_CMD_BAUD_RATE 115200
#define UART_CMD_LINE_MAX  64

typedef enum {
    UART_CMD_HELP,
    UART_CMD_GET,
    UART_CMD_SET,
    UART_CMD_DUMP,
    UART_CMD_CLEAR,
    UART_CMD_BAD_ARGS, /* known command, wrong arguments */
    UART_CMD_UNKNOWN,
} uart_cmd_type_t;

typedef struct {
    uart_cmd_type_t type;
    /* Filled for UART_CMD_SET. Only the syntax is checked here; whether the
       date exists is up to whoever applies it. */
    uint16_t year;
    uint8_t month, day, hour, min, sec;
} uart_cmd_t;

/**
 * Take over the console UART (UART0) for line input and start the reader
 * task. Typed characters are echoed; a line ends with CR, LF or CRLF.
 */
esp_err_t uart_cmd_init(void);

/**
 * Parse one line. Command names are case-insensitive.
 *
 * @return false for a blank line, true otherwise (type may be UNKNOWN).
 */
bool uart_cmd_parse(const char *line, uart_cmd_t *out);

/** Fetch the next received command without blocking. */
bool uart_cmd_poll(uart_cmd_t *out);

/** Formatted output to the UART; messages are limited to 127 characters. */
void uart_cmd_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/** Print the command list. */
void uart_cmd_print_help(void);

#ifdef __cplusplus
}
#endif
