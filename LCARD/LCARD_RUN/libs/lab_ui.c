/**
 * @file lab_ui.c
 * @brief Реализация декларативного конструктора UI (Win32 GDI + Common Controls, UTF-8 -> UTF-16).
 */

#ifndef _WIN32_IE
#define _WIN32_IE 0x0600
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#include "lab_ui.h"

/* Внутренние ограничения конструктора */
#define LABUI_MAX_CONTROLS      128
#define LABUI_MAX_METRICS       10
#define LABUI_MAX_PLOTS         24
#define LABUI_MAX_TABLES        16
#define LABUI_MAX_TAB_ITEMS     6
#define LABUI_SIDEBAR_WIDTH     285
#define LABUI_DEVBAR_HEIGHT     44
#define LABUI_METRIC_HEIGHT     66
#define LABUI_LOG_HEIGHT        108
#define LABUI_STATUS_HEIGHT     24
#define LABUI_TIMER_ID          1001

/* Внутренние ID встроенной панели E-502 (высокий диапазон, не конфликтует с ID пользователя) */
#define ID_DEVBAR_COMBO         30001
#define ID_DEVBAR_REFRESH       30002
#define ID_DEVBAR_CONNECT       30003
#define ID_DEVBAR_LED           30004
#define ID_DEVBAR_THEME         30005
#define ID_MAIN_TABCTRL         30010
#define ID_MAIN_LOGEDIT         30011

typedef enum {
    CTRL_SECTION = 0,
    CTRL_LABEL,
    CTRL_NUMBER,
    CTRL_TEXT,
    CTRL_COMBO,
    CTRL_CHECK,
    CTRL_BUTTON,
    CTRL_BUTTON_PAIR
} CtrlKind;

typedef struct {
    CtrlKind            kind;
    int                 id;
    int                 id2;           /* для CTRL_BUTTON_PAIR */
    HWND                hwnd_label;
    HWND                hwnd;
    HWND                hwnd2;         /* для CTRL_BUTTON_PAIR */
    LabUI_ButtonStyle   style;
    LabUI_ButtonStyle   style2;
    LabUI_EventCallback cb;
    void               *ud;
    LabUI_EventCallback cb2;
    void               *ud2;
    int                 y_pos;
    int                 height;
} SidebarCtrl;

typedef struct {
    int      id;
    char     title[96];
    char     value[128];
    uint32_t accent_color;
    RECT     rect;
} MetricCard;

typedef struct {
    bool              active;
    char              name[96];
    double           *xs;
    double           *ys;
    uint32_t          count;
    uint32_t          capacity;
    uint32_t          color;
    LabUI_SeriesStyle style;
} PlotSeries;

typedef struct {
    int        id;
    int        tab_index;
    int        weight;
    HWND       hwnd;
    LabUI     *owner;
    char       title[128];
    char       x_label[96];
    char       y_label[96];
    bool       auto_x;
    bool       auto_y;
    double     x_min, x_max;
    double     y_min, y_max;
    PlotSeries series[LABUI_MAX_SERIES];
} PlotWidget;

typedef struct {
    int  id;
    int  tab_index;
    int  weight;
    HWND hwnd;
    int  col_count;
    char col_headers[LABUI_MAX_TABLE_COLS][96];
} TableWidget;

typedef enum {
    TAB_ITEM_PLOT  = 0,
    TAB_ITEM_TABLE = 1
} TabItemKind;

typedef struct {
    TabItemKind kind;
    int         widget_index;
} TabItemRef;

typedef struct {
    char       title[96];
    TabItemRef items[LABUI_MAX_TAB_ITEMS];
    int        item_count;
} TabPage;

typedef struct {
    COLORREF bg_window;
    COLORREF bg_panel;
    COLORREF bg_card;
    COLORREF bg_plot;
    COLORREF border;
    COLORREF grid;
    COLORREF text_main;
    COLORREF text_muted;
    COLORREF accent_bar;
} ThemePalette;

struct LabUI {
    HINSTANCE hinst;
    HWND      hwnd_main;
    HWND      hwnd_sidebar;
    HWND      hwnd_tab;
    HWND      hwnd_log;

    /* Верхняя панель E-502 */
    bool                 has_devbar;
    E502_StandDevice    *dev;
    LabUI_DeviceCallback dev_cb;
    void                *dev_ud;
    HWND                 hwnd_dev_label;
    HWND                 hwnd_dev_combo;
    HWND                 hwnd_dev_refresh;
    HWND                 hwnd_dev_connect;
    HWND                 hwnd_dev_led;
    HWND                 hwnd_dev_theme;
    char                 dev_status_text[128];
    COLORREF             dev_status_color;
    RECT                 dev_status_rect;

    /* Тема и шрифты */
    LabUI_Theme  theme;
    ThemePalette pal;
    HFONT        font_ui;
    HFONT        font_bold;
    HFONT        font_section;
    HFONT        font_metric_val;
    HFONT        font_plot_small;
    HFONT        font_plot_vert;
    HFONT        font_mono;
    HBRUSH       brush_window;
    HBRUSH       brush_panel;

    /* Левая панель управления и прокрутка */
    SidebarCtrl ctrls[LABUI_MAX_CONTROLS];
    int         ctrl_count;
    int         sidebar_content_h;
    int         sidebar_scroll_y;
    int         next_ctrl_y;

    /* Карточки показателей */
    MetricCard metrics[LABUI_MAX_METRICS];
    int        metric_count;

    /* Вкладки, графики и таблицы */
    TabPage     tabs[LABUI_MAX_TABS];
    int         tab_count;
    int         active_tab;
    PlotWidget  plots[LABUI_MAX_PLOTS];
    int         plot_count;
    TableWidget tables[LABUI_MAX_TABLES];
    int         table_count;

    /* Журнал и статус */
    bool show_log;
    char status_text[256];
    RECT status_rect;

    /* Таймер */
    uint32_t            timer_ms;
    LabUI_TimerCallback timer_cb;
    void               *timer_ud;
};

/* ============================================================================
 * Вспомогательные функции UTF-8 <-> UTF-16 и тема
 * ============================================================================ */

static wchar_t* utf8_to_wide_alloc(const char *s) {
    if (s == NULL) s = "";
    int needed = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (needed <= 0) needed = 1;
    wchar_t *w = (wchar_t*)malloc((size_t)needed * sizeof(wchar_t));
    if (w == NULL) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, needed);
    return w;
}

static void utf8_to_wide_buf(const char *s, wchar_t *dst, int dst_chars) {
    if (dst == NULL || dst_chars <= 0) return;
    if (s == NULL) { dst[0] = L'\0'; return; }
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, dst, dst_chars);
    if (n <= 0) dst[0] = L'\0';
    dst[dst_chars - 1] = L'\0';
}

static void wide_to_utf8_buf(const wchar_t *ws, char *dst, size_t dst_bytes) {
    if (dst == NULL || dst_bytes == 0) return;
    if (ws == NULL) { dst[0] = '\0'; return; }
    int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, dst, (int)dst_bytes, NULL, NULL);
    if (n <= 0) dst[0] = '\0';
    dst[dst_bytes - 1] = '\0';
}

static void apply_theme_palette(LabUI *ui, LabUI_Theme theme) {
    ui->theme = theme;
    if (theme == LABUI_THEME_DARK) {
        ui->pal.bg_window  = RGB(24, 28, 36);
        ui->pal.bg_panel   = RGB(32, 37, 48);
        ui->pal.bg_card    = RGB(38, 44, 58);
        ui->pal.bg_plot    = RGB(20, 24, 31);
        ui->pal.border     = RGB(64, 73, 92);
        ui->pal.grid       = RGB(46, 54, 68);
        ui->pal.text_main  = RGB(236, 240, 246);
        ui->pal.text_muted = RGB(154, 165, 184);
        ui->pal.accent_bar = RGB(36, 42, 54);
    } else {
        ui->pal.bg_window  = RGB(240, 243, 248);
        ui->pal.bg_panel   = RGB(250, 251, 253);
        ui->pal.bg_card    = RGB(255, 255, 255);
        ui->pal.bg_plot    = RGB(255, 255, 255);
        ui->pal.border     = RGB(208, 215, 226);
        ui->pal.grid       = RGB(228, 233, 240);
        ui->pal.text_main  = RGB(28, 35, 45);
        ui->pal.text_muted = RGB(96, 108, 126);
        ui->pal.accent_bar = RGB(255, 255, 255);
    }

    if (ui->brush_window) DeleteObject(ui->brush_window);
    if (ui->brush_panel)  DeleteObject(ui->brush_panel);
    ui->brush_window = CreateSolidBrush(ui->pal.bg_window);
    ui->brush_panel  = CreateSolidBrush(ui->pal.bg_panel);
}

static HFONT make_font(int pt_height, int weight, const wchar_t *face, int escapement) {
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight         = -pt_height;
    lf.lfWeight         = weight;
    lf.lfCharSet        = DEFAULT_CHARSET;
    lf.lfQuality        = CLEARTYPE_QUALITY;
    lf.lfEscapement     = escapement;
    lf.lfOrientation    = escapement;
    wcsncpy(lf.lfFaceName, face, LF_FACESIZE - 1);
    return CreateFontIndirectW(&lf);
}

static void init_fonts(LabUI *ui) {
    ui->font_ui         = make_font(15, FW_NORMAL,   L"Segoe UI", 0);
    ui->font_bold       = make_font(15, FW_SEMIBOLD, L"Segoe UI", 0);
    ui->font_section    = make_font(14, FW_BOLD,     L"Segoe UI", 0);
    ui->font_metric_val = make_font(22, FW_BOLD,     L"Segoe UI", 0);
    ui->font_plot_small = make_font(13, FW_NORMAL,   L"Segoe UI", 0);
    ui->font_plot_vert  = make_font(13, FW_SEMIBOLD, L"Segoe UI", 900);
    ui->font_mono       = make_font(14, FW_NORMAL,   L"Consolas", 0);
}

static void destroy_fonts(LabUI *ui) {
    if (ui->font_ui)         DeleteObject(ui->font_ui);
    if (ui->font_bold)       DeleteObject(ui->font_bold);
    if (ui->font_section)    DeleteObject(ui->font_section);
    if (ui->font_metric_val) DeleteObject(ui->font_metric_val);
    if (ui->font_plot_small) DeleteObject(ui->font_plot_small);
    if (ui->font_plot_vert)  DeleteObject(ui->font_plot_vert);
    if (ui->font_mono)       DeleteObject(ui->font_mono);
    if (ui->brush_window)    DeleteObject(ui->brush_window);
    if (ui->brush_panel)     DeleteObject(ui->brush_panel);
}

/* ============================================================================
 * Поиск виджетов по ID
 * ============================================================================ */

static SidebarCtrl* find_ctrl(const LabUI *ui, int ctrl_id, bool *out_is_second) {
    if (out_is_second) *out_is_second = false;
    if (ui == NULL || ctrl_id <= 0) return NULL;
    for (int i = 0; i < ui->ctrl_count; i++) {
        if (ui->ctrls[i].id == ctrl_id) {
            return (SidebarCtrl*)&ui->ctrls[i];
        }
        if (ui->ctrls[i].kind == CTRL_BUTTON_PAIR && ui->ctrls[i].id2 == ctrl_id) {
            if (out_is_second) *out_is_second = true;
            return (SidebarCtrl*)&ui->ctrls[i];
        }
    }
    return NULL;
}

static MetricCard* find_metric(const LabUI *ui, int metric_id) {
    if (ui == NULL || metric_id <= 0) return NULL;
    for (int i = 0; i < ui->metric_count; i++) {
        if (ui->metrics[i].id == metric_id) return (MetricCard*)&ui->metrics[i];
    }
    return NULL;
}

static PlotWidget* find_plot(const LabUI *ui, int plot_id) {
    if (ui == NULL || plot_id <= 0) return NULL;
    for (int i = 0; i < ui->plot_count; i++) {
        if (ui->plots[i].id == plot_id) return (PlotWidget*)&ui->plots[i];
    }
    return NULL;
}

static TableWidget* find_table(const LabUI *ui, int table_id) {
    if (ui == NULL || table_id <= 0) return NULL;
    for (int i = 0; i < ui->table_count; i++) {
        if (ui->tables[i].id == table_id) return (TableWidget*)&ui->tables[i];
    }
    return NULL;
}

/* ============================================================================
 * Встроенная панель подключения L-Card E-502 (DeviceBar)
 * ============================================================================ */

static void devbar_update_ui_state(LabUI *ui) {
    if (!ui->has_devbar || ui->dev == NULL) return;

    if (ui->dev->is_connected) {
        bool is_sim = !E502_SimIsHandleReal(ui->dev->hnd);
        snprintf(ui->dev_status_text, sizeof(ui->dev_status_text), "%s: %s",
                 is_sim ? "ИМИТАТОР" : "USB E-502", ui->dev->dev_info.serial);
        ui->dev_status_color = is_sim ? LABUI_COLOR_ORANGE : LABUI_COLOR_GREEN;
        SetWindowTextW(ui->hwnd_dev_connect, L"Отключить");
        EnableWindow(ui->hwnd_dev_led, TRUE);
        EnableWindow(ui->hwnd_dev_combo, FALSE);
    } else {
        snprintf(ui->dev_status_text, sizeof(ui->dev_status_text), "Не подключён");
        ui->dev_status_color = LABUI_COLOR_GRAY;
        SetWindowTextW(ui->hwnd_dev_connect, L"Подключить");
        EnableWindow(ui->hwnd_dev_led, FALSE);
        EnableWindow(ui->hwnd_dev_combo, TRUE);
    }
    InvalidateRect(ui->hwnd_main, &ui->dev_status_rect, TRUE);
}

static void devbar_refresh_list(LabUI *ui) {
    if (!ui->has_devbar || ui->hwnd_dev_combo == NULL) return;

    SendMessageW(ui->hwnd_dev_combo, CB_RESETCONTENT, 0, 0);
    char serials[16][X502_SERIAL_SIZE];
    uint32_t found = 0;
    if (E502_StandListUSB(serials, 16, &found) == X502_ERR_OK && found > 0) {
        for (uint32_t i = 0; i < found; i++) {
            wchar_t ws[64];
            utf8_to_wide_buf(serials[i], ws, 64);
            SendMessageW(ui->hwnd_dev_combo, CB_ADDSTRING, 0, (LPARAM)ws);
        }
        SendMessageW(ui->hwnd_dev_combo, CB_SETCURSEL, 0, 0);
    } else {
        SendMessageW(ui->hwnd_dev_combo, CB_ADDSTRING, 0, (LPARAM)L"E502-SIM-0001");
        SendMessageW(ui->hwnd_dev_combo, CB_SETCURSEL, 0, 0);
    }
}

static void devbar_toggle_connect(LabUI *ui) {
    if (!ui->has_devbar || ui->dev == NULL) return;

    if (ui->dev->is_connected) {
        E502_StandDisconnect(ui->dev);
        devbar_update_ui_state(ui);
        LabUI_Logf(ui, "Модуль E-502 отключён.");
        LabUI_SetStatusf(ui, "Устройство отключено.");
        if (ui->dev_cb) ui->dev_cb(ui, false, false, ui->dev_ud);
    } else {
        wchar_t wser[64] = {0};
        char ser[64] = {0};
        int sel = (int)SendMessageW(ui->hwnd_dev_combo, CB_GETCURSEL, 0, 0);
        if (sel >= 0) {
            SendMessageW(ui->hwnd_dev_combo, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)wser);
            wide_to_utf8_buf(wser, ser, sizeof(ser));
        } else {
            snprintf(ser, sizeof(ser), "E502-SIM-0001");
        }

        int err = E502_StandConnectUSB(ui->dev, ser);
        if (err != X502_ERR_OK) {
            char msg[256];
            snprintf(msg, sizeof(msg), "Не удалось подключиться к '%s':\n%s (код %d)",
                     ser, E502_StandErrorStr(err), err);
            LabUI_MsgError(ui, "Ошибка подключения E-502", msg);
            return;
        }
        bool is_sim = !E502_SimIsHandleReal(ui->dev->hnd);
        devbar_update_ui_state(ui);
        LabUI_Logf(ui, "Подключён %s (%s), режим: %s.",
                   ui->dev->dev_info.name, ui->dev->dev_info.serial,
                   is_sim ? "имитатор" : "реальный USB");
        LabUI_SetStatusf(ui, "Подключён %s | S/N: %s | 16-бит АЦП",
                         ui->dev->dev_info.name, ui->dev->dev_info.serial);
        if (ui->dev_cb) ui->dev_cb(ui, true, is_sim, ui->dev_ud);
    }
}

/* ============================================================================
 * Отрисовка графиков с двойной буферизацией (LabUIPlotCanvas)
 * ============================================================================ */

static void draw_plot_content(PlotWidget *pw, HDC hdc, const RECT *rc) {
    LabUI *ui = pw->owner;
    const ThemePalette *pal = &ui->pal;
    int W = rc->right - rc->left;
    int H = rc->bottom - rc->top;
    if (W < 80 || H < 60) return;

    /* Фон графика и рамка */
    HBRUSH bg = CreateSolidBrush(pal->bg_plot);
    FillRect(hdc, rc, bg);
    DeleteObject(bg);

    HPEN pen_border = CreatePen(PS_SOLID, 1, pal->border);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen_border);
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, 0, 0, W, H);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, pal->text_main);

    /* Заголовок графика */
    HFONT old_font = (HFONT)SelectObject(hdc, ui->font_bold);
    wchar_t wtitle[160];
    utf8_to_wide_buf(pw->title, wtitle, 160);
    RECT r_title = { 12, 6, W - 12, 26 };
    DrawTextW(hdc, wtitle, -1, &r_title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    /* Область построения */
    const int ml = 68;
    const int mr = 18;
    const int mt = 30;
    const int mb = 40;
    int pw_w = W - ml - mr;
    int pw_h = H - mt - mb;
    if (pw_w < 40 || pw_h < 30) {
        SelectObject(hdc, old_font);
        SelectObject(hdc, old_br);
        SelectObject(hdc, old_pen);
        DeleteObject(pen_border);
        return;
    }

    /* Расчёт границ X и Y */
    bool has_data = false;
    double xmin = 0.0, xmax = 1.0, ymin = -1.0, ymax = 1.0;

    for (uint32_t s = 0; s < LABUI_MAX_SERIES; s++) {
        PlotSeries *ps = &pw->series[s];
        if (!ps->active || ps->count == 0) continue;
        for (uint32_t i = 0; i < ps->count; i++) {
            double x = ps->xs ? ps->xs[i] : (double)i;
            double y = ps->ys[i];
            if (!isfinite(x) || !isfinite(y)) continue;
            if (!has_data) {
                xmin = xmax = x;
                ymin = ymax = y;
                has_data = true;
            } else {
                if (x < xmin) xmin = x;
                if (x > xmax) xmax = x;
                if (y < ymin) ymin = y;
                if (y > ymax) ymax = y;
            }
            if (ps->style == LABUI_SERIES_BARS) {
                if (0.0 < ymin) ymin = 0.0;
                if (0.0 > ymax) ymax = 0.0;
            }
        }
    }

    if (!pw->auto_x && pw->x_max > pw->x_min) {
        xmin = pw->x_min;
        xmax = pw->x_max;
    } else if (has_data) {
        if (fabs(xmax - xmin) < 1e-12) { xmin -= 0.5; xmax += 0.5; }
    }

    if (!pw->auto_y && pw->y_max > pw->y_min) {
        ymin = pw->y_min;
        ymax = pw->y_max;
    } else if (has_data) {
        double span = ymax - ymin;
        if (span < 1e-9) {
            double pad = (fabs(ymax) > 1e-6) ? (fabs(ymax) * 0.15) : 1.0;
            ymin -= pad;
            ymax += pad;
        } else {
            ymin -= span * 0.08;
            ymax += span * 0.08;
        }
    }

    /* Координатная сетка и числовые метки */
    HPEN pen_grid = CreatePen(PS_SOLID, 1, pal->grid);
    SelectObject(hdc, pen_grid);
    SelectObject(hdc, ui->font_plot_small);

    const int nx = 6;
    const int ny = 5;

    for (int i = 0; i <= nx; i++) {
        int gx = ml + (pw_w * i) / nx;
        MoveToEx(hdc, gx, mt, NULL);
        LineTo(hdc, gx, mt + pw_h);

        double val = xmin + (xmax - xmin) * ((double)i / (double)nx);
        char lbl[32];
        snprintf(lbl, sizeof(lbl), "%.4g", (fabs(val) < 1e-12) ? 0.0 : val);
        wchar_t wlbl[32];
        utf8_to_wide_buf(lbl, wlbl, 32);
        SetTextColor(hdc, pal->text_muted);
        RECT rx = { gx - 34, mt + pw_h + 4, gx + 34, mt + pw_h + 20 };
        DrawTextW(hdc, wlbl, -1, &rx, DT_CENTER | DT_SINGLELINE);
    }

    for (int j = 0; j <= ny; j++) {
        int gy = mt + (pw_h * j) / ny;
        MoveToEx(hdc, ml, gy, NULL);
        LineTo(hdc, ml + pw_w, gy);

        double val = ymax - (ymax - ymin) * ((double)j / (double)ny);
        char lbl[32];
        snprintf(lbl, sizeof(lbl), "%.4g", (fabs(val) < 1e-12) ? 0.0 : val);
        wchar_t wlbl[32];
        utf8_to_wide_buf(lbl, wlbl, 32);
        SetTextColor(hdc, pal->text_muted);
        RECT ry = { 4, gy - 8, ml - 6, gy + 8 };
        DrawTextW(hdc, wlbl, -1, &ry, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    /* Нулевая линия Y = 0, если попадает в диапазон */
    if (ymin < 0.0 && ymax > 0.0) {
        int y0 = mt + (int)llround(((ymax - 0.0) / (ymax - ymin)) * (double)pw_h);
        HPEN pen_zero = CreatePen(PS_DASH, 1, pal->border);
        SelectObject(hdc, pen_zero);
        MoveToEx(hdc, ml, y0, NULL);
        LineTo(hdc, ml + pw_w, y0);
        SelectObject(hdc, pen_grid);
        DeleteObject(pen_zero);
    }

    /* Внешняя рамка области построения */
    SelectObject(hdc, pen_border);
    Rectangle(hdc, ml, mt, ml + pw_w + 1, mt + pw_h + 1);

    /* Подпись оси X */
    SetTextColor(hdc, pal->text_main);
    SelectObject(hdc, ui->font_plot_small);
    wchar_t wx[128];
    utf8_to_wide_buf(pw->x_label, wx, 128);
    RECT r_xlabel = { ml, H - 20, ml + pw_w, H - 2 };
    DrawTextW(hdc, wx, -1, &r_xlabel, DT_CENTER | DT_SINGLELINE);

    /* Вертикальная подпись оси Y */
    SelectObject(hdc, ui->font_plot_vert);
    wchar_t wy[128];
    utf8_to_wide_buf(pw->y_label, wy, 128);
    SIZE sz_y = {0, 0};
    GetTextExtentPoint32W(hdc, wy, (int)wcslen(wy), &sz_y);
    int y_text_pos = mt + (pw_h + sz_y.cx) / 2;
    TextOutW(hdc, 4, y_text_pos, wy, (int)wcslen(wy));

    /* Отсечение по внутренней области графика для кривых */
    int saved = SaveDC(hdc);
    IntersectClipRect(hdc, ml + 1, mt + 1, ml + pw_w, mt + pw_h);

    if (!has_data) {
        SelectObject(hdc, ui->font_ui);
        SetTextColor(hdc, pal->text_muted);
        RECT rc_empty = { ml, mt, ml + pw_w, mt + pw_h };
        DrawTextW(hdc, L"Нет данных — выполните измерение", -1, &rc_empty,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } else {
        double dx_inv = 1.0 / (xmax - xmin);
        double dy_inv = 1.0 / (ymax - ymin);
        int y_zero_px = mt + (int)llround(((ymax - 0.0) * dy_inv) * (double)pw_h);
        if (y_zero_px < mt) y_zero_px = mt;
        if (y_zero_px > mt + pw_h) y_zero_px = mt + pw_h;

        for (uint32_t s = 0; s < LABUI_MAX_SERIES; s++) {
            PlotSeries *ps = &pw->series[s];
            if (!ps->active || ps->count == 0) continue;

            HPEN pen_s = CreatePen(PS_SOLID, 2, (COLORREF)ps->color);
            HBRUSH br_s = CreateSolidBrush((COLORREF)ps->color);
            SelectObject(hdc, pen_s);
            SelectObject(hdc, br_s);

            if (ps->style == LABUI_SERIES_BARS) {
                int bar_w = (ps->count > 0) ? (pw_w / (int)ps->count) : 2;
                if (bar_w < 2) bar_w = 2;
                if (bar_w > 12) bar_w = 12;

                for (uint32_t i = 0; i < ps->count; i++) {
                    double x = ps->xs ? ps->xs[i] : (double)i;
                    double y = ps->ys[i];
                    if (!isfinite(x) || !isfinite(y)) continue;
                    int px = ml + (int)llround(((x - xmin) * dx_inv) * (double)pw_w);
                    int py = mt + (int)llround(((ymax - y) * dy_inv) * (double)pw_h);
                    RECT rb;
                    rb.left   = px - bar_w / 2;
                    rb.right  = rb.left + bar_w;
                    rb.top    = (py < y_zero_px) ? py : y_zero_px;
                    rb.bottom = (py < y_zero_px) ? y_zero_px : py;
                    if (rb.bottom == rb.top) rb.top--;
                    FillRect(hdc, &rb, br_s);
                }
            } else {
                /* Прореживание при огромном числе точек (макс 2000 вершин) */
                uint32_t step = (ps->count > 2000U) ? (ps->count / 2000U) : 1U;
                uint32_t max_pts = (ps->count + step - 1U) / step + 1U;
                POINT *pts = (POINT*)malloc((size_t)max_pts * sizeof(POINT));
                if (pts != NULL) {
                    uint32_t n_pts = 0;
                    for (uint32_t i = 0; i < ps->count; i += step) {
                        double x = ps->xs ? ps->xs[i] : (double)i;
                        double y = ps->ys[i];
                        if (!isfinite(x) || !isfinite(y)) continue;
                        pts[n_pts].x = ml + (int)llround(((x - xmin) * dx_inv) * (double)pw_w);
                        pts[n_pts].y = mt + (int)llround(((ymax - y) * dy_inv) * (double)pw_h);
                        n_pts++;
                    }
                    if (n_pts >= 2) {
                        Polyline(hdc, pts, (int)n_pts);
                    }
                    if (ps->style == LABUI_SERIES_LINE_POINTS || n_pts == 1) {
                        for (uint32_t k = 0; k < n_pts; k++) {
                            Ellipse(hdc, pts[k].x - 4, pts[k].y - 4, pts[k].x + 5, pts[k].y + 5);
                        }
                    }
                    free(pts);
                }
            }

            SelectObject(hdc, pen_border);
            SelectObject(hdc, GetStockObject(NULL_BRUSH));
            DeleteObject(pen_s);
            DeleteObject(br_s);
        }
    }

    RestoreDC(hdc, saved);

    /* Легенда в правом верхнем углу */
    int active_cnt = 0;
    int max_leg_w = 0;
    SelectObject(hdc, ui->font_plot_small);
    for (uint32_t s = 0; s < LABUI_MAX_SERIES; s++) {
        if (!pw->series[s].active || pw->series[s].count == 0 || pw->series[s].name[0] == '\0') continue;
        wchar_t wn[128];
        utf8_to_wide_buf(pw->series[s].name, wn, 128);
        SIZE sz = {0, 0};
        GetTextExtentPoint32W(hdc, wn, (int)wcslen(wn), &sz);
        if (sz.cx > max_leg_w) max_leg_w = sz.cx;
        active_cnt++;
    }
    if (active_cnt > 0) {
        int leg_w = max_leg_w + 34;
        int leg_h = active_cnt * 18 + 8;
        int lx = ml + pw_w - leg_w - 8;
        int ly = mt + 8;
        if (lx > ml + 10) {
            RECT r_leg = { lx, ly, lx + leg_w, ly + leg_h };
            HBRUSH br_leg = CreateSolidBrush(pal->bg_card);
            FillRect(hdc, &r_leg, br_leg);
            DeleteObject(br_leg);
            SelectObject(hdc, pen_border);
            SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, r_leg.left, r_leg.top, r_leg.right, r_leg.bottom);

            int row = 0;
            for (uint32_t s = 0; s < LABUI_MAX_SERIES; s++) {
                if (!pw->series[s].active || pw->series[s].count == 0 || pw->series[s].name[0] == '\0') continue;
                int ry = ly + 6 + row * 18;
                HBRUSH br_sw = CreateSolidBrush((COLORREF)pw->series[s].color);
                RECT r_sw = { lx + 8, ry + 3, lx + 22, ry + 11 };
                FillRect(hdc, &r_sw, br_sw);
                DeleteObject(br_sw);

                wchar_t wn[128];
                utf8_to_wide_buf(pw->series[s].name, wn, 128);
                SetTextColor(hdc, pal->text_main);
                RECT r_txt = { lx + 27, ry, lx + leg_w - 4, ry + 16 };
                DrawTextW(hdc, wn, -1, &r_txt, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                row++;
            }
        }
    }

    SelectObject(hdc, old_font);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(pen_grid);
    DeleteObject(pen_border);
}

static LRESULT CALLBACK PlotWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    PlotWidget *pw = (PlotWidget*)(uintptr_t)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            int W = rc.right - rc.left;
            int H = rc.bottom - rc.top;
            if (pw != NULL && W > 0 && H > 0) {
                HDC memdc = CreateCompatibleDC(hdc);
                HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H);
                HBITMAP old_bmp = (HBITMAP)SelectObject(memdc, bmp);
                draw_plot_content(pw, memdc, &rc);
                BitBlt(hdc, 0, 0, W, H, memdc, 0, 0, SRCCOPY);
                SelectObject(memdc, old_bmp);
                DeleteObject(bmp);
                DeleteDC(memdc);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

/* ============================================================================
 * Компоновка окна (адаптивная вёрстка) и прокрутка левой панели
 * ============================================================================ */

static void update_sidebar_scroll(LabUI *ui) {
    if (ui->hwnd_sidebar == NULL) return;
    RECT rc;
    GetClientRect(ui->hwnd_sidebar, &rc);
    int view_h = rc.bottom - rc.top;
    int max_scroll = ui->sidebar_content_h - view_h;
    if (max_scroll < 0) max_scroll = 0;

    int old_scroll = ui->sidebar_scroll_y;
    if (ui->sidebar_scroll_y > max_scroll) ui->sidebar_scroll_y = max_scroll;
    if (ui->sidebar_scroll_y < 0) ui->sidebar_scroll_y = 0;

    SCROLLINFO si;
    memset(&si, 0, sizeof(si));
    si.cbSize = sizeof(si);
    si.fMask  = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin   = 0;
    si.nMax   = (ui->sidebar_content_h > 0) ? (ui->sidebar_content_h - 1) : 0;
    si.nPage  = (UINT)(view_h > 0 ? view_h : 1);
    si.nPos   = ui->sidebar_scroll_y;
    SetScrollInfo(ui->hwnd_sidebar, SB_VERT, &si, TRUE);

    if (old_scroll != ui->sidebar_scroll_y) {
        ScrollWindowEx(ui->hwnd_sidebar, 0, old_scroll - ui->sidebar_scroll_y,
                       NULL, NULL, NULL, NULL, SW_SCROLLCHILDREN | SW_INVALIDATE | SW_ERASE);
    }
}

static void relayout_tab_contents(LabUI *ui, const RECT *rc_area) {
    int x = rc_area->left;
    int y = rc_area->top;
    int w = rc_area->right - rc_area->left;
    int h = rc_area->bottom - rc_area->top;
    if (w < 40 || h < 40) return;

    /* Скрываем все виджеты неактивных вкладок и показываем активную */
    for (int t = 0; t < ui->tab_count; t++) {
        bool vis = (t == ui->active_tab);
        TabPage *tp = &ui->tabs[t];
        int total_weight = 0;
        for (int i = 0; i < tp->item_count; i++) {
            int idx = tp->items[i].widget_index;
            int wt = (tp->items[i].kind == TAB_ITEM_PLOT) ? ui->plots[idx].weight : ui->tables[idx].weight;
            total_weight += (wt > 0 ? wt : 1);
        }
        if (total_weight <= 0) total_weight = 1;

        const int gap = 8;
        int avail_h = h - gap * (tp->item_count > 1 ? (tp->item_count - 1) : 0);
        if (avail_h < 40) avail_h = 40;
        int cur_y = y;

        for (int i = 0; i < tp->item_count; i++) {
            int idx = tp->items[i].widget_index;
            int wt = (tp->items[i].kind == TAB_ITEM_PLOT) ? ui->plots[idx].weight : ui->tables[idx].weight;
            if (wt <= 0) wt = 1;
            int item_h = (i + 1 == tp->item_count)
                ? ((y + h) - cur_y)
                : ((avail_h * wt) / total_weight);
            if (item_h < 40) item_h = 40;

            HWND hw = (tp->items[i].kind == TAB_ITEM_PLOT) ? ui->plots[idx].hwnd : ui->tables[idx].hwnd;
            if (hw) {
                MoveWindow(hw, x, cur_y, w, item_h, TRUE);
                ShowWindow(hw, vis ? SW_SHOW : SW_HIDE);
            }
            cur_y += item_h + gap;
        }
    }
}

static void relayout_window(LabUI *ui) {
    if (ui == NULL || ui->hwnd_main == NULL) return;
    RECT rc;
    GetClientRect(ui->hwnd_main, &rc);
    int W = rc.right - rc.left;
    int H = rc.bottom - rc.top;
    if (W < 300 || H < 200) return;

    int top_y = 0;
    if (ui->has_devbar) {
        top_y = LABUI_DEVBAR_HEIGHT;
        int sx = 12;
        MoveWindow(ui->hwnd_dev_label,   sx, 12, 50, 22, TRUE); sx += 52;
        MoveWindow(ui->hwnd_dev_combo,   sx,  9, 175, 220, TRUE); sx += 183;
        MoveWindow(ui->hwnd_dev_refresh, sx,  8, 86, 28, TRUE); sx += 92;
        MoveWindow(ui->hwnd_dev_connect, sx,  8, 108, 28, TRUE); sx += 114;
        MoveWindow(ui->hwnd_dev_led,     sx,  8, 54, 28, TRUE); sx += 66;

        int theme_w = 122;
        MoveWindow(ui->hwnd_dev_theme, W - theme_w - 12, 8, theme_w, 28, TRUE);

        ui->dev_status_rect.left   = sx;
        ui->dev_status_rect.top    = 8;
        ui->dev_status_rect.right  = W - theme_w - 22;
        ui->dev_status_rect.bottom = 36;
    }

    int bottom_h = LABUI_STATUS_HEIGHT;
    ui->status_rect.left   = 0;
    ui->status_rect.top    = H - bottom_h;
    ui->status_rect.right  = W;
    ui->status_rect.bottom = H;

    int body_y = top_y + 8;
    int body_h = H - body_y - bottom_h - 6;
    if (body_h < 100) body_h = 100;

    /* Левая панель управления */
    MoveWindow(ui->hwnd_sidebar, 8, body_y, LABUI_SIDEBAR_WIDTH, body_h, TRUE);
    update_sidebar_scroll(ui);

    /* Правая рабочая область */
    int work_x = 8 + LABUI_SIDEBAR_WIDTH + 10;
    int work_w = W - work_x - 10;
    if (work_w < 200) work_w = 200;
    int cur_y = body_y;

    /* Карточки показателей (KPI) */
    if (ui->metric_count > 0) {
        const int gap = 8;
        int card_w = (work_w - gap * (ui->metric_count - 1)) / ui->metric_count;
        if (card_w < 90) card_w = 90;
        for (int i = 0; i < ui->metric_count; i++) {
            ui->metrics[i].rect.left   = work_x + i * (card_w + gap);
            ui->metrics[i].rect.top    = cur_y;
            ui->metrics[i].rect.right  = (i + 1 == ui->metric_count) ? (work_x + work_w) : (ui->metrics[i].rect.left + card_w);
            ui->metrics[i].rect.bottom = cur_y + LABUI_METRIC_HEIGHT;
        }
        cur_y += LABUI_METRIC_HEIGHT + 8;
    }

    /* Нижний журнал событий */
    int log_h = ui->show_log ? LABUI_LOG_HEIGHT : 0;
    int tab_bottom = body_y + body_h - (ui->show_log ? (log_h + 8) : 0);
    int tab_h = tab_bottom - cur_y;
    if (tab_h < 120) tab_h = 120;

    if (ui->show_log && ui->hwnd_log) {
        MoveWindow(ui->hwnd_log, work_x, tab_bottom + 8, work_w, log_h, TRUE);
        ShowWindow(ui->hwnd_log, SW_SHOW);
    } else if (ui->hwnd_log) {
        ShowWindow(ui->hwnd_log, SW_HIDE);
    }

    /* Вкладки и содержимое активной вкладки */
    RECT rc_inner = { work_x, cur_y, work_x + work_w, cur_y + tab_h };
    if (ui->tab_count > 1 && ui->hwnd_tab) {
        MoveWindow(ui->hwnd_tab, work_x, cur_y, work_w, tab_h, TRUE);
        ShowWindow(ui->hwnd_tab, SW_SHOW);
        RECT rc_disp = { 0, 0, work_w, tab_h };
        TabCtrl_AdjustRect(ui->hwnd_tab, FALSE, &rc_disp);
        rc_inner.left   = work_x + rc_disp.left + 6;
        rc_inner.top    = cur_y + rc_disp.top + 6;
        rc_inner.right  = work_x + rc_disp.right - 6;
        rc_inner.bottom = cur_y + rc_disp.bottom - 6;
    } else if (ui->hwnd_tab) {
        ShowWindow(ui->hwnd_tab, SW_HIDE);
    }

    relayout_tab_contents(ui, &rc_inner);
    InvalidateRect(ui->hwnd_main, NULL, TRUE);
}

/* ============================================================================
 * Оконная процедура левой панели (Sidebar) и главного окна
 * ============================================================================ */

static void handle_control_command(LabUI *ui, int cid, int notify_code) {
    if (cid == ID_DEVBAR_REFRESH && notify_code == BN_CLICKED) {
        devbar_refresh_list(ui);
        LabUI_Logf(ui, "Список устройств E-502 обновлён.");
        return;
    }
    if (cid == ID_DEVBAR_CONNECT && notify_code == BN_CLICKED) {
        devbar_toggle_connect(ui);
        return;
    }
    if (cid == ID_DEVBAR_LED && notify_code == BN_CLICKED) {
        if (ui->dev && ui->dev->is_connected) {
            int err = E502_StandBlinkLed(ui->dev);
            if (err == X502_ERR_OK) LabUI_Logf(ui, "Светодиод LED1 модуля E-502 мигнул.");
            else LabUI_Logf(ui, "Ошибка LED: %s", E502_StandErrorStr(err));
        }
        return;
    }
    if (cid == ID_DEVBAR_THEME && notify_code == BN_CLICKED) {
        LabUI_SetTheme(ui, (ui->theme == LABUI_THEME_LIGHT) ? LABUI_THEME_DARK : LABUI_THEME_LIGHT);
        return;
    }

    bool is_second = false;
    SidebarCtrl *c = find_ctrl(ui, cid, &is_second);
    if (c == NULL) return;

    if (c->kind == CTRL_BUTTON && notify_code == BN_CLICKED && c->cb) {
        c->cb(ui, cid, c->ud);
    } else if (c->kind == CTRL_BUTTON_PAIR && notify_code == BN_CLICKED) {
        if (is_second && c->cb2) c->cb2(ui, cid, c->ud2);
        else if (!is_second && c->cb) c->cb(ui, cid, c->ud);
    } else if (c->kind == CTRL_CHECK && notify_code == BN_CLICKED && c->cb) {
        c->cb(ui, cid, c->ud);
    } else if (c->kind == CTRL_COMBO && notify_code == CBN_SELCHANGE && c->cb) {
        c->cb(ui, cid, c->ud);
    }
}

static LRESULT CALLBACK SidebarWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    LabUI *ui = (LabUI*)(uintptr_t)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_ERASEBKGND:
            if (ui != NULL) {
                HDC hdc = (HDC)wParam;
                RECT rc;
                GetClientRect(hwnd, &rc);
                FillRect(hdc, &rc, ui->brush_panel);
                HPEN pen = CreatePen(PS_SOLID, 1, ui->pal.border);
                HPEN old_p = (HPEN)SelectObject(hdc, pen);
                HBRUSH old_b = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
                Rectangle(hdc, 0, 0, rc.right, rc.bottom);
                SelectObject(hdc, old_b);
                SelectObject(hdc, old_p);
                DeleteObject(pen);
                return 1;
            }
            break;

        case WM_CTLCOLORSTATIC:
            if (ui != NULL) {
                HDC hdc = (HDC)wParam;
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, ui->pal.text_main);
                return (LRESULT)ui->brush_panel;
            }
            break;

        case WM_VSCROLL:
            if (ui != NULL) {
                RECT rc;
                GetClientRect(hwnd, &rc);
                int view_h = rc.bottom - rc.top;
                int max_s = ui->sidebar_content_h - view_h;
                if (max_s < 0) max_s = 0;

                int new_y = ui->sidebar_scroll_y;
                switch (LOWORD(wParam)) {
                    case SB_LINEUP:      new_y -= 24; break;
                    case SB_LINEDOWN:    new_y += 24; break;
                    case SB_PAGEUP:      new_y -= view_h / 2; break;
                    case SB_PAGEDOWN:    new_y += view_h / 2; break;
                    case SB_THUMBTRACK:  new_y = HIWORD(wParam); break;
                    default: break;
                }
                if (new_y < 0) new_y = 0;
                if (new_y > max_s) new_y = max_s;
                if (new_y != ui->sidebar_scroll_y) {
                    int dy = ui->sidebar_scroll_y - new_y;
                    ui->sidebar_scroll_y = new_y;
                    SetScrollPos(hwnd, SB_VERT, new_y, TRUE);
                    ScrollWindowEx(hwnd, 0, dy, NULL, NULL, NULL, NULL,
                                   SW_SCROLLCHILDREN | SW_INVALIDATE | SW_ERASE);
                }
                return 0;
            }
            break;

        case WM_MOUSEWHEEL:
            if (ui != NULL) {
                int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                SendMessageW(hwnd, WM_VSCROLL, (delta > 0) ? SB_LINEUP : SB_LINEDOWN, 0);
                SendMessageW(hwnd, WM_VSCROLL, (delta > 0) ? SB_LINEUP : SB_LINEDOWN, 0);
                return 0;
            }
            break;

        case WM_COMMAND:
            if (ui != NULL) {
                handle_control_command(ui, LOWORD(wParam), HIWORD(wParam));
                return 0;
            }
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void paint_main_window(LabUI *ui, HDC hdc) {
    RECT rc;
    GetClientRect(ui->hwnd_main, &rc);
    FillRect(hdc, &rc, ui->brush_window);

    HPEN pen_border = CreatePen(PS_SOLID, 1, ui->pal.border);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen_border);
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
    HFONT old_font = (HFONT)SelectObject(hdc, ui->font_ui);
    SetBkMode(hdc, TRANSPARENT);

    /* Верхняя панель DeviceBar */
    if (ui->has_devbar) {
        RECT r_bar = { 0, 0, rc.right, LABUI_DEVBAR_HEIGHT };
        HBRUSH br_bar = CreateSolidBrush(ui->pal.accent_bar);
        FillRect(hdc, &r_bar, br_bar);
        DeleteObject(br_bar);
        MoveToEx(hdc, 0, LABUI_DEVBAR_HEIGHT - 1, NULL);
        LineTo(hdc, rc.right, LABUI_DEVBAR_HEIGHT - 1);

        /* Цветной бейдж статуса подключения */
        if (ui->dev_status_rect.right > ui->dev_status_rect.left + 40) {
            HBRUSH br_dot = CreateSolidBrush(ui->dev_status_color);
            SelectObject(hdc, br_dot);
            int cy = (ui->dev_status_rect.top + ui->dev_status_rect.bottom) / 2;
            Ellipse(hdc, ui->dev_status_rect.left + 4, cy - 5,
                    ui->dev_status_rect.left + 14, cy + 5);
            SelectObject(hdc, GetStockObject(NULL_BRUSH));
            DeleteObject(br_dot);

            SelectObject(hdc, ui->font_bold);
            SetTextColor(hdc, ui->pal.text_main);
            wchar_t wst[128];
            utf8_to_wide_buf(ui->dev_status_text, wst, 128);
            RECT r_st = ui->dev_status_rect;
            r_st.left += 20;
            DrawTextW(hdc, wst, -1, &r_st, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }

    /* Карточки показателей (KPI) */
    for (int i = 0; i < ui->metric_count; i++) {
        const MetricCard *m = &ui->metrics[i];
        HBRUSH br_card = CreateSolidBrush(ui->pal.bg_card);
        FillRect(hdc, &m->rect, br_card);
        DeleteObject(br_card);

        /* Верхняя акцентная полоска */
        RECT r_top = { m->rect.left, m->rect.top, m->rect.right, m->rect.top + 4 };
        HBRUSH br_acc = CreateSolidBrush((COLORREF)m->accent_color);
        FillRect(hdc, &r_top, br_acc);
        DeleteObject(br_acc);

        SelectObject(hdc, pen_border);
        SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, m->rect.left, m->rect.top, m->rect.right, m->rect.bottom);

        /* Заголовок карточки */
        SelectObject(hdc, ui->font_plot_small);
        SetTextColor(hdc, ui->pal.text_muted);
        wchar_t wt[128];
        utf8_to_wide_buf(m->title, wt, 128);
        RECT rt = { m->rect.left + 10, m->rect.top + 8, m->rect.right - 8, m->rect.top + 26 };
        DrawTextW(hdc, wt, -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        /* Крупное значение */
        SelectObject(hdc, ui->font_metric_val);
        SetTextColor(hdc, ui->pal.text_main);
        wchar_t wv[160];
        utf8_to_wide_buf(m->value, wv, 160);
        RECT rv = { m->rect.left + 10, m->rect.top + 28, m->rect.right - 8, m->rect.bottom - 6 };
        DrawTextW(hdc, wv, -1, &rv, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    /* Строка состояния внизу */
    HBRUSH br_st = CreateSolidBrush(ui->pal.accent_bar);
    FillRect(hdc, &ui->status_rect, br_st);
    DeleteObject(br_st);
    SelectObject(hdc, pen_border);
    MoveToEx(hdc, 0, ui->status_rect.top, NULL);
    LineTo(hdc, rc.right, ui->status_rect.top);

    SelectObject(hdc, ui->font_plot_small);
    SetTextColor(hdc, ui->pal.text_muted);
    wchar_t ws[300];
    utf8_to_wide_buf(ui->status_text, ws, 300);
    RECT r_sb = ui->status_rect;
    r_sb.left += 10;
    r_sb.right -= 10;
    DrawTextW(hdc, ws, -1, &r_sb, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    SelectObject(hdc, old_font);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(pen_border);
}

static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    LabUI *ui = (LabUI*)(uintptr_t)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_GETMINMAXINFO: {
            MINMAXINFO *mmi = (MINMAXINFO*)lParam;
            mmi->ptMinTrackSize.x = 920;
            mmi->ptMinTrackSize.y = 600;
            return 0;
        }
        case WM_SIZE:
            if (ui != NULL) relayout_window(ui);
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (ui != NULL) paint_main_window(ui, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CTLCOLORSTATIC:
            if (ui != NULL) {
                HDC hdc = (HDC)wParam;
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, ui->pal.text_main);
                return (LRESULT)ui->brush_panel;
            }
            break;

        case WM_COMMAND:
            if (ui != NULL) {
                handle_control_command(ui, LOWORD(wParam), HIWORD(wParam));
                return 0;
            }
            break;

        case WM_NOTIFY:
            if (ui != NULL) {
                NMHDR *nm = (NMHDR*)lParam;
                if (nm->idFrom == ID_MAIN_TABCTRL && nm->code == TCN_SELCHANGE) {
                    int sel = TabCtrl_GetCurSel(ui->hwnd_tab);
                    if (sel >= 0 && sel < ui->tab_count) {
                        ui->active_tab = sel;
                        relayout_window(ui);
                    }
                }
            }
            break;

        case WM_TIMER:
            if (ui != NULL && wParam == LABUI_TIMER_ID && ui->timer_cb != NULL) {
                ui->timer_cb(ui, ui->timer_ud);
                return 0;
            }
            break;

        case WM_CLOSE:
            if (ui != NULL && ui->timer_ms > 0) {
                KillTimer(hwnd, LABUI_TIMER_ID);
                ui->timer_ms = 0;
            }
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ============================================================================
 * 1. Создание, тема, DeviceBar, цикл сообщений и удаление
 * ============================================================================ */

static void register_window_classes(HINSTANCE hinst) {
    static bool registered = false;
    if (registered) return;
    registered = true;

    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC  = ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = MainWndProc;
    wc.hInstance     = hinst;
    wc.hCursor       = LoadCursorW(NULL, MAKEINTRESOURCEW(32512)); /* IDC_ARROW */
    wc.lpszClassName = L"LabUIMainWindow";
    RegisterClassExW(&wc);

    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = SidebarWndProc;
    wc.hInstance     = hinst;
    wc.hCursor       = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    wc.lpszClassName = L"LabUISidebar";
    RegisterClassExW(&wc);

    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = PlotWndProc;
    wc.hInstance     = hinst;
    wc.hCursor       = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    wc.lpszClassName = L"LabUIPlotCanvas";
    RegisterClassExW(&wc);
}

LabUI* LabUI_Create(const char *title, int width, int height) {
    HINSTANCE hinst = GetModuleHandleW(NULL);
    register_window_classes(hinst);

    LabUI *ui = (LabUI*)calloc(1, sizeof(LabUI));
    if (ui == NULL) return NULL;

    ui->hinst       = hinst;
    ui->show_log    = true;
    ui->next_ctrl_y = 10;
    snprintf(ui->status_text, sizeof(ui->status_text), "Готово к работе.");
    apply_theme_palette(ui, LABUI_THEME_LIGHT);
    init_fonts(ui);

    if (width  <= 0) width  = 1240;
    if (height <= 0) height = 800;

    wchar_t *wtitle = utf8_to_wide_alloc(title ? title : "Лабораторная работа E-502");
    ui->hwnd_main = CreateWindowExW(
        0, L"LabUIMainWindow", wtitle ? wtitle : L"LabUI",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, width, height,
        NULL, NULL, hinst, NULL
    );
    free(wtitle);
    if (ui->hwnd_main == NULL) {
        destroy_fonts(ui);
        free(ui);
        return NULL;
    }
    SetWindowLongPtrW(ui->hwnd_main, GWLP_USERDATA, (LONG_PTR)(uintptr_t)ui);

    /* Левая панель управления с вертикальной прокруткой */
    ui->hwnd_sidebar = CreateWindowExW(
        0, L"LabUISidebar", L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN,
        0, 0, LABUI_SIDEBAR_WIDTH, 400,
        ui->hwnd_main, NULL, hinst, NULL
    );
    SetWindowLongPtrW(ui->hwnd_sidebar, GWLP_USERDATA, (LONG_PTR)(uintptr_t)ui);

    /* Вкладки */
    ui->hwnd_tab = CreateWindowExW(
        0, WC_TABCONTROLW, L"",
        WS_CHILD | WS_CLIPSIBLINGS,
        0, 0, 400, 400,
        ui->hwnd_main, (HMENU)(uintptr_t)ID_MAIN_TABCTRL, hinst, NULL
    );
    SendMessageW(ui->hwnd_tab, WM_SETFONT, (WPARAM)ui->font_bold, TRUE);

    /* Журнал событий */
    ui->hwnd_log = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
        0, 0, 400, LABUI_LOG_HEIGHT,
        ui->hwnd_main, (HMENU)(uintptr_t)ID_MAIN_LOGEDIT, hinst, NULL
    );
    SendMessageW(ui->hwnd_log, WM_SETFONT, (WPARAM)ui->font_mono, TRUE);

    return ui;
}

void LabUI_SetTheme(LabUI *ui, LabUI_Theme theme) {
    if (ui == NULL) return;
    apply_theme_palette(ui, theme);
    if (ui->hwnd_dev_theme) {
        SetWindowTextW(ui->hwnd_dev_theme,
                       (theme == LABUI_THEME_LIGHT) ? L"Тема: Светлая" : L"Тема: Тёмная");
    }
    for (int i = 0; i < ui->plot_count; i++) {
        if (ui->plots[i].hwnd) InvalidateRect(ui->plots[i].hwnd, NULL, TRUE);
    }
    if (ui->hwnd_sidebar) InvalidateRect(ui->hwnd_sidebar, NULL, TRUE);
    if (ui->hwnd_main)    InvalidateRect(ui->hwnd_main, NULL, TRUE);
}

void LabUI_EnableDeviceBar(LabUI *ui, E502_StandDevice *dev,
                           LabUI_DeviceCallback on_change, void *user_data) {
    if (ui == NULL || dev == NULL || ui->has_devbar) return;

    ui->has_devbar = true;
    ui->dev        = dev;
    ui->dev_cb     = on_change;
    ui->dev_ud     = user_data;

    ui->hwnd_dev_label = CreateWindowExW(0, L"STATIC", L"E-502:",
        WS_CHILD | WS_VISIBLE, 0, 0, 50, 22, ui->hwnd_main, NULL, ui->hinst, NULL);
    SendMessageW(ui->hwnd_dev_label, WM_SETFONT, (WPARAM)ui->font_bold, TRUE);

    ui->hwnd_dev_combo = CreateWindowExW(0, L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        0, 0, 175, 220, ui->hwnd_main, (HMENU)(uintptr_t)ID_DEVBAR_COMBO, ui->hinst, NULL);
    SendMessageW(ui->hwnd_dev_combo, WM_SETFONT, (WPARAM)ui->font_ui, TRUE);

    ui->hwnd_dev_refresh = CreateWindowExW(0, L"BUTTON", L"Обновить",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, 0, 86, 28, ui->hwnd_main, (HMENU)(uintptr_t)ID_DEVBAR_REFRESH, ui->hinst, NULL);
    SendMessageW(ui->hwnd_dev_refresh, WM_SETFONT, (WPARAM)ui->font_ui, TRUE);

    ui->hwnd_dev_connect = CreateWindowExW(0, L"BUTTON", L"Подключить",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, 0, 108, 28, ui->hwnd_main, (HMENU)(uintptr_t)ID_DEVBAR_CONNECT, ui->hinst, NULL);
    SendMessageW(ui->hwnd_dev_connect, WM_SETFONT, (WPARAM)ui->font_bold, TRUE);

    ui->hwnd_dev_led = CreateWindowExW(0, L"BUTTON", L"LED",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, 0, 54, 28, ui->hwnd_main, (HMENU)(uintptr_t)ID_DEVBAR_LED, ui->hinst, NULL);
    SendMessageW(ui->hwnd_dev_led, WM_SETFONT, (WPARAM)ui->font_ui, TRUE);

    ui->hwnd_dev_theme = CreateWindowExW(0, L"BUTTON",
        (ui->theme == LABUI_THEME_LIGHT) ? L"Тема: Светлая" : L"Тема: Тёмная",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, 0, 122, 28, ui->hwnd_main, (HMENU)(uintptr_t)ID_DEVBAR_THEME, ui->hinst, NULL);
    SendMessageW(ui->hwnd_dev_theme, WM_SETFONT, (WPARAM)ui->font_ui, TRUE);

    devbar_refresh_list(ui);
    devbar_update_ui_state(ui);
    relayout_window(ui);
}

bool LabUI_AutoConnectDevice(LabUI *ui, bool prefer_sim) {
    if (ui == NULL || !ui->has_devbar || ui->dev == NULL) return false;
    if (ui->dev->is_connected) return true;

    devbar_refresh_list(ui);
    int cnt = (int)SendMessageW(ui->hwnd_dev_combo, CB_GETCOUNT, 0, 0);
    int target_idx = 0;

    for (int i = 0; i < cnt; i++) {
        wchar_t ws[64] = {0};
        char ser[64] = {0};
        SendMessageW(ui->hwnd_dev_combo, CB_GETLBTEXT, (WPARAM)i, (LPARAM)ws);
        wide_to_utf8_buf(ws, ser, sizeof(ser));
        bool is_sim = E502_SimIsSerialSimulated(ser);
        if (prefer_sim && is_sim) { target_idx = i; break; }
        if (!prefer_sim && !is_sim) { target_idx = i; break; }
    }
    SendMessageW(ui->hwnd_dev_combo, CB_SETCURSEL, (WPARAM)target_idx, 0);
    devbar_toggle_connect(ui);
    return ui->dev->is_connected;
}

int LabUI_Run(LabUI *ui) {
    if (ui == NULL || ui->hwnd_main == NULL) return -1;
    relayout_window(ui);
    ShowWindow(ui->hwnd_main, SW_SHOW);
    UpdateWindow(ui->hwnd_main);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(ui->hwnd_main, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return (int)msg.wParam;
}

void LabUI_Destroy(LabUI *ui) {
    if (ui == NULL) return;
    for (int i = 0; i < ui->plot_count; i++) {
        for (uint32_t s = 0; s < LABUI_MAX_SERIES; s++) {
            free(ui->plots[i].series[s].xs);
            free(ui->plots[i].series[s].ys);
        }
    }
    destroy_fonts(ui);
    free(ui);
}

/* ============================================================================
 * 2. Контролы левой панели управления
 * ============================================================================ */

static void advance_sidebar_y(LabUI *ui, int dy) {
    ui->next_ctrl_y += dy;
    ui->sidebar_content_h = ui->next_ctrl_y + 12;
    update_sidebar_scroll(ui);
}

void LabUI_AddSection(LabUI *ui, const char *title) {
    if (ui == NULL || ui->ctrl_count >= LABUI_MAX_CONTROLS) return;
    if (ui->ctrl_count > 0) ui->next_ctrl_y += 6;

    int y = ui->next_ctrl_y - ui->sidebar_scroll_y;
    wchar_t *wt = utf8_to_wide_alloc(title ? title : "");
    HWND hw = CreateWindowExW(0, L"STATIC", wt ? wt : L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        12, y, LABUI_SIDEBAR_WIDTH - 40, 20,
        ui->hwnd_sidebar, NULL, ui->hinst, NULL);
    free(wt);
    SendMessageW(hw, WM_SETFONT, (WPARAM)ui->font_section, TRUE);

    SidebarCtrl *c = &ui->ctrls[ui->ctrl_count++];
    c->kind   = CTRL_SECTION;
    c->hwnd   = hw;
    c->y_pos  = ui->next_ctrl_y;
    c->height = 24;
    advance_sidebar_y(ui, 24);
}

void LabUI_AddLabel(LabUI *ui, int ctrl_id, const char *text) {
    if (ui == NULL || ui->ctrl_count >= LABUI_MAX_CONTROLS) return;
    int y = ui->next_ctrl_y - ui->sidebar_scroll_y;
    wchar_t *wt = utf8_to_wide_alloc(text ? text : "");
    HWND hw = CreateWindowExW(0, L"STATIC", wt ? wt : L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        12, y, LABUI_SIDEBAR_WIDTH - 40, 34,
        ui->hwnd_sidebar, (HMENU)(uintptr_t)(ctrl_id > 0 ? ctrl_id : 0), ui->hinst, NULL);
    free(wt);
    SendMessageW(hw, WM_SETFONT, (WPARAM)ui->font_plot_small, TRUE);

    SidebarCtrl *c = &ui->ctrls[ui->ctrl_count++];
    c->kind   = CTRL_LABEL;
    c->id     = ctrl_id;
    c->hwnd   = hw;
    c->y_pos  = ui->next_ctrl_y;
    c->height = 36;
    advance_sidebar_y(ui, 36);
}

void LabUI_AddNumber(LabUI *ui, int ctrl_id, const char *label,
                     double default_value, int decimals) {
    if (ui == NULL || ui->ctrl_count >= LABUI_MAX_CONTROLS) return;
    if (decimals < 0) decimals = 0;
    if (decimals > 6) decimals = 6;

    char val_str[64];
    snprintf(val_str, sizeof(val_str), "%.*f", decimals, default_value);

    int y = ui->next_ctrl_y - ui->sidebar_scroll_y;
    int inner_w = LABUI_SIDEBAR_WIDTH - 40;
    int lbl_w = 148;
    int edt_w = inner_w - lbl_w - 6;

    wchar_t *wl = utf8_to_wide_alloc(label ? label : "");
    HWND hl = CreateWindowExW(0, L"STATIC", wl ? wl : L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        12, y + 3, lbl_w, 20, ui->hwnd_sidebar, NULL, ui->hinst, NULL);
    free(wl);
    SendMessageW(hl, WM_SETFONT, (WPARAM)ui->font_ui, TRUE);

    wchar_t *wv = utf8_to_wide_alloc(val_str);
    HWND he = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", wv ? wv : L"0",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_RIGHT,
        12 + lbl_w + 6, y, edt_w, 24,
        ui->hwnd_sidebar, (HMENU)(uintptr_t)ctrl_id, ui->hinst, NULL);
    free(wv);
    SendMessageW(he, WM_SETFONT, (WPARAM)ui->font_ui, TRUE);

    SidebarCtrl *c = &ui->ctrls[ui->ctrl_count++];
    c->kind       = CTRL_NUMBER;
    c->id         = ctrl_id;
    c->hwnd_label = hl;
    c->hwnd       = he;
    c->y_pos      = ui->next_ctrl_y;
    c->height     = 30;
    advance_sidebar_y(ui, 30);
}

void LabUI_AddText(LabUI *ui, int ctrl_id, const char *label, const char *default_text) {
    if (ui == NULL || ui->ctrl_count >= LABUI_MAX_CONTROLS) return;
    int y = ui->next_ctrl_y - ui->sidebar_scroll_y;
    int inner_w = LABUI_SIDEBAR_WIDTH - 40;

    wchar_t *wl = utf8_to_wide_alloc(label ? label : "");
    HWND hl = CreateWindowExW(0, L"STATIC", wl ? wl : L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        12, y, inner_w, 18, ui->hwnd_sidebar, NULL, ui->hinst, NULL);
    free(wl);
    SendMessageW(hl, WM_SETFONT, (WPARAM)ui->font_ui, TRUE);

    wchar_t *wv = utf8_to_wide_alloc(default_text ? default_text : "");
    HWND he = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", wv ? wv : L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        12, y + 19, inner_w, 24,
        ui->hwnd_sidebar, (HMENU)(uintptr_t)ctrl_id, ui->hinst, NULL);
    free(wv);
    SendMessageW(he, WM_SETFONT, (WPARAM)ui->font_ui, TRUE);

    SidebarCtrl *c = &ui->ctrls[ui->ctrl_count++];
    c->kind       = CTRL_TEXT;
    c->id         = ctrl_id;
    c->hwnd_label = hl;
    c->hwnd       = he;
    c->y_pos      = ui->next_ctrl_y;
    c->height     = 49;
    advance_sidebar_y(ui, 49);
}

void LabUI_AddCombo(LabUI *ui, int ctrl_id, const char *label,
                    const char *const *items, int item_count, int default_index,
                    LabUI_EventCallback on_change, void *user_data) {
    if (ui == NULL || ui->ctrl_count >= LABUI_MAX_CONTROLS) return;
    int y = ui->next_ctrl_y - ui->sidebar_scroll_y;
    int inner_w = LABUI_SIDEBAR_WIDTH - 40;

    wchar_t *wl = utf8_to_wide_alloc(label ? label : "");
    HWND hl = CreateWindowExW(0, L"STATIC", wl ? wl : L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        12, y, inner_w, 18, ui->hwnd_sidebar, NULL, ui->hinst, NULL);
    free(wl);
    SendMessageW(hl, WM_SETFONT, (WPARAM)ui->font_ui, TRUE);

    HWND hc = CreateWindowExW(0, L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
        12, y + 19, inner_w, 220,
        ui->hwnd_sidebar, (HMENU)(uintptr_t)ctrl_id, ui->hinst, NULL);
    SendMessageW(hc, WM_SETFONT, (WPARAM)ui->font_ui, TRUE);

    if (items != NULL && item_count > 0) {
        for (int i = 0; i < item_count; i++) {
            wchar_t *wi = utf8_to_wide_alloc(items[i] ? items[i] : "");
            if (wi) {
                SendMessageW(hc, CB_ADDSTRING, 0, (LPARAM)wi);
                free(wi);
            }
        }
        if (default_index < 0 || default_index >= item_count) default_index = 0;
        SendMessageW(hc, CB_SETCURSEL, (WPARAM)default_index, 0);
    }

    SidebarCtrl *c = &ui->ctrls[ui->ctrl_count++];
    c->kind       = CTRL_COMBO;
    c->id         = ctrl_id;
    c->hwnd_label = hl;
    c->hwnd       = hc;
    c->cb         = on_change;
    c->ud         = user_data;
    c->y_pos      = ui->next_ctrl_y;
    c->height     = 50;
    advance_sidebar_y(ui, 50);
}

void LabUI_AddCheck(LabUI *ui, int ctrl_id, const char *label, bool default_checked,
                    LabUI_EventCallback on_change, void *user_data) {
    if (ui == NULL || ui->ctrl_count >= LABUI_MAX_CONTROLS) return;
    int y = ui->next_ctrl_y - ui->sidebar_scroll_y;
    int inner_w = LABUI_SIDEBAR_WIDTH - 40;

    wchar_t *wl = utf8_to_wide_alloc(label ? label : "");
    HWND hw = CreateWindowExW(0, L"BUTTON", wl ? wl : L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        12, y, inner_w, 22,
        ui->hwnd_sidebar, (HMENU)(uintptr_t)ctrl_id, ui->hinst, NULL);
    free(wl);
    SendMessageW(hw, WM_SETFONT, (WPARAM)ui->font_ui, TRUE);
    SendMessageW(hw, BM_SETCHECK, default_checked ? BST_CHECKED : BST_UNCHECKED, 0);

    SidebarCtrl *c = &ui->ctrls[ui->ctrl_count++];
    c->kind   = CTRL_CHECK;
    c->id     = ctrl_id;
    c->hwnd   = hw;
    c->cb     = on_change;
    c->ud     = user_data;
    c->y_pos  = ui->next_ctrl_y;
    c->height = 26;
    advance_sidebar_y(ui, 26);
}

void LabUI_AddButton(LabUI *ui, int ctrl_id, const char *label, LabUI_ButtonStyle style,
                     LabUI_EventCallback on_click, void *user_data) {
    if (ui == NULL || ui->ctrl_count >= LABUI_MAX_CONTROLS) return;
    int y = ui->next_ctrl_y - ui->sidebar_scroll_y;
    int inner_w = LABUI_SIDEBAR_WIDTH - 40;

    wchar_t *wl = utf8_to_wide_alloc(label ? label : "Кнопка");
    HWND hw = CreateWindowExW(0, L"BUTTON", wl ? wl : L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        12, y, inner_w, 30,
        ui->hwnd_sidebar, (HMENU)(uintptr_t)ctrl_id, ui->hinst, NULL);
    free(wl);
    SendMessageW(hw, WM_SETFONT,
                 (WPARAM)((style == LABUI_BTN_PRIMARY || style == LABUI_BTN_SUCCESS) ? ui->font_bold : ui->font_ui),
                 TRUE);

    SidebarCtrl *c = &ui->ctrls[ui->ctrl_count++];
    c->kind   = CTRL_BUTTON;
    c->id     = ctrl_id;
    c->hwnd   = hw;
    c->style  = style;
    c->cb     = on_click;
    c->ud     = user_data;
    c->y_pos  = ui->next_ctrl_y;
    c->height = 36;
    advance_sidebar_y(ui, 36);
}

void LabUI_AddButtonPair(LabUI *ui,
                         int id_left,  const char *label_left,  LabUI_ButtonStyle style_left,
                         LabUI_EventCallback cb_left,  void *ud_left,
                         int id_right, const char *label_right, LabUI_ButtonStyle style_right,
                         LabUI_EventCallback cb_right, void *ud_right) {
    if (ui == NULL || ui->ctrl_count >= LABUI_MAX_CONTROLS) return;
    int y = ui->next_ctrl_y - ui->sidebar_scroll_y;
    int inner_w = LABUI_SIDEBAR_WIDTH - 40;
    int half_w = (inner_w - 6) / 2;

    wchar_t *wl1 = utf8_to_wide_alloc(label_left ? label_left : "");
    HWND h1 = CreateWindowExW(0, L"BUTTON", wl1 ? wl1 : L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        12, y, half_w, 30,
        ui->hwnd_sidebar, (HMENU)(uintptr_t)id_left, ui->hinst, NULL);
    free(wl1);
    SendMessageW(h1, WM_SETFONT,
                 (WPARAM)((style_left == LABUI_BTN_PRIMARY || style_left == LABUI_BTN_SUCCESS) ? ui->font_bold : ui->font_ui),
                 TRUE);

    wchar_t *wl2 = utf8_to_wide_alloc(label_right ? label_right : "");
    HWND h2 = CreateWindowExW(0, L"BUTTON", wl2 ? wl2 : L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        12 + half_w + 6, y, inner_w - half_w - 6, 30,
        ui->hwnd_sidebar, (HMENU)(uintptr_t)id_right, ui->hinst, NULL);
    free(wl2);
    SendMessageW(h2, WM_SETFONT,
                 (WPARAM)((style_right == LABUI_BTN_PRIMARY || style_right == LABUI_BTN_SUCCESS) ? ui->font_bold : ui->font_ui),
                 TRUE);

    SidebarCtrl *c = &ui->ctrls[ui->ctrl_count++];
    c->kind   = CTRL_BUTTON_PAIR;
    c->id     = id_left;
    c->id2    = id_right;
    c->hwnd   = h1;
    c->hwnd2  = h2;
    c->style  = style_left;
    c->style2 = style_right;
    c->cb     = cb_left;
    c->ud     = ud_left;
    c->cb2    = cb_right;
    c->ud2    = ud_right;
    c->y_pos  = ui->next_ctrl_y;
    c->height = 36;
    advance_sidebar_y(ui, 36);
}

double LabUI_GetNumber(const LabUI *ui, int ctrl_id, double default_val) {
    char buf[128];
    if (!LabUI_GetText(ui, ctrl_id, buf, sizeof(buf))) return default_val;
    /* Поддержка русской запятой как десятичного разделителя */
    for (char *p = buf; *p; p++) {
        if (*p == ',') *p = '.';
    }
    char *endp = NULL;
    double val = strtod(buf, &endp);
    if (endp == buf || !isfinite(val)) return default_val;
    return val;
}

void LabUI_SetNumber(LabUI *ui, int ctrl_id, double value, int decimals) {
    if (decimals < 0) decimals = 0;
    if (decimals > 6) decimals = 6;
    char buf[64];
    snprintf(buf, sizeof(buf), "%.*f", decimals, value);
    LabUI_SetText(ui, ctrl_id, buf);
}

bool LabUI_GetText(const LabUI *ui, int ctrl_id, char *out_buf, size_t buf_size) {
    if (out_buf == NULL || buf_size == 0) return false;
    out_buf[0] = '\0';
    bool is2 = false;
    SidebarCtrl *c = find_ctrl(ui, ctrl_id, &is2);
    if (c == NULL) return false;
    HWND hw = is2 ? c->hwnd2 : c->hwnd;
    if (hw == NULL) return false;

    wchar_t wbuf[512];
    GetWindowTextW(hw, wbuf, 512);
    wide_to_utf8_buf(wbuf, out_buf, buf_size);
    return true;
}

void LabUI_SetText(LabUI *ui, int ctrl_id, const char *text) {
    bool is2 = false;
    SidebarCtrl *c = find_ctrl(ui, ctrl_id, &is2);
    if (c == NULL) return;
    HWND hw = is2 ? c->hwnd2 : c->hwnd;
    if (hw == NULL) return;
    wchar_t *wt = utf8_to_wide_alloc(text ? text : "");
    if (wt) {
        SetWindowTextW(hw, wt);
        free(wt);
    }
}

int LabUI_GetCombo(const LabUI *ui, int ctrl_id) {
    SidebarCtrl *c = find_ctrl(ui, ctrl_id, NULL);
    if (c == NULL || c->kind != CTRL_COMBO || c->hwnd == NULL) return -1;
    return (int)SendMessageW(c->hwnd, CB_GETCURSEL, 0, 0);
}

void LabUI_SetCombo(LabUI *ui, int ctrl_id, int index) {
    SidebarCtrl *c = find_ctrl(ui, ctrl_id, NULL);
    if (c == NULL || c->kind != CTRL_COMBO || c->hwnd == NULL) return;
    SendMessageW(c->hwnd, CB_SETCURSEL, (WPARAM)index, 0);
}

bool LabUI_GetCheck(const LabUI *ui, int ctrl_id) {
    SidebarCtrl *c = find_ctrl(ui, ctrl_id, NULL);
    if (c == NULL || c->kind != CTRL_CHECK || c->hwnd == NULL) return false;
    return (SendMessageW(c->hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED);
}

void LabUI_SetCheck(LabUI *ui, int ctrl_id, bool checked) {
    SidebarCtrl *c = find_ctrl(ui, ctrl_id, NULL);
    if (c == NULL || c->kind != CTRL_CHECK || c->hwnd == NULL) return;
    SendMessageW(c->hwnd, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
}

void LabUI_SetEnabled(LabUI *ui, int ctrl_id, bool enabled) {
    bool is2 = false;
    SidebarCtrl *c = find_ctrl(ui, ctrl_id, &is2);
    if (c == NULL) return;
    HWND hw = is2 ? c->hwnd2 : c->hwnd;
    if (hw != NULL) EnableWindow(hw, enabled ? TRUE : FALSE);
}

/* ============================================================================
 * 3. Карточки показателей (KPI-метрики)
 * ============================================================================ */

void LabUI_AddMetric(LabUI *ui, int metric_id, const char *title,
                     const char *initial_val, uint32_t accent_color) {
    if (ui == NULL || metric_id <= 0 || ui->metric_count >= LABUI_MAX_METRICS) return;
    MetricCard *m = &ui->metrics[ui->metric_count++];
    m->id           = metric_id;
    m->accent_color = accent_color ? accent_color : LABUI_COLOR_BLUE;
    snprintf(m->title, sizeof(m->title), "%s", title ? title : "");
    snprintf(m->value, sizeof(m->value), "%s", initial_val ? initial_val : "---");
    relayout_window(ui);
}

void LabUI_SetMetric(LabUI *ui, int metric_id, const char *value_text) {
    MetricCard *m = find_metric(ui, metric_id);
    if (m == NULL) return;
    snprintf(m->value, sizeof(m->value), "%s", value_text ? value_text : "");
    if (ui->hwnd_main) InvalidateRect(ui->hwnd_main, &m->rect, FALSE);
}

void LabUI_SetMetricf(LabUI *ui, int metric_id, const char *fmt, ...) {
    if (fmt == NULL) return;
    char buf[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    LabUI_SetMetric(ui, metric_id, buf);
}

/* ============================================================================
 * 4. Вкладки, графики и таблицы
 * ============================================================================ */

int LabUI_AddTab(LabUI *ui, const char *title) {
    if (ui == NULL || ui->tab_count >= (int)LABUI_MAX_TABS) return -1;
    int idx = ui->tab_count++;
    snprintf(ui->tabs[idx].title, sizeof(ui->tabs[idx].title), "%s", title ? title : "Вкладка");
    ui->tabs[idx].item_count = 0;

    wchar_t *wt = utf8_to_wide_alloc(ui->tabs[idx].title);
    TCITEMW tie;
    memset(&tie, 0, sizeof(tie));
    tie.mask    = TCIF_TEXT;
    tie.pszText = wt ? wt : L"Tab";
    SendMessageW(ui->hwnd_tab, TCM_INSERTITEMW, (WPARAM)idx, (LPARAM)&tie);
    free(wt);

    if (idx == 0) {
        ui->active_tab = 0;
        TabCtrl_SetCurSel(ui->hwnd_tab, 0);
    }
    relayout_window(ui);
    return idx;
}

void LabUI_SelectTab(LabUI *ui, int tab_index) {
    if (ui == NULL || tab_index < 0 || tab_index >= ui->tab_count) return;
    ui->active_tab = tab_index;
    TabCtrl_SetCurSel(ui->hwnd_tab, tab_index);
    relayout_window(ui);
}

void LabUI_AddPlot(LabUI *ui, int tab_index, int plot_id,
                   const char *title, const char *x_label, const char *y_label,
                   int layout_weight) {
    if (ui == NULL || tab_index < 0 || tab_index >= ui->tab_count ||
        plot_id <= 0 || ui->plot_count >= LABUI_MAX_PLOTS) return;
    TabPage *tp = &ui->tabs[tab_index];
    if (tp->item_count >= LABUI_MAX_TAB_ITEMS) return;

    int pidx = ui->plot_count++;
    PlotWidget *pw = &ui->plots[pidx];
    memset(pw, 0, sizeof(*pw));
    pw->id        = plot_id;
    pw->tab_index = tab_index;
    pw->weight    = (layout_weight > 0) ? layout_weight : 1;
    pw->owner     = ui;
    pw->auto_x    = true;
    pw->auto_y    = true;
    snprintf(pw->title,   sizeof(pw->title),   "%s", title   ? title   : "");
    snprintf(pw->x_label, sizeof(pw->x_label), "%s", x_label ? x_label : "X");
    snprintf(pw->y_label, sizeof(pw->y_label), "%s", y_label ? y_label : "Y");

    pw->hwnd = CreateWindowExW(
        0, L"LabUIPlotCanvas", L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        0, 0, 200, 200, ui->hwnd_main, NULL, ui->hinst, NULL
    );
    SetWindowLongPtrW(pw->hwnd, GWLP_USERDATA, (LONG_PTR)(uintptr_t)pw);

    tp->items[tp->item_count++] = (TabItemRef){ TAB_ITEM_PLOT, pidx };
    relayout_window(ui);
}

void LabUI_PlotClear(LabUI *ui, int plot_id) {
    PlotWidget *pw = find_plot(ui, plot_id);
    if (pw == NULL) return;
    for (uint32_t s = 0; s < LABUI_MAX_SERIES; s++) {
        pw->series[s].active = false;
        pw->series[s].count  = 0;
    }
    if (pw->hwnd) InvalidateRect(pw->hwnd, NULL, FALSE);
}

void LabUI_PlotSetSeries(LabUI *ui, int plot_id, uint32_t series_idx, const char *name,
                         const double *xs, const double *ys, uint32_t count,
                         uint32_t color, LabUI_SeriesStyle style) {
    PlotWidget *pw = find_plot(ui, plot_id);
    if (pw == NULL || series_idx >= LABUI_MAX_SERIES) return;

    PlotSeries *ps = &pw->series[series_idx];
    if (count == 0 || ys == NULL) {
        ps->active = false;
        ps->count  = 0;
        if (pw->hwnd) InvalidateRect(pw->hwnd, NULL, FALSE);
        return;
    }

    if (count > ps->capacity) {
        double *new_xs = (double*)realloc(ps->xs, (size_t)count * sizeof(double));
        double *new_ys = (double*)realloc(ps->ys, (size_t)count * sizeof(double));
        if (new_xs == NULL || new_ys == NULL) {
            if (new_xs) ps->xs = new_xs;
            if (new_ys) ps->ys = new_ys;
            return;
        }
        ps->xs = new_xs;
        ps->ys = new_ys;
        ps->capacity = count;
    }

    if (xs != NULL) {
        memcpy(ps->xs, xs, (size_t)count * sizeof(double));
    } else {
        for (uint32_t i = 0; i < count; i++) ps->xs[i] = (double)i;
    }
    memcpy(ps->ys, ys, (size_t)count * sizeof(double));

    ps->count  = count;
    ps->active = true;
    ps->color  = color ? color : LABUI_COLOR_BLUE;
    ps->style  = style;
    snprintf(ps->name, sizeof(ps->name), "%s", name ? name : "");

    if (pw->hwnd) InvalidateRect(pw->hwnd, NULL, FALSE);
}

void LabUI_PlotSetWaveform(LabUI *ui, int plot_id, uint32_t series_idx, const char *name,
                           const double *volts, uint32_t frames, double sample_rate_hz,
                           uint32_t color) {
    if (volts == NULL || frames == 0) {
        LabUI_PlotSetSeries(ui, plot_id, series_idx, name, NULL, NULL, 0, color, LABUI_SERIES_LINE);
        return;
    }
    double *ts = (double*)malloc((size_t)frames * sizeof(double));
    if (ts == NULL) return;
    double dt = (sample_rate_hz > 0.0) ? (1.0 / sample_rate_hz) : 1.0;
    for (uint32_t i = 0; i < frames; i++) ts[i] = (double)i * dt;
    LabUI_PlotSetSeries(ui, plot_id, series_idx, name, ts, volts, frames, color, LABUI_SERIES_LINE);
    free(ts);
}

void LabUI_PlotSetYLimits(LabUI *ui, int plot_id, bool auto_y, double y_min, double y_max) {
    PlotWidget *pw = find_plot(ui, plot_id);
    if (pw == NULL) return;
    pw->auto_y = auto_y;
    pw->y_min  = y_min;
    pw->y_max  = y_max;
    if (pw->hwnd) InvalidateRect(pw->hwnd, NULL, FALSE);
}

void LabUI_PlotSetXLimits(LabUI *ui, int plot_id, bool auto_x, double x_min, double x_max) {
    PlotWidget *pw = find_plot(ui, plot_id);
    if (pw == NULL) return;
    pw->auto_x = auto_x;
    pw->x_min  = x_min;
    pw->x_max  = x_max;
    if (pw->hwnd) InvalidateRect(pw->hwnd, NULL, FALSE);
}

void LabUI_PlotSetLabels(LabUI *ui, int plot_id,
                         const char *title, const char *x_label, const char *y_label) {
    PlotWidget *pw = find_plot(ui, plot_id);
    if (pw == NULL) return;
    if (title)   snprintf(pw->title,   sizeof(pw->title),   "%s", title);
    if (x_label) snprintf(pw->x_label, sizeof(pw->x_label), "%s", x_label);
    if (y_label) snprintf(pw->y_label, sizeof(pw->y_label), "%s", y_label);
    if (pw->hwnd) InvalidateRect(pw->hwnd, NULL, FALSE);
}

void LabUI_AddTable(LabUI *ui, int tab_index, int table_id,
                    const char *const *col_headers, const int *col_widths, int col_count,
                    int layout_weight) {
    if (ui == NULL || tab_index < 0 || tab_index >= ui->tab_count ||
        table_id <= 0 || col_headers == NULL || col_count <= 0 ||
        col_count > (int)LABUI_MAX_TABLE_COLS || ui->table_count >= LABUI_MAX_TABLES) return;
    TabPage *tp = &ui->tabs[tab_index];
    if (tp->item_count >= LABUI_MAX_TAB_ITEMS) return;

    int tidx = ui->table_count++;
    TableWidget *tw = &ui->tables[tidx];
    memset(tw, 0, sizeof(*tw));
    tw->id        = table_id;
    tw->tab_index = tab_index;
    tw->weight    = (layout_weight > 0) ? layout_weight : 1;
    tw->col_count = col_count;

    tw->hwnd = CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL,
        0, 0, 200, 200, ui->hwnd_main, (HMENU)(uintptr_t)table_id, ui->hinst, NULL
    );
    SendMessageW(tw->hwnd, WM_SETFONT, (WPARAM)ui->font_ui, TRUE);
    ListView_SetExtendedListViewStyle(tw->hwnd,
        LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);

    for (int c = 0; c < col_count; c++) {
        snprintf(tw->col_headers[c], sizeof(tw->col_headers[c]), "%s",
                 col_headers[c] ? col_headers[c] : "");
        wchar_t *wh = utf8_to_wide_alloc(tw->col_headers[c]);
        LVCOLUMNW lvc;
        memset(&lvc, 0, sizeof(lvc));
        lvc.mask    = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        lvc.cx      = (col_widths && col_widths[c] > 0) ? col_widths[c] : 120;
        lvc.pszText = wh ? wh : L"";
        lvc.iSubItem = c;
        SendMessageW(tw->hwnd, LVM_INSERTCOLUMNW, (WPARAM)c, (LPARAM)&lvc);
        free(wh);
    }

    tp->items[tp->item_count++] = (TabItemRef){ TAB_ITEM_TABLE, tidx };
    relayout_window(ui);
}

int LabUI_TableAddRow(LabUI *ui, int table_id, const char *const *cells, int cell_count) {
    TableWidget *tw = find_table(ui, table_id);
    if (tw == NULL || tw->hwnd == NULL || cells == NULL || cell_count <= 0) return -1;

    int row_idx = (int)SendMessageW(tw->hwnd, LVM_GETITEMCOUNT, 0, 0);
    wchar_t *w0 = utf8_to_wide_alloc(cells[0] ? cells[0] : "");
    LVITEMW lvi;
    memset(&lvi, 0, sizeof(lvi));
    lvi.mask    = LVIF_TEXT;
    lvi.iItem   = row_idx;
    lvi.iSubItem = 0;
    lvi.pszText = w0 ? w0 : L"";
    int inserted = (int)SendMessageW(tw->hwnd, LVM_INSERTITEMW, 0, (LPARAM)&lvi);
    free(w0);
    if (inserted < 0) return -1;

    int limit = (cell_count < tw->col_count) ? cell_count : tw->col_count;
    for (int c = 1; c < limit; c++) {
        wchar_t *wc = utf8_to_wide_alloc(cells[c] ? cells[c] : "");
        memset(&lvi, 0, sizeof(lvi));
        lvi.iSubItem = c;
        lvi.pszText  = wc ? wc : L"";
        SendMessageW(tw->hwnd, LVM_SETITEMTEXTW, (WPARAM)inserted, (LPARAM)&lvi);
        free(wc);
    }
    SendMessageW(tw->hwnd, LVM_ENSUREVISIBLE, (WPARAM)inserted, FALSE);
    return inserted;
}

void LabUI_TableClear(LabUI *ui, int table_id) {
    TableWidget *tw = find_table(ui, table_id);
    if (tw == NULL || tw->hwnd == NULL) return;
    SendMessageW(tw->hwnd, LVM_DELETEALLITEMS, 0, 0);
}

int LabUI_TableRowCount(const LabUI *ui, int table_id) {
    TableWidget *tw = find_table(ui, table_id);
    if (tw == NULL || tw->hwnd == NULL) return 0;
    return (int)SendMessageW(tw->hwnd, LVM_GETITEMCOUNT, 0, 0);
}

static void write_csv_cell(FILE *fp, const char *s) {
    if (s == NULL) s = "";
    bool need_quotes = (strchr(s, ';') != NULL || strchr(s, '"') != NULL ||
                        strchr(s, '\n') != NULL || strchr(s, '\r') != NULL);
    if (!need_quotes) {
        fputs(s, fp);
        return;
    }
    fputc('"', fp);
    for (const char *p = s; *p; p++) {
        if (*p == '"') fputc('"', fp);
        fputc(*p, fp);
    }
    fputc('"', fp);
}

bool LabUI_TableExportCsv(const LabUI *ui, int table_id, const char *file_path) {
    TableWidget *tw = find_table(ui, table_id);
    if (tw == NULL || tw->hwnd == NULL || file_path == NULL || file_path[0] == '\0') return false;

    wchar_t *wpath = utf8_to_wide_alloc(file_path);
    FILE *fp = wpath ? _wfopen(wpath, L"wb") : NULL;
    free(wpath);
    if (fp == NULL) return false;

    /* UTF-8 BOM, чтобы Microsoft Excel автоматически распознал кириллицу */
    static const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
    fwrite(bom, 1, 3, fp);

    /* Заголовки колонок */
    for (int c = 0; c < tw->col_count; c++) {
        if (c > 0) fputc(';', fp);
        write_csv_cell(fp, tw->col_headers[c]);
    }
    fputs("\r\n", fp);

    /* Строки таблицы */
    int rows = (int)SendMessageW(tw->hwnd, LVM_GETITEMCOUNT, 0, 0);
    wchar_t wcell[256];
    char cell[512];
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < tw->col_count; c++) {
            if (c > 0) fputc(';', fp);
            LVITEMW lvi;
            memset(&lvi, 0, sizeof(lvi));
            lvi.iSubItem   = c;
            lvi.pszText    = wcell;
            lvi.cchTextMax = 256;
            wcell[0] = L'\0';
            SendMessageW(tw->hwnd, LVM_GETITEMTEXTW, (WPARAM)r, (LPARAM)&lvi);
            wide_to_utf8_buf(wcell, cell, sizeof(cell));
            write_csv_cell(fp, cell);
        }
        fputs("\r\n", fp);
    }

    fclose(fp);
    return true;
}

/* ============================================================================
 * 5. Журнал, строка состояния, таймер и диалоги
 * ============================================================================ */

void LabUI_ShowLogPanel(LabUI *ui, bool show) {
    if (ui == NULL) return;
    ui->show_log = show;
    relayout_window(ui);
}

void LabUI_Logf(LabUI *ui, const char *fmt, ...) {
    if (ui == NULL || ui->hwnd_log == NULL || fmt == NULL) return;

    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    SYSTEMTIME st;
    GetLocalTime(&st);
    char line[600];
    snprintf(line, sizeof(line), "[%02u:%02u:%02u] %s\r\n",
             (unsigned)st.wHour, (unsigned)st.wMinute, (unsigned)st.wSecond, msg);

    wchar_t *wline = utf8_to_wide_alloc(line);
    if (wline == NULL) return;

    int len = GetWindowTextLengthW(ui->hwnd_log);
    if (len > 28000) {
        SendMessageW(ui->hwnd_log, EM_SETSEL, 0, 12000);
        SendMessageW(ui->hwnd_log, EM_REPLACESEL, FALSE, (LPARAM)L"");
        len = GetWindowTextLengthW(ui->hwnd_log);
    }
    SendMessageW(ui->hwnd_log, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    SendMessageW(ui->hwnd_log, EM_REPLACESEL, FALSE, (LPARAM)wline);
    free(wline);
}

void LabUI_LogClear(LabUI *ui) {
    if (ui == NULL || ui->hwnd_log == NULL) return;
    SetWindowTextW(ui->hwnd_log, L"");
}

void LabUI_SetStatusf(LabUI *ui, const char *fmt, ...) {
    if (ui == NULL || fmt == NULL) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(ui->status_text, sizeof(ui->status_text), fmt, ap);
    va_end(ap);
    if (ui->hwnd_main) InvalidateRect(ui->hwnd_main, &ui->status_rect, FALSE);
}

void LabUI_SetTimer(LabUI *ui, uint32_t interval_ms, LabUI_TimerCallback callback, void *user_data) {
    if (ui == NULL || ui->hwnd_main == NULL) return;
    if (ui->timer_ms > 0) {
        KillTimer(ui->hwnd_main, LABUI_TIMER_ID);
        ui->timer_ms = 0;
    }
    ui->timer_cb = callback;
    ui->timer_ud = user_data;
    if (interval_ms > 0 && callback != NULL) {
        ui->timer_ms = interval_ms;
        SetTimer(ui->hwnd_main, LABUI_TIMER_ID, interval_ms, NULL);
    }
}

void LabUI_MsgInfo(LabUI *ui, const char *title, const char *message) {
    wchar_t *wt = utf8_to_wide_alloc(title ? title : "Информация");
    wchar_t *wm = utf8_to_wide_alloc(message ? message : "");
    MessageBoxW(ui ? ui->hwnd_main : NULL, wm ? wm : L"", wt ? wt : L"", MB_OK | MB_ICONINFORMATION);
    free(wt);
    free(wm);
}

void LabUI_MsgError(LabUI *ui, const char *title, const char *message) {
    wchar_t *wt = utf8_to_wide_alloc(title ? title : "Ошибка");
    wchar_t *wm = utf8_to_wide_alloc(message ? message : "");
    MessageBoxW(ui ? ui->hwnd_main : NULL, wm ? wm : L"", wt ? wt : L"", MB_OK | MB_ICONERROR);
    free(wt);
    free(wm);
}

bool LabUI_MsgConfirm(LabUI *ui, const char *title, const char *question) {
    wchar_t *wt = utf8_to_wide_alloc(title ? title : "Подтверждение");
    wchar_t *wm = utf8_to_wide_alloc(question ? question : "");
    int res = MessageBoxW(ui ? ui->hwnd_main : NULL, wm ? wm : L"", wt ? wt : L"",
                          MB_YESNO | MB_ICONQUESTION);
    free(wt);
    free(wm);
    return (res == IDYES);
}

bool LabUI_SaveCsvDialog(LabUI *ui, const char *default_name, char *out_path, size_t out_size) {
    if (out_path == NULL || out_size == 0) return false;
    out_path[0] = '\0';

    wchar_t wfile[512];
    utf8_to_wide_buf(default_name ? default_name : "results.csv", wfile, 512);

    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = ui ? ui->hwnd_main : NULL;
    ofn.lpstrFilter = L"Таблица CSV (Excel) (*.csv)\0*.csv\0Все файлы (*.*)\0*.*\0";
    ofn.lpstrFile   = wfile;
    ofn.nMaxFile    = 512;
    ofn.lpstrDefExt = L"csv";
    ofn.Flags       = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

    if (!GetSaveFileNameW(&ofn)) return false;
    wide_to_utf8_buf(wfile, out_path, out_size);
    return true;
}
