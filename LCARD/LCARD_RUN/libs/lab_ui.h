/**
 * @file lab_ui.h
 * @brief Декларативный конструктор графического интерфейса (UI) для лабораторных работ
 *        с модулем L-Card E-502 (Windows Win32 GDI + Common Controls, чистый C).
 *
 * Позволяет без знания Win32 API за 40–100 строк чистого C создать полноценное
 * оконное приложение под любую лабораторную работу:
 *  - встроенная верхняя панель подключения к L-Card E-502 (USB / Имитатор, LED, статус);
 *  - левая панель управления с автоматической вёрсткой (секции, числа, списки, флажки, кнопки);
 *  - верхний ряд карточек показателей (KPI-метрики: Uвых, Re, Ce, СКЗ, размер блока и др.);
 *  - вкладки с графиками (осциллограмма, спектр, АЧХ/ФЧХ, XY-кривые с сеткой и легендой)
 *    и таблицами (с прямым экспортом в CSV с UTF-8 BOM для Excel);
 *  - встроенный журнал событий, строка состояния, таймер реального времени и диалоги.
 *
 * ============================================================================
 * ПОДКЛЮЧАЕМЫЕ БИБЛИОТЕКИ И СБОРКА (GCC / MinGW-w64 / MSYS2)
 * ============================================================================
 *  Исходники:
 *    libs/lab_ui.c libs/e502_ctrl.c libs/e502_sim.c [libs/lab_electrode.c]
 *  Системные библиотеки Windows (флаги линковщика):
 *    -lgdi32 -lcomctl32 -lcomdlg32 -lshell32 -lm -mwindows
 *  Команда компиляции своей лабораторной работы:
 *    gcc -Wall -Wextra -O2 -Ilibs my_lab.c libs/lab_ui.c libs/e502_ctrl.c libs/e502_sim.c \
 *        -lgdi32 -lcomctl32 -lcomdlg32 -lshell32 -lm -mwindows -o bin/my_lab.exe
 *
 * ============================================================================
 * БЫСТРЫЙ ПРИМЕР (минимальное приложение за 30 строк)
 * ============================================================================
 * @code
 *   #include "lab_ui.h"
 *
 *   enum { ID_FS = 1, ID_BTN_READ, ID_M_U0, ID_PLOT_OSC };
 *   static E502_StandDevice g_dev;
 *
 *   static void on_read(LabUI *ui, int id, void *ctx) {
 *       (void)id; (void)ctx;
 *       if (!g_dev.is_connected) { LabUI_MsgError(ui, "Сначала подключите E-502!"); return; }
 *       double buf[256]; E502_BlockInfo info;
 *       if (E502_StandReadBlock(&g_dev, buf, 256, 256, 1000, &info) == X502_ERR_OK) {
 *           LabUI_SetMetricf(ui, ID_M_U0, "%+.4f В", info.current_volts[0]);
 *           LabUI_PlotSetWaveform(ui, ID_PLOT_OSC, 0, "CH0", buf, info.frames_read,
 *                                 info.sample_rate_hz, LABUI_COLOR_BLUE);
 *       }
 *   }
 *
 *   int main(void) {
 *       E502_StandInitStruct(&g_dev);
 *       LabUI *ui = LabUI_Create("Моя лабораторная работа", 1180, 760);
 *       LabUI_EnableDeviceBar(ui, &g_dev, NULL, NULL);
 *       LabUI_AddSection(ui, "Параметры сбора");
 *       LabUI_AddNumber(ui, ID_FS, "Частота, Гц", 1000.0, 1);
 *       LabUI_AddButton(ui, ID_BTN_READ, "Считать блок", LABUI_BTN_PRIMARY, on_read, NULL);
 *       LabUI_AddMetric(ui, ID_M_U0, "Канал CH0", "---", LABUI_COLOR_BLUE);
 *       int tab = LabUI_AddTab(ui, "Осциллограф");
 *       LabUI_AddPlot(ui, tab, ID_PLOT_OSC, "Сигнал CH0", "Время, с", "Напряжение, В", 1);
 *       LabUI_Run(ui);
 *       LabUI_Destroy(ui);
 *       E502_StandDisconnect(&g_dev);
 *       return 0;
 *   }
 * @endcode
 */

#ifndef LAB_UI_H
#define LAB_UI_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "e502_ctrl.h"
#include "e502_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Непрозрачный контекст окна конструктора UI */
typedef struct LabUI LabUI;

/* ============================================================================
 * Константы ограничений и палитра цветов (формат 0x00BBGGRR, совместим с Win32 COLORREF)
 * ============================================================================ */

#define LABUI_MAX_TABS          8U
#define LABUI_MAX_SERIES        6U
#define LABUI_MAX_TABLE_COLS    16U

/** Готовая контрастная палитра для кривых, кнопок и карточек (формат 0x00BBGGRR) */
#define LABUI_COLOR_BLUE        0x00D8661AU  /**< Инженерный синий (#1A66D8) */
#define LABUI_COLOR_RED         0x003333D9U  /**< Контрастный красный (#D93333) */
#define LABUI_COLOR_GREEN       0x004B9619U  /**< Изумрудный зелёный (#19964B) */
#define LABUI_COLOR_ORANGE      0x00107CE8U  /**< Янтарный оранжевый (#E87C10) */
#define LABUI_COLOR_PURPLE      0x00B83E7CU  /**< Фиолетовый (#7C3EB8) */
#define LABUI_COLOR_TEAL        0x00968A0EU  /**< Бирюзовый (#0E8A96) */
#define LABUI_COLOR_GRAY        0x006E665FU  /**< Нейтральный серый (#5F666E) */
#define LABUI_COLOR_DARK        0x0033291FU  /**< Тёмно-графитовый (#1F2933) */

/** Тема оформления интерфейса */
typedef enum {
    LABUI_THEME_LIGHT = 0, /**< Светлая лабораторная тема (удобна для скриншотов в отчёт) */
    LABUI_THEME_DARK  = 1  /**< Тёмная инженерная тема (снижает нагрузку на глаза) */
} LabUI_Theme;

/** Визуальный акцент кнопки в панели управления */
typedef enum {
    LABUI_BTN_NORMAL  = 0, /**< Обычная кнопка действия */
    LABUI_BTN_PRIMARY = 1, /**< Основное действие (подчёркнуто как главный сценарий) */
    LABUI_BTN_SUCCESS = 2, /**< Запуск / экспорт / подтверждение */
    LABUI_BTN_DANGER  = 3  /**< Остановка / сброс / очистка */
} LabUI_ButtonStyle;

/** Стиль отрисовки серии данных на графике */
typedef enum {
    LABUI_SERIES_LINE        = 0, /**< Ломаная линия (осциллограмма, гладкая кривая) */
    LABUI_SERIES_LINE_POINTS = 1, /**< Линия + маркеры в точках (АЧХ, ФЧХ, зависимости Re/Ce) */
    LABUI_SERIES_BARS        = 2  /**< Вертикальные столбцы от нуля (спектр шума, гистограмма) */
} LabUI_SeriesStyle;

/* ============================================================================
 * Типы функций обратного вызова (callbacks)
 * ============================================================================ */

/** Обработчик нажатия кнопки, изменения чекбокса или выбора элемента списка */
typedef void (*LabUI_EventCallback)(LabUI *ui, int ctrl_id, void *user_data);

/** Обработчик периодического таймера (для осциллографа и мониторинга в реальном времени) */
typedef void (*LabUI_TimerCallback)(LabUI *ui, void *user_data);

/** Обработчик события подключения/отключения модуля E-502 в верхней панели */
typedef void (*LabUI_DeviceCallback)(LabUI *ui, bool connected, bool is_sim, void *user_data);

/* ============================================================================
 * 1. Жизненный цикл окна, тема и встроенная панель E-502
 * ============================================================================ */

/**
 * @brief Создаёт главное окно лабораторного приложения.
 *
 * @param[in] title   Заголовок окна в кодировке UTF-8 (поддерживается кириллица).
 * @param[in] width   Начальная ширина окна в пикселях (рекомендуется 1100..1440; 0 -> 1240).
 * @param[in] height  Начальная высота окна в пикселях (рекомендуется 700..900; 0 -> 800).
 * @return Указатель на созданный объект LabUI или NULL при ошибке инициализации Windows.
 */
LabUI* LabUI_Create(const char *title, int width, int height);

/**
 * @brief Задаёт цветовую тему окна (светлую или тёмную).
 *
 * Можно вызывать как до LabUI_Run(), так и динамически во время работы программы.
 *
 * @param[in,out] ui     Контекст окна.
 * @param[in]     theme  LABUI_THEME_LIGHT (0) или LABUI_THEME_DARK (1).
 */
void LabUI_SetTheme(LabUI *ui, LabUI_Theme theme);

/**
 * @brief Включает встроенную верхнюю панель управления подключением к модулю L-Card E-502.
 *
 * Добавляет в верхнюю часть окна:
 *  - список найденных модулей E-502 (USB + встроенные имитаторы E502-SIM-0001/0002);
 *  - кнопки «Обновить», «Подключить / Отключить» и «LED»;
 *  - индикатор статуса соединения (реальный USB / имитатор / отключён).
 *
 * @param[in,out] ui         Контекст окна.
 * @param[in,out] dev        Указатель на вашу структуру E502_StandDevice (должна жить до LabUI_Destroy).
 * @param[in]     on_change  [опционально, может быть NULL] Вызывается после подключения или отключения.
 * @param[in]     user_data  Пользовательский указатель для on_change.
 */
void LabUI_EnableDeviceBar(LabUI *ui, E502_StandDevice *dev,
                           LabUI_DeviceCallback on_change, void *user_data);

/**
 * @brief Программно подключает первый доступный модуль (реальный USB или имитатор) в DeviceBar.
 *
 * Удобно вызывать перед LabUI_Run(), чтобы стенд сразу открывался подключённым.
 *
 * @param[in,out] ui         Контекст окна.
 * @param[in]     prefer_sim Если true — при автовыборе предпочесть "E502-SIM-0001".
 * @return true, если модуль успешно подключён.
 */
bool LabUI_AutoConnectDevice(LabUI *ui, bool prefer_sim);

/**
 * @brief Запускает главный цикл обработки сообщений окна (блокирует до закрытия окна).
 *
 * @param[in,out] ui  Контекст окна.
 * @return Код возврата приложения (0 при штатном закрытии окна).
 */
int LabUI_Run(LabUI *ui);

/**
 * @brief Освобождает все ресурсы окна, графиков и GDI-объектов.
 *
 * @param[in,out] ui  Контекст окна (NULL безопасно игнорируется).
 */
void LabUI_Destroy(LabUI *ui);

/* ============================================================================
 * 2. Левая панель управления (параметры, списки, флажки, кнопки)
 * ============================================================================ */

/**
 * @brief Добавляет заголовок логической секции в левой панели управления.
 */
void LabUI_AddSection(LabUI *ui, const char *title);

/**
 * @brief Добавляет информационную текстовую подпись в левой панели (можно обновлять через LabUI_SetText).
 *
 * @param[in] ctrl_id  Уникальный ID (> 0) или 0, если обновление текста не требуется.
 */
void LabUI_AddLabel(LabUI *ui, int ctrl_id, const char *text);

/**
 * @brief Добавляет поле ввода числа (с плавающей точкой или целого).
 *
 * @param[in] ctrl_id        Уникальный ID контрола (> 0).
 * @param[in] label          Подпись слева от поля (UTF-8).
 * @param[in] default_value  Начальное значение.
 * @param[in] decimals       Число знаков после запятой при начальном форматировании (0..6).
 */
void LabUI_AddNumber(LabUI *ui, int ctrl_id, const char *label,
                     double default_value, int decimals);

/**
 * @brief Добавляет текстовое поле ввода (например, имя файла, комментарий бригады).
 */
void LabUI_AddText(LabUI *ui, int ctrl_id, const char *label, const char *default_text);

/**
 * @brief Добавляет выпадающий список выбора (ComboBox).
 *
 * @param[in] ctrl_id        Уникальный ID контрола (> 0).
 * @param[in] label          Подпись над/слева от списка.
 * @param[in] items          Массив строк-пунктов (UTF-8).
 * @param[in] item_count     Количество пунктов (> 0).
 * @param[in] default_index  Индекс выбранного по умолчанию пункта (0 .. item_count-1).
 * @param[in] on_change      [опционально] Callback при смене выбранного пункта.
 * @param[in] user_data      Пользовательский указатель для callback.
 */
void LabUI_AddCombo(LabUI *ui, int ctrl_id, const char *label,
                    const char *const *items, int item_count, int default_index,
                    LabUI_EventCallback on_change, void *user_data);

/**
 * @brief Добавляет флажок (CheckBox).
 */
void LabUI_AddCheck(LabUI *ui, int ctrl_id, const char *label, bool default_checked,
                    LabUI_EventCallback on_change, void *user_data);

/**
 * @brief Добавляет кнопку действия на всю ширину левой панели.
 */
void LabUI_AddButton(LabUI *ui, int ctrl_id, const char *label, LabUI_ButtonStyle style,
                     LabUI_EventCallback on_click, void *user_data);

/**
 * @brief Добавляет две компактные кнопки в одну строку (удобно для пар «Старт / Стоп», «Замер / Сброс»).
 */
void LabUI_AddButtonPair(LabUI *ui,
                         int id_left,  const char *label_left,  LabUI_ButtonStyle style_left,
                         LabUI_EventCallback cb_left,  void *ud_left,
                         int id_right, const char *label_right, LabUI_ButtonStyle style_right,
                         LabUI_EventCallback cb_right, void *ud_right);

/* Чтение и запись значений контролов левой панели */

/** Возвращает число из поля LabUI_AddNumber() (при нечисловом тексте — default_val). */
double LabUI_GetNumber(const LabUI *ui, int ctrl_id, double default_val);

/** Устанавливает числовое значение в поле LabUI_AddNumber(). */
void LabUI_SetNumber(LabUI *ui, int ctrl_id, double value, int decimals);

/** Считывает строку из поля LabUI_AddText() / LabUI_AddNumber() в UTF-8 буфер. */
bool LabUI_GetText(const LabUI *ui, int ctrl_id, char *out_buf, size_t buf_size);

/** Устанавливает текст поля LabUI_AddText() / LabUI_AddLabel() / кнопки. */
void LabUI_SetText(LabUI *ui, int ctrl_id, const char *text);

/** Возвращает индекс выбранного пункта ComboBox (0..N-1) или -1. */
int LabUI_GetCombo(const LabUI *ui, int ctrl_id);

/** Устанавливает выбранный пункт ComboBox по индексу. */
void LabUI_SetCombo(LabUI *ui, int ctrl_id, int index);

/** Возвращает состояние флажка CheckBox (true/false). */
bool LabUI_GetCheck(const LabUI *ui, int ctrl_id);

/** Устанавливает состояние флажка CheckBox. */
void LabUI_SetCheck(LabUI *ui, int ctrl_id, bool checked);

/** Включает или блокирует (делает неактивным) любой контрол по ID. */
void LabUI_SetEnabled(LabUI *ui, int ctrl_id, bool enabled);

/* ============================================================================
 * 3. Карточки показателей (KPI-метрики в верхней части рабочей области)
 * ============================================================================ */

/**
 * @brief Добавляет карточку крупного цифрового показателя (например, Uвых, Re, Ce, Блок).
 *
 * Карточки автоматически выстраиваются в аккуратный горизонтальный ряд над вкладками.
 * Рекомендуется добавлять 3..6 карточек.
 *
 * @param[in] metric_id     Уникальный ID карточки (> 0).
 * @param[in] title         Короткий заголовок карточки (например, "Сопротивление Re").
 * @param[in] initial_val   Начальное отображаемое значение (например, "--- кОм").
 * @param[in] accent_color  Цвет верхней акцентной полосы (LABUI_COLOR_*).
 */
void LabUI_AddMetric(LabUI *ui, int metric_id, const char *title,
                     const char *initial_val, uint32_t accent_color);

/** Обновляет текст значения карточки показателя. */
void LabUI_SetMetric(LabUI *ui, int metric_id, const char *value_text);

/** Форматированно (как printf) обновляет текст карточки показателя. */
void LabUI_SetMetricf(LabUI *ui, int metric_id, const char *fmt, ...);

/* ============================================================================
 * 4. Вкладки, графики (осциллограф, спектр, АЧХ/ФЧХ, XY) и таблицы
 * ============================================================================ */

/**
 * @brief Создаёт новую вкладку в правой рабочей области и возвращает её индекс (0..7).
 *
 * Если вкладка одна, она отображается cleanly; если 2 и более — появляются переключатели вкладок.
 */
int LabUI_AddTab(LabUI *ui, const char *title);

/** Программно переключает активную вкладку по индексу, возвращённому LabUI_AddTab(). */
void LabUI_SelectTab(LabUI *ui, int tab_index);

/**
 * @brief Добавляет график (осциллограмму / спектр / АЧХ / XY) на указанную вкладку.
 *
 * На одну вкладку можно добавить 1..3 графика или комбинацию «график + таблица» — они
 * автоматически распределят высоту пропорционально параметру layout_weight.
 *
 * @param[in] tab_index      Индекс вкладки (из LabUI_AddTab).
 * @param[in] plot_id        Уникальный ID графика (> 0).
 * @param[in] title          Заголовок графика.
 * @param[in] x_label        Подпись оси X (например, "Время, с" или "Частота, Гц").
 * @param[in] y_label        Подпись оси Y (например, "Напряжение, В" или "АЧХ |K(f)|").
 * @param[in] layout_weight  Относительный вес высоты на вкладке (1..4; 0 -> 1).
 */
void LabUI_AddPlot(LabUI *ui, int tab_index, int plot_id,
                   const char *title, const char *x_label, const char *y_label,
                   int layout_weight);

/**
 * @brief Очищает все серии данных на указанном графике.
 */
void LabUI_PlotClear(LabUI *ui, int plot_id);

/**
 * @brief Обновляет произвольную XY-серию (слот 0..LABUI_MAX_SERIES-1) на графике.
 *
 * @param[in] plot_id     ID графика.
 * @param[in] series_idx  Индекс кривой на графике: 0 .. 5 (разные каналы / кривые).
 * @param[in] name        Название серии в легенде (UTF-8).
 * @param[in] xs          Массив координат X длиной count (если NULL — используются индексы 0..count-1).
 * @param[in] ys          Массив координат Y длиной count (не NULL при count > 0).
 * @param[in] count       Количество точек (0 — скрыть серию).
 * @param[in] color       Цвет серии (LABUI_COLOR_*).
 * @param[in] style       Стиль: LABUI_SERIES_LINE, LABUI_SERIES_LINE_POINTS или LABUI_SERIES_BARS.
 */
void LabUI_PlotSetSeries(LabUI *ui, int plot_id, uint32_t series_idx, const char *name,
                         const double *xs, const double *ys, uint32_t count,
                         uint32_t color, LabUI_SeriesStyle style);

/**
 * @brief Удобный шорткат для осциллограммы: автоматически строит ось времени t = i / sample_rate_hz.
 */
void LabUI_PlotSetWaveform(LabUI *ui, int plot_id, uint32_t series_idx, const char *name,
                           const double *volts, uint32_t frames, double sample_rate_hz,
                           uint32_t color);

/**
 * @brief Задаёт фиксированные границы оси Y (или включает автомасштаб при auto_y == true).
 */
void LabUI_PlotSetYLimits(LabUI *ui, int plot_id, bool auto_y, double y_min, double y_max);

/**
 * @brief Задаёт фиксированные границы оси X (или включает автомасштаб при auto_x == true).
 */
void LabUI_PlotSetXLimits(LabUI *ui, int plot_id, bool auto_x, double x_min, double x_max);

/**
 * @brief Обновляет заголовок и подписи осей существующего графика.
 */
void LabUI_PlotSetLabels(LabUI *ui, int plot_id,
                         const char *title, const char *x_label, const char *y_label);

/**
 * @brief Добавляет таблицу данных (ListView) на указанную вкладку.
 *
 * @param[in] tab_index      Индекс вкладки.
 * @param[in] table_id       Уникальный ID таблицы (> 0).
 * @param[in] col_headers    Массив заголовков колонок (UTF-8), длиной col_count.
 * @param[in] col_widths     [опционально, может быть NULL] Ширины колонок в пикселях.
 * @param[in] col_count      Количество колонок (1 .. LABUI_MAX_TABLE_COLS).
 * @param[in] layout_weight  Относительный вес высоты на вкладке (1..4; 0 -> 1).
 */
void LabUI_AddTable(LabUI *ui, int tab_index, int table_id,
                    const char *const *col_headers, const int *col_widths, int col_count,
                    int layout_weight);

/**
 * @brief Добавляет новую строку в конец таблицы.
 *
 * @param[in] cells       Массив строк-ячеек (UTF-8) длиной cell_count.
 * @param[in] cell_count  Количество переданных ячеек (<= col_count).
 * @return Индекс добавленной строки (0, 1, ...) или -1 при ошибке.
 */
int LabUI_TableAddRow(LabUI *ui, int table_id, const char *const *cells, int cell_count);

/** Удаляет все строки из таблицы (заголовки колонок сохраняются). */
void LabUI_TableClear(LabUI *ui, int table_id);

/** Возвращает текущее число строк в таблице. */
int LabUI_TableRowCount(const LabUI *ui, int table_id);

/**
 * @brief Экспортирует всё содержимое таблицы в CSV-файл (UTF-8 с BOM, разделитель ';') для Excel.
 *
 * @param[in] table_id   ID таблицы.
 * @param[in] file_path  Путь к выходному файлу .csv.
 * @return true при успешной записи файла.
 */
bool LabUI_TableExportCsv(const LabUI *ui, int table_id, const char *file_path);

/* ============================================================================
 * 5. Журнал событий, строка состояния, таймер реального времени и диалоги
 * ============================================================================ */

/** Включает/скрывает нижнюю панель журнала сообщений (по умолчанию включена). */
void LabUI_ShowLogPanel(LabUI *ui, bool show);

/** Добавляет форматированную строку в журнал событий (с автопрокруткой вниз). */
void LabUI_Logf(LabUI *ui, const char *fmt, ...);

/** Очищает журнал событий. */
void LabUI_LogClear(LabUI *ui);

/** Устанавливает текст нижней строки состояния (StatusBar). */
void LabUI_SetStatusf(LabUI *ui, const char *fmt, ...);

/**
 * @brief Запускает или останавливает периодический таймер в потоке UI.
 *
 * Идеально подходит для непрерывного обновления осциллограммы, дрейфа или текущего напряжения.
 *
 * @param[in] interval_ms  Интервал срабатывания в миллисекундах (> 0 — запустить; 0 — остановить).
 * @param[in] callback     Функция, вызываемая на каждом тике таймера (при interval_ms == 0 может быть NULL).
 * @param[in] user_data    Пользовательский указатель для callback.
 */
void LabUI_SetTimer(LabUI *ui, uint32_t interval_ms, LabUI_TimerCallback callback, void *user_data);

/** Показывает информационное окно сообщения (UTF-8). */
void LabUI_MsgInfo(LabUI *ui, const char *title, const char *message);

/** Показывает окно ошибки (UTF-8). */
void LabUI_MsgError(LabUI *ui, const char *title, const char *message);

/** Показывает диалог подтверждения «Да / Нет» (возвращает true при нажатии «Да»). */
bool LabUI_MsgConfirm(LabUI *ui, const char *title, const char *question);

/**
 * @brief Открывает стандартный диалог Windows «Сохранить файл как...» для экспорта CSV.
 *
 * @param[in]  default_name  Имя файла по умолчанию (например, "table1_afc_pfc.csv").
 * @param[out] out_path      Буфер для выбранного полного пути (UTF-8).
 * @param[in]  out_size      Размер буфера out_path в байтах (рекомендуется >= 512).
 * @return true, если пользователь выбрал путь и нажал «Сохранить»; false при отмене.
 */
bool LabUI_SaveCsvDialog(LabUI *ui, const char *default_name, char *out_path, size_t out_size);

#ifdef __cplusplus
}
#endif

#endif /* LAB_UI_H */
