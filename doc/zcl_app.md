# Модуль `zcl_app.c` — ядро логики Zintercom

Файл `Source/zcl_app.c` — основное ZCL-приложение устройства: 
обработка нажатия кнопки и входящего звонка, LED-индикация, конечный автомат статуса домофона,
отчёты Zigbee и хранение настроек.
Обработчик внутренних сообщений - zclApp_event_loop(), все внутренние события приложения объявлены в `Source/zcl_app.h`.

ZIC_BATTERY_MODE - На этапе компиляции добавляет/удаляет логику PWRMGR для работы модуля с батарейным питанием:
- Изменение мощности радиопередатчика - ZMacSetTransmitPower(TX_PWR_PLUS_4)
- Таймер сна `APP_GOTO_SLEEP_EVT` (0x0200, объявлен только в battery-конфигурации):
  после `KEEP_WORK_TIME` (5000 мс) бездействия устройство гасит LED и уходит
  в `PWRMGR_CONSERVE`; если идёт звонок (`State != Idle`) или звонок ещё не
  обработан (`isWaitForTalkStart`) — таймер перезапускается.
- Функция `zclApp_KeepWork()` — продление работы (`PWRMGR_HOLD` + перезапуск таймера сна);
  вызывается из `zclApp_Init` и `zclApp_HandleKeys`.

## Пины вывода
| Имя пина | Описание |
| --- | --- |
| CATCH_PIN | 1 - Подключает к линии резистор 50ом имитирует Домофон в дежурном режиме (трубка лежит). 0 - резистор отключен. |  
| HANDSET_PIN | 0 - Подключает Домофон к линии. 1 - Отключает Домофон от линии. | 
| ANSWER_PIN | 1 - Подключает к линии резистор 400ом имитирует Домофон в режиме разговор (трубка снята). 0 - резистор отключен.|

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
5. `zclApp_ControlPinsInit` — `CATCH/ANSWER/HANDSET` (P0_1/P0_2/P0_3) как выходы,
   P0_0 (звонок) как вход.
6. В `ZIC_BATTERY_MODE` — `ZMacSetTransmitPower(TX_PWR_PLUS_4)` и
   `zclApp_KeepWork()` — стартовое окно работы `KEEP_WORK_TIME` (5 с)
   перед возможным уходом в сон.

Таблица `zclApp_CmdCallbacks` регистрирует только один коллбэк — Basic Reset
(`zclApp_BasicResetCB`), остальные ZCL-команды не обрабатываются.

## 2. Обработчик событий (`zclApp_event_loop`)

Список внутренних событий OSAL:

| Событие | Действие |
|---|---|
| `SYS_EVENT_MSG` | разбор очереди сообщений: `KEY_CHANGE` → `zclApp_HandleKeys`; `ZCL_INCOMING_MSG` — освобождение `attrCmd` |
| `APP_REPORT_EVT` | `zclApp_OneReport()` — отправление периодического ZigBee отчёта |
| `APP_SAVE_ATTRS_EVT` | сохранение конфига в NV + перезапуск report-таймера |
| `APP_BTN_CLICK_EVT` | одиночный клик → `zclApp_BtnClicks(1)` |
| `APP_BTN_DOUBLE_EVT` | двойной клик → `zclApp_BtnClicks(2)` |
| `APP_BTN_HOLD_EVT` | удержание >2 с → `zclApp_BtnClicks(255)` |
| `APP_TALK_START_EVT` | `zclApp_TalkStart()` — начало разговора; ставится при первом звонке на `TimeRing` сек |
| `APP_OPEN_DOOR_EVT` | `zclApp_OpenDoor()` — открытие двери; ставится в `zclApp_TalkStart` на `TimeTalk` сек (режимы `Once`/`Always`) |
| `APP_RING_END_EVT` | `zclApp_RingEnd()` — завершение сценария; ставится в `zclApp_TalkStart`/`zclApp_OpenDoor` на `TimeTalk`/`TimeOpen` сек |
| `APP_WORK_LED_EVT` | Вызов `zclApp_WorkWithLEDs()` → обновление LED (сном не управляет) |
| `APP_GOTO_SLEEP_EVT` (battery mode) | Если `State == Idle` и `!isWaitForTalkStart` — гасит все LED и `PWRMGR_CONSERVE` (сон); иначе перезапускает таймер ещё на `KEEP_WORK_TIME` (звонок идёт/ожидается) |

## 3. Обработка входов: звонок и кнопка (`zclApp_HandleKeys`)

Единственная точка входа для обоих входов (`hal_key` шлёт `KEY_CHANGE`):

- **В начале обработчика** (battery mode) — `zclApp_KeepWork()`: продление
  работы (`PWRMGR_HOLD` + перезапуск таймера `APP_GOTO_SLEEP_EVT` на
  `KEEP_WORK_TIME`). Любое действие пользователя продлевает бодрствование.
- **Звонок** (`KEY_INCOME_PORT`, P0_0):
  по **переднему фронту** (PRESS), если состояние `Idle` и `isWaitForTalkStart == false`:
  ставит флаг `isWaitForTalkStart = true`, запускает `APP_TALK_START_EVT` на
  `TimeRing * 1000` мс и отправляет `zclGeneral_SendOnOff_CmdOn`
  (уведомление «звонок» для z2m/сценариев); затем `State = Ring` + отчёт.
  Повторные звонки при `State != Idle` игнорируются («Wrong status for PRESS»).
  По **отпусканию линии** (RELEASE), если `State != Idle` — возврат `State = Idle`
  + отчёт; таймеры сценария и пины **не сбрасываются**.
  Таймер `APP_RING_STOP_EVT` (`TimeBell`) в этом комите удалён; атрибут `TimeBell`
  в коде больше не используется.
- **Кнопка** (`KEY1_PORT`, P2_0):
  сначала `zclFactoryResetter_HandleKeys` (долгое удержание → factory reset),
  затем подсчёт кликов (`clicks < 2`), по нажатию — старт `APP_BTN_HOLD_EVT`
  (`BTN_HOLD_TIME` = 2 с), по отпусканию — если 1 клик, отложенный
  `APP_BTN_CLICK_EVT` (250 мс на различение одиночного/двойного),
  если 2 клика — `APP_BTN_DOUBLE_EVT` (50 мс).

## 4. Конечный автомат звонка (цепочка `APP_TALK_START_EVT → APP_OPEN_DOOR_EVT → APP_RING_END_EVT`)

Шаговый автомат `zclApp_RingRun`/`APP_RING_RUN_EVT` удалён. Сценарий — цепочка
событий-таймеров, каждое событие ставит следующее:

- **Idle → Ring**: по переднему фронту звонка P0_0; `APP_TALK_START_EVT` через
  `TimeRing` сек; флаг `isWaitForTalkStart` блокирует смену режимов кнопкой и сон.
- **Ring → Talk** (`zclApp_TalkStart`): `ANSWER_PIN = 1`; если `ModeSound` —
  `HANDSET_PIN = 1` (звук в трубку), иначе `CATCH_PIN = 0` (звук на динамик);
  `State = Talk`; дальше: при `Once`/`Always` — `APP_OPEN_DOOR_EVT` через
  `TimeTalk` сек, при `Never`/`Drop` — `APP_RING_END_EVT` через `TimeTalk` сек
  (завершение без открытия; `Drop` и `Never` дают одинаковый сценарий).
- **Talk → Open** (`zclApp_OpenDoor`): `ANSWER_PIN = 0` (разрыв линии),
  `State = Open`; всегда `APP_RING_END_EVT` через `TimeOpen` сек.
- **Завершение** (`zclApp_RingEnd`): все пины в покой (`CATCH/HANDSET/ANSWER`),
  отправка `zclGeneral_SendOnOff_CmdOff`, `Once → Never`, `isWaitForTalkStart = false`,
  `State = Idle`, отчёт атрибутов, `APP_WORK_LED_EVT` через 50 мс.

- RELEASE линии домофона (P0_0) возвращает `State = Idle`, но не останавливает
  отложенные события сценария — при срабатывании таймера состояния
  переставляются заново.
- Управлением сном `zclApp_RingEnd` больше не занимается — переход в сон делает
  `APP_GOTO_SLEEP_EVT`; после завершения звонка `State` становится `Idle`, и
  ближайший сработавший `APP_GOTO_SLEEP_EVT` усыпляет устройство.

## 5. Логика кнопки (`zclApp_BtnClicks`)

Единая функция для клика (1), двойного клика (2) и удержания (255):

- **1 клик**: только если `State == Idle` и `!isWaitForTalkStart` — циклическая
  смена `ModeOpen` — `Never → Once → Always → Drop → Never`.
  При активном звонке (`isWaitForTalkStart`/`State != Idle`) — ничего
  (открытие двери при `Never` — TODO в коде).
  Флаг `showMode = true` (показать режим на старом LED).
- **2 клика** (в покое, `State == Idle`): переключение `ModeSound`,
  немедленное переключение `HANDSET_PIN`/`CATCH_PIN`,
  отчёт атрибутов, `showSound = true`.
- **Удержание** (`BTN_HOLD_TIME`, 2 с): если `State == Idle && !isWaitForTalkStart` —
  сброс режимов (`ModeOpen = Never`, `ModeSound = SOUND_ENABLED`,
  `HANDSET_PIN = 0`, `CATCH_PIN = 1`); при активном звонке — ничего
  (drop/open звонка — TODO в коде).
  Показать на старом LED режим - `showMode` & `showSound`.

## 6. LED-индикация (`zclApp_WorkWithLEDs`)

Отложенное событие `APP_WORK_LED_EVT`. Функция **только управляет LED**.

Включение/выключение LED по текущему состоянию:

- `OLD_LED` (LED4): моргание по числу кликов/флагам `showMode`/`showSound`;
- `GREEN_LED` (LED2): горит при `Always`, мигает бесконечно при `Once`;
- `RED_LED` (LED3): горит при `Drop`, мигает при любом активном звонке (`State != Idle`);
- `BLUE_LED` (LED1): горит при `ModeSound == false` (звук через динамик).

## 7. Отчёты и хранение настроек

- **`zclApp_OneReport`** — BDB reporting кластера `ZCL_INTERCOM`: один вызов
  `bdb_RepChangedAttrValue` репортит все reportable-атрибуты кластера
  (`STATE`, `MODEOPEN`, `MODESOUND`) — при изменении состояния/режима и по таймеру.
- **`zclApp_ReadWriteAuthCB`** — коллбэк записи атрибутов: возвращает
  `ZSuccess` и отложенно (200 мс) запускает `APP_SAVE_ATTRS_EVT`, т.е. после
  записи любого атрибута из z2m конфиг сохраняется в NV. В battery-режиме
  дополнительно вызывает `zclBattery_Report()` (ADC-замер + отчёт батареи —
  срабатывает и на чтение, и на запись, по атрибуту за вызов).
- **`zclApp_SaveAttributesToNV` / `zclApp_RestoreAttributesFromNV`** — запись/
  чтение `application_config_t` в NV item `0x0402` (`NW_APP_CONFIG`).
- **`zclApp_ConfigInit`** — остановка старого `APP_REPORT_EVT` (при рестарте),
  запуск reload-таймера отчётов с периодом `TimeReport * 60 * 1000` мс,
  запуск LED-события и приведение пинов в соответствие `ModeSound` (в покое).
- **`zclApp_BasicResetCB`** — по команде Basic Reset: сброс атрибутов к
  дефолтам (`zclApp_ResetAttributesToDefaultValues`) и сохранение в NV.