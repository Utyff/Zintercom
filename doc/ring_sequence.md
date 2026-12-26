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
при звонке P0_0 **только в состояниях `Idle`/`Ring`** (в т.ч. при
`ModeOpen == Never`) и по истечении вызывает `zclApp_RingEnd()` — это защита
от зависшего звонка, когда линия отпущена раньше времени. При входе в фазу
`Talk` таймер **отменяется** (`zclApp_TalkStart`/`zclApp_DoTalk`), а повторный
звонок во время `Talk`/`Open` его **не перезапускает** — фаза доводится до
конца `APP_RING_END_EVT`.

Отпускание линии (RELEASE P0_0) состояние **не меняет** — только лог
`"Income ring release"`; сценарий завершается контрольным `APP_BELL_STOP_EVT`.

Дополнительно: при первом звонке режим запоминается в `bellStartMode`; если во
время звонка (состояние `Ring`) `ModeOpen` сменили из `Never` в `Once`/`Always`
через z2m, `zclApp_CheckModeChangeDuringBell()` открывает дверь как при ручном
ответе (`zclApp_ManualAnswer`).

Защита от сна в battery-режиме строится только на `State`
(`APP_GOTO_SLEEP_EVT` выполняется, только если `State == Idle`).

## Граф состояний (Mermaid)

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0 (PRESS), ModeOpen != Never<br/>zclApp_BellStarted:<br/>APP_TALK_START_EVT = TimeRing сек<br/>SendOnOff_CmdOn, State = Ring
    Idle --> Ring: звонок P0_0 (PRESS), ModeOpen == Never<br/>zclApp_BellStarted:<br/>APP_TALK_START_EVT НЕ ставится<br/>SendOnOff_CmdOn, State = Ring

    state Ring {
        [*] --> ЖдёмРазговора
        ЖдёмРазговора: ANSWER_PIN ещё = 0<br/>ждём APP_TALK_START_EVT
    }

    Ring --> Talk: APP_TALK_START_EVT<br/>zclApp_TalkStart → zclApp_DoTalk

    Ring --> Talk: клик кнопки P2_0 (ручной ответ)<br/>zclApp_ManualAnswer<br/>APP_OPEN_DOOR_EVT через MANUAL_OPEN_DELAY (300 мс)

    Ring --> Talk: смена ModeOpen Never>Once/Always<br/>через z2m во время звонка<br/>zclApp_CheckModeChangeDuringBell<br/>→ zclApp_ManualAnswer

    Talk --> Open: APP_OPEN_DOOR_EVT (TimeTalk)<br/>MODE=Once/Always<br/>ANSWER_PIN = 0
    Talk --> Idle: APP_RING_END_EVT (TimeTalk)<br/>MODE=Drop<br/>zclApp_RingEnd

    state Open {
        [*] --> ДверьОткрыта
        ДверьОткрыта: ANSWER_PIN = 0 (разрыв линии)<br/>ждём APP_RING_END_EVT
    }

    Open --> Idle: APP_RING_END_EVT (TimeOpen)<br/>zclApp_RingEnd

    Ring --> Idle: звонок завершён (TimeBell истёк, ModeOpen == Never)<br/>zclApp_RingEnd

    Ring --> Idle: удержание кнопки P2_0 (>2 с)<br/>zclApp_RingDrop:<br/>Ring → Talk (ответ, ANSWER_PIN = 1)<br/>APP_RING_END_EVT через TimeTalk<br/>затем zclApp_RingEnd

    note right of Ring
        RELEASE линии домофона (P0_0)
        состояние не меняет — только лог
        "Income ring release".
        Завершение — по APP_BELL_STOP_EVT
        или штатной цепочкой.
    end note

    state Guard {
        [*] --> КонтрольныйТаймер
        КонтрольныйТаймер: APP_BELL_STOP_EVT (TimeBell)<br/>→ zclApp_RingEnd<br/>ставится только в Idle/Ring<br/>отменяется при входе в Talk
    }
```

## Таблица переходов

| № | Событие / триггер | Переход | Функция | Условия |
|---|---|---|---|---|
| 1 | Звонок P0_0 (`KEY_INCOME_PORT`), `HAL_KEY_PRESS`, `State == Idle`, `ModeOpen != Never` | Idle → Ring | `zclApp_HandleKeys` → `zclApp_BellStarted` | ставит `APP_TALK_START_EVT` на `TimeRing` сек и шлёт `zclGeneral_SendOnOff_CmdOn`; затем `State = Ring` + `zclApp_OneReport`; плюс `APP_BELL_STOP_EVT` на `TimeBell` сек |
| 2 | Звонок P0_0 (PRESS), `State == Idle`, `ModeOpen == Never` | Idle → Ring | `zclApp_BellStarted` | режим `Never`: `APP_TALK_START_EVT` не ставится (фазы `Talk/Open` нет), отправляется `SendOnOff_CmdOn`, `State = Ring` + отчёт; ставится только `APP_BELL_STOP_EVT` на `TimeBell` сек → `zclApp_RingEnd` |
| 3 | Звонок P0_0 (PRESS), `State == Ring` (звонок во время этапа Ring, режимы `Once`/`Always`/`Drop`) | Ring → Ring | `zclApp_BellStarted` | `APP_TALK_START_EVT` **не перезапускается** (первый таймер идёт), `APP_BELL_STOP_EVT` перезапускается на `TimeBell` сек |
| 3а | Звонок P0_0 (PRESS), `State == Talk || State == Open` | без перехода | `zclApp_BellStarted` | повторный звонок во время разговора/открытой двери: `APP_TALK_START_EVT` не ставится, `APP_BELL_STOP_EVT` **не перезапускается** (страховка не нужна — сценарий завершит `APP_RING_END_EVT`) |
| 4 | Линия отпущена (RELEASE P0_0) | без перехода | `zclApp_HandleKeys` | только лог `"Income ring release"`. **Состояние, таймеры и пины не сбрасываются**; сценарий завершается по `APP_BELL_STOP_EVT` (`TimeBell`) или штатной цепочкой событий |
| 5 | `APP_TALK_START_EVT` | Ring → Talk | `zclApp_TalkStart` → `zclApp_DoTalk` | **отменяет `APP_TALK_START_EVT` и `APP_BELL_STOP_EVT`** (страховка больше не нужна); `ANSWER_PIN = 1`; при `ModeSound` — `HANDSET_PIN = 1`, иначе `CATCH_PIN = 0`. **Трубка всегда отключена от линии — линией управляет устройство Zigbee Intercom**; `State = Talk`; дальше: `Once/Always` → `APP_OPEN_DOOR_EVT` через `TimeTalk` сек, иначе (`Drop`) → `APP_RING_END_EVT` через `TimeTalk` сек |
| 5а | Клик кнопки P2_0, `State == Ring` | Ring → Talk | `zclApp_BtnClicks(1)` → `zclApp_ManualAnswer` | **ручной ответ**: через `zclApp_DoTalk` отменяет `APP_TALK_START_EVT` и `APP_BELL_STOP_EVT`; `ANSWER_PIN = 1`; трубка отключается по `ModeSound`; `State = Talk`; через `MANUAL_OPEN_DELAY` (300 мс) → `APP_OPEN_DOOR_EVT` (дверь открывается сразу, **в любом режиме, включая `Never`**); `TimeRing`/`TimeTalk` в этом пути не используются |
| 6 | `APP_OPEN_DOOR_EVT` | Talk → Open | `zclApp_OpenDoor` | `ANSWER_PIN = 0` (разрыв линии), `State = Open`; трубка по-прежнему отключена — линией управляет устройство; всегда ставит `APP_RING_END_EVT` через `TimeOpen` сек. Событие ставится только там, где открытие ожидается: авто (`Once`/`Always`) или ручной ответ |
| 7 | `APP_RING_END_EVT` | Talk/Open → Idle | `zclApp_RingEnd` | сначала проверка смены режима во время звонка (`zclApp_CheckModeChangeDuringBell` — если `ModeOpen` сменили из `Never`, дверь открывается и сценарий продолжается через `ManualAnswer`); затем сброс пинов (`CATCH/HANDSET/ANSWER`), `SendOnOff_CmdOff`, `Once → Never`, сброс `bellStartMode`, `State = Idle`, отчёт, `APP_WORK_LED_EVT` через 50 мс |
| 8 | `APP_BELL_STOP_EVT` (`TimeBell` сек) | Ring → Idle | `zclApp_RingEnd` | ставится при звонке P0_0 только в состояниях `Idle`/`Ring`; в фазе `Talk` отменяется в `zclApp_TalkStart`, повторный звонок в `Talk`/`Open` его не перезапускает (страховка от зависшего звонка на этапе `Ring`) |
| 9 | Удержание кнопки P2_0 (>2 с, `APP_BTN_HOLD_EVT` → `BtnClicks(255)`), `btnProcessState == Ring && State == Ring` | Ring → Talk → Idle | `zclApp_BtnClicks(255)` → `zclApp_RingDrop` | Останавливает все таймеры сценария (`APP_TALK_START_EVT`, `APP_OPEN_DOOR_EVT`, `APP_RING_END_EVT`, `APP_BELL_STOP_EVT`). Проходит этап **Talk** (`zclApp_DoTalk`: `ANSWER_PIN = 1`, трубка отключается по `ModeSound`, `State = Talk`) и ставит `APP_RING_END_EVT` через `TimeTalk` сек — сценарий Ring → Talk → RingEnd **как в режиме `Drop`**, дверь **не** открывается; при `Once` — `ModeOpen → Never`. Удержание срабатывает только если состояние при нажатии и отпускании — `Ring`; если звонок начался во время удержания — без действий |

Действия кнопки P2_0 (клики, двойной клик, удержание, factory reset) во время
звонка меняют сценарий только в двух случаях: клик при `State == Ring` —
ручной ответ с открытием двери (строка 5а), удержание >2 с при `State != Idle`
— drop звонка (строка 9). Остальные действия кнопки во время звонка
(двойной клик, клик в `Talk`/`Open`) состояний не меняют — см. таблицу
переходов и замечания в
[zcl_app.md](zcl_app.md#5-логика-кнопки-zclapp_btnclicks-zclapp_handlekeys).

## Замечания по коду

- Защита от сна во время звонка строится только на `State`:
  пока `State != Idle`, `APP_GOTO_SLEEP_EVT` перезапускается.
- **`APP_BELL_STOP_EVT` (`TimeBell`) снова используется** (был удалён в более
  ранней ревизии): ставится в `zclApp_BellStarted` при звонке P0_0 **только в
  состояниях `Idle`/`Ring`** и по истечении вызывает `zclApp_RingEnd()` —
  страховка от зависшего звонка на этапе `Ring`. При входе в `Talk`
  (`zclApp_TalkStart`) таймер отменяется; повторный звонок во время
  `Talk`/`Open` его не перезапускает — фаза завершается штатно по
  `APP_RING_END_EVT`.
  Атрибут `TIMEBELL` (`TimeBell`, 0x0057) снова актуален.
- **`Dropped`** (`zcl_app.h`) помечен как `// never used as state` — фактический
  граф это `Idle → Ring → Talk → Open → Idle`.
- **Режим `Never`**: звонок обрабатывается — состояние переходит в `Ring`
  и отправляется `SendOnOff_CmdOn` (уведомление о звонке), но таймер
  `APP_TALK_START_EVT` не ставится: фазы `Talk/Open` нет, дверь автоматически
  не открывается. После `TimeBell` сек `APP_BELL_STOP_EVT` → `zclApp_RingEnd()`.
  При `Drop` — полноценный сценарий Ring → Talk → RingEnd без открытия двери.
  Графы по всем режимам — в
  [call_state_diagrams.md](call_state_diagrams.md).
- **Ручной ответ (клик кнопки при `Ring`)**: `zclApp_ManualAnswer` отвечает на
  линию (`ANSWER_PIN = 1`) и через `MANUAL_OPEN_DELAY` (300 мс, `zcl_app.c`)
  открывает дверь (`ANSWER_PIN = 0`), **в любом режиме, включая `Never`**.
  Таймеры `APP_TALK_START_EVT`/`APP_BELL_STOP_EVT` отменяются; `TimeRing`/`TimeTalk`
  в этом пути не используются; сценарий завершается штатно
  `APP_OPEN_DOOR_EVT → APP_RING_END_EVT`.
- **Drop звонка (удержание >2 с, состояние при нажатии и отпускании — `Ring`)**:
  `zclApp_RingDrop` останавливает все таймеры сценария. Проходит этап `Talk`
  (`zclApp_DoTalk`, ответ на линию, `ANSWER_PIN = 1`) и завершает звонок через
  `TimeTalk` сек — сценарий Ring → Talk → RingEnd как в режиме `Drop`, дверь
  не открывается. Если состояние изменилось во время удержания — без действий.
- **RELEASE линии**: при отпускании линии домофона (P0_0) состояние не меняется —
  только лог `"Income ring release"`. Ожидаемые таймеры `APP_TALK_START_EVT` /
  `APP_OPEN_DOOR_EVT` / `APP_RING_END_EVT` не останавливаются, пины не сбрасываются;
  сценарий доводится до конца. Защита от зависшего звонка — `APP_BELL_STOP_EVT`
  (`TimeBell`).
- **Смена режима во время звонка через Zigbee** (`zclApp_CheckModeChangeDuringBell`):
  если звонок начался в `Never` (`bellStartMode == Never`) и в состоянии `Ring`
  режим сменили на `Once`/`Always` (запись атрибута из z2m), дверь открывается
  как при ручном ответе (`zclApp_ManualAnswer`). Проверка выполняется из
  `zclApp_BellStarted`, `zclApp_RingEnd` и `zclApp_ConfigInit`.
- **`Once`** автоматически сбрасывается в `Never` в `zclApp_RingEnd`.
- Все переходы в новые состояния сопровождаются репортом атрибутов
  (`zclApp_OneReport` → `bdb_RepChangedAttrValue` по кластеру `ZCL_INTERCOM`)
  и обновлением LED (`APP_WORK_LED_EVT` через 50 мс).
- В battery-режиме сон запрещён, пока `State != Idle` (защита от сна во время
  звонка; подробнее — [sleep_work_modes.md](sleep_work_modes.md)).
