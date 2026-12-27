# Модуль `zcl_app.c` — ядро логики Zintercom

Файл `Source/zcl_app.c` — основное ZCL-приложение устройства: 
обработка нажатия кнопки и входящего звонка, LED-индикация, конечный автомат статуса домофона,
отчёты Zigbee и хранение настроек.
Обработчик внутренних сообщений - zclApp_event_loop(), все внутренние события приложения объявлены в `Source/zcl_app.h`.

ZIC_BATTERY_MODE - На этапе компиляции добавляет/удаляет логику PWRMGR для работы модуля с батарейным питанием:
- Изменение мощности радиопередатчика - ZMacSetTransmitPower(TX_PWR_PLUS_4)
- Таймер сна `APP_GOTO_SLEEP_EVT` (0x0400, объявлен только в battery-конфигурации):
  после `KEEP_WORK_TIME` (5000 мс) бездействия устройство гасит LED и уходит
  в `PWRMGR_CONSERVE`; если идёт звонок (`State != Idle`) — таймер перезапускается.
- Smart sleep (`zclApp_Config.Smart`, z2m `smart_sleep`): при `Smart = true`
  `zclApp_ApplySmartSleep()` выставляет poll rate 6.5 с (`NLME_SetPollRate`
  `SMART_SLEEP_POLL_RATE`), при `false` — 0 (deep sleep, команды выполняются
  после пробуждения); применяется в `zclApp_Init` и после сохранения атрибутов.
  Poll rate может быть затёрт стеком (`ZDApp.c`, `bdb.c`, commissioning),
  поэтому событие `ZDO_STATE_CHANGE` с `DEV_END_DEVICE` повторно применяет
  его сразу и ещё раз через 15 с (`APP_SMART_SLEEP_EVT` 0x0800).
- Флаг `asleep` — отметка «устройство было в сне»: ставится при уходе в сон
  (`APP_GOTO_SLEEP_EVT` в `Idle`), сбрасывается первым коротким кликом,
  который только показывает текущий режим не меняя его, или входящим звонком.
  Используется для логики «первого клика после сна» (см. раздел 5).
- Функция `zclApp_KeepWork()` — продление работы (`PWRMGR_HOLD` + перезапуск таймера сна);
  вызывается из `zclApp_Init`, `zclApp_HandleKeys` и `zclApp_WorkWithLEDs`
  (продлевает работу после кликов, звонка и Zigbee-событий, доходящих до LED-обновления).
- Переменная `btnProcessState` — состояние `State`, запомненное при нажатии кнопки;
  удержание (>2 с) обрабатывается только если состояние при нажатии и отпускании
  одинаково: сброс режимов (`Idle → Idle`) или drop звонка (`Ring → Ring`);
  если звонок начался/завершился во время удержания — без действий.
- Переменная `bellStartMode` — режим `ModeOpen`, запомненный при первом звонке
  (`zclApp_BellStarted`). Если во время звонка (состояние `Ring`) режим сменили
  из `Never` в `Once`/`Always` (через z2m), `zclApp_CheckModeChangeDuringBell()`
  открывает дверь как при коротком клике (`zclApp_ManualAnswer`).
  Сбрасывается в `MODE_NOT_SET` при завершении сценария (`zclApp_RingEnd`).

## Пины вывода
| Имя пина | Описание |
| --- | --- |
| CATCH_PIN | 1 - Подключает к линии резистор 50ом имитирует Домофон в дежурном режиме (трубка лежит). 0 - резистор отключен. |  
| HANDSET_PIN | 0 - Подключает Домофон к линии. 1 - Отключает Домофон от линии. |  
| ANSWER_PIN | 1 - Подключает к линии резистор 400ом имитирует Домофон в режиме разговор (трубка снята). 0 - резистор отключен.|

### Режим звука (`ModeSound`) — подавление звука вызова

Режим звука — подключение/отключение абонентской трубки к линии для подавления
звука вызова. Управляется пинами `CATCH_PIN` и `HANDSET_PIN`:

- **Sound ON** (`ModeSound = SOUND_ENABLED`) — трубка подключена:
  `CATCH_PIN = 0`, `HANDSET_PIN = 0`;
- **Sound OFF** (`ModeSound = SOUND_DISABLED`) — трубка отключена:
  `CATCH_PIN = 1`, `HANDSET_PIN = 1` (звук вызова идёт на динамик, BLUE_LED горит).

В покое (`Idle`) пины выставляются по режиму: `HANDSET_PIN = CATCH_PIN = !ModeSound`
(`zclApp_RingEnd`, `zclApp_ConfigInit`). При переключении звука двойным кликом
кнопки пины меняются немедленно (`zclApp_BtnClicks`).

В состоянии `Talk` (`zclApp_TalkStart`) при Sound ON трубка отключается от линии
(`HANDSET_PIN = 1`, ANSWER-резистор 400 Ом имитирует снятую трубку), при Sound OFF —
`CATCH_PIN = 0` (имитация дежурного режима, звук на динамик).

**В состояниях `Talk` и `Open` абонентская трубка всегда отключается от линии —
линией управляет устройство Zigbee Intercom** (см. также `doc/main.md`).
В `Talk`: `ANSWER_PIN = 1` + отключение трубки (`HANDSET_PIN = 1` при Sound ON)
или отключение дежурного резистора (`CATCH_PIN = 0` при Sound OFF).
В `Open` (`zclApp_OpenDoor`): `ANSWER_PIN = 0` — разрыв линии (открытие двери);
`HANDSET_PIN`/`CATCH_PIN` остаются в положении отключённой трубки.
Возврат в покой (`zclApp_RingEnd`) восстанавливает пины по `ModeSound`.

## Пины ввода
| Имя пина | Описание |
| --- | --- |
| KEY_INCOME | Состояние линии. 0 - На линии нет напряжения (Idle). 1 - на линии есть напряжение от 5 до 15 В в зависимости от состояния Домофона |  
| KEY1 | Управляющая кнопка. 0 - нажата, 1 - Отпущена. | 

## 1. Инициализация (`zclApp_Init`, `zclApp_ControlPinsInit`)

Порядок действий при старте задачи:

1. `zclApp_RestoreAttributesFromNV` — восстановление `zclApp_Config` из NV
   (item 0x0402); если NV пуст — запись значений по умолчанию.
2. Регистрация simple descriptor (`bdb_RegisterSimpleDescriptor`), списка атрибутов
   (`zcl_registerAttrList`), коллбэков ZCL-команд и callback записи атрибутов
   (`zcl_registerReadWriteCB` → `zclApp_ReadWriteAuthCB`), подписка на сообщения
   (`zcl_registerForMsg`) и на клавиши (`RegisterForKeys`).
3. Лог версии прошивки (`LREP("Build ...")` из `zclApp_DateCodeNT`).
4. `zclApp_ConfigInit(TIMER_START)` — запуск периодического `APP_REPORT_EVT`
   и первичная установка пинов по `ModeSound`.
5. `zclApp_ControlPinsInit` — `CATCH/ANSWER/HANDSET` как выходы
   (пины зависят от платы: `HAL_BOARD_TARGET` — `P0_1/P0_2/P0_3`,
   `HAL_BOARD_CHDTECH_DEV` — `P0_1/P1_2/P1_3`, см. `Source/hal_board_cfg.h`),
   P0_0 (звонок) как вход.
6. `zclApp_ApplySmartSleep()` — применение poll rate Smart sleep
   (`NLME_SetPollRate` 6.5 с / 0) по восстановленному из NV значению
   `zclApp_Config.Smart`.
7. В `ZIC_BATTERY_MODE` — `ZMacSetTransmitPower(TX_PWR_PLUS_4)` и
   `zclApp_KeepWork()` — стартовое окно работы `KEEP_WORK_TIME` (5 с)
   перед возможным уходом в сон.

Таблица `zclApp_CmdCallbacks` регистрирует только один коллбэк — Basic Reset
(`zclApp_BasicResetCB`), остальные ZCL-команды не обрабатываются.

## 2. Обработчик событий (`zclApp_event_loop`)

Список внутренних событий OSAL:

| Событие | Действие |
|---|---|
| `SYS_EVENT_MSG` | разбор очереди сообщений: `KEY_CHANGE` → `zclApp_HandleKeys`; `ZCL_INCOMING_MSG` — освобождение `attrCmd`; `ZDO_STATE_CHANGE` (`DEV_END_DEVICE`) → повторное применение Smart sleep poll rate сразу и через 15 с (`APP_SMART_SLEEP_EVT`) |
| `APP_REPORT_EVT` | `zclApp_OneReport()` — отправление периодического ZigBee отчёта |
| `APP_SAVE_ATTRS_EVT` | сохранение конфига в NV + перезапуск report-таймера |
| `APP_BTN_CLICK_EVT` | одиночный клик → `zclApp_BtnClicks(1)` |
| `APP_BTN_DOUBLE_EVT` | двойной клик → `zclApp_BtnClicks(2)` |
| `APP_BTN_HOLD_EVT` | удержание >2 с → `zclApp_BtnClicks(255)` |
| `APP_TALK_START_EVT` | `zclApp_TalkStart()` — начало разговора; ставится в `zclApp_BellStarted` при звонке P0_0 на `TimeRing` сек (только если `ModeOpen != Never`) |
| `APP_OPEN_DOOR_EVT` | `zclApp_OpenDoor()` — открытие двери; ставится в `zclApp_TalkStart` на `TimeTalk` сек (режимы `Once`/`Always`) |
| `APP_RING_END_EVT` | `zclApp_RingEnd()` — завершение сценария; ставится в `zclApp_TalkStart`/`zclApp_OpenDoor` на `TimeTalk`/`TimeOpen` сек |
| `APP_BELL_STOP_EVT` | `zclApp_RingEnd()` — контрольный таймер завершения звонка; ставится в `zclApp_BellStarted` при звонке P0_0 **только в состояниях `Idle`/`Ring`** на `TimeBell` сек (в т.ч. при `ModeOpen == Never`); отменяется при входе в `Talk` (`zclApp_TalkStart`) |
| `APP_WORK_LED_EVT` | Вызов `zclApp_WorkWithLEDs()` → обновление LED; в battery-режиме дополнительно `zclApp_KeepWork()` (продлевает работу) |
| `APP_GOTO_SLEEP_EVT` (battery mode) | Если `State == Idle` — гасит все LED, ставит `asleep = true` и `PWRMGR_CONSERVE` (сон); иначе перезапускает таймер ещё на `KEEP_WORK_TIME` (звонок идёт) |
| `APP_SMART_SLEEP_EVT` (battery mode) | Отложенное повторное применение poll rate Smart sleep (`zclApp_ApplySmartSleep()`), ставится в обработчике `ZDO_STATE_CHANGE` через 15 с — переживает сброс poll rate в `zstack-lib/commissioning.c` и стеке |

## 3. Обработка входов: звонок и кнопка (`zclApp_HandleKeys`)

Единственная точка входа для обоих входов (`hal_key` шлёт `KEY_CHANGE`):

- **В начале обработчика** (battery mode) — `zclApp_KeepWork()`: продление
  работы (`PWRMGR_HOLD` + перезапуск таймера `APP_GOTO_SLEEP_EVT` на
  `KEEP_WORK_TIME`). Любое действие пользователя продлевает бодрствование.
- **Звонок** (`KEY_INCOME_PORT`, P0_0):
  в battery-режиме на входе сбрасывает флаг `asleep` (звонок «тратит»
  отметку сна — первый клик после звонка уже меняет режим, см. раздел 5);
  по **переднему фронту** (PRESS) вызывает `zclApp_BellStarted()`:
  - если `State == Idle` — запускает этап `Ring` во всех режимах:
    отправляет `zclGeneral_SendOnOff_CmdOn` (уведомление «звонок» для
    z2m/сценариев), затем `State = Ring` + отчёт; режим запоминается
    в `bellStartMode` (для смены режима во время звонка через Zigbee);
  - если `ModeOpen != Never` — дополнительно ставит `APP_TALK_START_EVT`
    на `TimeRing * 1000` мс (фаза `Talk/Open`);
  - если `ModeOpen == Never` — таймер не ставится: сценарий останавливается
    на этапе `Ring`, дверь автоматически не открывается (завершение по
    `APP_BELL_STOP_EVT` / `TimeBell`);
  - при звонке P0_0 в состояниях **`Idle`/`Ring`** ставится контрольный
    `APP_BELL_STOP_EVT` на `TimeBell * 1000` мс → по истечении
    `zclApp_RingEnd()` (защита от зависшего звонка); в `Talk`/`Open`
    таймер не перезапускается, а при входе в `Talk` отменяется;
    атрибут `TimeBell` (0x0057) снова используется.
- **Отпускание линии звонка** (`KEY_INCOME_PORT`, RELEASE): только лог
  `"Income ring release"`. Состояние и таймеры сценария **не** сбрасываются;
  сценарий доводится до конца контрольным `APP_BELL_STOP_EVT` (`TimeBell`).
- **Кнопка** (`KEY1_PORT`, P2_0):
  сначала `zclFactoryResetter_HandleKeys` (долгое удержание → factory reset),
  затем подсчёт кликов (`clicks < 2`), по нажатию — старт `APP_BTN_HOLD_EVT`
  (`BTN_HOLD_TIME` = 2 с) и запоминание текущего состояния в `btnProcessState`
  (для логики удержания, раздел 5), по отпусканию — если 1 клик, отложенный
  `APP_BTN_CLICK_EVT` (250 мс на различение одиночного/двойного),
  если 2 клика — `APP_BTN_DOUBLE_EVT` (50 мс).

## 4. Конечный автомат звонка (цепочка `APP_TALK_START_EVT → APP_OPEN_DOOR_EVT → APP_RING_END_EVT`)

Шаговый автомат `zclApp_RingRun`/`APP_RING_RUN_EVT` удалён. Сценарий — цепочка
событий-таймеров, каждое событие ставит следующее:

- **Idle → Ring**: по переднему фронту звонка P0_0 (`zclApp_BellStarted`) —
  этап `Ring` ставится в любом режиме (`SendOnOff_CmdOn`, `State = Ring`,
  режим запоминается в `bellStartMode`); `APP_TALK_START_EVT` через `TimeRing`
  сек ставится только при `ModeOpen != Never`; плюс контрольный
  `APP_BELL_STOP_EVT` через `TimeBell` сек (только в состояниях `Idle`/`Ring`);
  запускается обновление LED (`APP_WORK_LED_EVT`, RED мигает во время звонка).
  При `ModeOpen == Never` сценарий завершается по `APP_BELL_STOP_EVT`
  (`zclApp_RingEnd`), без фаз `Talk/Open`.
- **Смена `ModeOpen` во время звонка через Zigbee** (`zclApp_CheckModeChangeDuringBell`):
  если звонок начался в `Never` (`bellStartMode == Never`), а в состоянии `Ring`
  режим сменили на `Once`/`Always` — дверь открывается как при коротком клике
  (`zclApp_ManualAnswer`). Проверка вызывается из `zclApp_BellStarted`,
  `zclApp_RingEnd` и `zclApp_ConfigInit` — покрываются случаи, когда запись
  атрибута пришла раньше/позже обработки события.
- **Ring → Talk** (`zclApp_TalkStart` → `zclApp_DoTalk`): отменяет
  `APP_TALK_START_EVT` и `APP_BELL_STOP_EVT` (страховка больше не нужна);
  `ANSWER_PIN = 1`; если `ModeSound` — `HANDSET_PIN = 1` (звук в трубку),
  иначе `CATCH_PIN = 0` (звук на динамик); `State = Talk`; дальше: при
  `Once`/`Always` — `APP_OPEN_DOOR_EVT` через `TimeTalk` сек, при `Drop` —
  `APP_RING_END_EVT` через `TimeTalk` сек (завершение без открытия).
  В `Talk` трубка отключается от линии — см. [Режим звука](#режим-звука-modesound).
  Та же `zclApp_DoTalk()` используется в `zclApp_ManualAnswer` и `zclApp_RingDrop`.
- **`Talk` → `Open`** (`zclApp_OpenDoor`): `ANSWER_PIN = 0` (разрыв линии),
  `State = Open`; всегда `APP_RING_END_EVT` через `TimeOpen` сек. В `Open`
  трубка остаётся отключённой — линией управляет устройство. Событие ставится
  только там, где открытие ожидается: авто (`Once`/`Always`) или ручной ответ
  (`zclApp_ManualAnswer`, в любом режиме).
- **Ручной ответ** (`zclApp_ManualAnswer`, клик кнопки при `State == Ring`):
  отвечает на линию немедленно через `zclApp_DoTalk` (`ANSWER_PIN = 1`,
  трубка отключается по `ModeSound`), отменяет `APP_TALK_START_EVT` и
  `APP_BELL_STOP_EVT`; через `MANUAL_OPEN_DELAY` (300 мс) ставит
  `APP_OPEN_DOOR_EVT` — дверь открывается сразу, **в любом режиме, включая
  `Never`**. Таймеры `TimeRing`/`TimeTalk` в этом пути не используются;
  сценарий завершается штатно `APP_OPEN_DOOR_EVT → APP_RING_END_EVT`.
- **Завершение** (`zclApp_RingEnd`): сначала проверка смены режима во время
  звонка (`zclApp_CheckModeChangeDuringBell` — если режим сменили из `Never`,
  дверь открывается, сценарий продолжается через `ManualAnswer`); затем все пины
  в покой (`CATCH/HANDSET/ANSWER`), отправка `zclGeneral_SendOnOff_CmdOff`,
  `Once → Never`, сброс `bellStartMode`, `State = Idle`, отчёт атрибутов,
  `APP_WORK_LED_EVT` через 50 мс. Вызывается также по контрольному
  `APP_BELL_STOP_EVT` (`TimeBell`) и по drop звонка (`zclApp_RingDrop`).

Полный граф состояний и таблица переходов — в [ring_sequence.md](ring_sequence.md),
варианты сценария по режимам `ModeOpen` — в [call_state_diagrams.md](call_state_diagrams.md).

- RELEASE линии домофона (P0_0) не меняет состояние и не останавливает отложенные
  события сценария — только лог `"Income ring release"`; сценарий завершается
  контрольным `APP_BELL_STOP_EVT` (`TimeBell`) либо штатной цепочкой
  `APP_TALK_START_EVT → APP_OPEN_DOOR_EVT → APP_RING_END_EVT`.
- Управлением сном `zclApp_RingEnd` больше не занимается — переход в сон делает
  `APP_GOTO_SLEEP_EVT`; после завершения звонка `State` становится `Idle`, и
  ближайший сработавший `APP_GOTO_SLEEP_EVT` усыпляет устройство.

## 5. Логика кнопки (`zclApp_BtnClicks`, `zclApp_HandleKeys`)

Единая функция для клика (1), двойного клика (2) и удержания (255).
Обработка кнопок — в `zclApp_HandleKeys` (`Source/zcl_app.c`): press/release
P2_0; счётчик кликов; таймеры `APP_BTN_HOLD_EVT` (`BTN_HOLD_TIME` = 2000 мс,
`Source/preinclude.h`), `APP_BTN_CLICK_EVT` (250 мс — окно различения
одиночного/двойного клика), `APP_BTN_DOUBLE_EVT` (50 мс). Параллельно
`zclFactoryResetter_HandleKeys` (`zstack-lib/factory_reset.c`) обрабатывает
долгое удержание (factory reset).

### В состоянии `Idle` (нет звонка)

- **1 клик**: циклическая смена `ModeOpen`: `Never → Once → Always → Drop → Never`.
  - **Первый клик после сна (battery mode)**: если устройство уснуло
    (`APP_GOTO_SLEEP_EVT` в `Idle` выставил `asleep = true`), то первый
    короткий клик **не меняет режим** — только будит устройство и показывает
    текущий режим через LED (`showMode` → `APP_WORK_LED_EVT`, моргание
    `OLD_LED` = `ModeOpen + 1` раза + RGB-индикация), затем сбрасывает `asleep`.
    Следующий короткий клик меняет режим как обычно. Двойной клик и удержание
    после сна работают как обычно (флаг `asleep` не сбрасывают — тогда первый
    одинарный клик после них тоже только покажет режим). Входящий звонок
    сбрасывает `asleep` (`zclApp_HandleKeys`) — после звонка первый клик
    сразу меняет режим.
- **2 клика (двойной клик)**: переключение `ModeSound` (Sound On/Off) с немедленной
  сменой `HANDSET_PIN`/`CATCH_PIN` (`HANDSET_PIN = CATCH_PIN = !ModeSound`).
- **Удержание** — два независимых механизма:
  - **>1 сек** (`FACTORY_RESET_HOLD_TIME_FAST` = 1000 мс, `zstack-lib/factory_reset.h`):
    срабатывает **только если устройство НЕ в сети Zigbee**
    (`bdbAttributes.bdbNodeIsOnANetwork == false`, устройство работает самостоятельно)
    → `zclFactoryResetter_ResetToFN()` → `bdb_resetLocalAction()`: выход из сети,
    очистка NV и повторный **join в Zigbee сеть** (commissioning).
  - **>2 сек** (`BTN_HOLD_TIME` = 2000 мс, `zclApp_BtnClicks(255)`): сброс режимов
    `ModeOpen = Never`, `ModeSound = SOUND_ENABLED`, `HANDSET_PIN = 0`, `CATCH_PIN = 0`.
    Срабатывает только если состояние при нажатии и при отпускании кнопки — `Idle`
    (`btnProcessState == Idle && State == Idle`): если звонок начался во время
    удержания, сброс не выполняется. **ВНИМАНИЕ: выполняется независимо от наличия
    сети Zigbee** (проверки `bdbNodeIsOnANetwork` нет). По ожидаемой логике сброс
    режимов должен срабатывать только когда устройство под управлением Zigbee
    (в сети) — см. замечания.
  - **>10 сек** (`FACTORY_RESET_HOLD_TIME_LONG` = 10000 мс, `Source/preinclude.h`):
    срабатывает **только если устройство В сети Zigbee**
    (`bdbNodeIsOnANetwork == true`, работает под управлением Zigbee) →
    `zclFactoryResetter_ResetToFN()`: выход из Zigbee сети и повторный **join**.
    Итог: один и тот же hold >10 сек в сети даёт только factory reset/join,
    а не сброс режимов; сброс режимов (>2 сек) и factory reset (>1 сек без сети /
    >10 сек в сети) пересекаются — см. замечания.

### Во время звонка (`State != Idle`: `Ring`/`Talk`/`Open`)

- **1 клик**:
  - при `State == Ring` — **ручной ответ** (`zclApp_ManualAnswer`): ответ на
    линию (`ANSWER_PIN = 1`) и через 300 мс (`MANUAL_OPEN_DELAY`) открытие
    двери (`ANSWER_PIN = 0`) — работает **в любом режиме, включая `Never`**;
    таймеры `APP_TALK_START_EVT`/`APP_BELL_STOP_EVT` отменяются, сценарий
    завершается штатно `APP_OPEN_DOOR_EVT → APP_RING_END_EVT`.
  - при `State == Talk`/`Open` — **ничего** (звонок уже обрабатывается,
    повторный ответ не требуется).
- **2 клика (двойной клик)**: **ничего** — смена `ModeSound` выполняется только при
  `State == Idle` (иначе просто мигает LED, `showSound`).
- **Удержание (>2 сек, `APP_BTN_HOLD_EVT` → `BtnClicks(255)`)**: срабатывает
  только если состояние при нажатии и при отпускании — `Ring`
  (`btnProcessState == Ring && State == Ring`) — **drop звонка** (`zclApp_RingDrop`):
  останавливаются все таймеры сценария, проходит этап `Talk` (`zclApp_DoTalk`:
  ответ на линию, `ANSWER_PIN = 1`) и через `TimeTalk` сек звонок завершается
  через `zclApp_RingEnd()` — сценарий Ring → Talk → RingEnd как в режиме `Drop`,
  дверь не открывается. При `State == Talk/Open` — завершение сразу через
  `zclApp_RingEnd()`.
  При этом >1 сек без сети и >10 сек в сети по-прежнему запускают factory
  reset/join через `zclFactoryResetter_HandleKeys` (он вызывается из
  `zclApp_HandleKeys` до подсчёта кликов и состоянием звонка не ограничен).
- Управление звонком также идёт от линии домофона (P0_0):
  RELEASE линии — только лог, состояние не меняется;
  `APP_BELL_STOP_EVT` (`TimeBell`) → `zclApp_RingEnd()`.

### Прочее

- При `State != Idle` и удержании/кликах LED-индикация всё равно обновляется
  (`APP_WORK_LED_EVT`, флаги `showMode`/`showSound`).
- Все ветки `BtnClicks` выполняются только если событие дошло до задачи;
  в battery-режиме любое нажатие продлевает бодрствование (`zclApp_KeepWork()`).

## 6. LED-индикация (`zclApp_WorkWithLEDs`)

Отложенное событие `APP_WORK_LED_EVT`. Функция управляет LED; в battery-режиме
 дополнительно выполняет `zclApp_KeepWork()` — продлевает бодрствование после
 событий, доходящих до LED-обновления (клик, звонок, Zigbee-команда).

Включение/выключение LED по текущему состоянию:

- `OLD_LED` (LED4): моргание по числу кликов/флагам `showMode`/`showSound`;
- `GREEN_LED` (LED2): горит при `Always`, мигает бесконечно при `Once`;
- `RED_LED` (LED3): горит при `Drop`; при активном звонке (`State != Idle`) —
  двойное мигание `HalLedBlink(RED_LED, 2, 50, 500)` (индикация вызова);
- `BLUE_LED` (LED1): горит при `ModeSound == false` (звук через динамик).

## 7. Отчёты и хранение настроек

- **`zclApp_OneReport`** — BDB reporting: один вызов
  `bdb_RepChangedAttrValue` репортит атрибут `STATE` (`ATTRID_STATE`, 0x0050);
  при изменении состояния/режима и по таймеру `APP_REPORT_EVT`. В battery-режиме
  перед репортом выполняет `zclBattery_Report()` (ADC-замер батареи).
- **`zclApp_ReadWriteAuthCB`** — коллбэк записи атрибутов: возвращает
  `ZSuccess` и отложенно (200 мс) запускает `APP_SAVE_ATTRS_EVT`, т.е. после
  записи любого атрибута из z2m конфиг сохраняется в NV. В battery-режиме
  дополнительно вызывает `zclBattery_Report()` (ADC-замер + отчёт батареи).
- **`zclApp_SaveAttributesToNV` / `zclApp_RestoreAttributesFromNV`** — запись/
  чтение `application_config_t` в NV item `0x0402` (`NW_APP_CONFIG`).
- **`zclApp_ConfigInit`** — остановка старого `APP_REPORT_EVT` (при рестарте),
  запуск reload-таймера отчётов с периодом `TimeReport * 60 * 1000` мс,
  запуск LED-события и приведение пинов в соответствие `ModeSound` (в покое).
- **`zclApp_BasicResetCB`** — по команде Basic Reset: сброс атрибутов к
  дефолтам (`zclApp_ResetAttributesToDefaultValues`) и сохранение в NV.