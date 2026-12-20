# Графы переходов состояний во время вызова по режимам

По коду `Source/zcl_app.c` (коммит «ring circle rework»).
Состояния: `WorkState_t` — `Idle → Ring → Talk → Open`;
`Dropped` в коде никогда не используется.

Режим задаётся атрибутом `ModeOpen` (`WorkMode_t`): `Never`, `Once`, `Always`, `Drop`.

Сценарий звонка — цепочка событий-таймеров (см. [ring_sequence.md](ring_sequence.md)):

```
звонок P0_0 → APP_TALK_START_EVT (TimeRing) → APP_OPEN_DOOR_EVT (TimeTalk) → APP_RING_END_EVT (TimeOpen)
```

- Звонок P0_0 (PRESS) в состоянии `Idle` обрабатывается `zclApp_BellStarted`:
  при `ModeOpen != Never` состояние переводится в `Ring`, запускается
  `APP_TALK_START_EVT` на `TimeRing` сек и отправляется `SendOnOff_CmdOn`;
  при каждом звонке также ставится контрольный `APP_BELL_STOP_EVT` (`TimeBell`)
  → `zclApp_RingEnd()`. При `ModeOpen == Never` звонок не обрабатывается
  (State остаётся `Idle`, только `APP_BELL_STOP_EVT`).
- Кнопка P2_0 во время звонка сейчас **ничего не делает** (открытие двери при
  `Never` и прерывание звонка — TODO в коде `zclApp_BtnClicks`); единственное
  действие кнопки, доступное во время звонка, — factory reset/join по долгому
  удержанию (`zclFactoryResetter_HandleKeys`).

---

## Режим Never

**TODO — режим `Never` сейчас в работе, требует исправления.**
Дверь никогда не открывается автоматически. В текущем коде при `ModeOpen == Never`
звонок вообще не обрабатывается: `zclApp_BellStarted` не ставит таймер
`APP_TALK_START_EVT` (ветка `if (zclApp_Config.ModeOpen != Never)`), `State`
остаётся `Idle`, шлётся только `APP_BELL_STOP_EVT` на `TimeBell` сек
(→ `zclApp_RingEnd`). `SendOnOff_CmdOn` при этом НЕ отправляется.

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Idle: звонок P0_0 (PRESS)<br/>ModeOpen == Never:<br/>APP_TALK_START_EVT НЕ ставится<br/>State остаётся Idle<br/>APP_BELL_STOP_EVT = TimeBell сек<br/>→ zclApp_RingEnd

    note right of Idle
        В текущем коде при Never
        звонок не переводит в Ring:
        нет SendOnOff_CmdOn,
        нет ANSWER/HANDSET/CATCH.
    end note
```

**Таблица переходов:**

| № | Событие / триггер | Переход | Условия |
|---|---|---|---|
| 1 | Звонок P0_0 (PRESS), `State == Idle`, `ModeOpen == Never` | Idle → Idle | `zclApp_BellStarted`: таймер `APP_TALK_START_EVT` не ставится, `State` не меняется, `SendOnOff_CmdOn` не отправляется; ставится `APP_BELL_STOP_EVT` на `TimeBell` сек |
| 2 | `APP_BELL_STOP_EVT` (TimeBell) | Idle → Idle | `zclApp_RingEnd`; сброс пинов, `SendOnOff_CmdOff` |
| 3 | RELEASE линии P0_0 | без перехода | в `Idle` — «Wrong status for RELEASE» |
| 4 | Клик/long press кнопки P2_0 во время звонка | без перехода | в текущем коде — TODO (раньше: Never → Once и drop звонка) |

> **Примечание:** раньше (до правок) `Never` и `Drop` давали одинаковый сценарий
> Ring → Talk → RingEnd; в текущем коде `Never` звонок не обрабатывает.
> Открытие двери текущим звонком при `Never` — TODO.

---

## Режим Once

Дверь открывается один раз за вызов. После вызова режим автоматически
сбрасывается в `Never` (в `zclApp_RingEnd`).

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0 (PRESS)<br/>APP_TALK_START_EVT = TimeRing сек

    state Ring {
        [*] --> Звоним
        Звоним: ждём APP_TALK_START_EVT<br/>(TimeRing сек до ответа)
    }

    Ring --> Talk: APP_TALK_START_EVT<br/>zclApp_TalkStart<br/>ANSWER_PIN = 1

    state Talk {
        [*] --> Разговор
        Разговор: APP_OPEN_DOOR_EVT = TimeTalk сек
    }

    Talk --> Open: APP_OPEN_DOOR_EVT<br/>zclApp_OpenDoor<br/>ANSWER_PIN = 0<br/>APP_RING_END_EVT = TimeOpen сек

    state Open {
        [*] --> ДверьОткрыта
        ДверьОткрыта: линия разомкнута<br/>(ANSWER_PIN = 0)
    }

    Open --> Idle: APP_RING_END_EVT<br/>(TimeOpen истёк)<br/>zclApp_RingEnd<br/>ModeOpen → Never
```

**Таблица переходов:**

| № | Событие / триггер | Переход | Условия |
|---|---|---|---|
| 1 | Звонок P0_0 (PRESS), `State == Idle` | Idle → Ring | как в других режимах |
| 2 | `APP_TALK_START_EVT` | Ring → Talk | `zclApp_TalkStart`; таймер `APP_OPEN_DOOR_EVT` на `TimeTalk` сек (`Once`/`Always`) |
| 3 | `APP_OPEN_DOOR_EVT` | Talk → Open | `ANSWER_PIN = 0`; таймер `APP_RING_END_EVT` на `TimeOpen` сек |
| 4 | `APP_RING_END_EVT` | Open → Idle | `zclApp_RingEnd`; сброс пинов, `SendOnOff_CmdOff`; `Once → Never` |
| 5 | RELEASE линии P0_0 | Ring/Talk/Open → Idle | `State = Idle` + отчёт; таймеры и пины не сбрасываются |

---

## Режим Always

Дверь открывается при каждом вызове. Сценарий идентичен `Once`, но режим
**не сбрасывается** после вызова.

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0 (PRESS)<br/>APP_TALK_START_EVT = TimeRing сек

    Ring --> Talk: APP_TALK_START_EVT<br/>zclApp_TalkStart<br/>ANSWER_PIN = 1

    Talk --> Open: APP_OPEN_DOOR_EVT (TimeTalk)<br/>zclApp_OpenDoor<br/>ANSWER_PIN = 0<br/>APP_RING_END_EVT = TimeOpen сек

    Open --> Idle: APP_RING_END_EVT<br/>(TimeOpen истёк)<br/>zclApp_RingEnd<br/>(ModeOpen остаётся Always)
```

**Таблица переходов:**

| № | Событие / триггер | Переход | Условия |
|---|---|---|---|
| 1 | Звонок P0_0 (PRESS), `State == Idle` | Idle → Ring | как в других режимах |
| 2 | `APP_TALK_START_EVT` | Ring → Talk | `zclApp_TalkStart`; таймер `TimeTalk` сек |
| 3 | `APP_OPEN_DOOR_EVT` | Talk → Open | `ANSWER_PIN = 0`; таймер `TimeOpen` сек |
| 4 | `APP_RING_END_EVT` | Open → Idle | `zclApp_RingEnd`; `ModeOpen` **не** сбрасывается |
| 5 | RELEASE линии P0_0 | Ring/Talk/Open → Idle | `State = Idle` + отчёт |

---

## Режим Drop

Звонок завершается без открытия двери (переход Talk → Idle напрямую,
состояние `Open` не достигается). В отличие от `Never`, при `Drop` звонок
**обрабатывается полноценно**: Ring → Talk → RingEnd.

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0 (PRESS)<br/>APP_TALK_START_EVT = TimeRing сек

    Ring --> Talk: APP_TALK_START_EVT<br/>zclApp_TalkStart<br/>ANSWER_PIN = 1

    state Talk {
        [*] --> Ответ
        Ответ: APP_RING_END_EVT = TimeTalk сек<br/>(дверь не открывается)
    }

    Talk --> Idle: APP_RING_END_EVT<br/>(TimeTalk истёк)<br/>zclApp_RingEnd
```

**Таблица переходов:**

| № | Событие / триггер | Переход | Условия |
|---|---|---|---|
| 1 | Звонок P0_0 (PRESS), `State == Idle` | Idle → Ring | как в других режимах |
| 2 | `APP_TALK_START_EVT` | Ring → Talk | `zclApp_TalkStart`; таймер `APP_RING_END_EVT` на `TimeTalk` сек |
| 3 | `APP_RING_END_EVT` | Talk → Idle | `zclApp_RingEnd` (дверь не открывается, `ModeOpen` не сбрасывается) |
| 4 | RELEASE линии P0_0 | Ring/Talk/Open → Idle | `State = Idle` + отчёт |

---

## Управление кнопкой P2_0

Кнопка влияет только на режимы и только когда нет входящего звонка.
Полная логика кнопки (клики, двойной клик, удержание, factory reset) —
в [zcl_app.md](zcl_app.md#5-логика-кнопки-zclapp_btnclicks-zclapp_handlekeys).

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Idle: короткий клик<br/>(смена ModeOpen:<br/>Never>Once>Always>Drop>Never)<br/>двойной клик<br/>(смена ModeSound)<br/>long press<br/>(сброс: Never + Sound On)

    note right of Idle
        Все клики игнорируются.
        Открытие двери при Never и
        прерывание звонка — TODO.
    end note
```

---

## Замечания по коду

- **`APP_RING_RUN_EVT` / `APP_RING_STOP_EVT`** удалены в этом комите; сценарий
  идёт по цепочке `APP_TALK_START_EVT → APP_OPEN_DOOR_EVT → APP_RING_END_EVT`.
  Атрибут `TIMEBELL` (`TimeBell`) снова используется: контрольный таймер
  `APP_BELL_STOP_EVT` (`TimeBell` сек) ставится при каждом звонке P0_0
  (`zclApp_BellStarted`) и по истечении вызывает `zclApp_RingEnd()`.
- **`Never` и `Drop`** в текущем коде различаются: при `Never` звонок не
  обрабатывается (`zclApp_BellStarted` не ставит `APP_TALK_START_EVT`), при
  `Drop` — сценарий Ring → Talk → RingEnd без открытия. **TODO: режим `Never`
  сейчас в работе, требует исправления** (`// TODO fix Never mode`);
  ручное открытие текущим звонком при `Never` — тоже TODO.
- Значения таймеров по умолчанию (`zcl_app_data.c`): `TimeRing=3`, `TimeTalk=2`,
  `TimeOpen=2`, `TimeBell=2` (сек), `TimeReport=30` (мин).
