/**
 * @file ex01_quickstart_channels.c
 * @brief Пример 1: Базовая работа с обёрткой e502_ctrl.h (1..4 канала, частота, разрядность, блок, поток).
 *
 * Демонстрирует все требования задания преподавателя:
 *  1. Настройка от 1 до 4 каналов (CH0..CH3), частоты дискретизации (1000 Гц),
 *     разрядности АЦП (16 бит) и длины блока (256 кадров/канал) за один вызов E502_StandConfigureAcq().
 *  2. Считывание текущего напряжения по всем каналам (E502_StandReadVoltages) и по одному каналу.
 *  3. Блочное считывание (E502_StandReadBlock) с отображением размера блока (кадры, отсчёты, байты, с).
 *  4. Непрерывное потоковое считывание (E502_StandStreamRun) с обработкой каждого блока в callback.
 *
 * Запуск:
 *   ex01_quickstart_channels.exe                  (автовыбор: реальный E-502 или имитатор)
 *   ex01_quickstart_channels.exe --sim            (принудительно имитатор E502-SIM-0001)
 *   ex01_quickstart_channels.exe --serial <S/N>   (конкретный модуль по серийному номеру)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "e502_ctrl.h"
#include "lab_electrode.h"

typedef struct {
    uint32_t blocks_received;
    uint32_t max_blocks;
} StreamState;

/* Callback-функция, вызываемая для каждого считанного блока при непрерывном сборе */
static bool on_stream_block(const E502_StandDevice *dev,
                            const E502_BlockInfo *info,
                            const double *volts_interleaved,
                            void *user_data) {
    (void)dev;
    (void)volts_interleaved;
    StreamState *st = (StreamState*)user_data;
    st->blocks_received++;

    printf("  [Поток #%u] Блок: %u/%u кадров/кан | %u отсч. | %u байт | %.3f с | %u бит | %.1f Гц\n",
           st->blocks_received,
           info->frames_read, info->frames_requested,
           info->samples_read, info->raw_bytes,
           info->duration_sec, info->adc_bits, info->sample_rate_hz);
    printf("             Текущее U: ");
    for (uint32_t ch = 0; ch < info->ch_count; ch++) {
        printf("CH%u=%+7.4f В%s", ch, info->current_volts[ch],
               (ch + 1U < info->ch_count) ? " | " : "\n");
    }

    return (st->blocks_received < st->max_blocks);
}

int main(int argc, char **argv) {
    Lab_InitConsoleUtf8();

    const char *serial = NULL;
    bool force_sim = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--sim") == 0) {
            force_sim = true;
        } else if (strcmp(argv[i], "--serial") == 0 && i + 1 < argc) {
            serial = argv[++i];
        }
    }

    printf("========================================================================\n");
    printf(" Пример 1: 4 канала, текущее напряжение, размер блока и непрерывный сбор\n");
    printf("========================================================================\n\n");

    E502_StandDevice dev;
    bool is_sim = false;
    if (Lab_ConnectDevice(&dev, serial, force_sim, &is_sim) != X502_ERR_OK) {
        return 1;
    }

    /* В режиме имитатора зададим наглядные тестовые сигналы на CH0..CH3 */
    if (is_sim) {
        E502_SimReset();
        E502_SimSetPhySignal(0, E502_SIM_WAVE_SINE,     2.5, 50.0,  0.0, 0.005);
        E502_SimSetPhySignal(1, E502_SIM_WAVE_SQUARE,   1.8, 25.0,  0.2, 0.005);
        E502_SimSetPhySignal(2, E502_SIM_WAVE_TRIANGLE, 4.0, 10.0, -0.5, 0.005);
        E502_SimSetPhySignal(3, E502_SIM_WAVE_DC,       0.0,  0.0,  1.25, 0.002);
    }

    /* 1. Полная настройка сбора: 4 канала, 1000 Гц, 16 бит, длина блока 256 кадров */
    E502_AcqParams req;
    memset(&req, 0, sizeof(req));
    req.channel_count   = 4;
    req.phy_channels[0] = 0;
    req.phy_channels[1] = 1;
    req.phy_channels[2] = 2;
    req.phy_channels[3] = 3;
    req.mode            = X502_LCH_MODE_COMM;
    req.range           = X502_ADC_RANGE_10;      /* +/-10 В */
    req.avg             = 1;                      /* без аппаратного усреднения */
    req.sample_rate_hz  = 1000.0;                 /* 1000 Гц на каждый канал */
    req.acq_rate_hz     = 0.0;                    /* авто: 2 МГц */
    req.bit_depth       = E502_ADC_BIT_DEPTH;     /* 16 бит */
    req.block_length    = 256;                    /* 256 кадров на канал */

    int32_t err = E502_StandConfigureAcq(&dev, &req);
    if (err != X502_ERR_OK) {
        fprintf(stderr, "Ошибка E502_StandConfigureAcq: %s (%d)\n", E502_StandErrorStr(err), err);
        E502_StandDisconnect(&dev);
        return 1;
    }

    /* Считываем фактические аппаратные параметры */
    E502_AcqParams actual;
    E502_StandGetAcqParams(&dev, &actual);
    printf("\n[1] Фактические параметры сбора:\n");
    printf("    Каналов:           %u (физ. входы CH%u..CH%u)\n",
           actual.channel_count, actual.phy_channels[0], actual.phy_channels[actual.channel_count - 1]);
    printf("    Режим / Диапазон:  %s / %s\n",
           E502_StandModeStr(actual.mode), E502_StandRangeStr(actual.range));
    printf("    Частота на канал:  %.2f Гц (АЦП: %.1f кГц)\n",
           actual.sample_rate_hz, actual.acq_rate_hz / 1000.0);
    printf("    Разрядность АЦП:   %u бит (цена МЗР = %.6f мВ)\n",
           actual.bit_depth, actual.lsb_volts * 1000.0);
    printf("    Длина блока:       %u кадров/канал (%u отсчётов, %u байт сырых данных)\n",
           actual.block_length,
           actual.block_length * actual.channel_count,
           actual.block_length * actual.channel_count * 4U);

    /* 2. Измерение текущего напряжения */
    double u_now[4] = {0};
    uint32_t ch_read = 0;
    err = E502_StandReadVoltages(&dev, u_now, 4, &ch_read, 1000);
    if (err == X502_ERR_OK) {
        printf("\n[2] Текущее напряжение (асинхронный кадр E502_StandReadVoltages, каналов=%u):\n",
               ch_read);
        for (uint32_t ch = 0; ch < ch_read; ch++) {
            printf("    Канал CH%u: %+8.5f В\n", ch, u_now[ch]);
        }
    }

    /* 3. Однократное блочное считывание и отображение размера блока */
    double block_buf[256 * 4];
    E502_BlockInfo info;
    err = E502_StandReadBlock(&dev, block_buf, 256U * 4U, 256U, 2000, &info);
    if (err == X502_ERR_OK) {
        printf("\n[3] Блочное считывание (E502_StandReadBlock):\n");
        E502_StandPrintBlock(&dev, &info, block_buf, 3);
    }

    /* 4. Непрерывное считывание (5 блоков по 256 кадров через callback) */
    printf("\n[4] Непрерывное считывание (E502_StandStreamRun, 5 блоков по 256 кадров):\n");
    StreamState st = {0, 5};
    err = E502_StandStreamRun(&dev, 256U, 5U, 2000, on_stream_block, &st);
    if (err != X502_ERR_OK) {
        fprintf(stderr, "Ошибка потока: %s (%d)\n", E502_StandErrorStr(err), err);
    } else {
        printf("    Непрерывный сбор завершён. Принято блоков: %u, всего кадров за сеанс: %llu\n",
               st.blocks_received, (unsigned long long)dev.total_frames_read);
    }

    E502_StandDisconnect(&dev);
    return 0;
}
