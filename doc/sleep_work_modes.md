# Граф переходов состояний сна/работы

Код, отвечающий за сон, находится в блоках
`#if defined(ZIC_BATTERY_MODE)`
`#endif`
Он включается только в прошивках EndDevice которые предназначены для батарейного питания. 
Прошивки Router не имеют функции сна и должны работать с внешним питанием.

Ключевые элементы:

- `KEEP_WORK_TIME` (`Source/zcl_app.c`, 5000 мс) — окно бодрствования перед сном.
- `zclApp_KeepWork()` (`Source/zcl_app.c`) — «продлить работу»: выставляет
  `PWRMGR_HOLD` и перезапускает отложенный `APP_GOTO_SLEEP_EVT`;
- `APP_GOTO_SLEEP_EVT` (`Source/zcl_app.h`, 0x0400, объявлен только в
  battery-конфигурации) — событие-таймер ухода в сон;
- `PWRMGR_HOLD` / `PWRMGR_CONSERVE` — состояния OSAL power manager (`POWER_SAVING` включён в `Source/preinclude.h`).
- При включении режима «без звука» постоянное потребление тока составляет ~12 мА т.к. включены 2 оптрона - CATCH и HANDSET.
  В этом режиме батарейки типа AAA(1250 мА·ч) прослужат <5 дней.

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

## Smart sleep mode (`zclApp_Config.Smart`)

Второй (дополнительный) уровень сна end device — режим Smart sleep, реализован
по образцу проекта MODKAM-Flower (там флаг называется
`ComparisonPreviousData3`, ID 0x0216). Только battery-вариант; для Router
(сетевое питание) не действует.

| Значение | Poll rate | Поведение |
|---|---|---|
| `OFF` (по умолчанию) | `NLME_SetPollRate(0)` | Deep sleep: end device не опрашивает родителя, команды z2m буферизуются родительским роутером и выполняются после пробуждения (кнопка/звонок). Максимальный срок службы батареек |
| `ON` | `NLME_SetPollRate(SMART_SLEEP_POLL_RATE)` (6500 мс) | Периодический poll родителя: команды z2m доставляются с задержкой до ~6.5 с |

Применение — `zclApp_ApplySmartSleep()` (`Source/zcl_app.c`):
- при инициализации (после восстановления из NV);
- при изменении атрибута через Zigbee (`APP_SAVE_ATTRS_EVT` →
  `zclApp_SaveAttributesToNV()` → `zclApp_ApplySmartSleep()` → `zclApp_ConfigInit()`);
- при смене состояния сети (`ZDO_STATE_CHANGE`, состояние `DEV_END_DEVICE`)
  — сразу и повторно через 15 с (`APP_SMART_SLEEP_EVT`), т.к. стек-библиотека
  (`bdb.c`, `zstack-lib/commissioning.c`) сбрасывает poll rate на `POLL_RATE`
  или 0 при восстановлении соединения, а через 10 с после подключения
  `zclCommissioning_Sleep(true)` (`APP_COMMISSIONING_CLOCK_DOWN_POLING_RATE_EVT`)
  затирает poll rate в 0. Повторный вызов через 15 с переживает этот сброс.

Атрибут доступен в z2m как `smart_sleep` (ID 0x0216 `ComparisonPreviousData3`
в кластере genPowerCfg — как в MODKAM-Flower, см. [zcl_app_data.md](zcl_app_data.md)).

Режим работает совместно с `APP_GOTO_SLEEP_EVT`/`PWRMGR_CONSERVE`: OSAL power
manager усыпляет MCU между событиями, NWK poll-таймер будит его раз в 6.5 с
в режиме Smart sleep; звонок/кнопка (ISR hal_key) будят устройство всегда.

При уходе в сон (`APP_GOTO_SLEEP_EVT` в `Idle`) выставляется флаг `asleep`;
первый короткий клик после пробуждения кнопкой не меняет режим, а только
показывает текущий через LED и сбрасывает `asleep` (звонок тоже сбрасывает `asleep`)
— подробнее в [zcl_app.md](zcl_app.md#5-логика-кнопки-zclapp_btnclicks-zclapp_handlekeys).

## Таблица переходов

| № | Событие / триггер | Переход | Функция | Условия |
|---|---|---|---|---|
| 1 | Инициализация задачи | Boot → Work | `zclApp_Init` → `zclApp_KeepWork` | battery-режим: `PWRMGR_HOLD`, таймер `APP_GOTO_SLEEP_EVT` через `KEEP_WORK_TIME` |
| 2 | Звонок: P0_0 (`KEY_INCOME_PORT`) press/release | Stay Work | `zclApp_HandleKeys` | в начале обработчика — `zclApp_KeepWork()`: HOLD + перезапуск 5-сек таймера |
| 3 | Кнопка P2_0 press/release | Sleep → Work | ISR `hal_key` → `KEY_CHANGE` → `zclApp_HandleKeys` | пробуждение по прерыванию; `zclApp_KeepWork()` продлевает работу |
| 4 | `APP_GOTO_SLEEP_EVT` при `State == Idle` | Work → Sleep | `zclApp_event_loop` | `HalLedSet(HAL_LED_ALL, OFF)`, `asleep = true`, `PWRMGR_CONSERVE` |
| 5 | `APP_GOTO_SLEEP_EVT` при `State != Idle` | Stay Work | `zclApp_event_loop` | звонок активен (`State != Idle`) — перезапуск `APP_GOTO_SLEEP_EVT` ещё на `KEEP_WORK_TIME` |

## Замечания по коду

- **Единственная точка входа в сон** — `APP_GOTO_SLEEP_EVT` при
  `State == Idle` (единственный вызов
  `PWRMGR_CONSERVE` в battery-режиме).
- **Smart sleep** (`zclApp_Config.Smart`, z2m `smart_sleep`) управляет poll rate
  end device: `OFF` — `NLME_SetPollRate(0)` (deep sleep), `ON` — периодический
  poll каждые 6.5 с. Применяется `zclApp_ApplySmartSleep()` при старте, после
  записи атрибутов через Zigbee и при восстановлении сети
  (`ZDO_STATE_CHANGE` + отложенный повтор `APP_SMART_SLEEP_EVT` через 15 с,
  чтобы пережить сброс poll rate из `zstack-lib/commissioning.c`).
- **`zclApp_KeepWork()`** вызывается из трёх мест: `zclApp_Init` (стартовое окно
  5 с), `zclApp_HandleKeys` (нажатие кнопки или входящий звонок) и
  `zclApp_WorkWithLEDs` (после кликов, звонка и Zigbee-событий, доходящих до
  LED-обновления). Сам по себе приём Zigbee-сообщений сон **не** продлевает —
  end device во сне буферизуется родительским роутером, сообщения доставятся
  при следующем пробуждении.
- **Первый клик после сна** — при уходе в сон (`APP_GOTO_SLEEP_EVT` в `Idle`)
  выставляется флаг `asleep`; первый короткий клик в `Idle` после пробуждения
  не меняет режим, а только показывает текущий через LED и сбрасывает `asleep`
  (см. [zcl_app.md](zcl_app.md#5-логика-кнопки-zclapp_btnclicks-zclapp_handlekeys)).
  Входящий звонок тоже сбрасывает `asleep` — после звонка первый клик сразу меняет режим.
- **Защита от сна во время звонка** — проверка `State == Idle` в обработчике
  `APP_GOTO_SLEEP_EVT`: пока идёт Ring-последовательность (`Ring`/`Talk`/`Open`),
  таймер просто перезапускается.
- **`KEEP_WORK_TIME` (5000) < `FACTORY_RESET_HOLD_TIME_LONG` (10000)** —
  против комментария в `Source/zcl_app.c` (перед `KEEP_WORK_TIME`).
  При удержании кнопки >5 с устройство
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
