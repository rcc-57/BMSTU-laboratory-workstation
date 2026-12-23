#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <assert.h>
#include "e502_ctrl.h"
#include "e502_sim.h"

static void test_lifecycle_and_leaks(void) {
    E502_SimReset();
    E502_StandDevice dev;
    E502_StandInitStruct(&dev);

    /* 1. Сбой при открытии USB не должен оставлять утечек дескриптора */
    E502_SimInjectFault(X502_ERR_DEVICE_NOT_FOUND, X502_ERR_OK);
    int err = E502_StandConnectUSB(&dev, "E502-SIM-0001");
    assert(err == X502_ERR_DEVICE_NOT_FOUND);
    assert(dev.last_error == X502_ERR_DEVICE_NOT_FOUND);
    assert(!dev.is_connected && dev.hnd == NULL);

    E502_SimStats st;
    E502_SimGetStats(&st);
    assert(st.active_handles == 0 && st.open_connections == 0);

    /* 2. Частичный сбой: успешный OpenUsb, но ошибка в X502_Configure */
    E502_SimInjectFault(X502_ERR_OK, X502_ERR_FPGA_REG_WRITE);
    err = E502_StandConnectUSB(&dev, "E502-SIM-0001");
    assert(err == X502_ERR_FPGA_REG_WRITE);
    assert(dev.last_error == X502_ERR_FPGA_REG_WRITE);
    assert(!dev.is_connected && dev.hnd == NULL);
    E502_SimGetStats(&st);
    assert(st.active_handles == 0 && st.open_connections == 0);

    /* 3. Повторный Connect без предварительного Disconnect не должен давать утечку */
    E502_SimInjectFault(X502_ERR_OK, X502_ERR_OK);
    assert(E502_StandConnectUSB(&dev, "E502-SIM-0001") == X502_ERR_OK);
    E502_SimGetStats(&st);
    assert(st.active_handles == 1 && st.open_connections == 1);

    assert(E502_StandConnectUSB(&dev, "E502-SIM-0002") == X502_ERR_OK);
    E502_SimGetStats(&st);
    assert(st.active_handles == 1 && st.open_connections == 1);
    assert(strcmp(dev.dev_info.serial, "E502-SIM-0002") == 0);

    uint32_t ip = (127U << 24) | 1U;
    assert(E502_StandConnectIP(&dev, ip, 500) == X502_ERR_OK);
    E502_SimGetStats(&st);
    assert(st.active_handles == 1 && st.open_connections == 1);

    E502_StandDisconnect(&dev);
    E502_SimGetStats(&st);
    assert(st.active_handles == 0 && st.open_connections == 0);
    printf("[PASS] test_lifecycle_and_leaks\n");
}

static void test_bounds_and_error_integrity(void) {
    E502_SimReset();
    E502_StandDevice dev;
    E502_StandInitStruct(&dev);

    /* Вызовы в состоянии offline обязаны выставлять dev.last_error = X502_ERR_DEVICE_NOT_OPENED */
    double volts[STAND_MAX_CHANNELS];
    assert(E502_StandSetChannelCount(&dev, 2) == X502_ERR_DEVICE_NOT_OPENED);
    assert(dev.last_error == X502_ERR_DEVICE_NOT_OPENED);
    assert(E502_StandReadAdcFrame(&dev, volts, 100) == X502_ERR_DEVICE_NOT_OPENED);
    assert(dev.last_error == X502_ERR_DEVICE_NOT_OPENED);
    assert(E502_StandWriteDac(&dev, X502_DAC_CH1, 1.0) == X502_ERR_DEVICE_NOT_OPENED);
    assert(dev.last_error == X502_ERR_DEVICE_NOT_OPENED);

    assert(E502_StandConnectUSB(&dev, "E502-SIM-0001") == X502_ERR_OK);

    /* Границы количества логических каналов (1..32) */
    assert(E502_StandSetChannelCount(&dev, 0) == X502_ERR_INVALID_LTABLE_SIZE);
    assert(E502_StandSetChannelCount(&dev, 33) == X502_ERR_INVALID_LTABLE_SIZE);
    assert(E502_StandSetChannelCount(&dev, 4) == X502_ERR_OK);

    /* Границы индекса lch и физических каналов (DIFF: 0..15, COMM: 0..31, avg: 0..128) */
    assert(E502_StandConfigChannel(&dev, 4, 0, X502_LCH_MODE_COMM, X502_ADC_RANGE_10, 0) == X502_ERR_INVALID_LCH_NUMBER);
    assert(E502_StandConfigChannel(&dev, 0, 16, X502_LCH_MODE_DIFF, X502_ADC_RANGE_10, 0) == X502_ERR_INVALID_LCH_PHY_NUMBER);
    assert(E502_StandConfigChannel(&dev, 0, 32, X502_LCH_MODE_COMM, X502_ADC_RANGE_10, 0) == X502_ERR_INVALID_LCH_PHY_NUMBER);
    assert(E502_StandConfigChannel(&dev, 0, 0, X502_LCH_MODE_COMM, X502_ADC_RANGE_10, 129) == X502_ERR_INVALID_LCH_AVG_SIZE);

    /* Границы маски подтяжек E-502 (0x01/0x02 только для L-502 должны отклоняться) */
    assert(E502_StandSetPullups(&dev, X502_PULLUPS_DI_H) == X502_ERR_INVALID_OP_FOR_IFACE);
    assert(E502_StandSetPullups(&dev, X502_PULLUPS_DI_L) == X502_ERR_INVALID_OP_FOR_IFACE);
    assert(E502_StandSetPullups(&dev, 0x40U) == X502_ERR_INVALID_OP_FOR_IFACE);
    assert(E502_StandSetPullups(&dev, X502_PULLUPS_DI_SYN1 | X502_PULLDOWN_CONV_IN) == X502_ERR_OK);

    /* Границы ЦАП (неверный канал vs напряжение вне -5.0..+5.0 В, запрет NaN/Inf) */
    assert(E502_StandWriteDac(&dev, 2, 1.0) == X502_ERR_INVALID_DAC_CHANNEL);
    assert(E502_StandWriteDac(&dev, X502_DAC_CH1, 5.001) == E502_STAND_ERR_DAC_RANGE);
    assert(E502_StandWriteDac(&dev, X502_DAC_CH1, -5.001) == E502_STAND_ERR_DAC_RANGE);
    assert(E502_StandWriteDac(&dev, X502_DAC_CH1, NAN) == E502_STAND_ERR_DAC_RANGE);
    assert(E502_StandWriteDac(&dev, X502_DAC_CH1, INFINITY) == E502_STAND_ERR_DAC_RANGE);

    /* Защита от OOB при прямом повреждении dev.lch_count */
    dev.lch_count = 64;
    assert(E502_StandApplyConfig(&dev) == X502_ERR_INVALID_LTABLE_SIZE);
    assert(E502_StandReadAdcFrame(&dev, volts, 100) == X502_ERR_INVALID_LTABLE_SIZE);
    dev.lch_count = 4;

    E502_StandDisconnect(&dev);
    printf("[PASS] test_bounds_and_error_integrity\n");
}

static void test_synthetic_signals_and_dsp(void) {
    E502_SimReset();
    E502_StandDevice dev;
    E502_StandInitStruct(&dev);
    assert(E502_StandConnectUSB(&dev, "E502-SIM-0001") == X502_ERR_OK);
    assert(E502_StandSetChannelCount(&dev, 6) == X502_ERR_OK);

    /* Настраиваем искусственные сигналы без шума для точной проверки:
       Phy 0: Синус A=4.0В, F=250Гц (период 4 мс)
       Phy 1: Постоянное +3.5В (для DIFF +)
       Phy 17: Постоянное +1.2В (для DIFF - канала 1 -> ожидаем +2.3В)
       Phy 2: Постоянное +2.5В, но на LCH2 диапазон +/-0.5В (ожидаем насыщение +0.5В)
       Phy 4: Loopback с ЦАП1
       Phy 5: Loopback с ЦАП2 */
    E502_SimSetPhySignal(0,  E502_SIM_WAVE_SINE, 4.0, 250.0, 0.0, 0.0);
    E502_SimSetPhySignal(1,  E502_SIM_WAVE_DC,   0.0,   0.0, 3.5, 0.0);
    E502_SimSetPhySignal(17, E502_SIM_WAVE_DC,   0.0,   0.0, 1.2, 0.0);
    E502_SimSetPhySignal(2,  E502_SIM_WAVE_DC,   0.0,   0.0, 2.5, 0.0);
    E502_SimSetPhySignal(4,  E502_SIM_WAVE_DAC1_LP, 1.0, 0.0, 0.0, 0.0);
    E502_SimSetPhySignal(5,  E502_SIM_WAVE_DAC2_LP, 1.0, 0.0, 0.0, 0.0);

    assert(E502_StandConfigChannel(&dev, 0, 0, X502_LCH_MODE_COMM, X502_ADC_RANGE_10, 1) == X502_ERR_OK);
    assert(E502_StandConfigChannel(&dev, 1, 1, X502_LCH_MODE_DIFF, X502_ADC_RANGE_10, 1) == X502_ERR_OK);
    assert(E502_StandConfigChannel(&dev, 2, 2, X502_LCH_MODE_COMM, X502_ADC_RANGE_05, 1) == X502_ERR_OK);
    assert(E502_StandConfigChannel(&dev, 3, 0, X502_LCH_MODE_ZERO, X502_ADC_RANGE_10, 1) == X502_ERR_OK);
    assert(E502_StandConfigChannel(&dev, 4, 4, X502_LCH_MODE_COMM, X502_ADC_RANGE_5,  1) == X502_ERR_OK);
    assert(E502_StandConfigChannel(&dev, 5, 5, X502_LCH_MODE_COMM, X502_ADC_RANGE_5,  1) == X502_ERR_OK);

    assert(E502_StandWriteDac(&dev, X502_DAC_CH1,  3.25) == X502_ERR_OK);
    assert(E502_StandWriteDac(&dev, X502_DAC_CH2, -4.10) == X502_ERR_OK);

    double v[STAND_MAX_CHANNELS] = {0};
    /* Кадр 0 (t = 0.000 с): sin(0) = 0.0 В */
    assert(E502_StandReadAdcFrame(&dev, v, 500) == X502_ERR_OK);
    assert(fabs(v[0] - 0.0) < 0.01);
    assert(fabs(v[1] - 2.3) < 0.001);   /* DIFF: 3.5 - 1.2 = 2.3 В */
    assert(fabs(v[2] - 0.5) < 0.001);   /* Насыщение диапазона +/-0.5 В */
    assert(fabs(v[3]) < 0.001);         /* Режим ZERO ~ 0.0 В */
    assert(fabs(v[4] - 3.25) < 0.001);  /* Петля ЦАП1 -> АЦП */
    assert(fabs(v[5] + 4.10) < 0.001);  /* Петля ЦАП2 -> АЦП */

    /* Кадр 1 (t = 0.001 с = T/4 для 250 Гц): sin(pi/2) = +4.0 В */
    assert(E502_StandReadAdcFrame(&dev, v, 500) == X502_ERR_OK);
    assert(fabs(v[0] - 4.0) < 0.05);

    /* Кадр 2 (t = 0.002 с = T/2): sin(pi) = 0.0 В */
    assert(E502_StandReadAdcFrame(&dev, v, 500) == X502_ERR_OK);
    assert(fabs(v[0] - 0.0) < 0.05);

    /* Кадр 3 (t = 0.003 с = 3T/4): sin(3pi/2) = -4.0 В */
    assert(E502_StandReadAdcFrame(&dev, v, 500) == X502_ERR_OK);
    assert(fabs(v[0] + 4.0) < 0.05);

    /* Проверка аппаратного усреднения (avg=1 vs avg=128) и авто-подстройки f_acq под делитель */
    E502_SimSetPhySignal(6, E502_SIM_WAVE_DC, 0.0, 0.0, 1.5, 0.40);
    assert(E502_StandConfigChannel(&dev, 0, 6, X502_LCH_MODE_COMM, X502_ADC_RANGE_10, 1) == X502_ERR_OK);
    assert(E502_StandConfigChannel(&dev, 1, 6, X502_LCH_MODE_COMM, X502_ADC_RANGE_10, 128) == X502_ERR_OK);
    assert(E502_StandApplyConfig(&dev) == X502_ERR_OK);
    assert(dev.adc_freq_acq <= 2000000.0 / 128.0 + 1.0);

    double err_no_avg = 0.0, err_avg128 = 0.0;
    for (int k = 0; k < 50; k++) {
        assert(E502_StandReadAdcFrame(&dev, v, 500) == X502_ERR_OK);
        err_no_avg += (v[0] - 1.5) * (v[0] - 1.5);
        err_avg128 += (v[1] - 1.5) * (v[1] - 1.5);
    }
    assert(err_avg128 < err_no_avg * 0.1); /* Дисперсия шума с avg=128 на порядок ниже */

    E502_StandDisconnect(&dev);
    printf("[PASS] test_synthetic_signals_and_dsp (RMS error avg=1: %.4f V, avg=128: %.4f V)\n",
           sqrt(err_no_avg / 50.0), sqrt(err_avg128 / 50.0));
}

static void test_adc_frequency_control(void) {
    E502_SimReset();
    E502_StandDevice dev;
    E502_StandInitStruct(&dev);

    /* Ошибка при вызове без подключения */
    assert(E502_StandSetAdcFreq(&dev, 2000000.0, 500.0) == X502_ERR_DEVICE_NOT_OPENED);
    assert(dev.last_error == X502_ERR_DEVICE_NOT_OPENED);

    assert(E502_StandConnectUSB(&dev, "E502-SIM-0001") == X502_ERR_OK);

    /* Проверка некорректных значений частоты */
    assert(E502_StandSetAdcFreq(&dev, 0.0, 1000.0) == X502_ERR_INVALID_ADC_FREQ_DIV);
    assert(E502_StandSetAdcFreq(&dev, 2000000.0, -50.0) == X502_ERR_INVALID_ADC_FREQ_DIV);
    assert(E502_StandSetAdcFreq(&dev, 2000000.0, NAN) == X502_ERR_INVALID_ADC_FREQ_DIV);
    assert(E502_StandSetAdcFreq(&dev, INFINITY, 1000.0) == X502_ERR_INVALID_ADC_FREQ_DIV);

    /* Устанавливаем f_frame = 2000 Гц (шаг 0.5 мс) на синусоиде 250 Гц, A = 4.0 В */
    E502_SimSetPhySignal(0, E502_SIM_WAVE_SINE, 4.0, 250.0, 0.0, 0.0);
    assert(E502_StandSetAdcFreq(&dev, 2000000.0, 2000.0) == X502_ERR_OK);
    assert(dev.config_dirty == true);
    assert(fabs(dev.adc_freq_frame - 2000.0) < 0.1);
    assert(E502_StandApplyConfig(&dev) == X502_ERR_OK);
    assert(dev.config_dirty == false);

    double v = 0.0;
    /* Кадр 0: t = 0.0000 с -> sin(0) = 0 */
    assert(E502_StandReadAdcFrame(&dev, &v, 500) == X502_ERR_OK);
    assert(fabs(v - 0.0) < 0.01);
    /* Кадр 1: t = 0.0005 с = T/8 -> 4.0 * sin(pi/4) = 2.8284 В */
    assert(E502_StandReadAdcFrame(&dev, &v, 500) == X502_ERR_OK);
    assert(fabs(v - 4.0 * sin(3.14159265358979323846 / 4.0)) < 0.05);

    /* Низкая частота кадров (0.5 Гц < 2 МГц / INTERFRAME_DELAY_MAX): ApplyConfig снижает f_acq */
    assert(E502_StandSetAdcFreq(&dev, 2000000.0, 0.5) == X502_ERR_OK);
    assert(E502_StandApplyConfig(&dev) == X502_ERR_OK);
    assert(fabs(dev.adc_freq_frame - 0.5) < 0.05);

    E502_StandDisconnect(&dev);
    printf("[PASS] test_adc_frequency_control\n");
}

static void test_streaming_pipeline(void) {
    E502_SimReset();
    E502_StandDevice dev;
    E502_StandInitStruct(&dev);

    uint32_t raw[64];
    double volts[64];
    uint32_t out_vals = 0;

    assert(E502_StandStreamStart(&dev) == X502_ERR_DEVICE_NOT_OPENED);
    assert(E502_StandConnectUSB(&dev, "E502-SIM-0001") == X502_ERR_OK);
    assert(E502_StandSetChannelCount(&dev, 2) == X502_ERR_OK);
    assert(E502_StandConfigChannel(&dev, 0, 0, X502_LCH_MODE_COMM, X502_ADC_RANGE_10, 1) == X502_ERR_OK);
    assert(E502_StandConfigChannel(&dev, 1, 1, X502_LCH_MODE_COMM, X502_ADC_RANGE_10, 1) == X502_ERR_OK);

    E502_SimSetPhySignal(0, E502_SIM_WAVE_SINE, 4.0, 250.0, 0.0, 0.0);
    E502_SimSetPhySignal(1, E502_SIM_WAVE_DC,   0.0,   0.0, 2.5, 0.0);
    assert(E502_StandSetAdcFreq(&dev, 2000000.0, 1000.0) == X502_ERR_OK);

    assert(E502_StandStreamStart(&dev) == X502_ERR_OK);
    assert(dev.stream_running == true);
    assert(E502_StandStreamRead(&dev, raw, volts, 8, 50, &out_vals) == X502_ERR_OK);
    assert(out_vals == 8);
    /* Кадр 0: CH0=0.0, CH1=2.5; Кадр 1 (t=1ms): CH0=4.0, CH1=2.5 */
    assert(fabs(volts[0] - 0.0) < 0.01);
    assert(fabs(volts[1] - 2.5) < 0.01);
    assert(fabs(volts[2] - 4.0) < 0.05);
    assert(fabs(volts[3] - 2.5) < 0.01);

    /* Проверка перехода из активного потока в одиночное чтение (требует StreamsDisable) */
    double single_frame[2] = {0};
    assert(E502_StandReadAdcFrame(&dev, single_frame, 100) == X502_ERR_OK);
    assert(dev.stream_running == false);

    assert(E502_StandStreamStart(&dev) == X502_ERR_OK);
    assert(E502_StandStreamStop(&dev) == X502_ERR_OK);
    assert(dev.stream_running == false);
    E502_StandDisconnect(&dev);
    printf("[PASS] test_streaming_pipeline\n");
}

static void test_quick_setup_and_acq_params(void) {
    E502_SimReset();
    E502_StandDevice dev;
    E502_StandInitStruct(&dev);
    assert(E502_StandConnectUSB(&dev, "E502-SIM-0001") == X502_ERR_OK);

    /* Проверка вспомогательных справочных функций диапазона и 16-битной разрядности */
    assert(fabs(E502_StandGetRangeVolts(X502_ADC_RANGE_10) - 10.0) < 1e-9);
    assert(fabs(E502_StandGetRangeVolts(X502_ADC_RANGE_02) - 0.2) < 1e-9);
    assert(E502_StandGetRangeVolts(99) == 0.0);
    assert(fabs(E502_StandGetLsbVolts(X502_ADC_RANGE_10) - (20.0 / 65536.0)) < 1e-12);
    assert(strcmp(E502_StandModeStr(X502_LCH_MODE_COMM), "COMM") == 0);
    assert(strcmp(E502_StandModeStr(X502_LCH_MODE_DIFF), "DIFF") == 0);
    assert(strcmp(E502_StandRangeStr(X502_ADC_RANGE_5), "+/-5 V") == 0);

    /* Проверка E502_StandSetupChannels: 4 канала одним вызовом */
    const uint32_t phys[4] = {0, 1, 2, 3};
    assert(E502_StandSetupChannels(&dev, 4, phys, X502_LCH_MODE_COMM,
                                   X502_ADC_RANGE_5, 1, 2000.0) == X502_ERR_OK);
    assert(dev.lch_count == 4);
    assert(dev.config_dirty == false);
    assert(fabs(dev.adc_freq_frame - 2000.0) < 0.1);

    /* Проверка E502_StandConfigureAcq: некорректная разрядность и длина блока отклоняются */
    E502_AcqParams cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.channel_count   = 4;
    cfg.phy_channels[0] = 0;
    cfg.phy_channels[1] = 1;
    cfg.phy_channels[2] = 2;
    cfg.phy_channels[3] = 3;
    cfg.mode            = X502_LCH_MODE_COMM;
    cfg.range           = X502_ADC_RANGE_10;
    cfg.avg             = 1;
    cfg.sample_rate_hz  = 1000.0;
    cfg.bit_depth       = 24; /* E-502 аппаратно 16-разрядный */
    cfg.block_length    = 256;
    assert(E502_StandConfigureAcq(&dev, &cfg) == E502_STAND_ERR_BIT_DEPTH);

    cfg.bit_depth    = E502_ADC_BIT_DEPTH;
    cfg.block_length = E502_MAX_BLOCK_FRAMES + 1U;
    assert(E502_StandConfigureAcq(&dev, &cfg) == E502_STAND_ERR_BLOCK_SIZE);

    cfg.block_length = 256;
    assert(E502_StandConfigureAcq(&dev, &cfg) == X502_ERR_OK);

    E502_AcqParams actual;
    assert(E502_StandGetAcqParams(&dev, &actual) == X502_ERR_OK);
    assert(actual.channel_count == 4);
    assert(actual.bit_depth == 16);
    assert(actual.block_length == 256);
    assert(fabs(actual.sample_rate_hz - 1000.0) < 0.1);
    assert(fabs(actual.lsb_volts - (20.0 / 65536.0)) < 1e-12);

    E502_StandDisconnect(&dev);
    printf("[PASS] test_quick_setup_and_acq_params\n");
}

static void test_current_voltage_api(void) {
    E502_SimReset();
    E502_StandDevice dev;
    E502_StandInitStruct(&dev);
    assert(E502_StandConnectUSB(&dev, "E502-SIM-0001") == X502_ERR_OK);
    assert(E502_StandSetupChannels(&dev, 4, NULL, X502_LCH_MODE_COMM,
                                   X502_ADC_RANGE_10, 1, 1000.0) == X502_ERR_OK);

    E502_SimSetPhySignal(0, E502_SIM_WAVE_DC, 0.0, 0.0,  1.25, 0.0);
    E502_SimSetPhySignal(1, E502_SIM_WAVE_DC, 0.0, 0.0, -2.50, 0.0);
    E502_SimSetPhySignal(2, E502_SIM_WAVE_DC, 0.0, 0.0,  3.75, 0.0);
    E502_SimSetPhySignal(3, E502_SIM_WAVE_DC, 0.0, 0.0, -4.00, 0.0);

    /* До первого чтения E502_StandGetLastVoltage возвращает E502_STAND_ERR_NO_DATA */
    double v = 0.0;
    assert(E502_StandGetLastVoltage(&dev, 0, &v) == E502_STAND_ERR_NO_DATA);

    /* Одиночное чтение текущего напряжения одного канала */
    assert(E502_StandReadVoltage(&dev, 2, &v, 500) == X502_ERR_OK);
    assert(fabs(v - 3.75) < 0.001);
    assert(E502_StandReadVoltage(&dev, 4, &v, 500) == X502_ERR_INVALID_LCH_NUMBER);

    /* Чтение текущих напряжений всех 4 каналов с проверкой вместимости буфера */
    double arr_small[2] = {0};
    double arr[4] = {0};
    uint32_t out_cnt = 0;
    assert(E502_StandReadVoltages(&dev, arr_small, 2, &out_cnt, 500) == X502_ERR_INSUFFICIENT_ARRAY_SIZE);
    assert(E502_StandReadVoltages(&dev, arr, 4, &out_cnt, 500) == X502_ERR_OK);
    assert(out_cnt == 4);
    assert(fabs(arr[0] -  1.25) < 0.001);
    assert(fabs(arr[1] - -2.50) < 0.001);
    assert(fabs(arr[2] -  3.75) < 0.001);
    assert(fabs(arr[3] - -4.00) < 0.001);

    /* Неблокирующее чтение кэша последнего напряжения */
    assert(E502_StandGetLastVoltage(&dev, 1, &v) == X502_ERR_OK);
    assert(fabs(v - (-2.50)) < 0.001);
    assert(E502_StandGetLastVoltage(&dev, 3, &v) == X502_ERR_OK);
    assert(fabs(v - (-4.00)) < 0.001);

    E502_StandDisconnect(&dev);
    printf("[PASS] test_current_voltage_api\n");
}

static void test_block_read_and_display(void) {
    E502_SimReset();
    E502_StandDevice dev;
    E502_StandInitStruct(&dev);
    assert(E502_StandConnectUSB(&dev, "E502-SIM-0001") == X502_ERR_OK);
    assert(E502_StandSetupChannels(&dev, 4, NULL, X502_LCH_MODE_COMM,
                                   X502_ADC_RANGE_10, 1, 1000.0) == X502_ERR_OK);

    /* Границы размера блока и расчёт байтов */
    assert(E502_StandSetBlockSize(&dev, 0) == E502_STAND_ERR_BLOCK_SIZE);
    assert(E502_StandSetBlockSize(&dev, E502_MAX_BLOCK_FRAMES + 1U) == E502_STAND_ERR_BLOCK_SIZE);
    assert(E502_StandSetBlockSize(&dev, 256) == X502_ERR_OK);

    uint32_t blk_f = 0, blk_s = 0, blk_b = 0;
    assert(E502_StandGetBlockSize(&dev, &blk_f, &blk_s, &blk_b) == X502_ERR_OK);
    assert(blk_f == 256 && blk_s == 1024 && blk_b == 4096);

    /* Сигналы: CH0 = синус 4В/125Гц (ровно 8 отсч./период при 1 кГц -> точные пики +-4В и 32 периода),
       CH1 = DC +2.0В, CH2 = DC -3.0В, CH3 = DC +0.5В */
    E502_SimSetPhySignal(0, E502_SIM_WAVE_SINE, 4.0, 125.0, 0.0, 0.0);
    E502_SimSetPhySignal(1, E502_SIM_WAVE_DC,   0.0,   0.0, 2.0, 0.0);
    E502_SimSetPhySignal(2, E502_SIM_WAVE_DC,   0.0,   0.0,-3.0, 0.0);
    E502_SimSetPhySignal(3, E502_SIM_WAVE_DC,   0.0,   0.0, 0.5, 0.0);

    double buf[256 * 4];
    E502_BlockInfo info;
    assert(E502_StandReadBlock(&dev, buf, 100, 256, 1000, &info) == X502_ERR_INSUFFICIENT_ARRAY_SIZE);
    assert(E502_StandReadBlock(&dev, buf, 256 * 4, 0, 1000, &info) == X502_ERR_OK);
    assert(dev.stream_running == false); /* поток должен быть автоматически остановлен */
    assert(info.ch_count == 4);
    assert(info.frames_requested == 256);
    assert(info.frames_read == 256);
    assert(info.samples_read == 1024);
    assert(info.raw_bytes == 4096);
    assert(info.volts_bytes == 8192);
    assert(info.adc_bits == 16);
    assert(fabs(info.duration_sec - 0.256) < 0.001);
    assert(fabs(info.max_volts[0] - 4.0) < 0.05);
    assert(fabs(info.min_volts[0] + 4.0) < 0.05);
    assert(fabs(info.rms_volts[0] - (4.0 / sqrt(2.0))) < 0.1);
    assert(fabs(info.current_volts[1] - 2.0) < 0.001);
    assert(fabs(info.avg_volts[2] + 3.0) < 0.001);
    assert(fabs(info.rms_volts[3] - 0.5) < 0.001);
    assert(dev.last_block_frames == 256 && dev.last_block_bytes == 4096);

    /* Извлечение одного канала из чередующегося блока */
    double ch1_only[256];
    assert(E502_StandExtractChannel(buf, info.frames_read, info.ch_count, 1, ch1_only) == X502_ERR_OK);
    for (uint32_t f = 0; f < 256; f++) {
        assert(fabs(ch1_only[f] - 2.0) < 0.001);
    }

    /* Форматирование текстовой сводки блока */
    char report[2048];
    int len = E502_StandFormatBlockInfo(&dev, &info, report, sizeof(report));
    assert(len > 0);
    assert(strstr(report, "256 / 256") != NULL);
    assert(strstr(report, "4096 B raw") != NULL);
    assert(strstr(report, "16-bit ADC") != NULL);

    E502_StandDisconnect(&dev);
    printf("[PASS] test_block_read_and_display\n");
}

typedef struct {
    uint32_t blocks_seen;
    uint32_t stop_after;
    uint32_t total_frames;
} StreamCbCtx;

static bool test_stream_cb(const E502_StandDevice *dev, const E502_BlockInfo *info,
                           const double *volts, void *user_data) {
    (void)dev;
    assert(info != NULL && volts != NULL);
    assert(info->ch_count == 4 && info->frames_read == 64 && info->raw_bytes == 64U * 4U * 4U);
    StreamCbCtx *ctx = (StreamCbCtx *)user_data;
    ctx->blocks_seen++;
    ctx->total_frames += info->frames_read;
    return (ctx->stop_after == 0) || (ctx->blocks_seen < ctx->stop_after);
}

static void test_continuous_stream_run(void) {
    E502_SimReset();
    E502_StandDevice dev;
    E502_StandInitStruct(&dev);
    assert(E502_StandConnectUSB(&dev, "E502-SIM-0001") == X502_ERR_OK);
    assert(E502_StandSetupChannels(&dev, 4, NULL, X502_LCH_MODE_COMM,
                                   X502_ADC_RANGE_10, 1, 1000.0) == X502_ERR_OK);

    /* E502_StandStreamReadBlock без запущенного потока должен вернуть ошибку */
    double tmp[64 * 4];
    E502_BlockInfo info;
    assert(E502_StandStreamReadBlock(&dev, tmp, 64 * 4, 64, 100, &info) == X502_ERR_STREAM_IS_NOT_RUNNING);

    /* Непрерывное чтение с ограничением max_blocks = 5 */
    StreamCbCtx ctx1 = {0, 0, 0};
    assert(E502_StandStreamRun(&dev, 64, 5, 1000, test_stream_cb, &ctx1) == X502_ERR_OK);
    assert(ctx1.blocks_seen == 5 && ctx1.total_frames == 320);
    assert(dev.stream_running == false);

    /* Непрерывное чтение (max_blocks = 0) с досрочной остановкой из callback на 3-м блоке */
    StreamCbCtx ctx2 = {0, 3, 0};
    assert(E502_StandStreamRun(&dev, 64, 0, 1000, test_stream_cb, &ctx2) == X502_ERR_OK);
    assert(ctx2.blocks_seen == 3 && ctx2.total_frames == 192);
    assert(dev.stream_running == false);
    assert(dev.total_frames_read == 512);

    E502_StandDisconnect(&dev);
    printf("[PASS] test_continuous_stream_run\n");
}

int main(void) {
    printf("=== Running E-502 Stand Unit & Synthetic Signal Tests ===\n");
    test_lifecycle_and_leaks();
    test_bounds_and_error_integrity();
    test_synthetic_signals_and_dsp();
    test_adc_frequency_control();
    test_streaming_pipeline();
    test_quick_setup_and_acq_params();
    test_current_voltage_api();
    test_block_read_and_display();
    test_continuous_stream_run();
    printf("=== ALL TESTS PASSED ===\n");
    return 0;
}

