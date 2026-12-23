/**
 * @file ex00_simple_start.c
 * @brief САМЫЙ ПРОСТОЙ пример работы с L-Card E-502 (для начинающих и не-программистов).
 *
 * Показывает все пункты задания преподавателя в максимально простом виде:
 *   1. Подключение без переменных dev и serial — просто lcard_connect().
 *   2. Настройка 4 каналов (CH0..CH3), частоты 1000 Гц, разрядности 16 бит и блока 256 точек.
 *   3. Считывание текущего напряжения с каждого канала.
 *   4. Считывание одного блока и отображение его размера (точки, отсчёты, байты, секунды).
 *   5. Непрерывное считывание в обычном цикле for (без сложных callback-функций).
 *   6. Сохранение считанного блока в файл CSV для Excel.
 */

#include <stdio.h>
#include "lcard_simple.h"

int main(void) {
    /* 1. Подключаемся к прибору (сам найдёт E-502 по USB или включит учебный имитатор) */
    if (!lcard_connect()) {
        printf("Ошибка подключения: %s\n", lcard_last_error());
        return 1;
    }

    /* 2. Настраиваем: 4 канала (CH0..CH3), 1000 Гц, диапазон +/-10 В, блок 256 точек */
    if (!lcard_setup(4, 1000.0, 10.0, 256)) {
        printf("Ошибка настройки: %s\n", lcard_last_error());
        lcard_disconnect();
        return 1;
    }

    printf("\n=== 1. Текущее напряжение по всем 4 каналам ===\n");
    for (int ch = 0; ch < 4; ch++) {
        double u = lcard_read_voltage(ch);
        printf("  Канал CH%d: %+8.4f В\n", ch, u);
    }

    printf("\n=== 2. Считывание одного блока и отображение его размера ===\n");
    if (lcard_read_block()) {
        /* Печатаем подробную сводку: каналы, частота, 16 бит, длина, байты, длительность */
        lcard_print_block_info();

        /* Можно также получить любую отдельную точку или характеристику простым вызовом: */
        printf("  Первые 3 точки канала CH0: %.4f В, %.4f В, %.4f В\n",
               lcard_get_sample(0, 0),
               lcard_get_sample(0, 1),
               lcard_get_sample(0, 2));
        printf("  Канал CH0: мин = %+.4f В, макс = %+.4f В, СКЗ = %.4f В\n",
               lcard_get_min(0), lcard_get_max(0), lcard_get_rms(0));

        /* Сохранение последнего блока в Excel (CSV) одной строчкой: */
        if (lcard_save_block_csv("simple_block.csv")) {
            printf("  Блок сохранён в файл simple_block.csv (открывается в Excel)\n");
        }
    }

    printf("\n=== 3. Непрерывное считывание (5 блоков подряд в обычном цикле) ===\n");
    if (lcard_stream_start()) {
        for (int block = 1; block <= 5; block++) {
            if (!lcard_stream_next_block()) {
                printf("Ошибка чтения потока: %s\n", lcard_last_error());
                break;
            }
            printf("  Блок #%d (%d точек/кан, %d байт, %.3f с, %d бит): "
                   "CH0=%+.3f В | CH1=%+.3f В | CH2=%+.3f В | CH3=%+.3f В\n",
                   block,
                   lcard_block_size(),
                   lcard_block_bytes(),
                   lcard_block_duration(),
                   lcard_bit_depth(),
                   lcard_get_last_voltage(0),
                   lcard_get_last_voltage(1),
                   lcard_get_last_voltage(2),
                   lcard_get_last_voltage(3));
        }
        lcard_stream_stop();
    }

    /* 4. Отключаемся от прибора */
    lcard_disconnect();
    return 0;
}
