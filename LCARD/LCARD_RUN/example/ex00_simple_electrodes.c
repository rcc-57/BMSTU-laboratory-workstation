/**
 * @file ex00_simple_electrodes.c
 * @brief Простой пример измерений для лабораторной «Исследование электродов I рода».
 *
 * Показывает, как с помощью lcard_simple.h (без структур и указателей) выполнить
 * основные шаги методички С.П. Скворцова:
 *   - шаг 1: измерение шума (СКЗ) и напряжения смещения (DC) электродной ячейки;
 *   - шаг 2: двухчастотное измерение сопротивления Re и ёмкости Ce (f0 и f_inf);
 *   - шаг 3: снятие таблицы АЧХ |K(f)|, задержки (мкс) и ФЧХ (град);
 *   - шаг 4: расчёт площади цилиндрического электрода М6.
 *
 * Схема (Рис. 1 методички): CH0 = Uвых (ячейка), CH1 = Uвх (генератор), R = 33 кОм.
 */

#include <stdio.h>
#include "lcard_simple.h"

int main(void) {
    /* Параметры схемы по методичке */
    double R_ohm = 33000.0; /* токоограничивающий резистор R = 33 кОм */

    /* 1. Подключаемся к прибору (или к учебному имитатору, если прибор не подключён) */
    if (!lcard_connect()) {
        printf("Ошибка подключения: %s\n", lcard_last_error());
        return 1;
    }

    /* 2. Настраиваем 2 канала (CH0 = ячейка, CH1 = генератор), 10 кГц, +/-2 В, блок 5000 точек */
    if (!lcard_setup(2, 10000.0, 2.0, 5000)) {
        printf("Ошибка настройки: %s\n", lcard_last_error());
        lcard_disconnect();
        return 1;
    }

    /* --- ШАГ 1: Шум и напряжение смещения (генератор выключен) --- */
    /* В режиме имитатора моделируем ячейку Re=18 кОм, Ce=0.22 мкФ, Uсм=42 мВ, шум=2 мВ */
    lcard_sim_set_electrode(R_ohm, 18000.0, 0.22, 0.042, 0.002, 0.0, 0.0);
    lcard_read_block();

    printf("\n=== Шаг 1. Шум и смещение электродной ячейки (CH0) ===\n");
    printf("  Напряжение смещения (DC): %+.2f мВ\n", lcard_get_average(0) * 1000.0);
    printf("  СКЗ шума (AC RMS):         %.2f мВ\n", lcard_get_rms(0) * 1000.0);

    /* --- ШАГ 2: Расчёт Re и Ce на двух частотах (f0 = 2 Гц, f_inf = 500 Гц) --- */
    printf("\n=== Шаг 2. Расчёт Re и Ce по двум частотам ===\n");

    lcard_sim_set_electrode(R_ohm, 18000.0, 0.22, 0.042, 0.002, 2.0, 1.0);
    lcard_measure_afc_pfc(2.0, R_ohm);
    double k0 = lcard_result_gain();
    printf("  Частота f0    =   2 Гц -> Uвых = %.1f мВ, Uвх = %.1f мВ, K0    = %.4f\n",
           lcard_result_u_out() * 1000.0, lcard_result_u_in() * 1000.0, k0);

    lcard_sim_set_electrode(R_ohm, 18000.0, 0.22, 0.042, 0.002, 500.0, 1.0);
    lcard_measure_afc_pfc(500.0, R_ohm);
    double k_inf = lcard_result_gain();
    printf("  Частота f_inf = 500 Гц -> Uвых = %.1f мВ, Uвх = %.1f мВ, K_inf = %.4f\n",
           lcard_result_u_out() * 1000.0, lcard_result_u_in() * 1000.0, k_inf);

    double re_ohm = lcard_calc_re_ohm(R_ohm, k0);
    double ce_uf  = lcard_calc_ce_uf(R_ohm, k0, 500.0, k_inf);
    printf("  => Re = %.1f Ом (%.2f кОм)\n", re_ohm, re_ohm / 1000.0);
    printf("  => Ce = %.4f мкФ\n", ce_uf);

    /* --- ШАГ 3: Таблица АЧХ и ФЧХ (Таблица 1 методички) --- */
    printf("\n=== Шаг 3. Таблица АЧХ и ФЧХ ===\n");
    printf("  Частота, Гц | Uвых, мВ | Uвх, мВ | АЧХ |K| | Задержка, мкс | ФЧХ, град | Ток, мА\n");
    printf("  ------------+----------+---------+---------+---------------+-----------+--------\n");

    double freqs[] = {5.0, 20.0, 50.0, 100.0, 200.0, 500.0};
    for (int i = 0; i < 6; i++) {
        double f = freqs[i];
        lcard_sim_set_electrode(R_ohm, 18000.0, 0.22, 0.042, 0.002, f, 1.0);
        if (lcard_measure_afc_pfc(f, R_ohm)) {
            printf("  %11.1f | %8.2f | %7.2f | %7.4f | %13.1f | %9.2f | %7.4f\n",
                   f,
                   lcard_result_u_out() * 1000.0,
                   lcard_result_u_in() * 1000.0,
                   lcard_result_gain(),
                   lcard_result_delay_us(),
                   lcard_result_phase_deg(),
                   lcard_result_current_ma());
        }
    }

    /* --- ШАГ 4: Площадь цилиндрического электрода М6 (d = 6 мм, глубина 20 мм) --- */
    double area = lcard_calc_cylinder_area_cm2(6.0, 20.0);
    printf("\n=== Шаг 4. Площадь электрода М6 (d=6 мм, h=20 мм) ===\n");
    printf("  S = %.3f см^2\n", area);

    lcard_disconnect();
    return 0;
}
