/**
 * @file lcard_simple.c
 * @brief Реализация максимально простой обёртки lcard_simple.h для L-Card E-502.
 */

#include "lcard_simple.h"
#include "e502_ctrl.h"
#include "e502_sim.h"
#include "lab_electrode.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* ============================================================================
 * Скрытое внутреннее состояние (пользователь его никогда не видит и не трогает)
 * ============================================================================ */

typedef struct {
    E502_StandDevice dev;
    int              connected;
    int              is_sim;
    int              diff_mode;
    int              stream_active;

    /* Последний считанный блок (хранится внутри библиотеки) */
    double          *block_buf;         /* интерливированные данные: frames * ch_count */
    uint32_t         block_buf_cap;     /* вместимость block_buf в элементах double */
    E502_BlockInfo   block_info;
    int              has_block;

    /* Статистика по каналам для последнего блока */
    Lab_NoiseStats   ch_stats[STAND_MAX_CHANNELS];

    /* Последний замер АЧХ / ФЧХ */
    Lab_FreqPoint    last_afc;
    int              has_afc;

    /* Последнее понятное сообщение об ошибке */
    char             last_error[256];
} SimpleState;

static SimpleState g_st;

static void set_error(const char *msg) {
    if (!msg) msg = "Неизвестная ошибка";
    snprintf(g_st.last_error, sizeof(g_st.last_error), "%s", msg);
}

static void set_error_code(const char *action, int32_t err) {
    snprintf(g_st.last_error, sizeof(g_st.last_error),
             "%s: %s (код %d)", action, E502_StandErrorStr(err), (int)err);
}

static uint32_t volts_to_range_code(double range_volts) {
    double v = fabs(range_volts);
    if (v <= 0.21) return X502_ADC_RANGE_02;
    if (v <= 0.51) return X502_ADC_RANGE_05;
    if (v <= 1.01) return X502_ADC_RANGE_1;
    if (v <= 2.01) return X502_ADC_RANGE_2;
    if (v <= 5.01) return X502_ADC_RANGE_5;
    return X502_ADC_RANGE_10;
}

static int ensure_block_buffer(uint32_t needed_samples) {
    if (needed_samples == 0U) return 0;
    if (g_st.block_buf && g_st.block_buf_cap >= needed_samples) return 1;

    double *new_buf = (double*)realloc(g_st.block_buf, (size_t)needed_samples * sizeof(double));
    if (!new_buf) {
        set_error("Не хватило оперативной памяти для буфера блока");
        return 0;
    }
    g_st.block_buf = new_buf;
    g_st.block_buf_cap = needed_samples;
    return 1;
}

static void update_block_channel_stats(void) {
    uint32_t ch_cnt = g_st.block_info.ch_count;
    uint32_t frames = g_st.block_info.frames_read;
    if (ch_cnt == 0U || frames == 0U || !g_st.block_buf) return;

    double *tmp = (double*)malloc((size_t)frames * sizeof(double));
    if (!tmp) return;

    for (uint32_t ch = 0U; ch < ch_cnt && ch < (uint32_t)STAND_MAX_CHANNELS; ch++) {
        E502_StandExtractChannel(g_st.block_buf, frames, ch_cnt, ch, tmp);
        Lab_ComputeNoiseStats(tmp, frames, &g_st.ch_stats[ch]);
    }
    free(tmp);
}

static int connect_internal(const char *serial, bool force_sim) {
    Lab_InitConsoleUtf8();
    if (g_st.connected) {
        lcard_disconnect();
    }
    memset(&g_st.block_info, 0, sizeof(g_st.block_info));
    memset(&g_st.last_afc, 0, sizeof(g_st.last_afc));
    g_st.has_block = 0;
    g_st.has_afc = 0;
    g_st.stream_active = 0;
    g_st.last_error[0] = '\0';

    bool is_sim = false;
    int32_t err = Lab_ConnectDevice(&g_st.dev, serial, force_sim, &is_sim);
    if (err != X502_ERR_OK) {
        set_error_code("Не удалось подключиться к L-Card E-502", err);
        return 0;
    }

    g_st.connected = 1;
    g_st.is_sim = is_sim ? 1 : 0;

    if (g_st.is_sim) {
        /* Зададим наглядные тестовые сигналы по умолчанию, чтобы программа сразу показывала живые числа */
        E502_SimReset();
        E502_SimSetPhySignal(0, E502_SIM_WAVE_SINE,     2.5, 50.0,  0.0,  0.005);
        E502_SimSetPhySignal(1, E502_SIM_WAVE_SQUARE,   1.8, 25.0,  0.2,  0.005);
        E502_SimSetPhySignal(2, E502_SIM_WAVE_TRIANGLE, 4.0, 10.0, -0.5,  0.005);
        E502_SimSetPhySignal(3, E502_SIM_WAVE_DC,       0.0,  0.0,  1.25, 0.002);
    }
    return 1;
}

/* ============================================================================
 * Раздел 1. Подключение и отключение
 * ============================================================================ */

int lcard_connect(void) {
    return connect_internal(NULL, false);
}

int lcard_connect_sim(void) {
    return connect_internal(NULL, true);
}

int lcard_connect_by_serial(const char *serial) {
    if (!serial || !serial[0]) {
        set_error("Не указан серийный номер прибора");
        return 0;
    }
    return connect_internal(serial, false);
}

void lcard_disconnect(void) {
    if (g_st.stream_active && g_st.connected) {
        E502_StandStreamStop(&g_st.dev);
        g_st.stream_active = 0;
    }
    if (g_st.connected) {
        E502_StandDisconnect(&g_st.dev);
        g_st.connected = 0;
    }
    free(g_st.block_buf);
    g_st.block_buf = NULL;
    g_st.block_buf_cap = 0U;
    g_st.has_block = 0;
    g_st.has_afc = 0;
}

int lcard_is_simulator(void) {
    return g_st.is_sim;
}

const char* lcard_device_name(void) {
    if (!g_st.connected) return "Не подключён";
    return g_st.dev.dev_info.serial;
}

const char* lcard_last_error(void) {
    if (!g_st.last_error[0]) return "Ошибок нет";
    return g_st.last_error;
}

/* ============================================================================
 * Раздел 2. Настройка каналов, частоты, диапазона и длины блока
 * ============================================================================ */

void lcard_set_differential(int enabled) {
    g_st.diff_mode = enabled ? 1 : 0;
}

int lcard_setup_custom_channels(const int *channels, int channel_count,
                                double sample_rate_hz, double range_volts,
                                int block_size) {
    if (!g_st.connected) {
        set_error("Прибор не подключён. Сначала вызовите lcard_connect()");
        return 0;
    }
    if (!channels || channel_count < 1 || channel_count > STAND_MAX_CHANNELS) {
        set_error("Неверное количество каналов (допустимо от 1 до 32)");
        return 0;
    }
    if (sample_rate_hz < 1.0 || sample_rate_hz > 2000000.0) {
        set_error("Неверная частота дискретизации (допустимо 1 .. 2000000 Гц)");
        return 0;
    }
    if (block_size < 1 || block_size > (int)E502_MAX_BLOCK_FRAMES) {
        set_error("Неверная длина блока (допустимо от 1 до 65536 точек)");
        return 0;
    }

    if (g_st.stream_active) {
        E502_StandStreamStop(&g_st.dev);
        g_st.stream_active = 0;
    }

    E502_AcqParams req;
    memset(&req, 0, sizeof(req));
    req.channel_count = (uint32_t)channel_count;
    for (int i = 0; i < channel_count; i++) {
        if (channels[i] < 0 || channels[i] >= STAND_MAX_CHANNELS) {
            set_error("Неверный физический номер канала (допустимо 0..31)");
            return 0;
        }
        req.phy_channels[i] = (uint32_t)channels[i];
    }
    req.mode           = g_st.diff_mode ? X502_LCH_MODE_DIFF : X502_LCH_MODE_COMM;
    req.range          = volts_to_range_code(range_volts);
    req.avg            = 1;
    req.sample_rate_hz = sample_rate_hz;
    req.acq_rate_hz    = 0.0;
    req.bit_depth      = E502_ADC_BIT_DEPTH;
    req.block_length   = (uint32_t)block_size;

    int32_t err = E502_StandConfigureAcq(&g_st.dev, &req);
    if (err != X502_ERR_OK) {
        set_error_code("Ошибка настройки АЦП", err);
        return 0;
    }

    if (!ensure_block_buffer((uint32_t)block_size * (uint32_t)channel_count)) {
        return 0;
    }
    g_st.has_block = 0;
    return 1;
}

int lcard_setup(int channel_count, double sample_rate_hz,
                double range_volts, int block_size) {
    if (channel_count < 1 || channel_count > STAND_MAX_CHANNELS) {
        set_error("Неверное количество каналов (допустимо от 1 до 32)");
        return 0;
    }
    int channels[STAND_MAX_CHANNELS];
    for (int i = 0; i < channel_count; i++) {
        channels[i] = i;
    }
    return lcard_setup_custom_channels(channels, channel_count,
                                       sample_rate_hz, range_volts, block_size);
}

int lcard_set_dac(int dac_channel, double volts) {
    if (!g_st.connected) {
        set_error("Прибор не подключён. Сначала вызовите lcard_connect()");
        return 0;
    }
    if (dac_channel < 0 || dac_channel > 1) {
        set_error("Номер выхода ЦАП должен быть 0 (ЦАП1) или 1 (ЦАП2)");
        return 0;
    }
    int32_t err = E502_StandWriteDac(&g_st.dev, (uint32_t)dac_channel, volts);
    if (err != X502_ERR_OK) {
        set_error_code("Ошибка установки напряжения ЦАП", err);
        return 0;
    }
    return 1;
}

/* ============================================================================
 * Раздел 3. Текущее напряжение
 * ============================================================================ */

double lcard_read_voltage(int channel) {
    if (!g_st.connected) {
        set_error("Прибор не подключён. Сначала вызовите lcard_connect()");
        return 0.0;
    }
    if (channel < 0 || (uint32_t)channel >= g_st.dev.lch_count) {
        set_error("Номер канала выходит за пределы настроенных каналов");
        return 0.0;
    }
    double volts[STAND_MAX_CHANNELS];
    uint32_t read_cnt = 0;
    int32_t err = E502_StandReadVoltages(&g_st.dev, volts, STAND_MAX_CHANNELS, &read_cnt, 1000);
    if (err != X502_ERR_OK || (uint32_t)channel >= read_cnt) {
        set_error_code("Ошибка чтения текущего напряжения", err);
        return 0.0;
    }
    return volts[channel];
}

/* ============================================================================
 * Раздел 4. Считывание блока, размер блока и доступ к данным
 * ============================================================================ */

static uint32_t calc_block_timeout_ms(void) {
    double rate = (g_st.dev.adc_freq_frame > 1.0) ? g_st.dev.adc_freq_frame : 1000.0;
    double dur_ms = ((double)g_st.dev.block_frames / rate) * 1000.0;
    uint32_t tout = (uint32_t)(dur_ms * 2.5 + 1500.0);
    return (tout < 2000U) ? 2000U : tout;
}

int lcard_read_block(void) {
    if (!g_st.connected) {
        set_error("Прибор не подключён. Сначала вызовите lcard_connect()");
        return 0;
    }
    uint32_t frames = g_st.dev.block_frames;
    uint32_t ch_cnt = g_st.dev.lch_count;
    if (frames == 0U || ch_cnt == 0U) {
        set_error("Сначала настройте каналы через lcard_setup()");
        return 0;
    }
    if (!ensure_block_buffer(frames * ch_cnt)) {
        return 0;
    }

    int32_t err = E502_StandReadBlock(&g_st.dev, g_st.block_buf, g_st.block_buf_cap,
                                      frames, calc_block_timeout_ms(), &g_st.block_info);
    if (err != X502_ERR_OK) {
        set_error_code("Ошибка чтения блока данных", err);
        return 0;
    }

    g_st.has_block = 1;
    update_block_channel_stats();
    return 1;
}

void lcard_print_block_info(void) {
    if (!g_st.has_block) {
        printf("[lcard_simple] Блок ещё не считан. Вызовите lcard_read_block().\n");
        return;
    }
    const E502_BlockInfo *in = &g_st.block_info;
    printf("------------------------------------------------------------------------\n");
    printf(" Информация о считанном блоке (%s, %s)\n",
           g_st.dev.dev_info.serial, g_st.is_sim ? "ИМИТАТОР" : "USB E-502");
    printf("------------------------------------------------------------------------\n");
    printf("  Каналов:            %u\n", in->ch_count);
    printf("  Частота на канал:   %.2f Гц\n", in->sample_rate_hz);
    printf("  Разрядность АЦП:    %u бит\n", in->adc_bits);
    printf("  Длина блока:        %u точек на канал\n", in->frames_read);
    printf("  Всего отсчётов:     %u (размер %u байт, длительность %.4f с)\n",
           in->samples_read, in->raw_bytes, in->duration_sec);
    printf("  Показания по каналам:\n");
    for (uint32_t ch = 0U; ch < in->ch_count && ch < (uint32_t)STAND_MAX_CHANNELS; ch++) {
        printf("    CH%u: текущее = %+8.4f В | среднее (DC) = %+8.4f В | СКЗ (AC) = %.4f В\n",
               ch,
               in->current_volts[ch],
               g_st.ch_stats[ch].dc_offset_v,
               g_st.ch_stats[ch].ac_rms_v);
    }
    printf("------------------------------------------------------------------------\n");
}

int lcard_block_size(void) {
    return g_st.has_block ? (int)g_st.block_info.frames_read : (int)g_st.dev.block_frames;
}

int lcard_block_total_samples(void) {
    return g_st.has_block ? (int)g_st.block_info.samples_read
                          : (int)(g_st.dev.block_frames * g_st.dev.lch_count);
}

int lcard_block_bytes(void) {
    return g_st.has_block ? (int)g_st.block_info.raw_bytes
                          : (int)(g_st.dev.block_frames * g_st.dev.lch_count * 4U);
}

double lcard_block_duration(void) {
    if (g_st.has_block) return g_st.block_info.duration_sec;
    if (g_st.dev.adc_freq_frame > 0.0) {
        return (double)g_st.dev.block_frames / g_st.dev.adc_freq_frame;
    }
    return 0.0;
}

int lcard_bit_depth(void) {
    return (int)E502_ADC_BIT_DEPTH;
}

double lcard_sample_rate(void) {
    return g_st.connected ? g_st.dev.adc_freq_frame : 0.0;
}

int lcard_channel_count(void) {
    return g_st.connected ? (int)g_st.dev.lch_count : 0;
}

double lcard_get_sample(int channel, int index) {
    if (!g_st.has_block || !g_st.block_buf) return 0.0;
    if (channel < 0 || (uint32_t)channel >= g_st.block_info.ch_count) return 0.0;
    if (index < 0 || (uint32_t)index >= g_st.block_info.frames_read) return 0.0;
    return g_st.block_buf[(uint32_t)index * g_st.block_info.ch_count + (uint32_t)channel];
}

double lcard_get_last_voltage(int channel) {
    if (!g_st.has_block || channel < 0 || (uint32_t)channel >= g_st.block_info.ch_count) {
        return 0.0;
    }
    return g_st.block_info.current_volts[channel];
}

double lcard_get_average(int channel) {
    if (!g_st.has_block || channel < 0 || (uint32_t)channel >= g_st.block_info.ch_count) {
        return 0.0;
    }
    return g_st.ch_stats[channel].dc_offset_v;
}

double lcard_get_rms(int channel) {
    if (!g_st.has_block || channel < 0 || (uint32_t)channel >= g_st.block_info.ch_count) {
        return 0.0;
    }
    return g_st.ch_stats[channel].ac_rms_v;
}

double lcard_get_min(int channel) {
    if (!g_st.has_block || channel < 0 || (uint32_t)channel >= g_st.block_info.ch_count) {
        return 0.0;
    }
    return g_st.ch_stats[channel].min_v;
}

double lcard_get_max(int channel) {
    if (!g_st.has_block || channel < 0 || (uint32_t)channel >= g_st.block_info.ch_count) {
        return 0.0;
    }
    return g_st.ch_stats[channel].max_v;
}

int lcard_save_block_csv(const char *filename) {
    if (!g_st.has_block || !g_st.block_buf) {
        set_error("Нет данных для сохранения. Сначала вызовите lcard_read_block()");
        return 0;
    }
    if (!filename || !filename[0]) {
        set_error("Не указано имя файла CSV");
        return 0;
    }

    FILE *f = fopen(filename, "wb");
    if (!f) {
        set_error("Не удалось создать файл CSV");
        return 0;
    }

    /* UTF-8 BOM, чтобы Excel сразу правильно открывал русские заголовки */
    const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
    fwrite(bom, 1, 3, f);

    uint32_t ch_cnt = g_st.block_info.ch_count;
    uint32_t frames = g_st.block_info.frames_read;
    double fs = (g_st.block_info.sample_rate_hz > 0.0) ? g_st.block_info.sample_rate_hz : 1.0;

    fprintf(f, "Время (с)");
    for (uint32_t ch = 0U; ch < ch_cnt; ch++) {
        fprintf(f, ";Канал CH%u (В)", ch);
    }
    fprintf(f, "\r\n");

    for (uint32_t i = 0U; i < frames; i++) {
        fprintf(f, "%.6f", (double)i / fs);
        for (uint32_t ch = 0U; ch < ch_cnt; ch++) {
            fprintf(f, ";%.6f", g_st.block_buf[i * ch_cnt + ch]);
        }
        fprintf(f, "\r\n");
    }

    fclose(f);
    return 1;
}

/* ============================================================================
 * Раздел 5. Непрерывное считывание (без callback)
 * ============================================================================ */

int lcard_stream_start(void) {
    if (!g_st.connected) {
        set_error("Прибор не подключён. Сначала вызовите lcard_connect()");
        return 0;
    }
    if (g_st.dev.block_frames == 0U || g_st.dev.lch_count == 0U) {
        set_error("Сначала настройте каналы через lcard_setup()");
        return 0;
    }
    if (!ensure_block_buffer(g_st.dev.block_frames * g_st.dev.lch_count)) {
        return 0;
    }

    int32_t err = E502_StandStreamStart(&g_st.dev);
    if (err != X502_ERR_OK) {
        set_error_code("Не удалось запустить непрерывный поток", err);
        return 0;
    }
    g_st.stream_active = 1;
    return 1;
}

int lcard_stream_next_block(void) {
    if (!g_st.connected || !g_st.stream_active) {
        set_error("Непрерывный поток не запущен. Сначала вызовите lcard_stream_start()");
        return 0;
    }

    int32_t err = E502_StandStreamReadBlock(&g_st.dev, g_st.block_buf, g_st.block_buf_cap,
                                            g_st.dev.block_frames, calc_block_timeout_ms(),
                                            &g_st.block_info);
    if (err != X502_ERR_OK) {
        set_error_code("Ошибка чтения очередного блока из потока", err);
        return 0;
    }

    g_st.has_block = 1;
    update_block_channel_stats();
    return 1;
}

void lcard_stream_stop(void) {
    if (g_st.connected && g_st.stream_active) {
        E502_StandStreamStop(&g_st.dev);
        g_st.stream_active = 0;
    }
}

/* ============================================================================
 * Раздел 6. Готовые функции для лабораторной по электродам (методичка Скворцова)
 * ============================================================================ */

int lcard_measure_afc_pfc(double freq_hz, double series_r_ohm) {
    if (!g_st.connected) {
        set_error("Прибор не подключён. Сначала вызовите lcard_connect()");
        return 0;
    }
    if (g_st.dev.lch_count < 2U) {
        set_error("Для измерения АЧХ/ФЧХ нужно минимум 2 канала (CH0 = Uвых, CH1 = Uвх)");
        return 0;
    }
    if (freq_hz <= 0.0 || series_r_ohm <= 0.0) {
        set_error("Частота и сопротивление резистора должны быть больше нуля");
        return 0;
    }

    if (!lcard_read_block()) {
        return 0;
    }

    uint32_t frames = g_st.block_info.frames_read;
    uint32_t ch_cnt = g_st.block_info.ch_count;
    double *u_out = (double*)malloc((size_t)frames * sizeof(double));
    double *u_in  = (double*)malloc((size_t)frames * sizeof(double));
    if (!u_out || !u_in) {
        free(u_out);
        free(u_in);
        set_error("Не хватило памяти для расчёта АЧХ/ФЧХ");
        return 0;
    }

    E502_StandExtractChannel(g_st.block_buf, frames, ch_cnt, 0U, u_out);
    E502_StandExtractChannel(g_st.block_buf, frames, ch_cnt, 1U, u_in);

    bool ok = Lab_AnalyzeTwoChannelSine(u_out, u_in, frames,
                                        g_st.block_info.sample_rate_hz,
                                        g_st.dev.adc_freq_acq,
                                        freq_hz, series_r_ohm, &g_st.last_afc);
    free(u_out);
    free(u_in);

    if (!ok) {
        set_error("Не удалось рассчитать АЧХ/ФЧХ (проверьте сигнал генератора на CH1)");
        g_st.has_afc = 0;
        return 0;
    }

    g_st.has_afc = 1;
    return 1;
}

double lcard_result_u_out(void) {
    return g_st.has_afc ? g_st.last_afc.u_out_amp_v : 0.0;
}

double lcard_result_u_in(void) {
    return g_st.has_afc ? g_st.last_afc.u_in_amp_v : 0.0;
}

double lcard_result_gain(void) {
    return g_st.has_afc ? g_st.last_afc.gain_k : 0.0;
}

double lcard_result_phase_deg(void) {
    return g_st.has_afc ? g_st.last_afc.phase_deg : 0.0;
}

double lcard_result_delay_us(void) {
    return g_st.has_afc ? g_st.last_afc.delay_us : 0.0;
}

double lcard_result_current_ma(void) {
    return g_st.has_afc ? (g_st.last_afc.current_amp_a * 1000.0) : 0.0;
}

double lcard_calc_re_ohm(double series_r_ohm, double k0) {
    if (series_r_ohm <= 0.0 || k0 <= 0.0 || k0 >= 1.0) {
        set_error("Для расчёта Re нужно R > 0 и 0 < K0 < 1");
        return 0.0;
    }
    return series_r_ohm * k0 / (1.0 - k0);
}

double lcard_calc_ce_uf(double series_r_ohm, double k0,
                        double f_inf_hz, double k_inf) {
    Lab_ElectrodeParams p;
    if (!Lab_CalcReCe(series_r_ohm, k0, f_inf_hz, k_inf, &p) || !p.valid) {
        set_error("Для расчёта Ce нужно 0 < K_inf < K0 < 1 и f_inf > 0");
        return 0.0;
    }
    return p.ce_farad * 1e6; /* переводим Фарады в микрофарады (мкФ) */
}

double lcard_calc_cylinder_area_cm2(double diameter_mm, double depth_mm) {
    return Lab_CalcCylinderAreaCm2(diameter_mm, depth_mm, true);
}

/* ============================================================================
 * Раздел 7. Простая настройка имитатора
 * ============================================================================ */

void lcard_sim_set_sine(int channel, double amp_v, double freq_hz,
                        double offset_v, double noise_v) {
    if (!g_st.is_sim || channel < 0 || channel >= STAND_MAX_CHANNELS) return;
    E502_SimSetPhySignal((uint32_t)channel, E502_SIM_WAVE_SINE,
                         amp_v, freq_hz, offset_v, noise_v);
}

void lcard_sim_set_dc(int channel, double volts, double noise_v) {
    if (!g_st.is_sim || channel < 0 || channel >= STAND_MAX_CHANNELS) return;
    E502_SimSetPhySignal((uint32_t)channel, E502_SIM_WAVE_DC,
                         0.0, 0.0, volts, noise_v);
}

void lcard_sim_set_electrode(double series_r_ohm, double re_ohm, double ce_uf,
                             double dc_offset_v, double noise_v,
                             double freq_hz, double gen_amp_v) {
    if (!g_st.is_sim) return;
    Lab_SimCellModel model;
    model.r_series_ohm = series_r_ohm;
    model.re_ohm       = re_ohm;
    model.ce_farad     = ce_uf * 1e-6;
    model.dc_offset_v  = dc_offset_v;
    model.noise_amp_v  = noise_v;
    Lab_SimApplyElectrodeCell(&model, freq_hz, gen_amp_v);
}
