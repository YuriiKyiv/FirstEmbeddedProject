#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HISTORY_DEFAULT_CAPACITY 1000

/** One logged sample: 10 bytes, fixed point, no floats. */
typedef struct __attribute__((packed)) {
    uint32_t timestamp; /* Unix time, 0 = time was unknown */
    int16_t temp_x100;  /* 2315 = 23.15 C */
    uint16_t hum_x100;  /* 4560 = 45.60 % */
    uint16_t press_x10; /* 10132 = 1013.2 hPa */
} record_t;

_Static_assert(sizeof(record_t) == 10, "record_t must stay 10 bytes");

/*
 * Ring buffer in RAM. Not thread-safe: use it from a single task.
 */

/** Allocate storage for `capacity` records. */
esp_err_t history_init(size_t capacity);

/** Append a record; when full, the oldest one is overwritten. */
void history_add(const record_t *rec);

size_t history_count(void);
size_t history_capacity(void);

/** Copy out record `idx`, where 0 is the oldest. False if out of range. */
bool history_get(size_t idx, record_t *out);

void history_clear(void);

#ifdef __cplusplus
}
#endif
