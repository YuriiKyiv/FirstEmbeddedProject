#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "i2c_bus.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BME280_I2C_ADDR 0x76
#define BME280_CHIP_ID  0x60

typedef struct {
    int32_t temp_x100;  /* hundredths of a degree C: 2315 = 23.15 C */
    uint32_t hum_x100;  /* hundredths of a percent RH: 4560 = 45.60 % */
    uint32_t press_pa;  /* pascals */
} bme280_data_t;

/** Sensor instance. Must be zero-initialised before the first bme280_init(). */
typedef struct {
    i2c_dev_t i2c;
    uint8_t chip_id; /* as read from the device, for diagnostics */
    /* Factory calibration (datasheet section 4.2.2). */
    uint16_t dig_T1;
    int16_t dig_T2, dig_T3;
    uint16_t dig_P1;
    int16_t dig_P2, dig_P3, dig_P4, dig_P5, dig_P6, dig_P7, dig_P8, dig_P9;
    uint8_t dig_H1, dig_H3;
    int16_t dig_H2, dig_H4, dig_H5;
    int8_t dig_H6;
} bme280_t;

/**
 * Probe, reset and configure the sensor for continuous measurement. May be
 * called again to recover a sensor that was unplugged.
 *
 * @return ESP_ERR_NOT_FOUND      nothing answers at `addr`
 *         ESP_ERR_NOT_SUPPORTED  the chip is not a BME280 (see dev->chip_id)
 */
esp_err_t bme280_init(bme280_t *dev, uint8_t addr);

/**
 * Read the latest measurement, compensated with integer arithmetic only.
 *
 * @return ESP_ERR_INVALID_RESPONSE when the sensor holds no measurement,
 *         e.g. after it lost power and needs bme280_init() again.
 */
esp_err_t bme280_read(bme280_t *dev, bme280_data_t *out);

#ifdef __cplusplus
}
#endif
