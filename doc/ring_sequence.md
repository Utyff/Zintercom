# Ring sequence — граф состояний и событий

По коду `Source/zcl_app.c` (коммит «ring circle rework»).
Состояния: `WorkState_t` — `Idle → Ring → Talk → Open`;
`Dropped` в коде никогда не используется.

Последовательность больше не шаговый автомат с одним таймером (`zclApp_RingRun`
и `APP_RING_RUN_EVT` удалены). Теперь это цепочка событий-таймеров, которая
ставится вперёд на каждом шаге:

```
звонок P0_0 → APP_TALK_START_EVT (TimeRing) → APP_OPEN_DOOR_EVT (TimeTalk) → APP_RING_END_EVT (TimeOpen)
```

Ключевой флаг — `isWaitForTalkStart` (`static byte`, `zcl_app.c`):

- ставится в `true` при **первом** звонке P0_0 в состоянии `Idle` (вместе с
  запуском таймера `APP_TALK_START_EVT`);
- снимается в `zclApp_RingEnd`;
- блокирует смену режимов кнопкой (`zclApp_BtnClicks`), пока звонок обрабатывается,
  и запрещает уход в сон (`APP_GOTO_SLEEP_EVT`, battery mode).

## Граф состояний (Mermaid)

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0 (PRESS)<br/>APP_TALK_START_EVT = TimeRing сек<br/>SendOnOff_CmdOn, isWaitForTalkStart = true

    state Ring {
        [*] --> ЖдёмРазговора
        ЖдёмРазговора: ANSWER_PIN ещё = 0<br/>ждём APP_TALK_START_EVT
    }

    Ring --> Talk: APP_TALK_START_EVT<br/>zclApp_TalkStart

    Talk --> Open: APP_OPEN_DOOR_EVT (TimeTalk)<br/>MODE=Once/Always<br/>ANSWER_PIN = 0
    Talk --> Idle: APP_RING_END_EVT (TimeTalk)<br/>MODE=Never/Drop<br/>zclApp_RingEnd

    state Open {
        [*] --> ДверьОткрыта
        ДверьОткрыта: ANSWER_PIN = 0 (разрыв линии)<br/>ждём APP_RING_END_EVT
    }

    Open --> Idle: APP_RING_END_EVT (TimeOpen)<br/>zclApp_RingEnd

    Ring --> Idle: отпущена линия домофона<br/>(RELEASE P0_0, State == Ring)<br/>без RingEnd
    Talk --> Idle: отпущена линия домофона<br/>(RELEASE P0_0, State != Idle)
```

## Таблица переходов

| № | Событие / триггер | Переход | Функция | Условия |
|---|---|---|---|---|
| 1 | Звонок P0_0 (`KEY_INCOME_PORT`), `HAL_KEY_PRESS`, `State == Idle` | Idle → Ring | `zclApp_HandleKeys` | если `isWaitForTalkStart == false`: ставит флаг, запускает `APP_TALK_START_EVT` на `TimeRing` сек и шлёт `zclGeneral_SendOnOff_CmdOn`; затем `State = Ring` + `zclApp_OneReport` |
| 2 | Звонок P0_0, `State != Idle` | без перехода | `zclApp_HandleKeys` | лог `"Wrong status for PRESS"` — повторные звонки игнорируются |
| 3 | Линия отпущена (RELEASE P0_0) | Ring/Talk/Open → Idle | `zclApp_HandleKeys` | если `State != Idle` — просто `State = Idle` + отчёт; **таймеры сценария и пины не сбрасываются** |
| 4 | `APP_TALK_START_EVT` | Ring → Talk | `zclApp_TalkStart` | `ANSWER_PIN = 1`; при `ModeSound` — `HANDSET_PIN = 1`, иначе `CATCH_PIN = 0`; `State = Talk`; дальше: `Once/Always` → `APP_OPEN_DOOR_EVT` через `TimeTalk` сек, иначе `APP_RING_END_EVT` через `TimeTalk` сек |
| 5 | `APP_OPEN_DOOR_EVT` | Talk → Open | `zclApp_OpenDoor` | `Once/Always`: `ANSWER_PIN = 0`, `State = Open`; всегда ставит `APP_RING_END_EVT` через `TimeOpen` сек |
| 6 | `APP_RING_END_EVT` | Talk/Open → Idle | `zclApp_RingEnd` | сброс пинов (`CATCH/HANDSET/ANSWER`), `SendOnOff_CmdOff`, `Once → Never`, `isWaitForTalkStart = false`, `State = Idle`, отчёт, `APP_WORK_LED_EVT` через 50 мс |
| 7 | Короткий клик P2_0 (`APP_BTN_CLICK_EVT`) | без перехода | `zclApp_BtnClicks(1)` | только если `State == Idle && !isWaitForTalkStart` — циклическая смена `ModeOpen: Never → Once → Always → Drop → Never`. Иначе — ничего (открытие двери при `Never` — TODO в коде) |
| 8 | Двойной клик P2_0 (`APP_BTN_DOUBLE_EVT`) | без перехода | `zclApp_BtnClicks(2)` | только если `State == Idle` — переключение `ModeSound` (+ немедленная смена `HANDSET_PIN`/`CATCH_PIN`) |
| 9 | Long press P2_0 (`APP_BTN_HOLD_EVT`) | без перехода | `zclApp_BtnClicks(255)` | если `Idle && !isWaitForTalkStart` — сброс режимов (`ModeOpen = Never`, `ModeSound = SOUND_ENABLED`, `HANDSET_PIN = 0`, `CATCH_PIN = 1`); иначе — ничего (drop/open звонка — TODO в коде) |

## Замечания по коду

- **`APP_RING_RUN_EVT` и `APP_RING_STOP_EVT` удалены** (вместе с функцией
  `zclApp_RingRun`). Атрибут `TIMEBELL` (`TimeBell`) остаётся в таблице
  атрибутов, но в коде больше не используется — завершение звонка теперь
  привязано к переднему/заднему фронту линии (P0_0) и к таймеру `TimeTalk`.
- **`Dropped`** (`zcl_app.h`) помечен как `// never used as state` — фактический
  граф это `Idle → Ring → Talk → Open → Idle`.
- **Режим `Never` и `Drop`** теперь дают одинаковый сценарий: после `TimeRing`
  сек начинается разговор (`APP_TALK_START_EVT`), а по истечении `TimeTalk` сек
  сразу `zclApp_RingEnd` (ветка `else` в `zclApp_TalkStart`). Отличия между
  `Never` и `Drop` в текущем коде нет (открытие двери при `Never` по клику
  кнопки — TODO).
- **RELEASE линии**: при отпускании линии домофона (P0_0) состояние просто
  возвращается в `Idle`. Ожидаемые таймеры `APP_TALK_START_EVT` /
  `APP_OPEN_DOOR_EVT` / `APP_RING_END_EVT` не останавливаются, пины не сбрасываются;
  если к моменту срабатывания таймера `State` уже `Idle`, состояния в
  `zclApp_TalkStart`/`zclApp_OpenDoor` переставятся заново (`Talk`/`Open`).
- **`Once`** автоматически сбрасывается в `Never` в `zclApp_RingEnd`.
- Все переходы в новые состояния сопровождаются репортом атрибутов
  (`zclApp_OneReport` → `bdb_RepChangedAttrValue` по кластеру `ZCL_INTERCOM`)
  и обновлением LED (`APP_WORK_LED_EVT` через 50 мс).
- В battery-режиме сон запрещён, пока `State != Idle` **или**
  `isWaitForTalkStart == true` (защита от сна в окне `TimeRing` до начала
  разговора).
