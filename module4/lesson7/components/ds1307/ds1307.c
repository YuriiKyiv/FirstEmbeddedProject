#include "ds1307.h"

#define DS1307_FREQ_HZ 100000

#define REG_SECONDS 0x00 /* seconds .. year are 7 consecutive BCD registers */

#define SEC_CLOCK_HALT 0x80
#define HOUR_12H_MODE  0x40
#define HOUR_PM        0x20

static uint8_t bcd2bin(uint8_t v)
{
    return (uint8_t)((v >> 4) * 10 + (v & 0x0F));
}

static uint8_t bin2bcd(uint8_t v)
{
    return (uint8_t)(((v / 10) << 4) | (v % 10));
}

/* Days since 1970-01-01 for a proleptic Gregorian date (year >= 1970). */
static uint32_t days_from_civil(uint32_t y, uint32_t m, uint32_t d)
{
    y -= m <= 2;
    uint32_t era = y / 400;
    uint32_t yoe = y - era * 400;
    uint32_t doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

esp_err_t ds1307_init(ds1307_t *dev, uint8_t addr)
{
    if (dev->i2c) {
        return ESP_OK;
    }
    return i2c_bus_add_device(addr, DS1307_FREQ_HZ, &dev->i2c);
}

uint8_t ds1307_days_in_month(uint16_t year, uint8_t month)
{
    static const uint8_t days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) {
        return 0;
    }
    bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return (uint8_t)(days[month - 1] + (month == 2 && leap));
}

bool ds1307_time_valid(const ds1307_time_t *t)
{
    return t->year >= DS1307_YEAR_MIN && t->year <= DS1307_YEAR_MAX &&
           t->month >= 1 && t->month <= 12 &&
           t->day >= 1 && t->day <= ds1307_days_in_month(t->year, t->month) &&
           t->hour <= 23 && t->min <= 59 && t->sec <= 59;
}

esp_err_t ds1307_get_time(ds1307_t *dev, ds1307_time_t *out)
{
    uint8_t r[7];
    esp_err_t err = i2c_bus_read_reg(dev->i2c, REG_SECONDS, r, sizeof(r));
    if (err != ESP_OK) {
        return err;
    }
    if (r[0] & SEC_CLOCK_HALT) {
        return DS1307_ERR_STOPPED;
    }

    uint8_t hour;
    if (r[2] & HOUR_12H_MODE) {
        hour = (uint8_t)(bcd2bin(r[2] & 0x1F) % 12 + ((r[2] & HOUR_PM) ? 12 : 0));
    } else {
        hour = bcd2bin(r[2] & 0x3F);
    }

    const ds1307_time_t t = {
        .year = (uint16_t)(DS1307_YEAR_MIN + bcd2bin(r[6])),
        .month = bcd2bin(r[5] & 0x1F),
        .day = bcd2bin(r[4] & 0x3F),
        .hour = hour,
        .min = bcd2bin(r[1] & 0x7F),
        .sec = bcd2bin(r[0] & 0x7F),
    };
    if (!ds1307_time_valid(&t)) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    *out = t;
    return ESP_OK;
}

esp_err_t ds1307_set_time(ds1307_t *dev, const ds1307_time_t *t)
{
    if (!ds1307_time_valid(t)) {
        return ESP_ERR_INVALID_ARG;
    }
    /* 1970-01-01 was a Thursday; the chip counts weekdays 1..7 from Sunday. */
    uint8_t weekday = (uint8_t)((days_from_civil(t->year, t->month, t->day) + 4) % 7 + 1);
    const uint8_t r[7] = {
        bin2bcd(t->sec), /* clock-halt bit cleared: oscillator runs */
        bin2bcd(t->min),
        bin2bcd(t->hour), /* 24-hour mode */
        weekday,
        bin2bcd(t->day),
        bin2bcd(t->month),
        bin2bcd((uint8_t)(t->year - DS1307_YEAR_MIN)),
    };
    return i2c_bus_write_reg(dev->i2c, REG_SECONDS, r, sizeof(r));
}

uint32_t ds1307_to_unix(const ds1307_time_t *t)
{
    return days_from_civil(t->year, t->month, t->day) * 86400u +
           t->hour * 3600u + t->min * 60u + t->sec;
}

void ds1307_from_unix(uint32_t ts, ds1307_time_t *out)
{
    uint32_t secs = ts % 86400u;
    uint32_t z = ts / 86400u + 719468;
    uint32_t era = z / 146097;
    uint32_t doe = z - era * 146097;
    uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    uint32_t mp = (5 * doy + 2) / 153;
    uint32_t month = mp < 10 ? mp + 3 : mp - 9;

    out->year = (uint16_t)(yoe + era * 400 + (month <= 2));
    out->month = (uint8_t)month;
    out->day = (uint8_t)(doy - (153 * mp + 2) / 5 + 1);
    out->hour = (uint8_t)(secs / 3600);
    out->min = (uint8_t)(secs % 3600 / 60);
    out->sec = (uint8_t)(secs % 60);
}
