# Спецификация проекта Zintercom (DIYRuZ)
# Для ИИ агентов

> Индекс документации — [README.md](README.md).

## 1. Назначение

Zintercom — прошивка Zigbee-устройства (CC2530, Z-Stack 3.0.2) для управления координатным
домофоном. Устройство контролирует линию домофона и выполняет:

- уведомление о входящем звонке (GPIO `KEY_INCOME_PORT` → ZCL On/Off + reporting);
- управление реле домофона (`Source/zcl_app.c`, таблица пинов — в [zcl_app.md](zcl_app.md)):
  `ANSWER` — резистор 400 Ом, имитирует снятую трубку (режим разговора),
  `HANDSET` — подключение/отключение трубки к линии,
  `CATCH` — резистор 50 Ом, имитирует дежурный режим (трубка лежит);
- автоматическое открытие двери по сценарию звонка;
- переключение режимов кнопкой или из zigbee2mqtt (z2m).

Режимы (`ModeOpen`): `Never`, `Once`, `Always`, `Drop`.

Режим звука (`ModeSound`) и логика выводов `CATCH_PIN`/`HANDSET_PIN`/`ANSWER_PIN`
(покой, `Talk`, `Open`, Sound ON/OFF) описаны в [zcl_app.md](zcl_app.md#режим-звука-modesound);
электрический протокол линии домофона — [intercom_protocol.md](intercom_protocol.md).

Звонок обрабатывается в `zclApp_BellStarted`: во всех режимах (в т.ч. `Never`)
состояние переходит в `Ring` и отправляется привязанная команда
`SendOnOff_CmdOn` (уведомление о звонке); при `ModeOpen != Never` дополнительно
ставится `APP_TALK_START_EVT` (`TimeRing`) → фаза `Talk/Open`; контрольный
`APP_BELL_STOP_EVT` (`TimeBell`) → `zclApp_RingEnd()` ставится при звонке
только в состояниях `Idle`/`Ring` и отменяется при входе в `Talk`.
При `ModeOpen == Never` сценарий останавливается на этапе `Ring` — без фаз
`Talk/Open`, дверь автоматически не открывается.

Конечный автомат звонка: `Idle → Ring → Talk → Open → Idle` —
граф состояний и таблица переходов в [ring_sequence.md](ring_sequence.md),
вариант сценария по каждому режиму `ModeOpen` — в [call_state_diagrams.md](call_state_diagrams.md).
Сценарий звонка — цепочка событий `APP_TALK_START_EVT → APP_OPEN_DOOR_EVT → APP_RING_END_EVT`.
Сон/работа (battery mode): граф в [sleep_work_modes.md](sleep_work_modes.md).

Целевые платы:
- `HAL_BOARD_TARGET` — Рабочий вариант (4 LED: RGB + белый из V1.0).
- `HAL_BOARD_CHDTECH_DEV` — Dev. board. Отличия: `ANSWER`/`HANDSET` назначены на `P1_2`/`P1_3`, на `P0_2`/`P0_3` назначен UART для вывода лога;

Файлы производства/сборки — в папке `hardware/`:
- `Schematic_Zintercom_rgb.png` — принципиальная схема устройства

Конфигурация режимов питания: `ZIC_BATTERY_MODE` — End Device от 2×AAA
(sleep + power manager, reporting по событиям); сетевое питание — Router.

Сборка: IAR Embedded Workbench for 8051 v10.40.1 (на основе IAR Embedded Workbench
shared components 8.3) (`IarBuild.exe CC2530DB/GenericApp.ewp
-make CHDTECH_DEV_End`). Версия прошивки обновляется скриптом `ver.py` в
`Source/version.c` при каждой сборке.

## 2. Архитектура

Приложение построено как набор задач OSAL (кооперативный планировщик событий Z-Stack).
Регистрация задач — в `Source/OSAL_App.c`. Прикладная логика реализована
как ZCL-приложение с собственным кастомным кластером `ZCL_INTERCOM (0x0101)` поверх
стандартных Basic / Power Config / OnOff.

Общая схема работы:

1. Звонок (импульс на `P0_0`) → `hal_key` ISR → событие `KEY_CHANGE` в задаче приложения.
2. Конечный автомат `Idle → Ring → Talk → Open → Idle` управляется цепочкой
   событий-таймеров OSAL (`APP_TALK_START_EVT`, `APP_OPEN_DOOR_EVT`,
   `APP_RING_END_EVT`) + контрольным `APP_BELL_STOP_EVT` (`TimeBell`,
   только в `Idle`/`Ring`, отменяется в `Talk`) →
   `zclApp_RingEnd()`; звонок обрабатывает `zclApp_BellStarted`
   (режим `Never` — только этап `Ring`, без открытия двери; смена режима
   `Never → Once/Always` через z2m во время звонка открывает дверь —
   `zclApp_CheckModeChangeDuringBell`);
3. Кнопка `P2_0`: короткий клик — смена `ModeOpen`; в battery-режиме первый
   клик после сна только показывает текущий режим через LED, не меняя его
   (см. [sleep_work_modes.md](sleep_work_modes.md)); двойной клик — переключение
   `ModeSound`; удержание >2 с — сброс режимов (`ModeOpen = Never`, Sound On;
   только если состояние при нажатии и отпускании — `Idle`, `btnProcessState`);
   удержание >1 с **только вне сети Zigbee** — factory reset + join
   (`FACTORY_RESET_HOLD_TIME_FAST`); удержание >10 с **только в сети Zigbee** —
   выход из сети + join (`FACTORY_RESET_HOLD_TIME_LONG`). Во время звонка
   (`State != Idle`): клик при этапе `Ring` — ручной ответ с открытием двери
   (в любом режиме, включая `Never`), удержание >2 с — drop звонка
   (только если состояние при нажатии и отпускании — `Ring`);
   двойной клик — без действий.
   Полная логика кнопки — в [zcl_app.md](zcl_app.md#5-логика-кнопки-zclapp_btnclicks-zclapp_handlekeys).
4. Обработчик внутренних сообщений — `zclApp_event_loop()`; все внутренние события
   приложения объявлены в `Source/zcl_app.h`.
5. Изменённые атрибуты отправляются в z2m через BDB reporting
   (`bdb_RepChangedAttrValue`), настройки сохраняются в NV (`osal_nv_*`, ID 0x0402).

## 3. Программные блоки (по C-файлам)

### 3.1. `Source/OSAL_App.c` — точка входа и планировщик задач

Единственный прикладной файл, знающий о всех задачах системы. Определяет массив
`tasksArr[]` (порядок важён: `mac → nwk → Hal → APS → ZDApp → zcl → bdb →
zclApp → commissioning → factory resetter → battery`) и функцию `osalInitTasks()`,
которая последовательно инициализирует задачи и выдаёт им task ID.
Список задач зависит от конфигурации: `zclBattery_event_loop` подключается только при
`ZIC_BATTERY_MODE`. Порядок создания задач (`osalInitTasks`) должен совпадать с
порядком `tasksArr`.

### 3.2. `Source/zcl_app.c` — основное ZCL-приложение (ядро логики)

Крупнейший модуль, реализующий прикладное поведение домофона.
Обработчик внутренних сообщений — `zclApp_event_loop()`, все внутренние события
приложения объявлены в `Source/zcl_app.h`. Основные действия:
- инициализация задачи и пинов домофона (`ANSWER/HANDSET/CATCH`, звонок P0_0);
- обработка входов — звонок запускает сценарий и шлёт On/Off On, кнопка считается кликами;
- конечный автомат звонка `Idle → Ring → Talk → Open → Idle` с таймаутами из конфига и управлением реле;
- логика кнопки (смена `ModeOpen`, `ModeSound`, удержание — сброс/прерывание);
- LED-индикация и уход в sleep (battery mode: таймер `APP_GOTO_SLEEP_EVT`,
  продление работы через `zclApp_KeepWork()` / `KEEP_WORK_TIME`,
  `PWRMGR_HOLD/PWRMGR_CONSERVE`, `ZMacSetTransmitPower(TX_PWR_PLUS_4)`);
- Smart sleep (`zclApp_Config.Smart`, z2m `smart_sleep`): poll rate end device
  6.5 с (`APP_SMART_SLEEP_EVT` 0x0800, `zclApp_ApplySmartSleep()`) — команды
  приходят с небольшой задержкой; при `false` — deep sleep (poll rate 0,
  выполнение после пробуждения); повторное применение после восстановления сети
  (`ZDO_STATE_CHANGE` → `DEV_END_DEVICE`);
- отчёты атрибутов и хранение конфига в NV (item 0x0402).

**Подробное описание — в [zcl_app.md](zcl_app.md).
Граф Ring-последовательности — [ring_sequence.md](ring_sequence.md).
Граф сон/работа — [sleep_work_modes.md](sleep_work_modes.md).**

### 3.3. `Source/zcl_app.h` — заголовочный спецификатор приложения

Публичный интерфейс файла zcl_app.c: определения всех внутренних событий приложения
(`APP_*_EVT`, включая `APP_SMART_SLEEP_EVT 0x0800`), NV ID (`NW_APP_CONFIG 0x0402`),
макросы прав доступа атрибутов
(`R/RW/RR/RRW`), ID кастомного кластера `ZCL_INTERCOM 0x0101` и ID атрибутов
(`ATTRID_STATE 0x0050`, `MODEOPEN 0x0051`, `MODESOUND 0x0052`, `TIMERING 0x0053`,
`TIMETALK 0x0054`, `TIMEOPEN 0x0055`, `TIMEREPORT 0x0056`, `TIMEBELL 0x0057`,
`ATTRID_ComparisonPreviousData3 0x0216` — Smart sleep в кластере genPowerCfg),
перечисления `WorkMode_t` (Never/Once/Always/Drop) и `WorkState_t`
(Idle/Ring/Talk/Open/Dropped — `Dropped` не используется как состояние), структуры
конфигурации `application_config_t` и состояния `device_state_t`, extern-объявления
`zclApp_FirstEP`, `zclApp_AttrsFirstEP`, `zclApp_Config`, `zclApp_State` и функции
инициализации/обработчика событий.

### 3.4. `Source/zcl_app_data.c` — данные ZCL-приложения

Статические определения ZCL-данных устройства: simple descriptor (`zclApp_FirstEP`,
endpoint 1), значения атрибутов Basic / Power Config / OnOff, дефолтная
конфигурация `zclApp_Config` (`zclApp_State`), таблица атрибутов
`zclApp_AttrsFirstEP` и функция сброса к дефолтам. Файл является источником
истины для ZCL-атрибутов; z2m-конвертер должен быть синхронизирован с ним.

**Подробное описание атрибутов и кластера `ZCL_INTERCOM (0x0101)` —
в [zcl_app_data.md](zcl_app_data.md).**

### 3.5. `Source/version.c` / `version.h` — версия прошивки

`version.c` — **генерируемый** файл: скрипт `ver.py` записывает в него дату сборки
в виде ZCL-строк `zclApp_DateCode[]` (для атрибута `DATE_CODE`) и
`zclApp_DateCodeNT[]` (для лога `LREP("Build ...")`). Править руками нельзя.
Атрибут `SW_BUILD_ID` (0x500A) использует не дату, а `zclApp_Version[]`
(версия прошивки, `zcl_app_data.c`).

### 3.6. `Source/preinclude.h` — конфигурация предынкомпиляции

Подключается принудительно (`add_definitions(-include preinclude.h)`) при компиляции каждого файла проекта.
Основное место конфигурации проекта: defines стека
(`NV_INIT/NV_RESTORE`, `ZCL_*`, `BDB_*`),
`HAL_KEY`/`ISR_KEYINTERRUPT`/`HAL_LED`/`BLINK_LEDS`, `POWER_SAVING` при
`ZIC_BATTERY_MODE`, тайминги `BTN_HOLD_TIME` (2000 мс) и
`FACTORY_RESET_HOLD_TIME_LONG` (10000 мс), финальное подключение `hal_board_cfg.h`.

### 3.7. `Source/hal_board_cfg.h` — конфигурация плат

Описание выводов/входов конкретной платы для HAL: количество/распиновка LED
(`LED1..LED4`, псевдонимы `BLUE_LED/GREEN_LED/RED_LED/OLD_LED`), пины домофона
(`CATCH=P0_1` на обеих платах; `ANSWER`/`HANDSET` — `P1_2`/`P1_3` для
`HAL_BOARD_CHDTECH_DEV` и `P0_2`/`P0_3` для `HAL_BOARD_TARGET`), входы кнопок
(`KEY_INCOME_PORT` — P0_0 по переднему фронту, `KEY1_PORT` — P2_0 по заднему).
Варианты: `HAL_BOARD_CHDTECH_DEV` и `HAL_BOARD_TARGET`; при отсутствии определения
платы — `#error`.

## 4. Модуль `zstack-lib` — общие утилиты Z-Stack

Библиотека общих модулей для проектов HomeAutomation (git submodule
→ https://github.com/diyruz/zstack-lib.git). В сборку Zintercom входят:
`commissioning.c` (подключение к сети, exponential backoff rejoin),
`factory_reset.c` (factory reset по долгому удержанию кнопки),
`hal_key.c` (ISR-обработка кнопок/звонка, debounce, KEY_CHANGE),
`bettery.c` (ADC-батарея → Power Config reporting, battery mode),
`Debug.c` (логи), `utils.c` (mapRange, adcReadSampled).
Остальные файлы библиотеки в прошивку не входят.
**Модуль нельзя пушить в оригинал** — изменения только локально + `zstack-lib.patch`.

**Подробное описание — в [zstack-lib.md](zstack-lib.md).**

## 5. Взаимосвязи блоков

```
             ┌─────────────────────────── OSAL_App.c (tasksArr/osalInitTasks)
             │
  zcl_app.c ─┼─> zcl_app.h (типы, события, константы)
    │        │
    │        ├─> zcl_app_data.c (атрибуты, simple descriptor, дефолты)
    │        ├─> version.c (дата сборки → лог/DATE_CODE)
    │        ├─> commissioning.c (подключение к сети)
    │        ├─> factory_reset.c (10с hold → ZDO factory reset)
    │        ├─> bettery.c (ADC → Power Config reporting, battery mode)
    │        ├─> Debug.c (логи), utils.c (mapRange, adcReadSampled)
    │        └─> hal_key.c (P0_0 звонок / P2_0 кнопка → KEY_CHANGE)
    │
  hal_board_cfg.h + preinclude.h ─> пины ANSWER/HANDSET/CATCH, LED, defines
```

## 6. Внешние интерфейсы

- **z2m**: external converter `converters/DIYRuZ_Zintercom.js`
  (`zigbeeModel: DIY_Zintercom`, model `DIYRuZ_Zintercom`); кластер `ZCL_INTERCOM`
  0x0101, атрибуты 0x0050–0x0057. Должен оставаться синхронным с `zcl_app_data.c`.
- **Прошивка** устройства через модуль SmartRF04EB. Файлы прошивки генерируются в папке - `firmwares/`.

## 7. Замечания по сопровождению

- Изменения в `zcl_app_data.c` (атрибуты) — всегда синхронно с z2m-конвертером.
- Общие изменения в `zstack-lib/` затрагивают другие проекты HomeAutomation.
- Конфигурационные макросы — в `Source/preinclude.h`, не в `CMakeLists.txt`
  (он только для индексации IDE).
- `Source/version.c` — генерируемый, обновлять `python ver.py` перед сборкой.
- После изменений в `Source/` или `zstack-lib/` пересобрать в IAR EW for 8051 10.40.1
  и положить hex в `firmwares/`.
