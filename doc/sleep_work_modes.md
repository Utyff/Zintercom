# Граф переходов состояний сна/работы

По коду `Source/zcl_app.c`. Power-management скомпилирован только под
`#if defined(ZIC_BATTERY_MODE)` (вариант 2xAAA). Сетевой вариант (`HAL_BOARD_TARGET`)
не управляет сном — роутер всегда активен.

Ключевые элементы:

- `isRingOn` / `isLedOn` (`zcl_app.c:40-41`) — флаги активности;
- `PWRMGR_HOLD` / `PWRMGR_CONSERVE` — состояния OSAL power manager (`POWER_SAVING` включён в `Source/preinclude.h:41`);
- переходы делают только `zclApp_HandleKeys()` (звонок), `zclApp_RingEnd()` и `zclApp_WorkWithLEDs()`.

## Граф состояний (Mermaid)

```mermaid
stateDiagram-v2
    [*] --> Sleep

    state Sleep {
        S: PWRMGR_CONSERVE<br/>isLedOn=false, isRingOn=false<br/>MCU засыпает между событиями
    }

    state Work {
        [*] --> Active
        Active: PWRMGR_HOLD<br/>MCU не засыпает
    }

    Sleep --> Work: звонок P0_0 press<br/>(HandleKeys: PWRMGR_HOLD,<br/>isRingOn=true, запуск Ring sequence)
    Sleep --> Work: кнопка P2_0 press<br/>(wake по ISR hal_key,<br/>APP_BTN_*_EVT → WorkWithLEDs:<br/>isLedOn=true, PWRMGR_HOLD)

    note right of Work
        Рабочие события держат HOLD:
        - Ring sequence (таймеры RING_RUN/RING_STOP)
        - LED-событие APP_WORK_LED_EVT (2 сек)
        - APP_REPORT_EVT, APP_SAVE_ATTRS_EVT
    end note

    Work --> Sleep: WorkWithLEDs через 2 сек<br/>(isLedOn=true→false: LED off,<br/>isRingOn==false → PWRMGR_CONSERVE)
    Work --> Sleep: RingEnd<br/>(isRingOn=false и isLedOn==false<br/>→ PWRMGR_CONSERVE)

    note right of Sleep
        Work→Sleep НЕ происходит, если
        isRingOn==true (идёт звонок):
        LED гаснут, но HOLD сохраняется
        до RingEnd
    end note
```

## Таблица переходов

| № | Событие / триггер | Переход | Функция | Условия |
|---|---|---|---|---|
| 1 | Звонок: P0_0 (`KEY_INCOME_PORT`), `HAL_KEY_PRESS`, `State == Idle` | Sleep → Work | `zclApp_HandleKeys` (`zcl_app.c:165-166`) | `PWRMGR_HOLD`, `isRingOn = true`; запускает Ring sequence (`APP_RING_RUN_EVT` 50 мс) и `APP_RING_STOP_EVT` (`TimeBell` сек) |
| 2 | Кнопка P2_0 press/release | Sleep → Work | ISR `hal_key` → `KEY_CHANGE` → `zclApp_HandleKeys` → таймеры `APP_BTN_CLICK/DOUBLE/HOLD_EVT` | пробуждение по прерыванию; `APP_WORK_LED_EVT` (50 мс) → `WorkWithLEDs`: `isLedOn=true`, `PWRMGR_HOLD`, повторный `APP_WORK_LED_EVT` через 2000 мс |
| 3 | `APP_WORK_LED_EVT` при `isLedOn == true` | Work → Sleep | `zclApp_WorkWithLEDs` (`zcl_app.c:412-419`) | гасит все LED (`HAL_LED_OFF`), `isLedOn=false`; **если `isRingOn == false`** → `PWRMGR_CONSERVE` |
| 4 | `APP_WORK_LED_EVT` при `isLedOn == false` | Stay Work | `zclApp_WorkWithLEDs` (`zcl_app.c:421-423`) | включает LED, `isLedOn=true`, `PWRMGR_HOLD`, таймер 2 сек (период подсветки) |
| 5 | Завершение звонка | Work → Sleep | `zclApp_RingEnd` (`zcl_app.c:395-397`) | `isRingOn=false`; если `isLedOn==false` (LED уже погашены) → сразу `PWRMGR_CONSERVE` |
| 6 | Ring sequence идёт (`isRingOn == true`) | Stay Work | `WorkWithLEDs` | подсветка LED гаснет, но `CONSERVE` **не** выставляется — HOLD держится до `RingEnd` |

## Замечания по коду

- **Единственная точка входа в сон** — `PWRMGR_CONSERVE`, выставляется в двух местах:
  `WorkWithLEDs` (по таймеру 2 сек после подсветки) и `RingEnd` (если LED уже не горят).
- **Флаг `isRingOn`** — «предохранитель» от сна во время звонка: без него LED-логика
  усыпила бы устройство посреди Ring sequence. Снимается только в `RingEnd`.
- **Флаг `isLedOn`** — состояние 2-секундной подсветки LED; цикл:
  `WorkWithLEDs(false) → HOLD + LED on → через 2000 мс WorkWithLEDs(true) → LED off + CONSERVE`.
- `PWRMGR_HOLD` при звонке (`HandleKeys`) дублируется с `WorkWithLEDs` — звонок стартует,
  LED-событие ещё не успело выставить HOLD.
- Сетевой вариант (`!ZIC_BATTERY_MODE`) — блок power management вырезан компилятором,
  приложение сном не управляет.
- Компиляция только в battery-конфигурации: `HAL_BOARD_CHDTECH_DEV` + `ZIC_BATTERY_MODE`
  (`Source/preinclude.h`).

## Связанные файлы

- Ring sequence: [doc/ring_sequence.md](ring_sequence.md)
- Общая документация приложения: [doc/zcl_app.md](zcl_app.md)
