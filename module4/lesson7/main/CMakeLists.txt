idf_component_register(SRCS "main.c" "scene.c" "sound.c"
                    INCLUDE_DIRS "."
                    PRIV_REQUIRES i2c_bus ssd1306 ds1307 bme280 encoder history uart_cmd buzzer esp_timer)
