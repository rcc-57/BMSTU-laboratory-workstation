# Конструктор UI для лабораторных работ (`lab_ui.h`) — Подробное руководство

**`lab_ui.h` / `lab_ui.c`** — это лёгкий декларативный конструктор графического интерфейса на чистом языке **C** (Windows Win32 GDI + Common Controls) без внешних зависимостей, созданный специально для лабораторных работ с модулем **L-Card E-502**.

Он позволяет **без знания Win32 API и без ручного расчёта координат в пикселях** за 50–120 строк кода собрать полноценное оконное приложение с графиками, таблицами, экспортом в Excel, карточками измерений и панелью подключения к E-502.

---

## 1. Как устроено окно конструктора

Все элементы автоматически располагаются по 5 адаптивным зонам (при изменении размера окна всё плавно пересчитывается):

```text
+---------------------------------------------------------------------------------+
| [E-502: v] [Обновить] [Подключить] [LED]  (*) USB / ИМИТАТОР    [Тема: Светлая] |  <- 1. Верхняя панель E-502
+----------------------+----------------------------------------------------------+
|  ЛЕВАЯ ПАНЕЛЬ        | [ Карточка 1 ] [ Карточка 2 ] [ Карточка 3 ] [ Карт. 4 ] |  <- 2. Карточки показателей (KPI)
|  УПРАВЛЕНИЯ          +----------------------------------------------------------+
|  (с прокруткой)      | [Вкладка 1] [Вкладка 2] [Вкладка 3]                      |  <- 3. Вкладки
|                      | +------------------------------------------------------+ |
|  [Секция]            | |  График 1 (осциллограмма / спектр / АЧХ / XY)        | |     Автоматическая раскладка
|  Число:   [ 1000.0 ] | |  (двойная буферизация, сетка, легенда, оси)          | |     1..3 графиков и/или таблиц
|  Список:  [ +/-5 В ] | +------------------------------------------------------+ |     по весам (layout_weight)
|  [x] Флажок          | |  График 2  или  Таблица результатов (ListView)       | |
|  [  Главная кнопка ] | +------------------------------------------------------+ |
|  [ Старт ] [ Стоп  ] +----------------------------------------------------------+
|                      | [15:20:01] Журнал событий (с временными метками)         |  <- 4. Журнал (скрываем)
+----------------------+----------------------------------------------------------+
| Готово | Подключён E502 | 16-бит АЦП | Fs = 1000 Гц | Блок = 256 кадров         |  <- 5. Строка состояния
+---------------------------------------------------------------------------------+
```

### Главные особенности конструктора
- **Полная поддержка UTF-8 и кириллицы** (внутри используется преобразование UTF-8 → UTF-16 и Wide Win32 API).
- **Две темы оформления:** светлая лабораторная (`LABUI_THEME_LIGHT` — идеально для скриншотов в отчёт) и тёмная (`LABUI_THEME_DARK`), с кнопкой переключения прямо в шапке окна.
- **Плавные графики без мерцания** (двойная буферизация GDI): осциллограммы реального времени, столбчатые спектры, АЧХ/ФЧХ и любые XY-графики с до 6 кривыми на одном поле.
- **Прямой экспорт таблиц в Excel (`.csv`)** с UTF-8 BOM и разделителем `;` — русские заголовки открываются в Excel одним двойным кликом без кракозябр.
- **Десятичная запятая и точка:** `LabUI_GetNumber()` одинаково понимает `0.5` и `0,5`.

---

## 2. Быстрый старт: свой UI за 5 шагов

### Шаг 1. Скопируйте готовый шаблон
Возьмите минимальный рабочий шаблон `example/ex08_ui_template.c` и скопируйте его, например, в `example/my_lab_ui.c`.

### Шаг 2. Объявите идентификаторы элементов (`enum`)
Каждому элементу, к которому вы будете обращаться (читать значение, обновлять карточку, рисовать график, добавлять строки в таблицу), назначьте свой положительный `int`-идентификатор:
```c
enum {
    ID_FREQ = 1, ID_BLOCK, ID_RANGE,
    ID_BTN_MEASURE, ID_BTN_EXPORT,
    ID_METRIC_U0, ID_METRIC_RES,
    ID_PLOT_OSC, ID_TABLE_DATA
};
```

### Шаг 3. Соберите окно декларативно в `main()`
```c
E502_StandDevice dev;
E502_StandInitStruct(&dev);

LabUI *ui = LabUI_Create("Лабораторная работа №2", 1240, 800);
LabUI_EnableDeviceBar(ui, &dev, NULL, NULL);

LabUI_AddSection(ui, "Параметры опыта");
LabUI_AddNumber(ui, ID_FREQ,  "Частота, Гц:",  1000.0, 1);
LabUI_AddNumber(ui, ID_BLOCK, "Длина блока:",   256.0, 0);
LabUI_AddButton(ui, ID_BTN_MEASURE, "Выполнить замер", LABUI_BTN_PRIMARY, on_measure, &dev);

LabUI_AddMetric(ui, ID_METRIC_U0,  "Канал CH0",  "---", LABUI_COLOR_BLUE);
LabUI_AddMetric(ui, ID_METRIC_RES, "Результат",  "---", LABUI_COLOR_GREEN);

int tab = LabUI_AddTab(ui, "График и таблица");
LabUI_AddPlot(ui, tab, ID_PLOT_OSC, "Сигнал CH0", "Время, с", "Напряжение, В", 2);
static const char *cols[] = { "№", "Uтек, В", "СКЗ, В" };
static const int   wids[] = { 60,  140,       140      };
LabUI_AddTable(ui, tab, ID_TABLE_DATA, cols, wids, 3, 1);

LabUI_AutoConnectDevice(ui, false);
LabUI_Run(ui);
LabUI_Destroy(ui);
E502_StandDisconnect(&dev);
```

### Шаг 4. Напишите обработчик кнопки `on_measure`
```c
static void on_measure(LabUI *ui, int ctrl_id, void *ctx) {
    (void)ctrl_id;
    E502_StandDevice *dev = (E502_StandDevice*)ctx;
    double fs = LabUI_GetNumber(ui, ID_FREQ, 1000.0);
    uint32_t n = (uint32_t)LabUI_GetNumber(ui, ID_BLOCK, 256.0);
    ...
    LabUI_PlotSetWaveform(ui, ID_PLOT_OSC, 0, "CH0", volts, info.frames_read, info.sample_rate_hz, LABUI_COLOR_BLUE);
    LabUI_SetMetricf(ui, ID_METRIC_U0, "%+.4f В", info.current_volts[0]);
    LabUI_Logf(ui, "Замер выполнен (fs=%.1f Гц, N=%u).", fs, n);
}
```

### Шаг 5. Скомпилируйте `.exe` одной командой
```bat
gcc -Wall -Wextra -O2 -Ilibs example/my_lab_ui.c libs/lab_ui.c libs/e502_ctrl.c libs/e502_sim.c -lgdi32 -lcomctl32 -lcomdlg32 -lshell32 -lm -mwindows -o bin/my_lab_ui.exe
```
*(Если используете функции расчёта из `lab_electrode.h`, добавьте в список исходников `libs/lab_electrode.c`.)*

---

## 3. Полный справочник API (`lab_ui.h`)

### 3.1. Окно, тема и панель подключения E-502

| Функция | Назначение | Аргументы и допустимые значения |
|---|---|---|
| `LabUI_Create(title, w, h)` | Создать главное окно | `title`: строка UTF-8; `w, h`: размеры в пикселях (`0` → 1240×800; мин. 920×600). |
| `LabUI_SetTheme(ui, theme)` | Сменить тему оформления | `theme`: `LABUI_THEME_LIGHT` (0) или `LABUI_THEME_DARK` (1). |
| `LabUI_EnableDeviceBar(ui, dev, cb, ud)` | Включить верхнюю панель E-502 | `dev`: указатель на `E502_StandDevice`; `cb`: `void (*)(LabUI*, bool connected, bool is_sim, void*)` или `NULL`. |
| `LabUI_AutoConnectDevice(ui, prefer_sim)` | Автоподключение при старте | `prefer_sim`: `false` — сначала искать реальный USB E-502, при отсутствии открыть имитатор; `true` — сразу имитатор. |
| `LabUI_Run(ui)` | Запустить цикл событий окна | Блокирует выполнение до закрытия окна пользователем. |
| `LabUI_Destroy(ui)` | Освободить память и GDI | Безопасно принимает `NULL`. |

---

### 3.2. Виджеты левой панели управления

Все элементы добавляются сверху вниз в том порядке, в котором вы вызвали функции. Если элементов больше высоты окна, автоматически включается прокрутка (скроллбар и колесо мыши).

| Функция | Что создаёт | Особенности |
|---|---|---|
| `LabUI_AddSection(ui, title)` | Заголовок группы (жирный) | Визуально разделяет блоки настроек. |
| `LabUI_AddLabel(ui, id, text)` | Текстовая подсказка | Можно обновлять через `LabUI_SetText(ui, id, ...)`; `id = 0` если статична. |
| `LabUI_AddNumber(ui, id, label, def, dec)` | Поле ввода числа | `dec`: знаков после запятой (`0..6`). Чтение: `LabUI_GetNumber(ui, id, fallback)`. |
| `LabUI_AddText(ui, id, label, def)` | Однострочное текстовое поле | Чтение: `LabUI_GetText(ui, id, buf, sizeof(buf))`. |
| `LabUI_AddCombo(ui, id, label, items, n, def, cb, ud)` | Выпадающий список | `def`: начальный индекс (`0..n-1`). Чтение: `LabUI_GetCombo(ui, id)`. |
| `LabUI_AddCheck(ui, id, label, checked, cb, ud)` | Флажок (CheckBox) | Чтение: `LabUI_GetCheck(ui, id)`. |
| `LabUI_AddButton(ui, id, label, style, cb, ud)` | Кнопка на всю ширину | `style`: `LABUI_BTN_NORMAL`, `PRIMARY`, `SUCCESS`, `DANGER`. |
| `LabUI_AddButtonPair(ui, id1, ..., id2, ...)` | Две кнопки в один ряд | Удобно для пар «Старт / Стоп», «Экспорт / Очистить». |

**Чтение и изменение состояния контролов:**
- `LabUI_GetNumber(ui, id, default_val)` / `LabUI_SetNumber(ui, id, val, decimals)`
- `LabUI_GetText(ui, id, buf, size)` / `LabUI_SetText(ui, id, text)`
- `LabUI_GetCombo(ui, id)` / `LabUI_SetCombo(ui, id, index)`
- `LabUI_GetCheck(ui, id)` / `LabUI_SetCheck(ui, id, checked)`
- `LabUI_SetEnabled(ui, id, enabled)` — заблокировать/разблокировать кнопку или поле.

---

### 3.3. Карточки показателей (KPI)

Располагаются горизонтальным рядом над вкладками (рекомендуется 3–6 карточек):
- `LabUI_AddMetric(ui, id, title, initial_val, accent_color)` — создать карточку с цветной верхней полоской.
- `LabUI_SetMetric(ui, id, text)` / `LabUI_SetMetricf(ui, id, "%.2f кОм", val)` — мгновенно обновить значение.

**Готовая палитра цветов (`accent_color` и цвет кривых на графике):**
- `LABUI_COLOR_BLUE` — синий
- `LABUI_COLOR_RED` — красный
- `LABUI_COLOR_GREEN` — зелёный
- `LABUI_COLOR_ORANGE` — оранжевый
- `LABUI_COLOR_PURPLE` — фиолетовый
- `LABUI_COLOR_TEAL` — бирюзовый
- `LABUI_COLOR_GRAY` — серый
- `LABUI_COLOR_DARK` — графитовый

*(Можно передавать и любой собственный цвет в формате Win32 `RGB(r, g, b)`.)*

---

### 3.4. Вкладки и графики

- `int tab = LabUI_AddTab(ui, "Название вкладки");` — создать вкладку (до `LABUI_MAX_TABS = 8`). Если вкладка одна, заголовок вкладок скрывается и всё пространство отдаётся содержимому.
- `LabUI_SelectTab(ui, tab);` — программно переключить вкладку (например, при нажатии кнопки «Построить спектр»).
- `LabUI_AddPlot(ui, tab, plot_id, title, x_label, y_label, weight);` — добавить график на вкладку.
  - Параметр `weight` (`1..4`) задаёт пропорцию высоты, если на одной вкладке несколько виджетов (например, график с `weight = 2` и таблица с `weight = 1` займут 2/3 и 1/3 высоты).

**Заполнение и настройка графика:**
- `LabUI_PlotSetWaveform(ui, plot_id, series_idx, name, volts, frames, fs, color)` — осциллограмма $y(t)$ с автоматической осью времени $t_i = i / f_s$.
- `LabUI_PlotSetSeries(ui, plot_id, series_idx, name, xs, ys, count, color, style)` — произвольная кривая (до `6` кривых на одном графике, `series_idx = 0..5`):
  - `LABUI_SERIES_LINE` — непрерывная ломаная линия (осциллограмма);
  - `LABUI_SERIES_LINE_POINTS` — линия с круглыми маркерами в узлах (АЧХ, ФЧХ, зависимости $R_e(S)$);
  - `LABUI_SERIES_BARS` — вертикальные столбцы от нуля (спектр шума, гистограмма).
- `LabUI_PlotClear(ui, plot_id)` — очистить все серии на графике.
- `LabUI_PlotSetYLimits(ui, plot_id, auto_y, y_min, y_max)` — ручной масштаб Y (`auto_y = false`) или автомасштаб (`auto_y = true`).
- `LabUI_PlotSetXLimits(ui, plot_id, auto_x, x_min, x_max)` — ручной масштаб X (например, `0..250 Гц` для спектра) или автомасштаб.
- `LabUI_PlotSetLabels(ui, plot_id, title, x_label, y_label)` — динамически поменять подписи осей/заголовок.

---

### 3.5. Таблицы и экспорт в Excel (`.csv`)

- `LabUI_AddTable(ui, tab, table_id, col_headers, col_widths, col_count, weight)` — создать таблицу (до 16 колонок).
- `LabUI_TableAddRow(ui, table_id, cells, cell_count)` — добавить строку и автоматически прокрутить к ней.
- `LabUI_TableClear(ui, table_id)` — очистить все строки.
- `LabUI_TableRowCount(ui, table_id)` — узнать текущее число строк.
- `LabUI_SaveCsvDialog(ui, "results.csv", path_buf, sizeof(path_buf))` — открыть стандартный диалог сохранения Windows.
- `LabUI_TableExportCsv(ui, table_id, path)` — сохранить таблицу в CSV (UTF-8 с BOM, разделитель `;` — открывается в Excel напрямую с корректной кириллицей).

---

### 3.6. Журнал, строка состояния, таймер и диалоги

- `LabUI_ShowLogPanel(ui, bool show)` — показать/скрыть нижнюю панель журнала (по умолчанию показана).
- `LabUI_Logf(ui, fmt, ...)` / `LabUI_LogClear(ui)` — запись в журнал с меткой `[ЧЧ:ММ:СС]`.
- `LabUI_SetStatusf(ui, fmt, ...)` — обновить текст нижней строки состояния.
- `LabUI_SetTimer(ui, interval_ms, cb, ud)` — запустить периодический опрос (`interval_ms > 0`, например `100` мс) или остановить (`interval_ms = 0`).
- `LabUI_MsgInfo(ui, title, msg)` / `LabUI_MsgError(ui, title, msg)` / `LabUI_MsgConfirm(ui, title, question)` — стандартные диалоговые окна Windows.

---

## 4. Готовые рецепты типовых лабораторных задач

### Рецепт А: Два графика друг под другом (АЧХ + ФЧХ)
```c
int tab = LabUI_AddTab(ui, "АЧХ и ФЧХ");
LabUI_AddPlot(ui, tab, ID_PLOT_AFC, "АЧХ |K(f)|", "Частота, Гц", "|K(f)|", 1);
LabUI_AddPlot(ui, tab, ID_PLOT_PFC, "ФЧХ phi(f)", "Частота, Гц", "Фаза, град", 1);

/* Заполнение точками с маркерами: */
LabUI_PlotSetSeries(ui, ID_PLOT_AFC, 0, "|K(f)|", freqs, gains,  n, LABUI_COLOR_BLUE, LABUI_SERIES_LINE_POINTS);
LabUI_PlotSetSeries(ui, ID_PLOT_PFC, 0, "phi(f)", freqs, phases, n, LABUI_COLOR_RED,  LABUI_SERIES_LINE_POINTS);
```

### Рецепт Б: Спектр шума (столбчатый график 0..250 Гц)
```c
double freqs[513], amp_v[513];
uint32_t bins = Lab_ComputeSpectrum(samples, n, fs, freqs, amp_v, NULL, 513);
LabUI_PlotSetXLimits(ui, ID_PLOT_SPEC, false, 0.0, 250.0);
LabUI_PlotSetSeries(ui, ID_PLOT_SPEC, 0, "Спектр (В СКЗ)",
                    freqs + 1, amp_v + 1, bins - 1, LABUI_COLOR_PURPLE, LABUI_SERIES_BARS);
```

### Рецепт В: Непрерывный осциллограф реального времени
```c
static void on_tick(LabUI *ui, void *ctx) {
    /* считываем блок через E502_StandReadBlock и вызываем LabUI_PlotSetWaveform(...) */
}
static void on_start(LabUI *ui, int id, void *ctx) { (void)id; LabUI_SetTimer(ui, 100, on_tick, ctx); }
static void on_stop (LabUI *ui, int id, void *ctx) { (void)id; (void)ctx; LabUI_SetTimer(ui, 0, NULL, NULL); }
```

### Рецепт Г: Готовые примеры в проекте
- **`example/ex08_ui_template.c`** — чистый шаблон на ~120 строк: лучше всего брать за основу для новой лабы.
- **`example/ex07_lab_ui_electrodes.c`** — полномасштабный пример лабораторной работы «Исследование электродов I рода» со всеми 4 вкладками, осциллографом, спектром, АЧХ/ФЧХ, расчётом $R_e/C_e$ и таблицами.
