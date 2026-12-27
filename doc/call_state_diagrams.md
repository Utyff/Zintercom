# Графы переходов состояний во время вызова по режимам
По коду `Source/zcl_app.c` (актуальная ревизия: ручной ответ и drop звонка кнопкой).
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
- Кнопка P2_0 во время звонка: **клик** при `State == Ring` — ручной ответ с
  открытием двери (**в любом режиме, включая `Never`**): `zclApp_ManualAnswer`;
  **удержание >2 с** (состояние при нажатии и отпускании — `Ring`) — drop звонка:
  `zclApp_RingDrop` (проходит этап `Talk` и завершается через `TimeTalk` сек —
  сценарий как в режиме `Drop`; если состояние изменилось во время удержания —
  без действий). Factory reset/join по долгому удержанию
  (`zclFactoryResetter_HandleKeys`) остаётся доступным в любой момент.
  Двойной клик и клик в `Talk`/`Open` состояний не меняют.
- **Смена `ModeOpen` во время звонка через Zigbee**: если звонок начался в
  `Never` (`bellStartMode == Never`) и в состоянии `Ring` режим сменили на
  `Once`/`Always` (запись атрибута из z2m), `zclApp_CheckModeChangeDuringBell()`
  открывает дверь как при ручном ответе (`zclApp_ManualAnswer`).
- Отпускание линии (RELEASE P0_0) состояние не меняет — только лог
  `"Income ring release"`.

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
        Звоним: ждём APP_BELL_STOP_EVT (TimeBell сек)<br/>дверь автоматически не открывается<br/>RED LED мигает (индикация вызова)
    }

    Ring --> Idle: APP_BELL_STOP_EVT (TimeBell истёк)<br/>zclApp_RingEnd<br/>сброс пинов, SendOnOff_CmdOff

    Ring --> Talk: клик кнопки P2_0 (ручной ответ)<br/>zclApp_ManualAnswer<br/>ANSWER_PIN = 1<br/>APP_OPEN_DOOR_EVT через 300 мс<br/>(работает в любом режиме, вкл. Never)

    Ring --> Talk: смена ModeOpen Never>Once/Always<br/>через z2m во время звонка<br/>zclApp_CheckModeChangeDuringBell<br/>→ zclApp_ManualAnswer<br/>(дверь открывается как при клике)

    Talk --> Open: APP_OPEN_DOOR_EVT<br/>zclApp_OpenDoor<br/>ANSWER_PIN = 0<br/>APP_RING_END_EVT = TimeOpen сек<br/>(дверь открыта вручную)

    Open --> Idle: APP_RING_END_EVT<br/>(TimeOpen истёк)<br/>zclApp_RingEnd<br/>(ModeOpen не сбрасывается)

    Ring --> Idle: удержание кнопки P2_0 (>2 с)<br/>zclApp_RingDrop:<br/>Ring → Talk (ответ, ANSWER_PIN = 1)<br/>APP_RING_END_EVT через TimeTalk<br/>затем zclApp_RingEnd
```

**Таблица переходов:**

| № | Событие / триггер | Переход | Условия |
|---|---|---|---|
| 1 | Звонок P0_0 (PRESS), `State == Idle`, `ModeOpen == Never` | Idle → Ring | `zclApp_BellStarted`: `APP_TALK_START_EVT` не ставится, отправляется `SendOnOff_CmdOn`, `State = Ring` + отчёт; ставится `APP_BELL_STOP_EVT` на `TimeBell` сек |
| 2 | `APP_BELL_STOP_EVT` (TimeBell) | Ring → Idle | `zclApp_RingEnd`; сброс пинов, `SendOnOff_CmdOff` |
| 3 | RELEASE линии P0_0 | без перехода | только лог `"Income ring release"`; завершение по `APP_BELL_STOP_EVT` |
| 4 | Клик кнопки P2_0, `State == Ring` | Ring → Talk → Open → Idle | `zclApp_ManualAnswer`: ответ на линию (`ANSWER_PIN = 1`), через 300 мс (`MANUAL_OPEN_DELAY`) дверь открывается (`ANSWER_PIN = 0`) — ручной ответ работает **в любом режиме, включая `Never`**; завершение штатное: `APP_RING_END_EVT` (`TimeOpen`) → `zclApp_RingEnd` |
| 5 | Удержание кнопки P2_0 (>2 с), `btnProcessState == Ring && State == Ring` | Ring → Talk → Idle | `zclApp_RingDrop`: этап `Talk` (`zclApp_DoTalk`, ответ, `ANSWER_PIN = 1`), затем через `TimeTalk` сек `zclApp_RingEnd` — сценарий как в режиме `Drop`, дверь не открывается; при `Once` — `ModeOpen → Never` |
| 6 | Смена `ModeOpen` из `Never` в `Once`/`Always` через z2m, `State == Ring` | Ring → Talk → Open → Idle | `zclApp_CheckModeChangeDuringBell` → `zclApp_ManualAnswer`: дверь открывается как при ручном ответе; сценарий завершается штатно `APP_OPEN_DOOR_EVT → APP_RING_END_EVT` |

> **Примечание:** раньше (до правок) при `Never` звонок вообще не обрабатывался;
> теперь этап `Ring` выполняется в любом режиме, а `Never` отличается тем,
> что не запускает фазу `Talk/Open`. Ручной ответ по клику работает в любом
> режиме, включая `Never`; drop по удержанию проходит через `Talk` как в режиме `Drop`.
> Если во время звонка `Never` режим сменили на `Once`/`Always` через z2m —
> дверь открывается (как при клике); смена режима в `Talk`/`Open` игнорируется.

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

    Ring --> Talk: APP_TALK_START_EVT<br/>zclApp_TalkStart → zclApp_DoTalk<br/>ANSWER_PIN = 1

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
| 5 | RELEASE линии P0_0 | без перехода | только лог `"Income ring release"`; таймеры и пины не сбрасываются |
| 6 | Клик кнопки P2_0, `State == Ring` | Ring → Talk → Open → Idle | `zclApp_ManualAnswer` — ручной ответ: ответ на линию и открытие двери через 300 мс; работает в любом режиме |
| 7 | Удержание кнопки P2_0 (>2 с), `btnProcessState == Ring && State == Ring` | Ring → Talk → Idle | `zclApp_RingDrop`: этап `Talk`, затем через `TimeTalk` сек `zclApp_RingEnd` (как в режиме `Drop`); при `Once` — `ModeOpen → Never` |

---

## Режим Always

Дверь открывается при каждом вызове. Сценарий идентичен `Once`, но режим
**не сбрасывается** после вызова.

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0 (PRESS)<br/>APP_TALK_START_EVT = TimeRing сек

    Ring --> Talk: APP_TALK_START_EVT<br/>zclApp_TalkStart → zclApp_DoTalk<br/>ANSWER_PIN = 1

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
| 5 | RELEASE линии P0_0 | без перехода | только лог `"Income ring release"` |
| 6 | Клик кнопки P2_0, `State == Ring` | Ring → Talk → Open → Idle | `zclApp_ManualAnswer` — ручной ответ: ответ на линию и открытие двери через 300 мс |
| 7 | Удержание кнопки P2_0 (>2 с), `btnProcessState == Ring && State == Ring` | Ring → Talk → Idle | `zclApp_RingDrop`: этап `Talk`, затем через `TimeTalk` сек `zclApp_RingEnd` (как в режиме `Drop`); `ModeOpen` не сбрасывается (не `Once`) |

---

## Режим Drop

Звонок завершается без открытия двери (переход Talk → Idle напрямую,
состояние `Open` не достигается). В отличие от `Never`, при `Drop` звонок
**обрабатывается полноценно**: Ring → Talk → RingEnd.

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0 (PRESS)<br/>APP_TALK_START_EVT = TimeRing сек

    Ring --> Talk: APP_TALK_START_EVT<br/>zclApp_TalkStart → zclApp_DoTalk<br/>ANSWER_PIN = 1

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
| 4 | RELEASE линии P0_0 | без перехода | только лог `"Income ring release"` |
| 5 | Клик кнопки P2_0, `State == Ring` | Ring → Talk → Open → Idle | `zclApp_ManualAnswer` — ручной ответ: **открывает дверь** через 300 мс, несмотря на режим `Drop` (автоматически дверь не открывается, а по клику — открывается) |
| 6 | Удержание кнопки P2_0 (>2 с), `btnProcessState == Ring && State == Ring` | Ring → Talk → Idle | `zclApp_RingDrop`: сценарий Ring → Talk → RingEnd как в режиме `Drop` (дверь не открывается); `ModeOpen` не сбрасывается |

---

## Управление кнопкой P2_0

Кнопка влияет на режимы, когда нет входящего звонка, и на текущий звонок —
когда звонок идёт. Полная логика кнопки (клики, двойной клик, удержание,
factory reset) —
в [zcl_app.md](zcl_app.md#5-логика-кнопки-zclapp_btnclicks-zclapp_handlekeys).

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Idle: короткий клик<br/>(смена ModeOpen:<br/>Never>Once>Always>Drop>Never)<br/>двойной клик<br/>(смена ModeSound)<br/>long press >2 с<br/>(сброс: Never + Sound On)

    Idle --> Ring: звонок P0_0

    Ring --> Ring: короткий клик<br/>(ручной ответ —<br/>открытие двери через 300 мс)<br/>long press >2 с<br/>(drop: Talk → RingEnd)

    note right of Ring
        Клик при State == Ring:
        ручной ответ — в любом режиме,
        вкл. Never.
        Long press >2 с (состояние при
        нажатии и отпускании — Ring):
        drop звонка — проходит Talk
        и RingEnd как в режиме Drop.
        Двойной клик — без действия.
        Factory reset/join по долгому
        удержанию — в любой момент.
        Смена ModeOpen Never>Once/Always
        через z2m во время Ring —
        открытие двери (ManualAnswer).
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
  открывается. Ручной ответ по клику (`zclApp_ManualAnswer`) работает в любом
  режиме, включая `Never`.
- **Клик кнопки во время звонка (`State == Ring`)** — ручной ответ:
  `zclApp_ManualAnswer` отвечает на линию (`ANSWER_PIN = 1`) и через
  `MANUAL_OPEN_DELAY` (300 мс, `zcl_app.c`) открывает дверь (`ANSWER_PIN = 0`)
  в любом режиме; таймеры `APP_TALK_START_EVT`/`APP_BELL_STOP_EVT`
  отменяются; сценарий завершается штатно `APP_OPEN_DOOR_EVT → APP_RING_END_EVT`.
- **Drop звонка по удержанию (>2 с, состояние при нажатии и отпускании — `Ring`)**:
  `zclApp_RingDrop` останавливает все таймеры сценария. Проходит этап `Talk`
  (`zclApp_DoTalk`, ответ на линию) и завершает звонок через `TimeTalk` сек —
  сценарий Ring → Talk → RingEnd как в режиме `Drop`, дверь не открывается.
  Если состояние изменилось во время удержания (например, звонок начался после
  нажатия) — drop не срабатывает.
- **Смена режима во время звонка через Zigbee**: `zclApp_CheckModeChangeDuringBell` —
  если звонок начался в `Never` и в состоянии `Ring` режим сменили на
  `Once`/`Always`, дверь открывается как при ручном ответе.
- Значения таймеров по умолчанию (`zcl_app_data.c`): `TimeRing=3`, `TimeTalk=2`,
  `TimeOpen=2`, `TimeBell=2` (сек), `TimeReport=30` (мин).
