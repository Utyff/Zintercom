# Ring sequence — граф состояний и событий

По коду `Source/zcl_app.c` (актуальная ревизия: звонок обрабатывается в
`zclApp_BellStarted`).
Состояния: `WorkState_t` — `Idle → Ring → Talk → Open`;
`Dropped` в коде никогда не используется.

Последовательность — цепочка событий-таймеров, которая ставится вперёд на каждом шаге:

```
звонок P0_0 → zclApp_BellStarted
  → APP_TALK_START_EVT (TimeRing) → APP_OPEN_DOOR_EVT (TimeTalk) → APP_RING_END_EVT (TimeOpen)
```

Плюс контрольный таймер `APP_BELL_STOP_EVT` (`TimeBell` сек), который ставится
при **каждом** звонке P0_0 (в т.ч. при `ModeOpen == Never`) и по истечении
вызывает `zclApp_RingEnd()` — это защита от зависшего звонка, когда линия
отпущена раньше времени.

Защита от сна в battery-режиме строится только на `State`
(`APP_GOTO_SLEEP_EVT` выполняется, только если `State == Idle`).

## Граф состояний (Mermaid)

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0 (PRESS), ModeOpen != Never<br/>zclApp_BellStarted:<br/>APP_TALK_START_EVT = TimeRing сек<br/>SendOnOff_CmdOn, State = Ring

    state Ring {
        [*] --> ЖдёмРазговора
        ЖдёмРазговора: ANSWER_PIN ещё = 0<br/>ждём APP_TALK_START_EVT
    }

    Ring --> Talk: APP_TALK_START_EVT<br/>zclApp_TalkStart

    Talk --> Open: APP_OPEN_DOOR_EVT (TimeTalk)<br/>MODE=Once/Always<br/>ANSWER_PIN = 0
    Talk --> Idle: APP_RING_END_EVT (TimeTalk)<br/>MODE=Drop<br/>zclApp_RingEnd

    state Open {
        [*] --> ДверьОткрыта
        ДверьОткрыта: ANSWER_PIN = 0 (разрыв линии)<br/>ждём APP_RING_END_EVT
    }

    Open --> Idle: APP_RING_END_EVT (TimeOpen)<br/>zclApp_RingEnd

    Idle --> Idle: звонок P0_0 (PRESS), ModeOpen == Never<br/>zclApp_BellStarted: APP_TALK_START_EVT НЕ ставится,<br/>State остаётся Idle, только APP_BELL_STOP_EVT (TimeBell)<br/>→ zclApp_RingEnd

    Ring --> Idle: отпущена линия домофона<br/>(RELEASE P0_0, State == Ring)<br/>без RingEnd
    Talk --> Idle: отпущена линия домофона<br/>(RELEASE P0_0, State != Idle)

    state Any {
        [*] --> ЛюбоеСостояние
        ЛюбоеСостояние: APP_BELL_STOP_EVT (TimeBell)<br/>→ zclApp_RingEnd из любого состояния
    }
```

## Таблица переходов

| № | Событие / триггер | Переход | Функция | Условия |
|---|---|---|---|---|
| 1 | Звонок P0_0 (`KEY_INCOME_PORT`), `HAL_KEY_PRESS`, `State == Idle`, `ModeOpen != Never` | Idle → Ring | `zclApp_HandleKeys` → `zclApp_BellStarted` | ставит `APP_TALK_START_EVT` на `TimeRing` сек и шлёт `zclGeneral_SendOnOff_CmdOn`; затем `State = Ring` + `zclApp_OneReport`; плюс `APP_BELL_STOP_EVT` на `TimeBell` сек |
| 2 | Звонок P0_0 (PRESS), `State == Idle`, `ModeOpen == Never` | Idle → Idle | `zclApp_BellStarted` | **TODO — режим `Never` сейчас в работе, требует исправления** (`// TODO fix Never mode`): таймер `APP_TALK_START_EVT` не ставится, `State` не меняется, `SendOnOff_CmdOn` не отправляется; ставится только `APP_BELL_STOP_EVT` на `TimeBell` сек |
| 3 | Звонок P0_0 (PRESS), `State != Idle` | без перехода | `zclApp_HandleKeys` | повторные звонки игнорируются (`zclApp_BellStarted` при `State != Idle` таймер не ставит, но перезапускает `APP_BELL_STOP_EVT`) |
| 4 | Линия отпущена (RELEASE P0_0) | Ring/Talk/Open → Idle | `zclApp_HandleKeys` | если `State == Ring` — просто `State = Idle` + отчёт («Bell stop»); иначе лог «Wrong status for RELEASE». **Таймеры сценария и пины не сбрасываются** |
| 5 | `APP_TALK_START_EVT` | Ring → Talk | `zclApp_TalkStart` | `ANSWER_PIN = 1`; при `ModeSound` — `HANDSET_PIN = 1`, иначе `CATCH_PIN = 0`. **Трубка всегда отключена от линии — линией управляет устройство Zigbee Intercom**; `State = Talk`; дальше: `Once/Always` → `APP_OPEN_DOOR_EVT` через `TimeTalk` сек, иначе (`Drop`) → `APP_RING_END_EVT` через `TimeTalk` сек |
| 6 | `APP_OPEN_DOOR_EVT` | Talk → Open | `zclApp_OpenDoor` | `Once/Always`: `ANSWER_PIN = 0` (разрыв линии), `State = Open`; трубка по-прежнему отключена — линией управляет устройство; всегда ставит `APP_RING_END_EVT` через `TimeOpen` сек |
| 7 | `APP_RING_END_EVT` | Talk/Open → Idle | `zclApp_RingEnd` | сброс пинов (`CATCH/HANDSET/ANSWER`), `SendOnOff_CmdOff`, `Once → Never`, `State = Idle`, отчёт, `APP_WORK_LED_EVT` через 50 мс |
| 8 | `APP_BELL_STOP_EVT` (`TimeBell` сек) | любое → Idle | `zclApp_RingEnd` | ставится при каждом звонке P0_0; по истечении завершает сценарий из любого состояния (защита от зависшего звонка) |

Действия кнопки P2_0 (клики, двойной клик, удержание, factory reset) во время
звонка не меняют состояния сценария — см. таблицу переходов и замечания в
[zcl_app.md](zcl_app.md#5-логика-кнопки-zclapp_btnclicks-zclapp_handlekeys).

## Замечания по коду

- Защита от сна во время звонка строится только на `State`:
  пока `State != Idle`, `APP_GOTO_SLEEP_EVT` перезапускается.
- **`APP_BELL_STOP_EVT` (`TimeBell`) снова используется** (был удалён в earlier
  ревизии): ставится в `zclApp_BellStarted` при каждом звонке P0_0 и по
  истечении вызывает `zclApp_RingEnd()` — страховка от зависшего звонка.
  Атрибут `TIMEBELL` (`TimeBell`, 0x0057) снова актуален.
- **`Dropped`** (`zcl_app.h`) помечен как `// never used as state` — фактический
  граф это `Idle → Ring → Talk → Open → Idle`.
- **Режимы `Never` и `Drop`** дают разный сценарий: в `zclApp_BellStarted` при
  `ModeOpen == Never` таймер `APP_TALK_START_EVT` НЕ ставится — звонок вообще
  не обрабатывается (в `Idle` остаётся только LED и `APP_BELL_STOP_EVT` по
  `TimeBell`); при `Drop` — полноценный сценарий Ring → Talk → RingEnd без
  открытия двери. Графы по всем режимам — в
  [call_state_diagrams.md](call_state_diagrams.md).
- **TODO: режим `Never` сейчас в работе, требует исправления**
  (`zclApp_BellStarted`, комментарий `// TODO fix Never mode`):
  при `Never` звонок не запускает сценарий и не отправляет `SendOnOff_CmdOn`;
  открытие двери при `Never` по клику кнопки — тоже TODO (`zclApp_BtnClicks`).
- **RELEASE линии**: при отпускании линии домофона (P0_0) состояние просто
  возвращается в `Idle`. Ожидаемые таймеры `APP_TALK_START_EVT` /
  `APP_OPEN_DOOR_EVT` / `APP_RING_END_EVT` не останавливаются, пины не сбрасываются;
  если к моменту срабатывания таймера `State` уже `Idle`, состояния в
  `zclApp_TalkStart`/`zclApp_OpenDoor` переставятся заново (`Talk`/`Open`).
  Защита от зависшего звонка — `APP_BELL_STOP_EVT` (`TimeBell`).
- **`Once`** автоматически сбрасывается в `Never` в `zclApp_RingEnd`.
- Все переходы в новые состояния сопровождаются репортом атрибутов
  (`zclApp_OneReport` → `bdb_RepChangedAttrValue` по кластеру `ZCL_INTERCOM`)
  и обновлением LED (`APP_WORK_LED_EVT` через 50 мс).
- В battery-режиме сон запрещён, пока `State != Idle` (защита от сна во время
  звонка; подробнее — [sleep_work_modes.md](sleep_work_modes.md)).
