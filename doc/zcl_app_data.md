# Модуль `zcl_app_data.c` — ZCL-данные приложения Zintercom

Файл `Source/zcl_app_data.c` — статические определения ZCL-приложения:
значения атрибутов, simple descriptor, значения по умолчанию и таблица атрибутов
`zclApp_AttrsFirstEP`. Это источник истины для ZCL-атрибутов устройства;
z2m-конвертер `converters/DIYRuZ_Zintercom.js` должен быть синхронизирован с этим файлом.

## 1. Simple descriptor (`zclApp_FirstEP`)

| Параметр | Значение |
|---|---|
| Endpoint | 1 |
| Profile | `ZCL_HA_PROFILE_ID` (0x0104, Home Automation) |
| Device ID | `ZCL_HA_DEVICEID_SIMPLE_SENSOR` (0x0051) |
| Device version | 2 (`APP_DEVICE_VERSION`) |
| Flags | 0 (`APP_FLAGS`) |
| Входящие кластеры (in) | `Basic` |
| Исходящие кластеры (out) | `ZCL_INTERCOM (0x0101)` |

Команды `On`/`Off` при звонке (`zclGeneral_SendOnOff_CmdOn/Off` в `zcl_app.c`)
отправляются по кластеру On/Off (0x0000) через таблицу bindings; кластер
On/Off **намеренно не включён в simple descriptor**: если он там есть, BDB
(Finding & Binding) считает endpoint инициатором и периодически широковещательно
рассылает Identify Query, что z2m логирует как `No converter available ...`
(`identifyQuery`). Команда `zcl_SendCommand` адресует кадры по кластеру
независимо от списка в дескрипторе, поэтому отправка звонка не затрагивается.

## 2. Значения по умолчанию (`application_config_t zclApp_Config`)

| Поле | `DEFAULT_*` | Тип | Смысл |
|---|---|---|---|
| `ModeOpen` | `Never` (0) | enum8 | Режим открытия двери: `Never`/`Once`/`Always`/`Drop` |
| `ModeSound` | `SOUND_ENABLED` | boolean | Звук в слушалке (`true`) или через динамик (`false`) |
| `TimeRing` | 3 | uint8 | Секунд звонка до ответа |
| `TimeTalk` | 1 | uint8 | Секунд разговора до открытия |
| `TimeOpen` | 2 | uint8 | Секунд удержания открытой двери |
| `TimeBell` | 2 | uint8 | Секунд после звонка до контрольного завершения сценария (`APP_BELL_STOP_EVT` → `zclApp_RingEnd()`); ставится в `zclApp_BellStarted` при звонке P0_0 только в состояниях `Idle`/`Ring` (в т.ч. при `ModeOpen == Never`), в `Talk`/`Open` не перезапускается |
| `TimeReport` | 30 (battery) / 1 (DC) | uint8 | Периодичность report в минутах |
| `Smart` | `false` | boolean | Smart sleep mode. `false` — deep sleep (poll rate 0, команды z2m выполняются после пробуждения); `true` — периодический poll `SMART_SLEEP_POLL_RATE` (6500 мс), команды приходят с небольшой задержкой. В battery-варианте собирается в `zclApp_ApplySmartSleep()`; для сетевого варианта (Router) не действует |

`TimeReport` зависит от питания: в `ZIC_BATTERY_MODE` устройство спит, поэтому
интервал 30 мин; при сетевом питании — 1 мин.

`TimeBell` контрольный таймер `APP_BELL_STOP_EVT`
(`TimeBell` сек) ставится в `zclApp_BellStarted` при звонке P0_0 **только в
состояниях `Idle`/`Ring`** и по истечении вызывает `zclApp_RingEnd()` —
защита от зависшего звонка. При входе в `Talk` таймер отменяется
(`zclApp_TalkStart`); повторный звонок во время `Talk`/`Open` его не
перезапускает.

## 3. Состояние устройства (`device_state_t zclApp_State`)

| Поле | Тип | Значения |
|---|---|---|
| `State` | enum8 | `Idle(0)`, `Ring(1)`, `Talk(2)`, `Open(3)`, `Dropped(4)` (`Dropped` никогда не используется как состояние) |
| `clicks` | uint8 | счётчик кликов кнопки |

## 4. Таблица атрибутов (`zclApp_AttrsFirstEP`)

### 4.1. Basic-кластер (0x0000)

| ID | Атрибут | Тип | Доступ | Источник |
|---|---|---|---|---|
| 0x0000 | ZCLVersion | uint8 | R | `zclApp_ZCLVersion` (=1) |
| 0x0001 | ApplicationVersion | uint8 | R | `zclApp_ApplicationVersion` (=3) |
| 0x0004 | StackVersion | uint8 | R | `zclApp_StackVersion` (=4) |
| 0x0005 | HWVersion | uint8 | R | `zclApp_HWRevision` (=1) |
| 0x0006 | ManufacturerName | char str | R | `Utyf` |
| 0x0007 | ModelIdentifier | char str | R | `DIY_Zintercom` |
| 0x000A | DateCode | char str | R | генерируемая дата сборки (`version.c`) |
| 0x000B | PowerSource | enum8 | R | Battery (`ZIC_BATTERY_MODE`) или DC |
| 0x4000 | ClusterRevision | uint16 | R | 0x0002 |
| 0x500A | SoftwareBuildID | char str | R | `zclApp_Version` — версия прошивки (`2.1 Beta2`) |

### 4.2. Power Config-кластер (0x0001)

| ID | Атрибут | Тип | Доступ | Источник |
|---|---|---|---|---|
| 0x0020 | BatteryVoltage | uint8 | RR | `zclBattery_Voltage` (mV, из ADC через `MULTI`) |
| 0x0021 | BatteryPercentageRemaining | uint8 | RR | `zclBattery_PercentageRemainig` |

Доступны только в battery-варианте сборки (условно закомментированы в таблице,
но при `ZIC_BATTERY_MODE` заполняются из `bettery.c`). Значения пересчитываются
в `zclBattery_Report` (`zstack-lib/bettery.c`) по шкале `VOLTAGE_MIN=2.0 … VOLTAGE_MAX=3.3` В.

### 4.3. Кластер Zintercom `ZCL_INTERCOM` (0x0101) — специфика устройства

Кастомный кластер; ID и атрибуты объявлены в `Source/zcl_app.h`.

| ID | Атрибут (`ATTRID_*`) | Тип | Доступ | Имя в z2m | Описание |
|---|---|---|---|---|---|
| 0x0050 | `STATE` | enum8 | RRW | `state` | Состояние звонка: `Idle/Ring/Talk/Open/Drop` (в z2m: Idle, Ring, Talk, Open, Drop) |
| 0x0051 | `MODEOPEN` | enum8 | RRW | `mode` | Режим открытия: `Never/Once/Always/Drop` |
| 0x0052 | `MODESOUND` | boolean | RRW | `sound` | Режим звука — подключение/отключение абонентской трубки к линии для подавления звука вызова. `ON` — трубка подключена (`CATCH_PIN = 0`, `HANDSET_PIN = 0`); `OFF` — трубка отключена (`CATCH_PIN = 1`, `HANDSET_PIN = 1`), звук вызова на динамик |
| 0x0053 | `TIMERING` | uint8 | RW | `time_ring` | Длительность звонка до ответа, сек |
| 0x0054 | `TIMETALK` | uint8 | RW | `time_talk` | Длительность разговора до открытия, сек |
| 0x0055 | `TIMEOPEN` | uint8 | RW | `time_open` | Время удержания открытой двери, сек |
| 0x0056 | `TIMEREPORTE` | uint8 | RW | `time_report` | Период report, мин |
| 0x0057 | `TIMEBELL` | uint8 | RW | `time_bell` | Время после звонка до завершения, сек |

### 4.4. Smart sleep — атрибут `ComparisonPreviousData3` в кластере genPowerCfg

Флаг `Smart` (z2m `smart_sleep`) объявлен атрибутом `ATTRID_ComparisonPreviousData3`
(ID 0x0216, boolean, RW) в кластере `POWER_CFG` (genPowerCfg, 0x0001). ID и имя
атрибута унаследованы от проекта MODKAM-Flower (режим Smart sleep там
переключается этим же атрибутом). `ON` — периодический poll родителя (6.5 с),
`OFF` — deep sleep (команды выполняются после пробуждения кнопкой/звонком).
Только battery-вариант; для Router (сетевое питание) не действует.

Обозначения доступа (см. `zcl_app.h`):
- `R` — read, `W` — write;
- `RR` — read + reportable;
- `RRW` — read + reportable + write (с `ACCESS_CONTROL_AUTH_WRITE`,
  т.е. после записи срабатывает `zclApp_ReadWriteAuthCB` → автосохранение в NV);
- `RW` — read + write.

`ModeOpen` имеет права RRW: значение меняется из z2m (`mode` в exposes), кнопкой
(`zclApp_BtnClicks`), автоматически при звонке (Once-сценарий) и сохраняется
в NV (ID 0x0402). Остальные Time*-атрибуты RW — настраиваются только из z2m.

## 5. Связь с z2m-конвертером

`converters/DIYRuZ_Zintercom.js` (`zigbeeModel: DIY_Zintercom`, model
`DIYRuZ_Zintercom`, external converter для z2m v1.35+, коммит `f6917ae`) мапит
атрибуты `0x0050–0x0057` в exposes `state`, `mode`, `sound`, `time_ring`,
`time_talk`, `time_open`, `time_bell`, `time_report`; атрибут `smart_sleep`
(0x0216) мапится в кластере `genPowerCfg`. Кластер `ZCL_INTERCOM`
(0x0101) в z2m отображается как `closuresDoorLock` (в exposes/командах используется
имя `closuresDoorLock`, фактический ID кластера — 0x0101; в логах z2m видно
`attributeReport` с атрибутами 0x50–0x57). Изменение таблицы атрибутов здесь
всегда должно сопровождаться правкой конвертера.

Конвертер настраивает binding на координатор (`closuresDoorLock`, `genPowerCfg`),
reporting батареи (min 0 / max 3600 / change 0) и reporting атрибута `STATE`
(0x0050) — фактический репорт отправляет `zclApp_OneReport` (bdb reporting).

**z2m-нюанс (2.14):** expose `smart_sleep` в конвертере публикуется как строки
`"ON"/"OFF"` (не булево): `fz.diy_zintercom_power_cfg` мапит атрибут `0x0216`
в `smart_sleep = ['OFF','ON'][...]`. Это нужно потому, что z2m frontend рендерит
binary switch со строгим сравнением `deviceValue === value_on`, где `value_on = "ON"`
(строка); булево `true` никогда не совпадает со строкой `"ON"`, и переключатель
всегда показывал бы OFF. Строки `"ON"/"OFF"` напрямую совпадают с
`payload_on/payload_off`, поэтому стандартный `value_template` HA работает и
кастомный `valueTemplate` не нужен. То же решение, что у атрибута `sound`, и как
в MODKAM-Flower (`valueOn: ["ON", 1]`).

При смене конвертера нужен перезапуск z2m и повторная публикация discovery
(сущность HA переопределить нельзя — нужно переопубликовать config-сообщение
через перезапуск z2m или удалить сущность в HA и дождаться новой discovery).

## 6. Сброс значений

`zclApp_ResetAttributesToDefaultValues()` — вызывается по команде Basic Reset
(`zclApp_BasicResetCB`): возвращает `zclApp_Config` к значениям из п.2, после чего
сохраняет в NV. Состояние `zclApp_State` сбросу не подлежит (сбрасывается само
в `zclApp_RingEnd`).