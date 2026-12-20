# Модуль `zstack-lib` — общие утилиты Z-Stack

Git submodule → https://github.com/diyruz/zstack-lib.git

Библиотека общих модулей для проектов HomeAutomation (Zintercom и др.).
В Zintercom включается в сборку `GenericApp.ewp` только часть файлов;
остальные общие для других проектов и в прошивку не входят.

> **Внимание:** изменения в `zstack-lib/` затрагивают другие проекты
> HomeAutomation — вносить осторожно. Имя файла `bettery.c` содержит
> намеренную опечатку — не переименовывать без обновления ссылок.
>
> **Модуль `zstack-lib` нельзя пушить в оригинал** (diyruz/zstack-lib) — он общий
> для проектов HomeAutomation. Все изменения коммитятся только локально в submodule
> и сохраняются в `zstack-lib.patch` как часть проекта Zintercom.

## Локальные изменения: `zstack-lib.patch`

Формат — diff; применять `git apply` / `patch -p1` в папке `zstack-lib/`
после clone/submodule update. (Правило «нельзя пушить в оригинал» —
в начале файла.)

## 1. Файлы, участвующие в сборке Zintercom

### 1.1. `commissioning.c` — комиссия (подключение к сети)

Задача `zclCommissioning_event_loop` (зависит от `TC_LINKKEY_JOIN`): обработка
`ZDO_STATE_CHANGE` (старт/остановка BDB-комиссионинга), `ZDO_MATCH_DESC` (регистрация
дескрипторов), обработка состояний `bdbCommissioningModeMsg_t`
(start/end, steered, network found, join, rejoin, rejoin status, leave).
Реализует exponential backoff для rejoin End Device (`rejoinsLeft`, `rejoinDelay`)
и LED-индикацию процесса. Управление внешними триггерами — через `hal_key`.

### 1.2. `factory_reset.c` — сброс к заводским настройкам

Задача `zclFactoryResetter_loop`: ожидание долгого удержания кнопки
(`FACTORY_RESET_HOLD_TIME_LONG` = 10 с, `zclFactoryResetter_HandleKeys`), по
истечении — `zclFactoryResetter_ResetToFN` (BDB reset to factory new: очистка сети,
NV, перезагрузка). Дополнительно обрабатывает boot-счётчик (`zclFactoryResetter_
ProcessBootCounter`) и откладывает очистку NV, чтобы не мешать нормальному старту.

### 1.3. `hal_key.c` — обработка кнопок (ISR + дебаунс)

Кастомизированный HAL-драйвер кнопок: настройка входов `KEY1_PORT` и
`KEY_INCOME_PORT` с прерываниями по фронту (`ISR_KEYINTERRUPT`), ISR-обработчик,
аппаратный/программный debounce, рассылка сообщений `KEY_CHANGE` всем зарегистрированным
задачам (`RegisterForKeys`). Событие звонка и событие кнопки приходят в приложение
одним механизмом.

### 1.4. `bettery.c` — измерение и репорт батареи (battery mode)

Задача `zclBattery_event_loop` и функция `zclBattery_Report`: периодический опрос ADC
(через `adcReadSampled` из `utils`), пересчёт напряжения (`MULTI`) и процента заряда
линейной шкалой от `VOLTAGE_MIN` до `VOLTAGE_MAX`, обновление переменных
`zclBattery_Voltage`/`zclBattery_PercentageRemainig`, отправка ZCL report в
атрибуты Power Config (`ATTRID_POWER_CFG_BATTERY_VOLTAGE`,
`ATTRID_POWER_CFG_BATTERY_PERCENTAGE_REMAINING`). В приложении вызывается из
`zclApp_ReadWriteAuthCB` при каждом чтении/записи атрибута (battery mode).
Подключается в сборку только при `ZIC_BATTERY_MODE`.

### 1.5. `Debug.c` — отладочный вывод

`DebugInit` + `LREP/LREPMaster`-макросы из `Debug.h`: печать в MT-порт (TTCC/USB
debugger) и, при `DO_DEBUG_UART`, через UART0 (`vprint` → `HAL_UART_Transmit`).
Используется всеми блоками проекта для логов событий.

### 1.6. `utils.c` — вспомогательные утилиты

`mapRange` — линейное преобразование значения из одного диапазона в другой с
ограничением по границам; `adcReadSampled` — чтение ADC-канала с усреднением
`N` выборок (используется `bettery.c`).

## 2. Файлы вне сборки Zintercom

В библиотеке есть файлы, общие для других проектов HomeAutomation, но не
включаемые в `GenericApp.ewp`:

- `ds18b20.c` — 1-Wire термосенсор DS18B20;
- `mhz19.c`, `senseair.c` — CO₂-датчики (UART);
- `hal_i2c.c` — программный I2C-мастер;
- `tl_resetter.c` — Touchlink resetter.

В прошивку Zintercom не входят.