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
  во всех режимах (в т.ч. `Never`) состояние переводится в `Ring` и
  отправляется `SendOnOff_CmdOn`; при `ModeOpen != Never` дополнительно
  ставится `APP_TALK_START_EVT` на `TimeRing` сек. Контрольный
  `APP_BELL_STOP_EVT` (`TimeBell`) → `zclApp_RingEnd()` ставится при звонке
  **только в состояниях `Idle`/`Ring`**; при входе в `Talk` он отменяется,
  повторный звонок во время `Talk`/`Open` его не перезапускает.
  При `ModeOpen == Never` сценарий останавливается на этапе `Ring`:
  дверь автоматически не открывается.
- Кнопка P2_0 во время звонка сейчас **ничего не делает** (открытие двери при
  `Never` и прерывание звонка — TODO в коде `zclApp_BtnClicks`); единственное
  действие кнопки, доступное во время звонка, — factory reset/join по долгому
  удержанию (`zclFactoryResetter_HandleKeys`).

---

## Режим Never

Дверь никогда не открывается автоматически. Звонок обрабатывается — этап `Ring`:
состояние переводится в `Ring`, отправляется `SendOnOff_CmdOn` (уведомление
о звонке через привязку), горит LED. Таймер `APP_TALK_START_EVT` не ставится —
фазы `Talk/Open` нет. После `TimeBell` сек контрольный `APP_BELL_STOP_EVT`
вызывает `zclApp_RingEnd()` (сброс пинов, `SendOnOff_CmdOff`, `State = Idle`).

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0 (PRESS)<br/>ModeOpen == Never:<br/>APP_TALK_START_EVT НЕ ставится<br/>SendOnOff_CmdOn, State = Ring

    state Ring {
        [*] --> Звоним
        Звоним: ждём APP_BELL_STOP_EVT (TimeBell сек)<br/>дверь автоматически не открывается
    }

    Ring --> Idle: APP_BELL_STOP_EVT (TimeBell истёк)<br/>zclApp_RingEnd<br/>сброс пинов, SendOnOff_CmdOff
```

**Таблица переходов:**

| № | Событие / триггер | Переход | Условия |
|---|---|---|---|
| 1 | Звонок P0_0 (PRESS), `State == Idle`, `ModeOpen == Never` | Idle → Ring | `zclApp_BellStarted`: `APP_TALK_START_EVT` не ставится, отправляется `SendOnOff_CmdOn`, `State = Ring` + отчёт; ставится `APP_BELL_STOP_EVT` на `TimeBell` сек |
| 2 | `APP_BELL_STOP_EVT` (TimeBell) | Ring → Idle | `zclApp_RingEnd`; сброс пинов, `SendOnOff_CmdOff` |
| 3 | RELEASE линии P0_0 | Ring → Idle | `State = Idle` + отчёт ("Bell stop") |
| 4 | Клик/long press кнопки P2_0 во время звонка | без перехода | в текущем коде — TODO (открытие двери текущим звонком; осознанно не реализовано: `ANSWER_PIN = 1` работает только в фазе `Talk`) |

> **Примечание:** раньше (до правок) при `Never` звонок вообще не обрабатывался;
> теперь этап `Ring` выполняется в любом режиме, а `Never` отличается тем,
> что не запускает фазу `Talk/Open`.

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
  `APP_BELL_STOP_EVT` (`TimeBell` сек) ставится в `zclApp_BellStarted` при
  звонке P0_0 только в состояниях `Idle`/`Ring` и по истечении вызывает
  `zclApp_RingEnd()`. При входе в `Talk` (`zclApp_TalkStart`) таймер
  отменяется; повторный звонок во время `Talk`/`Open` его не
  перезапускает — сценарий завершается штатно по `APP_RING_END_EVT`.
- **`Never`** отличается от остальных режимов только тем, что в
  `zclApp_BellStarted` не ставится `APP_TALK_START_EVT`: этап `Ring`
  выполняется в любом режиме (состояние `Ring`, `SendOnOff_CmdOn`), но при
  `Never` фаза `Talk/Open` не запускается — дверь автоматически не
  открывается. Открытие двери текущим звонком по клику кнопки — осознанно
  оставленный TODO (`zclApp_BtnClicks`).
- Значения таймеров по умолчанию (`zcl_app_data.c`): `TimeRing=3`, `TimeTalk=2`,
  `TimeOpen=2`, `TimeBell=2` (сек), `TimeReport=30` (мин).
