# Графы переходов состояний во время вызова по режимам

По коду `Source/zcl_app.c` (`WorkState_t`: `Idle → Ring → Talk → Open`;
`Dropped` в коде никогда не используется).

Режим задаётся атрибутом `ModeOpen` (`WorkMode_t`): `Never`, `Once`, `Always`, `Drop`.

Управление в каждом режиме можно вручную кнопкой P2_0 (см. разделы ниже).

---

## Режим Never

Дверь никогда не открывается автоматически. Звонок идёт до таймаута `TimeBell`
(по умолчанию 2 с) после последнего звонка, либо до ручного открытия.

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0<br/>APP_RING_RUN_EVT (50 мс)

    state Ring {
        [*] --> ОжиданиеОткрытия
        ОжиданиеОткрытия: APP_RING_STOP_EVT = TimeBell сек<br/>таймер APP_RING_RUN_EVT = 250 мс<br/>(не перезапускается)
    }

    Ring --> Idle: таймер APP_RING_STOP_EVT<br/>(TimeBell истёк)<br/>zclApp_RingEnd

    Ring --> Ring: звонок P0_0<br/>(перезапуск APP_RING_STOP_EVT)

    note right of Ring
        Клик кнопки P2_0 в Ring:
        ModeOpen Never → Once,
        дальше по таймеру:
        Ring → Talk → Open → Idle
    end note
```

**Таблица переходов:**

| № | Событие / триггер | Переход | Условия |
|---|---|---|---|
| 1 | Звонок P0_0, `State == Idle` | Idle → Ring | `APP_RING_RUN_EVT` через 50 мс; `APP_RING_STOP_EVT` на `TimeBell` сек; `SendOnOff_CmdOn` |
| 2 | `APP_RING_STOP_EVT` (таймаут) | Ring → Idle | если состояние ещё `Ring`; `zclApp_RingEnd` |
| 3 | Звонок P0_0, `State != Idle` | без перехода | перезапуск только `APP_RING_STOP_EVT` |
| 4 | Клик кнопки P2_0 в Ring | Ring → Talk → Open → Idle | `ModeOpen: Never → Once`; переходы по таймеру `APP_RING_RUN_EVT` (Ring→Talk через TimeTalk, Talk→Open через TimeOpen) |
| 5 | Long press кнопки P2_0 | Ring → Open → Idle | `TalkStart`, затем `State = Open`, `APP_RING_STOP_EVT` через 250 мс → `RingEnd` |

---

## Режим Once

Дверь открывается один раз за вызов. После вызова режим автоматически
сбрасывается в `Never` (в `zclApp_RingEnd`).

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0<br/>APP_RING_RUN_EVT (50 мс)

    state Ring {
        [*] --> Звоним
        Звоним: APP_RING_RUN_EVT = TimeRing сек<br/>(по умолчанию 3 с)
    }

    Ring --> Talk: APP_RING_RUN_EVT<br/>(TimeRing истёк)<br/>zclApp_TalkStart

    state Talk {
        [*] --> Разговор
        Разговор: ANSWER_PIN=1<br/>APP_RING_RUN_EVT = TimeTalk сек<br/>(по умолчанию 2 с)
    }

    Talk --> Open: APP_RING_RUN_EVT<br/>(TimeTalk истёк)<br/>ANSWER_PIN=0<br/>APP_RING_RUN_EVT = TimeOpen сек

    state Open {
        [*] --> ДверьОткрыта
        ДверьОткрыта: APP_RING_RUN_EVT = TimeOpen сек<br/>(по умолчанию 2 с)
    }

    Open --> Idle: APP_RING_RUN_EVT<br/>(TimeOpen истёк)<br/>zclApp_RingEnd<br/>ModeOpen → Never

    Idle --> Ring: новый звонок P0_0<br/>(теперь в режиме Never)
```

**Таблица переходов:**

| № | Событие / триггер | Переход | Условия |
|---|---|---|---|
| 1 | Звонок P0_0, `State == Idle` | Idle → Ring | `APP_RING_RUN_EVT` через 50 мс; `APP_RING_STOP_EVT` на `TimeBell` сек |
| 2 | `APP_RING_RUN_EVT` | Idle → Ring | `case Idle`: таймер следующий на `TimeRing` сек |
| 3 | `APP_RING_RUN_EVT` | Ring → Talk | `case Ring`: `ModeOpen != Never`; `zclApp_TalkStart`; таймер `TimeTalk` сек |
| 4 | `APP_RING_RUN_EVT` | Talk → Open | `case Talk`: `ModeOpen == Once/Always`; `ANSWER_PIN = 0`; таймер `TimeOpen` сек |
| 5 | `APP_RING_RUN_EVT` | Open → Idle | `case Open`: `zclApp_RingEnd`; сброс пинов, `SendOnOff_CmdOff`; `Once → Never` |
| 6 | `APP_RING_STOP_EVT` | Ring → Idle | только если звонок не дошёл до `Talk` (состояние ещё `Ring`) |

---

## Режим Always

Дверь открывается при каждом вызове. Отличия от `Once` нет — режим не сбрасывается
автоматически после вызова.

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0<br/>APP_RING_RUN_EVT (50 мс)

    state Ring {
        [*] --> Звоним
        Звоним: APP_RING_RUN_EVT = TimeRing сек
    }

    Ring --> Talk: APP_RING_RUN_EVT<br/>(TimeRing истёк)<br/>zclApp_TalkStart

    state Talk {
        [*] --> Разговор
        Разговор: ANSWER_PIN=1<br/>APP_RING_RUN_EVT = TimeTalk сек
    }

    Talk --> Open: APP_RING_RUN_EVT<br/>(TimeTalk истёк)<br/>ANSWER_PIN=0<br/>APP_RING_RUN_EVT = TimeOpen сек

    state Open {
        [*] --> ДверьОткрыта
        ДверьОткрыта: APP_RING_RUN_EVT = TimeOpen сек
    }

    Open --> Idle: APP_RING_RUN_EVT<br/>(TimeOpen истёк)<br/>zclApp_RingEnd<br/>(ModeOpen остаётся Always)

    Idle --> Ring: следующий звонок P0_0<br/>(всегда открывается)
```

**Таблица переходов:**

| № | Событие / триггер | Переход | Условия |
|---|---|---|---|
| 1 | Звонок P0_0, `State == Idle` | Idle → Ring | как в других режимах |
| 2 | `APP_RING_RUN_EVT` | Idle → Ring | таймер следующий на `TimeRing` сек |
| 3 | `APP_RING_RUN_EVT` | Ring → Talk | `zclApp_TalkStart`; таймер `TimeTalk` сек |
| 4 | `APP_RING_RUN_EVT` | Talk → Open | `ANSWER_PIN = 0`; таймер `TimeOpen` сек |
| 5 | `APP_RING_RUN_EVT` | Open → Idle | `zclApp_RingEnd`; `ModeOpen` **не** сбрасывается |

---

## Режим Drop

Звонок прерывается без открытия двери. В `case Talk` нет `break` — fall-through
в `case Open` вызывает `zclApp_RingEnd()` сразу, поэтому состояние `Open`
не достигается (переход Talk → Idle напрямую).

```mermaid
stateDiagram-v2
    [*] --> Idle

    Idle --> Ring: звонок P0_0<br/>APP_RING_RUN_EVT (50 мс)

    state Ring {
        [*] --> Звоним
        Звоним: APP_RING_RUN_EVT = TimeRing сек
    }

    Ring --> Talk: APP_RING_RUN_EVT<br/>(TimeRing истёк)<br/>zclApp_TalkStart

    state Talk {
        [*] --> Ответ
        Ответ: ANSWER_PIN=1<br/>APP_RING_RUN_EVT = TimeTalk сек
    }

    Talk --> Idle: APP_RING_RUN_EVT<br/>(TimeTalk истёк)<br/>fall-through в case Open<br/>zclApp_RingEnd<br/>(без открытия двери)

    Idle --> Ring: следующий звонок P0_0<br/>(снова без открытия)
```

**Таблица переходов:**

| № | Событие / триггер | Переход | Условия |
|---|---|---|---|
| 1 | Звонок P0_0, `State == Idle` | Idle → Ring | как в других режимах |
| 2 | `APP_RING_RUN_EVT` | Idle → Ring | таймер следующий на `TimeRing` сек |
| 3 | `APP_RING_RUN_EVT` | Ring → Talk | `zclApp_TalkStart`; таймер `TimeTalk` сек |
| 4 | `APP_RING_RUN_EVT` | Talk → Idle | `ModeOpen == Drop`; fall-through в `case Open` → `zclApp_RingEnd` сразу (дверь не открывается) |
| 5 | `APP_RING_STOP_EVT` | Ring → Idle | если звонок не дошёл до `Talk` |

---

## Управление кнопкой P2_0 во время вызова

Независимо от режима, кнопка P2_0 позволяет прервать вызов вручную:

```mermaid
stateDiagram-v2
    state Ring {
        [*] --> Ожидание
    }
    state Talk {
        [*] --> Разговор
    }
    state Open {
        [*] --> Дверь
    }

    [*] --> Idle

    Ring --> Talk: long press<br/>(TalkStart, пропуск шага Ring)
    Ring --> Open: long press<br/>(State = Open,<br/>APP_RING_STOP_EVT 250 мс)
    Talk --> Open: long press<br/>(State = Open,<br/>APP_RING_STOP_EVT 250 мс)
    Open --> Idle: APP_RING_STOP_EVT<br/>(RingEnd)

    Idle --> Idle: короткий клик<br/>(смена ModeOpen)<br/>двойной клик<br/>(смена ModeSound)<br/>long press<br/>(сброс: Never + Sound On)
```

---

## Замечания по коду

- **`Dropped`** (`zcl_app.h`) помечен как `// never used as state` — фактический
  граф это `Idle → Ring → Talk → Open → Idle`. Коммент в `zclApp_RingRun`
  («Idle>Ring>Talk>Open>Dropped») описывает логическую последовательность,
  а не реальные состояния.
- **`Never`**: переход в `Ring` происходит сразу (`case Idle` выполняется всегда),
  но таймер `APP_RING_RUN_EVT` (250 мс) не перезапускается → устройство «зависает»
  в `Ring` до таймера `APP_RING_STOP_EVT` (`TimeBell`) или до long press.
- **`Drop`**: на шаге `Talk` нет `break` — fall-through в `case Open` вызывает
  `zclApp_RingEnd()` сразу, поэтому `State` становится `Idle` (через `RingEnd`),
  а не `Open`.
- При каждом завершении (`RingEnd`) если `ModeOpen == Once`, он автоматически
  сбрасывается в `Never`.
- Все переходы в новые состояния сопровождаются репортом атрибутов
  (`zclApp_OneReport`) и обновлением LED (`APP_WORK_LED_EVT` через 50 мс).
- Значения таймеров по умолчанию (`zcl_app_data.c`): `TimeRing=3`, `TimeTalk=2`,
  `TimeOpen=2`, `TimeBell=2` (сек), `TimeReport=30` (мин).