#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "i2c_bus.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DS1307_I2C_ADDR 0x68

/* The chip keeps a two-digit year. */
#define DS1307_YEAR_MIN 2000
#define DS1307_YEAR_MAX 2099

/* The oscillator is halted: the chip answers, but the time was never set.
   A code of its own, so it cannot be mistaken for an error of the I2C driver. */
#define DS1307_ERR_STOPPED ((esp_err_t)0x1307)

typedef struct {
    uint16_t year;  /* 2000..2099 */
    uint8_t month;  /* 1..12 */
    uint8_t day;    /* 1..31 */
    uint8_t hour;   /* 0..23 */
    uint8_t min;    /* 0..59 */
    uint8_t sec;    /* 0..59 */
} ds1307_time_t;

/** RTC instance. Must be zero-initialised before ds1307_init(). */
typedef struct {
    i2c_dev_t i2c;
} ds1307_t;

/** Register the device on the bus (100 kHz, the chip's maximum). */
esp_err_t ds1307_init(ds1307_t *dev, uint8_t addr);

/**
 * Read the current time.
 *
 * @return ESP_OK                    time is valid
 *         DS1307_ERR_STOPPED        oscillator is halted
 *         ESP_ERR_INVALID_RESPONSE  no answer on the bus, or the registers
 *                                   hold a nonsensical date
 *         other                     bus error
 */
esp_err_t ds1307_get_time(ds1307_t *dev, ds1307_time_t *out);

/**
 * Write the time and start the oscillator.
 *
 * @return ESP_ERR_INVALID_ARG when `t` is not a real date in 2000..2099.
 */
esp_err_t ds1307_set_time(ds1307_t *dev, const ds1307_time_t *t);

bool ds1307_time_valid(const ds1307_time_t *t);
uint8_t ds1307_days_in_month(uint16_t year, uint8_t month);

/* Conversions treat the RTC time as UTC: no time zone is applied. */
uint32_t ds1307_to_unix(const ds1307_time_t *t);
void ds1307_from_unix(uint32_t ts, ds1307_time_t *out);

#ifdef __cplusplus
}
#endif
