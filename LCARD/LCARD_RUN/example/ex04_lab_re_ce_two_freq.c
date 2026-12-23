/**
 * @file ex04_lab_re_ce_two_freq.c
 * @brief Пример 4 (Методичка п. 3): Расчёт Re и Ce по условно «нулевой» и условно «бесконечной» частотам.
 *
 * Лабораторная работа «Исследование электродов I рода», пункт 3 порядка выполнения работы:
 *  «Измерить модуль коэффициента передачи на минимально возможной (условно «нулевой») частоте
 *   и на максимально возможной (условно «бесконечной») частоте, рассчитать по рисунку 1
 *   параметры Re, Ce. По постоянному току измерения не проводить...
 *   Примечание: необходимо подстроить амплитуду генератора так, чтобы измерения при условно
 *   нулевой и условно бесконечной частоте проводились при одинаковых амплитудах генератора.»
 *
 * Подключение к модулю L-Card E-502 (Рис. 1 методички, R = 33 кОм):
 *   CH0 (Канал 1 / A) -> напряжение на электродной ячейке Uвых
 *   CH1 (Канал 2 / B) -> напряжение на выходе генератора XFG1 Uвх
 *
 * Запуск:
 *   ex04_lab_re_ce_two_freq.exe [--sim | --serial <S/N>] [--interactive]
 *                               [--f0 2.0] [--finf 200.0] [--u 1.0] [--r 33000]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "e502_ctrl.h"
#include "lab_electrode.h"

static void wait_for_enter(const char *prompt) {
    printf("%s", prompt);
    fflush(stdout);
    int c;
    while ((c = getchar()) != '\n' && c != EOF) {
        /* ждём нажатия Enter */
    }
}

static int32_t configure_two_channels(E502_StandDevice *dev, double sample_rate_hz,
                                      uint32_t block_frames) {
    E502_AcqParams req;
    memset(&req, 0, sizeof(req));
    req.channel_count   = 2;
    req.phy_channels[0] = LAB_CH_CELL; /* Канал 1 (A): Uвых на ячейке */
    req.phy_channels[1] = LAB_CH_GEN;  /* Канал 2 (B): Uвх на генераторе */
    req.mode            = X502_LCH_MODE_COMM;
    req.range           = X502_ADC_RANGE_5;   /* +/-5 В */
    req.avg             = 1;
    req.sample_rate_hz  = sample_rate_hz;
    req.bit_depth       = E502_ADC_BIT_DEPTH; /* 16 бит */
    req.block_length    = block_frames;
    return E502_StandConfigureAcq(dev, &req);
}

int main(int argc, char **argv) {
    Lab_InitConsoleUtf8();

    const char *serial = NULL;
    bool force_sim = false;
    bool interactive = false;
    double f0_hz      = 2.0;
    double finf_hz    = 200.0;
    double gen_amp_v  = 1.0;
    double r_ohm      = LAB_DEFAULT_SERIES_R_OHM;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--sim") == 0) {
            force_sim = true;
        } else if (strcmp(argv[i], "--interactive") == 0) {
            interactive = true;
        } else if (strcmp(argv[i], "--serial") == 0 && i + 1 < argc) {
            serial = argv[++i];
        } else if (strcmp(argv[i], "--f0") == 0 && i + 1 < argc) {
            f0_hz = strtod(argv[++i], NULL);
        } else if (strcmp(argv[i], "--finf") == 0 && i + 1 < argc) {
            finf_hz = strtod(argv[++i], NULL);
        } else if (strcmp(argv[i], "--u") == 0 && i + 1 < argc) {
            gen_amp_v = strtod(argv[++i], NULL);
        } else if (strcmp(argv[i], "--r") == 0 && i + 1 < argc) {
            r_ohm = strtod(argv[++i], NULL);
        }
    }

    printf("===========================================================================\n");
    printf(" Лабораторная работа, п. 3: Двухчастотное определение параметров Re и Ce\n");
    printf("===========================================================================\n");
    printf("Схема: R = %.1f кОм | CH0 = Uвых (ячейка) | CH1 = Uвх (генератор)\n", r_ohm / 1000.0);
    printf("Частоты: f0 = %.2f Гц (условно «нулевая»), f_inf = %.2f Гц (условно «бесконечная»)\n\n",
           f0_hz, finf_hz);

    E502_StandDevice dev;
    bool is_sim = false;
    if (Lab_ConnectDevice(&dev, serial, force_sim, &is_sim) != X502_ERR_OK) {
        return 1;
    }

    /* Типовые параметры виртуальной ячейки (используются только в режиме имитатора) */
    Lab_SimCellModel sim_model = {
        r_ohm,
        18000.0,  /* Re = 18.0 кОм */
        0.22e-6,  /* Ce = 0.22 мкФ */
        0.040,    /* Uсм = +40 мВ (постоянный потенциал электродов, не влияет на AC-измерение) */
        0.0015    /* шум 1.5 мВ */
    };
    if (is_sim) {
        E502_SimReset();
        printf("Режим имитатора: эталонная ячейка Re = %.2f кОм, Ce = %.3f мкФ, Uсм = %.1f мВ.\n\n",
               sim_model.re_ohm / 1000.0, sim_model.ce_farad * 1e6, sim_model.dc_offset_v * 1000.0);
    }

    /* --- Шаг 1: Измерение на условно «нулевой» частоте f0 --- */
    if (interactive) {
        printf("\n[Шаг 1] Установите на генераторе XFG1 синус f0 = %.2f Гц, амплитуда %.3f В.\n",
               f0_hz, gen_amp_v);
        wait_for_enter("Нажмите Enter для запуска измерения на f0...");
    }

    /* Для низкой частоты f0 берём окно >= 4 периодов (2000 Гц, 4000 кадров = 2.0 с) */
    double fs_low = 2000.0;
    uint32_t n_low = 4000U;
    int32_t err = configure_two_channels(&dev, fs_low, n_low);
    if (err != X502_ERR_OK) {
        fprintf(stderr, "Ошибка настройки АЦП (f0): %s (%d)\n", E502_StandErrorStr(err), err);
        E502_StandDisconnect(&dev);
        return 1;
    }

    Lab_FreqPoint pt_low;
    E502_BlockInfo info_low;
    err = Lab_MeasureFreqPoint(&dev, f0_hz, gen_amp_v, r_ohm, n_low,
                               is_sim ? &sim_model : NULL, &pt_low, &info_low);
    if (err != X502_ERR_OK) {
        fprintf(stderr, "Ошибка измерения на f0: %s (%d)\n", E502_StandErrorStr(err), err);
        E502_StandDisconnect(&dev);
        return 1;
    }

    printf("[f0 = %6.2f Гц] Блок: %u кадров/кан (%u отсч., %u байт, %.2f с, %.1f Гц, %u бит)\n",
           f0_hz, info_low.frames_read, info_low.samples_read,
           info_low.raw_bytes, info_low.duration_sec, info_low.sample_rate_hz, info_low.adc_bits);
    printf("   Uвых = %7.2f мВ | Uвх = %7.2f мВ | K0 = %.5f | Фаза = %+6.2f град | Ie = %.2f мкА\n\n",
           pt_low.u_out_amp_v * 1000.0, pt_low.u_in_amp_v * 1000.0,
           pt_low.gain_k, pt_low.phase_deg, pt_low.current_amp_a * 1e6);

    /* --- Шаг 2: Измерение на условно «бесконечной» частоте f_inf --- */
    if (interactive) {
        printf("[Шаг 2] Установите на генераторе XFG1 синус f_inf = %.2f Гц.\n", finf_hz);
        printf("        Подстройте амплитуду генератора так, чтобы Uвх было ~ %.2f мВ!\n",
               pt_low.u_in_amp_v * 1000.0);
        wait_for_enter("Нажмите Enter для запуска измерения на f_inf...");
    }

    double fs_high = (finf_hz * 20.0 > 4000.0) ? (finf_hz * 20.0) : 4000.0;
    if (fs_high > 50000.0) fs_high = 50000.0;
    uint32_t n_high = 2000U;
    err = configure_two_channels(&dev, fs_high, n_high);
    if (err != X502_ERR_OK) {
        fprintf(stderr, "Ошибка настройки АЦП (f_inf): %s (%d)\n", E502_StandErrorStr(err), err);
        E502_StandDisconnect(&dev);
        return 1;
    }

    Lab_FreqPoint pt_high;
    E502_BlockInfo info_high;
    err = Lab_MeasureFreqPoint(&dev, finf_hz, gen_amp_v, r_ohm, n_high,
                               is_sim ? &sim_model : NULL, &pt_high, &info_high);
    if (err != X502_ERR_OK) {
        fprintf(stderr, "Ошибка измерения на f_inf: %s (%d)\n", E502_StandErrorStr(err), err);
        E502_StandDisconnect(&dev);
        return 1;
    }

    printf("[f_inf = %5.2f Гц] Блок: %u кадров/кан (%u отсч., %u байт, %.2f с, %.1f Гц, %u бит)\n",
           finf_hz, info_high.frames_read, info_high.samples_read,
           info_high.raw_bytes, info_high.duration_sec, info_high.sample_rate_hz, info_high.adc_bits);
    printf("   Uвых = %7.2f мВ | Uвх = %7.2f мВ | K_inf = %.5f | Фаза = %+6.2f град | Ie = %.2f мкА\n",
           pt_high.u_out_amp_v * 1000.0, pt_high.u_in_amp_v * 1000.0,
           pt_high.gain_k, pt_high.phase_deg, pt_high.current_amp_a * 1e6);

    /* Контроль постоянства амплитуды генератора Uвх (требование примечания п. 3) */
    double uin_diff_pct = (pt_low.u_in_amp_v > 1e-9)
        ? (fabs(pt_high.u_in_amp_v - pt_low.u_in_amp_v) / pt_low.u_in_amp_v * 100.0)
        : 0.0;
    printf("\nКонтроль стабильности генератора Uвх: расхождение = %.2f%% ", uin_diff_pct);
    if (uin_diff_pct > 5.0) {
        printf("[ВНИМАНИЕ! Подстройте амплитуду генератора по методичке!]\n");
    } else {
        printf("[OK, в допуске <= 5%%]\n");
    }

    /* Расчёт параметров модели электродов Re и Ce */
    Lab_ElectrodeParams ep;
    if (Lab_CalcReCe(r_ohm, pt_low.gain_k, finf_hz, pt_high.gain_k, &ep)) {
        printf("\n===========================================================================\n");
        printf(" РАССЧИТАННЫЕ ПАРАМЕТРЫ МОДЕЛИ ЭЛЕКТРОДОВ I РОДА (Рис. 1):\n");
        printf("   Сопротивление ячейки Re   = %8.3f кОм  (%.1f Ом)\n", ep.re_ohm / 1000.0, ep.re_ohm);
        printf("   Ёмкость двойного слоя Ce  = %8.4f мкФ  (%.2f нФ)\n", ep.ce_farad * 1e6, ep.ce_farad * 1e9);
        printf("   Частота среза RC-цепи fc  = %8.2f Гц\n", ep.fc_hz);
        if (is_sim) {
            double err_re = fabs(ep.re_ohm - sim_model.re_ohm) / sim_model.re_ohm * 100.0;
            double err_ce = fabs(ep.ce_farad - sim_model.ce_farad) / sim_model.ce_farad * 100.0;
            printf("   Погрешность восстановления (имитатор): dRe = %.2f%%, dCe = %.2f%%\n",
                   err_re, err_ce);
        }
        printf("===========================================================================\n");
    } else {
        fprintf(stderr, "\n[ОШИБКА] Некорректные значения K0=%.5f, K_inf=%.5f для расчёта Re и Ce.\n",
                pt_low.gain_k, pt_high.gain_k);
    }

    E502_StandDisconnect(&dev);
    return 0;
}
