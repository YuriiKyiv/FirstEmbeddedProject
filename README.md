# FirstEmbeddedProject

Навчальні проєкти для ESP32-S3 (Arduino Framework у PlatformIO або чистий ESP-IDF) і STM32 (STM32CubeIDE).

| Модуль | Проєкт | Опис і запуск |
| --- | --- | --- |
| module1 | Сутінковий вимикач: фоторезистор і реле | [Інструкція та схема](module1/README.md) |
| module2, урок 28 | Світлофор: апаратні таймери, переривання та автомат станів | [Інструкція та результати](module2/README.md) |
| module2, урок 29 | STM32F411: кнопка KEY змінює частоту блимання LED | [Інструкція та результати](module2/lesson29/README.md) |
| module2, урок 30 | STM32F411: blink через `setup()`/`loop()` в `app.c` | [Інструкція та результати](module2/lesson30/README.md) |
| module3, урок 2 (3.2) | Калібрування ADC: RAW, ручна та калібрована напруги, похибка | [Інструкція та результати](module3/lesson2/README.md) |
| module3, урок 3 (3.3) | ESP-IDF LEDC: синтезатор C/D/E на зумері та неблокуючий демо-плеєр, тік 50 мс | [Інструкція та результати](module3/lesson3/README.md) |
| module4, урок 7 (4.7) | ESP-IDF: метеостанція-логер — BME280, DS1307 і SSD1306 на одній шині I2C, меню на енкодері, зумер, команди по UART | [Код](module4/lesson7) · [фігура шини I2C](module4/lesson7/docs/figure/i2c-figure.png) |

## Збирання

Із кореня репозиторію:

```sh
pio run -d module1 -e esp32-s3-devkitc-1
pio run -d module2 -e esp32-s3
pio run -d module3/lesson2 -e esp32-s3
sh module2/tests/run.sh
```

Урок 3.3 збирається чистим ESP-IDF 6.1 (без PlatformIO), а логіка плеєра і синтезатора
перевіряється на хості:

```sh
source ~/.espressif/tools/activate_idf_v6.1.sh
idf.py -C module3/lesson3 build
sh module3/lesson3/tests/run.sh
```

Урок 4.7 теж збирається чистим ESP-IDF 6.1; у GitHub Actions його поки немає:

```sh
idf.py -C module4/lesson7 build
```

У VS Code відкрийте папку потрібного модуля через PlatformIO.
Підключення, команди прошивання та пояснення реалізації наведено в README кожного модуля.

## Перевірки та результати

[GitHub Actions](https://github.com/YuriiKyiv/FirstEmbeddedProject/actions/workflows/build.yml)
збирає всі проєкти ESP32-S3 (PlatformIO і ESP-IDF), запускає тести світлофора
та плеєра і зберігає прошивки як артефакти.
Локальні журнали збірки й симуляції світлофора — у [module2/results](module2/results).
Симуляція не замінює перевірку на фізичній платі.
