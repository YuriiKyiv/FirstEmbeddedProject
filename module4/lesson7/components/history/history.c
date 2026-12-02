#include "history.h"

#include <stdlib.h>

static record_t *s_records;
static size_t s_capacity;
static size_t s_count;
static size_t s_head; /* slot the next record goes into */

esp_err_t history_init(size_t capacity)
{
    if (s_records) {
        return ESP_ERR_INVALID_STATE;
    }
    if (capacity == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    s_records = calloc(capacity, sizeof(record_t));
    if (!s_records) {
        return ESP_ERR_NO_MEM;
    }
    s_capacity = capacity;
    history_clear();
    return ESP_OK;
}

void history_add(const record_t *rec)
{
    if (!s_records) {
        return;
    }
    s_records[s_head] = *rec;
    s_head = (s_head + 1) % s_capacity;
    if (s_count < s_capacity) {
        s_count++;
    }
}

size_t history_count(void)
{
    return s_count;
}

size_t history_capacity(void)
{
    return s_capacity;
}

bool history_get(size_t idx, record_t *out)
{
    if (idx >= s_count) {
        return false;
    }
    /* Until the buffer wraps the oldest record sits in slot 0; afterwards it
       is the one about to be overwritten, i.e. at s_head. */
    size_t oldest = s_count < s_capacity ? 0 : s_head;
    *out = s_records[(oldest + idx) % s_capacity];
    return true;
}

void history_clear(void)
{
    s_count = 0;
    s_head = 0;
}
