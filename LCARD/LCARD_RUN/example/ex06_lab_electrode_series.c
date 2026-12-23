/**
 * @file ex06_lab_electrode_series.c
 * @brief Пример 6 (Методичка п. 5–7): Зависимости Re, Ce от амплитуды/тока, площади и концентрации соли.
 *
 * Лабораторная работа «Исследование электродов I рода», пункты 5, 6, 7 и 8 порядка выполнения работы:
 *  - п. 5: Зависимость Re, Ce от амплитуды напряжения на электродной ячейке и от тока электрода
 *          при заданной глубине погружения;
 *  - п. 6: Зависимость Re, Ce от площади цилиндрических электродов (диаметр d, например М6 = 6 мм
 *          или М8 = 8 мм, и глубина погружения h);
 *  - п. 7: Зависимость Re, Ce от концентрации соли NaCl в растворе электролита;
 *  - п. 8: Экспорт результатов в сводный CSV-файл для Excel с указанием всех условий опыта.
 *
 * Запуск:
 *   ex06_lab_electrode_series.exe [--sim | --serial <S/N>] [--interactive]
 *                                 [--mode all|amp|area|salt] [--diam 6.0]
 *                                 [--csv lab567_electrode_series.csv]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "e502_ctrl.h"
#include "lab_electrode.h"

typedef struct {
    const char *series_name;
    double u_gen_v;
    double diam_mm;
    double depth_mm;
    double area_cm2;
    double salt_g_l;
    double u_cell_mv;
    double current_ua;
    double k0;
    double k_inf;
    double re_kohm;
    double ce_uf;
    double fc_hz;
} SeriesRow;

static void wait_for_enter(const char *prompt) {
    printf("%s", prompt);
    fflush(stdout);
    int c;
    while ((c = getchar()) != '\n' && c != EOF) {
        /* ожидание Enter */
    }
}

static int32_t run_two_freq_point(E502_StandDevice *dev, bool is_sim, bool interactive,
                                  const char *step_desc,
                                  double f0_hz, double finf_hz, double gen_amp_v,
                                  double r_ohm, const Lab_SimCellModel *sim_model,
                                  Lab_FreqPoint *out_low, Lab_FreqPoint *out_high,
                                  Lab_ElectrodeParams *out_ep) {
    if (interactive) {
        printf("\n--- %s ---\n", step_desc);
        printf("  1) Установите f0 = %.1f Гц, Uвх = %.3f В. ", f0_hz, gen_amp_v);
        wait_for_enter("Нажмите Enter...");
    }

    E502_AcqParams req;
    memset(&req, 0, sizeof(req));
    req.channel_count   = 2;
    req.phy_channels[0] = LAB_CH_CELL;
    req.phy_channels[1] = LAB_CH_GEN;
    req.mode            = X502_LCH_MODE_COMM;
    req.range           = X502_ADC_RANGE_5;
    req.avg             = 1;
    req.sample_rate_hz  = 2000.0;
    req.bit_depth       = E502_ADC_BIT_DEPTH;
    req.block_length    = 2000; /* 1.0 с = 2 полных периода на 2 Гц */

    int32_t err = E502_StandConfigureAcq(dev, &req);
    if (err != X502_ERR_OK) return err;

    err = Lab_MeasureFreqPoint(dev, f0_hz, gen_amp_v, r_ohm, 2000U,
                               is_sim ? sim_model : NULL, out_low, NULL);
    if (err != X502_ERR_OK) return err;

    if (interactive) {
        printf("  2) Установите f_inf = %.1f Гц (поддерживайте Uвх ~ %.1f мВ). ",
               finf_hz, out_low->u_in_amp_v * 1000.0);
        wait_for_enter("Нажмите Enter...");
    }

    req.sample_rate_hz = 5000.0;
    req.block_length   = 2000;
    err = E502_StandConfigureAcq(dev, &req);
    if (err != X502_ERR_OK) return err;

    err = Lab_MeasureFreqPoint(dev, finf_hz, gen_amp_v, r_ohm, 2000U,
                               is_sim ? sim_model : NULL, out_high, NULL);
    if (err != X502_ERR_OK) return err;

    if (!Lab_CalcReCe(r_ohm, out_low->gain_k, finf_hz, out_high->gain_k, out_ep)) {
        return E502_STAND_ERR_NO_DATA;
    }
    return X502_ERR_OK;
}

int main(int argc, char **argv) {
    Lab_InitConsoleUtf8();

    const char *serial   = NULL;
    const char *csv_path = "lab567_electrode_series.csv";
    const char *mode     = "all";
    bool force_sim       = false;
    bool interactive     = false;
    double diam_mm       = 6.0; /* Электроды М6 (6 мм) по умолчанию; можно указать --diam 8.0 для М8 */
    double f0_hz         = 2.0;
    double finf_hz       = 200.0;
    double r_ohm         = LAB_DEFAULT_SERIES_R_OHM;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--sim") == 0) {
            force_sim = true;
        } else if (strcmp(argv[i], "--interactive") == 0) {
            interactive = true;
        } else if (strcmp(argv[i], "--serial") == 0 && i + 1 < argc) {
            serial = argv[++i];
        } else if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            mode = argv[++i];
        } else if (strcmp(argv[i], "--diam") == 0 && i + 1 < argc) {
            diam_mm = strtod(argv[++i], NULL);
        } else if (strcmp(argv[i], "--csv") == 0 && i + 1 < argc) {
            csv_path = argv[++i];
        }
    }

    bool run_amp  = (strcmp(mode, "all") == 0 || strcmp(mode, "amp")  == 0);
    bool run_area = (strcmp(mode, "all") == 0 || strcmp(mode, "area") == 0);
    bool run_salt = (strcmp(mode, "all") == 0 || strcmp(mode, "salt") == 0);

    printf("==================================================================================\n");
    printf(" Лабораторная работа, п. 5–7: Зависимости Re, Ce от U/Ie, площади и концентрации\n");
    printf("==================================================================================\n");
    printf("Электроды: цилиндрические d = %.1f мм (М%.0f) | R = %.0f кОм | f0 = %.1f Гц, f_inf = %.1f Гц\n\n",
           diam_mm, diam_mm, r_ohm / 1000.0, f0_hz, finf_hz);

    E502_StandDevice dev;
    bool is_sim = false;
    if (Lab_ConnectDevice(&dev, serial, force_sim, &is_sim) != X502_ERR_OK) {
        return 1;
    }
    if (is_sim) E502_SimReset();

    SeriesRow rows[64];
    size_t row_count = 0;

    /* -------------------- П. 5: Зависимость Re, Ce от амплитуды и тока -------------------- */
    if (run_amp) {
        const double u_levels[] = { 0.2, 0.5, 1.0, 2.0, 3.0 };
        const double depth_fixed = 25.0; /* мм */
        const double salt_fixed  = 9.0;  /* г/л (физраствор ~0.9% NaCl) */
        const double area_fixed  = Lab_CalcCylinderAreaCm2(diam_mm, depth_fixed, true);

        printf("\n[П. 5] Зависимость Re, Ce от амплитуды напряжения и тока электрода (h=%.0f мм, S=%.2f см^2, C=%.1f г/л):\n",
               depth_fixed, area_fixed, salt_fixed);
        printf("  Uвх, В | Uвых(f0), мВ | Ie(f0), мкА |   Re, кОм |  Ce, мкФ | fc, Гц\n");
        printf("---------+--------------+-------------+-----------+----------+---------\n");

        for (size_t i = 0; i < sizeof(u_levels) / sizeof(u_levels[0]); i++) {
            double u = u_levels[i];
            /* Нелинейная модель электрода в имитаторе: с ростом напряжения Re снижается, Ce слегка растёт */
            Lab_SimCellModel mdl = {
                r_ohm,
                22000.0 / (1.0 + 0.18 * u),
                0.20e-6 * (1.0 + 0.10 * u),
                0.038,
                0.0008
            };
            char desc[128];
            snprintf(desc, sizeof(desc), "П. 5: Амплитуда Uвх = %.2f В (h=%.0f мм)", u, depth_fixed);

            Lab_FreqPoint lo, hi;
            Lab_ElectrodeParams ep;
            int32_t err = run_two_freq_point(&dev, is_sim, interactive, desc,
                                             f0_hz, finf_hz, u, r_ohm, &mdl, &lo, &hi, &ep);
            if (err != X502_ERR_OK) {
                fprintf(stderr, "Ошибка замера (п.5, U=%.2f В): %s\n", u, E502_StandErrorStr(err));
                continue;
            }
            printf("  %6.2f | %12.2f | %11.2f | %9.3f | %8.4f | %7.2f\n",
                   lo.u_in_amp_v, lo.u_out_amp_v * 1000.0, lo.current_amp_a * 1e6,
                   ep.re_ohm / 1000.0, ep.ce_farad * 1e6, ep.fc_hz);

            if (row_count < 64) {
                rows[row_count++] = (SeriesRow){
                    "P5_Amplitude", lo.u_in_amp_v, diam_mm, depth_fixed, area_fixed, salt_fixed,
                    lo.u_out_amp_v * 1000.0, lo.current_amp_a * 1e6,
                    lo.gain_k, hi.gain_k, ep.re_ohm / 1000.0, ep.ce_farad * 1e6, ep.fc_hz
                };
            }
        }
    }

    /* -------------------- П. 6: Зависимость Re, Ce от площади электродов -------------------- */
    if (run_area) {
        const double depths_mm[] = { 10.0, 20.0, 30.0, 40.0, 50.0 };
        const double u_fixed     = 1.0;  /* В */
        const double salt_fixed  = 9.0;  /* г/л */
        const double ref_area    = Lab_CalcCylinderAreaCm2(diam_mm, 25.0, true);

        printf("\n[П. 6] Зависимость Re, Ce от площади цилиндрических электродов (d=%.1f мм, Uвх=%.1f В, C=%.1f г/л):\n",
               diam_mm, u_fixed, salt_fixed);
        printf("  h, мм | S, см^2 | Uвых(f0), мВ | Ie(f0), мкА |   Re, кОм |  Ce, мкФ | fc, Гц\n");
        printf("--------+---------+--------------+-------------+-----------+----------+---------\n");

        for (size_t i = 0; i < sizeof(depths_mm) / sizeof(depths_mm[0]); i++) {
            double h = depths_mm[i];
            double area = Lab_CalcCylinderAreaCm2(diam_mm, h, true);
            double scale = area / ref_area;

            /* Физика электрода: Re ~ 1/S, Ce ~ S */
            Lab_SimCellModel mdl = {
                r_ohm,
                18000.0 / scale,
                0.22e-6 * scale,
                0.036,
                0.0010
            };
            char desc[128];
            snprintf(desc, sizeof(desc), "П. 6: Глубина h = %.0f мм (S = %.2f см^2)", h, area);

            Lab_FreqPoint lo, hi;
            Lab_ElectrodeParams ep;
            int32_t err = run_two_freq_point(&dev, is_sim, interactive, desc,
                                             f0_hz, finf_hz, u_fixed, r_ohm, &mdl, &lo, &hi, &ep);
            if (err != X502_ERR_OK) {
                fprintf(stderr, "Ошибка замера (п.6, h=%.0f мм): %s\n", h, E502_StandErrorStr(err));
                continue;
            }
            printf("  %5.1f | %7.2f | %12.2f | %11.2f | %9.3f | %8.4f | %7.2f\n",
                   h, area, lo.u_out_amp_v * 1000.0, lo.current_amp_a * 1e6,
                   ep.re_ohm / 1000.0, ep.ce_farad * 1e6, ep.fc_hz);

            if (row_count < 64) {
                rows[row_count++] = (SeriesRow){
                    "P6_Area", lo.u_in_amp_v, diam_mm, h, area, salt_fixed,
                    lo.u_out_amp_v * 1000.0, lo.current_amp_a * 1e6,
                    lo.gain_k, hi.gain_k, ep.re_ohm / 1000.0, ep.ce_farad * 1e6, ep.fc_hz
                };
            }
        }
    }

    /* -------------------- П. 7: Зависимость Re, Ce от концентрации соли -------------------- */
    if (run_salt) {
        const double salts_g_l[] = { 1.0, 5.0, 9.0, 20.0, 40.0 };
        const double u_fixed     = 1.0;
        const double depth_fixed = 25.0;
        const double area_fixed  = Lab_CalcCylinderAreaCm2(diam_mm, depth_fixed, true);

        printf("\n[П. 7] Зависимость Re, Ce от концентрации соли NaCl (h=%.0f мм, S=%.2f см^2, Uвх=%.1f В):\n",
               depth_fixed, area_fixed, u_fixed);
        printf("  NaCl, г/л | Uвых(f0), мВ | Ie(f0), мкА |   Re, кОм |  Ce, мкФ | fc, Гц\n");
        printf("------------+--------------+-------------+-----------+----------+---------\n");

        for (size_t i = 0; i < sizeof(salts_g_l) / sizeof(salts_g_l[0]); i++) {
            double c = salts_g_l[i];
            /* При росте концентрации электролита сопротивление Re снижается, ёмкость двойного слоя Ce растёт */
            double factor = pow(c / 9.0, 0.35);
            Lab_SimCellModel mdl = {
                r_ohm,
                18000.0 / factor,
                0.22e-6 * pow(c / 9.0, 0.25),
                0.032 + 0.005 * log10(c + 1.0),
                0.0010
            };
            char desc[128];
            snprintf(desc, sizeof(desc), "П. 7: Концентрация NaCl = %.1f г/л", c);

            Lab_FreqPoint lo, hi;
            Lab_ElectrodeParams ep;
            int32_t err = run_two_freq_point(&dev, is_sim, interactive, desc,
                                             f0_hz, finf_hz, u_fixed, r_ohm, &mdl, &lo, &hi, &ep);
            if (err != X502_ERR_OK) {
                fprintf(stderr, "Ошибка замера (п.7, C=%.1f г/л): %s\n", c, E502_StandErrorStr(err));
                continue;
            }
            printf("  %9.1f | %12.2f | %11.2f | %9.3f | %8.4f | %7.2f\n",
                   c, lo.u_out_amp_v * 1000.0, lo.current_amp_a * 1e6,
                   ep.re_ohm / 1000.0, ep.ce_farad * 1e6, ep.fc_hz);

            if (row_count < 64) {
                rows[row_count++] = (SeriesRow){
                    "P7_Concentration", lo.u_in_amp_v, diam_mm, depth_fixed, area_fixed, c,
                    lo.u_out_amp_v * 1000.0, lo.current_amp_a * 1e6,
                    lo.gain_k, hi.gain_k, ep.re_ohm / 1000.0, ep.ce_farad * 1e6, ep.fc_hz
                };
            }
        }
    }

    /* Сохранение сводной таблицы для Excel (п. 8 методички) */
    FILE *fp = fopen(csv_path, "w");
    if (fp != NULL) {
        fprintf(fp, "Series;Electrode_Type;Diam_mm;Depth_mm;Area_cm2;Salt_g_per_L;Uin_V;Uout_f0_mV;Current_uA;K0;Kinf;Re_kOhm;Ce_uF;Fc_Hz\n");
        for (size_t i = 0; i < row_count; i++) {
            fprintf(fp, "%s;M%.0f;%.2f;%.2f;%.4f;%.2f;%.4f;%.3f;%.3f;%.6f;%.6f;%.4f;%.5f;%.2f\n",
                    rows[i].series_name,
                    rows[i].diam_mm,
                    rows[i].diam_mm,
                    rows[i].depth_mm,
                    rows[i].area_cm2,
                    rows[i].salt_g_l,
                    rows[i].u_gen_v,
                    rows[i].u_cell_mv,
                    rows[i].current_ua,
                    rows[i].k0,
                    rows[i].k_inf,
                    rows[i].re_kohm,
                    rows[i].ce_uf,
                    rows[i].fc_hz);
        }
        fclose(fp);
        printf("\nСводная таблица серий (п. 5–7) сохранена в CSV (Excel): %s\n", csv_path);
    }

    E502_StandDisconnect(&dev);
    return 0;
}
