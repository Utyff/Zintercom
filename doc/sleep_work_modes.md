# Граф переходов состояний сна/работы

По коду `Source/zcl_app.c`. Power-management скомпилирован только под
`#if defined(ZIC_BATTERY_MODE)` (вариант 2xAAA). Сетевой вариант (`HAL_BOARD_TARGET`)
не управляет сном — роутер всегда активен.

Ключевые элементы:

- `KEEP_WORK_TIME` (`zcl_app.c:44`, 5000 мс) — окно бодрствования перед сном.
  Комментом помечено, что должно быть больше `FACTORY_RESET_HOLD_TIME_LONG`
  (`Source/preinclude.h:45`, 10000 мс) — **сейчас это не так, см. замечания**;
- `zclApp_KeepWork()` (`zcl_app.c:158`) — «продлить работу»: выставляет
  `PWRMGR_HOLD` и перезапускает отложенный `APP_GOTO_SLEEP_EVT`;
- `APP_GOTO_SLEEP_EVT` (`Source/zcl_app.h`, 0x0200, объявлен только в
  battery-конфигурации) — событие-таймер ухода в сон;
- `PWRMGR_HOLD` / `PWRMGR_CONSERVE` — состояния OSAL power manager (`POWER_SAVING` включён в `Source/preinclude.h`).
- При включении режима «без звука» постоянное потребление тока составляет ~3 мА т.к. включены 2 оптрона - CATCH и HANDSET.
  В этом режиме батарейки типа AAA прослужат 1–2 месяца.

## Граф состояний (Mermaid)

```mermaid
stateDiagram-v2
    [*] --> Boot

    Boot --> Work: zclApp_Init<br/>→ zclApp_KeepWork()<br/>(PWRMGR_HOLD + APP_GOTO_SLEEP_EVT, 5 с)

    state Work {
        W: PWRMGR_HOLD<br/>MCU не засыпает
    }

    Work --> Work: любое действие пользователя<br/>(звонок P0_0 / кнопка P2_0):<br/>zclApp_KeepWork() — перезапуск таймера 5 с

    state Decision {
        D: APP_GOTO_SLEEP_EVT сработал<br/>проверка State
    }

    Work --> Decision: таймаут KEEP_WORK_TIME (5 с) без действий

    Decision --> Sleep: State == Idle<br/>(LED off, PWRMGR_CONSERVE)
    Decision --> Work: State != Idle (звонок идёт)<br/>(перезапуск<br/>APP_GOTO_SLEEP_EVT ещё на 5 с)

    state Sleep {
        S: PWRMGR_CONSERVE<br/>MCU засыпает между событиями<br/>LED погашены
    }

    Sleep --> Work: звонок P0_0 или кнопка P2_0<br/>(wake по ISR hal_key →<br/>KEY_CHANGE → zclApp_KeepWork)
```

При уходе в сон (`APP_GOTO_SLEEP_EVT` в `Idle`) выставляется флаг `asleep`;
первый короткий клик после пробуждения кнопкой не меняет режим, а только
показывает текущий через LED и сбрасывает `asleep` (звонок тоже сбрасывает `asleep`)
— подробнее в [zcl_app.md](zcl_app.md#5-логика-кнопки-zclapp_btnclicks-zclapp_handlekeys).

## Таблица переходов

| № | Событие / триггер | Переход | Функция | Условия |
|---|---|---|---|---|
| 1 | Инициализация задачи | Boot → Work | `zclApp_Init` → `zclApp_KeepWork` (`zcl_app.c:129`) | battery-режим: `PWRMGR_HOLD`, таймер `APP_GOTO_SLEEP_EVT` через `KEEP_WORK_TIME` |
| 2 | Звонок: P0_0 (`KEY_INCOME_PORT`) press/release | Stay Work | `zclApp_HandleKeys` (`zcl_app.c:176`) | в начале обработчика — `zclApp_KeepWork()`: HOLD + перезапуск 5-сек таймера |
| 3 | Кнопка P2_0 press/release | Sleep → Work | ISR `hal_key` → `KEY_CHANGE` → `zclApp_HandleKeys` | пробуждение по прерыванию; `zclApp_KeepWork()` продлевает работу |
| 4 | `APP_GOTO_SLEEP_EVT` при `State == Idle` | Work → Sleep | `zclApp_event_loop` (`zcl_app.c:315-323`) | `HalLedSet(HAL_LED_ALL, OFF)`, `PWRMGR_CONSERVE` |
| 5 | `APP_GOTO_SLEEP_EVT` при `State != Idle` | Stay Work | `zclApp_event_loop` | звонок активен (`State != Idle`) — перезапуск `APP_GOTO_SLEEP_EVT` ещё на `KEEP_WORK_TIME` |

## Замечания по коду

- **Единственная точка входа в сон** — `APP_GOTO_SLEEP_EVT` при
  `State == Idle` (единственный вызов
  `PWRMGR_CONSERVE` в battery-режиме).
- **`zclApp_KeepWork()`** вызывается из двух мест: `zclApp_Init` (стартовое окно
  5 с) и `zclApp_HandleKeys` (нажатие кнопки или входящий звонок). Zigbee-активность
  (приём сообщений, ZCL-команды) сон **не** продлевает — end device во сне
  буферизуется родительским роутером, сообщения доставятся при следующем пробуждении.
- **Первый клик после сна** — при уходе в сон (`APP_GOTO_SLEEP_EVT` в `Idle`)
  выставляется флаг `asleep`; первый короткий клик в `Idle` после пробуждения
  не меняет режим, а только показывает текущий через LED и сбрасывает `asleep`
  (см. [zcl_app.md](zcl_app.md#5-логика-кнопки-zclapp_btnclicks-zclapp_handlekeys)).
  Входящий звонок тоже сбрасывает `asleep` — после звонка первый клик сразу меняет режим.
- **Защита от сна во время звонка** — проверка `State == Idle` в обработчике
  `APP_GOTO_SLEEP_EVT`: пока идёт Ring-последовательность (`Ring`/`Talk`/`Open`),
  таймер просто перезапускается.
- **`KEEP_WORK_TIME` (5000) < `FACTORY_RESET_HOLD_TIME_LONG` (10000)** —
  против комментария в `zcl_app.c:42-43`. При удержании кнопки >5 с устройство
  успевает уйти в CONSERVE до срабатывания factory reset; таймер
  `FACTORY_RESET_EVT` доживёт во сне и сработает при пробуждении, но логика
  «держать 10 секунд» нарушается.
- Сетевой вариант (`!ZIC_BATTERY_MODE`) — весь блок сна вырезан компилятором
  (`APP_GOTO_SLEEP_EVT` не объявлен в `zcl_app.h`), приложение сном не управляет.
- Компиляция battery-логики: `HAL_BOARD_CHDTECH_DEV` + `ZIC_BATTERY_MODE` (`Source/preinclude.h`).

## Связанные файлы

- Общая документация приложения: [zcl_app.md](zcl_app.md)
- Ring sequence: [ring_sequence.md](ring_sequence.md)
- Индекс документации: [README.md](README.md)
