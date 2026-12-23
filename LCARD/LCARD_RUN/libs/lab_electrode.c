#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "lab_electrode.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void Lab_InitConsoleUtf8(void) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
}

int32_t Lab_ConnectDevice(E502_StandDevice *dev, const char *serial_arg,
                          bool force_sim, bool *out_is_sim) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    E502_StandInitStruct(dev);

    const char *target_serial = serial_arg;
    char serials[16][X502_SERIAL_SIZE];
    char chosen[X502_SERIAL_SIZE];
    chosen[0] = '\0';

    if (target_serial == NULL || target_serial[0] == '\0') {
        if (force_sim) {
            target_serial = "E502-SIM-0001";
        } else {
            uint32_t found = 0;
            int32_t rc = E502_StandListUSB(serials, 16, &found);
            if (rc == X502_ERR_OK && found > 0) {
                /* Сначала ищем реальный USB-модуль (не имитатор) */
                for (uint32_t i = 0; i < found; i++) {
                    if (!E502_SimIsSerialSimulated(serials[i])) {
                        memcpy(chosen, serials[i], X502_SERIAL_SIZE);
                        chosen[X502_SERIAL_SIZE - 1] = '\0';
                        break;
                    }
                }
                if (chosen[0] == '\0') {
                    memcpy(chosen, serials[0], X502_SERIAL_SIZE);
                    chosen[X502_SERIAL_SIZE - 1] = '\0';
                }
                target_serial = chosen;
            } else {
                target_serial = "E502-SIM-0001";
            }
        }
    }

    int32_t err = E502_StandConnectUSB(dev, target_serial);
    if (err != X502_ERR_OK) {
        fprintf(stderr, "[ОШИБКА] Не удалось открыть модуль '%s': %s (%d)\n",
                target_serial, E502_StandErrorStr(err), err);
        return err;
    }

    bool is_sim = !E502_SimIsHandleReal(dev->hnd);
    if (out_is_sim != NULL) *out_is_sim = is_sim;

    printf("Подключён модуль: %s | S/N: %s | Режим: %s\n",
           dev->dev_info.name, dev->dev_info.serial,
           is_sim ? "ВСТРОЕННЫЙ ИМИТАТОР" : "РЕАЛЬНОЕ ОБОРУДОВАНИЕ USB");
    return X502_ERR_OK;
}

bool Lab_ComputeNoiseStats(const double *samples, uint32_t count, Lab_NoiseStats *out) {
    if (samples == NULL || out == NULL || count == 0) return false;

    double sum = 0.0;
    double sum_sq = 0.0;
    double vmin = samples[0];
    double vmax = samples[0];

    for (uint32_t i = 0; i < count; i++) {
        double v = samples[i];
        sum += v;
        sum_sq += v * v;
        if (v < vmin) vmin = v;
        if (v > vmax) vmax = v;
    }

    double dc = sum / (double)count;
    double ac_sq = 0.0;
    for (uint32_t i = 0; i < count; i++) {
        double d = samples[i] - dc;
        ac_sq += d * d;
    }

    out->dc_offset_v    = dc;
    out->ac_rms_v       = sqrt(ac_sq / (double)count);
    out->total_rms_v    = sqrt(sum_sq / (double)count);
    out->min_v          = vmin;
    out->max_v          = vmax;
    out->peak_to_peak_v = vmax - vmin;
    return true;
}

bool Lab_ComputeLinearDrift(const double *times_sec, const double *dc_volts, uint32_t count,
                            double *out_slope_v_per_s, double *out_total_delta_v) {
    if (times_sec == NULL || dc_volts == NULL || count < 2) return false;

    double mean_t = 0.0;
    double mean_v = 0.0;
    for (uint32_t i = 0; i < count; i++) {
        mean_t += times_sec[i];
        mean_v += dc_volts[i];
    }
    mean_t /= (double)count;
    mean_v /= (double)count;

    double num = 0.0;
    double den = 0.0;
    for (uint32_t i = 0; i < count; i++) {
        double dt = times_sec[i] - mean_t;
        num += dt * (dc_volts[i] - mean_v);
        den += dt * dt;
    }

    if (den <= 1e-18) return false;
    if (out_slope_v_per_s != NULL) *out_slope_v_per_s = num / den;
    if (out_total_delta_v != NULL) *out_total_delta_v = dc_volts[count - 1] - dc_volts[0];
    return true;
}

uint32_t Lab_ComputeSpectrum(const double *samples, uint32_t count, double sample_rate_hz,
                             double *out_freqs_hz, double *out_amp_v, double *out_psd_v2_hz,
                             uint32_t max_bins) {
    if (samples == NULL || out_freqs_hz == NULL || out_amp_v == NULL ||
        count < 8 || sample_rate_hz <= 0.0 || max_bins == 0) {
        return 0;
    }

    uint32_t bins = count / 2U + 1U;
    if (bins > max_bins) bins = max_bins;

    /* Вычитание постоянной составляющей (режим AC) */
    double dc = 0.0;
    for (uint32_t n = 0; n < count; n++) dc += samples[n];
    dc /= (double)count;

    double *xw = (double*)malloc((size_t)count * sizeof(double));
    if (xw == NULL) return 0;

    double win_sum = 0.0;
    double win_sq_sum = 0.0;
    for (uint32_t n = 0; n < count; n++) {
        double w = 0.5 * (1.0 - cos((2.0 * M_PI * (double)n) / (double)count));
        xw[n] = (samples[n] - dc) * w;
        win_sum += w;
        win_sq_sum += w * w;
    }

    const double df = sample_rate_hz / (double)count;
    const double inv_sqrt2 = 1.0 / sqrt(2.0);

    for (uint32_t k = 0; k < bins; k++) {
        double re = 0.0;
        double im = 0.0;
        double step = (2.0 * M_PI * (double)k) / (double)count;
        for (uint32_t n = 0; n < count; n++) {
            double ang = step * (double)n;
            re += xw[n] * cos(ang);
            im -= xw[n] * sin(ang);
        }
        double mag = sqrt(re * re + im * im);
        double single_side_factor = (k == 0 || (count % 2U == 0U && k == count / 2U)) ? 1.0 : 2.0;

        /* Амплитуда (СКЗ синусоидальной составляющей в бине), В */
        double peak_amp = (win_sum > 0.0) ? ((single_side_factor * mag) / win_sum) : 0.0;
        out_freqs_hz[k] = (double)k * df;
        out_amp_v[k] = (k == 0) ? peak_amp : (peak_amp * inv_sqrt2);

        if (out_psd_v2_hz != NULL) {
            /* Односторонняя СПМ, В^2/Гц */
            double psd = (win_sq_sum > 0.0)
                ? ((single_side_factor * (re * re + im * im)) / (sample_rate_hz * win_sq_sum))
                : 0.0;
            out_psd_v2_hz[k] = psd;
        }
    }

    free(xw);
    return bins;
}

void Lab_PrintAsciiSpectrum(const double *freqs_hz, const double *amp_v,
                            uint32_t bin_count, double max_freq_hz, uint32_t rows) {
    if (freqs_hz == NULL || amp_v == NULL || bin_count < 2 || rows == 0) return;

    uint32_t limit_bin = bin_count - 1U;
    if (max_freq_hz > 0.0) {
        for (uint32_t k = 1; k < bin_count; k++) {
            if (freqs_hz[k] <= max_freq_hz) limit_bin = k;
        }
    }
    if (limit_bin < 1U) return;

    double peak_val = 0.0;
    for (uint32_t k = 1; k <= limit_bin; k++) {
        if (amp_v[k] > peak_val) peak_val = amp_v[k];
    }
    if (peak_val <= 1e-12) peak_val = 1e-12;

    printf("Спектр шума (AC, 0..%.1f Гц; максимум = %.3f мВ СКЗ):\n",
           freqs_hz[limit_bin], peak_val * 1000.0);

    uint32_t step = (limit_bin + rows - 1U) / rows;
    if (step == 0) step = 1;

    for (uint32_t start = 1; start <= limit_bin; start += step) {
        uint32_t end = start + step - 1U;
        if (end > limit_bin) end = limit_bin;

        /* В каждой полосе частот берём максимум, чтобы не пропустить узкие пики (например, 50 Гц) */
        double band_max = 0.0;
        double f_at_max = freqs_hz[start];
        for (uint32_t k = start; k <= end; k++) {
            if (amp_v[k] > band_max) {
                band_max = amp_v[k];
                f_at_max = freqs_hz[k];
            }
        }

        int bar_len = (int)llround((band_max / peak_val) * 40.0);
        if (bar_len < 0) bar_len = 0;
        if (bar_len > 40) bar_len = 40;

        printf("  %6.1f Гц | ", f_at_max);
        for (int b = 0; b < bar_len; b++) putchar('#');
        for (int b = bar_len; b < 40; b++) putchar(' ');
        printf(" | %7.3f мВ\n", band_max * 1000.0);
    }
}

bool Lab_AnalyzeTwoChannelSine(const double *u_out, const double *u_in, uint32_t frames,
                               double sample_rate_hz, double acq_rate_hz,
                               double freq_hz, double r_series_ohm,
                               Lab_FreqPoint *out) {
    if (u_out == NULL || u_in == NULL || out == NULL ||
        frames < 8 || sample_rate_hz <= 0.0 || freq_hz <= 0.0 || r_series_ohm <= 0.0) {
        return false;
    }

    double dc_out = 0.0;
    double dc_in  = 0.0;
    for (uint32_t n = 0; n < frames; n++) {
        dc_out += u_out[n];
        dc_in  += u_in[n];
    }
    dc_out /= (double)frames;
    dc_in  /= (double)frames;

    /* Квадратурное синхронное детектирование на частоте freq_hz с окном Ханна */
    double c_out = 0.0, s_out = 0.0;
    double c_in  = 0.0, s_in  = 0.0;
    double c_cur = 0.0, s_cur = 0.0;
    double win_sum = 0.0;

    const double omega_dt = (2.0 * M_PI * freq_hz) / sample_rate_hz;
    for (uint32_t n = 0; n < frames; n++) {
        double w = 0.5 * (1.0 - cos((2.0 * M_PI * (double)n) / (double)frames));
        double angle = omega_dt * (double)n;
        double cs = cos(angle);
        double sn = sin(angle);

        double x_out = (u_out[n] - dc_out) * w;
        double x_in  = (u_in[n]  - dc_in)  * w;
        double x_cur = ((u_in[n] - dc_in) - (u_out[n] - dc_out)) * w / r_series_ohm;

        c_out += x_out * cs;
        s_out += x_out * sn;
        c_in  += x_in  * cs;
        s_in  += x_in  * sn;
        c_cur += x_cur * cs;
        s_cur += x_cur * sn;
        win_sum += w;
    }

    if (win_sum <= 1e-12) return false;

    double amp_out = (2.0 / win_sum) * sqrt(c_out * c_out + s_out * s_out);
    double amp_in  = (2.0 / win_sum) * sqrt(c_in  * c_in  + s_in  * s_in);
    double amp_cur = (2.0 / win_sum) * sqrt(c_cur * c_cur + s_cur * s_cur);

    /* Фаза sin(w*t + phi): C = (A*W/2)*sin(phi), S = (A*W/2)*cos(phi) => phi = atan2(C, S) */
    double phi_out = atan2(c_out, s_out);
    double phi_in  = atan2(c_in,  s_in);

    /* Компенсация межканального сдвига мультиплексора АЦП (LCH1 считывается на 1/f_acq позже LCH0) */
    if (acq_rate_hz > 0.0) {
        double dt_mux = 1.0 / acq_rate_hz;
        phi_in -= 2.0 * M_PI * freq_hz * dt_mux;
    }

    double dphi = phi_out - phi_in;
    while (dphi >  M_PI) dphi -= 2.0 * M_PI;
    while (dphi <= -M_PI) dphi += 2.0 * M_PI;

    const double inv_sqrt2 = 1.0 / sqrt(2.0);
    out->freq_hz       = freq_hz;
    out->u_out_amp_v   = amp_out;
    out->u_in_amp_v    = amp_in;
    out->u_out_rms_v   = amp_out * inv_sqrt2;
    out->u_in_rms_v    = amp_in  * inv_sqrt2;
    out->u_out_dc_v    = dc_out;
    out->u_in_dc_v     = dc_in;
    out->gain_k        = (amp_in > 1e-9) ? (amp_out / amp_in) : 0.0;
    out->phase_deg     = dphi * (180.0 / M_PI);
    out->delay_us      = (-dphi / (2.0 * M_PI * freq_hz)) * 1e6;
    out->current_amp_a = amp_cur;
    out->current_rms_a = amp_cur * inv_sqrt2;
    return true;
}

bool Lab_CalcReCe(double r_series_ohm, double k0, double f_inf_hz, double k_inf,
                  Lab_ElectrodeParams *out) {
    if (out == NULL) return false;
    memset(out, 0, sizeof(*out));
    out->k0 = k0;
    out->k_inf = k_inf;

    if (r_series_ohm <= 0.0 || f_inf_hz <= 0.0 ||
        k0 <= 0.0 || k0 >= 1.0 || k_inf <= 0.0 || k_inf >= k0) {
        out->valid = false;
        return false;
    }

    double re = r_series_ohm * (k0 / (1.0 - k0));
    double term = (1.0 / (k_inf * k_inf)) - (1.0 / (k0 * k0));
    if (term <= 0.0) {
        out->valid = false;
        return false;
    }

    double ce = sqrt(term) / (2.0 * M_PI * f_inf_hz * r_series_ohm);
    double r_par = (r_series_ohm * re) / (r_series_ohm + re);

    out->re_ohm   = re;
    out->ce_farad = ce;
    out->fc_hz    = (r_par > 0.0 && ce > 0.0) ? (1.0 / (2.0 * M_PI * r_par * ce)) : 0.0;
    out->valid    = true;
    return true;
}

double Lab_CalcCylinderAreaCm2(double diameter_mm, double depth_mm, bool include_tip) {
    if (diameter_mm <= 0.0 || depth_mm <= 0.0) return 0.0;
    double area_mm2 = M_PI * diameter_mm * depth_mm;
    if (include_tip) {
        area_mm2 += 0.25 * M_PI * diameter_mm * diameter_mm;
    }
    return area_mm2 * 0.01; /* 1 см^2 = 100 мм^2 */
}

void Lab_SimApplyElectrodeCell(const Lab_SimCellModel *model, double freq_hz, double gen_amp_v) {
    if (model == NULL) return;

    /* Канал 2 (CH1): выход генератора Uвх */
    E502_SimSetPhySignal(LAB_CH_GEN, E502_SIM_WAVE_SINE,
                         gen_amp_v, freq_hz, 0.0, 0.0005);
    E502_SimSetPhyPhase(LAB_CH_GEN, 0.0);

    /* Передаточная функция делителя R и параллельной ячейки Re || Ce */
    double w = 2.0 * M_PI * freq_hz;
    double re = model->re_ohm;
    double r  = model->r_series_ohm;
    double ce = model->ce_farad;

    double denom_re = r + re;
    double denom_im = w * r * re * ce;
    double gain = re / sqrt(denom_re * denom_re + denom_im * denom_im);
    double phase_rad = -atan2(denom_im, denom_re);

    /* Канал 1 (CH0): напряжение на электродной ячейке Uвых + постоянное смещение + шум */
    E502_SimSetPhySignal(LAB_CH_CELL, E502_SIM_WAVE_SINE,
                         gen_amp_v * gain, freq_hz, model->dc_offset_v, model->noise_amp_v);
    E502_SimSetPhyPhase(LAB_CH_CELL, phase_rad);
}

int32_t Lab_MeasureFreqPoint(E502_StandDevice *dev, double freq_hz, double gen_amp_v,
                             double r_series_ohm, uint32_t block_frames,
                             const Lab_SimCellModel *sim_model,
                             Lab_FreqPoint *out_pt, E502_BlockInfo *out_block_info) {
    if (dev == NULL || out_pt == NULL || block_frames < 16 || freq_hz <= 0.0) {
        return X502_ERR_INVALID_POINTER;
    }

    if (sim_model != NULL && !E502_SimIsHandleReal(dev->hnd)) {
        Lab_SimApplyElectrodeCell(sim_model, freq_hz, gen_amp_v);
    }

    size_t total_samples = (size_t)block_frames * (size_t)dev->lch_count;
    double *block_buf = (double*)malloc(total_samples * sizeof(double));
    double *u_out     = (double*)malloc((size_t)block_frames * sizeof(double));
    double *u_in      = (double*)malloc((size_t)block_frames * sizeof(double));
    if (block_buf == NULL || u_out == NULL || u_in == NULL) {
        free(block_buf);
        free(u_out);
        free(u_in);
        return X502_ERR_MEMORY_ALLOC;
    }

    E502_BlockInfo info;
    int32_t err = E502_StandReadBlock(dev, block_buf, (uint32_t)total_samples,
                                      block_frames, 5000, &info);
    if (err == X502_ERR_OK) {
        int32_t e0 = E502_StandExtractChannel(block_buf, info.frames_read, info.ch_count,
                                              LAB_CH_CELL, u_out);
        int32_t e1 = E502_StandExtractChannel(block_buf, info.frames_read, info.ch_count,
                                              LAB_CH_GEN,  u_in);
        if (e0 != X502_ERR_OK || e1 != X502_ERR_OK) {
            err = (e0 != X502_ERR_OK) ? e0 : e1;
        } else if (!Lab_AnalyzeTwoChannelSine(u_out, u_in, info.frames_read,
                                              info.sample_rate_hz, info.acq_rate_hz,
                                              freq_hz, r_series_ohm, out_pt)) {
            err = E502_STAND_ERR_NO_DATA;
        }
        if (out_block_info != NULL) *out_block_info = info;
    }

    free(block_buf);
    free(u_out);
    free(u_in);
    return err;
}
