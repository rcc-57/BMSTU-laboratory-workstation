# Справочник функций лабораторного стенда

В левом столбце каждой таблицы приведено определение функции на C с типом результата и типами всех параметров. В правом столбце указаны назначение, происхождение и ограничения аргументов, изменяемые данные, результат и вызывающие функции. Два разных драйвера содержат собственную функцию `query`. Уточняйте имя файла над таблицей.

**Как читать справочник.** Откройте раздел прибора и найдите имя через Ctrl+F. Например, для кнопки «Один отсчёт» найдите `akip_device_read_once`. Обработчик `draw_meter` берёт адрес `s->device` и время кадра. Обновлённое число появится в `d->reading` после разбора ответа. Для ручного ввода значений используйте поля из таблиц ниже.

## Область и правила вызова

- В таблицах 107 определений из десяти файлов C приложения. Из них 54 функции объявлены в заголовках, 52 имеют внутреннее связывание и одна служит точкой входа main. Заголовки задают публичный интерфейс. Пометка `static` указывает на доступность только в данном файле. Тестовые программы и реализации сторонних библиотек вынесены за границы этого перечня.
- Тип результата стоит перед именем. Для `void` функция не возвращает отдельного значения. В этом случае результатом служат изменённые поля, вывод на экран, запись файла или отправка команды. У `bool` допустимы только `false` и `true`. Числовые индексы начинаются с нуля.
- Указатель обозначает адрес живого объекта указанного типа. Он обязателен, кроме явно разрешённых случаев NULL. Для `const` действует режим чтения. Буферы выхода выделяет вызывающий код. Строки завершаются NUL, размеры строковых буферов включают этот байт. Время `double now` формирует `glfwGetTime()` в `main`, далее его передают обработчики. Это конечные неотрицательные секунды по монотонным часам. В тестах время задаёт эмулятор.
- `size_t` в сборке x64 беззнаковый 64-битный, `unsigned`, `int` и `DWORD` имеют по 32 бита, `uint8_t` хранит один байт. Точные размеры массивов приведены в сигнатурах. Числовые значения должны быть конечными. Для автоматических измерений допустимый физический диапазон определяют функция прибора, датчик и нагрузка. В таблицах указаны проверки программы.
- Пример передачи аргументов без включения нагрузки. Вызовите `lab_limit_output(&limits, &out)` с `LabLimits limits = {3, 0.020, 3, 0.025, 0.015}` и `LabSetpoint out = {0}`. Функция вернёт `true` и заполнит `out` значениями 1500 мВ, 10 мА, `limited=true`. Эта операция выполняется в памяти.

## Электрические параметры

| Поля и типы | Источник, единицы и допустимые значения |
| --- | --- |
| `LabLimits.voltage`, `current` · double | Поля «Уставка U» в В и «Уставка тока» в А, оба ≥ 0. Расчёт сначала ограничивает их соответствующими максимумами. В тепловом опыте напряжение даёт регулятор, ток задаёт max_current. |
| `LabLimits.max_voltage`, `max_current`, `max_power` · double | «U max» в (0, 30] В, «I max» в (0, 3] А, «P max» > 0 Вт. Код не задаёт отдельный верхний порог для вводимого P max. Произведение ограниченной пары не может превышать 90 Вт. |
| `LabSetpoint.millivolts`, `milliamps` · int, `limited` · bool | Результат расчёта 0–30000 мВ и 0–3000 мА с округлением вниз. При превышении мощности обе составляющие масштабируются на один коэффициент. Флаг отмечает ограничение до округления. |

## Откуда берутся параметры

| Параметр или объект | Источник и способ ручного задания |
| --- | --- |
| d, meter, device в функциях АКИП | Поле s->device. При запуске akip_device_init обнуляет поля и назначает начальный интервал. Дальше прибор обновляет akip_device_tick. Выберите COM и окончание команды, шаг и единицу на вкладке мультиметра. |
| device в функциях itech, source в thermal | Поле s->itech. Вызов itech_connect открывает сеанс и заполняет показания. read_state считывает флаги, измерения и уставки. Поля готовности и подтверждения задаёт драйвер. |
| g, source в функциях GPD | Поле s->source. Выберите тип GPD, отдельный COM и скорость. gpd_connect открывает порт, gpd_tick заполняет данные из ответов. |
| run, settings, trace | Поля s->thermal, s->thermal_settings, s->trace. Настройки поступают из полей формы. thermal_start создаёт состояние запуска. lab_trace_begin задаёт начало записи, lab_trace_add добавляет точки. |
| p и e в разборе протокола | Поле d->parser и локальный объект AkipEvent внутри akip_device_tick. Для теста вызовите akip_parser_feed с нулевым AkipParser и передайте байты тестового ответа по одному. |
| now и dt | Время от glfwGetTime и разность двух меток в секундах. В эмуляторе задайте, например, 0,0 и 0,4. В реальном ПИД dt вычисляется по меткам ответов. |
| path | Введите новое имя в поле перед «Сохранить CSV». Начальные имена файлов задаёт `instrument_ui_init`. Введённое имя сохраняется в форме до закрытия программы. |

## Как вручную передать данные без подключения прибора

Пример формирует команду чтения и рассчитывает ограничение мощности в памяти. Для просмотра входных значений установите точку останова в `lab_limit_output` и проверьте поля `limits`.

```c
#include "akip_protocol.h"
#include "lab_model.h"
#include <stdio.h>

int main(void)
{
    uint8_t bytes[8] = {0};
    size_t n = akip_command(AKIP_COMMAND_READ, false, bytes);
    LabLimits limits = {.voltage = 3.0, .current = 0.020,
        .max_voltage = 3.0, .max_current = 0.025, .max_power = 0.015};
    LabSetpoint result = {0};
    if (n != 6 || !lab_limit_output(&limits, &result)) return 1;
    printf("%zu bytes, %d mV, %d mA", n, result.millivolts, result.milliamps);
    return 0;
}
```

Сохраните пример как example.c в папке measurement_app из Source.zip. В Developer PowerShell для VS 2022 выполните `cl /nologo /std:c11 /utf-8 example.c akip_protocol.c lab_model.c /Fe:example.exe`. Запуск .\example.exe должен вывести 6 bytes, 1500 mV, 10 mA.

## Допустимые коды функции и диапазона АКИП

Значения берутся из кадра RD. Режим задаётся поворотным переключателем мультиметра. Таблица отражает проверку именно основного канала в akip_decode. Номер диапазона представляет код прибора.

| Коды функции | Разрешённый код диапазона и пересчёт |
| --- | --- |
| 0, 4, 20, 30 и 1 | 0–3 для напряжения в В и dBm в режиме 1. |
| 2, 5, 19, 29 и 3 | Только 0. Для мВ коэффициент 0,001 В/мВ, режим 3 в dBm. |
| 6, 10 | Только 0 для TC и RTD. Ручное подтверждение °C или °F. В режиме 10 сопротивление учитывается при втором коде 0 и положительном числе. |
| 7, 8 | Только 0 для прозвонки в Ом и диода в В. |
| 9 | 0 в Ом, 1–3 в кОм, 4–6 в МОм. Запись после пересчёта в Ом. |
| 11 | 0–2 в нФ, 3–4 в мкФ, 5–7 с неоднозначной единицей. В последних трёх случаях numeric=false. |
| 12, 24–28 | 0–2 в Гц, 3–5 в кГц, 6 в МГц. В истории Гц. |
| 13, 16, 21, 31 | 0–1, мкА → А с множителем 0,000001. |
| 14, 17, 22 и 32 | 0–1 для первых трёх функций, 0–3 для 32. мА → А с множителем 0,001. |
| 15, 18, 23 и 33 | 0–1 для всех четырёх, дополнительно 4–5 для 33. Единица А. |

## Поля теплового опыта

Откройте «Тепловой опыт → ПИД на стенде». Укажите пределы по характеристикам нагревателя, вентилятора, датчика и схеме подключения. Поля `ThermalSettings` считывает `draw_thermal_pid` через `thermal_input`. Числа для реального регулятора при старте приложения обнулены. Программа проверяет их в `settings_valid` и `thermal_ready`.

| Поле структуры | Тип, единица, допустимый ввод |
| --- | --- |
| `heater` | `LabLimits`, три предела CH1 из таблицы выше. При паре U max, I max после ограничения по мощности обе величины должны составлять хотя бы 1 мВ и 1 мА. |
| `target`, `trip_temperature` | Два double в °C. 0 ≤ цель < температура останова. В момент пуска показание датчика должно быть ниже температуры останова. Отдельной верхней границы в коде нет. |
| `duration`, `rise_rate` | Два double > 0. Длительность в с и максимальный рост напряжения в В/с. Дополнительно опыт ограничен ёмкостью записи. |
| `kp`, `ki`, `kd` | Три double. Kp > 0 В/°C, Ki > 0 В/(°C·с), Kd ≥ 0 В·с/°C. Верхние пределы программно не заданы. Коэффициенты учебной модели не переносятся в реальный опыт. |
| `fan_voltage`, `fan_limit`, `fan_current` | Три double для CH2. 0 ≤ U ≤ предел ≤ 30 В, 0 ≤ I ≤ 3 А. При U > 0 нужны U ≥ 0,001 В и I ≥ 0,001 А. Передаются целые мВ и мА с округлением вниз. |
| `ThermalRun` | Выход `thermal_start`. Копия настроек, накопленный интеграл в В, последняя температура в °C, времена в с, счётчики прибора, код функции 6 или 10, единица 1 или 2, признак работы и ссылка на причину остановки. |

## Объекты и данные обмена

| Тип | Кто заполняет и что допустимо |
| --- | --- |
| `InstrumentState` | Единственный объект в main. После instrument_ui_init содержит отдельные состояния приборов, формы, тест частоты, графики и буфер опыта. Функции GUI вызываются после создания контекста в потоке окна. |
| `AkipDevice` | Инициализирует akip_device_init. Подключение проходит состояния DISCONNECTED, CONNECTING, ONLINE, RESETTING и ERROR с префиксом AKIP_. Ожидается до одной команды. Счётчики received, missed, rejected, timeouts беззнаковые. |
| `AkipParser`, `AkipEvent` | Буфер в 96 байт, длина 0–96. При завершении кадра парсер заполняет kind, bytes и size. Читайте reading только при AKIP_READING. |
| `AkipReading` | Из akip_decode. Код функции int 0–33. Три диапазона int, −1 для нецифрового кода, иначе 0–9 с проверкой основного диапазона. Три поля по 7 символов и NUL. Значение si_value имеет тип double, пригодность показывает numeric. При RTD второе поле даёт положительное сопротивление в Ом только при rtd_resistance_valid. |
| `ItechDevice`, `GpdDevice` | Нулевое состояние создаёт instrument_ui_init. После подключения драйверы заполняют ready, output, время измерения, фактические В и А в double, уставки в целых мВ и мА, флаги проверки и строку message. В состоянии ITECH дополнительно хранятся данные вентилятора. |
| `LabTracePoint` | Время time в с, temperature и target в °C, resistance в Ом, voltage и fan, fan_max в В, current и fan_current в А. Числа double поступают из модели, от датчика, из формы или от источника. Булевы has_resistance и has_source отмечают доступные поля. |
| `LabTrace` | lab_trace_begin начинает серию. count от 0 до 4096. Временная метка первой точки ПИД равна времени последнего принятого ответа мультиметра. |
| `LabModel` | Начальное состояние создаёт lab_model_reset. lab_model_step обновляет температуру в °C, сопротивление в Ом, напряжение в В, ток в А, интеграл и признаки CC и ограничения. |

Далее в таблицах «часы приложения» и «время кадра» означают описанный выше параметр `now`. Все данные, заданные вручную, поступают через элементы интерфейса либо аргументы запуска. Внутренние функции используют также ответы приборов, состояния предыдущего кадра и константы из кода.

## Запуск и завершение

Файл `main.c` · функций 2.

| Функция | Описание |
| --- | --- |
| `static void glfw_error(int code, const char *description)` | Выводит ошибку GLFW в stderr. **Параметры** `code` — код ошибки GLFW, который передаёт библиотека, `description` — строка GLFW до нуля, доступна в момент вызова. **Результат** сообщение с кодом и пояснением. **Вызов из** GLFW после регистрации в main. |
| `int main(int argc, char **argv)` | Разбирает командную строку, создаёт окно, ведёт цикл обмена и освобождает ресурсы. **Параметры** `argc` — число аргументов с именем EXE, штатно 1–4, `argv` — массив строк Windows, ключи и их сочетания приведены в алгоритме. **Результат** 0 при штатном выходе, 1 при ошибке запуска, аргументов или проверки окна. **Вызов из** среда выполнения C при запуске EXE. |

## АКИП-2205 · формат кадров

Файл `akip_protocol.c` · функций 5.

| Функция | Описание |
| --- | --- |
| `size_t akip_command(AkipCommand command, bool cr_only, uint8_t out[8])` | Формирует команду мультиметра. **Параметры** `command` — ONLINE, READ или RESET из AkipCommand, `cr_only` — true для CR, false для CRLF, выбор в диагностике, `out` — выход, 8 байт. **Результат** длина 5 или 6 без NUL, при другом коде 0 и пустая строка. **Вызов из** akip_reset_command, send_command. |
| `size_t akip_reset_command(bool cr_only, char *out, size_t capacity)` | Собирает кадр сброса через akip_command. **Параметры** `cr_only` — true для CR, false для CRLF, `out` — выход, массив char, `capacity` — доступные байты, от 6 для CR или от 7 для CRLF. **Результат** 5 или 6 байт без NUL, 0 при NULL или нехватке места. **Вызов из** send_command. |
| `static bool decimal(const char *text, double *value)` | Проверяет текстовое поле и преобразует его в число. **Параметры** `text` — поле из akip_decode, 1–7 символов, знак в начале по выбору, цифры и максимум одна точка, `value` — выход, один double. **Результат** true при полном разборе конечного числа, иначе false. **Вызов из** akip_decode. |
| `bool akip_decode(const uint8_t *data, size_t size, AkipReading *r)` | Разбирает полезную часть RD без заголовка. **Параметры** `data` — 26 байт от akip_parser_feed, `size` — ровно 26, `r` — выход, одна структура показания. **Результат** true при допустимых режиме и диапазоне, включая OL. При false поля не использовать. **Вызов из** akip_parser_feed. |
| `bool akip_parser_feed(AkipParser *p, uint8_t byte, AkipEvent *e)` | Разбирает поток с начала кадра # до CR либо LF. **Параметры** `p` — обнуляется перед первым байтом, размер 0–96, `byte` — очередной байт COM, 0–255, `e` — выход, одно событие. **Результат** true при завершении кадра, включая AKIP_INVALID. При false ожидать следующие байты. **Вызов из** akip_device_tick. |

## АКИП-2205 · опрос и обмен с Windows

Файл `akip_device.c` · функций 21.

| Функция | Описание |
| --- | --- |
| `static void reset_operation(OVERLAPPED *operation)` | Подготавливает структуру асинхронного чтения или записи. **Параметры** `operation` — поле транспорта read или write с созданным hEvent, предыдущая операция завершена. **Результат** структура очищена с сохранением дескриптора, событие сброшено. **Вызов из** akip_device_tick, send_command. |
| `static void log_message(AkipDevice *d, const char *format, ...)` | Добавляет сообщение в журнал. **Параметры** `d` — состояние измерителя, `format` — константа формата printf в коде, `...` — аргументы, совпадающие с форматами и порядком спецификаторов. **Результат** кольцевой журнал до 64 строк по 239 байт текста и NUL. **Вызов из** accept_event, akip_device_connect, akip_device_disconnect, akip_device_export, akip_device_init, akip_device_reset, akip_device_start, akip_device_stop, akip_device_tick, failure, send_command. |
| `static void hex_text(char *out, size_t capacity, const uint8_t *data, size_t size)` | Записывает кадр для диагностики. **Параметры** `out` — выход, строковый буфер, `capacity` — его размер от 1 байта, `data` — массив принятых или передаваемых байтов, `size` — от 0 до длины массива, в сеансе до 256. **Результат** пары HEX через пробел с NUL, хвост отсекается по ёмкости. **Вызов из** accept_event, akip_device_tick, send_command. |
| `static void release_transport(AkipDevice *d)` | Отменяет ввод и вывод и закрывает дескрипторы. **Параметры** `d` — состояние с открытым транспортом либо NULL в поле transport. **Результат** освобождены ресурсы, опрос прекращён, парсер очищен. **Вызов из** accept_event, akip_device_disconnect, akip_device_tick, failure. |
| `static void failure(AkipDevice *d, const char *operation, DWORD code)` | Обрабатывает отказ Win32. **Параметры** `d` — состояние обмена, `operation` — название операции из кода, `code` — код GetLastError или явный DWORD от 0 до 4294967295. **Результат** описание в status и журнале, транспорт закрыт, состояние AKIP_ERROR. **Вызов из** akip_device_connect, akip_device_tick, send_command. |
| `void akip_device_init(AkipDevice *d)` | Подготавливает мультиметр до открытия порта. **Параметры** `d` — новый объект без открытого транспорта, выделен в InstrumentState. **Результат** состояние отключено, начальный шаг 0,40 с, история пуста. **Вызов из** instrument_ui_init, main. |
| `void akip_device_disconnect(AkipDevice *d)` | Закрывает COM и завершает опрос. **Параметры** `d` — состояние прибора, допускается уже закрытый порт. **Результат** AKIP_DISCONNECTED, старые отсчёты остаются в памяти. **Вызов из** draw_meter, main. |
| `void akip_device_clear_history(AkipDevice *d)` | Очищает серию на ПК. **Параметры** `d` — история d, действие «Очистить график» либо смена режима или единицы. **Результат** обнуляет число точек и индекс начала, сбрасывает привязку к функции и единице. **Вызов из** accept_event, akip_device_connect, akip_device_reset, akip_device_set_temperature_unit, measurement_history. |
| `static void set_temperature_unit(AkipReading *reading, int unit)` | Интерпретирует строку датчика для режимов 06 и 10. **Параметры** `reading` — результат декодера, `unit` — 0 неизвестно, 1 °C, 2 °F из состояния опроса. **Результат** для °F вычисляет (T − 32) × 5/9, для °C сохраняет T. При перегрузке или неизвестной единице numeric=false. **Вызов из** accept_event, akip_device_set_temperature_unit. |
| `void akip_device_set_temperature_unit(AkipDevice *d, int unit)` | Меняет единицу температуры в программе. **Параметры** `d` — объект опроса, `unit` — «Единица T на дисплее», 0, 1 или 2. **Результат** обновляет последнее показание, очищает температурную историю при смене единицы. Вне 0–2 ничего не меняет. **Вызов из** draw_meter. |
| `static bool send_command(AkipDevice *d, AkipCommand command, double now)` | Планирует одну запись в открытый COM. **Параметры** `d` — транспорт без активной записи и ожидаемой команды, `command` — ONLINE, READ либо RESET из AkipCommand, `now` — часы приложения. **Результат** true при запуске записи, false при занятости или ошибке. Контроль ответа 2 с, для RESET 5 с. **Вызов из** akip_device_connect, akip_device_read_once, akip_device_reset, akip_device_tick. |
| `bool akip_device_connect(AkipDevice *d, const char *port, bool cr_only, double now)` | Открывает порт 9600 8N1 и начинает обмен #ONL. **Параметры** `d` — после init, без транспорта, `port` — COM1–COM65535, 1–5 цифр, выбор из списка или аргумент сравнения, `cr_only` — false для CRLF по умолчанию, true для CR, `now` — часы приложения. **Результат** true после начала отправки. Подтверждение приходит через tick. При false проверить имя порта и status. **Вызов из** draw_meter, instrument_ui_draw_comparison, main. |
| `static void add_sample(AkipDevice *d, double now, bool valid, double value)` | Дополняет историю измерений. **Параметры** `d` — буфер d, `now` — время ответа или пропуска, `valid` — true для числовой точки, false для разрыва, `value` — конечное число в единице истории, для пропуска 0. **Результат** точка в кольце на 1024 записи, при заполнении заменяется самая старая. **Вызов из** accept_event, akip_device_tick. |
| `static void accept_event(AkipDevice *d, const AkipEvent *e, double now)` | Сопоставляет событие с активной командой. **Параметры** `d` — состояние с pending_command, `e` — завершённое событие парсера ACK, NAK, READING или INVALID, `now` — время получения. **Результат** меняет состояние связи, показание, счётчики, историю или запись журнала. **Вызов из** akip_device_tick. |
| `void akip_device_tick(AkipDevice *d, double now)` | Обслуживает COM, собирает кадры и назначает следующий запрос. **Параметры** `d` — состояние после init, с портом или без, `now` — часы текущего кадра. **Результат** обновлены чтение и связь. После трёх последовательных тайм-аутов периодического чтения порт закрывается. **Вызов из** main. |
| `void akip_device_read_once(AkipDevice *d, double now)` | Запрашивает показание кнопкой «Один отсчёт». **Параметры** `d` — состояние ONLINE со свободным каналом, `now` — время нажатия. **Результат** запрос #RD?, затем tick обновляет reading и received. При неготовности запрос не ставится в очередь. **Вызов из** draw_meter. |
| `bool akip_device_reset(AkipDevice *d, double now)` | Запускает сброс после подтверждения «Отправить RST». **Параметры** `d` — ONLINE без опроса и ожидающей команды, `now` — время подтверждения. **Результат** true при отправке, история очищена, AKIP_RESETTING. false при блокировке или ошибке. Восстановление связи через tick. **Вызов из** draw_meter. |
| `void akip_device_start(AkipDevice *d, double now)` | Начинает периодическое чтение. **Параметры** `d` — ONLINE, поле interval из «Шаг опроса» от 0,05 до 5 с, `now` — время старта. **Результат** acquiring=true, следующий запрос запланирован сразу. Вне ONLINE действия нет. **Вызов из** draw_meter, instrument_ui_draw_comparison, main. |
| `void akip_device_stop(AkipDevice *d)` | Останавливает планирование запросов. **Параметры** `d` — текущая сессия опроса. **Результат** acquiring=false, разрыв перед продолжением. Возможен последний ответ на ранее отправленный запрос. **Вызов из** draw_meter, finish_poll_test. |
| `int akip_device_ports(char ports[AKIP_PORTS][16], char labels[AKIP_PORTS][192])` | Перечисляет COM-имена Windows без открытия портов. **Параметры** `ports` — выход, до 128 имён по 16 байт, `labels` — выход, до 128 подписей по 192 байта UTF-8 из реестра. **Результат** число портов 0–128, при ошибке перечисления −1. Индексы заполненных строк начинаются с 0. **Вызов из** refresh_ports. |
| `bool akip_device_export(AkipDevice *d, const char *path)` | Сохраняет историю мультиметра в новый CSV. **Параметры** `d` — история текущей серии, `path` — новое имя в поле CSV, UTF-8, до 259 единиц UTF-16 после преобразования. **Результат** true после успешной записи. false при ошибке пути, создании или записи, возможен неполный файл. **Вызов из** draw_meter. |

## Расчёт уставок и модель стенда

Файл `lab_model.c` · функций 3.

| Функция | Описание |
| --- | --- |
| `bool lab_limit_output(const LabLimits *limits, LabSetpoint *out)` | Рассчитывает ограниченную пару напряжения и тока. **Параметры** `limits` — пять полей LabLimits из формы или ПИД по таблице ниже, `out` — выход, один LabSetpoint. **Результат** true при допустимых числах, в out целые 0–30000 мВ, 0–3000 мА и признак limited. При false результат не использовать. **Вызов из** draw_gpd, draw_itech, gpd_apply, itech_apply, itech_thermal_start, itech_thermal_update, lab_model_step, settings_valid. |
| `void lab_model_reset(LabModel *model)` | Возвращает учебную модель к начальному состоянию. **Параметры** `model` — память LabModel в состоянии окна. **Результат** 22 °C, 10 Ом, нулевые ток, напряжение и интеграл. **Вызов из** instrument_ui_init. |
| `void lab_model_step(LabModel *model, LabLimits limits, bool output, bool pid, double target, double fan, double dt)` | Выполняет шаг математической модели без подключения к USB. **Параметры** `model` — состояние от lab_model_reset или прошлого шага, `limits` — уставки модели из limits_inputs, `output` — флажок «Выход модели», `pid` — флажок «ПИД модели», `target` — ползунок 22–100 °C, `fan` — ввод 0–fan_max В, предел 0–12 В, `dt` — разница времён кадров в (0, 1] с. **Результат** обновляет T, R, U, I, интеграл и режим. При паузе свыше 1 с или неположительном dt шаг пропускается. **Вызов из** lab_ui_tick. |

## ITECH IT6322A · USBTMC

Файл `itech_device.c` · функций 24.

| Функция | Описание |
| --- | --- |
| `static void release(VisaSession *session)` | Освобождает сеанс VISA. **Параметры** `session` — выделенный open_visa объект, допустим частично заполненный. **Результат** закрыты открытые дескрипторы, выгружена DLL, объект освобождён. **Вызов из** itech_disconnect, open_visa. |
| `static bool matching_resource(const char *resource)` | Проверяет идентификаторы USB из строки VISA. **Параметры** `resource` — строка ресурса из viFindRsrc или viFindNext, буфер 256 байт. **Результат** true при совпадении идентификаторов изготовителя и устройства из matching_resource, модель отдельно проверяет read_identity. **Вызов из** open_visa. |
| `static bool open_visa(ItechDevice *device)` | Ищет одно подходящее USB-устройство. **Параметры** `device` — обнулённый объект подключения. **Результат** true при открытии VISA и установке тайм-аута 400 мс. При false причина в message. **Вызов из** itech_connect. |
| `static bool send(VisaSession *session, const char *command)` | Передаёт строку SCPI. **Параметры** `session` — открытая VISA-сессия, `command` — команда из драйвера, 1–98 байт до LF. **Результат** true при передаче всей строки вместе с LF, иначе false. **Вызов из** itech_disable, itech_disconnect, itech_enable, itech_thermal_start, query, write_pair. |
| `static bool query(VisaSession *session, const char *command, char reply[128])` | Запрашивает строку у ITECH. **Параметры** `session` — сеанс от open_visa, `command` — строка запроса SCPI без LF, 1–98 байт, `reply` — выход, массив 128 байт. **Результат** true при ответе 1–126 байт без вложенного NUL и с непустым текстом после снятия хвостовых пробелов. **Вызов из** read_channels, read_flag, read_identity, read_state. |
| `static void abort_session(ItechDevice *device, const char *reason)` | Завершает аварийный сеанс. **Параметры** `device` — объект источника, `reason` — строка причины из проверки связи или уставок. **Результат** попытка отключить управляемый выход, освобождение VISA, fault=true, текст ошибки в message. **Вызов из** itech_apply, itech_connect, itech_disable, itech_enable, itech_thermal_start, itech_thermal_update, itech_tick. |
| `static bool read_flag(VisaSession *session, const char *command, bool *state)` | Разбирает двоичный флаг SCPI. **Параметры** `session` — открытый сеанс, `command` — один из запросов OUTP?, OUTP:SER?, OUTP:PAR?, OUTP:TRAC?, `state` — выход, один bool. **Результат** true при ответе 0 или 1, в state записано логическое значение. Иначе false. **Вызов из** read_state. |
| `static bool read_channels(VisaSession *session, const char *command, double channels[3])` | Читает группу из трёх каналов. **Параметры** `session` — открытый сеанс, `command` — запрос измерений MEAS или уставок APP из таблицы команд, `channels` — выход, три double. **Результат** true при трёх конечных числах через запятую в порядке CH1–CH3. При false массив не использовать. **Вызов из** read_settings, read_state. |
| `static bool read_settings(ItechDevice *device)` | Получает уставки трёх каналов. **Параметры** `device` — источник с сеансом, ответы APP:VOLT? и APP:CURR?. **Результат** true при допустимом ответе. Для CH1/CH2 принимает 0–31,5 В и 0–3,2 А, округляет в мВ и мА. Обновляет признаки нулевых каналов. **Вызов из** read_state, write_pair. |
| `static bool expected_channels(const ItechDevice *device)` | Сопоставляет настройки каналов с режимом. **Параметры** `device` — состояние после read_settings и сохранённая пара вентилятора. **Результат** true при 0 В на CH2 и CH3 в ручном режиме, в ПИД требуется совпадение CH2 и 0 В на CH3. **Вызов из** itech_thermal_start, read_state, write_pair. |
| `static bool read_state(ItechDevice *device, double now)` | Проверяет общий выход, режим, телеметрию и уставки. **Параметры** `device` — источник с сеансом и сохранёнными пределами, `now` — время проверки. **Результат** true при успешном чтении и выполнении активных проверок. Обновляет output, mode, U, I, measured_at, settings_verified. При false вызывающий код прерывает сеанс. **Вызов из** itech_apply, itech_connect, itech_disable, itech_enable, itech_thermal_start, itech_thermal_update, itech_tick. |
| `static bool read_identity(VisaSession *session, char reply[128])` | Запрашивает модель через *IDN?. **Параметры** `session` — открытый сеанс, `reply` — выход, строка 128 байт. **Результат** true при изготовителе ITECH и модели IT6322A, иначе false. **Вызов из** itech_connect. |
| `bool itech_connect(ItechDevice *device, double now)` | Открывает VISA, сверяет модель и читает источник. **Параметры** `device` — объект без сеанса, кнопка «Найти и подключить» или ключ --itech, `now` — время подключения. **Результат** true при подтверждённой модели и состоянии, ready=true. При false текст в message. **Вызов из** draw_itech, main. |
| `void itech_tick(ItechDevice *device, double now)` | Опрашивает подключённый источник. **Параметры** `device` — состояние ITECH, `now` — время кадра, период 0,5 с. **Результат** обновляет измерения и состояние, при отказе вызывает abort_session. **Вызов из** lab_ui_tick. |
| `bool itech_limits_match(const ItechDevice *device, LabLimits limits)` | Проверяет сохранённые пределы CH1. **Параметры** `device` — объект после применения, `limits` — поля формы U max, I max, P max из LabLimits. **Результат** true при точном совпадении всех трёх пределов, иначе false. **Вызов из** draw_itech, itech_apply. |
| `bool itech_can_apply(const ItechDevice *device)` | Проверяет разрешение ручной записи. **Параметры** `device` — готовность и флаги из read_state, armed от программы. **Результат** true при готовности, независимых каналах, CH2 и CH3 на 0 В, отсутствии ПИД и выключенном либо управляемом выходе. **Вызов из** draw_itech, itech_apply, itech_enable, itech_thermal_start, thermal_ready. |
| `static bool write_pair(ItechDevice *device, int channel, int mv, int ma)` | Передаёт APPL и сверяет пару обратным чтением. **Параметры** `device` — подключённый прибор, `channel` — 1 нагреватель или ручная нагрузка, 2 вентилятор, `mv` — 0–30000 мВ из расчёта, `ma` — 0–3000 мА из расчёта. **Результат** true при совпадении обеих величин и проверке остальных каналов, иначе false. **Вызов из** itech_disable, itech_thermal_start, write_heater. |
| `static bool write_heater(ItechDevice *device, LabSetpoint target)` | Записывает уставки CH1. **Параметры** `device` — источник с проверенным состоянием, `target` — LabSetpoint от lab_limit_output в мВ и мА. **Результат** true при подтверждении. При разнонаправленном изменении на включённом выходе сначала записывает минимумы обеих пар. **Вызов из** itech_apply, itech_thermal_update. |
| `void itech_apply(ItechDevice *device, LabLimits limits, double now)` | Применяет уставки ручного режима. **Параметры** `device` — устройство, прошедшее itech_can_apply, `limits` — пять полей CH1 из limits_inputs, `now` — время кнопки «Применить уставки». **Результат** при успехе обновляет limits и settings_verified, при неверном вводе пропускает запись. Изменять пределы можно при выключенном выходе. **Вызов из** draw_itech. |
| `void itech_enable(ItechDevice *device, double now)` | Включает общий выход после подтверждения. **Параметры** `device` — выключенный источник, подтверждённые ненулевые уставки CH1, `now` — время нажатия «Включить выход». **Результат** при успехе armed и output истинны. При отказе подтверждения выполняется abort_session. **Вызов из** draw_itech. |
| `void itech_disable(ItechDevice *device, double now)` | Запрашивает выключение и проверяет ответ. **Параметры** `device` — готовый источник, `now` — время кнопки или останова. **Результат** при подтверждении снимает armed и settings_verified. В ПИД обнуляет напряжение CH2 и CH1 после выключения. При ошибке проверяют fault и панель. **Вызов из** draw_itech, thermal_stop. |
| `bool itech_thermal_start(ItechDevice *device, LabLimits limits, LabSetpoint fan, double now)` | Готовит оба канала и включает общий выход для ПИД. **Параметры** `device` — готовый независимый источник, выход выключен, `limits` — пределы CH1, current от max_current, напряжение принудительно 0, `fan` — из settings_valid, 0–30000 мВ и 1–3000 мА, `now` — время подтверждения. **Результат** true после проверки обеих пар и включения, thermal=true. При false проверить message и состояние выхода. **Вызов из** thermal_start. |
| `bool itech_thermal_update(ItechDevice *device, double voltage, double now)` | Обновляет нагрев по команде регулятора. **Параметры** `device` — активный тепловой сеанс, `voltage` — расчёт thermal_tick от 0 до U max, В, `now` — время обработки. **Результат** true при проверенном состоянии и совпадении либо успешной записи новой пары, false требует останова. **Вызов из** thermal_tick. |
| `void itech_disconnect(ItechDevice *device)` | Закрывает VISA и сбрасывает состояние. **Параметры** `device` — объект сеанса, допускается пустой. **Результат** при armed пытается передать OUTP 0, затем освобождает ресурсы и обнуляет объект. Подтверждение выключения в этой функции отсутствует. **Вызов из** abort_session, draw_itech, main. |

## GW Instek GPD-X303S · COM

Файл `gpd_device.c` · функций 14.

| Функция | Описание |
| --- | --- |
| `static bool send_text(GpdDevice *g, const char *text, char ending)` | Отправляет команду через открытый COM. **Параметры** `g` — дескриптор в g, создан gpd_connect, `text` — строка ASCII из драйвера, 1–22 байта, `ending` — CR для запросов, LF для записи. **Результат** true при записи всех байтов с окончанием, иначе false. **Вызов из** gpd_disable, gpd_disconnect, gpd_enable, query, write_setting. |
| `static void fail(GpdDevice *g, const char *message)` | Обрабатывает отказ GPD. **Параметры** `g` — состояние связи, `message` — текст из места отказа. **Результат** закрывает порт, устанавливает fault и сообщение с указанием проверки панели при возможном включении. **Вызов из** finish_reply, gpd_connect, gpd_disable, gpd_enable, gpd_tick, query, write_setting. |
| `static bool query(GpdDevice *g, GpdRequest request, const char *text, double now)` | Начинает очередной запрос GPD. **Параметры** `g` — открытый порт, `request` — любой запрос GpdRequest кроме GPD_IDLE, `text` — команда запроса из драйвера до 22 байт, `now` — время запуска. **Результат** true при успешной передаче, pending=request и срок 1,5 с. При false вызывается fail. **Вызов из** finish_reply, gpd_connect, gpd_tick. |
| `bool gpd_connect(GpdDevice *g, const char *port, unsigned baud, double now)` | Настраивает COM и отправляет *IDN?. **Параметры** `g` — структура с закрытым портом, `port` — COM и 1–5 цифр из списка источника, отдельный от мультиметра, `baud` — из списка 9600, 57600 или 115200 бод, `now` — время подключения. **Результат** true при запуске запроса. Узнавание модели и состояние ready обрабатываются позже через gpd_tick. **Вызов из** draw_gpd. |
| `static bool supported_identity(const unsigned char *reply)` | Сверяет строку производителя и модель. **Параметры** `reply` — первый ответ GPD_IDENTIFY до 159 байт и NUL. **Результат** true для GW INSTEK с моделью GPD-2303S, GPD-3303S либо GPD-4303S. **Вызов из** finish_reply. |
| `static bool number_reply(const unsigned char *reply, char unit, double max, double *value)` | Разбирает числовое поле GPD. **Параметры** `reply` — ответ до 159 байт и NUL, `unit` — V или A, задано драйвером, `max` — верхний предел разбора 32,5 В или 3,3 А для измерения, 32 В или 3,2 А для уставки, `value` — выход, один double. **Результат** true при конечном числе от 0 до max, единица может отсутствовать. При false значение не использовать. **Вызов из** finish_reply. |
| `static void write_setting(GpdDevice *g, bool voltage, GpdRequest verify, double now)` | Передаёт одну составляющую уставки CH1. **Параметры** `g` — объект с target от gpd_apply, `voltage` — true выбирает U, false выбирает I, `verify` — GPD_VERIFY_FIRST или GPD_VERIFY_SECOND, `now` — время отправки. **Результат** запланирована сверка через 0,08 с, при ошибке fail. **Вызов из** finish_reply, gpd_apply. |
| `static void finish_reply(GpdDevice *g, double now)` | Обрабатывает ответ ожидаемого типа. **Параметры** `g` — тип из pending, один байт STATUS или 1–159 байт строки в reply, `now` — время завершения. **Результат** обновляет состояние и назначает следующий запрос либо вызывает fail. После цикла пауза 0,35 с. **Вызов из** gpd_tick. |
| `void gpd_tick(GpdDevice *g, double now)` | Обслуживает очередь и тайм-ауты GPD. **Параметры** `g` — сеанс или отключённый объект, `now` — время кадра. **Результат** собирает байты, обрабатывает CR, LF или паузу 0,075 с. При истечении срока запроса вызывает fail. **Вызов из** lab_ui_tick. |
| `bool gpd_can_apply(const GpdDevice *g)` | Проверяет разрешение записи CH1. **Параметры** `g` — состояние после подтверждения прибора. **Результат** true при готовом независимом источнике без незавершённых запросов и проверок, выход выключен либо управляется программой. **Вызов из** draw_gpd, gpd_apply, gpd_enable. |
| `void gpd_apply(GpdDevice *g, LabLimits limits, double now)` | Начинает запись ограниченной пары CH1. **Параметры** `g` — готовый GPD, `limits` — пять значений из формы LabLimits, `now` — время кнопки «Применить уставки». **Результат** заполняет target, выбирает порядок, начинает запись. Подтверждение в settings_verified через gpd_tick. При включённом выходе изменение пределов отклоняется. **Вызов из** draw_gpd. |
| `void gpd_enable(GpdDevice *g, double now)` | Включает общий выход GPD. **Параметры** `g` — готовый источник с подтверждёнными уставками и выключенным выходом, `now` — время кнопки включения. **Результат** передаёт OUT1 и ставит verify_on. Через 0,08 с возможен запрос подтверждения. **Вызов из** draw_gpd. |
| `void gpd_disable(GpdDevice *g, double now)` | Запрашивает отключение общего выхода. **Параметры** `g` — открытый порт с подтверждённой моделью, `now` — время отключения. **Результат** передаёт OUT0, снимает проверку включения и уставок, назначает контроль выключения через 0,15 с. **Вызов из** draw_gpd. |
| `void gpd_disconnect(GpdDevice *g)` | Закрывает транспорт GPD. **Параметры** `g` — состояние источника, допускается закрытый порт. **Результат** при armed пытается передать OUT0, закрывает порт и обнуляет объект без ожидания подтверждения. **Вызов из** draw_gpd, fail, main. |

## Запись теплового опыта

Файл `lab_experiment.c` · функций 4.

| Функция | Описание |
| --- | --- |
| `void lab_trace_begin(LabTrace *trace, bool simulated, double now)` | Начинает серию и заменяет предыдущую. **Параметры** `trace` — буфер опыта, `simulated` — true для модели, false для мультиметра или стенда, `now` — начало опыта, для ПИД время первого отсчёта. **Результат** count=0, recording=true, сохранены начало и вид серии. **Вызов из** lab_ui_draw_experiment, thermal_start. |
| `void lab_trace_add(LabTrace *trace, LabTracePoint sample)` | Добавляет точку опыта. **Параметры** `trace` — объект после lab_trace_begin, `sample` — LabTracePoint из lab_ui_tick либо record, поля по таблице. **Результат** в активной серии дописывает одну точку. При попытке записи в полный буфер снимает recording, вне записи ничего не меняет. **Вызов из** lab_ui_tick, record. |
| `LabTracePoint lab_trace_at(const LabTrace *trace, unsigned index)` | Возвращает отсчёт по номеру. **Параметры** `trace` — заполненная серия, `index` — 0 ≤ index < trace->count, максимум 4095, цикл trace_plot. **Результат** копия одной структуры LabTracePoint. Границы обязан проверить вызывающий код. **Вызов из** trace_plot. |
| `bool lab_trace_export(const LabTrace *trace, const char *path)` | Создаёт тепловой CSV. **Параметры** `trace` — серия, в GUI от 1 до 4096 точек, запись остановлена, `path` — новое имя в поле графиков, UTF-8, до 259 единиц UTF-16 после преобразования. **Результат** true при записи и закрытии, false при ошибке, возможен неполный файл. Существующий файл сохраняется. **Вызов из** lab_ui_draw_experiment. |

## Регулятор температуры на стенде

Файл `thermal_control.c` · функций 7.

| Функция | Описание |
| --- | --- |
| `static bool temperature_available(const AkipDevice *meter, double now)` | Проверяет наличие температуры. **Параметры** `meter` — состояние активного опроса TC или RTD с известной единицей, для RTD обязательно сопротивление, `now` — время проверки. **Результат** true при числовой конечной температуре без тайм-аутов возрастом до 1,5 с включительно. **Вызов из** thermal_ready, thermal_tick. |
| `static bool settings_valid(const ThermalSettings *settings, LabSetpoint *fan)` | Проверяет настройки опыта и вычисляет пару для CH2. **Параметры** `settings` — ThermalSettings из формы, правила в таблице параметров, `fan` — выход, одна пара LabSetpoint. **Результат** true при допустимых параметрах и ненулевой паре нагревателя на максимуме после ограничения. При нуле вентилятора формирует 0 мВ и 1 мА. **Вызов из** thermal_ready, thermal_start. |
| `bool thermal_ready(const ThermalSettings *settings, const AkipDevice *meter, const ItechDevice *source, double now)` | Проверяет готовность к пуску. **Параметры** `settings` — настройки из draw_thermal_pid, `meter` — опрос до 0,5 с и свежая температура ниже порога, `source` — ручная запись разрешена, выход выключен, данные моложе 2 с, `now` — часы приложения. **Результат** true при одновременном выполнении условий и settings_valid. Состояния двух флажков перед пуском проверяет интерфейс. **Вызов из** draw_thermal_pid, thermal_start. |
| `static void record(LabTrace *trace, const ThermalRun *run, const AkipDevice *meter, const ItechDevice *source)` | Фиксирует показания стенда. **Параметры** `trace` — активная серия, `run` — копия параметров запущенного опыта, `meter` — последняя температура и возможное RTD, `source` — последние измерения CH1 и CH2. **Результат** новый LabTracePoint с временем мультиметра, целью и признаком has_source. **Вызов из** thermal_start, thermal_tick. |
| `bool thermal_start(ThermalRun *run, const ThermalSettings *settings, const AkipDevice *meter, ItechDevice *source, LabTrace *trace, double now)` | Запускает тепловой опыт после подтверждения. **Параметры** `run` — объект с running=false, `settings` — настройки из формы ПИД, `meter` — мультиметр, прошедший thermal_ready, `source` — готовый IT6322A, `trace` — буфер с recording=false, `now` — время пуска. **Результат** true при подтверждённом включении. Сохраняет копию параметров, срок, режим, счётчики и первую точку. При false опыт не запущен. **Вызов из** draw_thermal_pid. |
| `void thermal_stop(ThermalRun *run, ItechDevice *source, LabTrace *trace, double now, const char *reason)` | Завершает активный опыт. **Параметры** `run` — состояние thermal_start, `source` — управляемый источник, `trace` — буфер опыта, `now` — время останова, `reason` — постоянная строка причины, должна жить до сброса message. **Результат** снимает running и recording, сохраняет причину и при доступном управлении вызывает itech_disable. Повторный останов бездействует. **Вызов из** draw_meter, instrument_ui_draw, main, thermal_tick. |
| `void thermal_tick(ThermalRun *run, const AkipDevice *meter, ItechDevice *source, LabTrace *trace, double now)` | Проверяет условия останова и выполняет ПИД на новом отсчёте. **Параметры** `run` — активный ThermalRun или остановленный объект, `meter` — последнее состояние опроса, `source` — источник ПИД с телеметрией, `trace` — активная серия до 4096 точек, `now` — время кадра. **Результат** обновляет интеграл, время и отсчёт, передаёт ограниченное напряжение. При нарушении проверок вызывает thermal_stop. **Вызов из** lab_ui_tick. |

## Окно стенда и мультиметр

Файл `instrument_ui.c` · функций 15.

| Функция | Описание |
| --- | --- |
| `static void refresh_ports(InstrumentState *s)` | Обновляет список USB и COM. **Параметры** `s` — состояние окна, инициализация либо кнопка обновления. **Результат** заполняет массивы и port_count. Предлагает единственный CP210x как порт мультиметра без открытия. **Вызов из** instrument_ui_draw, instrument_ui_init. |
| `void instrument_ui_style(void)` | Настраивает оформление окна. **Параметры** отсутствуют. **Результат** в текущем контексте ImGui заданы отступы, цвета и скругления. **Вызов из** main. |
| `void instrument_ui_init(InstrumentState *s)` | Инициализирует единственное состояние программы. **Параметры** `s` — новая память InstrumentState без открытых сеансов. **Результат** подготовлены приборы, пути CSV, список COM, модель и начальные поля. **Вызов из** main. |
| `bool instrument_ui_card(const char *id)` | Открывает карточку ImGui с автоматической высотой. **Параметры** `id` — непустая строка из кода, уникальная среди соседних карточек. **Результат** true при видимой области. В обоих случаях требуется igEndChild. **Вызов из** draw_gpd, draw_itech, draw_meter, instrument_ui_draw, lab_ui_draw_experiment, lab_ui_draw_source. |
| `void instrument_ui_port_picker(const InstrumentState *s, const char *id, char port[16], const char *exclude)` | Показывает выпадающий список COM. **Параметры** `s` — список от refresh_ports, `id` — константа ID от окна, `port` — ввод и выход, 16 байт, пустая строка или имя из списка, `exclude` — NULL либо имя занятого другим прибором порта. **Результат** выбранное имя в port с NUL, исключённый порт недоступен. **Вызов из** draw_gpd, draw_meter. |
| `static void finish_poll_test(InstrumentState *s)` | Завершает тест частоты. **Параметры** `s` — активный PollTest в состоянии окна. **Результат** восстанавливает шаг, выключает опрос, снимает active. **Вызов из** draw_meter, instrument_ui_tick. |
| `static void start_poll_stage(InstrumentState *s, double now)` | Начинает этап измерения шага. **Параметры** `s` — PollTest со stage 0–5, начат кнопкой проверки, `now` — время начала этапа. **Результат** сохранены исходные счётчики, шаг и момент следующего запроса. **Вызов из** draw_meter, instrument_ui_tick. |
| `void instrument_ui_tick(InstrumentState *s, double now)` | Обрабатывает результаты проверки частоты и обновляет стенд. **Параметры** `s` — состояние от instrument_ui_init, `now` — время кадра. **Результат** переходит к следующему шагу либо выводит минимальный средний период в с и его обратную величину в Гц. Вызывает lab_ui_tick. **Вызов из** main. |
| `static AkipSample sample_at(const AkipDevice *d, size_t index)` | Читает элемент кольцевой истории по логическому индексу. **Параметры** `d` — история мультиметра, `index` — 0 ≤ index < history_count, максимум 1023, цикл отрисовки. **Результат** копия AkipSample с временем, величиной и признаком достоверности. **Вызов из** measurement_history. |
| `static void copy_diagnostics(const InstrumentState *s)` | Переносит диагностику в буфер обмена. **Параметры** `s` — состояние выбранного порта, счётчики и журнал, кнопка «Копировать журнал». **Результат** текст диагностики в системном буфере обмена. **Вызов из** draw_meter. |
| `static void measurement_history(AkipDevice *d)` | Рисует скользящий график мультиметра. **Параметры** `d` — 0–1024 точки текущей функции прибора. **Результат** окно последних 30 с с разрывами. Кнопка очистки вызывает akip_device_clear_history. **Вызов из** draw_meter. |
| `static bool begin_instrument_view(const char *title)` | Открывает основное окно ImGui в пределах рабочей области. **Параметры** `title` — заголовок из кода, обычный режим или сравнение. **Результат** true, если нужно рисовать содержимое, при любом результате нужен igEnd. **Вызов из** instrument_ui_draw, instrument_ui_draw_comparison. |
| `void instrument_ui_draw_comparison(AkipDevice *d, const char *port, double now)` | Показывает одно крупное показание и кнопку Retry. **Параметры** `d` — состояние измерителя, `port` — COM1–COM65535 из --compare-display, `now` — время кадра. **Результат** отображает последнее актуальное число и единицу, по Retry повторяет подключение или старт. **Вызов из** main. |
| `static void draw_meter(InstrumentState *s, double now)` | Обрабатывает вкладку «Мультиметр». **Параметры** `s` — состояние прибора, порты и настройки из InstrumentState, `now` — время кадра. **Результат** обновляет элементы управления, показание, график, экспорт и диагностику, исполняет нажатые команды. **Вызов из** instrument_ui_draw. |
| `void instrument_ui_draw(InstrumentState *s, double now)` | Рисует заголовок, общий останов и выбранную вкладку. **Параметры** `s` — состояние основного окна, `now` — время кадра. **Результат** кнопки и поля активной вкладки вызывают соответствующие обработчики. **Вызов из** main. |

## Интерфейс источника и теплового опыта

Файл `lab_ui.c` · функций 12.

| Функция | Описание |
| --- | --- |
| `static void limits_inputs(LabLimits *limits, bool lock_limits)` | Читает пять полей источника. **Параметры** `limits` — ввод и выход, LabLimits ручного режима или модели, `lock_limits` — true блокирует три предела при активном выходе или проверке, false разрешает ввод. **Результат** изменяет значения формы. Проверку и ограничение выполняет lab_limit_output. **Вызов из** draw_gpd, draw_itech, draw_passive_experiment. |
| `static void draw_gpd(InstrumentState *s, double now)` | Показывает COM-источник и управление CH1. **Параметры** `s` — состояние вкладки с GpdDevice, `now` — время кадра. **Результат** обрабатывает выбор порта, скорости и ручные команды GPD. **Вызов из** lab_ui_draw_source. |
| `static void draw_itech(InstrumentState *s, double now)` | Показывает источник VISA и управление CH1. **Параметры** `s` — состояние вкладки с ItechDevice, `now` — время кадра. **Результат** отображает связь, измерения и уставки. При ПИД показывает каналы и блокирует ручную запись. **Вызов из** lab_ui_draw_source. |
| `static void source_plot(const InstrumentState *s, double now, bool current)` | Строит временной график канала CH1. **Параметры** `s` — история 0–128 точек, `now` — правый край в секундах, `current` — true для тока, false для напряжения. **Результат** график последних 30 с с цветом CV или CC и разрывами при промежутке свыше 2 с. **Вызов из** lab_ui_draw_source. |
| `void lab_ui_draw_source(InstrumentState *s, double now)` | Выбирает драйвер и графики вкладки «Источник». **Параметры** `s` — тип 0 для IT6322A или 1 для GPD из списка, `now` — время кадра. **Результат** вызывает draw_itech либо draw_gpd и отображает накопленную историю CH1. **Вызов из** instrument_ui_draw. |
| `static void remember_source(InstrumentState *s)` | Сохраняет свежее показание CH1. **Параметры** `s` — измерения выбранного готового источника, обновляемые драйвером. **Результат** новая временная метка попадает в кольцо на 128 значений, повтор пропускается. **Вызов из** lab_ui_tick. |
| `void lab_ui_tick(InstrumentState *s, double now)` | Обновляет физические приборы, модель и запись. **Параметры** `s` — драйверы и состояние выбранного режима, `now` — время кадра. **Результат** при активном ПИД проверяет регулятор и ITECH, иначе опрашивает источники и обновляет модель и выбранную запись. **Вызов из** instrument_ui_tick. |
| `static void trace_plot(const LabTrace *trace, const char *label, bool resistance)` | Рисует историю опыта. **Параметры** `trace` — серия 0–4096 точек, `label` — подпись оси из кода, `resistance` — false для T, true для сопротивления. **Результат** график всей серии. Недостающие значения сопротивления пропускаются. **Вызов из** lab_ui_draw_experiment. |
| `static bool thermal_input(const char *label, double *value)` | Редактирует одно число в форме ПИД. **Параметры** `label` — подпись из draw_thermal_pid, `value` — поле double в ThermalSettings, единицы и ограничения по таблице. **Результат** true при изменении поля, новое значение в value. Допустимость проверяет settings_valid. **Вызов из** draw_thermal_pid. |
| `static void draw_thermal_pid(InstrumentState *s, double now)` | Отображает форму ПИД, подтверждение и состояние реального опыта. **Параметры** `s` — настройки, два подтверждения и данные обоих приборов, `now` — время кадра. **Результат** изменения сбрасывают подтверждения. При явном подтверждении и готовности вызывает thermal_start. **Вызов из** lab_ui_draw_experiment. |
| `static void draw_passive_experiment(InstrumentState *s, bool real_trace)` | Настраивает модель или запись датчика. **Параметры** `s` — поля вкладки опыта, `real_trace` — true для записи мультиметра, false для модели. **Результат** изменяет параметры формы без записи команд источнику. **Вызов из** lab_ui_draw_experiment. |
| `void lab_ui_draw_experiment(InstrumentState *s, double now)` | Управляет тепловой вкладкой. **Параметры** `s` — режим 0 модель, 1 запись датчика, 2 ПИД на стенде и буфер опыта, `now` — время кадра. **Результат** вызывает нужную форму, разрешает запись и экспорт CSV, отображает T(t) и RT(t). **Вызов из** instrument_ui_draw. |
