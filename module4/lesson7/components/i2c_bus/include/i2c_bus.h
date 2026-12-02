#pragma once

#include <stddef.h>
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Handle of one device on the bus. */
typedef i2c_master_dev_handle_t i2c_dev_t;

/** Largest payload i2c_bus_write_reg() accepts. */
#define I2C_BUS_WRITE_REG_MAX 32

/**
 * Bring up the single I2C master bus of the project.
 * Internal pull-ups are enabled; modules normally carry their own.
 */
esp_err_t i2c_bus_init(int sda_gpio, int scl_gpio, uint32_t freq_hz);

/** ESP_OK when a device ACKs its address, ESP_ERR_NOT_FOUND otherwise. */
esp_err_t i2c_bus_probe(uint8_t addr);

/**
 * Register a device. Does not touch the bus, so it succeeds even when the
 * device is absent.
 *
 * @param freq_hz  SCL speed for this device, 0 = bus default.
 */
esp_err_t i2c_bus_add_device(uint8_t addr, uint32_t freq_hz, i2c_dev_t *out_dev);

/** Raw write of `len` bytes. */
esp_err_t i2c_bus_write(i2c_dev_t dev, const uint8_t *data, size_t len);

/** Write `len` bytes starting at register `reg` (len <= I2C_BUS_WRITE_REG_MAX). */
esp_err_t i2c_bus_write_reg(i2c_dev_t dev, uint8_t reg, const uint8_t *data, size_t len);

/** Read `len` bytes starting at register `reg`. */
esp_err_t i2c_bus_read_reg(i2c_dev_t dev, uint8_t reg, uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif
