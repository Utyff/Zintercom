# Документация Zintercom

Индекс документации проекта Zintercom (DIYRuZ). Общая спецификация — [main.md](main.md).

| Файл | Содержание |
|---|---|
| [main.md](main.md) | Спецификация проекта: назначение, архитектура, обзор блоков, внешние интерфейсы |
| [user_manual.md](user_manual.md) | Инструкция пользователя: подключение, управление кнопкой, режимы, интеграция с z2m |
| [zcl_app.md](zcl_app.md) | Модуль `Source/zcl_app.c`: пины домофона, режимы звука/открытия, кнопка, LED, отчёты, сон |
| [zcl_app_data.md](zcl_app_data.md) | Модуль `Source/zcl_app_data.c`: simple descriptor, ZCL-атрибуты, значения по умолчанию |
| [ring_sequence.md](ring_sequence.md) | Конечный автомат звонка: граф состояний и таблица переходов (`Idle → Ring → Talk → Open → Idle`) |
| [call_state_diagrams.md](call_state_diagrams.md) | Графы состояний звонка по режимам `ModeOpen` (Never / Once / Always / Drop) |
| [sleep_work_modes.md](sleep_work_modes.md) | Сон/работа (battery mode): граф переходов, power manager |
| [debug_log_format.md](debug_log_format.md) | Формат Debug лога через UART: таймстемпы, биты событий, расшифровка параметров, пример разбора |
| [intercom_protocol.md](intercom_protocol.md) | Протокол координатного домофона: сигналы линии, электрические параметры |
| [zstack-lib.md](zstack-lib.md) | Библиотека общих утилит `zstack-lib` (git submodule) |
| [todo-ai.md](todo-ai.md) | Пробелы в документации и план доработок прошивки |
| `swrs081b.pdf` | Datasheet CC2530 (TI) |
| `hardware/Schematic_Zintercom_rgb.png` | Принципиальная схема устройства (RGB-версия) |
| `hardware/Schematic_Zintercom.png` | Принципиальная схема платы v1.0 |
| `hardware/Gerber_*.zip`, `hardware/BOM_Zintercom.csv` | Gerber-файлы плат и спецификация компонентов |

## Основные связи

- **Пины домофона** (`CATCH` / `HANDSET` / `ANSWER`) и логика режима звука
  `ModeSound` описаны в [zcl_app.md](zcl_app.md#пины-вывода); электрический
  протокол линии — [intercom_protocol.md](intercom_protocol.md).
- **Сценарий звонка**: общий граф — [ring_sequence.md](ring_sequence.md),
  варианты по режимам `ModeOpen` — [call_state_diagrams.md](call_state_diagrams.md).
- **Сон/бодрствование** (battery mode) — [sleep_work_modes.md](sleep_work_modes.md).
- **Разбор логов с устройства** (формат UART-лога, биты событий, примеры) —
  [debug_log_format.md](debug_log_format.md).
- **ZCL-атрибуты** — [zcl_app_data.md](zcl_app_data.md); источник истины —
  `Source/zcl_app_data.c`, z2m-конвертер `converters/DIYRuZ_Zintercom.js`
  должен быть с ним синхронизирован.
- **Общие утилиты** (`commissioning`, `factory_reset`, `hal_key`, `bettery`,
  `Debug`, `utils`) — [zstack-lib.md](zstack-lib.md).