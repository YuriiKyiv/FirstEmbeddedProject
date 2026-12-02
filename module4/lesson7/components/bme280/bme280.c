#include "bme280.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define REG_CALIB_TP  0x88 /* 0x88..0xA1: dig_T1..dig_P9, reserved, dig_H1 */
#define REG_CHIP_ID   0xD0
#define REG_RESET     0xE0
#define REG_CALIB_H   0xE1 /* 0xE1..0xE7: dig_H2..dig_H6 */
#define REG_CTRL_HUM  0xF2
#define REG_STATUS    0xF3
#define REG_CTRL_MEAS 0xF4
#define REG_CONFIG    0xF5
#define REG_DATA      0xF7 /* 0xF7..0xFE: press[3], temp[3], hum[2] */

#define RESET_MAGIC      0xB6
#define STATUS_IM_UPDATE 0x01 /* calibration is still being copied from NVM */

/* Oversampling: T x2, P x4, H x1; normal mode; 500 ms standby; filter off. */
#define CTRL_HUM_VALUE  0x01
#define CTRL_MEAS_VALUE ((2u << 5) | (3u << 2) | 3u)
#define CONFIG_VALUE    (4u << 5)

/* Value of the 20-bit data registers when no measurement has been made. */
#define ADC_EMPTY 0x80000

/* vTaskDelay(n) can return almost a whole tick early, because it counts tick
   interrupts and the first one may be imminent. One extra tick makes the
   requested time a guaranteed minimum. */
static void delay_at_least_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms) + 1);
}

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static esp_err_t write_u8(bme280_t *dev, uint8_t reg, uint8_t value)
{
    return i2c_bus_write_reg(dev->i2c, reg, &value, 1);
}

static esp_err_t read_calibration(bme280_t *dev)
{
    uint8_t a[26];
    uint8_t h[7];
    esp_err_t err = i2c_bus_read_reg(dev->i2c, REG_CALIB_TP, a, sizeof(a));
    if (err != ESP_OK) {
        return err;
    }
    err = i2c_bus_read_reg(dev->i2c, REG_CALIB_H, h, sizeof(h));
    if (err != ESP_OK) {
        return err;
    }

    dev->dig_T1 = le16(&a[0]);
    dev->dig_T2 = (int16_t)le16(&a[2]);
    dev->dig_T3 = (int16_t)le16(&a[4]);
    dev->dig_P1 = le16(&a[6]);
    dev->dig_P2 = (int16_t)le16(&a[8]);
    dev->dig_P3 = (int16_t)le16(&a[10]);
    dev->dig_P4 = (int16_t)le16(&a[12]);
    dev->dig_P5 = (int16_t)le16(&a[14]);
    dev->dig_P6 = (int16_t)le16(&a[16]);
    dev->dig_P7 = (int16_t)le16(&a[18]);
    dev->dig_P8 = (int16_t)le16(&a[20]);
    dev->dig_P9 = (int16_t)le16(&a[22]);
    dev->dig_H1 = a[25];

    dev->dig_H2 = (int16_t)le16(&h[0]);
    dev->dig_H3 = h[2];
    /* dig_H4 and dig_H5 are signed 12-bit values sharing register 0xE5. */
    dev->dig_H4 = (int16_t)(((int8_t)h[3] * 16) | (h[4] & 0x0F));
    dev->dig_H5 = (int16_t)(((int8_t)h[5] * 16) | (h[4] >> 4));
    dev->dig_H6 = (int8_t)h[6];
    return ESP_OK;
}

esp_err_t bme280_init(bme280_t *dev, uint8_t addr)
{
    esp_err_t err;
    if (!dev->i2c) {
        err = i2c_bus_add_device(addr, 0, &dev->i2c);
        if (err != ESP_OK) {
            return err;
        }
    }
    err = i2c_bus_probe(addr);
    if (err != ESP_OK) {
        return err;
    }
    err = i2c_bus_read_reg(dev->i2c, REG_CHIP_ID, &dev->chip_id, 1);
    if (err != ESP_OK) {
        return err;
    }
    if (dev->chip_id != BME280_CHIP_ID) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    err = write_u8(dev, REG_RESET, RESET_MAGIC);
    if (err != ESP_OK) {
        return err;
    }
    /* Start-up takes 2 ms; then wait for the NVM copy to finish. */
    uint8_t status = STATUS_IM_UPDATE;
    for (int i = 0; i < 5 && (status & STATUS_IM_UPDATE); i++) {
        delay_at_least_ms(10);
        err = i2c_bus_read_reg(dev->i2c, REG_STATUS, &status, 1);
        if (err != ESP_OK) {
            return err;
        }
    }
    if (status & STATUS_IM_UPDATE) {
        return ESP_ERR_TIMEOUT;
    }

    err = read_calibration(dev);
    if (err != ESP_OK) {
        return err;
    }

    /* The sensor is asleep after reset, which is when CONFIG may be written.
       CTRL_HUM only takes effect on the following CTRL_MEAS write. */
    err = write_u8(dev, REG_CONFIG, CONFIG_VALUE);
    if (err == ESP_OK) {
        err = write_u8(dev, REG_CTRL_HUM, CTRL_HUM_VALUE);
    }
    if (err == ESP_OK) {
        err = write_u8(dev, REG_CTRL_MEAS, CTRL_MEAS_VALUE);
    }
    if (err != ESP_OK) {
        return err;
    }
    /* The first conversion takes up to 19 ms at this oversampling. */
    delay_at_least_ms(30);
    return ESP_OK;
}

/* Compensation formulas below are the fixed-point reference implementation
   from the Bosch BME280 datasheet, section 4.2.3. */

/* Returns t_fine, the shared temperature term; temperature is derived from it. */
static int32_t compensate_t_fine(const bme280_t *dev, int32_t adc_T)
{
    int32_t var1 = (((adc_T >> 3) - ((int32_t)dev->dig_T1 << 1)) * (int32_t)dev->dig_T2) >> 11;
    int32_t d = (adc_T >> 4) - (int32_t)dev->dig_T1;
    int32_t var2 = (((d * d) >> 12) * (int32_t)dev->dig_T3) >> 14;
    return var1 + var2;
}

/* Pressure in Pa as Q24.8 (divide by 256). */
static uint32_t compensate_p(const bme280_t *dev, int32_t adc_P, int32_t t_fine)
{
    int64_t var1 = (int64_t)t_fine - 128000;
    int64_t var2 = var1 * var1 * (int64_t)dev->dig_P6;
    var2 += (var1 * (int64_t)dev->dig_P5) * 131072;
    var2 += (int64_t)dev->dig_P4 * 34359738368LL;
    var1 = ((var1 * var1 * (int64_t)dev->dig_P3) >> 8) + (var1 * (int64_t)dev->dig_P2) * 4096;
    var1 = ((140737488355328LL + var1) * (int64_t)dev->dig_P1) >> 33;
    if (var1 == 0) {
        return 0; /* avoid division by zero */
    }
    int64_t p = 1048576 - adc_P;
    p = ((p * 2147483648LL - var2) * 3125) / var1;
    var1 = ((int64_t)dev->dig_P9 * (p >> 13) * (p >> 13)) >> 25;
    var2 = ((int64_t)dev->dig_P8 * p) >> 19;
    p = ((p + var1 + var2) >> 8) + (int64_t)dev->dig_P7 * 16;
    return (uint32_t)p;
}

/* Relative humidity in % as Q22.10 (divide by 1024). */
static uint32_t compensate_h(const bme280_t *dev, int32_t adc_H, int32_t t_fine)
{
    int32_t v = t_fine - 76800;
    v = ((((adc_H << 14) - ((int32_t)dev->dig_H4 << 20) - ((int32_t)dev->dig_H5 * v)) + 16384) >> 15) *
        (((((((v * (int32_t)dev->dig_H6) >> 10) *
             (((v * (int32_t)dev->dig_H3) >> 11) + 32768)) >> 10) + 2097152) *
              (int32_t)dev->dig_H2 + 8192) >> 14);
    v = v - (((((v >> 15) * (v >> 15)) >> 7) * (int32_t)dev->dig_H1) >> 4);
    if (v < 0) {
        v = 0;
    }
    if (v > 419430400) {
        v = 419430400;
    }
    return (uint32_t)(v >> 12);
}

esp_err_t bme280_read(bme280_t *dev, bme280_data_t *out)
{
    uint8_t d[8];
    esp_err_t err = i2c_bus_read_reg(dev->i2c, REG_DATA, d, sizeof(d));
    if (err != ESP_OK) {
        return err;
    }
    int32_t adc_P = ((int32_t)d[0] << 12) | ((int32_t)d[1] << 4) | (d[2] >> 4);
    int32_t adc_T = ((int32_t)d[3] << 12) | ((int32_t)d[4] << 4) | (d[5] >> 4);
    int32_t adc_H = ((int32_t)d[6] << 8) | d[7];
    if (adc_T == ADC_EMPTY || adc_P == ADC_EMPTY) {
        return ESP_ERR_INVALID_RESPONSE;
    }

    int32_t t_fine = compensate_t_fine(dev, adc_T);
    out->temp_x100 = (t_fine * 5 + 128) >> 8;
    out->press_pa = (compensate_p(dev, adc_P, t_fine) + 128) >> 8;
    out->hum_x100 = (compensate_h(dev, adc_H, t_fine) * 100 + 512) >> 10;
    return ESP_OK;
}
