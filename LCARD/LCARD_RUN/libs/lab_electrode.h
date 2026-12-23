/**
 * @file lab_electrode.h
 * @brief Вспомогательная библиотека измерений и расчётов для лабораторной работы
 *        «Исследование электродов I рода» (МГТУ им. Н.Э. Баумана, С.П. Скворцов).
 *
 * Реализует обработку сигналов, считанных с модуля L-Card E-502 через обёртку e502_ctrl.h:
 *  - подключение к реальному E-502 по USB или к встроенному имитатору (E502-SIM-0001);
 *  - разделение AC/DC составляющих: СКЗ шума (AC couple), напряжение смещения (DC couple) и дрейф;
 *  - расчёт амплитудного спектра и спектральной плотности мощности шума (ДПФ с окном Ханна);
 *  - синхронное квадратурное измерение амплитуд Uвых, Uвх, АЧХ |K(f)|, ФЧХ (град), задержки (мкс)
 *    и тока электрода Ie;
 *  - расчёт параметров эквивалентной схемы замещения электродов I рода: Re (Ом) и Ce (Ф);
 *  - вспомогательную физическую модель ячейки для демонстрации в режиме имитатора.
 *
 * Схема измерительного стенда (Рис. 1 методических указаний):
 *   Генератор XFG1 (Uвх) ---[ R = 33 кОм ]---+---[ Re || Ce ]---[ Rw ~ 0 ]--- GND
 *                       |                    |
 *                  Канал 2 (CH1)        Канал 1 (CH0)
 *                      Uвх                  Uвых
 */

#ifndef LAB_ELECTRODE_H
#define LAB_ELECTRODE_H

#include <stdint.h>
#include <stdbool.h>
#include "e502_ctrl.h"
#include "e502_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Токоограничивающий резистор R по схеме рис. 1 методических указаний, Ом */
#define LAB_DEFAULT_SERIES_R_OHM  33000.0

/** Логический/физический канал 1 (канал A осциллографа): напряжение на электродной ячейке Uвых */
#define LAB_CH_CELL               0U

/** Логический/физический канал 2 (канал B осциллографа): напряжение на выходе генератора Uвх */
#define LAB_CH_GEN                1U

/**
 * @brief Статистика шума и напряжения смещения электродной ячейки (п. 1 методички).
 */
typedef struct {
    double dc_offset_v;     /**< Напряжение смещения (DC-составляющая, режим DC couple), В */
    double ac_rms_v;        /**< СКЗ шума без постоянной составляющей (режим AC couple), В */
    double total_rms_v;     /**< Полное СКЗ сигнала (DC + AC), В */
    double min_v;           /**< Минимальное напряжение в блоке, В */
    double max_v;           /**< Максимальное напряжение в блоке, В */
    double peak_to_peak_v;  /**< Размах шума (Umax - Umin), В */
} Lab_NoiseStats;

/**
 * @brief Результат двухканального измерения АЧХ/ФЧХ на одной частоте (Таблица 1, п. 3–7 методички).
 */
typedef struct {
    double freq_hz;         /**< Частота гармонического сигнала генератора, Гц */
    double u_out_amp_v;     /**< Амплитуда напряжения на ячейке Uвых (канал 1), В */
    double u_in_amp_v;      /**< Амплитуда напряжения генератора Uвх (канал 2), В */
    double u_out_rms_v;     /**< СКЗ гармонической составляющей Uвых, В */
    double u_in_rms_v;      /**< СКЗ гармонической составляющей Uвх, В */
    double u_out_dc_v;      /**< Постоянное смещение на ячейке Uсм, В */
    double u_in_dc_v;       /**< Постоянное смещение на выходе генератора, В */
    double gain_k;          /**< Модуль коэффициента передачи (АЧХ): |K(f)| = Uвых / Uвх */
    double phase_deg;       /**< Сдвиг фазы (ФЧХ): phi(Uвых) - phi(Uвх), град (отрицательный при отставании) */
    double delay_us;        /**< Временная задержка выходного сигнала относительно входного, мкс */
    double current_amp_a;   /**< Амплитуда тока через электрод Ie = |Uвх - Uвых| / R, А */
    double current_rms_a;   /**< СКЗ тока через электрод Ie_rms, А */
} Lab_FreqPoint;

/**
 * @brief Параметры модели электродов I рода (Re || Ce), рассчитанные по методике п. 3.
 */
typedef struct {
    double re_ohm;          /**< Сопротивление переноса заряда / утечки Re, Ом */
    double ce_farad;        /**< Ёмкость двойного электрического слоя Ce, Ф */
    double fc_hz;           /**< Частота среза RC-цепи fc = 1 / (2*pi*(R||Re)*Ce), Гц */
    double k0;              /**< Коэффициент передачи на условно «нулевой» частоте f0 */
    double k_inf;           /**< Коэффициент передачи на условно «бесконечной» частоте f_inf */
    bool   valid;           /**< true, если расчёт корректен (0 < k_inf < k0 < 1) */
} Lab_ElectrodeParams;

/**
 * @brief Истинные параметры виртуальной электродной ячейки (используются только в режиме имитатора).
 */
typedef struct {
    double r_series_ohm;    /**< Токоограничивающий резистор R, Ом (33000 Ом) */
    double re_ohm;          /**< Истинное сопротивление ячейки Re, Ом */
    double ce_farad;        /**< Истинная ёмкость ячейки Ce, Ф */
    double dc_offset_v;     /**< Постоянный потенциал смещения электродов, В */
    double noise_amp_v;     /**< Амплитуда белого шума электродной ячейки, В */
} Lab_SimCellModel;

/* ============================================================================
 * Инициализация консоли и подключение к L-Card E-502
 * ============================================================================ */

/**
 * @brief Настраивает кодировку UTF-8 в консоли Windows для корректного вывода кириллицы.
 */
void Lab_InitConsoleUtf8(void);

/**
 * @brief Подключает модуль L-Card E-502 по заданному серийному номеру или автоматически.
 *
 * Поведение при serial_arg == NULL:
 *  - сканирует USB-шину; если найден реальный E-502 — подключается к первому реальному модулю;
 *  - если реального модуля нет — подключается к встроенному имитатору "E502-SIM-0001".
 *
 * @param[out] dev         Контекст устройства (будет инициализирован через E502_StandInitStruct).
 * @param[in]  serial_arg  Явный серийный номер (например, "E502-SIM-0001") или NULL для автовыбора.
 * @param[in]  force_sim   Если true и serial_arg == NULL — принудительно открыть "E502-SIM-0001".
 * @param[out] out_is_sim  Если не NULL, получает true при работе с имитатором и false при реальном E-502.
 * @return X502_ERR_OK (0) при успехе, иначе отрицательный код ошибки.
 */
int32_t Lab_ConnectDevice(E502_StandDevice *dev, const char *serial_arg,
                          bool force_sim, bool *out_is_sim);

/* ============================================================================
 * П. 1–2 методички: шум, смещение, дрейф и спектр шума
 * ============================================================================ */

/**
 * @brief Вычисляет напряжение смещения (DC), СКЗ шума (AC) и размах сигнала.
 */
bool Lab_ComputeNoiseStats(const double *samples, uint32_t count, Lab_NoiseStats *out);

/**
 * @brief Оценивает линейный дрейф напряжения смещения по методу наименьших квадратов.
 *
 * @param[in]  times_sec          Временные метки замеров, с.
 * @param[in]  dc_volts           Измеренные значения смещения, В.
 * @param[in]  count              Количество точек (>= 2).
 * @param[out] out_slope_v_per_s  Скорость дрейфа, В/с.
 * @param[out] out_total_delta_v  Изменение напряжения между последним и первым замером, В.
 * @return true при успешном расчёте.
 */
bool Lab_ComputeLinearDrift(const double *times_sec, const double *dc_volts, uint32_t count,
                            double *out_slope_v_per_s, double *out_total_delta_v);

/**
 * @brief Рассчитывает односторонний амплитудный спектр и СПМ шума (ДПФ с окном Ханна).
 *
 * @param[in]  samples        Массив отсчётов канала в Вольтах длиной count.
 * @param[in]  count          Количество отсчётов (>= 8).
 * @param[in]  sample_rate_hz Частота дискретизации канала, Гц.
 * @param[out] out_freqs_hz   Частоты спектральных бинов (Гц), размер >= max_bins.
 * @param[out] out_amp_v      Амплитудный спектр (СКЗ в бине, В), размер >= max_bins.
 * @param[out] out_psd_v2_hz  Спектральная плотность мощности (В^2/Гц), размер >= max_bins (может быть NULL).
 * @param[in]  max_bins       Максимальное число заполняемых бинов (до count/2 + 1).
 * @return Фактическое число вычисленных спектральных бинов (0 при ошибке).
 */
uint32_t Lab_ComputeSpectrum(const double *samples, uint32_t count, double sample_rate_hz,
                             double *out_freqs_hz, double *out_amp_v, double *out_psd_v2_hz,
                             uint32_t max_bins);

/**
 * @brief Печатает в консоль компактный псевдографический (ASCII) спектр шума.
 */
void Lab_PrintAsciiSpectrum(const double *freqs_hz, const double *amp_v,
                            uint32_t bin_count, double max_freq_hz, uint32_t rows);

/* ============================================================================
 * П. 3–7 методички: синхронное измерение АЧХ/ФЧХ и расчёт Re, Ce
 * ============================================================================ */

/**
 * @brief Измеряет амплитуды Uвых и Uвх, АЧХ |K(f)|, ФЧХ, задержку и ток электрода на частоте freq_hz.
 *
 * Выполняет квадратурное синхронное детектирование (с вычитанием DC-смещения и окном Ханна),
 * устойчивое к постоянному потенциалу поляризации электродов и широкополосному шуму.
 * Автоматически компенсирует межканальную задержку мультиплексора АЦП E-502 (1 / acq_rate_hz).
 */
bool Lab_AnalyzeTwoChannelSine(const double *u_out, const double *u_in, uint32_t frames,
                               double sample_rate_hz, double acq_rate_hz,
                               double freq_hz, double r_series_ohm,
                               Lab_FreqPoint *out);

/**
 * @brief Рассчитывает сопротивление Re и ёмкость Ce электродов по двум частотам (п. 3 методички).
 *
 * Формулы из схемы рис. 1 (делитель R и параллельная ячейка Re || Ce, Rw ~ 0):
 *   Re = R * K0 / (1 - K0)
 *   Ce = (1 / (2 * pi * f_inf * R)) * sqrt(1 / K_inf^2 - 1 / K0^2)
 */
bool Lab_CalcReCe(double r_series_ohm, double k0, double f_inf_hz, double k_inf,
                  Lab_ElectrodeParams *out);

/**
 * @brief Вычисляет площадь поверхности цилиндрического электрода, см^2 (п. 6 методички).
 *
 * @param diameter_mm  Диаметр электрода, мм.
 * @param depth_mm     Глубина погружения в электролит, мм.
 * @param include_tip  Если true — учитывается площадь торца (pi*d^2/4) помимо боковой поверхности (pi*d*h).
 * @return Площадь поверхности в см^2 (или 0.0 при некорректных параметрах).
 */
double Lab_CalcCylinderAreaCm2(double diameter_mm, double depth_mm, bool include_tip);

/**
 * @brief Выполняет один двухканальный замер блока АЦП и извлекает точку АЧХ/ФЧХ на заданной частоте.
 *
 * В режиме имитатора (sim_model != NULL) предварительно настраивает физические входы CH0 и CH1
 * в соответствии с точной передаточной характеристикой цепи R + (Re || Ce).
 */
int32_t Lab_MeasureFreqPoint(E502_StandDevice *dev, double freq_hz, double gen_amp_v,
                             double r_series_ohm, uint32_t block_frames,
                             const Lab_SimCellModel *sim_model,
                             Lab_FreqPoint *out_pt, E502_BlockInfo *out_block_info);

/**
 * @brief Настраивает каналы имитатора E502-SIM (CH0=Uвых, CH1=Uвх) по физической модели ячейки.
 */
void Lab_SimApplyElectrodeCell(const Lab_SimCellModel *model, double freq_hz, double gen_amp_v);

#ifdef __cplusplus
}
#endif

#endif /* LAB_ELECTRODE_H */
