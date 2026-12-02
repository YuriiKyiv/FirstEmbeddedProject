#include "i2c_bus.h"

#include <string.h>

#define I2C_BUS_TIMEOUT_MS 100

static i2c_master_bus_handle_t s_bus;
static uint32_t s_freq_hz;

esp_err_t i2c_bus_init(int sda_gpio, int scl_gpio, uint32_t freq_hz)
{
    if (s_bus) {
        return ESP_ERR_INVALID_STATE;
    }
    const i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = sda_gpio,
        .scl_io_num = scl_gpio,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    s_freq_hz = freq_hz;
    return i2c_new_master_bus(&cfg, &s_bus);
}

esp_err_t i2c_bus_probe(uint8_t addr)
{
    if (!s_bus) {
        return ESP_ERR_INVALID_STATE;
    }
    return i2c_master_probe(s_bus, addr, I2C_BUS_TIMEOUT_MS);
}

esp_err_t i2c_bus_add_device(uint8_t addr, uint32_t freq_hz, i2c_dev_t *out_dev)
{
    if (!s_bus) {
        return ESP_ERR_INVALID_STATE;
    }
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = freq_hz ? freq_hz : s_freq_hz,
    };
    return i2c_master_bus_add_device(s_bus, &cfg, out_dev);
}

/* No bus recovery is needed here: the driver resets its state machine itself
   after any failed transfer, and reports NACK as ESP_ERR_INVALID_RESPONSE. */

esp_err_t i2c_bus_write(i2c_dev_t dev, const uint8_t *data, size_t len)
{
    return i2c_master_transmit(dev, data, len, I2C_BUS_TIMEOUT_MS);
}

esp_err_t i2c_bus_write_reg(i2c_dev_t dev, uint8_t reg, const uint8_t *data, size_t len)
{
    if (len > I2C_BUS_WRITE_REG_MAX) {
        return ESP_ERR_INVALID_SIZE;
    }
    uint8_t buf[1 + I2C_BUS_WRITE_REG_MAX];
    buf[0] = reg;
    memcpy(&buf[1], data, len);
    return i2c_bus_write(dev, buf, len + 1);
}

esp_err_t i2c_bus_read_reg(i2c_dev_t dev, uint8_t reg, uint8_t *data, size_t len)
{
    return i2c_master_transmit_receive(dev, &reg, 1, data, len, I2C_BUS_TIMEOUT_MS);
}
