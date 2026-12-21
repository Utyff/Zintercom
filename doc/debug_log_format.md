# Формат Debug лога через UART

Устройство выводит отладочный лог в UART (`LREP` / `LREPMaster` из
`zstack-lib/Debug.c`, конфигурация — `Source/preinclude.h`).
Лог используется для разбора инцидентов (файлы `*.log` в корне репозитория,
например `2.log`, `open.log` — примеры с реального устройства).

## Общие правила чтения

1. **Строка, начинающаяся с цифры** — это таймстемп: число секунд,
   прошедших с момента старта устройства (`osal_getClock()`).
   Формат: `<сек> events <bitmask> <state>` — см. ниже строку событий.
   Строки без ведущей цифры — служебные сообщения модулей (инициализация,
   commissioning, factory reset) и продолжения сообщений с параметрами.
2. **Параметры в конце сообщения.** У большинства сообщений есть
   параметры (числа, hex-значения, адреса). Их набор уникален для каждого
   типа сообщения и не описан централизованно — **расшифровку параметров
   нужно искать по тексту сообщения в коде**:

   ```bash
   grep -rn '"Bell start' Source/ zstack-lib/
   grep -rn 'events 0x%x' Source/          # поиск шаблона формата
   ```

   Форматная строка в коде (например `LREP("%ld events 0x%x %d\r\n", ...)`)
   показывает, какой аргумент за чем печатается.

## Строка событий

Пример: `62 events 0x8000 1`

| Поле | Значение |
|---|---|
| `62` | секунды с момента старта устройства |
| `events 0x8000` | битовая маска pending-событий задачи OSAL |
| `1` | текущее состояние `zclApp_State.State` |

Состояния (`zcl_app.h`): `0 = Idle`, `1 = Ring`, `2 = Talk`, `3 = Open`.

Биты событий задачи `zclApp_TaskID` (`Source/zcl_app.h`):

| Бит | Имя | Назначение |
|---|---|---|
| `0x0001` | `APP_REPORT_EVT` | отправить attribute report |
| `0x0002` | `APP_SAVE_ATTRS_EVT` | сохранить атрибуты в NV |
| `0x0004` | `APP_BELL_STOP_EVT` | завершение звонка (`zclApp_RingEnd`) |
| `0x0008` | `APP_TALK_START_EVT` | начало фазы Talk |
| `0x0010` | `APP_OPEN_DOOR_EVT` | фаза открытия двери |
| `0x0020` | `APP_RING_END_EVT` | конец последовательности звонка |
| `0x0040` | `APP_WORK_LED_EVT` | обновление LED |
| `0x0080` | `APP_BTN_CLICK_EVT` | один клик кнопки |
| `0x0100` | `APP_BTN_HOLD_EVT` | долгое нажатие кнопки |
| `0x0200` | `APP_BTN_DOUBLE_EVT` | двойной клик кнопки |
| `0x0400` | `APP_GOTO_SLEEP_EVT` | переход в сон (battery mode) |

Высокий бит `0x8000` — системное событие `SYS_EVENT_MSG` (в очереди есть
сообщение, например `KEY_CHANGE` или входящий ZCL-запрос).

## Сообщения входящих пакетов

Пример: `MSGpkt->hdr.event 0xC0 clusterId=0x4`

- `hdr.event` — тип системного сообщения OSAL:
  - `0xC0` — `KEY_CHANGE` (нажатие/отпускание пина),
  - `0x34` — `ZCL_INCOMING_MSG` (входящий ZCL-кадр; `clusterId` — кластер,
    из которого пришёл кадр, например `0x0000` ZDO, `0x000B`/`0x800B` Basic,
    `0x800F` Power Config),
  - `0xFD` — `AF_DATA_CONFIRM_CMD` (подтверждение отправки, например
    On/Off-команды привязке или attribute report),
  - `0xD1` — ZDO-сообщение (результат/NWK-события BDB commissioning).
- **`clusterId` в строках `KEY_CHANGE` (`0xC0`) — мусор.**
  `MSGpkt` — это union `afIncomingMSGPacket_t`: поле `clusterId` валидно
  только для входящих ZCL-кадров (`ZCL_INCOMING_MSG` `0x34`). У `keyChange_t`
  на этом месте лежит произвольное содержимое полей структуры, поэтому
  значения вида `0xE24`, `0x800F`, `0xF` в KEY_CHANGE-строках ни на что не
  указывают и при разборе лога их нужно игнорировать. Мусорным `clusterId`
  может быть и у других сообщений (например, у `0xFD` — `AF_DATA_CONFIRM_CMD`).
- Пары `portNum`/`pinNum` и `Key pressed`/`Key released` — сырые события
  кнопки и входного пина звонка (см. `zclApp_HandleKeys`).

## Пример разбора (фрагмент `open.log`)

```
portNum=0x4 pinNum=0x1 isPressed=1        ; нажатие кнопки (P2_0)
48 events 0x8000 0                        ; системное сообщение, состояние Idle
Click. Mode 2, state 0                   ; один клик: ModeOpen=2 (Always), Idle
portNum=0x1 pinNum=0x1 isPressed=1        ; начало звонка (P0_0)
62 events 0x8000 1                        ; состояние Ring
Bell start                                ; zclApp_BellStarted()
portNum=0x1 pinNum=0x1 isPressed=0        ; линия оборвалась (hang-up)
63 events 0x8000 0                        ; состояние Idle
Bell stop                                 ; zclApp_HandleKeys: RELEASE → Idle
64 events 0x4 0                           ; APP_BELL_STOP_EVT → zclApp_RingEnd()
```

Если в логе после `Bell start` нет строк `events 0x8` (`APP_TALK_START_EVT`)
и состояний `2`/`3`, фаза разговора не запускалась — дверь не открылась
(см. разбор в `open.log`: обрыв линии короче `TimeRing` и отмена
`APP_TALK_START_EVT` в `zclApp_RingEnd`).

## Служебные строки

- `Initialized debug module`, `Reading from NV`, `Restoring attributes from NV`
  — инициализация `zstack-lib/Debug` и загрузка атрибутов из NV.
- `Build 21/12/2026 04:58` — дата сборки прошивки (`Source/version.c`,
  генерируется `ver.py`).
- `bootCnt 0` — счётчик загрузок (factory reset).
- `bdbCommissioningMode=... bdbCommissioningStatus=... bdbRemainingCommissioningModes=...`
  — статус BDB-комиссионинга (`zstack-lib/commissioning.c`).
- `FACTORY_RESET_EVT`, `Clear boot counter` — factory reset
  (`zstack-lib/factory_reset.c`).
- `Battery voltageZCL=34 prc=200 voltage=3358` — напряжение батареи
  (`zstack-lib/bettery.c`; внимание: имя файла с опечаткой).