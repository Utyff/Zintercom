# Графы переходов состояний во время вызова по режимам

По коду `Source/zcl_app.c` (коммит «ring circle rework»).
Состояния: `WorkState_t` — `Idle → Ring → Talk → Open`;
`Dropped` в коде никогда не используется.

Режим задаётся атрибутом `ModeOpen` (`WorkMode_t`): `Never`, `Once`, `Always`, `Drop`.

Сценарий звонка — цепочка событий-таймеров (см. [ring_sequence.md](ring_sequence.md)):

```
звонок P0_0 → APP_TALK_START_EVT (TimeRing) → APP_OPEN_DOOR_EVT (TimeTalk) → APP_RING_END_EVT (TimeOpen)
```

- Звонок P0_0 (PRESS) в состоянии `Idle` переводит в `Ring`, запускает
  `APP_TALK_START_EVT` на `TimeRing` сек, шлёт `SendOnOff_CmdOn` и ставит флаг
  `isWaitForTalkStart` (блокирует смену режимов кнопкой и уход в сон).
- RELEASE линии домофона (P0_0) возвращает состояние в `Idle` **без сброса**
  таймеров сценария и пинов.
- Кнопка P2_0 во время звонка сейчас **ничего не делает** (открытие двери при
  `Never` и прерывание звонка — TODO в коде `zclApp_BtnClicks`).

---

## Режим Never

Дверь никогда не открывается автоматически. Звонок: `Ring` → (TimeRing) →
`Talk` → (TimeTalk) → завершение без открытия.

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
        Разговор: APP_RING_END_EVT = TimeTalk сек<br/>(MODE=Never/Drop — без открытия)
    }

    Talk --> Idle: APP_RING_END_EVT<br/>(TimeTalk истёк)<br/>zclApp_RingEnd

    Ring --> Idle: RELEASE линии P0_0<br/>(State = Idle, таймеры не сбрасываются)
```

**Таблица переходов:**

| № | Событие / триггер | Переход | Условия |
|---|---|---|---|
| 1 | Звонок P0_0 (PRESS), `State == Idle` | Idle → Ring | `APP_TALK_START_EVT` на `TimeRing` сек; `SendOnOff_CmdOn`; `isWaitForTalkStart = true` |
| 2 | `APP_TALK_START_EVT` | Ring → Talk | `zclApp_TalkStart`; таймер `APP_RING_END_EVT` на `TimeTalk` сек (режим `Never`) |
| 3 | `APP_RING_END_EVT` | Talk → Idle | `zclApp_RingEnd`; сброс пинов, `SendOnOff_CmdOff` |
| 4 | RELEASE линии P0_0 | Ring/Talk/Open → Idle | `State = Idle` + отчёт; таймеры и пины не трогаются |
| 5 | Клик/long press кнопки P2_0 во время звонка | без перехода | в текущем коде — TODO (раньше: Never → Once и drop звонка) |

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

Звонок завершается без открытия двери. Отличий от `Never` в текущем коде нет:
в `zclApp_TalkStart` для `Never`/`Drop` ставится `APP_RING_END_EVT` через
`TimeTalk` сек, состояние `Open` не достигается (переход Talk → Idle напрямую).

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

Кнопка влияет только на режимы и только когда нет входящего звонка
(`State == Idle && !isWaitForTalkStart`):

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Idle: короткий клик<br/>(смена ModeOpen:<br/>Never>Once>Always>Drop>Never)<br/>двойной клик<br/>(смена ModeSound)<br/>long press<br/>(сброс: Never + Sound On)

    note right of Idle
        При isWaitForTalkStart == true
        (звонок обрабатывается) —
        все клики игнорируются.
        Открытие двери при Never и
        прерывание звонка — TODO.
    end note
```

Во время вызова (`Ring`/`Talk`/`Open`) кнопка в текущем коде не выполняет
никаких действий (логика «открыть дверь при Never» и «drop звонка» — TODO
в `zclApp_BtnClicks`).

---

## Замечания по коду

- **`Dropped`** (`zcl_app.h`) помечен как `// never used as state` — фактический
  граф это `Idle → Ring → Talk → Open → Idle`.
- **`APP_RING_RUN_EVT` / `APP_RING_STOP_EVT`** удалены в этом комите; сценарий
  идёт по цепочке `APP_TALK_START_EVT → APP_OPEN_DOOR_EVT → APP_RING_END_EVT`.
  Атрибут `TIMEBELL` больше не используется кодом.
- **`Never` и `Drop`** дают одинаковый сценарий (`Talk` → завершение без
  открытия); ручное открытие текущим звонком при `Never` — TODO.
- **RELEASE линии**: возврат в `Idle` не останавливает таймеры сценария и не
  сбрасывает пины; отложенные события переставят состояние заново.
- При каждом завершении (`RingEnd`) если `ModeOpen == Once`, он автоматически
  сбрасывается в `Never`.
- Все переходы в новые состояния сопровождаются репортом атрибутов
  (`zclApp_OneReport`) и обновлением LED (`APP_WORK_LED_EVT` через 50 мс).
- Значения таймеров по умолчанию (`zcl_app_data.c`): `TimeRing=3`, `TimeTalk=2`,
  `TimeOpen=2`, `TimeBell=2` (сек), `TimeReport=30` (мин).
