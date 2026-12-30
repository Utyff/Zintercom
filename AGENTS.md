# AGENTS.md

## О проекте
Zintercom (DIYRuZ) — прошивка Zigbee-устройства для управления координатным домофоном (CC2530, Z-Stack 3.0.2).
Функции: уведомление о звонке домофона, отключение звука трубки, автоматическое/ручное открытие двери.
Режимы открытия (`ModeOpen`): `Never`, `Once`, `Always`, `Drop` (переключаются кнопкой или через z2m).
Режим звука (`ModeSound`): ON/OFF (звук трубки). В battery mode есть Smart sleep:
устройство спит, но периодически опрашивает роутер (`SMART_SLEEP_POLL_RATE`, 6500 мс),
чтобы получать команды z2m без пробуждения по кнопке/звонку.

## Документация
- `README.md` и `README-RGB.md` — актуальные, переведены на русский язык.
- **Актуальная техническая документация — папка `doc/`** (источник истины для ИИ-агентов):
  `doc/main.md` — спецификация проекта, `doc/README.md` — индекс документации,
  `doc/zcl_app.md`, `doc/zcl_app_data.md` — описание модулей,
  `doc/ring_sequence.md` / `doc/call_state_diagrams.md` — сценарий звонка,
  `doc/sleep_work_modes.md` — сон/бодрствование (battery mode),
  `doc/debug_log_format.md` — формат UART-лога,
  `doc/intercom_protocol.md` — электрический протокол линии домофона,
  `doc/zstack-lib.md` — библиотека uтилит, `doc/todo-ai.md` — план доработок,
  `doc/user_manual.md` — инструкция пользователя.
  При изменении логики обновлять и `doc/` тоже.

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
  это основное место конфигурации (кнопки, дебаг-UART, INT_HEAP_LEN).
- C11, стиль кода — `.clang-format`.
- `Source/version.c`, во время сборки, генерируется скриптом `ver.py` (дата сборки) — не править руками.
  Версия обновляется при каждой сборке запуском - `python ver.py`.
- После изменения `Source/` или `zstack-lib/`: пересобрать в IAR и положить hex в `firmwares/`.

## Структура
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
- `firmwares/` — готовые прошивки: `Zintercom_Router/EndDevice` (+ `_PA1`/`_PA2` варианты)
  и `CHDTECH_DEV_End/Router.hex` (dev-плата)
- `doc/` — документация проекта (см. раздел «Документация»)
- `zstack-lib.patch` — дамп изменений zstack-lib (см. «Особенности кода»)
- `CC2530DB/` — настройки проекта IAR Embedded Workbench
- `*.log` — логи с реального устройства (не код)

## Особенности кода
- Изменять файлы можно только в папке проекта. Любые файлы вне папки проекта изменять запрещено.
- Datasheet сс2530 - doc/swrs081b.pdf
- 8051 (CC2530): мало RAM, использовать `__xdata`/`__code` аккуратно, избегать динамической памяти.
- ZigBee End device для работы от батареек. Используется sleep-режим: команды z2m выполняются
  после пробуждения (кнопка/звонок). В Smart sleep устройство периодически опрашивает роутер
  (`SMART_SLEEP_POLL_RATE`), чтобы получать команды без полного пробуждения;
  один раз после восстановления сети Smart sleep переприменяется (`APP_SMART_SLEEP_EVT`).
  ZigBee Router для работы от сетевого питания.
- Общие изменения в `zstack-lib/` затрагивают другие проекты HomeAutomation — быть осторожным.
- Модуль `zstack-lib` нельзя пушить в оригинал (diyruz/zstack-lib): все изменения
  коммитятся только локально в submodule и сохраняются в файле
  `zstack-lib.patch` (корень репозитория) как часть проекта Zintercom.
- z2m-конвертер в `converters/` нужно держать в синхроне с ZCL-атрибутами из `zcl_app.c`.
- Конфигурационные макросы менять в `Source/preinclude.h`, а не в `CMakeLists.txt`.
- Пины домофона: `ANSWER_PIN`, `HANDSET_PIN`, `CATCH_PIN` (см. `zcl_app.c`);
  звонок — вход KEY_INCOME_PORT (P0), кнопка — KEY1_PORT (P2_0) через ISR.
- Комиссионинг: для подключения End Device через роутеры нужен
  `#define TP2_LEGACY_ZC` на координаторе.
- `zstack-lib/bettery.c` — имя файла с опечаткой (не `battery.c`), не переименовывать
  без обновления ссылок.
