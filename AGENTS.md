# AGENTS.md

## О проекте
Zintercom (DIYRuZ) — прошивка Zigbee-устройства для управления координатным домофоном (CC2530, Z-Stack 3.0.2).
Функции: уведомление о звонке домофона, отключение звука трубки, автоматическое/ручное открытие двери.
Режимы: `Never`, `Once`, `Always`, `Drop` (переключаются кнопкой или через z2m).

## Сборка
- **Реальная прошивка собирается в IAR Embedded Workbench for 8051 v10.40.1**
  (на основе IAR Embedded Workbench shared components 8.3).
  Пересобрать - IarBuild.exe CC2530DB/GenericApp.ewp -make CHDTECH_DEV_End
  Инструкция: https://zigdevwiki.github.io/Begin/IAR_install/
- Зависит от Z-Stack 3.0.2 (папки `../../Source`, `../../../../Components/...`, `../../ZMain/TI2530DB`
  относительно корня проекта; include IAR — из установки IAR EW for 8051 10.40.1,
  каталог `8051/inc`) — пути не переносимы на другую машину.
- `CMakeLists.txt` — **только для индексации в IDE** (CLion), не для реальной сборки.
  Не пытаться «чинить» CMakeLists ради рабочей сборки прошивки.
- Компилируемые определения: `__IAR_SYSTEMS_ICC__`, `HAL_BOARD_CHDTECH_DEV`, `ZIC_BATTERY_MODE`
  (battery mode — вариант с 2xAAA; для сетевого питания — `HAL_BOARD_TARGET`).
- `add_definitions(-include preinclude.h)` — `Source/preinclude.h` включается в каждый TU принудительно,
  это основное место конфигурации (TC_LINKKEY_JOIN, кнопки, дебаг-UART, INT_HEAP_LEN).
- C11, стиль кода — `.clang-format`.
- `Source/version.c`, во время сборки, генерируется скриптом `ver.py` (дата сборки) — не править руками.
  Версия обновляется при каждой сборке запуском - `python ver.py`.
- После изменения `Source/` или `zstack-lib/`: пересобрать в IAR и положить hex в `firmwares/`.

## Структура
- **`README.md` — устаревший документ** (информация может быть неактуальна;
  актуальная документация — `doc/main.md`). Менять `README.md` можно только
  по явному указанию пользователя.
- `Source/` — приложение устройства:
  - `OSAL_App.c` — точка входа OSAL, список OSAL-задач
  - `zcl_app.c` / `zcl_app.h` — ZCL-приложение (основная логика: звонок, режимы, LED, пины ANSWER/HANDSET/CATCH)
  - `zcl_app_data.c` — данные/атрибуты, simple descriptor
  - `version.c/h` — версия прошивки (version.c — генерируемый)
  - `hal_board_cfg.h`, `preinclude.h` — конфигурация HAL / предынкомпиляция
- `zstack-lib/` — git submodule → https://github.com/diyruz/zstack-lib.git
  (общие утилиты: commissioning, factory reset, battery, hal_key, debug)
- `converters/DIYRuZ_Zintercom.js` — external converter для zigbee2mqtt
  (`zigbeeModel: DIY_Zintercom`, model `DIYRuZ_Zintercom`)
- `hardware/` — Gerber, BOM, схема
- `firmwares/` — готовые прошивки (Router/EndDevice варианты, с PA1/PA2 и RGB)
- `CC2530DB/` — настройки проекта IAR Embedded Workbench
- `*.log` — логи с реального устройства (не код)

## Особенности кода
- Изменять файлы можно только в папке проекта. Любые файлы вне папки проекта изменять запрещено.
- Datasheet сс2530 - doc/swrs081b.pdf
- 8051 (CC2530): мало RAM, использовать `__xdata`/`__code` аккуратно, избегать динамической памяти.
- ZigBee End device для работы от батареек. Используется sleep-режим: команды z2m выполняются после пробуждения (кнопка/звонок).
  ZigBee Router для работы от сетевого питания.
- Общие изменения в `zstack-lib/` затрагивают другие проекты HomeAutomation — быть осторожным.
- Модуль `zstack-lib` нельзя пушить в оригинал (diyruz/zstack-lib): все изменения
  коммитятся только локально в submodule и сохраняются в файле
  `zstack-lib.patch` (корень репозитория) как часть проекта Zintercom.
- z2m-конвертер в `converters/` нужно держать в синхроне с ZCL-атрибутами из `zcl_app.c`.
- Конфигурационные макросы менять в `Source/preinclude.h`, а не в `CMakeLists.txt`.
- Пины домофона: `ANSWER_PIN`, `HANDSET_PIN`, `CATCH_PIN` (см. `zcl_app.c`);
  звонок — вход KEY_INCOME_PORT (P0), кнопка — KEY1_PORT (P2_0) через ISR.
- Комиссионинг: `TC_LINKKEY_JOIN` + `requestNewTrustCenterLinkKey = FALSE` (нужен
  `#define TP2_LEGACY_ZC` на координаторе, чтобы подключения шли через роутеры).
- `zstack-lib/bettery.c` — имя файла с опечаткой (не `battery.c`), не переименовывать
  без обновления ссылок.
