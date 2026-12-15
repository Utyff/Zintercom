# Ring sequence — граф состояний и событий

По коду `Source/zcl_app.c` (`WorkState_t`: `Idle → Ring → Talk → Open`;
`Dropped` в коде никогда не используется).

## Граф состояний (Mermaid)

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0<br/>APP_RING_RUN_EVT

    state Ring {
        [*] --> Звоним
        Звоним: MODE≠Never — таймер TimeRing сек<br/>MODE=Never — ждём таймер APP_RING_STOP_EVT
    }

    Ring --> Talk: таймер APP_RING_RUN_EVT<br/>(только MODE≠Never)
    Ring --> Idle: таймер APP_RING_STOP_EVT<br/>(TIMEOUT MODE=Never)
    Ring --> Talk: long press P2_0<br/>(TalkStart, APP_RING_STOP_EVT через 250 мс)

    state Talk {
        [*] --> Разговор
        Разговор: ANSWER_PIN=1<br/>таймер APP_RING_RUN_EVT = TimeTalk сек
    }

    Talk --> Open: таймер APP_RING_RUN_EVT<br/>MODE=Once/Always<br/>ANSWER_PIN=0, таймер TimeOpen сек
    Talk --> Idle: таймер APP_RING_RUN_EVT<br/>MODE=Drop (fall-through в Open)

    state Open {
        [*] --> ДверьОткрыта
        ДверьОткрыта: таймер APP_RING_RUN_EVT = TimeOpen сек
    }

    Open --> Idle: таймер APP_RING_RUN_EVT<br/>(zclApp_RingEnd)

    Idle --> Idle: звонок P0_0 в MODE=Never<br/>(не переходит в Ring)
```

## Таблица переходов

| № | Событие / триггер | Переход | Функция | Условия |
|---|---|---|---|---|
| 1 | Звонок: P0_0 (`KEY_INCOME_PORT`), `HAL_KEY_PRESS` | Idle → Ring | `zclApp_HandleKeys` → таймер `APP_RING_RUN_EVT` (50 мс) | только если `State == Idle`; запускает `APP_RING_STOP_EVT` на `TimeBell` сек |
| 2 | `APP_RING_RUN_EVT` | Idle → Ring | `zclApp_RingRun` | таймер `TimeRing` сек, если `ModeOpen != Never`; в `Never` — таймер stays=250 мс |
| 3 | `APP_RING_RUN_EVT` | Ring → Talk | `zclApp_RingRun` → `zclApp_TalkStart` | **только `ModeOpen != Never`**; таймер `TimeTalk` сек |
| 4 | `APP_RING_STOP_EVT` (таймаут звонка) | Ring → Idle | `zclApp_event_loop` → `zclApp_RingEnd` | срабатывает если состояние ещё `Ring` (режим Never или звонок не принят) |
| 5 | Long press кнопки (`APP_BTN_HOLD_EVT`, count=255) | Ring → Talk | `zclApp_BtnClicks` → `zclApp_TalkStart` | прерывает `APP_RING_RUN_EVT`, новый на `TimeTalk` сек; затем `State = Open` и `APP_RING_STOP_EVT` через 250 мс → пропуск «открытия», завершение через `RingEnd` |
| 6 | `APP_RING_RUN_EVT` | Talk → Open | `zclApp_RingRun` | `ModeOpen == Once` или `Always`; `ANSWER_PIN = 0`; таймер `TimeOpen` сек |
| 7 | `APP_RING_RUN_EVT` | Talk → Idle | `zclApp_RingRun` | `ModeOpen == Drop` (fall-through в `case Open` → `zclApp_RingEnd`, завершение без открытия двери) |
| 8 | `APP_RING_RUN_EVT` | Open → Idle | `zclApp_RingRun` → `zclApp_RingEnd` | по истечении `TimeOpen` сек; сброс пинов, `SendOnOff_CmdOff`, `Once → Never` |
| 9 | Звонок P0_0 при `State != Idle` | без перехода | `zclApp_HandleKeys` | перезапускает только `APP_RING_STOP_EVT` |
| 10 | Короткий клик кнопки в Ring при `ModeOpen == Never` | без перехода | `zclApp_BtnClicks` | меняет `ModeOpen: Never → Once` (ожидание открытия на следующем шаге) |

## Замечания по коду

- **`Dropped`** (`zcl_app.h`) помечен как `// never used as state` — фактический граф
  это `Idle → Ring → Talk → Open → Idle`. Коммент в `zclApp_RingRun`
  («Idle>Ring>Talk>Open>Dropped») описывает логическую последовательность, а не реальные состояния.
- **Режим `Never`**: переход в `Ring` происходит сразу (шаг `case Idle` выполняется всегда),
  но `APP_RING_RUN_EVT` с таймаутом 250 мс не перезапускается → устройство «зависает»
  в `Ring` до таймера `APP_RING_STOP_EVT` (`TimeBell`) или до long press.
- **Режим `Drop`**: на шаге `Talk` нет `break` — fall-through в `case Open` вызывает
  `zclApp_RingEnd()` сразу, поэтому `State` становится `Idle` (через `RingEnd`), а не `Open`.
- При каждом завершении (`RingEnd`) если `ModeOpen == Once`, он автоматически сбрасывается в `Never`.
- Все переходы в новые состояния сопровождаются репортом атрибутов (`zclApp_OneReport`)
  и обновлением LED (`APP_WORK_LED_EVT` через 50 мс).