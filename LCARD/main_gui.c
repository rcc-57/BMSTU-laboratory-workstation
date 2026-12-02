#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include "e502_ctrl.h"
#include "e502_sim.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif

#define ID_BTN_SCAN         101
#define ID_CMB_SERIAL       102
#define ID_BTN_CONN_USB     103
#define ID_BTN_CONN_IP      104
#define ID_BTN_DISCONN      105
#define ID_BTN_BLINK        106

#define ID_EDT_CH_CNT       110
#define ID_BTN_CH_CNT       111
#define ID_CMB_LCH          112
#define ID_EDT_PHY          113
#define ID_CMB_MODE         114
#define ID_CMB_RANGE        115
#define ID_EDT_AVG          116
#define ID_BTN_CH_SET       117
#define ID_EDT_PULLUP       118
#define ID_BTN_PULLUP       119
#define ID_BTN_APPLY        120

#define ID_EDT_DAC1         130
#define ID_BTN_DAC1         131
#define ID_EDT_DAC2         132
#define ID_BTN_DAC2         133

#define ID_CMB_SIM_PHY      140
#define ID_CMB_SIM_WAVE     141
#define ID_EDT_SIM_AMP      142
#define ID_EDT_SIM_FREQ     143
#define ID_EDT_SIM_OFFS     144
#define ID_EDT_SIM_NOISE    145
#define ID_BTN_SIM_SET      146

#define ID_BTN_ACQ_RUN      150
#define ID_BTN_ACQ_SINGLE   151
#define ID_BTN_ACQ_CLEAR    152

#define ID_CMB_LANG         160
#define ID_BTN_HELP_DLG     161
#define ID_BTN_HELP_HTML    162

#define ID_EDT_POLL_HZ      170
#define ID_BTN_POLL_HZ      171
#define ID_EDT_ADC_FREQ     172
#define ID_BTN_ADC_FREQ     173

#define ID_EDT_Y_SCALE      180
#define ID_BTN_Y_SCALE_M    181
#define ID_BTN_Y_SCALE_P    182
#define ID_BTN_Y_SCALE_SET  183
#define ID_EDT_Y_OFFS       184
#define ID_BTN_Y_OFFS_M     185
#define ID_BTN_Y_OFFS_P     186
#define ID_BTN_Y_OFFS_SET   187

#define ID_EDT_X_SCALE      190
#define ID_BTN_X_SCALE_M    191
#define ID_BTN_X_SCALE_P    192
#define ID_BTN_X_SCALE_SET  193
#define ID_EDT_X_OFFS       194
#define ID_BTN_X_OFFS_M     195
#define ID_BTN_X_OFFS_P     196
#define ID_BTN_X_OFFS_SET   197
#define ID_BTN_SCOPE_RESET  198
#define ID_BTN_SPECTRUM     199

#define ID_HELP_CLOSE       201
#define ID_HELP_OPEN_HTML   202
#define ID_HELP_NAV_LIST    203
#define ID_HELP_PREV        204
#define ID_HELP_NEXT        205
#define ID_HELP_SHOW_ALL    206

#define ID_SPEC_CMB_CH      301
#define ID_SPEC_CMB_MODE    302
#define ID_SPEC_CMB_FFT     303
#define ID_SPEC_CMB_WIN     304
#define ID_SPEC_CMB_SCALE   305
#define ID_SPEC_CHK_DC      306
#define ID_SPEC_BTN_RESET3D 307
#define ID_SPEC_CMB_CH_OUT  308
#define ID_SPEC_CMB_AVG     309
#define ID_SPEC_BTN_RST_AVG 310
#define ID_SPEC_CMB_FSCALE  311
#define ID_SPEC_EDT_FMIN    312
#define ID_SPEC_EDT_FMAX    313
#define ID_SPEC_CHK_AUTOY   314
#define ID_SPEC_EDT_YMIN    315
#define ID_SPEC_EDT_YMAX    316
#define ID_SPEC_BTN_APPLY   317
#define ID_SPEC_BTN_AUTO    318
#define ID_SPEC_CHK_UNWRAP  319

#define ID_TIMER_ACQ        1
#define ID_TIMER_SELFTEST   2

#define WM_APP_NEW_FRAMES   (WM_APP + 1)
#define WM_APP_ACQ_ERROR    (WM_APP + 2)

#define SCOPE_HISTORY_LEN    32768
#define SPEC_HISTORY_LEN     32768
#define SPEC_TOOLBAR_H       68
#define SCOPE_DEFAULT_WINDOW 240.0
#define SCOPE_STATS_LEN      240
#define MAX_VISIBLE_TRACES   8

typedef enum {
    LANG_RU = 0,
    LANG_EN = 1
} AppLang;

static E502_StandDevice g_dev;
static AppLang g_lang = LANG_RU;
static volatile bool g_acq_running = false;
static bool g_self_test_mode = false;
static bool g_capture_docs_mode = false;
static bool g_demo_mode = false;
static int  g_self_test_ticks = 0;
static uint32_t g_led_flash_ticks = 0;

/* Синхронизация фонового потока сбора АЦП и кэши для быстрой перерисовки */
static CRITICAL_SECTION g_dev_cs;
static CRITICAL_SECTION g_trace_cs;
static bool   g_cs_init = false;
static HANDLE g_acq_thread = NULL;
static HANDLE g_acq_stop_event = NULL;
static volatile LONG g_ui_notify_pending = 0;
static volatile LONG g_acq_gen = 0;
static volatile bool g_acq_using_stream = false;
static volatile int32_t g_acq_last_err = X502_ERR_OK;
static ULONGLONG g_last_table_tick = 0;
static ULONGLONG g_last_spec_tick  = 0;

static HDC     g_scope_memdc = NULL;
static HBITMAP g_scope_membmp = NULL;
static HBITMAP g_scope_oldbmp = NULL;
static int     g_scope_bmp_w = 0, g_scope_bmp_h = 0;

static HDC     g_spec_memdc = NULL;
static HBITMAP g_spec_membmp = NULL;
static HBITMAP g_spec_oldbmp = NULL;
static int     g_spec_bmp_w = 0, g_spec_bmp_h = 0;

static HPEN    g_trace_pens[MAX_VISIBLE_TRACES] = {0};

/* Параметры частоты опроса и развертки осциллографа */
static double g_poll_hz = 20.0;
static double g_adc_freq_target = 1000.0;
static double g_y_scale = 1.0;
static double g_y_offset = 0.0;
static double g_x_scale = 1.0;
static double g_x_offset = 0.0;
static bool   g_scope_dragging = false;
static POINT  g_drag_start_pt = {0, 0};
static double g_drag_start_x_offs = 0.0;
static double g_drag_start_y_offs = 0.0;

/* Кольцевой буфер истории отсчетов для осциллографа и расширенный буфер для анализатора спектра / АЧХ-ФЧХ */
static double g_trace_buf[STAND_MAX_CHANNELS][SCOPE_HISTORY_LEN];
static double g_spec_buf[STAND_MAX_CHANNELS][SPEC_HISTORY_LEN];
static double g_last_frame[STAND_MAX_CHANNELS];
static uint32_t g_trace_head = 0;
static uint32_t g_trace_count = 0;
static uint32_t g_spec_head = 0;
static uint32_t g_spec_count = 0;
static uint64_t g_trace_seq = 0;

/* Дескрипторы элементов управления */
static HWND hMainWnd = NULL, hHelpWnd = NULL, hHelpList = NULL, hHelpEdit = NULL;
static HWND hHelpBtnPrev = NULL, hHelpBtnNext = NULL, hHelpBtnAll = NULL, hHelpBtnHtml = NULL, hHelpBtnClose = NULL;
static HWND hGrpConn, hGrpLch, hGrpDac, hGrpSim, hGrpScopeCtrl;
static HWND hBtnScan, hCmbSerial, hBtnConnUsb, hBtnConnIp, hBtnDisconn, hBtnBlink;
static HWND hLblStatus, hLblInfo, hLblStatusBar;
static HWND hLblChCnt, hEdtChCnt, hBtnChCnt, hLblLch, hCmbLch, hLblPhy, hEdtPhy, hLblAvg, hEdtAvg;
static HWND hLblMode, hCmbMode, hLblRange, hCmbRange, hBtnChSet, hLblPullup, hEdtPullup, hBtnPullup, hBtnApply;
static HWND hLblDac1, hEdtDac1, hBtnDac1, hLblDac2, hEdtDac2, hBtnDac2;
static HWND hLblSimPhy, hCmbSimPhy, hLblSimWave, hCmbSimWave;
static HWND hLblSimAmp, hEdtSimAmp, hLblSimFreq, hEdtSimFreq, hLblSimOffs, hEdtSimOffs, hLblSimNoise, hEdtSimNoise;
static HWND hBtnSimSet, hLblSimDefaults;
static HWND hBtnAcqRun, hBtnAcqSingle, hBtnAcqClear;
static HWND hLblPollHz, hEdtPollHz, hBtnPollHz, hLblAdcFreq, hEdtAdcFreq, hBtnAdcFreq;
static HWND hLblYScale, hEdtYScale, hBtnYScaleM, hBtnYScaleP, hBtnYScaleSet;
static HWND hLblYOffs, hEdtYOffs, hBtnYOffsM, hBtnYOffsP, hBtnYOffsSet;
static HWND hLblXScale, hEdtXScale, hBtnXScaleM, hBtnXScaleP, hBtnXScaleSet;
static HWND hLblXOffs, hEdtXOffs, hBtnXOffsM, hBtnXOffsP, hBtnXOffsSet;
static HWND hLblScopeInfo, hBtnScopeReset, hBtnSpectrum;
static HWND hLblLang, hCmbLang, hBtnHelpDlg, hBtnHelpHtml;
static HWND hListChannels;
static HWND hSpecWnd = NULL;
static HWND hSpecLblCh, hSpecCmbCh, hSpecLblChOut, hSpecCmbChOut, hSpecLblMode, hSpecCmbMode;
static HWND hSpecLblFft, hSpecCmbFft, hSpecLblWin, hSpecCmbWin;
static HWND hSpecLblAvg, hSpecCmbAvg, hSpecBtnResetAvg, hSpecBtnReset3D;
static HWND hSpecLblScale, hSpecCmbScale, hSpecLblFScale, hSpecCmbFScale;
static HWND hSpecLblFMin, hSpecEdtFMin, hSpecLblFMax, hSpecEdtFMax;
static HWND hSpecChkAutoY, hSpecLblYMin, hSpecEdtYMin, hSpecLblYMax, hSpecEdtYMax;
static HWND hSpecBtnApplyScale, hSpecBtnAutoScale, hSpecChkDc, hSpecChkUnwrap;
static uint32_t g_spec_ch = 0;
static uint32_t g_spec_ch_out = 1;
static int g_spec_mode = 0;      /* 0 = 2D Спектр (FFT), 1 = 3D Спектрограмма, 2 = АЧХ и ФЧХ (Боде) */
static int g_spec_fft_idx = 3;   /* 0=64, 1=128, 2=256, 3=512, 4=1024, 5=2048, 6=4096, 7=8192, 8=16384 */
static int g_spec_win_type = 0;  /* 0=Hann, 1=Hamming, 2=Blackman, 3=Rect, 4=Flat-Top */
static int g_spec_scale_mode = 2;/* 0=Amp(V), 1=Amp(dBV), 2=PSD(dBV/sqrt(Hz)), 3=ASD(V/sqrt(Hz)) */
static int g_spec_avg_mode = 2;  /* 0=Off, 1=Welch+EMA4, 2=Welch+EMA16, 3=Welch+EMA64, 4=Cumulative, 5=PeakHold */
static int g_spec_freq_log = 0;  /* 0=Linear F, 1=Log F */
static bool g_spec_auto_f = true;
static double g_spec_f_min = 0.0;
static double g_spec_f_max = 500.0;
static bool g_spec_auto_y = true;
static double g_spec_y_min = -100.0;
static double g_spec_y_max = 20.0;
static bool g_spec_remove_dc = false;
static bool g_spec_phase_unwrap = false;
static bool g_spec_mux_comp = true;
static double g_spec_yaw = -38.0;
static double g_spec_pitch = 28.0;
static bool g_spec_3d_dragging = false;
static bool g_spec_2d_dragging = false;
static POINT g_spec_drag_pt = {0, 0};
static double g_spec_drag_yaw = 0.0;
static double g_spec_drag_pitch = 0.0;
static double g_spec_drag_fmin = 0.0;
static double g_spec_drag_fmax = 500.0;
static double g_spec_drag_ymin = -100.0;
static double g_spec_drag_ymax = 20.0;
static bool g_spec_hover = false;
static POINT g_spec_hover_pt = {0, 0};
static RECT g_spec_last_plot_rc = {0, 0, 0, 0};
static double g_spec_last_view_fmin = 0.0;
static double g_spec_last_view_fmax = 500.0;
static double g_spec_last_view_ymin = -100.0;
static double g_spec_last_view_ymax = 20.0;
static HFONT hFontUI, hFontMono, hFontBold;
static RECT g_rcScope = {350, 40, 1190, 392};

static const COLORREF g_trace_colors[MAX_VISIBLE_TRACES] = {
    RGB(56, 189, 248),  /* CH0: Голубой */
    RGB(74, 222, 128),  /* CH1: Зеленый */
    RGB(250, 204, 21),  /* CH2: Желтый */
    RGB(248, 113, 113), /* CH3: Красный */
    RGB(192, 132, 252), /* CH4: Фиолетовый */
    RGB(251, 146, 60),  /* CH5: Оранжевый */
    RGB(45, 212, 191),  /* CH6: Бирюзовый */
    RGB(244, 114, 182)  /* CH7: Розовый */
};

/* Выбор строки интерфейса по текущему языку (RU / EN) */
static const char* tr(const char *ru, const char *en) {
    return (g_lang == LANG_RU) ? ru : en;
}

/* Динамическое UTF-8 -> UTF-16 преобразование без усечения длинных текстов */
static void utf8_to_wide(const char *utf8, wchar_t *wbuf, int max_wchars) {
    if (!wbuf || max_wchars <= 0) return;
    if (!utf8) { wbuf[0] = L'\0'; return; }
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wbuf, max_wchars);
    wbuf[max_wchars - 1] = L'\0';
}

static void set_text_u8(HWND hw, const char *utf8) {
    if (!hw) return;
    if (!utf8) {
        SetWindowTextW(hw, L"");
        return;
    }
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    if (needed <= 0) return;
    if (needed <= 1024) {
        wchar_t sbuf[1024];
        MultiByteToWideChar(CP_UTF8, 0, utf8, -1, sbuf, 1024);
        SetWindowTextW(hw, sbuf);
    } else {
        wchar_t *dbuf = (wchar_t*)malloc((size_t)needed * sizeof(wchar_t));
        if (!dbuf) return;
        MultiByteToWideChar(CP_UTF8, 0, utf8, -1, dbuf, needed);
        SetWindowTextW(hw, dbuf);
        free(dbuf);
    }
}

static void cb_add_u8(HWND hw, const char *utf8) {
    wchar_t wbuf[256];
    utf8_to_wide(utf8, wbuf, 256);
    SendMessageW(hw, CB_ADDSTRING, 0, (LPARAM)wbuf);
}

static void lb_add_u8(HWND hw, const char *utf8) {
    wchar_t wbuf[256];
    utf8_to_wide(utf8, wbuf, 256);
    SendMessageW(hw, LB_ADDSTRING, 0, (LPARAM)wbuf);
}

static void text_out_u8(HDC hdc, int x, int y, const char *utf8) {
    wchar_t wbuf[256];
    utf8_to_wide(utf8, wbuf, 256);
    TextOutW(hdc, x, y, wbuf, (int)wcslen(wbuf));
}

static const char* mode_short_str(uint32_t mode) {
    switch (mode) {
        case X502_LCH_MODE_COMM: return "COMM";
        case X502_LCH_MODE_DIFF: return "DIFF";
        case X502_LCH_MODE_ZERO: return "ZERO";
        default:                 return "UNK";
    }
}

static const char* range_short_str(uint32_t range) {
    switch (range) {
        case X502_ADC_RANGE_10: return "+/-10V";
        case X502_ADC_RANGE_5:  return "+/-5V";
        case X502_ADC_RANGE_2:  return "+/-2V";
        case X502_ADC_RANGE_1:  return "+/-1V";
        case X502_ADC_RANGE_05: return "+/-0.5V";
        case X502_ADC_RANGE_02: return "+/-0.2V";
        default:                return "UNK";
    }
}

static void set_status_msg(const char *fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    set_text_u8(hLblStatusBar, buf);
}

static void reset_spec_averaging(void);

static void clear_scope_history(void) {
    if (g_cs_init) EnterCriticalSection(&g_trace_cs);
    memset(g_trace_buf, 0, sizeof(g_trace_buf));
    memset(g_spec_buf, 0, sizeof(g_spec_buf));
    memset(g_last_frame, 0, sizeof(g_last_frame));
    g_trace_head = 0;
    g_trace_count = 0;
    g_spec_head = 0;
    g_spec_count = 0;
    g_trace_seq++;
    if (g_cs_init) LeaveCriticalSection(&g_trace_cs);
    reset_spec_averaging();
}

static void free_cached_dc(HDC *pMemDC, HBITMAP *pBmp, HBITMAP *pOldBmp, int *pW, int *pH) {
    if (*pMemDC && *pOldBmp) {
        SelectObject(*pMemDC, *pOldBmp);
        *pOldBmp = NULL;
    }
    if (*pBmp) { DeleteObject(*pBmp); *pBmp = NULL; }
    if (*pMemDC) { DeleteDC(*pMemDC); *pMemDC = NULL; }
    *pW = 0;
    *pH = 0;
}

static HDC ensure_cached_dc(HDC refDC, HDC *pMemDC, HBITMAP *pBmp, HBITMAP *pOldBmp, int *pW, int *pH, int w, int h) {
    if (*pMemDC == NULL || *pBmp == NULL || *pW != w || *pH != h) {
        free_cached_dc(pMemDC, pBmp, pOldBmp, pW, pH);
        *pMemDC = CreateCompatibleDC(refDC);
        *pBmp = CreateCompatibleBitmap(refDC, w, h);
        if (*pMemDC && *pBmp) {
            *pOldBmp = (HBITMAP)SelectObject(*pMemDC, *pBmp);
            *pW = w;
            *pH = h;
        } else {
            free_cached_dc(pMemDC, pBmp, pOldBmp, pW, pH);
        }
    }
    return *pMemDC;
}

static void push_trace_frames(const double *frames, uint32_t frame_count, uint32_t lch_cnt) {
    if (frame_count == 0 || lch_cnt == 0) return;
    if (lch_cnt > STAND_MAX_CHANNELS) lch_cnt = STAND_MAX_CHANNELS;
    if (g_cs_init) EnterCriticalSection(&g_trace_cs);
    for (uint32_t f = 0; f < frame_count; f++) {
        const double *fr = &frames[f * lch_cnt];
        for (uint32_t c = 0; c < lch_cnt; c++) {
            g_last_frame[c] = fr[c];
            g_trace_buf[c][g_trace_head] = fr[c];
            g_spec_buf[c][g_spec_head] = fr[c];
        }
        g_trace_head = (g_trace_head + 1) % SCOPE_HISTORY_LEN;
        if (g_trace_count < SCOPE_HISTORY_LEN) g_trace_count++;
        g_spec_head = (g_spec_head + 1) % SPEC_HISTORY_LEN;
        if (g_spec_count < SPEC_HISTORY_LEN) g_spec_count++;
    }
    g_trace_seq++;
    if (g_cs_init) LeaveCriticalSection(&g_trace_cs);
}

static void notify_ui_new_frames(HWND hwnd) {
    if (InterlockedCompareExchange(&g_ui_notify_pending, 1, 0) == 0) {
        if (!PostMessageW(hwnd, WM_APP_NEW_FRAMES, 0, 0)) {
            InterlockedExchange(&g_ui_notify_pending, 0);
        }
    }
}

static DWORD WINAPI AcqWorkerThread(LPVOID param) {
    HWND hwnd = (HWND)param;
    LONG my_gen = InterlockedCompareExchange(&g_acq_gen, 0, 0);
    uint32_t raw_buf[4096];
    double volts_buf[4096];
    double frame_acc[STAND_MAX_CHANNELS];
    uint32_t acc_pos = 0;

    bool use_stream = false;
    uint32_t lch_cnt = 1;

    EnterCriticalSection(&g_dev_cs);
    if (g_dev.is_connected) {
        lch_cnt = (g_dev.lch_count > 0 && g_dev.lch_count <= STAND_MAX_CHANNELS) ? g_dev.lch_count : 1;
        bool is_real = E502_SimIsHandleReal(g_dev.hnd);
        if (is_real) {
            if (E502_StandStreamStart(&g_dev) == X502_ERR_OK) {
                use_stream = true;
            }
        }
    }
    LeaveCriticalSection(&g_dev_cs);
    g_acq_using_stream = use_stream;

    while (g_acq_running) {
        if (use_stream) {
            uint32_t got_vals = 0;
            uint32_t max_words = (lch_cnt * 64U);
            if (max_words > 4096U) max_words = 4096U;
            max_words = (max_words / lch_cnt) * lch_cnt;
            if (max_words < lch_cnt) max_words = lch_cnt;

            EnterCriticalSection(&g_dev_cs);
            int err = g_dev.is_connected
                ? E502_StandStreamRead(&g_dev, raw_buf, volts_buf, max_words, 25, &got_vals)
                : X502_ERR_DEVICE_NOT_OPENED;
            if (err != X502_ERR_OK) g_acq_last_err = err;
            LeaveCriticalSection(&g_dev_cs);

            if (err != X502_ERR_OK) {
                g_acq_running = false;
                PostMessageW(hwnd, WM_APP_ACQ_ERROR, (WPARAM)err, (LPARAM)my_gen);
                break;
            }

            if (got_vals > 0) {
                uint32_t completed_cnt = 0;
                EnterCriticalSection(&g_trace_cs);
                for (uint32_t k = 0; k < got_vals; k++) {
                    frame_acc[acc_pos++] = volts_buf[k];
                    if (acc_pos >= lch_cnt) {
                        for (uint32_t c = 0; c < lch_cnt; c++) {
                            g_last_frame[c] = frame_acc[c];
                            g_trace_buf[c][g_trace_head] = frame_acc[c];
                            g_spec_buf[c][g_spec_head] = frame_acc[c];
                        }
                        g_trace_head = (g_trace_head + 1) % SCOPE_HISTORY_LEN;
                        if (g_trace_count < SCOPE_HISTORY_LEN) g_trace_count++;
                        g_spec_head = (g_spec_head + 1) % SPEC_HISTORY_LEN;
                        if (g_spec_count < SPEC_HISTORY_LEN) g_spec_count++;
                        completed_cnt++;
                        acc_pos = 0;
                    }
                }
                if (completed_cnt > 0) {
                    g_trace_seq++;
                }
                LeaveCriticalSection(&g_trace_cs);

                if (completed_cnt > 0) {
                    notify_ui_new_frames(hwnd);
                }
                if (WaitForSingleObject(g_acq_stop_event, 0) == WAIT_OBJECT_0) break;
            } else {
                if (WaitForSingleObject(g_acq_stop_event, 5) == WAIT_OBJECT_0) break;
            }
        } else {
            double frame[STAND_MAX_CHANNELS] = {0};
            uint32_t cur_lch = 1;
            EnterCriticalSection(&g_dev_cs);
            int err = g_dev.is_connected
                ? E502_StandReadAdcFrame(&g_dev, frame, 250)
                : X502_ERR_DEVICE_NOT_OPENED;
            cur_lch = (g_dev.lch_count > 0 && g_dev.lch_count <= STAND_MAX_CHANNELS) ? g_dev.lch_count : 1;
            if (err != X502_ERR_OK) g_acq_last_err = err;
            LeaveCriticalSection(&g_dev_cs);

            if (err != X502_ERR_OK) {
                g_acq_running = false;
                PostMessageW(hwnd, WM_APP_ACQ_ERROR, (WPARAM)err, (LPARAM)my_gen);
                break;
            }

            push_trace_frames(frame, 1, cur_lch);
            notify_ui_new_frames(hwnd);

            EnterCriticalSection(&g_trace_cs);
            double hz = g_poll_hz;
            LeaveCriticalSection(&g_trace_cs);
            if (hz < 0.2) hz = 0.2;
            if (hz > 100.0) hz = 100.0;
            DWORD wait_ms = (DWORD)lround(1000.0 / hz);
            if (wait_ms < 10) wait_ms = 10;
            if (WaitForSingleObject(g_acq_stop_event, wait_ms) == WAIT_OBJECT_0) break;
        }
    }

    if (use_stream) {
        EnterCriticalSection(&g_dev_cs);
        if (g_dev.is_connected && g_dev.stream_running) {
            E502_StandStreamStop(&g_dev);
        }
        LeaveCriticalSection(&g_dev_cs);
    }
    g_acq_using_stream = false;
    return 0;
}

static void stop_acq_worker(void) {
    InterlockedIncrement(&g_acq_gen);
    g_acq_running = false;
    if (g_acq_stop_event) {
        SetEvent(g_acq_stop_event);
    }
    if (g_acq_thread) {
        WaitForSingleObject(g_acq_thread, INFINITE);
        CloseHandle(g_acq_thread);
        g_acq_thread = NULL;
    }
    if (g_acq_stop_event) {
        CloseHandle(g_acq_stop_event);
        g_acq_stop_event = NULL;
    }
    g_acq_using_stream = false;
}

static void start_acq_worker(HWND hwnd) {
    stop_acq_worker();
    InterlockedIncrement(&g_acq_gen);
    g_acq_running = true;
    g_acq_stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!g_acq_stop_event) {
        g_acq_running = false;
        return;
    }
    g_acq_thread = CreateThread(NULL, 0, AcqWorkerThread, hwnd, 0, NULL);
    if (!g_acq_thread) {
        g_acq_running = false;
        CloseHandle(g_acq_stop_event);
        g_acq_stop_event = NULL;
    }
}

static void load_lch_fields(uint32_t lch) {
    if (lch >= STAND_MAX_CHANNELS) return;
    char buf[32];
    snprintf(buf, sizeof(buf), "%u", g_dev.lch_cfg[lch].phy_ch);
    SetWindowTextA(hEdtPhy, buf);
    SendMessageW(hCmbMode, CB_SETCURSEL, (WPARAM)g_dev.lch_cfg[lch].mode, 0);
    SendMessageW(hCmbRange, CB_SETCURSEL, (WPARAM)g_dev.lch_cfg[lch].range, 0);
    snprintf(buf, sizeof(buf), "%u", g_dev.lch_cfg[lch].avg);
    SetWindowTextA(hEdtAvg, buf);
}

static void load_sim_fields(uint32_t phy_ch) {
    E502_SimPhyChannel sig;
    E502_SimGetPhySignal(phy_ch, &sig);
    SendMessageW(hCmbSimWave, CB_SETCURSEL, (WPARAM)sig.type, 0);
    char buf[32];
    snprintf(buf, sizeof(buf), "%.2f", sig.amplitude);
    SetWindowTextA(hEdtSimAmp, buf);
    snprintf(buf, sizeof(buf), "%.1f", sig.freq_hz);
    SetWindowTextA(hEdtSimFreq, buf);
    snprintf(buf, sizeof(buf), "%.2f", sig.offset);
    SetWindowTextA(hEdtSimOffs, buf);
    snprintf(buf, sizeof(buf), "%.4f", sig.noise_amp);
    SetWindowTextA(hEdtSimNoise, buf);
}

static void clamp_scope_params(void) {
    if (!isfinite(g_y_scale))  g_y_scale = 1.0;
    if (!isfinite(g_y_offset)) g_y_offset = 0.0;
    if (!isfinite(g_x_scale))  g_x_scale = 1.0;
    if (!isfinite(g_x_offset)) g_x_offset = 0.0;
    if (g_y_scale < 0.1)    g_y_scale = 0.1;
    if (g_y_scale > 100.0)  g_y_scale = 100.0;
    if (g_y_offset < -100.0) g_y_offset = -100.0;
    if (g_y_offset > 100.0)  g_y_offset = 100.0;
    if (g_x_scale < 0.01)   g_x_scale = 0.01;
    if (g_x_scale > 100.0)  g_x_scale = 100.0;
    double max_x_off = (double)SCOPE_HISTORY_LEN;
    if (g_x_offset < -max_x_off) g_x_offset = -max_x_off;
    if (g_x_offset > max_x_off)  g_x_offset = max_x_off;
}

/* Шаг масштаба по стандартному ряду 1-2-5 (dir > 0: увеличить масштаб, dir < 0: уменьшить) */
static double step_scale_125(double cur, int dir, double min_val, double max_val) {
    static const double steps[] = {0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0};
    const int n = (int)(sizeof(steps) / sizeof(steps[0]));
    const double eps = 1e-6;
    double next = cur;
    if (dir > 0) {
        next = max_val;
        for (int i = 0; i < n; i++) {
            if (steps[i] > cur + eps) { next = steps[i]; break; }
        }
    } else if (dir < 0) {
        next = min_val;
        for (int i = n - 1; i >= 0; i--) {
            if (steps[i] < cur - eps) { next = steps[i]; break; }
        }
    }
    if (next < min_val) next = min_val;
    if (next > max_val) next = max_val;
    return next;
}

static void update_acq_btn_text(void) {
    char buf[64];
    if (g_acq_running) {
        set_text_u8(hBtnAcqRun, tr("Стоп опроса", "Stop Polling"));
    } else if (fabs(g_poll_hz - floor(g_poll_hz + 0.5)) < 0.05) {
        snprintf(buf, sizeof(buf),
                 tr("Старт опроса (%.0f Гц)", "Start Polling (%.0f Hz)"),
                 g_poll_hz);
        set_text_u8(hBtnAcqRun, buf);
    } else {
        snprintf(buf, sizeof(buf),
                 tr("Старт опроса (%.1f Гц)", "Start Polling (%.1f Hz)"),
                 g_poll_hz);
        set_text_u8(hBtnAcqRun, buf);
    }
}

static void sync_scope_inputs(void) {
    char buf[96];
    clamp_scope_params();

    snprintf(buf, sizeof(buf), "%.2f", g_y_scale);
    if (hEdtYScale) SetWindowTextA(hEdtYScale, buf);
    snprintf(buf, sizeof(buf), "%.2f", g_y_offset);
    if (hEdtYOffs) SetWindowTextA(hEdtYOffs, buf);
    snprintf(buf, sizeof(buf), "%.2f", g_x_scale);
    if (hEdtXScale) SetWindowTextA(hEdtXScale, buf);
    snprintf(buf, sizeof(buf), "%.0f", g_x_offset);
    if (hEdtXOffs) SetWindowTextA(hEdtXOffs, buf);

    if (hEdtPollHz) {
        snprintf(buf, sizeof(buf), "%.1f", g_poll_hz);
        SetWindowTextA(hEdtPollHz, buf);
    }
    double f_frame = (g_dev.adc_freq_frame > 0.0) ? g_dev.adc_freq_frame : g_adc_freq_target;
    if (hEdtAdcFreq) {
        snprintf(buf, sizeof(buf), "%.1f", f_frame);
        SetWindowTextA(hEdtAdcFreq, buf);
    }
    if (hLblScopeInfo) {
        double v_div = (10.0 / g_y_scale) / 4.0;
        double win_samples = SCOPE_DEFAULT_WINDOW / g_x_scale;
        double ms_div = (win_samples / 10.0) * (1000.0 / f_frame);
        char tdiv[32];
        if (ms_div >= 1000.0)     snprintf(tdiv, sizeof(tdiv), "%.2f %s", ms_div * 1e-3, tr("с/дел", "s/div"));
        else if (ms_div < 0.1)    snprintf(tdiv, sizeof(tdiv), "%.2f %s", ms_div * 1e3, tr("мкс/дел", "us/div"));
        else                      snprintf(tdiv, sizeof(tdiv), "%.2f %s", ms_div, tr("мс/дел", "ms/div"));
        snprintf(buf, sizeof(buf),
                 tr("%.2f В/дел | %s\r\nОкно: %.0f отсч.",
                    "%.2f V/div | %s\r\nWindow: %.0f smpl"),
                 v_div, tdiv, win_samples);
        set_text_u8(hLblScopeInfo, buf);
    }
}

static double get_effective_sample_rate(void) {
    double f_frame = (g_dev.adc_freq_frame > 0.0) ? g_dev.adc_freq_frame : g_adc_freq_target;
    if (f_frame <= 0.0) f_frame = 1000.0;
    /* На реальной плате без синхронного потока (fallback в AsyncGetAdcFrame) реальный шаг кадров равен g_poll_hz */
    if (g_dev.is_connected && E502_SimIsHandleReal(g_dev.hnd) && g_acq_running && !g_acq_using_stream) {
        return (g_poll_hz > 0.0) ? g_poll_hz : 20.0;
    }
    return f_frame;
}

static bool parse_edit_double(HWND hw, double *out) {
    if (!hw || !out) return false;
    char buf[64] = {0};
    GetWindowTextA(hw, buf, sizeof(buf));
    const char *p = buf;
    while (isspace((unsigned char)*p)) p++;
    if (*p == '\0') return false;
    errno = 0;
    char *end = NULL;
    double v = strtod(p, &end);
    if (errno != 0 || end == p || !isfinite(v)) return false;
    while (isspace((unsigned char)*end)) end++;
    if (*end != '\0') return false;
    *out = v;
    return true;
}

static bool parse_edit_u32(HWND hw, int base, uint32_t *out) {
    if (!hw || !out) return false;
    char buf[64] = {0};
    GetWindowTextA(hw, buf, sizeof(buf));
    const char *p = buf;
    while (isspace((unsigned char)*p)) p++;
    if (*p == '\0' || *p == '-' || *p == '+') return false;
    errno = 0;
    char *end = NULL;
    unsigned long val = strtoul(p, &end, base);
    if (errno != 0 || end == p || val > UINT32_MAX) return false;
    while (isspace((unsigned char)*end)) end++;
    if (*end != '\0') return false;
    *out = (uint32_t)val;
    return true;
}

static bool parse_ipv4_host(const char *s, uint32_t *out_ip) {
    if (!s || !out_ip) return false;
    unsigned int a = 0, b = 0, c = 0, d = 0;
    char extra = '\0';
    if (sscanf(s, " %u.%u.%u.%u %c", &a, &b, &c, &d, &extra) != 4) return false;
    if (a > 255U || b > 255U || c > 255U || d > 255U) return false;
    *out_ip = ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)c << 8) | (uint32_t)d;
    return (*out_ip != 0U);
}

/* ==================== СТРУКТУРИРОВАННАЯ БАЗА СПРАВОЧНИКА (ТОЛЬКО РУССКИЙ ЯЗЫК) ==================== */

typedef struct {
    const char *nav_title;
    const char *content;
} HelpTopic;

static const HelpTopic g_help_topics[] = {
    {
        "Глава 1. Назначение и архитектура стенда",
        "================================================================================\r\n"
        "  ГЛАВА 1. НАЗНАЧЕНИЕ И АРХИТЕКТУРА ПРОГРАММНОГО КОМПЛЕКСА E-502\r\n"
        "================================================================================\r\n\r\n"
        "1.1. ОБЩИЕ СВЕДЕНИЯ\r\n"
        "Программный комплекс предназначен для автоматизации лабораторного стенда на базе\r\n"
        "16-разрядного модуля сбора данных L-Card E-502 (интерфейсы USB 2.0 и Ethernet).\r\n"
        "Комплекс обеспечивает управление логической таблицей АЦП (до 32 каналов на стенде),\r\n"
        "формирование аналоговых воздействий по двум каналам ЦАП (-5.0 .. +5.0 В),\r\n"
        "программную имитацию сигналов и цифровую осциллографию в реальном времени.\r\n\r\n"
        "1.2. СОСТАВ МОДУЛЕЙ КАТАЛОГА LCARD/\r\n"
        "  * e502_ctrl.h / e502_ctrl.c — библиотека управления модулем. Инкапсулирует\r\n"
        "    работу с дескриптором t_x502_hnd, контролирует границы параметров и выполняет\r\n"
        "    транзакционную запись конфигурации в регистры ПЛИС (FPGA).\r\n"
        "  * e502_sim.h / e502_sim.c   — математический имитатор аппаратуры E-502.\r\n"
        "    Генерирует синтетические сигналы (синус, меандр, треугольник, пила, DC,\r\n"
        "    петли ЦАП1/ЦАП2), моделирует дифференциальные входы и аппаратное усреднение.\r\n"
        "  * main_gui.c (stand_gui.exe)— графическая рабочая станция оператора.\r\n"
        "  * main_cli.c (stand_cli.exe)— интерактивный консольный терминал.\r\n"
        "  * test_stand.c              — модульные и интеграционные автотесты.\r\n\r\n"
        "1.3. ЖИЗНЕННЫЙ ЦИКЛ ДЕСКРИПТОРА И ЗАЩИТА РЕСУРСОВ\r\n"
        "  1) Инициализация структуры E502_StandInitStruct(&dev) выставляет сигнатуру\r\n"
        "     E502_STAND_MAGIC (0x45353032) и исходную таблицу каналов.\r\n"
        "  2) При вызове E502_StandConnectUSB() / E502_StandConnectIP():\r\n"
        "     - если предыдущий дескриптор открыт, автоматически вызывается Disconnect;\r\n"
        "     - создается дескриптор X502_Create() и открывается связь с устройством;\r\n"
        "     - считывается паспорт X502_GetDevInfo() и вызывается E502_StandApplyConfig();\r\n"
        "     - при любом сбое инициализации выполняется гарантированный откат\r\n"
        "       (X502_Close + X502_Free), исключающий утечку памяти и блокировку USB.\r\n"
    },
    {
        "Глава 2. Описание кнопок и элементов GUI",
        "================================================================================\r\n"
        "  ГЛАВА 2. ОПИСАНИЕ ФУНКЦИОНАЛЬНОСТИ ГРАФИЧЕСКОГО ИНТЕРФЕЙСА (UI)\r\n"
        "================================================================================\r\n\r\n"
        "ВЕРХНЯЯ ПАНЕЛЬ ИНСТРУМЕНТОВ:\r\n"
        "  * [Язык / Lang]               — переключение языка подписей окна (RU / EN).\r\n"
        "  * [? Руководство (в окне)]    — открытие данного интерактивного справочника.\r\n"
        "  * [Открыть USER_GUIDE.html]   — открытие полного иллюстрированного руководства\r\n"
        "                                  в браузере (с фотографиями окон и калькулятором).\r\n\r\n"
        "БЛОК 1. ПОДКЛЮЧЕНИЕ И СТАТУС МОДУЛЯ:\r\n"
        "  * [Поиск USB]                 — вызывает E502_StandListUSB(), сканирует шину USB\r\n"
        "                                  и заполняет выпадающий список серийных номеров.\r\n"
        "  * Поле [Серийный номер]       — выбор найденного устройства (напр. E502-SIM-0001).\r\n"
        "  * [Подкл. USB]                — вызывает E502_StandConnectUSB(), открывает модуль,\r\n"
        "                                  активирует 6 логических каналов и синхронизирует ПЛИС.\r\n"
        "  * [Подкл. IP (Sim)]           — вызывает E502_StandConnectIP() по адресу 192.168.1.100.\r\n"
        "  * [Отключить]                 — останавливает опрос и вызывает E502_StandDisconnect().\r\n"
        "  * [Тест LED1]                 — вызывает E502_StandBlinkLed(), мигает индикатором\r\n"
        "                                  LED1 на лицевой панели модуля и в углу осциллографа.\r\n\r\n"
        "БЛОК 2. ЛОГИЧЕСКАЯ ТАБЛИЦА АЦП И ПОДТЯЖКА:\r\n"
        "  * Поле [Активных каналов] + кнопка [Задать число]:\r\n"
        "    Вызывает E502_StandSetChannelCount(dev, count) (допустимо 1..32). Переводит\r\n"
        "    статус ПЛИС в состояние 'ИЗМЕНЕНО (нужен Apply)'.\r\n"
        "  * Списки [Канал LCH], [Физ.вх], [Уср], [Режим], [Диапаз.] + кнопка\r\n"
        "    [Применить настройки к каналу LCH]:\r\n"
        "    Вызывает E502_StandConfigChannel(). Проверяет совместимость номера физического\r\n"
        "    канала с режимом (0..15 для DIFF, 0..31 для COMM) и усреднение (0..128).\r\n"
        "  * Поле [Подтяжка Hex] + кнопка [Задать маску]:\r\n"
        "    Вызывает E502_StandSetPullups() для включения резисторов подтяжки (0x00..0x3F).\r\n"
        "  * [Записать конфигурацию в ПЛИС (Apply)]:\r\n"
        "    Вызывает E502_StandApplyConfig() -> переносит всю таблицу в регистры ПЛИС.\r\n\r\n"
        "БЛОК 3. АНАЛОГОВЫЕ ВЫХОДЫ ЦАП (-5.0 .. +5.0 В):\r\n"
        "  * Поля [ЦАП1 (В)] / [ЦАП2 (В)] + кнопки [Выдать на ЦАП1] / [Выдать на ЦАП2]:\r\n"
        "    Вызывают E502_StandWriteDac() с калибровкой X502_DAC_FLAGS_CALIBR.\r\n\r\n"
        "БЛОК 4. ГЕНЕРАТОР ТЕСТОВЫХ СИГНАЛОВ (ИМИТАТОР):\r\n"
        "  * Позволяет для любого физического входа (Phy 0..31) задать форму сигнала\r\n"
        "    (Синус, Меандр, Треугольник, Пила, DC, Петля с ЦАП1/ЦАП2), амплитуду,\r\n"
        "    частоту, постоянное смещение и уровень шума кнопкой [Обновить сигнал].\r\n\r\n"
        "ПРАВАЯ ПАНЕЛЬ (ОСЦИЛЛОГРАФ, ЧАСТОТА ОПРОСА, МАСШТАБ И ТАБЛИЦА ТЕЛЕМЕТРИИ):\r\n"
        "  * [Старт опроса (N Гц)]       — запуск/останов периодического чтения кадров АЦП.\r\n"
        "  * [Одиночный кадр]            — однократный вызов E502_StandReadAdcFrame().\r\n"
        "  * [Очистить экран]            — сброс кольцевого буфера осциллограмм.\r\n"
        "  * [Опрос (Гц)]                — частота таймера опроса GUI (0.2..100 Гц).\r\n"
        "  * [АЦП (Гц)]                  — частота кадров АЦП f_frame через E502_StandSetAdcFreq().\r\n"
        "  * [Масштаб Y / Смещение Y]    — вертикальный масштаб (0.1..100x) и сдвиг центра (В).\r\n"
        "  * [Масштаб X / Смещение X]    — горизонтальный масштаб (0.1..20x) и панорама (отсч.).\r\n"
        "                                  Также поддерживается колесо мыши (Shift+колесо для X)\r\n"
        "                                  и перетаскивание графика левой кнопкой мыши.\r\n"
    },
    {
        "Глава 3. Конвейер ПЛИС, режимы и формулы",
        "================================================================================\r\n"
        "  ГЛАВА 3. КОНВЕЙЕР КОНФИГУРИРОВАНИЯ ПЛИС, РЕЖИМЫ АЦП И РАСЧЕТНЫЕ СООТНОШЕНИЯ\r\n"
        "================================================================================\r\n\r\n"
        "3.1. ПОСЛЕДОВАТЕЛЬНОСТЬ ЗАПИСИ НАСТРОЕК В МОДУЛЬ\r\n"
        "Модуль E-502 требует строгой очередности вызовов API перед чтением данных:\r\n"
        "  1. X502_SetMode(hnd, X502_MODE_FPGA)          — перевод в режим ПЛИС;\r\n"
        "  2. X502_SetLChannelCount(hnd, lch_count)      — размер таблицы (1..32);\r\n"
        "  3. X502_SetLChannel(hnd, i, phy, mode, r, avg)— запись параметров слотов;\r\n"
        "  4. X502_SetDigInPullup(hnd, pullups_mask)     — настройка подтяжки линий;\r\n"
        "  5. X502_Configure(hnd, 0)                     — транзакция в регистры ПЛИС.\r\n\r\n"
        "3.2. РЕЖИМЫ ИЗМЕРЕНИЯ КАНАЛОВ АЦП\r\n"
        "  * X502_LCH_MODE_COMM (0) — измерение относительно общей земли AGND.\r\n"
        "    Допустимые физические каналы: phy_ch = 0 .. 31.\r\n"
        "  * X502_LCH_MODE_DIFF (1) — дифференциальное измерение между линиями X и Y.\r\n"
        "    Допустимые физические каналы: phy_ch = 0 .. 15.\r\n"
        "    Измеряемое напряжение: U_diff = U(phy_ch) - U(phy_ch + 16).\r\n"
        "  * X502_LCH_MODE_ZERO (2) — подключение входа АЦП к общей точке внутри модуля\r\n"
        "    для контроля смещения нуля.\r\n\r\n"
        "3.3. ПОДДИАПАЗОНЫ ВХОДНОГО УСИЛИТЕЛЯ (PGA)\r\n"
        "  * Код 0 (X502_ADC_RANGE_10): +/- 10.0 В\r\n"
        "  * Код 1 (X502_ADC_RANGE_5) : +/-  5.0 В\r\n"
        "  * Код 2 (X502_ADC_RANGE_2) : +/-  2.0 В\r\n"
        "  * Код 3 (X502_ADC_RANGE_1) : +/-  1.0 В\r\n"
        "  * Код 4 (X502_ADC_RANGE_05): +/-  0.5 В\r\n"
        "  * Код 5 (X502_ADC_RANGE_02): +/-  0.2 В\r\n\r\n"
        "3.4. АППАРАТНОЕ УСРЕДНЕНИЕ В ПЛИС И РАСЧЕТ СКЗ (VRMS)\r\n"
        "При задании коэффициента усреднения avg = N (1..128) ПЛИС вычисляет среднее:\r\n"
        "  U_avg = (1 / N) * Sum_{k=1..N} U_k\r\n"
        "При этом среднеквадратическое отклонение белого шума уменьшается в sqrt(N) раз.\r\n"
        "В таблице телеметрии GUI для каждого канала по окну из M = 240 кадров вычисляется\r\n"
        "среднеквадратическое значение (СКЗ / Vrms):\r\n"
        "  V_rms = sqrt( (1 / M) * Sum_{j=1..M} (U_j)^2 )\r\n"
    },
    {
        "Глава 4. Методика лабораторной работы",
        "================================================================================\r\n"
        "  ГЛАВА 4. МЕТОДИКА ПРОВЕДЕНИЯ ЛАБОРАТОРНЫХ ИСПЫТАНИЙ\r\n"
        "================================================================================\r\n\r\n"
        "ОПЫТ 1. ПОДКЛЮЧЕНИЕ И МНОГОКАНАЛЬНОЕ ОСЦИЛЛОГРАФИРОВАНИЕ\r\n"
        "  1. В Блоке 1 нажмите [Поиск USB], выберите 'E502-SIM-0001' -> [Подкл. USB].\r\n"
        "  2. Убедитесь, что статус изменился на 'ПОДКЛЮЧЕНО', а ПЛИС — 'СИНХРОНИЗИРОВАНО'.\r\n"
        "  3. Нажмите [Старт опроса (20 Гц)] под экраном осциллографа.\r\n"
        "  4. Наблюдайте на экране и в таблице 6 каналов: LCH0 (Синус 2.5 В), LCH1 (Меандр),\r\n"
        "     LCH2 (Треугольник), LCH3 (Пила), LCH4 (Петля ЦАП1), LCH5 (Петля ЦАП2).\r\n\r\n"
        "ОПЫТ 2. ПРОВЕРКА ПЕТЛИ ОБРАТНОЙ СВЯЗИ ЦАП -> АЦП\r\n"
        "  1. В Блоке 3 введите в поле [ЦАП1 (В)] значение 3.250 и нажмите [Выдать на ЦАП1].\r\n"
        "  2. В поле [ЦАП2 (В)] введите -4.100 и нажмите [Выдать на ЦАП2].\r\n"
        "  3. По таблице телеметрии убедитесь, что на канале LCH4 (Физ.вх 4) установилось\r\n"
        "     напряжение +3.2500 В, а на канале LCH5 (Физ.вх 5) — напряжение -4.1000 В.\r\n\r\n"
        "ОПЫТ 3. ИССЛЕДОВАНИЕ ДИФФЕРЕНЦИАЛЬНОГО ВХОДА (DIFF)\r\n"
        "  1. В Блоке 4 выберите 'Phy 0', Форма = 'Постоянное (DC)', Смещ = 3.50 В ->\r\n"
        "     нажмите [Обновить сигнал на физическом входе].\r\n"
        "  2. Выберите 'Phy 16', Форма = 'Постоянное (DC)', Смещ = 1.20 В -> [Обновить].\r\n"
        "  3. В Блоке 2 выберите 'LCH 0', Физ.вх = 0, Режим = '1: DIFF' -> нажмите\r\n"
        "     [Применить настройки к каналу LCH], затем [Записать конфигурацию в ПЛИС].\r\n"
        "  4. Убедитесь, что канал LCH0 измеряет разность: 3.50 - 1.20 = +2.3000 В.\r\n\r\n"
        "ОПЫТ 4. ПОДАВЛЕНИЕ ШУМА АППАРАТНЫМ УСРЕДНЕНИЕМ (AVG)\r\n"
        "  1. В Блоке 4 для 'Phy 0' установите Шум = 0.40 В и нажмите [Обновить сигнал].\r\n"
        "  2. Сравните размах колебаний (МАКС - МИН) в таблице при Уср = 1 и при Уср = 128\r\n"
        "     (после изменения Уср нажимайте [Применить к каналу] и [Записать в ПЛИС]).\r\n"
    },
    {
        "Глава 5. Команды консольного режима (CLI)",
        "================================================================================\r\n"
        "  ГЛАВА 5. СПРАВОЧНИК КОМАНД КОНСОЛЬНОГО ИНТЕРФЕЙСА (STAND_CLI.EXE)\r\n"
        "================================================================================\r\n\r\n"
        "  scan                           - Поиск модулей E-502 на шине USB\r\n"
        "  open [serial]                  - Подключение по USB (первый доступный или S/N)\r\n"
        "  info (или status)              - Вывод паспорта модуля и таблицы каналов\r\n"
        "  ch_cnt <N>                     - Установка числа активных каналов (1..32)\r\n"
        "  ch_set <lch> <phy> <m> <r> <a> - Настройка логического канала <lch>:\r\n"
        "                                   <lch>: номер слота (0 .. lch_count-1)\r\n"
        "                                   <phy>: физ. вход (0..31 COMM, 0..15 DIFF)\r\n"
        "                                   <m>  : режим (0=COMM, 1=DIFF, 2=ZERO)\r\n"
        "                                   <r>  : диапазон (0=10V, 1=5V, 2=2V, 3=1V,\r\n"
        "                                                    4=0.5V, 5=0.2V)\r\n"
        "                                   <a>  : усреднение (0=авто, 1..128)\r\n"
        "  pullup <hex_mask>              - Маска резисторов подтяжки (0x00..0x3F)\r\n"
        "  apply                          - Запись настроек в регистры ПЛИС\r\n"
        "  adc [count]                    - Чтение 1 или [count] (1..10000) кадров АЦП\r\n"
        "  dac <1|2> <volts>              - Выдача напряжения (-5.0..+5.0 В) на ЦАП1/2\r\n"
        "  blink                          - Индикация светодиодом LED1\r\n"
        "  close                          - Отключение от модуля и освобождение hnd\r\n"
        "  help                           - Вывод справки по командам\r\n"
        "  exit (или quit)                - Безопасное отключение и выход\r\n"
    },
    {
        "Функция: E502_StandInitStruct",
        "================================================================================\r\n"
        "  ФУНКЦИЯ: E502_StandInitStruct\r\n"
        "================================================================================\r\n\r\n"
        "ПРОТОТИП (e502_ctrl.h):\r\n"
        "  void E502_StandInitStruct(E502_StandDevice *dev);\r\n\r\n"
        "НАЗНАЧЕНИЕ:\r\n"
        "  Выполняет начальную инициализацию контекста стенда, обнуляет поля структуры,\r\n"
        "  устанавливает 1 активный логический канал и формирует настройки по умолчанию\r\n"
        "  для всех 32 слотов таблицы (режим COMM, диапазон +/-10 В, avg = 0).\r\n\r\n"
        "АРГУМЕНТЫ:\r\n"
        "  * dev [out] (E502_StandDevice*) — указатель на инициализируемую структуру\r\n"
        "    контекста устройства. Если передан NULL, функция безопасно завершает работу.\r\n\r\n"
        "ВОЗВРАЩАЕМОЕ ЗНАЧЕНИЕ:\r\n"
        "  Нет (void). Поле dev->config_dirty устанавливается в true, dev->init_magic =\r\n"
        "  E502_STAND_MAGIC (0x45353032U), dev->last_error = X502_ERR_OK (0).\r\n"
    },
    {
        "Функция: E502_StandListUSB",
        "================================================================================\r\n"
        "  ФУНКЦИЯ: E502_StandListUSB\r\n"
        "================================================================================\r\n\r\n"
        "ПРОТОТИП (e502_ctrl.h):\r\n"
        "  int E502_StandListUSB(char serials[][X502_SERIAL_SIZE],\r\n"
        "                        uint32_t max_count, uint32_t *found_count);\r\n\r\n"
        "НАЗНАЧЕНИЕ:\r\n"
        "  Опрашивает шину USB через E502_UsbGetSerialList() и заполняет массив серийных\r\n"
        "  номеров обнаруженных модулей E-502.\r\n\r\n"
        "АРГУМЕНТЫ:\r\n"
        "  * serials     [out] (char[][32]) — двумерный буфер для записи строк серийных\r\n"
        "                                     номеров (может быть NULL при max_count == 0).\r\n"
        "  * max_count   [in]  (uint32_t)   — максимальная вместимость массива serials.\r\n"
        "  * found_count [out] (uint32_t*)  — указатель, куда записывается число реально\r\n"
        "                                     сохраненных номеров (гарантированно <= max_count).\r\n\r\n"
        "ВОЗВРАЩАЕМОЕ ЗНАЧЕНИЕ:\r\n"
        "  * X502_ERR_OK (0)               — успешное выполнение;\r\n"
        "  * X502_ERR_INVALID_POINTER (-7) — если serials == NULL при max_count > 0;\r\n"
        "  * Отрицательный код t_x502_errs — при аппаратной ошибке драйвера USB.\r\n"
    },
    {
        "Функция: E502_StandConnectUSB",
        "================================================================================\r\n"
        "  ФУНКЦИЯ: E502_StandConnectUSB\r\n"
        "================================================================================\r\n\r\n"
        "ПРОТОТИП (e502_ctrl.h):\r\n"
        "  int E502_StandConnectUSB(E502_StandDevice *dev, const char *serial);\r\n\r\n"
        "НАЗНАЧЕНИЕ:\r\n"
        "  Создает описатель X502_Create(), устанавливает эксклюзивное USB-соединение\r\n"
        "  через E502_OpenUsb(), считывает паспорт модуля X502_GetDevInfo() и применяет\r\n"
        "  начальную конфигурацию ПЛИС вызовом E502_StandApplyConfig().\r\n\r\n"
        "АРГУМЕНТЫ:\r\n"
        "  * dev    [in/out] (E502_StandDevice*) — указатель на контекст устройства.\r\n"
        "  * serial [in]     (const char*)       — строка с серийным номером (до 31 симв.)\r\n"
        "                                          либо NULL / \"\" для подключения к первому\r\n"
        "                                          доступному модулю на шине USB.\r\n\r\n"
        "ВОЗВРАЩАЕМОЕ ЗНАЧЕНИЕ:\r\n"
        "  * X502_ERR_OK (0)                — связь установлена и ПЛИС сконфигурирована;\r\n"
        "  * X502_ERR_INVALID_POINTER (-7)  — dev == NULL;\r\n"
        "  * X502_ERR_MEMORY_ALLOC (-2)     — ошибка выделения памяти в X502_Create();\r\n"
        "  * X502_ERR_DEVICE_NOT_FOUND (-4) — модуль с указанным S/N не найден.\r\n"
        "  При любой ошибке дескриптор автоматически закрывается и освобождается.\r\n"
    },
    {
        "Функция: E502_StandConnectIP",
        "================================================================================\r\n"
        "  ФУНКЦИЯ: E502_StandConnectIP\r\n"
        "================================================================================\r\n\r\n"
        "ПРОТОТИП (e502_ctrl.h):\r\n"
        "  int E502_StandConnectIP(E502_StandDevice *dev, uint32_t ip_addr, uint32_t tout_ms);\r\n\r\n"
        "НАЗНАЧЕНИЕ:\r\n"
        "  Устанавливает соединение с модулем E-502 по сети Ethernet (TCP/IP) через\r\n"
        "  функцию E502_OpenByIpAddr(), загружает информацию о плате и синхронизирует ПЛИС.\r\n\r\n"
        "АРГУМЕНТЫ:\r\n"
        "  * dev     [in/out] (E502_StandDevice*) — указатель на контекст устройства.\r\n"
        "  * ip_addr [in]     (uint32_t)          — IPv4-адрес в хостовом порядке байт:\r\n"
        "                                           (a << 24) | (b << 16) | (c << 8) | d.\r\n"
        "  * tout_ms [in]     (uint32_t)          — таймаут ожидания подключения в мс.\r\n\r\n"
        "ВОЗВРАЩАЕМОЕ ЗНАЧЕНИЕ:\r\n"
        "  * X502_ERR_OK (0) или отрицательный код ошибки из перечисления t_x502_errs.\r\n"
    },
    {
        "Функция: E502_StandDisconnect",
        "================================================================================\r\n"
        "  ФУНКЦИЯ: E502_StandDisconnect\r\n"
        "================================================================================\r\n\r\n"
        "ПРОТОТИП (e502_ctrl.h):\r\n"
        "  void E502_StandDisconnect(E502_StandDevice *dev);\r\n\r\n"
        "НАЗНАЧЕНИЕ:\r\n"
        "  Безопасно закрывает активное соединение с модулем (X502_Close), освобождает\r\n"
        "  память описателя (X502_Free), обнуляет указатель dev->hnd = NULL и сбрасывает\r\n"
        "  флаг dev->is_connected = false.\r\n\r\n"
        "АРГУМЕНТЫ:\r\n"
        "  * dev [in/out] (E502_StandDevice*) — указатель на контекст устройства.\r\n\r\n"
        "ВОЗВРАЩАЕМОЕ ЗНАЧЕНИЕ:\r\n"
        "  Нет (void). Повторный вызов для уже отключенного устройства безопасен (no-op).\r\n"
    },
    {
        "Функция: E502_StandSetChannelCount",
        "================================================================================\r\n"
        "  ФУНКЦИЯ: E502_StandSetChannelCount\r\n"
        "================================================================================\r\n\r\n"
        "ПРОТОТИП (e502_ctrl.h):\r\n"
        "  int E502_StandSetChannelCount(E502_StandDevice *dev, uint32_t count);\r\n\r\n"
        "НАЗНАЧЕНИЕ:\r\n"
        "  Задает количество активных логических каналов в таблице опроса АЦП и взводит\r\n"
        "  флаг необходимости перезаписи ПЛИС (dev->config_dirty = true).\r\n\r\n"
        "АРГУМЕНТЫ:\r\n"
        "  * dev   [in/out] (E502_StandDevice*) — указатель на открытый контекст модуля.\r\n"
        "  * count [in]     (uint32_t)          — число каналов в диапазоне 1 .. 32\r\n"
        "                                         (STAND_MAX_CHANNELS).\r\n\r\n"
        "ВОЗВРАЩАЕМОЕ ЗНАЧЕНИЕ:\r\n"
        "  * X502_ERR_OK (0)                   — количество каналов успешно обновлено;\r\n"
        "  * X502_ERR_DEVICE_NOT_OPENED (-31)  — модуль не подключен;\r\n"
        "  * X502_ERR_INVALID_LTABLE_SIZE(-102)— count == 0 или count > 32.\r\n"
    },
    {
        "Функция: E502_StandConfigChannel",
        "================================================================================\r\n"
        "  ФУНКЦИЯ: E502_StandConfigChannel\r\n"
        "================================================================================\r\n\r\n"
        "ПРОТОТИП (e502_ctrl.h):\r\n"
        "  int E502_StandConfigChannel(E502_StandDevice *dev, uint32_t lch,\r\n"
        "                              uint32_t phy_ch, uint32_t mode,\r\n"
        "                              uint32_t range, uint32_t avg);\r\n\r\n"
        "НАЗНАЧЕНИЕ:\r\n"
        "  Проверяет допустимость параметров и настраивает один слот логической таблицы АЦП.\r\n\r\n"
        "АРГУМЕНТЫ:\r\n"
        "  * dev    [in/out] (E502_StandDevice*) — указатель на контекст устройства.\r\n"
        "  * lch    [in]     (uint32_t)          — индекс логического канала (0 .. lch_count-1).\r\n"
        "  * phy_ch [in]     (uint32_t)          — номер физического входа АЦП:\r\n"
        "                                          0..31 для режима COMM, 0..15 для DIFF.\r\n"
        "  * mode   [in]     (uint32_t)          — режим из t_x502_lch_mode:\r\n"
        "                                          0 (COMM), 1 (DIFF), 2 (ZERO).\r\n"
        "  * range  [in]     (uint32_t)          — диапазон из t_x502_adc_range (0..5):\r\n"
        "                                          0=10В, 1=5В, 2=2В, 3=1В, 4=0.5В, 5=0.2В.\r\n"
        "  * avg    [in]     (uint32_t)          — коэффициент усреднения (0 или 1..128).\r\n\r\n"
        "ВОЗВРАЩАЕМОЕ ЗНАЧЕНИЕ:\r\n"
        "  * X502_ERR_OK (0)                    — успешная настройка слота;\r\n"
        "  * X502_ERR_INVALID_LCH_NUMBER (-103) — lch >= dev->lch_count или lch >= 32;\r\n"
        "  * X502_ERR_INVALID_LCH_PHY_NUMBER(-106) — выход phy_ch за границы режима;\r\n"
        "  * X502_ERR_INVALID_LCH_MODE (-105)   — неизвестный режим;\r\n"
        "  * X502_ERR_INVALID_LCH_RANGE (-104)  — неизвестный код диапазона;\r\n"
        "  * X502_ERR_INVALID_LCH_AVG_SIZE(-107)— avg > 128.\r\n"
    },
    {
        "Функция: E502_StandSetPullups",
        "================================================================================\r\n"
        "  ФУНКЦИЯ: E502_StandSetPullups\r\n"
        "================================================================================\r\n\r\n"
        "ПРОТОТИП (e502_ctrl.h):\r\n"
        "  int E502_StandSetPullups(E502_StandDevice *dev, uint32_t pullups_mask);\r\n\r\n"
        "НАЗНАЧЕНИЕ:\r\n"
        "  Задает битовую маску подтягивающих резисторов цифровых и синхровходов.\r\n\r\n"
        "АРГУМЕНТЫ:\r\n"
        "  * dev          [in/out] (E502_StandDevice*) — указатель на контекст модуля.\r\n"
        "  * pullups_mask [in]     (uint32_t)          — побитовая комбинация флагов\r\n"
        "                                                t_x502_pullups (0x00 .. 0x3F:\r\n"
        "                                                DI_H=0x01, DI_L=0x02, SYN1=0x04,\r\n"
        "                                                SYN2=0x08, CONV_IN=0x10, START_IN=0x20).\r\n\r\n"
        "ВОЗВРАЩАЕМОЕ ЗНАЧЕНИЕ:\r\n"
        "  * X502_ERR_OK (0), X502_ERR_DEVICE_NOT_OPENED (-31) или\r\n"
        "    X502_ERR_INVALID_OP_FOR_IFACE (-32) при недопустимых битах маски.\r\n"
    },
    {
        "Функция: E502_StandApplyConfig",
        "================================================================================\r\n"
        "  ФУНКЦИЯ: E502_StandApplyConfig\r\n"
        "================================================================================\r\n\r\n"
        "ПРОТОТИП (e502_ctrl.h):\r\n"
        "  int E502_StandApplyConfig(E502_StandDevice *dev);\r\n\r\n"
        "НАЗНАЧЕНИЕ:\r\n"
        "  Выполняет полный цикл загрузки параметров из структуры dev в аппаратные\r\n"
        "  регистры ПЛИС: X502_SetMode(FPGA) -> X502_SetLChannelCount -> цикл\r\n"
        "  X502_SetLChannel -> X502_SetDigInPullup -> X502_Configure(hnd, 0).\r\n"
        "  При успехе сбрасывает флаг dev->config_dirty = false.\r\n\r\n"
        "АРГУМЕНТЫ:\r\n"
        "  * dev [in/out] (E502_StandDevice*) — указатель на контекст устройства.\r\n\r\n"
        "ВОЗВРАЩАЕМОЕ ЗНАЧЕНИЕ:\r\n"
        "  * X502_ERR_OK (0) или код ошибки ПЛИС/валидации.\r\n"
    },
    {
        "Функция: E502_StandReadAdcFrame",
        "================================================================================\r\n"
        "  ФУНКЦИЯ: E502_StandReadAdcFrame\r\n"
        "================================================================================\r\n\r\n"
        "ПРОТОТИП (e502_ctrl.h):\r\n"
        "  int E502_StandReadAdcFrame(E502_StandDevice *dev, double *volts_buf, uint32_t tout_ms);\r\n\r\n"
        "НАЗНАЧЕНИЕ:\r\n"
        "  Считывает один полный кадр отсчетов АЦП (в Вольтах) по всем активным логическим\r\n"
        "  каналам через X502_AsyncGetAdcFrame(). Если настройки менялись до чтения\r\n"
        "  (dev->config_dirty == true), автоматически вызывает E502_StandApplyConfig().\r\n\r\n"
        "АРГУМЕНТЫ:\r\n"
        "  * dev       [in/out] (E502_StandDevice*) — указатель на контекст устройства.\r\n"
        "  * volts_buf [out]    (double*)           — выходной буфер емкостью не менее\r\n"
        "                                             dev->lch_count элементов типа double.\r\n"
        "  * tout_ms   [in]     (uint32_t)          — таймаут ожидания кадра в мс.\r\n\r\n"
        "ВОЗВРАЩАЕМОЕ ЗНАЧЕНИЕ:\r\n"
        "  * X502_ERR_OK (0), X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31).\r\n"
    },
    {
        "Функция: E502_StandWriteDac",
        "================================================================================\r\n"
        "  ФУНКЦИЯ: E502_StandWriteDac\r\n"
        "================================================================================\r\n\r\n"
        "ПРОТОТИП (e502_ctrl.h):\r\n"
        "  int E502_StandWriteDac(E502_StandDevice *dev, uint32_t dac_ch, double volts);\r\n\r\n"
        "НАЗНАЧЕНИЕ:\r\n"
        "  Устанавливает выходное напряжение на указанном канале ЦАП через функцию\r\n"
        "  X502_AsyncOutDac() с флагами X502_DAC_FLAGS_VOLT | X502_DAC_FLAGS_CALIBR.\r\n\r\n"
        "АРГУМЕНТЫ:\r\n"
        "  * dev    [in/out] (E502_StandDevice*) — указатель на контекст устройства.\r\n"
        "  * dac_ch [in]     (uint32_t)          — канал ЦАП: X502_DAC_CH1 (0) или\r\n"
        "                                          X502_DAC_CH2 (1).\r\n"
        "  * volts  [in]     (double)            — конечное напряжение в диапазоне\r\n"
        "                                          от -5.000 В до +5.000 В (не NaN/Inf).\r\n\r\n"
        "ВОЗВРАЩАЕМОЕ ЗНАЧЕНИЕ:\r\n"
        "  * X502_ERR_OK (0)                   — напряжение успешно выставлено;\r\n"
        "  * X502_ERR_INVALID_DAC_CHANNEL(-111)— неверный канал или выход за +/-5.0 В.\r\n"
    },
    {
        "Функция: E502_StandBlinkLed / GetErrorStr",
        "================================================================================\r\n"
        "  ФУНКЦИИ: E502_StandBlinkLed и E502_StandGetErrorStr\r\n"
        "================================================================================\r\n\r\n"
        "1. ПРОТОТИП:\r\n"
        "  int E502_StandBlinkLed(E502_StandDevice *dev);\r\n"
        "  * Назначение: Вызывает X502_LedBlink(dev->hnd) для визуальной идентификации\r\n"
        "    модуля миганием светодиода LED1 на передней панели.\r\n"
        "  * Аргумент: dev [in/out] — контекст открытого устройства.\r\n"
        "  * Возвращает: X502_ERR_OK (0) или X502_ERR_DEVICE_NOT_OPENED (-31).\r\n\r\n"
        "2. ПРОТОТИП:\r\n"
        "  const char* E502_StandGetErrorStr(const E502_StandDevice *dev);\r\n"
        "  * Назначение: Возвращает текстовое описание последнего кода ошибки\r\n"
        "    dev->last_error через X502_GetErrorString().\r\n"
        "  * Аргумент: dev [in] — константный указатель на контекст устройства.\r\n"
        "  * Возвращает: ненулевой указатель на строку с описанием ошибки.\r\n"
    },
    {
        "Функции имитатора: E502_Sim*",
        "================================================================================\r\n"
        "  ФУНКЦИИ ИМИТАТОРА ИСКУССТВЕННЫХ СИГНАЛОВ (E502_SIM.H)\r\n"
        "================================================================================\r\n\r\n"
        "1. void E502_SimReset(void);\r\n"
        "   Сбрасывает модельное время, генератор шума, счетчики дескрипторов и\r\n"
        "   восстанавливает исходные тестовые сигналы на физических каналах 0..31.\r\n\r\n"
        "2. void E502_SimSetPhySignal(uint32_t phy_ch, E502_SimWaveType type,\r\n"
        "                             double amplitude, double freq_hz,\r\n"
        "                             double offset, double noise_amp);\r\n"
        "   Аргументы:\r\n"
        "   * phy_ch    [in] (0..31) — номер физического канала аналогового входа;\r\n"
        "   * type      [in]         — тип сигнала (SINE=0, SQUARE=1, TRIANGLE=2,\r\n"
        "                              SAWTOOTH=3, DC=4, DAC1_LP=5, DAC2_LP=6);\r\n"
        "   * amplitude [in] (double)— амплитуда переменной составляющей, В;\r\n"
        "   * freq_hz   [in] (double)— частота сигнала, Гц;\r\n"
        "   * offset    [in] (double)— постоянное смещение (DC), В;\r\n"
        "   * noise_amp [in] (double)— амплитуда равномерного белого шума, В.\r\n\r\n"
        "3. void E502_SimGetPhySignal(uint32_t phy_ch, E502_SimPhyChannel *out_sig);\r\n"
        "   Считывает текущие настройки генератора для физического входа phy_ch (0..31).\r\n\r\n"
        "4. void E502_SimInjectFault(int32_t open_err, int32_t config_err);\r\n"
        "   Инжектирует искусственные коды ошибок в E502_OpenUsb/IP и X502_Configure\r\n"
        "   для тестирования устойчивости к сбоям и отсутствия утечек дескрипторов.\r\n\r\n"
        "5. void E502_SimGetStats(E502_SimStats *out_stats);\r\n"
        "   Возвращает статистику: active_handles, open_connections, configure_calls,\r\n"
        "   adc_frames_read, led_blinks.\r\n"
    }
};

#define HELP_TOPIC_COUNT ((int)(sizeof(g_help_topics) / sizeof(g_help_topics[0])))

static void show_help_topic(int idx) {
    if (!hHelpEdit || !hHelpList) return;
    if (idx < 0 || idx >= HELP_TOPIC_COUNT) {
        /* Показать все главы единым полным документом без обрывов */
        size_t total_len = 128;
        for (int i = 0; i < HELP_TOPIC_COUNT; i++) {
            total_len += strlen(g_help_topics[i].content) + 8;
        }
        char *all_buf = (char*)malloc(total_len);
        if (!all_buf) return;
        all_buf[0] = '\0';
        for (int i = 0; i < HELP_TOPIC_COUNT; i++) {
            strcat(all_buf, g_help_topics[i].content);
            strcat(all_buf, "\r\n\r\n");
        }
        set_text_u8(hHelpEdit, all_buf);
        SendMessageW(hHelpEdit, EM_SETSEL, 0, 0);
        SendMessageW(hHelpEdit, EM_SCROLLCARET, 0, 0);
        free(all_buf);
        return;
    }
    SendMessageW(hHelpList, LB_SETCURSEL, (WPARAM)idx, 0);
    set_text_u8(hHelpEdit, g_help_topics[idx].content);
    SendMessageW(hHelpEdit, EM_SETSEL, 0, 0);
    SendMessageW(hHelpEdit, EM_SCROLLCARET, 0, 0);
}

static void draw_oscilloscope(HDC hdc, const RECT *rc);

static void save_hwnd_bmp(HWND hw, bool client_only, const char *filename) {
    if (!hw) return;
    RECT rc;
    if (client_only) GetClientRect(hw, &rc);
    else GetWindowRect(hw, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    HDC hdcScreen = GetDC(NULL);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = h;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 24;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HBITMAP hbm = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (hbm && bits) {
        HBITMAP old = (HBITMAP)SelectObject(hdcMem, hbm);
        RedrawWindow(hw, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN | RDW_ERASENOW);
        BOOL ok = PrintWindow(hw, hdcMem, client_only ? PW_CLIENTONLY : 0);
        if (!ok) {
            SendMessageW(hw, WM_PRINT, (WPARAM)hdcMem,
                         PRF_CLIENT | PRF_CHILDREN | PRF_ERASEBKGND | (client_only ? 0 : PRF_NONCLIENT));
        }
        if (hw == hMainWnd) {
            RECT scopeRc = g_rcScope;
            if (!client_only) {
                POINT pt = {0, 0};
                ClientToScreen(hw, &pt);
                int dx = pt.x - rc.left;
                int dy = pt.y - rc.top;
                OffsetRect(&scopeRc, dx, dy);
            }
            draw_oscilloscope(hdcMem, &scopeRc);
        }
        uint32_t stride = ((uint32_t)w * 3U + 3U) & ~3U;
        uint32_t img_size = stride * (uint32_t)h;
        BITMAPFILEHEADER bfh;
        memset(&bfh, 0, sizeof(bfh));
        bfh.bfType    = 0x4D42;
        bfh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
        bfh.bfSize    = bfh.bfOffBits + img_size;
        FILE *f = fopen(filename, "wb");
        if (f) {
            fwrite(&bfh, sizeof(bfh), 1, f);
            fwrite(&bmi.bmiHeader, sizeof(bmi.bmiHeader), 1, f);
            fwrite(bits, 1, img_size, f);
            fclose(f);
        }
        SelectObject(hdcMem, old);
        DeleteObject(hbm);
    }
    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);
}

static void open_html_manual(HWND owner) {
    wchar_t exe_path[MAX_PATH] = {0};
    GetModuleFileNameW(NULL, exe_path, MAX_PATH);
    wchar_t *last_slash = wcsrchr(exe_path, L'\\');
    if (last_slash) *(last_slash + 1) = L'\0';

    wchar_t html_path[MAX_PATH] = {0};
    wcsncpy(html_path, exe_path, MAX_PATH - 1);
    wcsncat(html_path, L"USER_GUIDE.html", MAX_PATH - wcslen(html_path) - 1);

    HINSTANCE res = ShellExecuteW(owner, L"open", html_path, NULL, NULL, SW_SHOWNORMAL);
    if ((INT_PTR)res <= 32) {
        ShellExecuteW(owner, L"open", L"USER_GUIDE.html", NULL, NULL, SW_SHOWNORMAL);
    }
}

static LRESULT CALLBACK HelpWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            HWND hLblNav = CreateWindowExW(0, L"STATIC", L"Оглавление и функции:",
                WS_CHILD | WS_VISIBLE | SS_LEFT,
                12, 10, 285, 18, hwnd, NULL, GetModuleHandle(NULL), NULL);
            SendMessageW(hLblNav, WM_SETFONT, (WPARAM)hFontBold, TRUE);

            hHelpList = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                12, 32, 285, 505, hwnd, (HMENU)(intptr_t)ID_HELP_NAV_LIST, GetModuleHandle(NULL), NULL);
            SendMessageW(hHelpList, WM_SETFONT, (WPARAM)hFontUI, TRUE);

            for (int i = 0; i < HELP_TOPIC_COUNT; i++) {
                lb_add_u8(hHelpList, g_help_topics[i].nav_title);
            }

            hHelpBtnPrev = CreateWindowExW(0, L"BUTTON", L"<< Пред. раздел",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                308, 6, 130, 24, hwnd, (HMENU)(intptr_t)ID_HELP_PREV, GetModuleHandle(NULL), NULL);
            SendMessageW(hHelpBtnPrev, WM_SETFONT, (WPARAM)hFontUI, TRUE);

            hHelpBtnNext = CreateWindowExW(0, L"BUTTON", L"След. раздел >>",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                444, 6, 130, 24, hwnd, (HMENU)(intptr_t)ID_HELP_NEXT, GetModuleHandle(NULL), NULL);
            SendMessageW(hHelpBtnNext, WM_SETFONT, (WPARAM)hFontUI, TRUE);

            hHelpBtnAll = CreateWindowExW(0, L"BUTTON", L"Показать все разделы целиком",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                580, 6, 220, 24, hwnd, (HMENU)(intptr_t)ID_HELP_SHOW_ALL, GetModuleHandle(NULL), NULL);
            SendMessageW(hHelpBtnAll, WM_SETFONT, (WPARAM)hFontUI, TRUE);

            hHelpEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                308, 32, 660, 505, hwnd, NULL, GetModuleHandle(NULL), NULL);
            SendMessageW(hHelpEdit, WM_SETFONT, (WPARAM)hFontMono, TRUE);
            /* Снимаем стандартный лимит длины текста для поля EDIT */
            SendMessageW(hHelpEdit, EM_SETLIMITTEXT, 0, 0);

            hHelpBtnHtml = CreateWindowExW(0, L"BUTTON",
                L"Открыть полное интерактивное руководство в браузере (USER_GUIDE.html)",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                12, 546, 560, 30, hwnd, (HMENU)(intptr_t)ID_HELP_OPEN_HTML, GetModuleHandle(NULL), NULL);
            SendMessageW(hHelpBtnHtml, WM_SETFONT, (WPARAM)hFontBold, TRUE);

            hHelpBtnClose = CreateWindowExW(0, L"BUTTON", L"Закрыть окно справки",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                808, 546, 160, 30, hwnd, (HMENU)(intptr_t)ID_HELP_CLOSE, GetModuleHandle(NULL), NULL);
            SendMessageW(hHelpBtnClose, WM_SETFONT, (WPARAM)hFontUI, TRUE);

            show_help_topic(0);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (id == ID_HELP_NAV_LIST && code == LBN_SELCHANGE) {
                int sel = (int)SendMessageW(hHelpList, LB_GETCURSEL, 0, 0);
                if (sel >= 0) show_help_topic(sel);
            } else if (id == ID_HELP_PREV) {
                int sel = (int)SendMessageW(hHelpList, LB_GETCURSEL, 0, 0);
                if (sel > 0) show_help_topic(sel - 1);
                else show_help_topic(0);
            } else if (id == ID_HELP_NEXT) {
                int sel = (int)SendMessageW(hHelpList, LB_GETCURSEL, 0, 0);
                if (sel + 1 < HELP_TOPIC_COUNT) show_help_topic(sel + 1);
            } else if (id == ID_HELP_SHOW_ALL) {
                SendMessageW(hHelpList, LB_SETCURSEL, (WPARAM)-1, 0);
                show_help_topic(-1);
            } else if (id == ID_HELP_OPEN_HTML) {
                open_html_manual(hwnd);
            } else if (id == ID_HELP_CLOSE) {
                DestroyWindow(hwnd);
            }
            return 0;
        }
        case WM_DESTROY:
            hHelpWnd = NULL;
            hHelpList = NULL;
            hHelpEdit = NULL;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void show_help_dialog(HWND parent) {
    if (hHelpWnd != NULL && IsWindow(hHelpWnd)) {
        SetForegroundWindow(hHelpWnd);
        return;
    }
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc = {0};
        wc.cbSize        = sizeof(wc);
        wc.lpfnWndProc   = HelpWndProc;
        wc.hInstance     = GetModuleHandle(NULL);
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"E502HelpManualWnd";
        RegisterClassExW(&wc);
        reg = true;
    }
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    RECT rc = {0, 0, 980, 588};
    AdjustWindowRect(&rc, style, FALSE);
    hHelpWnd = CreateWindowExW(0, L"E502HelpManualWnd",
                               L"Интерактивное справочное руководство — АПК L-Card E-502",
                               style, CW_USEDEFAULT, CW_USEDEFAULT,
                               rc.right - rc.left, rc.bottom - rc.top,
                               parent, NULL, GetModuleHandle(NULL), NULL);
    ShowWindow(hHelpWnd, SW_SHOW);
    UpdateWindow(hHelpWnd);
}

static HWND create_ctrl(HWND parent, const wchar_t *cls, const char *txt_u8, DWORD style,
                        int x, int y, int w, int h, int id, HFONT font);

/* ==================== АНАЛИЗАТОР СПЕКТРА, 3D СПЕКТРОГРАММА И АЧХ/ФЧХ ==================== */

#define SPEC_MAX_FFT        16384
#define SPEC_FFT_COUNT      9
#define SPEC_WELCH_MAX_SEGS 16
#define SPEC_3D_SLICES      32
#define SPEC_3D_FBINS       64
#define SPEC_PALETTE_N      64

static HBRUSH g_heat_brushes[SPEC_PALETTE_N] = {0};
static HPEN   g_heat_pens[SPEC_PALETTE_N]    = {0};
static bool   g_heat_init = false;

/* Статические рабочие буферы БПФ/Уэлча/FRF (используются только в UI-потоке, берегут стек) */
static double   g_fft_re[SPEC_MAX_FFT];
static double   g_fft_im[SPEC_MAX_FFT];
static double   g_fft_re2[SPEC_MAX_FFT];
static double   g_fft_im2[SPEC_MAX_FFT];
static double   g_win_lut[SPEC_MAX_FFT];
static double   g_spec_inst_pamp[SPEC_MAX_FFT / 2 + 1];
static double   g_spec_avg_pamp[SPEC_MAX_FFT / 2 + 1];
static uint32_t g_spec_avg_count = 0;
static uint64_t g_spec_avg_last_seq = (uint64_t)-1;
static uint32_t g_spec_avg_ch = (uint32_t)-1;
static int      g_spec_avg_nfft = -1;
static int      g_spec_avg_win = -1;
static int      g_spec_avg_mode_c = -1;
static bool     g_spec_avg_dc = false;
static double   g_spec_avg_fs = -1.0;

/* Состояние сглаженного авто-масштаба Y (гистерезис против скачков шкалы) */
static double   g_spec_autoy_top = 1.0;
static int      g_spec_autoy_low_cnt = 0;
static int      g_spec_autoy_scale_c = -1;

/* Накопители взаимного спектра для АЧХ/ФЧХ (H1 = Syx / Sxx, когерентность gamma^2) */
static double   g_frf_sxx[SPEC_MAX_FFT / 2 + 1];
static double   g_frf_syy[SPEC_MAX_FFT / 2 + 1];
static double   g_frf_syx_re[SPEC_MAX_FFT / 2 + 1];
static double   g_frf_syx_im[SPEC_MAX_FFT / 2 + 1];
static double   g_frf_inst_sxx[SPEC_MAX_FFT / 2 + 1];
static double   g_frf_inst_syy[SPEC_MAX_FFT / 2 + 1];
static double   g_frf_inst_syx_re[SPEC_MAX_FFT / 2 + 1];
static double   g_frf_inst_syx_im[SPEC_MAX_FFT / 2 + 1];
static uint32_t g_frf_count = 0;
static uint64_t g_frf_last_seq = (uint64_t)-1;
static uint32_t g_frf_ch_in = (uint32_t)-1;
static uint32_t g_frf_ch_out = (uint32_t)-1;
static int      g_frf_nfft = -1;
static int      g_frf_win = -1;
static int      g_frf_avg_mode_c = -1;
static bool     g_frf_dc = false;
static double   g_frf_fs = -1.0;

static void reset_spec_averaging(void) {
    g_spec_avg_count = 0;
    g_spec_avg_last_seq = (uint64_t)-1;
    g_frf_count = 0;
    g_frf_last_seq = (uint64_t)-1;
    g_spec_autoy_low_cnt = 0;
    g_spec_autoy_scale_c = -1;
}

static int get_spec_fft_size(void) {
    static const int sizes[SPEC_FFT_COUNT] = {64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384};
    if (g_spec_fft_idx < 0 || g_spec_fft_idx >= SPEC_FFT_COUNT) return 512;
    return sizes[g_spec_fft_idx];
}

/* Гибкое форматирование частоты от десятых долей Гц до МГц */
static void format_freq_u8(double hz, char *buf, size_t sz, bool compact) {
    if (!buf || sz == 0) return;
    double a = fabs(hz);
    const char *u_hz  = tr("Гц", "Hz");
    const char *u_khz = tr("кГц", "kHz");
    const char *u_mhz = tr("МГц", "MHz");
    if (a < 1e-6) {
        snprintf(buf, sz, "0 %s", u_hz);
    } else if (a < 1.0) {
        snprintf(buf, sz, compact ? "%.2f%s" : "%.3f %s", hz, u_hz);
    } else if (a < 10.0) {
        snprintf(buf, sz, compact ? "%.2f%s" : "%.2f %s", hz, u_hz);
    } else if (a < 100.0) {
        snprintf(buf, sz, compact ? "%.1f%s" : "%.2f %s", hz, u_hz);
    } else if (a < 1000.0) {
        snprintf(buf, sz, compact ? "%.0f%s" : "%.1f %s", hz, u_hz);
    } else if (a < 1e4) {
        snprintf(buf, sz, compact ? "%.2f%s" : "%.3f %s", hz * 1e-3, u_khz);
    } else if (a < 1e5) {
        snprintf(buf, sz, compact ? "%.1f%s" : "%.2f %s", hz * 1e-3, u_khz);
    } else if (a < 1e6) {
        snprintf(buf, sz, compact ? "%.0f%s" : "%.2f %s", hz * 1e-3, u_khz);
    } else if (a < 1e7) {
        snprintf(buf, sz, compact ? "%.2f%s" : "%.3f %s", hz * 1e-6, u_mhz);
    } else {
        snprintf(buf, sz, compact ? "%.1f%s" : "%.2f %s", hz * 1e-6, u_mhz);
    }
}

static void format_freq_edit(double hz, char *buf, size_t sz) {
    if (!buf || sz == 0) return;
    double a = fabs(hz);
    if (a < 1e-6)        snprintf(buf, sz, "0");
    else if (a < 10.0)   snprintf(buf, sz, "%.3f", hz);
    else if (a < 1000.0) snprintf(buf, sz, "%.1f", hz);
    else if (a < 1e6)    snprintf(buf, sz, "%.2fk", hz * 1e-3);
    else                 snprintf(buf, sz, "%.3fM", hz * 1e-6);
}

/* Парсер частоты с поддержкой суффиксов (0.1, 100, 10k/10к, 1.5M/1.5М, 500m) */
static bool parse_freq_edit(HWND hw, double *out_hz) {
    if (!hw || !out_hz) return false;
    wchar_t wbuf[64] = {0};
    GetWindowTextW(hw, wbuf, 63);
    char buf[128] = {0};
    WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, buf, sizeof(buf) - 1, NULL, NULL);
    const char *p = buf;
    while (*p && isspace((unsigned char)*p)) p++;
    if (*p == '\0') return false;
    errno = 0;
    char *end = NULL;
    double v = strtod(p, &end);
    if (errno != 0 || end == p || !isfinite(v)) return false;
    while (*end && isspace((unsigned char)*end)) end++;
    double mult = 1.0;
    if (*end != '\0') {
        if (*end == 'k' || *end == 'K' ||
            ((unsigned char)end[0] == 0xD0 && ((unsigned char)end[1] == 0xBA || (unsigned char)end[1] == 0x9A))) {
            mult = 1e3;
        } else if (*end == 'M' ||
            ((unsigned char)end[0] == 0xD0 && (unsigned char)end[1] == 0x9C)) {
            mult = 1e6;
        } else if (*end == 'm' ||
            ((unsigned char)end[0] == 0xD0 && (unsigned char)end[1] == 0xBC)) {
            mult = 1e-3;
        } else if (*end == 'h' || *end == 'H' ||
            ((unsigned char)end[0] == 0xD0 && ((unsigned char)end[1] == 0x93 || (unsigned char)end[1] == 0xB3))) {
            mult = 1.0;
        } else {
            return false;
        }
    }
    *out_hz = v * mult;
    return true;
}

static COLORREF heatmap_color(double t) {
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    static const double stops[5][3] = {
        { 15.0,  23.0,  42.0}, /* 0.00: темно-синий */
        {  6.0, 182.0, 212.0}, /* 0.25: голубой */
        { 34.0, 197.0,  94.0}, /* 0.50: зеленый */
        {250.0, 204.0,  21.0}, /* 0.75: желтый */
        {239.0,  68.0,  68.0}  /* 1.00: красный */
    };
    double pos = t * 4.0;
    int idx = (int)pos;
    if (idx >= 4) idx = 3;
    double f = pos - (double)idx;
    int r = (int)lround(stops[idx][0] + f * (stops[idx + 1][0] - stops[idx][0]));
    int g = (int)lround(stops[idx][1] + f * (stops[idx + 1][1] - stops[idx][1]));
    int b = (int)lround(stops[idx][2] + f * (stops[idx + 1][2] - stops[idx][2]));
    return RGB(r, g, b);
}

static void init_heat_palette(void) {
    if (g_heat_init) return;
    for (int i = 0; i < SPEC_PALETTE_N; i++) {
        double t = (double)i / (double)(SPEC_PALETTE_N - 1);
        COLORREF col = heatmap_color(t);
        int r = (int)(GetRValue(col) * 0.75);
        int g = (int)(GetGValue(col) * 0.75);
        int b = (int)(GetBValue(col) * 0.75);
        g_heat_brushes[i] = CreateSolidBrush(col);
        g_heat_pens[i]    = CreatePen(PS_SOLID, 1, RGB(r, g, b));
    }
    g_heat_init = true;
}

static void free_heat_palette(void) {
    if (!g_heat_init) return;
    for (int i = 0; i < SPEC_PALETTE_N; i++) {
        if (g_heat_brushes[i]) { DeleteObject(g_heat_brushes[i]); g_heat_brushes[i] = NULL; }
        if (g_heat_pens[i])    { DeleteObject(g_heat_pens[i]);    g_heat_pens[i] = NULL; }
    }
    g_heat_init = false;
}

static void fft_radix2(double *re, double *im, int n) {
    int j = 0;
    for (int i = 0; i < n; i++) {
        if (i < j) {
            double tr = re[i]; re[i] = re[j]; re[j] = tr;
            double ti = im[i]; im[i] = im[j]; im[j] = ti;
        }
        int m = n >> 1;
        while (m >= 1 && j >= m) {
            j -= m;
            m >>= 1;
        }
        j += m;
    }
    for (int len = 2; len <= n; len <<= 1) {
        double ang = -2.0 * M_PI / (double)len;
        double wlen_re = cos(ang);
        double wlen_im = sin(ang);
        int half = len >> 1;
        for (int i = 0; i < n; i += len) {
            double w_re = 1.0, w_im = 0.0;
            for (int k = 0; k < half; k++) {
                int idx1 = i + k;
                int idx2 = idx1 + half;
                double vr = re[idx2] * w_re - im[idx2] * w_im;
                double vi = re[idx2] * w_im + im[idx2] * w_re;
                re[idx2] = re[idx1] - vr;
                im[idx2] = im[idx1] - vi;
                re[idx1] += vr;
                im[idx1] += vi;
                double next_w_re = w_re * wlen_re - w_im * wlen_im;
                w_im = w_re * wlen_im + w_im * wlen_re;
                w_re = next_w_re;
            }
        }
    }
}

static void build_window_lut(int type, int m, double *w_out, double *w_sum_out, double *w_sq_out) {
    double sum = 0.0;
    double sq = 0.0;
    for (int k = 0; k < m; k++) {
        double w = 1.0;
        if (m > 1) {
            /* Периодическое (DFT-even) окно предпочтительно для спектрального анализа БПФ */
            double x = (2.0 * M_PI * (double)k) / (double)m;
            switch (type) {
                case 0:  w = 0.5 * (1.0 - cos(x)); break;                      /* Hann */
                case 1:  w = 0.54 - 0.46 * cos(x); break;                      /* Hamming */
                case 2:  w = 0.42 - 0.5 * cos(x) + 0.08 * cos(2.0 * x); break; /* Blackman */
                case 4:  w = 0.21557895 - 0.41663158 * cos(x) + 0.277263158 * cos(2.0 * x)
                           - 0.083578947 * cos(3.0 * x) + 0.006947368 * cos(4.0 * x); break; /* Flat-Top */
                default: w = 1.0; break;                                       /* Rect */
            }
        }
        w_out[k] = w;
        sum += w;
        sq  += w * w;
    }
    *w_sum_out = sum;
    if (w_sq_out) *w_sq_out = sq;
}

/* Вычисление одного сегмента БПФ со взвешенным удалением DC (устраняет утечку постоянной составляющей на меандре) */
static void compute_fft_segment(const double *samples, uint32_t start_k, uint32_t count_m,
                                int n_fft, const double *win_lut, double w_sum,
                                bool remove_dc, double *re, double *im) {
    if (n_fft > SPEC_MAX_FFT) n_fft = SPEC_MAX_FFT;
    if (count_m > (uint32_t)n_fft) count_m = (uint32_t)n_fft;

    double w_mean = 0.0;
    if (remove_dc && count_m > 0 && w_sum > 1e-12) {
        double acc = 0.0;
        for (uint32_t j = 0; j < count_m; j++) {
            acc += samples[start_k + j] * win_lut[j];
        }
        w_mean = acc / w_sum;
    }

    for (uint32_t j = 0; j < count_m; j++) {
        re[j] = (samples[start_k + j] - w_mean) * win_lut[j];
        im[j] = 0.0;
    }
    for (int j = (int)count_m; j < n_fft; j++) {
        re[j] = 0.0;
        im[j] = 0.0;
    }
    fft_radix2(re, im, n_fft);
}

/* Усредненный по Уэлчу (перекрытие 75%) спектр мощности амплитуд (V_peak^2) */
static void compute_welch_pamp(const double *samples, uint32_t snap_cnt,
                               int n_fft, const double *win_lut, double w_sum,
                               bool remove_dc, bool use_welch, double *out_pamp) {
    int half = n_fft / 2;
    double norm2 = (w_sum > 1e-12) ? (w_sum * w_sum) : 1.0;

    if (snap_cnt < (uint32_t)n_fft || !use_welch) {
        uint32_t avail = (snap_cnt < (uint32_t)n_fft) ? snap_cnt : (uint32_t)n_fft;
        uint32_t start_k = snap_cnt - avail;
        compute_fft_segment(samples, start_k, avail, n_fft, win_lut, w_sum, remove_dc, g_fft_re, g_fft_im);
        out_pamp[0] = (g_fft_re[0] * g_fft_re[0] + g_fft_im[0] * g_fft_im[0]) / norm2;
        for (int i = 1; i < half; i++) {
            out_pamp[i] = 4.0 * (g_fft_re[i] * g_fft_re[i] + g_fft_im[i] * g_fft_im[i]) / norm2;
        }
        out_pamp[half] = (g_fft_re[half] * g_fft_re[half] + g_fft_im[half] * g_fft_im[half]) / norm2;
        return;
    }

    uint32_t step = (uint32_t)(n_fft / 4);
    if (step < 1U) step = 1U;
    uint32_t max_segs = 1U + (snap_cnt - (uint32_t)n_fft) / step;
    if (max_segs > SPEC_WELCH_MAX_SEGS) max_segs = SPEC_WELCH_MAX_SEGS;

    for (int i = 0; i <= half; i++) out_pamp[i] = 0.0;

    for (uint32_t s = 0; s < max_segs; s++) {
        uint32_t end_k = snap_cnt - s * step;
        uint32_t start_k = end_k - (uint32_t)n_fft;
        compute_fft_segment(samples, start_k, (uint32_t)n_fft, n_fft, win_lut, w_sum, remove_dc, g_fft_re, g_fft_im);
        out_pamp[0] += (g_fft_re[0] * g_fft_re[0] + g_fft_im[0] * g_fft_im[0]) / norm2;
        for (int i = 1; i < half; i++) {
            out_pamp[i] += 4.0 * (g_fft_re[i] * g_fft_re[i] + g_fft_im[i] * g_fft_im[i]) / norm2;
        }
        out_pamp[half] += (g_fft_re[half] * g_fft_re[half] + g_fft_im[half] * g_fft_im[half]) / norm2;
    }
    double inv_m = 1.0 / (double)max_segs;
    for (int i = 0; i <= half; i++) out_pamp[i] *= inv_m;
}

static void compute_spectrum_slice_buf(const double *samples, uint32_t start_k, uint32_t count_m,
                                       int n_fft, const double *win_lut, double w_sum,
                                       bool remove_dc, double *out_mag) {
    compute_fft_segment(samples, start_k, count_m, n_fft, win_lut, w_sum, remove_dc, g_fft_re, g_fft_im);
    double norm = (w_sum > 1e-12) ? w_sum : 1.0;
    int half = n_fft / 2;
    out_mag[0] = hypot(g_fft_re[0], g_fft_im[0]) / norm;
    for (int i = 1; i < half; i++) {
        out_mag[i] = 2.0 * hypot(g_fft_re[i], g_fft_im[i]) / norm;
    }
    out_mag[half] = hypot(g_fft_re[half], g_fft_im[half]) / norm;
}

/* Преобразование частоты в координату X (поддержка Лин. F и Лог. F) */
static double freq_to_norm_x(double f, double f_min, double f_max, bool log_f) {
    if (log_f) {
        double lo = (f_min > 1e-4) ? f_min : 1e-4;
        double hi = (f_max > lo * 1.001) ? f_max : (lo * 10.0);
        if (f <= lo) return 0.0;
        if (f >= hi) return 1.0;
        return (log10(f) - log10(lo)) / (log10(hi) - log10(lo));
    }
    double span = f_max - f_min;
    if (span <= 1e-12) return 0.0;
    return (f - f_min) / span;
}

static double norm_x_to_freq(double u, double f_min, double f_max, bool log_f) {
    if (u < 0.0) u = 0.0;
    if (u > 1.0) u = 1.0;
    if (log_f) {
        double lo = (f_min > 1e-4) ? f_min : 1e-4;
        double hi = (f_max > lo * 1.001) ? f_max : (lo * 10.0);
        return pow(10.0, log10(lo) + u * (log10(hi) - log10(lo)));
    }
    return f_min + u * (f_max - f_min);
}

static void get_effective_freq_bounds(double f_frame, int n_fft, double *out_fmin, double *out_fmax) {
    double f_nyq = f_frame * 0.5;
    if (f_nyq < 1e-3) f_nyq = 1.0;
    double df = f_frame / (double)n_fft;
    double fmin = g_spec_auto_f ? (g_spec_freq_log ? fmax(df, f_nyq * 1e-4) : 0.0) : g_spec_f_min;
    double fmax_v = g_spec_auto_f ? f_nyq : g_spec_f_max;
    if (g_spec_freq_log) {
        double min_log = fmax(df * 0.5, 1e-3);
        if (fmin < min_log) fmin = min_log;
    } else {
        if (fmin < 0.0) fmin = 0.0;
    }
    if (fmax_v > f_nyq) fmax_v = f_nyq;
    if (fmax_v <= fmin + 1e-6) {
        fmin = g_spec_freq_log ? fmax(df, f_nyq * 1e-4) : 0.0;
        fmax_v = f_nyq;
    }
    *out_fmin = fmin;
    *out_fmax = fmax_v;
}

static void sync_spec_scale_edits(double f_min, double f_max, double y_min, double y_max) {
    if (!hSpecWnd || !IsWindow(hSpecWnd)) return;
    HWND focus = GetFocus();
    char buf[32];
    if (hSpecEdtFMin && focus != hSpecEdtFMin) {
        format_freq_edit(f_min, buf, sizeof(buf));
        SetWindowTextA(hSpecEdtFMin, buf);
    }
    if (hSpecEdtFMax && focus != hSpecEdtFMax) {
        format_freq_edit(f_max, buf, sizeof(buf));
        SetWindowTextA(hSpecEdtFMax, buf);
    }
    if (hSpecEdtYMin && focus != hSpecEdtYMin) {
        snprintf(buf, sizeof(buf), (fabs(y_min) < 1.0 && fabs(y_min) > 1e-6) ? "%.4g" : "%.1f", y_min);
        SetWindowTextA(hSpecEdtYMin, buf);
    }
    if (hSpecEdtYMax && focus != hSpecEdtYMax) {
        snprintf(buf, sizeof(buf), (fabs(y_max) < 1.0 && fabs(y_max) > 1e-6) ? "%.4g" : "%.1f", y_max);
        SetWindowTextA(hSpecEdtYMax, buf);
    }
}

/* Отрисовка гибкой сетки частот (Линейная с 1-2-5 шагом или Логарифмическая по декадам) */
static void draw_freq_grid(HDC memDC, int padL, int padT, int plotW, int plotH,
                           double f_min, double f_max, bool log_f, bool draw_labels,
                           HPEN gridPen, HPEN minorPen, HPEN axisPen) {
    int last_lbl_right = -1000;
    if (log_f) {
        double log_lo = log10(fmax(f_min, 1e-4));
        double log_hi = log10(fmax(f_max, f_min * 1.01));
        int dec_lo = (int)floor(log_lo);
        int dec_hi = (int)ceil(log_hi);
        double decades = log_hi - log_lo;

        for (int d = dec_lo; d <= dec_hi; d++) {
            double base = pow(10.0, (double)d);
            for (int m = 1; m <= 9; m++) {
                double f = base * (double)m;
                if (f < f_min * 0.999 || f > f_max * 1.001) continue;
                double u = freq_to_norm_x(f, f_min, f_max, true);
                int x = padL + (int)lround(u * (double)plotW);
                SelectObject(memDC, (m == 1) ? gridPen : minorPen);
                MoveToEx(memDC, x, padT, NULL);
                LineTo(memDC, x, padT + plotH);

                bool show_lbl = (m == 1) || (decades < 2.2 && (m == 2 || m == 5)) || (decades < 0.8 && (m == 3 || m == 7));
                if (draw_labels && show_lbl && x - 26 > last_lbl_right) {
                    char flbl[28];
                    format_freq_u8(f, flbl, sizeof(flbl), true);
                    int tx = x - 20;
                    if (tx < padL) tx = padL;
                    if (tx > padL + plotW - 44) tx = padL + plotW - 44;
                    text_out_u8(memDC, tx, padT + plotH + 4, flbl);
                    last_lbl_right = tx + 50;
                }
            }
        }
    } else {
        double span = f_max - f_min;
        if (span <= 1e-12) span = 1.0;
        double raw_step = span / 8.0;
        double p10 = pow(10.0, floor(log10(raw_step)));
        double norm = raw_step / p10;
        double step = (norm <= 1.0) ? 1.0 * p10 : (norm <= 2.0) ? 2.0 * p10 : (norm <= 5.0) ? 5.0 * p10 : 10.0 * p10;
        double f0 = ceil(f_min / step - 1e-9) * step;

        for (double f = f0; f <= f_max + step * 1e-6; f += step) {
            double u = (f - f_min) / span;
            if (u < -0.001 || u > 1.001) continue;
            int x = padL + (int)lround(u * (double)plotW);
            SelectObject(memDC, (fabs(u) < 0.002) ? axisPen : gridPen);
            MoveToEx(memDC, x, padT, NULL);
            LineTo(memDC, x, padT + plotH);
            if (draw_labels && x - 24 > last_lbl_right) {
                char flbl[28];
                format_freq_u8(f, flbl, sizeof(flbl), true);
                int tx = x - 20;
                if (tx < padL) tx = padL;
                if (tx > padL + plotW - 46) tx = padL + plotW - 46;
                text_out_u8(memDC, tx, padT + plotH + 4, flbl);
                last_lbl_right = tx + 52;
            }
        }
    }
    SelectObject(memDC, axisPen);
    MoveToEx(memDC, padL, padT, NULL);
    LineTo(memDC, padL, padT + plotH);
}

/* Преобразование накопленной мощности амплитуд (V_peak^2) в выбранную величину шкалы Y */
static double pamp_to_display_val(double pamp, int bin, int half, double enbw, int scale_mode) {
    double psd = (bin == 0 || bin == half) ? (pamp / enbw) : (0.5 * pamp / enbw);
    switch (scale_mode) {
        case 0:  return sqrt(fmax(pamp, 0.0));                          /* Амплитуда, В */
        case 1:  return 10.0 * log10(fmax(pamp, 1e-14));                /* Амплитуда, дБВ */
        case 2:  return 10.0 * log10(fmax(psd,  1e-18));                /* СПМ (PSD), дБВ/√Гц */
        case 3:  return sqrt(fmax(psd,  0.0));                          /* СПМ (ASD), В/√Гц */
        default: return sqrt(fmax(pamp, 0.0));
    }
}

static void format_y_tick(double v, int scale_mode, double y_span, char *buf, size_t sz) {
    if (scale_mode == 1 || scale_mode == 2) {
        snprintf(buf, sz, "%+6.1f", v);
    } else if (y_span < 1e-3) {
        snprintf(buf, sz, "%6.2e", v);
    } else if (y_span < 0.05) {
        snprintf(buf, sz, "%6.4f", v);
    } else if (y_span < 0.5) {
        snprintf(buf, sz, "%6.3f", v);
    } else if (y_span < 5.0) {
        snprintf(buf, sz, "%6.2f", v);
    } else {
        snprintf(buf, sz, "%6.1f", v);
    }
}

static void project_3d(double u, double v, double h_val,
                       double yaw_rad, double pitch_rad,
                       double cx, double cy, double scale,
                       int *sx, int *sy) {
    double x = u - 0.5;
    double z = v - 0.5;
    double y = h_val - 0.35;

    double cyaw = cos(yaw_rad), syaw = sin(yaw_rad);
    double cpitch = cos(pitch_rad), spitch = sin(pitch_rad);

    double x1 = x * cyaw + z * syaw;
    double z1 = -x * syaw + z * cyaw;
    double y1 = y;

    double y2 = y1 * cpitch + z1 * spitch;
    double z2 = -y1 * spitch + z1 * cpitch;

    const double cam_dist = 3.2;
    double denom = cam_dist + z2;
    if (denom < 0.5) denom = 0.5;
    double persp = cam_dist / denom;

    *sx = (int)lround(cx + x1 * scale * persp);
    *sy = (int)lround(cy - y2 * scale * persp);
}

static void draw_spectrum_2d(HDC memDC, int w, int h, uint32_t ch, double f_frame,
                             const double *snap, uint32_t snap_cnt, uint64_t snap_seq) {
    int padL = 74, padR = 18, padT = 32, padB = 38;
    int plotW = w - padL - padR;
    int plotH = h - padT - padB;
    if (plotW <= 20 || plotH <= 20) return;

    int n_fft = get_spec_fft_size();
    int half = n_fft / 2;
    uint32_t avail = (snap_cnt < (uint32_t)n_fft) ? snap_cnt : (uint32_t)n_fft;

    double w_sum = 0.0, w_sq = 0.0;
    build_window_lut(g_spec_win_type, (int)avail, g_win_lut, &w_sum, &w_sq);
    double enbw = (w_sum > 1e-12) ? (f_frame * w_sq / (w_sum * w_sum)) : (f_frame / (double)n_fft);
    if (enbw < 1e-9) enbw = 1e-9;

    bool params_changed = (g_spec_avg_ch != ch || g_spec_avg_nfft != n_fft ||
                           g_spec_avg_win != g_spec_win_type || g_spec_avg_mode_c != g_spec_avg_mode ||
                           g_spec_avg_dc != g_spec_remove_dc || fabs(g_spec_avg_fs - f_frame) > 1e-6);
    if (params_changed) {
        g_spec_avg_count = 0;
        g_spec_avg_last_seq = (uint64_t)-1;
        g_spec_avg_ch = ch;
        g_spec_avg_nfft = n_fft;
        g_spec_avg_win = g_spec_win_type;
        g_spec_avg_mode_c = g_spec_avg_mode;
        g_spec_avg_dc = g_spec_remove_dc;
        g_spec_avg_fs = f_frame;
    }

    if (snap_seq != g_spec_avg_last_seq || g_spec_avg_count == 0) {
        bool use_welch = (g_spec_avg_mode != 0);
        compute_welch_pamp(snap, snap_cnt, n_fft, g_win_lut, w_sum, g_spec_remove_dc, use_welch, g_spec_inst_pamp);
        if (g_spec_avg_count == 0 || g_spec_avg_mode == 0) {
            memcpy(g_spec_avg_pamp, g_spec_inst_pamp, (size_t)(half + 1) * sizeof(double));
            g_spec_avg_count = 1;
        } else if (g_spec_avg_mode == 5) {
            g_spec_avg_count++;
            for (int i = 0; i <= half; i++) {
                if (g_spec_inst_pamp[i] > g_spec_avg_pamp[i]) g_spec_avg_pamp[i] = g_spec_inst_pamp[i];
            }
        } else {
            g_spec_avg_count++;
            double n_eff = (g_spec_avg_mode == 1) ? 4.0 : (g_spec_avg_mode == 2) ? 16.0 :
                           (g_spec_avg_mode == 3) ? 64.0 : (double)g_spec_avg_count;
            if ((double)g_spec_avg_count < n_eff) n_eff = (double)g_spec_avg_count;
            double alpha = 1.0 / n_eff;
            double om = 1.0 - alpha;
            for (int i = 0; i <= half; i++) {
                g_spec_avg_pamp[i] = om * g_spec_avg_pamp[i] + alpha * g_spec_inst_pamp[i];
            }
        }
        g_spec_avg_last_seq = snap_seq;
    }

    double f_min = 0.0, f_max = f_frame * 0.5;
    get_effective_freq_bounds(f_frame, n_fft, &f_min, &f_max);
    bool log_f = (g_spec_freq_log != 0);
    bool is_db = (g_spec_scale_mode == 1 || g_spec_scale_mode == 2);

    /* Поиск пика в видимой полосе [f_min .. f_max] */
    double peak_val = -1e30;
    double max_vis = -1e30;
    int peak_bin = 1;
    for (int i = 0; i <= half; i++) {
        double fi = ((double)i * f_frame) / (double)n_fft;
        if (fi < f_min || fi > f_max) continue;
        double dv = pamp_to_display_val(g_spec_avg_pamp[i], i, half, enbw, g_spec_scale_mode);
        if (dv > max_vis) max_vis = dv;
        if (i >= 1 && dv > peak_val) {
            peak_val = dv;
            peak_bin = i;
        }
    }
    if (peak_val < -1e20) {
        peak_bin = 1;
        peak_val = pamp_to_display_val(g_spec_avg_pamp[1], 1, half, enbw, g_spec_scale_mode);
        max_vis = peak_val;
    }

    double y_min = g_spec_y_min, y_max = g_spec_y_max;
    if (g_spec_auto_y) {
        if (is_db) {
            double top_db = ceil((max_vis + 8.0) / 10.0) * 10.0;
            if (top_db < -20.0) top_db = -20.0;
            if (top_db > 40.0) top_db = 40.0;
            if (g_spec_autoy_scale_c != g_spec_scale_mode) {
                g_spec_autoy_top = top_db;
                g_spec_autoy_low_cnt = 0;
                g_spec_autoy_scale_c = g_spec_scale_mode;
            } else if (top_db > g_spec_autoy_top) {
                g_spec_autoy_top = top_db;
                g_spec_autoy_low_cnt = 0;
            } else if (top_db < g_spec_autoy_top - 15.0) {
                if (++g_spec_autoy_low_cnt >= 12) {
                    g_spec_autoy_top = top_db;
                    g_spec_autoy_low_cnt = 0;
                }
            } else {
                g_spec_autoy_low_cnt = 0;
            }
            y_max = g_spec_autoy_top;
            y_min = y_max - 110.0;
        } else {
            double ceil_v = max_vis * 1.18;
            if (ceil_v < 1e-5) ceil_v = 1e-5;
            double p10 = pow(10.0, floor(log10(ceil_v)));
            double nv = ceil_v / p10;
            double target = (nv <= 1.0) ? 1.0 * p10 : (nv <= 2.0) ? 2.0 * p10 : (nv <= 5.0) ? 5.0 * p10 : 10.0 * p10;
            if (g_spec_autoy_scale_c != g_spec_scale_mode || g_spec_autoy_top <= 0.0) {
                g_spec_autoy_top = target;
                g_spec_autoy_low_cnt = 0;
                g_spec_autoy_scale_c = g_spec_scale_mode;
            } else if (target > g_spec_autoy_top) {
                g_spec_autoy_top = target;
                g_spec_autoy_low_cnt = 0;
            } else if (max_vis < g_spec_autoy_top * 0.35) {
                if (++g_spec_autoy_low_cnt >= 12) {
                    g_spec_autoy_top = target;
                    g_spec_autoy_low_cnt = 0;
                }
            } else {
                g_spec_autoy_low_cnt = 0;
            }
            y_min = 0.0;
            y_max = g_spec_autoy_top;
        }
    } else if (y_max <= y_min + 1e-9) {
        y_max = y_min + (is_db ? 100.0 : 1.0);
    }

    g_spec_last_plot_rc.left = padL;
    g_spec_last_plot_rc.top = padT;
    g_spec_last_plot_rc.right = padL + plotW;
    g_spec_last_plot_rc.bottom = padT + plotH;
    g_spec_last_view_fmin = f_min;
    g_spec_last_view_fmax = f_max;
    g_spec_last_view_ymin = y_min;
    g_spec_last_view_ymax = y_max;
    sync_spec_scale_edits(f_min, f_max, y_min, y_max);

    HPEN gridPen  = CreatePen(PS_DOT, 1, RGB(42, 52, 66));
    HPEN minorPen = CreatePen(PS_DOT, 1, RGB(26, 33, 44));
    HPEN axisPen  = CreatePen(PS_SOLID, 1, RGB(82, 96, 115));
    HPEN oldPen   = (HPEN)SelectObject(memDC, gridPen);
    SetBkMode(memDC, TRANSPARENT);
    SelectObject(memDC, hFontMono);
    SetTextColor(memDC, RGB(148, 163, 184));

    for (int i = 0; i <= 8; i++) {
        int y = padT + (plotH * i) / 8;
        SelectObject(memDC, (i == 8) ? axisPen : gridPen);
        MoveToEx(memDC, padL, y, NULL);
        LineTo(memDC, padL + plotW, y);
        double v_lbl = y_max - ((y_max - y_min) * (double)i) / 8.0;
        char lbl[24];
        format_y_tick(v_lbl, g_spec_scale_mode, y_max - y_min, lbl, sizeof(lbl));
        text_out_u8(memDC, 4, y - 7, lbl);
    }

    draw_freq_grid(memDC, padL, padT, plotW, plotH, f_min, f_max, log_f, true, gridPen, minorPen, axisPen);

    /* Отрисовка кривой спектра и полигональной заливки */
    int savedDC = SaveDC(memDC);
    IntersectClipRect(memDC, padL, padT, padL + plotW + 1, padT + plotH + 1);

    COLORREF col = g_trace_colors[ch % MAX_VISIBLE_TRACES];
    HPEN specPen = CreatePen(PS_SOLID, 2, col);
    HBRUSH fillBr = CreateSolidBrush(RGB(GetRValue(col) / 4, GetGValue(col) / 4, GetBValue(col) / 4));

    static POINT poly_pts[SPEC_MAX_FFT / 2 + 4];
    int n_pts = 0;
    int start_i = log_f ? 1 : 0;
    for (int i = start_i; i <= half; i++) {
        double fi = ((double)i * f_frame) / (double)n_fft;
        if (fi < f_min * 0.99 && i < half) {
            double fn = ((double)(i + 1) * f_frame) / (double)n_fft;
            if (fn < f_min) continue;
        }
        double u = freq_to_norm_x(fi, f_min, f_max, log_f);
        double val = pamp_to_display_val(g_spec_avg_pamp[i], i, half, enbw, g_spec_scale_mode);
        double norm_y = (val - y_min) / (y_max - y_min);
        if (norm_y < 0.0) norm_y = 0.0;
        if (norm_y > 1.0) norm_y = 1.0;
        poly_pts[n_pts].x = padL + (int)lround(u * (double)plotW);
        poly_pts[n_pts].y = padT + (int)lround((1.0 - norm_y) * (double)plotH);
        n_pts++;
        if (fi > f_max) break;
    }

    int base_y = padT + plotH;
    if (n_pts >= 2) {
        poly_pts[n_pts].x = poly_pts[n_pts - 1].x;
        poly_pts[n_pts].y = base_y;
        poly_pts[n_pts + 1].x = poly_pts[0].x;
        poly_pts[n_pts + 1].y = base_y;

        SelectObject(memDC, GetStockObject(NULL_PEN));
        SelectObject(memDC, fillBr);
        Polygon(memDC, poly_pts, n_pts + 2);

        SelectObject(memDC, specPen);
        Polyline(memDC, poly_pts, n_pts);
    }

    /* Маркер пиковой частоты (параболическая интерполяция в лог-мощности) */
    double peak_freq = ((double)peak_bin * f_frame) / (double)n_fft;
    if (peak_bin > 1 && peak_bin < half) {
        double a = log(fmax(g_spec_avg_pamp[peak_bin - 1], 1e-18));
        double b = log(fmax(g_spec_avg_pamp[peak_bin],     1e-18));
        double c = log(fmax(g_spec_avg_pamp[peak_bin + 1], 1e-18));
        double den = (a - 2.0 * b + c);
        if (fabs(den) > 1e-12) {
            double delta = 0.5 * (a - c) / den;
            if (delta > -0.5 && delta < 0.5) {
                peak_freq = (((double)peak_bin + delta) * f_frame) / (double)n_fft;
            }
        }
    }
    if (peak_freq >= f_min && peak_freq <= f_max) {
        double p_u = freq_to_norm_x(peak_freq, f_min, f_max, log_f);
        double p_norm = (peak_val - y_min) / (y_max - y_min);
        if (p_norm < 0.0) p_norm = 0.0;
        if (p_norm > 1.0) p_norm = 1.0;
        int px_pk = padL + (int)lround(p_u * (double)plotW);
        int py_pk = padT + (int)lround((1.0 - p_norm) * (double)plotH);
        HBRUSH pkBr = CreateSolidBrush(RGB(250, 204, 21));
        HBRUSH oldBr = (HBRUSH)SelectObject(memDC, pkBr);
        Ellipse(memDC, px_pk - 4, py_pk - 4, px_pk + 5, py_pk + 5);
        SelectObject(memDC, oldBr);
        DeleteObject(pkBr);
    }

    /* Интерактивный курсор (перекрестие) */
    char cur_str[96] = "";
    if (g_spec_hover &&
        g_spec_hover_pt.x >= padL && g_spec_hover_pt.x <= padL + plotW &&
        g_spec_hover_pt.y >= padT && g_spec_hover_pt.y <= padT + plotH) {
        HPEN curPen = CreatePen(PS_DASH, 1, RGB(148, 163, 184));
        SelectObject(memDC, curPen);
        MoveToEx(memDC, g_spec_hover_pt.x, padT, NULL);
        LineTo(memDC, g_spec_hover_pt.x, padT + plotH);
        MoveToEx(memDC, padL, g_spec_hover_pt.y, NULL);
        LineTo(memDC, padL + plotW, g_spec_hover_pt.y);
        DeleteObject(curPen);

        double cu = (double)(g_spec_hover_pt.x - padL) / (double)plotW;
        double cf = norm_x_to_freq(cu, f_min, f_max, log_f);
        int cbin = (int)lround((cf * (double)n_fft) / f_frame);
        if (cbin < 0) cbin = 0;
        if (cbin > half) cbin = half;
        double cv = pamp_to_display_val(g_spec_avg_pamp[cbin], cbin, half, enbw, g_spec_scale_mode);
        char cf_s[28];
        format_freq_u8(cf, cf_s, sizeof(cf_s), false);
        const char *u_y = (g_spec_scale_mode == 0) ? tr("В", "V") :
                          (g_spec_scale_mode == 1) ? tr("дБВ", "dBV") :
                          (g_spec_scale_mode == 2) ? tr("дБВ/√Гц", "dBV/√Hz") : tr("В/√Гц", "V/√Hz");
        snprintf(cur_str, sizeof(cur_str), " | %s: %s (%.3g %s)", tr("Курсор", "Cursor"), cf_s, cv, u_y);
    }

    RestoreDC(memDC, savedDC);
    SelectObject(memDC, oldPen);
    DeleteObject(specPen);
    DeleteObject(fillBr);
    DeleteObject(gridPen);
    DeleteObject(minorPen);
    DeleteObject(axisPen);

    const char *unit_y = (g_spec_scale_mode == 0) ? tr("В", "V") :
                         (g_spec_scale_mode == 1) ? tr("дБВ", "dBV") :
                         (g_spec_scale_mode == 2) ? tr("дБВ/√Гц", "dBV/√Hz") : tr("В/√Гц", "V/√Hz");
    char s_df[28], s_fs[28], s_pk[28];
    format_freq_u8(f_frame / (double)n_fft, s_df, sizeof(s_df), false);
    format_freq_u8(f_frame, s_fs, sizeof(s_fs), false);
    format_freq_u8(peak_freq, s_pk, sizeof(s_pk), false);

    char hdr[320];
    snprintf(hdr, sizeof(hdr),
             tr("2D LCH%u | N=%d (df=%s) | fs=%s | Уср=%u | Пик: %s (%.3g %s)%s",
                "2D LCH%u | N=%d (df=%s) | fs=%s | Avg=%u | Peak: %s (%.3g %s)%s"),
             ch, n_fft, s_df, s_fs, g_spec_avg_count, s_pk, peak_val, unit_y, cur_str);
    SetTextColor(memDC, RGB(226, 232, 240));
    text_out_u8(memDC, padL, 7, hdr);
}

/* ==================== ИЗМЕРЕНИЕ АЧХ И ФЧХ В ПОЛОСЕ ЧАСТОТ (БОДЕ) ==================== */
static void draw_bode_frf(HDC memDC, int w, int h, uint32_t ch_in, uint32_t ch_out, double f_frame,
                          const double *snap_x, const double *snap_y, uint32_t snap_cnt, uint64_t snap_seq) {
    int padL = 74, padR = 20, padT = 32, padB = 34, gapH = 26;
    int plotW = w - padL - padR;
    int totalH = h - padT - padB - gapH;
    if (plotW <= 20 || totalH <= 60) return;

    int magH = (totalH * 52) / 100;
    int phsH = totalH - magH;
    int magT = padT;
    int phsT = padT + magH + gapH;

    int n_fft = get_spec_fft_size();
    int half = n_fft / 2;
    uint32_t avail = (snap_cnt < (uint32_t)n_fft) ? snap_cnt : (uint32_t)n_fft;

    double w_sum = 0.0, w_sq = 0.0;
    build_window_lut(g_spec_win_type, (int)avail, g_win_lut, &w_sum, &w_sq);

    bool params_changed = (g_frf_ch_in != ch_in || g_frf_ch_out != ch_out ||
                           g_frf_nfft != n_fft || g_frf_win != g_spec_win_type ||
                           g_frf_avg_mode_c != g_spec_avg_mode || g_frf_dc != g_spec_remove_dc ||
                           fabs(g_frf_fs - f_frame) > 1e-6);
    if (params_changed) {
        g_frf_count = 0;
        g_frf_last_seq = (uint64_t)-1;
        g_frf_ch_in = ch_in;
        g_frf_ch_out = ch_out;
        g_frf_nfft = n_fft;
        g_frf_win = g_spec_win_type;
        g_frf_avg_mode_c = g_spec_avg_mode;
        g_frf_dc = g_spec_remove_dc;
        g_frf_fs = f_frame;
    }

    if (snap_seq != g_frf_last_seq || g_frf_count == 0) {
        bool use_welch = (g_spec_avg_mode != 0) && (snap_cnt >= (uint32_t)n_fft);
        uint32_t step = (uint32_t)(n_fft / 4);
        if (step < 1U) step = 1U;
        uint32_t n_segs = use_welch ? (1U + (snap_cnt - (uint32_t)n_fft) / step) : 1U;
        if (n_segs > SPEC_WELCH_MAX_SEGS) n_segs = SPEC_WELCH_MAX_SEGS;

        for (int i = 0; i <= half; i++) {
            g_frf_inst_sxx[i] = 0.0;
            g_frf_inst_syy[i] = 0.0;
            g_frf_inst_syx_re[i] = 0.0;
            g_frf_inst_syx_im[i] = 0.0;
        }

        for (uint32_t s = 0; s < n_segs; s++) {
            uint32_t seg_len = use_welch ? (uint32_t)n_fft : avail;
            uint32_t end_k = snap_cnt - s * step;
            uint32_t start_k = end_k - seg_len;
            compute_fft_segment(snap_x, start_k, seg_len, n_fft, g_win_lut, w_sum, g_spec_remove_dc, g_fft_re,  g_fft_im);
            compute_fft_segment(snap_y, start_k, seg_len, n_fft, g_win_lut, w_sum, g_spec_remove_dc, g_fft_re2, g_fft_im2);
            for (int i = 0; i <= half; i++) {
                double xr = g_fft_re[i],  xi = g_fft_im[i];
                double yr = g_fft_re2[i], yi = g_fft_im2[i];
                g_frf_inst_sxx[i]    += xr * xr + xi * xi;
                g_frf_inst_syy[i]    += yr * yr + yi * yi;
                /* Y * conj(X) = (yr + j*yi)*(xr - j*xi) */
                g_frf_inst_syx_re[i] += yr * xr + yi * xi;
                g_frf_inst_syx_im[i] += yi * xr - yr * xi;
            }
        }
        double inv_m = 1.0 / (double)n_segs;
        for (int i = 0; i <= half; i++) {
            g_frf_inst_sxx[i]    *= inv_m;
            g_frf_inst_syy[i]    *= inv_m;
            g_frf_inst_syx_re[i] *= inv_m;
            g_frf_inst_syx_im[i] *= inv_m;
        }

        if (g_frf_count == 0 || g_spec_avg_mode == 0) {
            memcpy(g_frf_sxx,    g_frf_inst_sxx,    (size_t)(half + 1) * sizeof(double));
            memcpy(g_frf_syy,    g_frf_inst_syy,    (size_t)(half + 1) * sizeof(double));
            memcpy(g_frf_syx_re, g_frf_inst_syx_re, (size_t)(half + 1) * sizeof(double));
            memcpy(g_frf_syx_im, g_frf_inst_syx_im, (size_t)(half + 1) * sizeof(double));
            g_frf_count = 1;
        } else {
            g_frf_count++;
            /* В режимах Накопление (4) и Макс. удерж. (5) накапливаем взаимный спектр для свип-измерения АЧХ/ФЧХ */
            double n_eff = (g_spec_avg_mode == 1) ? 4.0 : (g_spec_avg_mode == 2) ? 16.0 :
                           (g_spec_avg_mode == 3) ? 64.0 : (double)g_frf_count;
            if ((double)g_frf_count < n_eff) n_eff = (double)g_frf_count;
            double alpha = 1.0 / n_eff;
            double om = 1.0 - alpha;
            for (int i = 0; i <= half; i++) {
                g_frf_sxx[i]    = om * g_frf_sxx[i]    + alpha * g_frf_inst_sxx[i];
                g_frf_syy[i]    = om * g_frf_syy[i]    + alpha * g_frf_inst_syy[i];
                g_frf_syx_re[i] = om * g_frf_syx_re[i] + alpha * g_frf_inst_syx_re[i];
                g_frf_syx_im[i] = om * g_frf_syx_im[i] + alpha * g_frf_inst_syx_im[i];
            }
        }
        g_frf_last_seq = snap_seq;
    }

    double f_min = 0.0, f_max = f_frame * 0.5;
    get_effective_freq_bounds(f_frame, n_fft, &f_min, &f_max);
    bool log_f = (g_spec_freq_log != 0);
    bool mag_db = (g_spec_scale_mode == 1 || g_spec_scale_mode == 2);

    static double h_mag[SPEC_MAX_FFT / 2 + 1];
    static double h_phs[SPEC_MAX_FFT / 2 + 1];
    static double h_coh[SPEC_MAX_FFT / 2 + 1];

    double dt_mux = (g_spec_mux_comp && g_dev.adc_freq_acq > 1.0)
        ? (((double)ch_out - (double)ch_in) / g_dev.adc_freq_acq) : 0.0;

    double max_sxx = 0.0;
    for (int i = 1; i <= half; i++) {
        double fi = ((double)i * f_frame) / (double)n_fft;
        if (fi >= f_min && fi <= f_max && g_frf_sxx[i] > max_sxx) max_sxx = g_frf_sxx[i];
    }
    double sxx_floor = max_sxx * 1e-6;
    if (sxx_floor < 1e-16) sxx_floor = 1e-16;

    double band_gmax = -1e30, band_gmin = 1e30;
    double phs_min = 1e30, phs_max = -1e30;
    int valid_bins = 0;
    double prev_phs = 0.0;
    bool has_prev_phs = false;

    for (int i = 0; i <= half; i++) {
        double fi = ((double)i * f_frame) / (double)n_fft;
        double sxx = g_frf_sxx[i];
        double syy = g_frf_syy[i];
        double re  = g_frf_syx_re[i];
        double im  = g_frf_syx_im[i];
        double syx2 = re * re + im * im;

        double coh = (sxx > 1e-18 && syy > 1e-18) ? (syx2 / (sxx * syy)) : 0.0;
        if (coh < 0.0) coh = 0.0;
        if (coh > 1.0) coh = 1.0;
        if (sxx < sxx_floor) coh *= 0.1;
        h_coh[i] = coh;

        double gain = (sxx > 1e-18) ? (sqrt(syx2) / sxx) : 0.0;
        h_mag[i] = mag_db ? (20.0 * log10(fmax(gain, 1e-5))) : gain;

        double ph = atan2(im, re) - 2.0 * M_PI * fi * dt_mux;
        while (ph >  M_PI) ph -= 2.0 * M_PI;
        while (ph <= -M_PI) ph += 2.0 * M_PI;
        double deg = ph * (180.0 / M_PI);

        if (fi >= f_min && fi <= f_max && i >= 1) {
            if (g_spec_phase_unwrap && coh >= 0.20) {
                if (has_prev_phs) {
                    while (deg - prev_phs >  180.0) deg -= 360.0;
                    while (deg - prev_phs < -180.0) deg += 360.0;
                }
                prev_phs = deg;
                has_prev_phs = true;
            }
            if (coh >= 0.25) {
                if (h_mag[i] > band_gmax) band_gmax = h_mag[i];
                if (h_mag[i] < band_gmin) band_gmin = h_mag[i];
                if (deg < phs_min) phs_min = deg;
                if (deg > phs_max) phs_max = deg;
                valid_bins++;
            }
        }
        h_phs[i] = deg;
    }

    /* Поиск частоты среза -3 дБ в полосе */
    double f_cut3 = -1.0;
    if (mag_db && valid_bins >= 2) {
        double thresh3 = band_gmax - 3.0;
        bool seen_above = false;
        for (int i = 1; i <= half; i++) {
            double fi = ((double)i * f_frame) / (double)n_fft;
            if (fi < f_min || fi > f_max || h_coh[i] < 0.25) continue;
            if (h_mag[i] >= thresh3) {
                seen_above = true;
            } else if (seen_above) {
                f_cut3 = fi;
                break;
            }
        }
    }

    /* Диапазоны осей Y для АЧХ и ФЧХ */
    double y_min = g_spec_y_min, y_max = g_spec_y_max;
    if (g_spec_auto_y) {
        if (mag_db) {
            if (valid_bins > 0) {
                y_max = ceil((band_gmax + 6.0) / 10.0) * 10.0;
                y_min = floor((band_gmin - 10.0) / 10.0) * 10.0;
                if (y_max - y_min < 30.0) y_min = y_max - 30.0;
                if (y_min < -100.0) y_min = -100.0;
                if (y_max > 60.0) y_max = 60.0;
            } else {
                y_min = -60.0;
                y_max = 20.0;
            }
        } else {
            y_min = 0.0;
            y_max = (valid_bins > 0 && band_gmax > 0.05) ? (band_gmax * 1.25) : 2.0;
        }
    } else if (y_max <= y_min + 1e-6) {
        y_max = y_min + (mag_db ? 60.0 : 2.0);
    }

    double p_min = -180.0, p_max = 180.0;
    if (g_spec_phase_unwrap && valid_bins > 0) {
        p_min = floor((phs_min - 30.0) / 90.0) * 90.0;
        p_max = ceil((phs_max + 30.0) / 90.0) * 90.0;
        if (p_max - p_min < 180.0) {
            p_min -= 90.0;
            p_max += 90.0;
        }
    }

    g_spec_last_plot_rc.left = padL;
    g_spec_last_plot_rc.top = magT;
    g_spec_last_plot_rc.right = padL + plotW;
    g_spec_last_plot_rc.bottom = phsT + phsH;
    g_spec_last_view_fmin = f_min;
    g_spec_last_view_fmax = f_max;
    g_spec_last_view_ymin = y_min;
    g_spec_last_view_ymax = y_max;
    sync_spec_scale_edits(f_min, f_max, y_min, y_max);

    HPEN gridPen  = CreatePen(PS_DOT, 1, RGB(42, 52, 66));
    HPEN minorPen = CreatePen(PS_DOT, 1, RGB(26, 33, 44));
    HPEN axisPen  = CreatePen(PS_SOLID, 1, RGB(82, 96, 115));
    HPEN refPen   = CreatePen(PS_DASH, 1, RGB(100, 116, 139));
    HPEN oldPen   = (HPEN)SelectObject(memDC, gridPen);
    SetBkMode(memDC, TRANSPARENT);
    SelectObject(memDC, hFontMono);
    SetTextColor(memDC, RGB(148, 163, 184));

    /* --- Сетка верхнего графика (АЧХ) --- */
    for (int i = 0; i <= 4; i++) {
        int y = magT + (magH * i) / 4;
        SelectObject(memDC, (i == 4) ? axisPen : gridPen);
        MoveToEx(memDC, padL, y, NULL);
        LineTo(memDC, padL + plotW, y);
        double vl = y_max - ((y_max - y_min) * (double)i) / 4.0;
        char lbl[24];
        if (mag_db) snprintf(lbl, sizeof(lbl), "%+5.1fdB", vl);
        else        snprintf(lbl, sizeof(lbl), "%6.2f", vl);
        text_out_u8(memDC, 4, y - 7, lbl);
    }
    draw_freq_grid(memDC, padL, magT, plotW, magH, f_min, f_max, log_f, false, gridPen, minorPen, axisPen);

    /* Опорная линия 0 дБ (или 1.0 V/V) */
    double ref_v = mag_db ? 0.0 : 1.0;
    if (ref_v > y_min && ref_v < y_max) {
        int ry = magT + (int)lround((1.0 - (ref_v - y_min) / (y_max - y_min)) * (double)magH);
        SelectObject(memDC, refPen);
        MoveToEx(memDC, padL, ry, NULL);
        LineTo(memDC, padL + plotW, ry);
    }

    /* --- Сетка нижнего графика (ФЧХ) --- */
    for (int i = 0; i <= 4; i++) {
        int y = phsT + (phsH * i) / 4;
        SelectObject(memDC, (i == 4) ? axisPen : gridPen);
        MoveToEx(memDC, padL, y, NULL);
        LineTo(memDC, padL + plotW, y);
        double pl = p_max - ((p_max - p_min) * (double)i) / 4.0;
        char lbl[24];
        snprintf(lbl, sizeof(lbl), "%+5.0f°", pl);
        text_out_u8(memDC, 8, y - 7, lbl);
    }
    draw_freq_grid(memDC, padL, phsT, plotW, phsH, f_min, f_max, log_f, true, gridPen, minorPen, axisPen);

    /* Подписи осей графиков */
    SetTextColor(memDC, RGB(56, 189, 248));
    text_out_u8(memDC, padL + 6, magT + 3,
                mag_db ? tr("АЧХ |H(f)|, дБ", "AFC |H(f)|, dB")
                       : tr("АЧХ |H(f)|, В/В", "AFC |H(f)|, V/V"));
    SetTextColor(memDC, RGB(74, 222, 128));
    text_out_u8(memDC, padL + 6, phsT + 3,
                g_spec_phase_unwrap ? tr("ФЧХ ∠H(f), град (разверн.)", "PFC ∠H(f), deg (unwrapped)")
                                    : tr("ФЧХ ∠H(f), град [-180°..+180°]", "PFC ∠H(f), deg [-180°..+180°]"));

    /* --- Отрисовка кривых АЧХ и ФЧХ с цветовой индикацией когерентности --- */
    HPEN magHiPen  = CreatePen(PS_SOLID, 2, RGB(56, 189, 248));
    HPEN magLoPen  = CreatePen(PS_SOLID, 1, RGB(51, 65, 85));
    HPEN phsHiPen  = CreatePen(PS_SOLID, 2, RGB(74, 222, 128));
    HPEN phsLoPen  = CreatePen(PS_SOLID, 1, RGB(51, 65, 85));

    /* АЧХ */
    int savedMag = SaveDC(memDC);
    IntersectClipRect(memDC, padL, magT, padL + plotW + 1, magT + magH + 1);
    bool have_prev = false;
    int px_prev = 0, py_prev = 0;
    for (int i = 1; i <= half; i++) {
        double fi = ((double)i * f_frame) / (double)n_fft;
        if (fi < f_min * 0.98) continue;
        double u = freq_to_norm_x(fi, f_min, f_max, log_f);
        double ny = (h_mag[i] - y_min) / (y_max - y_min);
        if (ny < 0.0) ny = 0.0;
        if (ny > 1.0) ny = 1.0;
        int px = padL + (int)lround(u * (double)plotW);
        int py = magT + (int)lround((1.0 - ny) * (double)magH);
        if (have_prev) {
            bool hi = (h_coh[i] >= 0.25 && h_coh[i - 1] >= 0.25);
            SelectObject(memDC, hi ? magHiPen : magLoPen);
            MoveToEx(memDC, px_prev, py_prev, NULL);
            LineTo(memDC, px, py);
        }
        px_prev = px; py_prev = py; have_prev = true;
        if (fi > f_max) break;
    }
    if (f_cut3 > f_min && f_cut3 < f_max) {
        double cu = freq_to_norm_x(f_cut3, f_min, f_max, log_f);
        int cx = padL + (int)lround(cu * (double)plotW);
        HPEN cutPen = CreatePen(PS_DASH, 1, RGB(250, 204, 21));
        SelectObject(memDC, cutPen);
        MoveToEx(memDC, cx, magT, NULL);
        LineTo(memDC, cx, magT + magH);
        DeleteObject(cutPen);
    }
    RestoreDC(memDC, savedMag);

    /* ФЧХ */
    int savedPhs = SaveDC(memDC);
    IntersectClipRect(memDC, padL, phsT, padL + plotW + 1, phsT + phsH + 1);
    have_prev = false;
    for (int i = 1; i <= half; i++) {
        double fi = ((double)i * f_frame) / (double)n_fft;
        if (fi < f_min * 0.98) continue;
        double u = freq_to_norm_x(fi, f_min, f_max, log_f);
        double np = (h_phs[i] - p_min) / (p_max - p_min);
        if (np < 0.0) np = 0.0;
        if (np > 1.0) np = 1.0;
        int px = padL + (int)lround(u * (double)plotW);
        int py = phsT + (int)lround((1.0 - np) * (double)phsH);
        if (have_prev) {
            bool wrap_jump = (!g_spec_phase_unwrap && fabs(h_phs[i] - h_phs[i - 1]) > 180.0);
            if (!wrap_jump) {
                bool hi = (h_coh[i] >= 0.25 && h_coh[i - 1] >= 0.25);
                SelectObject(memDC, hi ? phsHiPen : phsLoPen);
                MoveToEx(memDC, px_prev, py_prev, NULL);
                LineTo(memDC, px, py);
            }
        }
        px_prev = px; py_prev = py; have_prev = true;
        if (fi > f_max) break;
    }
    RestoreDC(memDC, savedPhs);

    /* Синхронизированный курсор по обоим графикам Боде */
    char cur_str[128] = "";
    if (g_spec_hover &&
        g_spec_hover_pt.x >= padL && g_spec_hover_pt.x <= padL + plotW &&
        g_spec_hover_pt.y >= magT && g_spec_hover_pt.y <= phsT + phsH) {
        HPEN curPen = CreatePen(PS_DASH, 1, RGB(148, 163, 184));
        SelectObject(memDC, curPen);
        MoveToEx(memDC, g_spec_hover_pt.x, magT, NULL);
        LineTo(memDC, g_spec_hover_pt.x, magT + magH);
        MoveToEx(memDC, g_spec_hover_pt.x, phsT, NULL);
        LineTo(memDC, g_spec_hover_pt.x, phsT + phsH);
        DeleteObject(curPen);

        double cu = (double)(g_spec_hover_pt.x - padL) / (double)plotW;
        double cf = norm_x_to_freq(cu, f_min, f_max, log_f);
        int cbin = (int)lround((cf * (double)n_fft) / f_frame);
        if (cbin < 1) cbin = 1;
        if (cbin > half) cbin = half;
        char cf_s[28];
        format_freq_u8(cf, cf_s, sizeof(cf_s), false);
        snprintf(cur_str, sizeof(cur_str),
                 mag_db ? " | %s: %s, %+.1fdB, %+.1f°, γ²=%.2f"
                        : " | %s: %s, %.3f, %+.1f°, γ²=%.2f",
                 tr("Курс.", "Cur"), cf_s, h_mag[cbin], h_phs[cbin], h_coh[cbin]);
    }

    SelectObject(memDC, oldPen);
    DeleteObject(magHiPen);
    DeleteObject(magLoPen);
    DeleteObject(phsHiPen);
    DeleteObject(phsLoPen);
    DeleteObject(gridPen);
    DeleteObject(minorPen);
    DeleteObject(axisPen);
    DeleteObject(refPen);

    char s_f1[28], s_f2[28], s_fc[48] = "";
    format_freq_u8(f_min, s_f1, sizeof(s_f1), true);
    format_freq_u8(f_max, s_f2, sizeof(s_f2), true);
    if (f_cut3 > 0.0) {
        char fcs[24];
        format_freq_u8(f_cut3, fcs, sizeof(fcs), false);
        snprintf(s_fc, sizeof(s_fc), " | f(-3dB)=%s", fcs);
    }
    char g_str[48] = "";
    if (valid_bins > 0) {
        if (mag_db) snprintf(g_str, sizeof(g_str), " | G=[%+.1f..%+.1f]dB", band_gmin, band_gmax);
        else        snprintf(g_str, sizeof(g_str), " | G=[%.2f..%.2f]", band_gmin, band_gmax);
    }

    char hdr[360];
    snprintf(hdr, sizeof(hdr),
             tr("АЧХ/ФЧХ LCH%u->LCH%u | [%s..%s] | N=%d Уср=%u%s%s%s",
                "AFC/PFC LCH%u->LCH%u | [%s..%s] | N=%d Avg=%u%s%s%s"),
             ch_in, ch_out, s_f1, s_f2, n_fft, g_frf_count, g_str, s_fc, cur_str);
    SetTextColor(memDC, RGB(226, 232, 240));
    text_out_u8(memDC, padL, 7, hdr);
}

static void draw_spectrogram_3d(HDC memDC, int w, int h, uint32_t ch, double f_frame,
                                const double *snap, uint32_t snap_cnt,
                                uint64_t snap_seq) {
    init_heat_palette();

    int n_fft = get_spec_fft_size();
    int half = n_fft / 2;
    double f_nyq = f_frame * 0.5;
    bool is_db = (g_spec_scale_mode == 1 || g_spec_scale_mode == 2);

    /* Кэш 3D STFT-сетки по монотонному счетчику версий буфера */
    static double   s_grid_val[SPEC_3D_SLICES][SPEC_3D_FBINS];
    static double   s_max_val = 0.0, s_peak_freq = 0.0, s_peak_amp = 0.0;
    static uint64_t s_c_seq = (uint64_t)-1;
    static uint32_t s_c_ch = (uint32_t)-1;
    static int      s_c_nfft = -1, s_c_win = -1;
    static bool     s_c_dc = false;
    static double   s_c_fframe = -1.0;

    if (s_c_seq != snap_seq || s_c_ch != ch ||
        s_c_nfft != n_fft || s_c_win != g_spec_win_type || s_c_dc != g_spec_remove_dc ||
        fabs(s_c_fframe - f_frame) > 1e-6) {
        double w_sum = 0.0;
        int cached_m = -1;
        static double mag[SPEC_MAX_FFT / 2 + 1];

        s_max_val = 0.0;
        s_peak_freq = 0.0;
        s_peak_amp = 0.0;

        for (int s = 0; s < SPEC_3D_SLICES; s++) {
            uint32_t slice_cnt = 0;
            uint32_t start_k = 0;
            if (snap_cnt >= (uint32_t)n_fft) {
                slice_cnt = (uint32_t)n_fft;
                start_k = (uint32_t)(((uint64_t)s * (uint64_t)(snap_cnt - (uint32_t)n_fft)) / (uint64_t)(SPEC_3D_SLICES - 1));
            } else {
                uint32_t end_k = 8U + (uint32_t)(((uint64_t)s * (uint64_t)(snap_cnt - 8U)) / (uint64_t)(SPEC_3D_SLICES - 1));
                if (end_k > snap_cnt) end_k = snap_cnt;
                slice_cnt = end_k;
                start_k = 0;
            }
            if ((int)slice_cnt != cached_m) {
                build_window_lut(g_spec_win_type, (int)slice_cnt, g_win_lut, &w_sum, NULL);
                cached_m = (int)slice_cnt;
            }
            compute_spectrum_slice_buf(snap, start_k, slice_cnt, n_fft, g_win_lut, w_sum, g_spec_remove_dc, mag);

            for (int f = 0; f < SPEC_3D_FBINS; f++) {
                int b0 = (f * (half + 1)) / SPEC_3D_FBINS;
                int b1 = ((f + 1) * (half + 1)) / SPEC_3D_FBINS;
                if (b0 > half) b0 = half;
                if (b1 <= b0) b1 = b0 + 1;
                if (b1 > half + 1) b1 = half + 1;
                double v_max = 0.0;
                for (int b = b0; b < b1; b++) {
                    if (mag[b] > v_max) v_max = mag[b];
                    if (s == SPEC_3D_SLICES - 1 && b >= 1 && mag[b] > s_peak_amp) {
                        s_peak_amp = mag[b];
                        s_peak_freq = ((double)b * f_frame) / (double)n_fft;
                    }
                }
                s_grid_val[s][f] = v_max;
                if (v_max > s_max_val) s_max_val = v_max;
            }
        }
        s_c_seq = snap_seq;
        s_c_ch = ch;
        s_c_nfft = n_fft;
        s_c_win = g_spec_win_type;
        s_c_dc = g_spec_remove_dc;
        s_c_fframe = f_frame;
    }

    double v_ceil = (s_max_val > 0.05) ? (s_max_val * 1.08) : 0.1;
    const double db_floor = -80.0, db_ceil = 20.0;

    static double grid_h[SPEC_3D_SLICES][SPEC_3D_FBINS];
    for (int s = 0; s < SPEC_3D_SLICES; s++) {
        for (int f = 0; f < SPEC_3D_FBINS; f++) {
            double hn = 0.0;
            if (is_db) {
                double db = 20.0 * log10(fmax(s_grid_val[s][f], 1e-6));
                hn = (db - db_floor) / (db_ceil - db_floor);
            } else {
                hn = s_grid_val[s][f] / v_ceil;
            }
            if (hn < 0.0) hn = 0.0;
            if (hn > 1.0) hn = 1.0;
            grid_h[s][f] = hn;
        }
    }

    double yaw = g_spec_yaw * M_PI / 180.0;
    double pitch = g_spec_pitch * M_PI / 180.0;
    double cx = (double)(w - 50) * 0.5;
    double cy = (double)h * 0.57;
    double scale = (double)(w < h ? w : h) * 0.68;

    static POINT pts3d[SPEC_3D_SLICES][SPEC_3D_FBINS];
    for (int s = 0; s < SPEC_3D_SLICES; s++) {
        double v_coord = 1.0 - (double)s / (double)(SPEC_3D_SLICES - 1);
        for (int f = 0; f < SPEC_3D_FBINS; f++) {
            double u_coord = (double)f / (double)(SPEC_3D_FBINS - 1);
            int sx, sy;
            project_3d(u_coord, v_coord, grid_h[s][f] * 0.85, yaw, pitch, cx, cy, scale, &sx, &sy);
            pts3d[s][f].x = sx;
            pts3d[s][f].y = sy;
        }
    }

    HPEN boxPen = CreatePen(PS_SOLID, 1, RGB(65, 80, 102));
    HPEN oldPen = (HPEN)SelectObject(memDC, boxPen);
    int b00x, b00y, b10x, b10y, b01x, b01y, b11x, b11y;
    int t01x, t01y;
    project_3d(0.0, 0.0, 0.0, yaw, pitch, cx, cy, scale, &b00x, &b00y);
    project_3d(1.0, 0.0, 0.0, yaw, pitch, cx, cy, scale, &b10x, &b10y);
    project_3d(0.0, 1.0, 0.0, yaw, pitch, cx, cy, scale, &b01x, &b01y);
    project_3d(1.0, 1.0, 0.0, yaw, pitch, cx, cy, scale, &b11x, &b11y);
    project_3d(0.0, 1.0, 0.85, yaw, pitch, cx, cy, scale, &t01x, &t01y);

    MoveToEx(memDC, b00x, b00y, NULL); LineTo(memDC, b10x, b10y);
    LineTo(memDC, b11x, b11y); LineTo(memDC, b01x, b01y); LineTo(memDC, b00x, b00y);
    MoveToEx(memDC, b01x, b01y, NULL); LineTo(memDC, t01x, t01y);

    bool s_fwd = (cos(yaw) > 0.0);
    bool f_fwd = (sin(yaw) >= 0.0);

    HBRUSH oldBr = (HBRUSH)SelectObject(memDC, g_heat_brushes[0]);
    for (int si = 0; si < SPEC_3D_SLICES - 1; si++) {
        int s = s_fwd ? si : (SPEC_3D_SLICES - 2 - si);
        for (int fi = 0; fi < SPEC_3D_FBINS - 1; fi++) {
            int f = f_fwd ? fi : (SPEC_3D_FBINS - 2 - fi);

            double h_avg = 0.25 * (grid_h[s][f] + grid_h[s + 1][f] +
                                   grid_h[s + 1][f + 1] + grid_h[s][f + 1]);
            int ci = (int)lround(h_avg * (double)(SPEC_PALETTE_N - 1));
            if (ci < 0) ci = 0;
            if (ci >= SPEC_PALETTE_N) ci = SPEC_PALETTE_N - 1;

            POINT quad[4] = {
                pts3d[s][f],
                pts3d[s][f + 1],
                pts3d[s + 1][f + 1],
                pts3d[s + 1][f]
            };
            SelectObject(memDC, g_heat_brushes[ci]);
            SelectObject(memDC, g_heat_pens[ci]);
            Polygon(memDC, quad, 4);
        }
    }
    SelectObject(memDC, oldBr);
    SelectObject(memDC, oldPen);
    DeleteObject(boxPen);

    SetBkMode(memDC, TRANSPARENT);
    SelectObject(memDC, hFontMono);
    SetTextColor(memDC, RGB(148, 163, 184));
    char flab[32];
    text_out_u8(memDC, b00x - 16, b00y + 6, "0 Hz");
    format_freq_u8(f_nyq, flab, sizeof(flab), true);
    text_out_u8(memDC, b10x - 24, b10y + 6, flab);
    text_out_u8(memDC, (b00x + b10x) / 2 - 28, (b00y + b10y) / 2 + 12,
                tr("Частота", "Freq"));
    text_out_u8(memDC, b01x - 54, b01y, tr("Прошлое", "Past"));
    text_out_u8(memDC, t01x - 42, t01y - 12, is_db ? "+20dB" : tr("Макс", "Max"));

    int cbX = w - 42, cbW = 14, cbT = 44, cbH = h - 76;
    if (cbH > 40) {
        for (int py = 0; py < cbH; py++) {
            double t = 1.0 - (double)py / (double)(cbH - 1);
            int ci = (int)lround(t * (double)(SPEC_PALETTE_N - 1));
            if (ci < 0) ci = 0;
            if (ci >= SPEC_PALETTE_N) ci = SPEC_PALETTE_N - 1;
            RECT rline = {cbX, cbT + py, cbX + cbW, cbT + py + 1};
            FillRect(memDC, &rline, g_heat_brushes[ci]);
        }
        char ctop[16], cbot[16];
        if (is_db) {
            snprintf(ctop, sizeof(ctop), "+20dB");
            snprintf(cbot, sizeof(cbot), "-80dB");
        } else {
            snprintf(ctop, sizeof(ctop), "%.2fV", v_ceil);
            snprintf(cbot, sizeof(cbot), "0.00V");
        }
        text_out_u8(memDC, cbX - 10, cbT - 16, ctop);
        text_out_u8(memDC, cbX - 10, cbT + cbH + 4, cbot);
    }

    char s_fs[28], s_pk[28];
    format_freq_u8(f_frame, s_fs, sizeof(s_fs), false);
    format_freq_u8(s_peak_freq, s_pk, sizeof(s_pk), false);
    char hdr[220];
    snprintf(hdr, sizeof(hdr),
             tr("3D СПЕКТРОГРАММА LCH%u | N=%d | fs=%s | Поворот: %.0f° / %.0f° | Пик: %s (%.2f В)",
                "3D SPECTROGRAM LCH%u | N=%d | fs=%s | View: %.0f° / %.0f° | Peak: %s (%.2f V)"),
             ch, n_fft, s_fs, g_spec_yaw, g_spec_pitch, s_pk, s_peak_amp);
    SetTextColor(memDC, RGB(226, 232, 240));
    text_out_u8(memDC, 14, 7, hdr);
}

static void invalidate_spec_canvas(void) {
    if (!hSpecWnd || !IsWindow(hSpecWnd)) return;
    RECT cl;
    GetClientRect(hSpecWnd, &cl);
    RECT canvas = {0, SPEC_TOOLBAR_H, cl.right, cl.bottom};
    if (canvas.bottom > canvas.top) {
        InvalidateRect(hSpecWnd, &canvas, FALSE);
    }
}

static void draw_spectrum_canvas(HDC hdc, const RECT *rc) {
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    if (w <= 20 || h <= 20) return;

    HDC memDC = ensure_cached_dc(hdc, &g_spec_memdc, &g_spec_membmp, &g_spec_oldbmp, &g_spec_bmp_w, &g_spec_bmp_h, w, h);
    if (!memDC) return;
    int outerSavedDC = SaveDC(memDC);

    RECT localRc = {0, 0, w, h};
    HBRUSH bgBrush = CreateSolidBrush(RGB(14, 18, 24));
    FillRect(memDC, &localRc, bgBrush);
    DeleteObject(bgBrush);

    uint32_t lch_cnt = (g_dev.lch_count > 0 && g_dev.lch_count <= STAND_MAX_CHANNELS) ? g_dev.lch_count : 1;
    uint32_t ch = g_spec_ch;
    if (ch >= lch_cnt) ch = 0;
    uint32_t ch_out = g_spec_ch_out;
    if (ch_out >= lch_cnt) ch_out = (lch_cnt > 1) ? 1 : 0;

    static double snap[SPEC_HISTORY_LEN];
    static double snap_y[SPEC_HISTORY_LEN];
    uint32_t snap_cnt = 0;
    uint64_t snap_seq = 0;
    bool need_y = (g_spec_mode == 2);

    if (g_cs_init) EnterCriticalSection(&g_trace_cs);
    snap_cnt = g_spec_count;
    snap_seq = g_trace_seq;
    for (uint32_t k = 0; k < snap_cnt; k++) {
        uint32_t idx = (g_spec_head + SPEC_HISTORY_LEN - snap_cnt + k) % SPEC_HISTORY_LEN;
        snap[k] = g_spec_buf[ch][idx];
        if (need_y) snap_y[k] = g_spec_buf[ch_out][idx];
    }
    if (g_cs_init) LeaveCriticalSection(&g_trace_cs);

    if (!g_dev.is_connected || snap_cnt < 8) {
        SetBkMode(memDC, TRANSPARENT);
        SelectObject(memDC, hFontUI);
        SetTextColor(memDC, RGB(148, 163, 184));
        const char *msg = !g_dev.is_connected
            ? tr("Подключите модуль E-502 и запустите опрос для анализа спектра и АЧХ/ФЧХ.",
                 "Connect to E-502 and start acquisition to analyze spectrum and AFC/PFC.")
            : tr("Недостаточно отсчетов для БПФ (нужно >= 8). Нажмите «Старт опроса» или «Одиночный кадр».",
                 "Need at least 8 ADC samples for FFT. Press 'Start Polling' or 'Single Frame'.");
        text_out_u8(memDC, 24, h / 2 - 10, msg);
    } else {
        double f_frame = get_effective_sample_rate();

        if (g_spec_mode == 1) {
            draw_spectrogram_3d(memDC, w, h, ch, f_frame, snap, snap_cnt, snap_seq);
        } else if (g_spec_mode == 2) {
            draw_bode_frf(memDC, w, h, ch, ch_out, f_frame, snap, snap_y, snap_cnt, snap_seq);
        } else {
            draw_spectrum_2d(memDC, w, h, ch, f_frame, snap, snap_cnt, snap_seq);
        }
    }

    RestoreDC(memDC, outerSavedDC);
    BitBlt(hdc, rc->left, rc->top, w, h, memDC, 0, 0, SRCCOPY);
}

static void update_spec_ctrl_states(void) {
    if (!hSpecWnd || !IsWindow(hSpecWnd)) return;
    bool is_3d   = (g_spec_mode == 1);
    bool is_bode = (g_spec_mode == 2);
    EnableWindow(hSpecCmbChOut,  is_bode);
    EnableWindow(hSpecBtnReset3D, is_3d);
    EnableWindow(hSpecChkUnwrap, is_bode);
    EnableWindow(hSpecCmbFScale, !is_3d);
    EnableWindow(hSpecEdtFMin,   !is_3d);
    EnableWindow(hSpecEdtFMax,   !is_3d);
    EnableWindow(hSpecChkAutoY,  !is_3d);
    EnableWindow(hSpecEdtYMin,   !is_3d && !g_spec_auto_y);
    EnableWindow(hSpecEdtYMax,   !is_3d && !g_spec_auto_y);
    EnableWindow(hSpecBtnApplyScale, !is_3d);
    EnableWindow(hSpecBtnAutoScale,  !is_3d);
    set_text_u8(hSpecLblCh, is_bode ? tr("Вход X:", "In X:") : tr("Канал:", "Ch:"));
}

static void sync_spec_channels(void) {
    if (!hSpecCmbCh) return;
    SendMessageW(hSpecCmbCh, CB_RESETCONTENT, 0, 0);
    if (hSpecCmbChOut) SendMessageW(hSpecCmbChOut, CB_RESETCONTENT, 0, 0);
    uint32_t cnt = (g_dev.lch_count > 0 && g_dev.lch_count <= STAND_MAX_CHANNELS) ? g_dev.lch_count : 1;
    for (uint32_t c = 0; c < cnt; c++) {
        char buf[24];
        snprintf(buf, sizeof(buf), "LCH %u", c);
        cb_add_u8(hSpecCmbCh, buf);
        if (hSpecCmbChOut) cb_add_u8(hSpecCmbChOut, buf);
    }
    if (g_spec_ch >= cnt) g_spec_ch = 0;
    if (g_spec_ch_out >= cnt) g_spec_ch_out = (cnt > 1) ? 1 : 0;
    SendMessageW(hSpecCmbCh, CB_SETCURSEL, (WPARAM)g_spec_ch, 0);
    if (hSpecCmbChOut) SendMessageW(hSpecCmbChOut, CB_SETCURSEL, (WPARAM)g_spec_ch_out, 0);
}

static void apply_spec_language(void) {
    if (!hSpecWnd || !IsWindow(hSpecWnd)) return;
    set_text_u8(hSpecWnd, tr("Анализатор спектра, СПМ и АЧХ/ФЧХ (Боде) — L-Card E-502",
                             "Spectrum, PSD & AFC/PFC (Bode) Analyzer — L-Card E-502"));
    set_text_u8(hSpecLblChOut, tr("Выход Y:", "Out Y:"));
    set_text_u8(hSpecLblMode, tr("Режим:", "Mode:"));

    SendMessageW(hSpecCmbMode, CB_RESETCONTENT, 0, 0);
    cb_add_u8(hSpecCmbMode, tr("2D Спектр / СПМ", "2D Spectrum / PSD"));
    cb_add_u8(hSpecCmbMode, tr("3D Спектрограмма", "3D Spectrogram"));
    cb_add_u8(hSpecCmbMode, tr("АЧХ и ФЧХ (Боде)", "AFC & PFC (Bode)"));
    SendMessageW(hSpecCmbMode, CB_SETCURSEL, (WPARAM)g_spec_mode, 0);

    set_text_u8(hSpecLblFft, tr("БПФ:", "FFT:"));
    set_text_u8(hSpecLblWin, tr("Окно:", "Win:"));

    SendMessageW(hSpecCmbWin, CB_RESETCONTENT, 0, 0);
    cb_add_u8(hSpecCmbWin, tr("Хэнна (Hann)", "Hann"));
    cb_add_u8(hSpecCmbWin, tr("Хэмминга", "Hamming"));
    cb_add_u8(hSpecCmbWin, tr("Блэкмана", "Blackman"));
    cb_add_u8(hSpecCmbWin, tr("Прямоуг.", "Rect"));
    cb_add_u8(hSpecCmbWin, tr("Плоск. верш.", "Flat-Top"));
    SendMessageW(hSpecCmbWin, CB_SETCURSEL, (WPARAM)g_spec_win_type, 0);

    set_text_u8(hSpecLblAvg, tr("Усредн.:", "Avg:"));
    SendMessageW(hSpecCmbAvg, CB_RESETCONTENT, 0, 0);
    cb_add_u8(hSpecCmbAvg, tr("Нет (мгнов.)", "Off (Inst)"));
    cb_add_u8(hSpecCmbAvg, tr("Уэлч + EMA 4", "Welch + EMA 4"));
    cb_add_u8(hSpecCmbAvg, tr("Уэлч + EMA 16", "Welch + EMA 16"));
    cb_add_u8(hSpecCmbAvg, tr("Уэлч + EMA 64", "Welch + EMA 64"));
    cb_add_u8(hSpecCmbAvg, tr("Накопление", "Cumulative"));
    cb_add_u8(hSpecCmbAvg, tr("Макс. удерж.", "Peak Hold"));
    SendMessageW(hSpecCmbAvg, CB_SETCURSEL, (WPARAM)g_spec_avg_mode, 0);

    set_text_u8(hSpecBtnResetAvg, tr("Сброс уср.", "Reset Avg"));
    set_text_u8(hSpecBtnReset3D,  tr("Сброс 3D", "Reset 3D"));

    set_text_u8(hSpecLblScale, tr("Шкала:", "Scale:"));
    SendMessageW(hSpecCmbScale, CB_RESETCONTENT, 0, 0);
    cb_add_u8(hSpecCmbScale, tr("Ампл. (В)", "Amp (V)"));
    cb_add_u8(hSpecCmbScale, tr("Ампл. (дБВ)", "Amp (dBV)"));
    cb_add_u8(hSpecCmbScale, tr("СПМ (дБВ/√Гц)", "PSD (dBV/√Hz)"));
    cb_add_u8(hSpecCmbScale, tr("СПМ (В/√Гц)", "ASD (V/√Hz)"));
    SendMessageW(hSpecCmbScale, CB_SETCURSEL, (WPARAM)g_spec_scale_mode, 0);

    set_text_u8(hSpecLblFScale, tr("Ось F:", "F-Axis:"));
    SendMessageW(hSpecCmbFScale, CB_RESETCONTENT, 0, 0);
    cb_add_u8(hSpecCmbFScale, tr("Лин. F", "Lin F"));
    cb_add_u8(hSpecCmbFScale, tr("Лог. F", "Log F"));
    SendMessageW(hSpecCmbFScale, CB_SETCURSEL, (WPARAM)g_spec_freq_log, 0);

    set_text_u8(hSpecLblFMin, "Fmin:");
    set_text_u8(hSpecLblFMax, "Fmax:");
    set_text_u8(hSpecChkAutoY, tr("Авто Y", "Auto Y"));
    set_text_u8(hSpecLblYMin, "Ymin:");
    set_text_u8(hSpecLblYMax, "Ymax:");
    set_text_u8(hSpecBtnApplyScale, tr("Прим.", "Apply"));
    set_text_u8(hSpecBtnAutoScale,  tr("Авто F/Y", "Auto F/Y"));
    set_text_u8(hSpecChkDc,     tr("Убрать DC", "No DC"));
    set_text_u8(hSpecChkUnwrap, tr("Разверт. φ", "Unwrap φ"));

    update_spec_ctrl_states();
    invalidate_spec_canvas();
}

static LRESULT CALLBACK SpecWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            init_heat_palette();
            /* Строка 1 панели управления (y = 6..30) */
            hSpecLblCh       = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 8, 10, 48, 18, 0, hFontUI);
            hSpecCmbCh       = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 58, 7, 68, 220, ID_SPEC_CMB_CH, hFontUI);
            hSpecLblChOut    = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 132, 10, 50, 18, 0, hFontUI);
            hSpecCmbChOut    = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 184, 7, 68, 220, ID_SPEC_CMB_CH_OUT, hFontUI);
            hSpecLblMode     = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 258, 10, 44, 18, 0, hFontUI);
            hSpecCmbMode     = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST, 304, 7, 146, 140, ID_SPEC_CMB_MODE, hFontBold);
            hSpecLblFft      = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 456, 10, 32, 18, 0, hFontUI);
            hSpecCmbFft      = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 490, 7, 66, 220, ID_SPEC_CMB_FFT, hFontUI);
            cb_add_u8(hSpecCmbFft, "64");
            cb_add_u8(hSpecCmbFft, "128");
            cb_add_u8(hSpecCmbFft, "256");
            cb_add_u8(hSpecCmbFft, "512");
            cb_add_u8(hSpecCmbFft, "1024");
            cb_add_u8(hSpecCmbFft, "2048");
            cb_add_u8(hSpecCmbFft, "4096");
            cb_add_u8(hSpecCmbFft, "8192");
            cb_add_u8(hSpecCmbFft, "16384");
            SendMessageW(hSpecCmbFft, CB_SETCURSEL, (WPARAM)g_spec_fft_idx, 0);

            hSpecLblWin      = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 562, 10, 36, 18, 0, hFontUI);
            hSpecCmbWin      = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST, 600, 7, 104, 160, ID_SPEC_CMB_WIN, hFontUI);
            hSpecLblAvg      = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 710, 10, 52, 18, 0, hFontUI);
            hSpecCmbAvg      = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST, 764, 7, 122, 180, ID_SPEC_CMB_AVG, hFontUI);
            hSpecBtnResetAvg = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 892, 6, 82, 24, ID_SPEC_BTN_RST_AVG, hFontUI);
            hSpecBtnReset3D  = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 980, 6, 82, 24, ID_SPEC_BTN_RESET3D, hFontUI);

            /* Строка 2 панели управления — гибкий масштаб F и Y (y = 36..62) */
            hSpecLblScale      = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 8, 40, 48, 18, 0, hFontUI);
            hSpecCmbScale      = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST, 58, 37, 126, 140, ID_SPEC_CMB_SCALE, hFontUI);
            hSpecLblFScale     = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 190, 40, 38, 18, 0, hFontUI);
            hSpecCmbFScale     = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST, 230, 37, 72, 100, ID_SPEC_CMB_FSCALE, hFontUI);
            hSpecLblFMin       = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 308, 40, 32, 18, 0, hFontUI);
            hSpecEdtFMin       = create_ctrl(hwnd, L"EDIT", "0", WS_BORDER | ES_AUTOHSCROLL, 342, 37, 64, 22, ID_SPEC_EDT_FMIN, hFontMono);
            hSpecLblFMax       = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 410, 40, 34, 18, 0, hFontUI);
            hSpecEdtFMax       = create_ctrl(hwnd, L"EDIT", "500", WS_BORDER | ES_AUTOHSCROLL, 446, 37, 68, 22, ID_SPEC_EDT_FMAX, hFontMono);
            hSpecChkAutoY      = create_ctrl(hwnd, L"BUTTON", "", BS_AUTOCHECKBOX, 520, 39, 60, 20, ID_SPEC_CHK_AUTOY, hFontUI);
            SendMessageW(hSpecChkAutoY, BM_SETCHECK, g_spec_auto_y ? BST_CHECKED : BST_UNCHECKED, 0);
            hSpecLblYMin       = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 584, 40, 32, 18, 0, hFontUI);
            hSpecEdtYMin       = create_ctrl(hwnd, L"EDIT", "-100", WS_BORDER | ES_AUTOHSCROLL, 618, 37, 52, 22, ID_SPEC_EDT_YMIN, hFontMono);
            hSpecLblYMax       = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 674, 40, 34, 18, 0, hFontUI);
            hSpecEdtYMax       = create_ctrl(hwnd, L"EDIT", "20", WS_BORDER | ES_AUTOHSCROLL, 710, 37, 52, 22, ID_SPEC_EDT_YMAX, hFontMono);
            hSpecBtnApplyScale = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 768, 36, 56, 24, ID_SPEC_BTN_APPLY, hFontUI);
            hSpecBtnAutoScale  = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 828, 36, 64, 24, ID_SPEC_BTN_AUTO, hFontUI);
            hSpecChkDc         = create_ctrl(hwnd, L"BUTTON", "", BS_AUTOCHECKBOX, 898, 39, 76, 20, ID_SPEC_CHK_DC, hFontUI);
            SendMessageW(hSpecChkDc, BM_SETCHECK, g_spec_remove_dc ? BST_CHECKED : BST_UNCHECKED, 0);
            hSpecChkUnwrap     = create_ctrl(hwnd, L"BUTTON", "", BS_AUTOCHECKBOX, 978, 39, 86, 20, ID_SPEC_CHK_UNWRAP, hFontUI);
            SendMessageW(hSpecChkUnwrap, BM_SETCHECK, g_spec_phase_unwrap ? BST_CHECKED : BST_UNCHECKED, 0);

            sync_spec_channels();
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (id == ID_SPEC_CMB_CH && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(hSpecCmbCh, CB_GETCURSEL, 0, 0);
                if (sel >= 0) g_spec_ch = (uint32_t)sel;
                reset_spec_averaging();
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_CMB_CH_OUT && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(hSpecCmbChOut, CB_GETCURSEL, 0, 0);
                if (sel >= 0) g_spec_ch_out = (uint32_t)sel;
                reset_spec_averaging();
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_CMB_MODE && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(hSpecCmbMode, CB_GETCURSEL, 0, 0);
                if (sel >= 0) g_spec_mode = sel;
                update_spec_ctrl_states();
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_CMB_FFT && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(hSpecCmbFft, CB_GETCURSEL, 0, 0);
                if (sel >= 0) g_spec_fft_idx = sel;
                reset_spec_averaging();
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_CMB_WIN && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(hSpecCmbWin, CB_GETCURSEL, 0, 0);
                if (sel >= 0) g_spec_win_type = sel;
                reset_spec_averaging();
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_CMB_AVG && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(hSpecCmbAvg, CB_GETCURSEL, 0, 0);
                if (sel >= 0) g_spec_avg_mode = sel;
                reset_spec_averaging();
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_BTN_RST_AVG) {
                reset_spec_averaging();
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_CMB_SCALE && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(hSpecCmbScale, CB_GETCURSEL, 0, 0);
                if (sel >= 0) g_spec_scale_mode = sel;
                g_spec_autoy_scale_c = -1;
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_CMB_FSCALE && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(hSpecCmbFScale, CB_GETCURSEL, 0, 0);
                if (sel >= 0) g_spec_freq_log = sel;
                if (g_spec_freq_log && !g_spec_auto_f && g_spec_f_min <= 0.0) {
                    g_spec_f_min = fmax(get_effective_sample_rate() / (double)get_spec_fft_size(), 1e-3);
                }
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_CHK_AUTOY) {
                g_spec_auto_y = (SendMessageW(hSpecChkAutoY, BM_GETCHECK, 0, 0) == BST_CHECKED);
                if (!g_spec_auto_y) {
                    g_spec_y_min = g_spec_last_view_ymin;
                    g_spec_y_max = g_spec_last_view_ymax;
                }
                update_spec_ctrl_states();
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_BTN_APPLY) {
                double f1 = 0.0, f2 = 0.0;
                if (parse_freq_edit(hSpecEdtFMin, &f1) && parse_freq_edit(hSpecEdtFMax, &f2) && f2 > f1 && f1 >= 0.0) {
                    g_spec_auto_f = false;
                    g_spec_f_min = f1;
                    g_spec_f_max = f2;
                }
                if (!g_spec_auto_y) {
                    double y1 = 0.0, y2 = 0.0;
                    if (parse_edit_double(hSpecEdtYMin, &y1) && parse_edit_double(hSpecEdtYMax, &y2) && y2 > y1) {
                        g_spec_y_min = y1;
                        g_spec_y_max = y2;
                    }
                }
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_BTN_AUTO) {
                g_spec_auto_f = true;
                g_spec_auto_y = true;
                g_spec_autoy_scale_c = -1;
                SendMessageW(hSpecChkAutoY, BM_SETCHECK, BST_CHECKED, 0);
                update_spec_ctrl_states();
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_CHK_DC) {
                g_spec_remove_dc = (SendMessageW(hSpecChkDc, BM_GETCHECK, 0, 0) == BST_CHECKED);
                reset_spec_averaging();
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_CHK_UNWRAP) {
                g_spec_phase_unwrap = (SendMessageW(hSpecChkUnwrap, BM_GETCHECK, 0, 0) == BST_CHECKED);
                invalidate_spec_canvas();
            } else if (id == ID_SPEC_BTN_RESET3D) {
                g_spec_yaw = -38.0;
                g_spec_pitch = 28.0;
                invalidate_spec_canvas();
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            int y = (int)(short)HIWORD(lParam);
            if (y >= SPEC_TOOLBAR_H) {
                if (g_spec_mode == 1) {
                    g_spec_yaw = -38.0;
                    g_spec_pitch = 28.0;
                } else {
                    g_spec_auto_f = true;
                    g_spec_auto_y = true;
                    g_spec_autoy_scale_c = -1;
                    SendMessageW(hSpecChkAutoY, BM_SETCHECK, BST_CHECKED, 0);
                    update_spec_ctrl_states();
                }
                invalidate_spec_canvas();
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (g_spec_mode == 1) return 0;
            POINT pt = {(int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam)};
            ScreenToClient(hwnd, &pt);
            int cy = pt.y - SPEC_TOOLBAR_H;
            if (cy < 0) return 0;

            int delta = (short)HIWORD(wParam);
            double factor = (delta > 0) ? 0.72 : 1.38;
            bool shift_held = (LOWORD(wParam) & MK_SHIFT) != 0;

            if (shift_held) {
                double ymin = g_spec_last_view_ymin;
                double ymax = g_spec_last_view_ymax;
                double span = (ymax - ymin) * factor;
                if (span < 1e-5) span = 1e-5;
                int ph = g_spec_last_plot_rc.bottom - g_spec_last_plot_rc.top;
                double v = (ph > 0) ? (1.0 - (double)(cy - g_spec_last_plot_rc.top) / (double)ph) : 0.5;
                if (v < 0.0) v = 0.0;
                if (v > 1.0) v = 1.0;
                double anchor = ymin + v * (ymax - ymin);
                g_spec_auto_y = false;
                SendMessageW(hSpecChkAutoY, BM_SETCHECK, BST_UNCHECKED, 0);
                g_spec_y_min = anchor - v * span;
                g_spec_y_max = anchor + (1.0 - v) * span;
                update_spec_ctrl_states();
            } else {
                double f_nyq = get_effective_sample_rate() * 0.5;
                double fmin = g_spec_last_view_fmin;
                double fmax_v = g_spec_last_view_fmax;
                int pw = g_spec_last_plot_rc.right - g_spec_last_plot_rc.left;
                double u = (pw > 0) ? ((double)(pt.x - g_spec_last_plot_rc.left) / (double)pw) : 0.5;
                if (u < 0.0) u = 0.0;
                if (u > 1.0) u = 1.0;

                if (g_spec_freq_log) {
                    double lo = log10(fmax(fmin, 1e-4));
                    double hi = log10(fmax(fmax_v, fmin * 1.01));
                    double anchor = lo + u * (hi - lo);
                    double new_span = (hi - lo) * factor;
                    if (new_span < 0.05) new_span = 0.05;
                    if (new_span > 8.0)  new_span = 8.0;
                    double nlo = anchor - u * new_span;
                    double nhi = anchor + (1.0 - u) * new_span;
                    double nf1 = pow(10.0, nlo);
                    double nf2 = pow(10.0, nhi);
                    if (nf2 > f_nyq) nf2 = f_nyq;
                    if (nf1 < 1e-4) nf1 = 1e-4;
                    if (nf2 > nf1 * 1.02) {
                        g_spec_auto_f = false;
                        g_spec_f_min = nf1;
                        g_spec_f_max = nf2;
                    }
                } else {
                    double anchor = fmin + u * (fmax_v - fmin);
                    double new_span = (fmax_v - fmin) * factor;
                    double min_span = fmax(get_effective_sample_rate() / (double)get_spec_fft_size() * 2.0, 1e-3);
                    if (new_span < min_span) new_span = min_span;
                    if (new_span >= f_nyq) {
                        g_spec_auto_f = true;
                    } else {
                        double nf1 = anchor - u * new_span;
                        double nf2 = anchor + (1.0 - u) * new_span;
                        if (nf1 < 0.0) { nf2 -= nf1; nf1 = 0.0; }
                        if (nf2 > f_nyq) { nf1 -= (nf2 - f_nyq); nf2 = f_nyq; if (nf1 < 0.0) nf1 = 0.0; }
                        g_spec_auto_f = false;
                        g_spec_f_min = nf1;
                        g_spec_f_max = nf2;
                    }
                }
            }
            invalidate_spec_canvas();
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT pt = {(int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam)};
            if (pt.y >= SPEC_TOOLBAR_H) {
                SetFocus(hwnd);
                if (g_spec_mode == 1) {
                    g_spec_3d_dragging = true;
                    g_spec_drag_pt = pt;
                    g_spec_drag_yaw = g_spec_yaw;
                    g_spec_drag_pitch = g_spec_pitch;
                    SetCapture(hwnd);
                } else {
                    g_spec_2d_dragging = true;
                    g_spec_drag_pt = pt;
                    g_spec_drag_fmin = g_spec_last_view_fmin;
                    g_spec_drag_fmax = g_spec_last_view_fmax;
                    g_spec_drag_ymin = g_spec_last_view_ymin;
                    g_spec_drag_ymax = g_spec_last_view_ymax;
                    SetCapture(hwnd);
                }
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            int x = (int)(short)LOWORD(lParam);
            int y = (int)(short)HIWORD(lParam);
            if (g_spec_3d_dragging) {
                g_spec_yaw = g_spec_drag_yaw + (double)(x - g_spec_drag_pt.x) * 0.45;
                g_spec_pitch = g_spec_drag_pitch + (double)(y - g_spec_drag_pt.y) * 0.35;
                while (g_spec_yaw > 180.0)  g_spec_yaw -= 360.0;
                while (g_spec_yaw < -180.0) g_spec_yaw += 360.0;
                if (g_spec_pitch < 5.0)  g_spec_pitch = 5.0;
                if (g_spec_pitch > 85.0) g_spec_pitch = 85.0;
                invalidate_spec_canvas();
            } else if (g_spec_2d_dragging) {
                int pw = g_spec_last_plot_rc.right - g_spec_last_plot_rc.left;
                if (pw > 10) {
                    double dx = (double)(x - g_spec_drag_pt.x) / (double)pw;
                    double f_nyq = get_effective_sample_rate() * 0.5;
                    if (g_spec_freq_log) {
                        double lo = log10(fmax(g_spec_drag_fmin, 1e-4));
                        double hi = log10(fmax(g_spec_drag_fmax, g_spec_drag_fmin * 1.01));
                        double shift = -dx * (hi - lo);
                        double nf1 = pow(10.0, lo + shift);
                        double nf2 = pow(10.0, hi + shift);
                        if (nf1 >= 1e-4 && nf2 <= f_nyq) {
                            g_spec_auto_f = false;
                            g_spec_f_min = nf1;
                            g_spec_f_max = nf2;
                        }
                    } else {
                        double span = g_spec_drag_fmax - g_spec_drag_fmin;
                        double nf1 = g_spec_drag_fmin - dx * span;
                        double nf2 = nf1 + span;
                        if (nf1 < 0.0) { nf1 = 0.0; nf2 = span; }
                        if (nf2 > f_nyq) { nf2 = f_nyq; nf1 = fmax(0.0, f_nyq - span); }
                        g_spec_auto_f = false;
                        g_spec_f_min = nf1;
                        g_spec_f_max = nf2;
                    }
                }
                if (!g_spec_auto_y) {
                    int ph = g_spec_last_plot_rc.bottom - g_spec_last_plot_rc.top;
                    if (ph > 10) {
                        double dy = (double)(y - g_spec_drag_pt.y) / (double)ph;
                        double yspan = g_spec_drag_ymax - g_spec_drag_ymin;
                        g_spec_y_min = g_spec_drag_ymin + dy * yspan;
                        g_spec_y_max = g_spec_drag_ymax + dy * yspan;
                    }
                }
                invalidate_spec_canvas();
            } else if (g_spec_mode != 1 && y >= SPEC_TOOLBAR_H) {
                if (!g_spec_hover) {
                    TRACKMOUSEEVENT tme;
                    tme.cbSize = sizeof(tme);
                    tme.dwFlags = TME_LEAVE;
                    tme.hwndTrack = hwnd;
                    tme.dwHoverTime = 0;
                    TrackMouseEvent(&tme);
                }
                g_spec_hover = true;
                g_spec_hover_pt.x = x;
                g_spec_hover_pt.y = y - SPEC_TOOLBAR_H;
                invalidate_spec_canvas();
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (g_spec_hover) {
                g_spec_hover = false;
                invalidate_spec_canvas();
            }
            return 0;
        case WM_LBUTTONUP:
            if (g_spec_3d_dragging || g_spec_2d_dragging) {
                g_spec_3d_dragging = false;
                g_spec_2d_dragging = false;
                ReleaseCapture();
            }
            return 0;
        case WM_CAPTURECHANGED:
            g_spec_3d_dragging = false;
            g_spec_2d_dragging = false;
            return 0;
        case WM_ERASEBKGND: {
            HDC hdc = (HDC)wParam;
            RECT cl;
            GetClientRect(hwnd, &cl);
            ExcludeClipRect(hdc, 0, SPEC_TOOLBAR_H, cl.right, cl.bottom);
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_SIZE:
            invalidate_spec_canvas();
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT cl;
            GetClientRect(hwnd, &cl);
            RECT canvas = {0, SPEC_TOOLBAR_H, cl.right, cl.bottom};
            draw_spectrum_canvas(hdc, &canvas);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            free_cached_dc(&g_spec_memdc, &g_spec_membmp, &g_spec_oldbmp, &g_spec_bmp_w, &g_spec_bmp_h);
            free_heat_palette();
            hSpecWnd = NULL;
            hSpecCmbCh = NULL;
            hSpecCmbChOut = NULL;
            hSpecBtnReset3D = NULL;
            hSpecEdtFMin = NULL;
            hSpecEdtFMax = NULL;
            hSpecEdtYMin = NULL;
            hSpecEdtYMax = NULL;
            g_spec_hover = false;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void show_spectrum_window(HWND parent) {
    if (hSpecWnd != NULL && IsWindow(hSpecWnd)) {
        ShowWindow(hSpecWnd, SW_RESTORE);
        SetForegroundWindow(hSpecWnd);
        return;
    }
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc = {0};
        wc.cbSize        = sizeof(wc);
        wc.style         = CS_DBLCLKS;
        wc.lpfnWndProc   = SpecWndProc;
        wc.hInstance     = GetModuleHandle(NULL);
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"E502SpectrumAnalyzerWnd";
        RegisterClassExW(&wc);
        reg = true;
    }

    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT rc = {0, 0, 1076, 600};
    AdjustWindowRect(&rc, style, FALSE);
    int win_w = rc.right - rc.left;
    int win_h = rc.bottom - rc.top;

    /* Стараемся разместить окно прямо под экраном осциллографа (в пределах рабочей области монитора) */
    POINT pt = {g_rcScope.left, g_rcScope.bottom + 8};
    ClientToScreen(parent, &pt);
    RECT wa = {0, 0, 1920, 1080};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    if (pt.x + win_w > wa.right)  pt.x = wa.right - win_w;
    if (pt.x < wa.left)           pt.x = wa.left;
    if (pt.y + win_h > wa.bottom) pt.y = wa.bottom - win_h;
    if (pt.y < wa.top)            pt.y = wa.top;

    hSpecWnd = CreateWindowExW(0, L"E502SpectrumAnalyzerWnd", L"Spectrum Analyzer",
                               style, pt.x, pt.y, win_w, win_h,
                               parent, NULL, GetModuleHandle(NULL), NULL);
    apply_spec_language();
    ShowWindow(hSpecWnd, g_self_test_mode ? SW_SHOWNOACTIVATE : SW_SHOW);
    UpdateWindow(hSpecWnd);
}

static void update_ui_state_ex(HWND hwnd, bool force_table) {
    static char s_last_status[320] = {0};
    static char s_last_info[320]   = {0};
    char buf[320];
    if (g_dev.is_connected) {
        snprintf(buf, sizeof(buf),
                 tr("СТАТУС: ПОДКЛЮЧЕНО | ПЛИС: %s | Подт: 0x%02X",
                    "STATUS: ONLINE | FPGA: %s | Pull-ups: 0x%02X"),
                 g_dev.config_dirty
                     ? tr("ИЗМЕНЕНО", "DIRTY")
                     : tr("СИНХРОН.", "SYNCED"),
                 g_dev.pullups_mask);
        if (strcmp(buf, s_last_status) != 0) {
            strncpy(s_last_status, buf, sizeof(s_last_status) - 1);
            s_last_status[sizeof(s_last_status) - 1] = '\0';
            set_text_u8(hLblStatus, buf);
        }

        bool is_real = E502_SimIsHandleReal(g_dev.hnd);
        snprintf(buf, sizeof(buf),
                 tr("Тип: %s | S/N: %.15s | ПЛИС: v%u.%u",
                    "Mode: %s | S/N: %.15s | FPGA: v%u.%u"),
                 is_real ? tr("РЕАЛЬНЫЙ E502", "REAL E502") : tr("ИМИТАТОР", "SIMULATOR"),
                 g_dev.dev_info.serial,
                 (g_dev.dev_info.fpga_ver >> 8) & 0xFF, g_dev.dev_info.fpga_ver & 0xFF);
        if (strcmp(buf, s_last_info) != 0) {
            strncpy(s_last_info, buf, sizeof(s_last_info) - 1);
            s_last_info[sizeof(s_last_info) - 1] = '\0';
            set_text_u8(hLblInfo, buf);
        }
    } else {
        const char *st_off = tr("СТАТУС: ОТКЛЮЧЕНО (Нет активного соединения)",
                                "STATUS: OFFLINE (Disconnected)");
        if (strcmp(st_off, s_last_status) != 0) {
            strncpy(s_last_status, st_off, sizeof(s_last_status) - 1);
            s_last_status[sizeof(s_last_status) - 1] = '\0';
            set_text_u8(hLblStatus, st_off);
        }
        const char *inf_off = tr("Модель: --  |  S/N: --  |  ПЛИС: --  |  Рев.: --",
                                 "Model: --  |  S/N: --  |  FPGA: --  |  Rev: --");
        if (strcmp(inf_off, s_last_info) != 0) {
            strncpy(s_last_info, inf_off, sizeof(s_last_info) - 1);
            s_last_info[sizeof(s_last_info) - 1] = '\0';
            set_text_u8(hLblInfo, inf_off);
        }
    }

    ULONGLONG now = GetTickCount64();
    if (force_table || (now - g_last_table_tick >= 120ULL)) {
        g_last_table_tick = now;

        uint32_t ch_limit = (g_dev.lch_count <= STAND_MAX_CHANNELS) ? g_dev.lch_count : STAND_MAX_CHANNELS;
        double vmin_arr[STAND_MAX_CHANNELS], vmax_arr[STAND_MAX_CHANNELS], vrms_arr[STAND_MAX_CHANNELS], vlast_arr[STAND_MAX_CHANNELS];

        if (g_cs_init) EnterCriticalSection(&g_trace_cs);
        uint32_t stats_n = (g_trace_count < SCOPE_STATS_LEN) ? g_trace_count : SCOPE_STATS_LEN;
        for (uint32_t c = 0; c < ch_limit; c++) {
            vlast_arr[c] = g_last_frame[c];
            double vmin = g_last_frame[c], vmax = g_last_frame[c], sum_sq = 0.0;
            if (stats_n > 0) {
                vmin = 1e9;
                vmax = -1e9;
                for (uint32_t k = 0; k < stats_n; k++) {
                    uint32_t idx = (g_trace_head + SCOPE_HISTORY_LEN - stats_n + k) % SCOPE_HISTORY_LEN;
                    double v = g_trace_buf[c][idx];
                    if (v < vmin) vmin = v;
                    if (v > vmax) vmax = v;
                    sum_sq += v * v;
                }
                sum_sq = sqrt(sum_sq / (double)stats_n);
            }
            vmin_arr[c] = vmin;
            vmax_arr[c] = vmax;
            vrms_arr[c] = sum_sq;
        }
        if (g_cs_init) LeaveCriticalSection(&g_trace_cs);

        int prev_top = (int)SendMessageW(hListChannels, LB_GETTOPINDEX, 0, 0);
        int prev_sel = (int)SendMessageW(hListChannels, LB_GETCURSEL, 0, 0);
        SendMessageW(hListChannels, WM_SETREDRAW, FALSE, 0);
        SendMessageW(hListChannels, LB_RESETCONTENT, 0, 0);
        lb_add_u8(hListChannels,
                  tr(" LCH | ВХ. | РЕЖ. | ДИАПАЗ. | УСР |   ТЕКУЩЕЕ (В) |     МИН (В) |    МАКС (В) |    СКЗ Vrms",
                     " LCH | PHY | MODE | RANGE   | AVG |   CURRENT (V) |     MIN (V) |     MAX (V) |    VRMS (V)"));
        lb_add_u8(hListChannels,
                  "-----+-----+------+---------+-----+---------------+-------------+-------------+------------");
        for (uint32_t c = 0; c < ch_limit; c++) {
            char row[160];
            snprintf(row, sizeof(row),
                     "  %2u |  %2u | %-4s | %-7s | %3u |   %+10.4f  |  %+9.4f  |  %+9.4f  |  %9.4f",
                     c,
                     g_dev.lch_cfg[c].phy_ch,
                     mode_short_str(g_dev.lch_cfg[c].mode),
                     range_short_str(g_dev.lch_cfg[c].range),
                     g_dev.lch_cfg[c].avg,
                     vlast_arr[c], vmin_arr[c], vmax_arr[c], vrms_arr[c]);
            lb_add_u8(hListChannels, row);
        }
        int total_rows = (int)ch_limit + 2;
        if (prev_sel >= 0 && prev_sel < total_rows) {
            SendMessageW(hListChannels, LB_SETCURSEL, (WPARAM)prev_sel, 0);
        }
        if (prev_top > 0 && prev_top < total_rows) {
            SendMessageW(hListChannels, LB_SETTOPINDEX, (WPARAM)prev_top, 0);
        }
        SendMessageW(hListChannels, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(hListChannels, NULL, FALSE);
    }

    InvalidateRect(hwnd, &g_rcScope, FALSE);
    if (hSpecWnd != NULL && IsWindow(hSpecWnd)) {
        if (force_table || (now - g_last_spec_tick >= 66ULL)) {
            g_last_spec_tick = now;
            invalidate_spec_canvas();
        }
    }
}

static void update_ui_state(HWND hwnd) {
    update_ui_state_ex(hwnd, true);
}

static void apply_language(HWND hwnd) {
    set_text_u8(hwnd, tr("МГТУ им. Н.Э. Баумана — Лабораторный стенд L-Card E-502 (Управление и Имитатор)",
                         "BMSTU — L-Card E-502 Laboratory Workstation (Control & Signal Simulator)"));

    set_text_u8(hLblLang, tr("Язык / Lang:", "Language:"));
    set_text_u8(hBtnHelpDlg, tr("? Руководство (в окне)", "? In-App Manual (RU)"));
    set_text_u8(hBtnHelpHtml, tr("Открыть USER_GUIDE.html", "Open USER_GUIDE.html"));

    set_text_u8(hGrpConn, tr("1. Подключение и статус модуля", "1. Device Connection & Status"));
    set_text_u8(hBtnScan, tr("Поиск USB", "Scan USB"));
    set_text_u8(hBtnConnUsb, tr("Подкл. USB", "Connect USB"));
    set_text_u8(hBtnConnIp, tr("Подкл. IP (Sim)", "Connect IP (Sim)"));
    set_text_u8(hBtnDisconn, tr("Отключить", "Disconnect"));
    set_text_u8(hBtnBlink, tr("Тест LED1", "Blink LED1"));

    set_text_u8(hGrpLch, tr("2. Логическая таблица АЦП и подтяжка", "2. Logical Channel Table & Pull-ups"));
    set_text_u8(hLblChCnt, tr("Активных каналов (1..32):", "Active Channels (1..32):"));
    set_text_u8(hBtnChCnt, tr("Задать число", "Set Count"));
    set_text_u8(hLblLch, tr("Канал:", "LCH #:"));
    set_text_u8(hLblPhy, tr("Физ.вх(0..31):", "Phy (0..31):"));
    set_text_u8(hLblAvg, tr("Уср:", "Avg:"));
    set_text_u8(hLblMode, tr("Режим:", "Mode:"));
    set_text_u8(hLblRange, tr("Диапаз.:", "Range:"));

    int cur_mode = (int)SendMessageW(hCmbMode, CB_GETCURSEL, 0, 0);
    if (cur_mode < 0) cur_mode = 0;
    SendMessageW(hCmbMode, CB_RESETCONTENT, 0, 0);
    cb_add_u8(hCmbMode, tr("0: COMM (Общ.земля)", "0: COMM (Gnd)"));
    cb_add_u8(hCmbMode, tr("1: DIFF (Дифференц.)", "1: DIFF"));
    cb_add_u8(hCmbMode, tr("2: ZERO (Калибр. 0)", "2: ZERO"));
    SendMessageW(hCmbMode, CB_SETCURSEL, (WPARAM)cur_mode, 0);

    set_text_u8(hBtnChSet, tr("Применить настройки к каналу LCH", "Set Channel Config"));
    set_text_u8(hLblPullup, tr("Подтяжка Hex (00..3C):", "Pull-up Hex (00..3C):"));
    set_text_u8(hBtnPullup, tr("Задать маску", "Set Pull-ups"));
    set_text_u8(hBtnApply, tr("Записать конфигурацию в ПЛИС (Apply)", "Apply Configuration to FPGA"));

    set_text_u8(hGrpDac, tr("3. Аналоговые выходы ЦАП (-5.0 .. +5.0 В)", "3. Analog Outputs (DAC +/-5.0 V)"));
    set_text_u8(hLblDac1, tr("ЦАП1 (В):", "DAC1 (V):"));
    set_text_u8(hBtnDac1, tr("Выдать на ЦАП1", "Write DAC1"));
    set_text_u8(hLblDac2, tr("ЦАП2 (В):", "DAC2 (V):"));
    set_text_u8(hBtnDac2, tr("Выдать на ЦАП2", "Write DAC2"));

    set_text_u8(hGrpSim, tr("4. Генератор тестовых сигналов (Имитатор)", "4. Synthetic Signal Generator (Simulator)"));
    set_text_u8(hLblSimPhy, tr("Физ.вх:", "Phy In:"));
    set_text_u8(hLblSimWave, tr("Форма:", "Wave:"));

    int cur_wave = (int)SendMessageW(hCmbSimWave, CB_GETCURSEL, 0, 0);
    if (cur_wave < 0) cur_wave = 0;
    SendMessageW(hCmbSimWave, CB_RESETCONTENT, 0, 0);
    cb_add_u8(hCmbSimWave, tr("Синусоида (Sine)", "Sine Wave"));
    cb_add_u8(hCmbSimWave, tr("Меандр (Square)", "Square Wave"));
    cb_add_u8(hCmbSimWave, tr("Треугольник (Triangle)", "Triangle Wave"));
    cb_add_u8(hCmbSimWave, tr("Пила (Sawtooth)", "Sawtooth Wave"));
    cb_add_u8(hCmbSimWave, tr("Постоянное (DC)", "DC Voltage"));
    cb_add_u8(hCmbSimWave, tr("Петля с ЦАП1 (Loopback)", "DAC1 Loopback"));
    cb_add_u8(hCmbSimWave, tr("Петля с ЦАП2 (Loopback)", "DAC2 Loopback"));
    SendMessageW(hCmbSimWave, CB_SETCURSEL, (WPARAM)cur_wave, 0);

    set_text_u8(hLblSimAmp, tr("Ампл (В):", "Amp (V):"));
    set_text_u8(hLblSimFreq, tr("Част (Гц):", "Freq (Hz):"));
    set_text_u8(hLblSimOffs, tr("Смещ (В):", "Offset (V):"));
    set_text_u8(hLblSimNoise, tr("Шум (В):", "Noise (V):"));
    set_text_u8(hBtnSimSet, tr("Обновить сигнал на физическом входе", "Update Synthetic Signal on Phy Input"));
    set_text_u8(hLblSimDefaults, tr("Вх0=Синус, Вх1=Меандр, Вх2=Треуг, Вх4/5=ЦАП1/2",
                                    "Defaults: Phy0=Sine, Phy1=Square, Phy4/5=DAC1/2"));

    update_acq_btn_text();
    set_text_u8(hBtnAcqSingle, tr("Одиночный кадр", "Single Frame"));
    set_text_u8(hBtnAcqClear, tr("Очистить", "Clear"));
    set_text_u8(hBtnSpectrum, tr("Анализатор спектра", "Spectrum Analyzer"));

    set_text_u8(hLblPollHz, tr("Опрос(Гц):", "Poll(Hz):"));
    set_text_u8(hBtnPollHz, tr("Прим.", "Set"));
    set_text_u8(hLblAdcFreq, tr("АЦП(Гц):", "ADC(Hz):"));
    set_text_u8(hBtnAdcFreq, tr("Прим.", "Set"));

    set_text_u8(hGrpScopeCtrl,
                tr("5. Масштаб и смещение осциллографа (колесо — масштаб, ЛКМ — сдвиг)",
                   "5. Oscilloscope Scale & Offset (Mouse Wheel: Zoom, Drag: Pan)"));
    set_text_u8(hLblYScale, tr("Масштаб Y (x):", "Y Scale (x):"));
    set_text_u8(hBtnYScaleSet, tr("Прим.", "Set"));
    set_text_u8(hLblYOffs, tr("Смещ. Y (В):", "Y Offset (V):"));
    set_text_u8(hBtnYOffsSet, tr("Прим.", "Set"));
    set_text_u8(hLblXScale, tr("Масштаб X (x):", "X Scale (x):"));
    set_text_u8(hBtnXScaleSet, tr("Прим.", "Set"));
    set_text_u8(hLblXOffs, tr("Смещ. X (отс.):", "X Offs (smpl):"));
    set_text_u8(hBtnXOffsSet, tr("Прим.", "Set"));
    set_text_u8(hBtnScopeReset, tr("Сброс вида", "Reset View"));

    sync_scope_inputs();
    apply_spec_language();
    update_ui_state(hwnd);
}

static void acquire_single_frame(HWND hwnd) {
    if (!g_dev.is_connected) {
        set_status_msg(tr("[ОШИБКА] Модуль не подключен.", "[ERROR] Device is not opened."));
        return;
    }
    if (g_acq_running) {
        stop_acq_worker();
        update_acq_btn_text();
    }
    double frame[STAND_MAX_CHANNELS] = {0};
    uint32_t ch_cnt = 1;
    if (g_cs_init) EnterCriticalSection(&g_dev_cs);
    int err = E502_StandReadAdcFrame(&g_dev, frame, 500);
    ch_cnt = g_dev.lch_count;
    if (g_cs_init) LeaveCriticalSection(&g_dev_cs);

    if (err != X502_ERR_OK) {
        set_status_msg(tr("[ОШИБКА] Сбой чтения АЦП: %s (код %d)", "[ERROR] ADC Read failed: %s (code %d)"),
                       E502_StandErrorStr(err), err);
        return;
    }
    push_trace_frames(frame, 1, ch_cnt);
    update_ui_state(hwnd);
}

static void draw_oscilloscope(HDC hdc, const RECT *rc) {
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    if (w <= 20 || h <= 20) return;

    clamp_scope_params();

    HDC memDC = ensure_cached_dc(hdc, &g_scope_memdc, &g_scope_membmp, &g_scope_oldbmp, &g_scope_bmp_w, &g_scope_bmp_h, w, h);
    if (!memDC) return;
    int outerSavedDC = SaveDC(memDC);

    RECT localRc = {0, 0, w, h};
    HBRUSH bgBrush = CreateSolidBrush(RGB(18, 22, 28));
    FillRect(memDC, &localRc, bgBrush);
    DeleteObject(bgBrush);

    HPEN borderPen = CreatePen(PS_SOLID, 1, RGB(65, 75, 90));
    HPEN oldPen = (HPEN)SelectObject(memDC, borderPen);
    SelectObject(memDC, GetStockObject(NULL_BRUSH));
    Rectangle(memDC, 0, 0, w, h);

    int padL = 62, padR = 14, padT = 28, padB = 38;
    int plotW = w - padL - padR;
    int plotH = h - padT - padB;
    if (plotW <= 10 || plotH <= 10) {
        SelectObject(memDC, oldPen);
        RestoreDC(memDC, outerSavedDC);
        DeleteObject(borderPen);
        BitBlt(hdc, rc->left, rc->top, w, h, memDC, 0, 0, SRCCOPY);
        return;
    }

    double half_span = 10.0 / g_y_scale;
    double v_top = g_y_offset + half_span;
    double v_bot = g_y_offset - half_span;
    double v_span = 2.0 * half_span;
    double v_div = half_span / 4.0;

    double f_frame = get_effective_sample_rate();
    double win_samples = SCOPE_DEFAULT_WINDOW / g_x_scale;
    double dt_ms = 1000.0 / f_frame;
    double total_win_ms = win_samples * dt_ms;

    HPEN gridPen = CreatePen(PS_DOT, 1, RGB(38, 46, 58));
    HPEN zeroPen = CreatePen(PS_SOLID, 1, RGB(75, 90, 110));
    SetBkMode(memDC, TRANSPARENT);
    SelectObject(memDC, hFontMono);
    SetTextColor(memDC, RGB(148, 163, 184));

    SelectObject(memDC, gridPen);
    for (int i = 0; i <= 8; i++) {
        int y = padT + (plotH * i) / 8;
        MoveToEx(memDC, padL, y, NULL);
        LineTo(memDC, padL + plotW, y);

        double v_label = v_top - v_div * i;
        char lbl[20];
        if (v_div < 0.1)      snprintf(lbl, sizeof(lbl), "%+6.3fV", v_label);
        else if (v_div < 1.0) snprintf(lbl, sizeof(lbl), "%+6.2fV", v_label);
        else                  snprintf(lbl, sizeof(lbl), "%+6.1fV", v_label);
        text_out_u8(memDC, 4, y - 7, lbl);
    }

    for (int j = 0; j <= 10; j++) {
        int x = padL + (plotW * j) / 10;
        MoveToEx(memDC, x, padT, NULL);
        LineTo(memDC, x, padT + plotH);

        if (j % 2 == 0) {
            double t_ms = (g_x_offset + ((double)j / 10.0) * win_samples) * dt_ms;
            char tlbl[24];
            if (total_win_ms >= 2000.0)      snprintf(tlbl, sizeof(tlbl), "%.2fs", t_ms * 1e-3);
            else if (total_win_ms < 0.5)     snprintf(tlbl, sizeof(tlbl), "%.1fus", t_ms * 1e3);
            else if (total_win_ms < 10.0)    snprintf(tlbl, sizeof(tlbl), "%.2fms", t_ms);
            else if (total_win_ms < 100.0)   snprintf(tlbl, sizeof(tlbl), "%.1fms", t_ms);
            else                             snprintf(tlbl, sizeof(tlbl), "%.0fms", t_ms);
            int tx = (j == 10) ? (x - 42) : (j == 0 ? x : x - 18);
            text_out_u8(memDC, tx, padT + plotH + 2, tlbl);
        }
    }

    SetTextColor(memDC, RGB(226, 232, 240));
    char title_buf[160];
    snprintf(title_buf, sizeof(title_buf),
             tr("ОСЦИЛЛОГРАФ АЦП | Y: x%.2f (%+.2fВ) | X: x%.2f (%+.0f отс.) | f_АЦП: %.0f Гц",
                "ADC SCOPE | Y: x%.2f (%+.2fV) | X: x%.2f (%+.0f smpl) | f_ADC: %.0f Hz"),
             g_y_scale, g_y_offset, g_x_scale, g_x_offset, f_frame);
    text_out_u8(memDC, padL, 6, title_buf);

    COLORREF ledCol = !g_dev.is_connected ? RGB(70, 70, 75) :
                      (g_led_flash_ticks > 0 ? RGB(239, 68, 68) : RGB(34, 197, 94));
    HBRUSH ledBrush = CreateSolidBrush(ledCol);
    HBRUSH oldBrush = (HBRUSH)SelectObject(memDC, ledBrush);
    Ellipse(memDC, w - 85, 7, w - 71, 21);
    SelectObject(memDC, oldBrush);
    DeleteObject(ledBrush);
    text_out_u8(memDC, w - 66, 6, "LED1");

    int savedDC = SaveDC(memDC);
    IntersectClipRect(memDC, padL, padT, padL + plotW + 1, padT + plotH + 1);

    /* Линия нулевого уровня 0 В при попадании в текущее вертикальное окно */
    if (0.0 >= v_bot && 0.0 <= v_top) {
        int y0 = padT + (int)lround(((v_top - 0.0) / v_span) * (double)plotH);
        SelectObject(memDC, zeroPen);
        MoveToEx(memDC, padL, y0, NULL);
        LineTo(memDC, padL + plotW, y0);
    }

    /* Быстрый снимок видимых каналов под мьютексом */
    uint32_t ch_draw = g_dev.lch_count;
    if (ch_draw > MAX_VISIBLE_TRACES) ch_draw = MAX_VISIBLE_TRACES;

    static double snap_traces[MAX_VISIBLE_TRACES][SCOPE_HISTORY_LEN];
    double snap_last[MAX_VISIBLE_TRACES] = {0};
    uint32_t trace_cnt = 0;

    if (g_dev.is_connected) {
        if (g_cs_init) EnterCriticalSection(&g_trace_cs);
        trace_cnt = g_trace_count;
        if (trace_cnt >= 2) {
            for (uint32_t c = 0; c < ch_draw; c++) {
                snap_last[c] = g_last_frame[c];
                for (uint32_t k = 0; k < trace_cnt; k++) {
                    uint32_t idx = (g_trace_head + SCOPE_HISTORY_LEN - trace_cnt + k) % SCOPE_HISTORY_LEN;
                    snap_traces[c][k] = g_trace_buf[c][idx];
                }
            }
        }
        if (g_cs_init) LeaveCriticalSection(&g_trace_cs);
    }

    if (trace_cnt >= 2 && g_dev.is_connected) {
        double base_start = ((double)trace_cnt > win_samples)
                            ? ((double)trace_cnt - win_samples) : 0.0;
        double win_start = base_start + g_x_offset;

        int k_begin = (int)floor(win_start) - 1;
        int k_end   = (int)ceil(win_start + win_samples) + 1;
        if (k_begin < 0) k_begin = 0;
        if (k_end >= (int)trace_cnt) k_end = (int)trace_cnt - 1;

        if (k_end >= k_begin + 1) {
            static POINT pts[SCOPE_HISTORY_LEN];
            int k_span = k_end - k_begin + 1;
            int step = (k_span > plotW * 2) ? (k_span / (plotW * 2)) : 1;
            if (step < 1) step = 1;

            for (uint32_t c = 0; c < ch_draw; c++) {
                HPEN tracePen = g_trace_pens[c];
                HPEN createdPen = NULL;
                if (!tracePen) {
                    createdPen = CreatePen(PS_SOLID, 2, g_trace_colors[c]);
                    tracePen = createdPen;
                }
                HPEN prevTracePen = (HPEN)SelectObject(memDC, tracePen);

                int n_pts = 0;
                if (step == 1) {
                    for (int k = k_begin; k <= k_end; k++) {
                        double v = snap_traces[c][k];
                        double x_f = (double)padL + (((double)k - win_start) / win_samples) * (double)plotW;
                        double y_f = (double)padT + ((v_top - v) / v_span) * (double)plotH;
                        if (y_f < -10000.0) y_f = -10000.0;
                        if (y_f >  10000.0) y_f =  10000.0;
                        if (x_f < -10000.0) x_f = -10000.0;
                        if (x_f >  10000.0) x_f =  10000.0;
                        pts[n_pts].x = (int)lround(x_f);
                        pts[n_pts].y = (int)lround(y_f);
                        n_pts++;
                    }
                } else {
                    /* Min/Max децимация при большом сжатии X без потери пиков и фронтов */
                    for (int k = k_begin; k <= k_end && n_pts + 2 <= SCOPE_HISTORY_LEN; k += step) {
                        int kend_blk = k + step - 1;
                        if (kend_blk > k_end) kend_blk = k_end;
                        double vmin = snap_traces[c][k], vmax = snap_traces[c][k];
                        int kmin = k, kmax = k;
                        for (int m = k + 1; m <= kend_blk; m++) {
                            double vv = snap_traces[c][m];
                            if (vv < vmin) { vmin = vv; kmin = m; }
                            if (vv > vmax) { vmax = vv; kmax = m; }
                        }
                        int k_first = (kmin <= kmax) ? kmin : kmax;
                        int k_second = (kmin <= kmax) ? kmax : kmin;
                        int ks[2] = {k_first, k_second};
                        int cnt = (k_first == k_second) ? 1 : 2;
                        for (int p = 0; p < cnt; p++) {
                            int km = ks[p];
                            double v = snap_traces[c][km];
                            double x_f = (double)padL + (((double)km - win_start) / win_samples) * (double)plotW;
                            double y_f = (double)padT + ((v_top - v) / v_span) * (double)plotH;
                            if (y_f < -10000.0) y_f = -10000.0;
                            if (y_f >  10000.0) y_f =  10000.0;
                            if (x_f < -10000.0) x_f = -10000.0;
                            if (x_f >  10000.0) x_f =  10000.0;
                            pts[n_pts].x = (int)lround(x_f);
                            pts[n_pts].y = (int)lround(y_f);
                            n_pts++;
                        }
                    }
                }
                if (n_pts >= 2) {
                    Polyline(memDC, pts, n_pts);
                }
                SelectObject(memDC, prevTracePen);
                if (createdPen) DeleteObject(createdPen);
            }
        }
    }

    RestoreDC(memDC, savedDC);

    if (trace_cnt >= 2 && g_dev.is_connected) {
        for (uint32_t c = 0; c < ch_draw; c++) {
            SetTextColor(memDC, g_trace_colors[c]);
            char leg[32];
            snprintf(leg, sizeof(leg), "LCH%u:%+6.2fV", c, snap_last[c]);
            text_out_u8(memDC, padL + (int)c * 94, padT + plotH + 20, leg);
        }
    } else {
        SetTextColor(memDC, RGB(148, 163, 184));
        const char *hint = g_dev.is_connected
            ? tr("Нажмите «Старт опроса» или «Одиночный кадр» для запуска измерений",
                 "Press 'Start Polling' or 'Single Frame' to acquire ADC signals")
            : tr("Подключите модуль E-502 (USB или IP) в разделе 1 для начала работы",
                 "Connect to E502 USB/IP module in Section 1 to start acquisition");
        text_out_u8(memDC, padL + 20, padT + plotH / 2 - 8, hint);
    }

    SelectObject(memDC, oldPen);
    RestoreDC(memDC, outerSavedDC);
    DeleteObject(borderPen);
    DeleteObject(gridPen);
    DeleteObject(zeroPen);

    BitBlt(hdc, rc->left, rc->top, w, h, memDC, 0, 0, SRCCOPY);
}

static HWND create_ctrl(HWND parent, const wchar_t *cls, const char *txt_u8, DWORD style,
                        int x, int y, int w, int h, int id, HFONT font) {
    wchar_t wtxt[256];
    utf8_to_wide(txt_u8, wtxt, 256);
    HWND hw = CreateWindowExW(0, cls, wtxt, WS_CHILD | WS_VISIBLE | style,
                              x, y, w, h, parent, (HMENU)(intptr_t)id, GetModuleHandle(NULL), NULL);
    SendMessageW(hw, WM_SETFONT, (WPARAM)font, TRUE);
    return hw;
}

#define LCARD_DRIVER_URL "https://www.lcard.ru/download/lpcie_setup.exe"

static void prompt_driver_download(HWND hwnd) {
    if (g_self_test_mode || E502_SimHasRealDriver()) return;
    const char *msg_u8 = tr(
        "Системные драйверы L-Card (x502api.dll / e502api.dll) не обнаружены на этом ПК.\n"
        "Сейчас программа работает в режиме виртуального имитатора (E502-SIM-0001).\n\n"
        "Для подключения реального аппаратного модуля L-Card E-502 скачайте и установите официальный пакет драйверов:\n"
        LCARD_DRIVER_URL "\n\n"
        "Перейти по ссылке для скачивания драйвера прямо сейчас?",
        "L-Card system drivers (x502api.dll / e502api.dll) were not found on this PC.\n"
        "The application is currently running in virtual simulator mode (E502-SIM-0001).\n\n"
        "To connect a real L-Card E-502 hardware unit, please download and install the official driver package:\n"
        LCARD_DRIVER_URL "\n\n"
        "Open the download link in your browser now?"
    );
    const char *title_u8 = tr(
        "Драйвер L-Card не найден — Установка lpcie_setup.exe",
        "L-Card Driver Not Found — Install lpcie_setup.exe"
    );
    wchar_t wmsg[1024], wtitle[128];
    utf8_to_wide(msg_u8, wmsg, 1024);
    utf8_to_wide(title_u8, wtitle, 128);
    if (MessageBoxW(hwnd, wmsg, wtitle, MB_YESNO | MB_ICONWARNING) == IDYES) {
        ShellExecuteW(hwnd, L"open", L"https://www.lcard.ru/download/lpcie_setup.exe",
                      NULL, NULL, SW_SHOWNORMAL);
    }
}

static void populate_usb_list(void) {
    SendMessageW(hCmbSerial, CB_RESETCONTENT, 0, 0);
    char serials[8][X502_SERIAL_SIZE];
    uint32_t found = 0;
    if (E502_StandListUSB(serials, 8, &found) == X502_ERR_OK && found > 0) {
        uint32_t real_cnt = 0;
        for (uint32_t i = 0; i < found && i < 8; i++) {
            cb_add_u8(hCmbSerial, serials[i]);
            if (!E502_SimIsSerialSimulated(serials[i])) real_cnt++;
        }
        SendMessageW(hCmbSerial, CB_SETCURSEL, 0, 0);
        if (E502_SimHasRealDriver()) {
            set_status_msg(tr("[OK] Поиск USB: физических плат E-502: %u, имитаторов: %u (драйвер L-Card загружен).",
                              "[OK] USB scan: physical E-502 boards: %u, simulators: %u (L-Card driver loaded)."),
                           real_cnt, found - real_cnt);
        } else {
            set_status_msg(tr("[ВНИМАНИЕ] Драйвер L-Card не найден (режим имитации). Скачать драйвер: %s",
                              "[WARN] L-Card driver not found (simulator mode). Download driver: %s"),
                           LCARD_DRIVER_URL);
        }
    } else {
        cb_add_u8(hCmbSerial, "E502-SIM-0001");
        SendMessageW(hCmbSerial, CB_SETCURSEL, 0, 0);
        set_status_msg(tr("[ВНИМАНИЕ] Модули USB не найдены. Скачать драйвер: %s",
                          "[WARN] No USB devices found. Download driver: %s"),
                       LCARD_DRIVER_URL);
    }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            hFontUI   = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            hFontBold = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            hFontMono = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    FIXED_PITCH | FF_MODERN, L"Consolas");
            for (int i = 0; i < MAX_VISIBLE_TRACES; i++) {
                g_trace_pens[i] = CreatePen(PS_SOLID, 2, g_trace_colors[i]);
            }

            /* Верхняя панель: выбор языка и открытие документации */
            hLblLang = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 350, 14, 90, 20, 0, hFontBold);
            hCmbLang = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST, 442, 10, 155, 100, ID_CMB_LANG, hFontUI);
            cb_add_u8(hCmbLang, "Русский (RU)");
            cb_add_u8(hCmbLang, "English (EN)");
            SendMessageW(hCmbLang, CB_SETCURSEL, 0, 0);

            hBtnHelpDlg  = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 790, 8, 195, 26, ID_BTN_HELP_DLG, hFontBold);
            hBtnHelpHtml = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 995, 8, 195, 26, ID_BTN_HELP_HTML, hFontUI);

            /* 1. Блок подключения */
            hGrpConn    = create_ctrl(hwnd, L"BUTTON", "", BS_GROUPBOX, 10, 8, 330, 142, 0, hFontBold);
            hBtnScan    = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 20, 28, 78, 24, ID_BTN_SCAN, hFontUI);
            hCmbSerial  = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWN | WS_VSCROLL, 102, 28, 140, 120, ID_CMB_SERIAL, hFontUI);
            hBtnConnUsb = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 246, 28, 84, 24, ID_BTN_CONN_USB, hFontBold);

            hBtnConnIp  = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 20, 58, 105, 24, ID_BTN_CONN_IP, hFontUI);
            hBtnDisconn = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 130, 58, 95, 24, ID_BTN_DISCONN, hFontUI);
            hBtnBlink   = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 230, 58, 100, 24, ID_BTN_BLINK, hFontUI);

            hLblStatus = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 20, 90, 310, 18, 0, hFontBold);
            hLblInfo   = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 20, 112, 310, 32, 0, hFontUI);

            /* 2. Блок настройки логической таблицы АЦП */
            hGrpLch   = create_ctrl(hwnd, L"BUTTON", "", BS_GROUPBOX, 10, 156, 330, 214, 0, hFontBold);
            hLblChCnt = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 20, 178, 145, 18, 0, hFontUI);
            hEdtChCnt = create_ctrl(hwnd, L"EDIT", "4", WS_BORDER | ES_NUMBER, 168, 175, 45, 22, ID_EDT_CH_CNT, hFontUI);
            hBtnChCnt = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 220, 174, 110, 24, ID_BTN_CH_CNT, hFontUI);

            hLblLch = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 20, 208, 45, 18, 0, hFontUI);
            hCmbLch = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 68, 205, 68, 200, ID_CMB_LCH, hFontUI);
            for (int i = 0; i < STAND_MAX_CHANNELS; i++) {
                char s[16];
                snprintf(s, sizeof(s), "LCH %d", i);
                cb_add_u8(hCmbLch, s);
            }
            SendMessageW(hCmbLch, CB_SETCURSEL, 0, 0);

            hLblPhy = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 142, 208, 78, 18, 0, hFontUI);
            hEdtPhy = create_ctrl(hwnd, L"EDIT", "0", WS_BORDER | ES_NUMBER, 222, 205, 42, 22, ID_EDT_PHY, hFontUI);

            hLblAvg = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 268, 208, 30, 18, 0, hFontUI);
            hEdtAvg = create_ctrl(hwnd, L"EDIT", "0", WS_BORDER | ES_NUMBER, 300, 205, 30, 22, ID_EDT_AVG, hFontUI);

            hLblMode = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 20, 238, 45, 18, 0, hFontUI);
            hCmbMode = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST, 68, 235, 110, 100, ID_CMB_MODE, hFontUI);

            hLblRange = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 182, 238, 48, 18, 0, hFontUI);
            hCmbRange = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST, 232, 235, 98, 160, ID_CMB_RANGE, hFontUI);
            cb_add_u8(hCmbRange, "+/- 10 V");
            cb_add_u8(hCmbRange, "+/- 5 V");
            cb_add_u8(hCmbRange, "+/- 2 V");
            cb_add_u8(hCmbRange, "+/- 1 V");
            cb_add_u8(hCmbRange, "+/- 0.5 V");
            cb_add_u8(hCmbRange, "+/- 0.2 V");
            SendMessageW(hCmbRange, CB_SETCURSEL, 0, 0);

            hBtnChSet  = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 20, 266, 310, 24, ID_BTN_CH_SET, hFontUI);
            hLblPullup = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 20, 300, 125, 18, 0, hFontUI);
            hEdtPullup = create_ctrl(hwnd, L"EDIT", "00", WS_BORDER, 148, 297, 48, 22, ID_EDT_PULLUP, hFontUI);
            hBtnPullup = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 205, 296, 125, 24, ID_BTN_PULLUP, hFontUI);
            hBtnApply  = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 20, 332, 310, 28, ID_BTN_APPLY, hFontBold);

            /* 3. Блок управления ЦАП */
            hGrpDac  = create_ctrl(hwnd, L"BUTTON", "", BS_GROUPBOX, 10, 376, 330, 86, 0, hFontBold);
            hLblDac1 = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 20, 400, 60, 18, 0, hFontUI);
            hEdtDac1 = create_ctrl(hwnd, L"EDIT", "1.500", WS_BORDER, 82, 397, 65, 22, ID_EDT_DAC1, hFontUI);
            hBtnDac1 = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 155, 396, 175, 24, ID_BTN_DAC1, hFontUI);

            hLblDac2 = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 20, 430, 60, 18, 0, hFontUI);
            hEdtDac2 = create_ctrl(hwnd, L"EDIT", "-2.250", WS_BORDER, 82, 427, 65, 22, ID_EDT_DAC2, hFontUI);
            hBtnDac2 = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 155, 426, 175, 24, ID_BTN_DAC2, hFontUI);

            /* 4. Генератор искусственных сигналов (Имитатор) */
            hGrpSim    = create_ctrl(hwnd, L"BUTTON", "", BS_GROUPBOX, 10, 468, 330, 172, 0, hFontBold);
            hLblSimPhy = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 20, 492, 48, 18, 0, hFontUI);
            hCmbSimPhy = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 68, 489, 75, 200, ID_CMB_SIM_PHY, hFontUI);
            for (int i = 0; i < X502_ADC_COMM_CH_CNT; i++) {
                char s[16];
                snprintf(s, sizeof(s), "Phy %d", i);
                cb_add_u8(hCmbSimPhy, s);
            }
            SendMessageW(hCmbSimPhy, CB_SETCURSEL, 0, 0);

            hLblSimWave = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 148, 492, 42, 18, 0, hFontUI);
            hCmbSimWave = create_ctrl(hwnd, L"COMBOBOX", "", CBS_DROPDOWNLIST, 192, 489, 138, 180, ID_CMB_SIM_WAVE, hFontUI);

            hLblSimAmp   = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 20, 524, 58, 18, 0, hFontUI);
            hEdtSimAmp   = create_ctrl(hwnd, L"EDIT", "2.50", WS_BORDER, 80, 521, 55, 22, ID_EDT_SIM_AMP, hFontUI);
            hLblSimFreq  = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 145, 524, 64, 18, 0, hFontUI);
            hEdtSimFreq  = create_ctrl(hwnd, L"EDIT", "50.0", WS_BORDER, 212, 521, 60, 22, ID_EDT_SIM_FREQ, hFontUI);

            hLblSimOffs  = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 20, 554, 58, 18, 0, hFontUI);
            hEdtSimOffs  = create_ctrl(hwnd, L"EDIT", "0.00", WS_BORDER, 80, 551, 55, 22, ID_EDT_SIM_OFFS, hFontUI);
            hLblSimNoise = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 145, 554, 64, 18, 0, hFontUI);
            hEdtSimNoise = create_ctrl(hwnd, L"EDIT", "0.0050", WS_BORDER, 212, 551, 60, 22, ID_EDT_SIM_NOISE, hFontUI);

            hBtnSimSet      = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 20, 584, 310, 26, ID_BTN_SIM_SET, hFontUI);
            hLblSimDefaults = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 20, 616, 310, 18, 0, hFontUI);

            /* Правая панель: управление сбором, анализатором спектра, частотой опроса, масштабом и таблица каналов */
            hBtnAcqRun    = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 350, 398, 150, 26, ID_BTN_ACQ_RUN, hFontBold);
            hBtnAcqSingle = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 505, 398, 110, 26, ID_BTN_ACQ_SINGLE, hFontUI);
            hBtnAcqClear  = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 620, 398, 100, 26, ID_BTN_ACQ_CLEAR, hFontUI);
            hBtnSpectrum  = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 726, 398, 142, 26, ID_BTN_SPECTRUM, hFontBold);

            hLblPollHz  = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 876, 402, 68, 18, 0, hFontUI);
            hEdtPollHz  = create_ctrl(hwnd, L"EDIT", "20.0", WS_BORDER, 946, 400, 38, 22, ID_EDT_POLL_HZ, hFontUI);
            hBtnPollHz  = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 987, 398, 42, 26, ID_BTN_POLL_HZ, hFontUI);

            hLblAdcFreq = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 1036, 402, 60, 18, 0, hFontUI);
            hEdtAdcFreq = create_ctrl(hwnd, L"EDIT", "1000.0", WS_BORDER, 1098, 400, 48, 22, ID_EDT_ADC_FREQ, hFontUI);
            hBtnAdcFreq = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 1148, 398, 42, 26, ID_BTN_ADC_FREQ, hFontUI);

            hGrpScopeCtrl = create_ctrl(hwnd, L"BUTTON", "", BS_GROUPBOX, 350, 428, 840, 80, 0, hFontBold);

            hLblYScale    = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 362, 451, 95, 18, 0, hFontUI);
            hEdtYScale    = create_ctrl(hwnd, L"EDIT", "1.00", WS_BORDER, 459, 448, 48, 22, ID_EDT_Y_SCALE, hFontUI);
            hBtnYScaleM   = create_ctrl(hwnd, L"BUTTON", "-", BS_PUSHBUTTON, 510, 447, 24, 24, ID_BTN_Y_SCALE_M, hFontBold);
            hBtnYScaleP   = create_ctrl(hwnd, L"BUTTON", "+", BS_PUSHBUTTON, 536, 447, 24, 24, ID_BTN_Y_SCALE_P, hFontBold);
            hBtnYScaleSet = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 563, 447, 44, 24, ID_BTN_Y_SCALE_SET, hFontUI);

            hLblYOffs     = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 622, 451, 102, 18, 0, hFontUI);
            hEdtYOffs     = create_ctrl(hwnd, L"EDIT", "0.00", WS_BORDER, 726, 448, 54, 22, ID_EDT_Y_OFFS, hFontUI);
            hBtnYOffsM    = create_ctrl(hwnd, L"BUTTON", "-", BS_PUSHBUTTON, 783, 447, 24, 24, ID_BTN_Y_OFFS_M, hFontBold);
            hBtnYOffsP    = create_ctrl(hwnd, L"BUTTON", "+", BS_PUSHBUTTON, 809, 447, 24, 24, ID_BTN_Y_OFFS_P, hFontBold);
            hBtnYOffsSet  = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 836, 447, 44, 24, ID_BTN_Y_OFFS_SET, hFontUI);

            hLblXScale    = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 362, 480, 95, 18, 0, hFontUI);
            hEdtXScale    = create_ctrl(hwnd, L"EDIT", "1.00", WS_BORDER, 459, 477, 48, 22, ID_EDT_X_SCALE, hFontUI);
            hBtnXScaleM   = create_ctrl(hwnd, L"BUTTON", "-", BS_PUSHBUTTON, 510, 476, 24, 24, ID_BTN_X_SCALE_M, hFontBold);
            hBtnXScaleP   = create_ctrl(hwnd, L"BUTTON", "+", BS_PUSHBUTTON, 536, 476, 24, 24, ID_BTN_X_SCALE_P, hFontBold);
            hBtnXScaleSet = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 563, 476, 44, 24, ID_BTN_X_SCALE_SET, hFontUI);

            hLblXOffs     = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 622, 480, 102, 18, 0, hFontUI);
            hEdtXOffs     = create_ctrl(hwnd, L"EDIT", "0", WS_BORDER, 726, 477, 54, 22, ID_EDT_X_OFFS, hFontUI);
            hBtnXOffsM    = create_ctrl(hwnd, L"BUTTON", "-", BS_PUSHBUTTON, 783, 476, 24, 24, ID_BTN_X_OFFS_M, hFontBold);
            hBtnXOffsP    = create_ctrl(hwnd, L"BUTTON", "+", BS_PUSHBUTTON, 809, 476, 24, 24, ID_BTN_X_OFFS_P, hFontBold);
            hBtnXOffsSet  = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 836, 476, 44, 24, ID_BTN_X_OFFS_SET, hFontUI);

            hLblScopeInfo  = create_ctrl(hwnd, L"STATIC", "", SS_LEFT, 890, 449, 162, 48, 0, hFontUI);
            hBtnScopeReset = create_ctrl(hwnd, L"BUTTON", "", BS_PUSHBUTTON, 1060, 448, 120, 50, ID_BTN_SCOPE_RESET, hFontUI);

            hListChannels = create_ctrl(hwnd, L"LISTBOX", "", WS_BORDER | WS_VSCROLL | LBS_NOINTEGRALHEIGHT,
                                        350, 514, 840, 150, 0, hFontMono);

            hLblStatusBar = create_ctrl(hwnd, L"STATIC", "", WS_BORDER | SS_LEFT, 10, 670, 1180, 22, 0, hFontUI);

            E502_StandInitStruct(&g_dev);
            apply_language(hwnd);
            populate_usb_list();
            load_lch_fields(0);
            load_sim_fields(0);
            update_ui_state(hwnd);

            SetTimer(hwnd, ID_TIMER_ACQ, 50, NULL);
            if (g_demo_mode) {
                SendMessageW(hwnd, WM_COMMAND, ID_BTN_CONN_USB, 0);
                SendMessageW(hwnd, WM_COMMAND, ID_BTN_DAC1, 0);
                SendMessageW(hwnd, WM_COMMAND, ID_BTN_DAC2, 0);
                SendMessageW(hwnd, WM_COMMAND, ID_BTN_ACQ_RUN, 0);
            }
            if (g_self_test_mode) {
                SetTimer(hwnd, ID_TIMER_SELFTEST, 60, NULL);
            }
            return 0;
        }

        case WM_TIMER: {
            if (wParam == ID_TIMER_ACQ) {
                if (g_led_flash_ticks > 0) {
                    g_led_flash_ticks--;
                    if (g_led_flash_ticks == 0) InvalidateRect(hwnd, &g_rcScope, FALSE);
                }
            } else if (wParam == ID_TIMER_SELFTEST) {
                g_self_test_ticks++;
                if (g_self_test_ticks == 1) {
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_CONN_USB, 0);
                    SetWindowTextA(hEdtChCnt, "6");
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_CH_CNT, 0);
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_APPLY, 0);
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_DAC1, 0);
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_DAC2, 0);
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_ACQ_RUN, 0);
                } else if (g_self_test_ticks == 2) {
                    SetWindowTextA(hEdtPollHz, "25.0");
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_POLL_HZ, 0);
                    SetWindowTextA(hEdtAdcFreq, "500.0");
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_ADC_FREQ, 0);
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_Y_SCALE_P, 0);
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_Y_OFFS_P, 0);
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_X_SCALE_P, 0);
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_X_OFFS_M, 0);
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_SCOPE_RESET, 0);
                } else if (g_self_test_ticks == 4) {
                    if (g_capture_docs_mode) {
                        for (int k = 0; k < 180; k++) {
                            acquire_single_frame(hwnd);
                        }
                    } else {
                        for (int k = 0; k < 64; k++) {
                            acquire_single_frame(hwnd);
                        }
                    }
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_SPECTRUM, 0);
                    if (hSpecWnd) {
                        UpdateWindow(hSpecWnd);
                        SendMessageW(hSpecCmbFScale, CB_SETCURSEL, 1, 0);
                        SendMessageW(hSpecWnd, WM_COMMAND, MAKEWPARAM(ID_SPEC_CMB_FSCALE, CBN_SELCHANGE), (LPARAM)hSpecCmbFScale);
                        UpdateWindow(hSpecWnd);
                        SendMessageW(hSpecCmbMode, CB_SETCURSEL, 2, 0);
                        SendMessageW(hSpecWnd, WM_COMMAND, MAKEWPARAM(ID_SPEC_CMB_MODE, CBN_SELCHANGE), (LPARAM)hSpecCmbMode);
                        UpdateWindow(hSpecWnd);
                        SendMessageW(hSpecCmbMode, CB_SETCURSEL, 1, 0);
                        SendMessageW(hSpecWnd, WM_COMMAND, MAKEWPARAM(ID_SPEC_CMB_MODE, CBN_SELCHANGE), (LPARAM)hSpecCmbMode);
                        UpdateWindow(hSpecWnd);
                    }
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_HELP_DLG, 0);
                    if (hHelpWnd) {
                        SendMessageW(hHelpWnd, WM_COMMAND, ID_HELP_NEXT, 0);
                        SendMessageW(hHelpWnd, WM_COMMAND, ID_HELP_SHOW_ALL, 0);
                    }
                } else if (g_self_test_ticks == 7) {
                    if (g_capture_docs_mode) {
                        UpdateWindow(hwnd);
                        save_hwnd_bmp(hwnd, false, "docs_assets/raw_main_full.bmp");
                        save_hwnd_bmp(hwnd, true,  "docs_assets/raw_main_client.bmp");
                        if (hHelpWnd) {
                            show_help_topic(1);
                            UpdateWindow(hHelpWnd);
                            save_hwnd_bmp(hHelpWnd, false, "docs_assets/raw_help_ch2.bmp");
                            show_help_topic(11);
                            UpdateWindow(hHelpWnd);
                            save_hwnd_bmp(hHelpWnd, false, "docs_assets/raw_help_func.bmp");
                        }
                    }
                    if (hHelpWnd) DestroyWindow(hHelpWnd);
                    if (hSpecWnd) DestroyWindow(hSpecWnd);
                } else if (g_self_test_ticks >= 10) {
                    SendMessageW(hwnd, WM_COMMAND, ID_BTN_DISCONN, 0);
                    DestroyWindow(hwnd);
                }
            }
            return 0;
        }

        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);

            if (id == ID_CMB_LANG && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(hCmbLang, CB_GETCURSEL, 0, 0);
                g_lang = (sel == 1) ? LANG_EN : LANG_RU;
                apply_language(hwnd);
                set_status_msg(tr("[OK] Язык интерфейса переключен на Русский.",
                                  "[OK] Interface language switched to English."));
                return 0;
            }
            if (id == ID_CMB_LCH && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(hCmbLch, CB_GETCURSEL, 0, 0);
                if (sel >= 0) load_lch_fields((uint32_t)sel);
                return 0;
            }
            if (id == ID_CMB_SIM_PHY && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(hCmbSimPhy, CB_GETCURSEL, 0, 0);
                if (sel >= 0) load_sim_fields((uint32_t)sel);
                return 0;
            }

            switch (id) {
                case ID_BTN_HELP_DLG:
                    show_help_dialog(hwnd);
                    break;

                case ID_BTN_HELP_HTML:
                    open_html_manual(hwnd);
                    set_status_msg(tr("[OK] Открыто руководство пользователя USER_GUIDE.html.",
                                      "[OK] Opened USER_GUIDE.html in system browser."));
                    break;

                case ID_BTN_SCAN:
                    populate_usb_list();
                    prompt_driver_download(hwnd);
                    break;

                case ID_BTN_CONN_USB: {
                    stop_acq_worker();
                    update_acq_btn_text();
                    char serial[X502_SERIAL_SIZE] = {0};
                    GetWindowTextA(hCmbSerial, serial, sizeof(serial));
                    clear_scope_history();
                    EnterCriticalSection(&g_dev_cs);
                    int err = E502_StandConnectUSB(&g_dev, serial);
                    if (err == X502_ERR_OK) {
                        err = E502_StandSetChannelCount(&g_dev, 6);
                    }
                    if (err == X502_ERR_OK) {
                        err = E502_StandSetAdcFreq(&g_dev, 2000000.0, g_adc_freq_target);
                    }
                    if (err == X502_ERR_OK) {
                        err = E502_StandApplyConfig(&g_dev);
                    }
                    bool connected_real = g_dev.is_connected && E502_SimIsHandleReal(g_dev.hnd);
                    LeaveCriticalSection(&g_dev_cs);
                    if (err == X502_ERR_OK) {
                        SetWindowTextA(hEdtChCnt, "6");
                        SetWindowTextA(hEdtPullup, "00");
                        SendMessageW(hCmbLch, CB_SETCURSEL, 0, 0);
                        load_lch_fields(0);
                        sync_scope_inputs();
                        sync_spec_channels();
                        if (!connected_real && !E502_SimHasRealDriver()) {
                            set_status_msg(tr("[OK] Подключено к имитатору %s. Драйвер для реальной платы: %s",
                                              "[OK] Connected to simulator %s. Real board driver: %s"),
                                           g_dev.dev_info.serial, LCARD_DRIVER_URL);
                        } else {
                            set_status_msg(tr("[OK] Подключено к модулю %s (S/N: %s).",
                                              "[OK] Connected to %s (S/N: %s)."),
                                           g_dev.dev_info.name, g_dev.dev_info.serial);
                        }
                    } else {
                        set_status_msg(tr("[ОШИБКА] Сбой подключения USB: %s (драйвер: %s)",
                                          "[ERROR] Connect USB failed: %s (driver: %s)"),
                                       E502_StandErrorStr(err), LCARD_DRIVER_URL);
                        prompt_driver_download(hwnd);
                    }
                    update_ui_state(hwnd);
                    break;
                }

                case ID_BTN_CONN_IP: {
                    stop_acq_worker();
                    update_acq_btn_text();
                    clear_scope_history();
                    char field_txt[X502_SERIAL_SIZE] = {0};
                    GetWindowTextA(hCmbSerial, field_txt, sizeof(field_txt));
                    uint32_t ip = (192U << 24) | (168U << 16) | (1U << 8) | 100U;
                    parse_ipv4_host(field_txt, &ip);
                    EnterCriticalSection(&g_dev_cs);
                    int err = E502_StandConnectIP(&g_dev, ip, 1000);
                    if (err == X502_ERR_OK) {
                        err = E502_StandSetChannelCount(&g_dev, 6);
                    }
                    if (err == X502_ERR_OK) {
                        err = E502_StandSetAdcFreq(&g_dev, 2000000.0, g_adc_freq_target);
                    }
                    if (err == X502_ERR_OK) {
                        err = E502_StandApplyConfig(&g_dev);
                    }
                    LeaveCriticalSection(&g_dev_cs);
                    if (err == X502_ERR_OK) {
                        SetWindowTextA(hEdtChCnt, "6");
                        SetWindowTextA(hEdtPullup, "00");
                        SendMessageW(hCmbLch, CB_SETCURSEL, 0, 0);
                        load_lch_fields(0);
                        sync_scope_inputs();
                        sync_spec_channels();
                        set_status_msg(tr("[OK] Подключено по Ethernet (%u.%u.%u.%u) к %s.",
                                          "[OK] Connected via Ethernet (%u.%u.%u.%u) to %s."),
                                       (ip >> 24) & 0xFFU, (ip >> 16) & 0xFFU,
                                       (ip >> 8) & 0xFFU, ip & 0xFFU,
                                       g_dev.dev_info.serial);
                    } else {
                        set_status_msg(tr("[ОШИБКА] Сбой подключения IP: %s",
                                          "[ERROR] Connect IP failed: %s"),
                                       E502_StandErrorStr(err));
                    }
                    update_ui_state(hwnd);
                    break;
                }

                case ID_BTN_DISCONN:
                    stop_acq_worker();
                    update_acq_btn_text();
                    EnterCriticalSection(&g_dev_cs);
                    E502_StandDisconnect(&g_dev);
                    LeaveCriticalSection(&g_dev_cs);
                    set_status_msg(tr("[OK] Соединение закрыто.", "[OK] Disconnected."));
                    update_ui_state(hwnd);
                    break;

                case ID_BTN_BLINK: {
                    EnterCriticalSection(&g_dev_cs);
                    int err = E502_StandBlinkLed(&g_dev);
                    LeaveCriticalSection(&g_dev_cs);
                    if (err == X502_ERR_OK) {
                        g_led_flash_ticks = 6;
                        set_status_msg(tr("[OK] Команда мигания светодиодом LED1 выполнена.",
                                          "[OK] Front panel LED1 blink triggered."));
                        InvalidateRect(hwnd, &g_rcScope, FALSE);
                    } else {
                        set_status_msg(tr("[ОШИБКА] Сбой команды LED1: %s",
                                          "[ERROR] LED blink failed: %s"),
                                       E502_StandErrorStr(err));
                    }
                    break;
                }

                case ID_BTN_CH_CNT: {
                    uint32_t cnt = 0;
                    if (!parse_edit_u32(hEdtChCnt, 10, &cnt)) {
                        set_status_msg(tr("[ОШИБКА] Введите целое число каналов (1..%d).",
                                          "[ERROR] Enter a valid channel count (1..%d)."),
                                       STAND_MAX_CHANNELS);
                        break;
                    }
                    bool was_running = g_acq_running;
                    if (was_running) {
                        stop_acq_worker();
                        update_acq_btn_text();
                    }
                    EnterCriticalSection(&g_dev_cs);
                    int err = E502_StandSetChannelCount(&g_dev, cnt);
                    if (err == X502_ERR_OK && was_running) {
                        err = E502_StandApplyConfig(&g_dev);
                    }
                    LeaveCriticalSection(&g_dev_cs);
                    if (err == X502_ERR_OK) {
                        clear_scope_history();
                        sync_spec_channels();
                        if (was_running) {
                            set_status_msg(tr("[OK] Число каналов установлено: %u и записано в ПЛИС.",
                                              "[OK] Logical channel count set to %u and committed to FPGA."), cnt);
                        } else {
                            set_status_msg(tr("[OK] Число каналов установлено: %u (нажмите Apply для записи в ПЛИС).",
                                              "[OK] Logical channel count set to %u (unapplied)."), cnt);
                        }
                    } else {
                        set_status_msg(tr("[ОШИБКА] Неверное число каналов: %s",
                                          "[ERROR] Set channel count failed: %s"),
                                       E502_StandErrorStr(err));
                    }
                    if (was_running && g_dev.is_connected) {
                        start_acq_worker(hwnd);
                        update_acq_btn_text();
                    }
                    update_ui_state(hwnd);
                    break;
                }

                case ID_BTN_CH_SET: {
                    int lch = (int)SendMessageW(hCmbLch, CB_GETCURSEL, 0, 0);
                    int mode_idx = (int)SendMessageW(hCmbMode, CB_GETCURSEL, 0, 0);
                    int range_idx = (int)SendMessageW(hCmbRange, CB_GETCURSEL, 0, 0);
                    uint32_t phy = 0, avg = 0;
                    if (lch < 0 || mode_idx < 0 || range_idx < 0 ||
                        !parse_edit_u32(hEdtPhy, 10, &phy) ||
                        !parse_edit_u32(hEdtAvg, 10, &avg)) {
                        set_status_msg(tr("[ОШИБКА] Проверьте числовые поля физ. входа и усреднения.",
                                          "[ERROR] Invalid physical channel or averaging number."));
                        break;
                    }
                    bool was_running = g_acq_running;
                    if (was_running) {
                        stop_acq_worker();
                        update_acq_btn_text();
                    }
                    EnterCriticalSection(&g_dev_cs);
                    int err = E502_StandConfigChannel(&g_dev, (uint32_t)lch, phy,
                                                      (uint32_t)mode_idx, (uint32_t)range_idx, avg);
                    LeaveCriticalSection(&g_dev_cs);
                    if (err == X502_ERR_OK) {
                        set_status_msg(was_running
                                       ? tr("[OK] Канал LCH[%d] -> Физ.вход %u настроен (опрос приостановлен, нажмите Apply).",
                                            "[OK] LCH[%d] -> Phy %u configured (polling paused, press Apply).")
                                       : tr("[OK] Канал LCH[%d] -> Физ.вход %u настроен (нужен Apply).",
                                            "[OK] LCH[%d] -> Phy %u configured (unapplied)."),
                                       lch, phy);
                    } else {
                        set_status_msg(tr("[ОШИБКА] Настройка LCH[%d] отклонена: %s",
                                          "[ERROR] LCH[%d] config failed: %s"),
                                       lch, E502_StandErrorStr(err));
                        if (was_running && g_dev.is_connected) {
                            start_acq_worker(hwnd);
                            update_acq_btn_text();
                        }
                    }
                    update_ui_state(hwnd);
                    break;
                }

                case ID_BTN_PULLUP: {
                    uint32_t mask = 0;
                    if (!parse_edit_u32(hEdtPullup, 16, &mask)) {
                        set_status_msg(tr("[ОШИБКА] Введите шестнадцатеричную маску (например 04 или 0x3C).",
                                          "[ERROR] Enter a valid hex pull-up mask (e.g. 04 or 0x3C)."));
                        break;
                    }
                    bool was_running = g_acq_running;
                    if (was_running) {
                        stop_acq_worker();
                        update_acq_btn_text();
                    }
                    EnterCriticalSection(&g_dev_cs);
                    int err = E502_StandSetPullups(&g_dev, mask);
                    LeaveCriticalSection(&g_dev_cs);
                    if (err == X502_ERR_OK) {
                        set_status_msg(was_running
                                       ? tr("[OK] Маска подтяжки 0x%02X установлена (опрос приостановлен, нажмите Apply).",
                                            "[OK] Pull-up mask set to 0x%02X (polling paused, press Apply).")
                                       : tr("[OK] Маска подтяжки 0x%02X установлена (нужен Apply).",
                                            "[OK] Pull-up mask set to 0x%02X (unapplied)."),
                                       mask);
                    } else {
                        set_status_msg(tr("[ОШИБКА] Неверная маска подтяжки: %s",
                                          "[ERROR] Pull-up mask failed: %s"),
                                       E502_StandErrorStr(err));
                        if (was_running && g_dev.is_connected) {
                            start_acq_worker(hwnd);
                            update_acq_btn_text();
                        }
                    }
                    update_ui_state(hwnd);
                    break;
                }

                case ID_BTN_APPLY: {
                    bool was_running = g_acq_running;
                    if (was_running) stop_acq_worker();
                    EnterCriticalSection(&g_dev_cs);
                    int err = E502_StandApplyConfig(&g_dev);
                    LeaveCriticalSection(&g_dev_cs);
                    if (err == X502_ERR_OK) {
                        sync_scope_inputs();
                        set_status_msg(tr("[УСПЕХ] Конфигурация записана в регистры ПЛИС.",
                                          "[SUCCESS] Configuration committed to FPGA registers."));
                    } else {
                        set_status_msg(tr("[ОШИБКА] Сбой записи в ПЛИС: %s",
                                          "[ERROR] Apply failed: %s"),
                                       E502_StandErrorStr(err));
                    }
                    if (was_running && g_dev.is_connected) start_acq_worker(hwnd);
                    update_acq_btn_text();
                    update_ui_state(hwnd);
                    break;
                }

                case ID_BTN_DAC1:
                case ID_BTN_DAC2: {
                    bool is_dac1 = (id == ID_BTN_DAC1);
                    double v = 0.0;
                    if (!parse_edit_double(is_dac1 ? hEdtDac1 : hEdtDac2, &v)) {
                        set_status_msg(tr("[ОШИБКА] Некорректный формат напряжения ЦАП.",
                                          "[ERROR] Invalid DAC voltage format."));
                        break;
                    }
                    EnterCriticalSection(&g_dev_cs);
                    int err = E502_StandWriteDac(&g_dev, is_dac1 ? X502_DAC_CH1 : X502_DAC_CH2, v);
                    LeaveCriticalSection(&g_dev_cs);
                    if (err == X502_ERR_OK) {
                        set_status_msg(tr("[OK] На выход %s установлено напряжение %+.3f В.",
                                          "[OK] %s output set to %+.3f V."),
                                       is_dac1 ? "DAC1" : "DAC2", v);
                    } else {
                        set_status_msg(tr("[ОШИБКА] Запись в ЦАП отклонена: %s",
                                          "[ERROR] DAC write failed: %s"),
                                       E502_StandErrorStr(err));
                    }
                    update_ui_state(hwnd);
                    break;
                }

                case ID_BTN_SIM_SET: {
                    int phy = (int)SendMessageW(hCmbSimPhy, CB_GETCURSEL, 0, 0);
                    int wave = (int)SendMessageW(hCmbSimWave, CB_GETCURSEL, 0, 0);
                    double amp = 0.0, freq = 0.0, offs = 0.0, noise = 0.0;
                    if (phy < 0 || wave < 0 ||
                        !parse_edit_double(hEdtSimAmp, &amp) ||
                        !parse_freq_edit(hEdtSimFreq, &freq) || freq < 0.0 ||
                        !parse_edit_double(hEdtSimOffs, &offs) ||
                        !parse_edit_double(hEdtSimNoise, &noise) || noise < 0.0) {
                        set_status_msg(tr("[ОШИБКА] Некорректные параметры сигнала имитатора.",
                                          "[ERROR] Invalid simulator signal parameters."));
                        break;
                    }
                    E502_SimSetPhySignal((uint32_t)phy, (E502_SimWaveType)wave, amp, freq, offs, noise);
                    set_status_msg(tr("[ИМИТАТОР] Обновлены параметры сигнала на физическом входе #%d.",
                                      "[SIM] Updated synthetic signal on Physical Input #%d."), phy);
                    break;
                }

                case ID_BTN_ACQ_RUN:
                    if (!g_dev.is_connected) {
                        set_status_msg(tr("[ОШИБКА] Сначала подключите устройство в разделе 1.",
                                          "[ERROR] Connect to device before starting polling."));
                        break;
                    }
                    if (g_acq_running) {
                        stop_acq_worker();
                    } else {
                        start_acq_worker(hwnd);
                    }
                    update_acq_btn_text();
                    set_status_msg(g_acq_running
                        ? tr("[ОПРОС] Непрерывный опрос АЦП запущен.", "[ACQ] Continuous ADC polling started.")
                        : tr("[ОПРОС] Опрос АЦП приостановлен.", "[ACQ] Polling paused."));
                    break;

                case ID_BTN_ACQ_SINGLE:
                    acquire_single_frame(hwnd);
                    break;

                case ID_BTN_ACQ_CLEAR:
                    clear_scope_history();
                    update_ui_state(hwnd);
                    set_status_msg(tr("[OK] Буфер осциллографа очищен.",
                                      "[OK] Oscilloscope trace buffer cleared."));
                    break;

                case ID_BTN_POLL_HZ: {
                    double hz = 0.0;
                    if (!parse_edit_double(hEdtPollHz, &hz) || hz < 0.2 || hz > 100.0) {
                        set_status_msg(tr("[ОШИБКА] Частота опроса GUI должна быть от 0.2 до 100 Гц.",
                                          "[ERROR] GUI polling rate must be between 0.2 and 100 Hz."));
                        break;
                    }
                    long interval_ms = lround(1000.0 / hz);
                    if (interval_ms < 10) interval_ms = 10;
                    if (interval_ms > 5000) interval_ms = 5000;
                    if (g_cs_init) EnterCriticalSection(&g_trace_cs);
                    g_poll_hz = 1000.0 / (double)interval_ms;
                    if (g_cs_init) LeaveCriticalSection(&g_trace_cs);
                    update_acq_btn_text();
                    sync_scope_inputs();
                    set_status_msg(tr("[OK] Частота опроса GUI: %.1f Гц (интервал %ld мс).",
                                      "[OK] GUI polling rate set to %.1f Hz (%ld ms interval)."),
                                   g_poll_hz, interval_ms);
                    break;
                }

                case ID_BTN_ADC_FREQ: {
                    double f_frame = 0.0;
                    if (!parse_freq_edit(hEdtAdcFreq, &f_frame) || f_frame < 0.1 || f_frame > 2000000.0) {
                        set_status_msg(tr("[ОШИБКА] Частота АЦП должна быть в диапазоне 0.1 .. 2000000 Гц.",
                                          "[ERROR] ADC frame rate must be between 0.1 and 2000000 Hz."));
                        break;
                    }
                    g_adc_freq_target = f_frame;
                    g_spec_auto_f = true;
                    reset_spec_averaging();
                    if (g_dev.is_connected) {
                        bool was_running = g_acq_running;
                        if (was_running) stop_acq_worker();
                        EnterCriticalSection(&g_dev_cs);
                        int err = E502_StandSetAdcFreq(&g_dev, 2000000.0, f_frame);
                        if (err == X502_ERR_OK) {
                            err = E502_StandApplyConfig(&g_dev);
                        }
                        LeaveCriticalSection(&g_dev_cs);
                        if (err == X502_ERR_OK) {
                            g_adc_freq_target = g_dev.adc_freq_frame;
                            sync_scope_inputs();
                            update_ui_state(hwnd);
                            set_status_msg(tr("[OK] Частота опроса АЦП установлена: %.2f Гц (f_acq=%.0f Гц).",
                                              "[OK] ADC frame frequency set to %.2f Hz (f_acq=%.0f Hz)."),
                                           g_dev.adc_freq_frame, g_dev.adc_freq_acq);
                        } else {
                            set_status_msg(tr("[ОШИБКА] Сбой установки частоты АЦП: %s",
                                              "[ERROR] Set ADC frequency failed: %s"),
                                           E502_StandErrorStr(err));
                        }
                        if (was_running && g_dev.is_connected) start_acq_worker(hwnd);
                        update_acq_btn_text();
                    } else {
                        g_dev.adc_freq_frame = f_frame;
                        sync_scope_inputs();
                        InvalidateRect(hwnd, &g_rcScope, FALSE);
                        set_status_msg(tr("[OK] Целевая частота АЦП %.1f Гц сохранена (применится при подключении).",
                                          "[OK] Target ADC frequency %.1f Hz saved (will apply on connect)."),
                                       f_frame);
                    }
                    break;
                }

                case ID_BTN_Y_SCALE_M:
                case ID_BTN_Y_SCALE_P:
                    g_y_scale = step_scale_125(g_y_scale, (id == ID_BTN_Y_SCALE_P) ? 1 : -1, 0.1, 100.0);
                    sync_scope_inputs();
                    InvalidateRect(hwnd, &g_rcScope, FALSE);
                    break;

                case ID_BTN_Y_SCALE_SET: {
                    double v = 0.0;
                    if (!parse_edit_double(hEdtYScale, &v) || v < 0.1 || v > 100.0) {
                        set_status_msg(tr("[ОШИБКА] Масштаб Y должен быть от 0.1 до 100.0.",
                                          "[ERROR] Y Scale must be between 0.1 and 100.0."));
                        break;
                    }
                    g_y_scale = v;
                    sync_scope_inputs();
                    InvalidateRect(hwnd, &g_rcScope, FALSE);
                    break;
                }

                case ID_BTN_Y_OFFS_M:
                case ID_BTN_Y_OFFS_P: {
                    double step = 1.25 / g_y_scale;
                    g_y_offset += (id == ID_BTN_Y_OFFS_P) ? step : -step;
                    sync_scope_inputs();
                    InvalidateRect(hwnd, &g_rcScope, FALSE);
                    break;
                }

                case ID_BTN_Y_OFFS_SET: {
                    double v = 0.0;
                    if (!parse_edit_double(hEdtYOffs, &v) || v < -100.0 || v > 100.0) {
                        set_status_msg(tr("[ОШИБКА] Смещение Y должно быть от -100.0 до +100.0 В.",
                                          "[ERROR] Y Offset must be between -100.0 and +100.0 V."));
                        break;
                    }
                    g_y_offset = v;
                    sync_scope_inputs();
                    InvalidateRect(hwnd, &g_rcScope, FALSE);
                    break;
                }

                case ID_BTN_X_SCALE_M:
                case ID_BTN_X_SCALE_P:
                    g_x_scale = step_scale_125(g_x_scale, (id == ID_BTN_X_SCALE_P) ? 1 : -1, 0.01, 100.0);
                    sync_scope_inputs();
                    InvalidateRect(hwnd, &g_rcScope, FALSE);
                    break;

                case ID_BTN_X_SCALE_SET: {
                    double v = 0.0;
                    if (!parse_edit_double(hEdtXScale, &v) || v < 0.01 || v > 100.0) {
                        set_status_msg(tr("[ОШИБКА] Масштаб X должен быть от 0.01 до 100.0.",
                                          "[ERROR] X Scale must be between 0.01 and 100.0."));
                        break;
                    }
                    g_x_scale = v;
                    sync_scope_inputs();
                    InvalidateRect(hwnd, &g_rcScope, FALSE);
                    break;
                }

                case ID_BTN_X_OFFS_M:
                case ID_BTN_X_OFFS_P: {
                    double step = round(24.0 / g_x_scale);
                    if (step < 1.0) step = 1.0;
                    g_x_offset += (id == ID_BTN_X_OFFS_P) ? step : -step;
                    sync_scope_inputs();
                    InvalidateRect(hwnd, &g_rcScope, FALSE);
                    break;
                }

                case ID_BTN_X_OFFS_SET: {
                    double v = 0.0;
                    if (!parse_edit_double(hEdtXOffs, &v) ||
                        v < -(double)SCOPE_HISTORY_LEN || v > (double)SCOPE_HISTORY_LEN) {
                        set_status_msg(tr("[ОШИБКА] Смещение X должно быть от -%d до +%d отсч.",
                                          "[ERROR] X Offset must be between -%d and +%d samples."),
                                       SCOPE_HISTORY_LEN, SCOPE_HISTORY_LEN);
                        break;
                    }
                    g_x_offset = v;
                    sync_scope_inputs();
                    InvalidateRect(hwnd, &g_rcScope, FALSE);
                    break;
                }

                case ID_BTN_SCOPE_RESET:
                    g_y_scale = 1.0;
                    g_y_offset = 0.0;
                    g_x_scale = 1.0;
                    g_x_offset = 0.0;
                    sync_scope_inputs();
                    InvalidateRect(hwnd, &g_rcScope, FALSE);
                    set_status_msg(tr("[OK] Масштаб и смещение осциллографа сброшены.",
                                      "[OK] Oscilloscope scale and offset reset."));
                    break;

                case ID_BTN_SPECTRUM:
                    show_spectrum_window(hwnd);
                    set_status_msg(tr("[OK] Открыто окно анализатора спектра (2D БПФ / 3D спектрограмма).",
                                      "[OK] Opened Signal Spectrum Analyzer (2D FFT / 3D Spectrogram)."));
                    break;
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            POINT pt = {(int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam)};
            if (PtInRect(&g_rcScope, pt)) {
                g_scope_dragging = true;
                g_drag_start_pt = pt;
                g_drag_start_x_offs = g_x_offset;
                g_drag_start_y_offs = g_y_offset;
                SetCapture(hwnd);
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (g_scope_dragging) {
                int x = (int)(short)LOWORD(lParam);
                int y = (int)(short)HIWORD(lParam);
                int plotW = (g_rcScope.right - g_rcScope.left) - 62 - 14;
                int plotH = (g_rcScope.bottom - g_rcScope.top) - 28 - 38;
                if (plotW > 0 && plotH > 0) {
                    int dx = x - g_drag_start_pt.x;
                    int dy = y - g_drag_start_pt.y;
                    double win_samples = SCOPE_DEFAULT_WINDOW / g_x_scale;
                    double v_span = 20.0 / g_y_scale;
                    g_x_offset = g_drag_start_x_offs - ((double)dx / (double)plotW) * win_samples;
                    g_y_offset = g_drag_start_y_offs + ((double)dy / (double)plotH) * v_span;
                    sync_scope_inputs();
                    InvalidateRect(hwnd, &g_rcScope, FALSE);
                }
            }
            return 0;
        }

        case WM_LBUTTONUP:
            if (g_scope_dragging) {
                g_scope_dragging = false;
                ReleaseCapture();
            }
            return 0;

        case WM_CAPTURECHANGED:
            g_scope_dragging = false;
            return 0;

        case WM_MOUSEWHEEL: {
            POINT pt = {(int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam)};
            ScreenToClient(hwnd, &pt);
            if (PtInRect(&g_rcScope, pt)) {
                int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                WORD keys = GET_KEYSTATE_WPARAM(wParam);
                double factor = (delta > 0) ? 1.25 : (1.0 / 1.25);
                if (keys & (MK_SHIFT | MK_CONTROL)) {
                    g_x_scale *= factor;
                } else {
                    g_y_scale *= factor;
                }
                sync_scope_inputs();
                InvalidateRect(hwnd, &g_rcScope, FALSE);
                return 0;
            }
            break;
        }

        case WM_APP_NEW_FRAMES:
            InterlockedExchange(&g_ui_notify_pending, 0);
            update_ui_state_ex(hwnd, false);
            return 0;

        case WM_APP_ACQ_ERROR: {
            int err = (int)wParam;
            LONG msg_gen = (LONG)lParam;
            if (msg_gen != InterlockedCompareExchange(&g_acq_gen, 0, 0)) {
                return 0; /* Устаревшая ошибка от уже перезапущенного потока */
            }
            stop_acq_worker();
            update_acq_btn_text();
            set_status_msg(tr("[ОШИБКА] Сбой чтения АЦП: %s (код %d)",
                              "[ERROR] ADC Read failed: %s (code %d)"),
                           E502_StandErrorStr(err), err);
            update_ui_state(hwnd);
            return 0;
        }

        case WM_ERASEBKGND: {
            HDC hdc = (HDC)wParam;
            ExcludeClipRect(hdc, g_rcScope.left, g_rcScope.top, g_rcScope.right, g_rcScope.bottom);
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            draw_oscilloscope(hdc, &g_rcScope);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_DESTROY:
            KillTimer(hwnd, ID_TIMER_ACQ);
            KillTimer(hwnd, ID_TIMER_SELFTEST);
            stop_acq_worker();
            free_cached_dc(&g_scope_memdc, &g_scope_membmp, &g_scope_oldbmp, &g_scope_bmp_w, &g_scope_bmp_h);
            for (int i = 0; i < MAX_VISIBLE_TRACES; i++) {
                if (g_trace_pens[i]) {
                    DeleteObject(g_trace_pens[i]);
                    g_trace_pens[i] = NULL;
                }
            }
            EnterCriticalSection(&g_dev_cs);
            E502_StandDisconnect(&g_dev);
            LeaveCriticalSection(&g_dev_cs);
            if (hFontUI) DeleteObject(hFontUI);
            if (hFontBold) DeleteObject(hFontBold);
            if (hFontMono) DeleteObject(hFontMono);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmdLine, int nShowCmd) {
    (void)hPrev;
    InitializeCriticalSection(&g_dev_cs);
    InitializeCriticalSection(&g_trace_cs);
    g_cs_init = true;
    if (lpCmdLine && strstr(lpCmdLine, "--self-test") != NULL) {
        g_self_test_mode = true;
    }
    if (lpCmdLine && strstr(lpCmdLine, "--capture-docs") != NULL) {
        g_self_test_mode = true;
        g_capture_docs_mode = true;
    }
    if (lpCmdLine && strstr(lpCmdLine, "--demo") != NULL) {
        g_demo_mode = true;
    }

    WNDCLASSEXW wc = {0};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"E502LabWorkstationWnd";
    RegisterClassExW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc = {0, 0, 1200, 700};
    AdjustWindowRect(&rc, style, FALSE);

    hMainWnd = CreateWindowExW(0, wc.lpszClassName, L"E-502 Workstation",
                               style, CW_USEDEFAULT, CW_USEDEFAULT,
                               rc.right - rc.left, rc.bottom - rc.top,
                               NULL, NULL, hInst, NULL);
    if (!hMainWnd) return 1;

    ShowWindow(hMainWnd, g_self_test_mode ? SW_SHOWNOACTIVATE : nShowCmd);
    UpdateWindow(hMainWnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g_cs_init = false;
    DeleteCriticalSection(&g_dev_cs);
    DeleteCriticalSection(&g_trace_cs);
    return 0;
}
