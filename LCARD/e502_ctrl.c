#include <string.h>
#include <math.h>
#include "e502_ctrl.h"

/* Допустимые биты подтяжки именно для E-502 (DI_H=0x01 и DI_L=0x02 поддерживаются только на L-502) */
#define STAND_VALID_PULLUPS_MASK (X502_PULLUPS_DI_SYN1 | X502_PULLUPS_DI_SYN2 | \
                                  X502_PULLDOWN_CONV_IN | X502_PULLDOWN_START_IN)

static int32_t stop_and_disable_stream(E502_StandDevice *dev) {
    int32_t err = X502_StreamsStop(dev->hnd);
    int32_t dis_err = X502_StreamsDisable(dev->hnd, X502_STREAM_ADC);
    dev->stream_running = false;
    return (err != X502_ERR_OK) ? err : dis_err;
}

static int validate_channel_params(uint32_t phy_ch, uint32_t mode, uint32_t range, uint32_t avg) {
    if (mode != X502_LCH_MODE_COMM && mode != X502_LCH_MODE_DIFF && mode != X502_LCH_MODE_ZERO) {
        return X502_ERR_INVALID_LCH_MODE;
    }
    if (mode == X502_LCH_MODE_DIFF && phy_ch >= X502_ADC_DIFF_CH_CNT) {
        return X502_ERR_INVALID_LCH_PHY_NUMBER;
    }
    if (mode == X502_LCH_MODE_COMM && phy_ch >= X502_ADC_COMM_CH_CNT) {
        return X502_ERR_INVALID_LCH_PHY_NUMBER;
    }
    if (mode == X502_LCH_MODE_ZERO && phy_ch >= X502_ADC_COMM_CH_CNT) {
        return X502_ERR_INVALID_LCH_PHY_NUMBER;
    }
    if (range > X502_ADC_RANGE_02) {
        return X502_ERR_INVALID_LCH_RANGE;
    }
    if (avg > X502_LCH_AVG_SIZE_MAX) {
        return X502_ERR_INVALID_LCH_AVG_SIZE;
    }
    return X502_ERR_OK;
}

void E502_StandInitStruct(E502_StandDevice *dev) {
    if (dev == NULL) return;
    memset(dev, 0, sizeof(E502_StandDevice));
    dev->lch_count = 1;
    /* Настройка по умолчанию для всех логических каналов: вход i % 32, общая земля, диапазон +/-10В */
    for (uint32_t i = 0; i < STAND_MAX_CHANNELS; i++) {
        dev->lch_cfg[i].phy_ch = i % X502_ADC_COMM_CH_CNT;
        dev->lch_cfg[i].mode   = X502_LCH_MODE_COMM;
        dev->lch_cfg[i].range  = X502_ADC_RANGE_10;
        dev->lch_cfg[i].avg    = 0;
    }
    dev->adc_freq_acq   = 2000000.0;
    dev->adc_freq_frame = 1000.0;
    dev->config_dirty   = true;
    dev->last_error     = X502_ERR_OK;
    dev->init_magic     = E502_STAND_MAGIC;
}

int E502_StandListUSB(char serials[][X502_SERIAL_SIZE], uint32_t max_count, uint32_t *found_count) {
    if (serials == NULL && max_count > 0) return X502_ERR_INVALID_POINTER;
    uint32_t total = 0;
    int32_t res = E502_UsbGetSerialList(serials, max_count, 0, &total);
    if (res < 0) {
        if (found_count != NULL) *found_count = 0;
        return res;
    }
    if (found_count != NULL) {
        *found_count = (max_count > 0) ? (uint32_t)res : total;
    }
    return X502_ERR_OK;
}

int E502_StandConnectUSB(E502_StandDevice *dev, const char *serial) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (dev->init_magic == E502_STAND_MAGIC && dev->hnd != NULL) {
        E502_StandDisconnect(dev);
    }
    E502_StandInitStruct(dev);
    dev->hnd = X502_Create();
    if (dev->hnd == NULL) {
        dev->last_error = X502_ERR_MEMORY_ALLOC;
        return dev->last_error;
    }

    dev->last_error = E502_OpenUsb(dev->hnd, (serial && serial[0] != '\0') ? serial : NULL);
    if (dev->last_error != X502_ERR_OK) {
        /* Согласно документации, при ряде ошибок (например, X502_ERR_FPGA_NOT_LOADED)
           соединение может остаться открытым, поэтому закрываем его перед освобождением */
        X502_Close(dev->hnd);
        X502_Free(dev->hnd);
        dev->hnd = NULL;
        return dev->last_error;
    }

    dev->is_connected = true;
    dev->last_error = X502_GetDevInfo(dev->hnd, &dev->dev_info);
    if (dev->last_error == X502_ERR_OK) {
        dev->last_error = E502_StandApplyConfig(dev);
    }
    if (dev->last_error != X502_ERR_OK) {
        int32_t err = dev->last_error;
        E502_StandDisconnect(dev);
        dev->last_error = err;
        return err;
    }
    return X502_ERR_OK;
}

int E502_StandConnectIP(E502_StandDevice *dev, uint32_t ip_addr, uint32_t tout_ms) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (dev->init_magic == E502_STAND_MAGIC && dev->hnd != NULL) {
        E502_StandDisconnect(dev);
    }
    E502_StandInitStruct(dev);
    dev->hnd = X502_Create();
    if (dev->hnd == NULL) {
        dev->last_error = X502_ERR_MEMORY_ALLOC;
        return dev->last_error;
    }

    dev->last_error = E502_OpenByIpAddr(dev->hnd, ip_addr, 0, tout_ms);
    if (dev->last_error != X502_ERR_OK) {
        X502_Close(dev->hnd);
        X502_Free(dev->hnd);
        dev->hnd = NULL;
        return dev->last_error;
    }

    dev->is_connected = true;
    dev->last_error = X502_GetDevInfo(dev->hnd, &dev->dev_info);
    if (dev->last_error == X502_ERR_OK) {
        dev->last_error = E502_StandApplyConfig(dev);
    }
    if (dev->last_error != X502_ERR_OK) {
        int32_t err = dev->last_error;
        E502_StandDisconnect(dev);
        dev->last_error = err;
        return err;
    }
    return X502_ERR_OK;
}

void E502_StandDisconnect(E502_StandDevice *dev) {
    if (dev == NULL) return;
    if (dev->hnd != NULL) {
        if (dev->is_connected) {
            if (dev->stream_running) {
                stop_and_disable_stream(dev);
            }
            X502_Close(dev->hnd);
        }
        X502_Free(dev->hnd);
        dev->hnd = NULL;
    }
    dev->is_connected = false;
    dev->stream_running = false;
}

int E502_StandSetChannelCount(E502_StandDevice *dev, uint32_t count) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (count == 0 || count > STAND_MAX_CHANNELS) {
        dev->last_error = X502_ERR_INVALID_LTABLE_SIZE;
        return dev->last_error;
    }
    dev->last_error = X502_SetLChannelCount(dev->hnd, count);
    if (dev->last_error == X502_ERR_OK) {
        dev->lch_count = count;
        dev->config_dirty = true;
    }
    return dev->last_error;
}

int E502_StandConfigChannel(E502_StandDevice *dev, uint32_t lch, uint32_t phy_ch,
                            uint32_t mode, uint32_t range, uint32_t avg) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (lch >= STAND_MAX_CHANNELS || lch >= dev->lch_count) {
        dev->last_error = X502_ERR_INVALID_LCH_NUMBER;
        return dev->last_error;
    }
    int v_err = validate_channel_params(phy_ch, mode, range, avg);
    if (v_err != X502_ERR_OK) {
        dev->last_error = v_err;
        return dev->last_error;
    }
    dev->last_error = X502_SetLChannel(dev->hnd, lch, phy_ch, mode, range, avg);
    if (dev->last_error == X502_ERR_OK) {
        dev->lch_cfg[lch].phy_ch = phy_ch;
        dev->lch_cfg[lch].mode   = mode;
        dev->lch_cfg[lch].range  = range;
        dev->lch_cfg[lch].avg    = avg;
        dev->config_dirty = true;
    }
    return dev->last_error;
}

int E502_StandSetPullups(E502_StandDevice *dev, uint32_t pullups_mask) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if ((pullups_mask & ~STAND_VALID_PULLUPS_MASK) != 0) {
        dev->last_error = X502_ERR_INVALID_OP_FOR_IFACE;
        return dev->last_error;
    }
    dev->last_error = X502_SetDigInPullup(dev->hnd, pullups_mask);
    if (dev->last_error == X502_ERR_OK) {
        dev->pullups_mask = pullups_mask;
        dev->config_dirty = true;
    }
    return dev->last_error;
}

static double adjust_acq_freq_for_hw(const E502_StandDevice *dev, double req_acq, double req_frame) {
    uint32_t max_avg = 1;
    uint32_t cnt = (dev->lch_count > 0 && dev->lch_count <= STAND_MAX_CHANNELS) ? dev->lch_count : 1U;
    for (uint32_t i = 0; i < cnt; i++) {
        if (dev->lch_cfg[i].avg > max_avg) {
            max_avg = dev->lch_cfg[i].avg;
        }
    }
    /* На реальном E-502 аппаратное усреднение ограничено делителем частоты АЦП (avg <= f_ref / f_acq) */
    if (max_avg > 1U) {
        double max_acq_for_avg = 2000000.0 / (double)max_avg;
        if (req_acq > max_acq_for_avg) {
            req_acq = max_acq_for_avg;
        }
    }
    /* Для низких f_frame (< ~1 Гц) снижаем f_acq, чтобы уложиться в 21-битную межкадровую задержку ПЛИС */
    double max_acq_for_delay = req_frame * (double)(X502_ADC_INTERFRAME_DELAY_MAX / 2U);
    if (max_acq_for_delay > 0.0 && req_acq > max_acq_for_delay) {
        double min_acq = 2000000.0 / (double)X502_ADC_FREQ_DIV_MAX;
        req_acq = (max_acq_for_delay > min_acq) ? max_acq_for_delay : min_acq;
    }
    return req_acq;
}

int E502_StandSetAdcFreq(E502_StandDevice *dev, double f_acq, double f_frame) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (!isfinite(f_acq) || f_acq <= 0.0 || !isfinite(f_frame) || f_frame <= 0.0) {
        dev->last_error = X502_ERR_INVALID_ADC_FREQ_DIV;
        return dev->last_error;
    }
    double req_acq = adjust_acq_freq_for_hw(dev, f_acq, f_frame);
    double req_frame = f_frame;
    dev->last_error = X502_SetAdcFreq(dev->hnd, &req_acq, &req_frame);
    if (dev->last_error == X502_ERR_OK) {
        dev->adc_freq_acq = req_acq;
        dev->adc_freq_frame = req_frame;
        dev->config_dirty = true;
    }
    return dev->last_error;
}

int E502_StandApplyConfig(E502_StandDevice *dev) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (dev->lch_count == 0 || dev->lch_count > STAND_MAX_CHANNELS) {
        dev->last_error = X502_ERR_INVALID_LTABLE_SIZE;
        return dev->last_error;
    }
    if (dev->stream_running) {
        stop_and_disable_stream(dev);
    }

    /* Явно переводим модуль в штатный режим работы с ПЛИС (согласно п. 3.1.5 руководства) */
    dev->last_error = X502_SetMode(dev->hnd, X502_MODE_FPGA);
    if (dev->last_error != X502_ERR_OK) return dev->last_error;

    /* Записываем количество каналов и конфигурацию каждого канала в описатель */
    dev->last_error = X502_SetLChannelCount(dev->hnd, dev->lch_count);
    if (dev->last_error != X502_ERR_OK) return dev->last_error;

    for (uint32_t i = 0; i < dev->lch_count; i++) {
        int v_err = validate_channel_params(dev->lch_cfg[i].phy_ch,
                                            dev->lch_cfg[i].mode,
                                            dev->lch_cfg[i].range,
                                            dev->lch_cfg[i].avg);
        if (v_err != X502_ERR_OK) {
            dev->last_error = v_err;
            return dev->last_error;
        }
        dev->last_error = X502_SetLChannel(dev->hnd, i,
                                           dev->lch_cfg[i].phy_ch,
                                           dev->lch_cfg[i].mode,
                                           dev->lch_cfg[i].range,
                                           dev->lch_cfg[i].avg);
        if (dev->last_error != X502_ERR_OK) return dev->last_error;
    }

    dev->last_error = X502_SetDigInPullup(dev->hnd, dev->pullups_mask);
    if (dev->last_error != X502_ERR_OK) return dev->last_error;

    double req_acq = (dev->adc_freq_acq > 0.0 && isfinite(dev->adc_freq_acq)) ? dev->adc_freq_acq : 2000000.0;
    double req_frame = (dev->adc_freq_frame > 0.0 && isfinite(dev->adc_freq_frame)) ? dev->adc_freq_frame : 1000.0;
    req_acq = adjust_acq_freq_for_hw(dev, req_acq, req_frame);
    dev->last_error = X502_SetAdcFreq(dev->hnd, &req_acq, &req_frame);
    if (dev->last_error != X502_ERR_OK) return dev->last_error;
    dev->adc_freq_acq = req_acq;
    dev->adc_freq_frame = req_frame;

    /* Передаем все установленные настройки непосредственно в регистры модуля */
    dev->last_error = X502_Configure(dev->hnd, 0);
    if (dev->last_error == X502_ERR_OK) {
        dev->config_dirty = false;
    }
    return dev->last_error;
}

int E502_StandReadAdcFrame(E502_StandDevice *dev, double *volts_buf, uint32_t tout_ms) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (volts_buf == NULL) {
        dev->last_error = X502_ERR_INVALID_POINTER;
        return dev->last_error;
    }
    if (dev->lch_count == 0 || dev->lch_count > STAND_MAX_CHANNELS) {
        dev->last_error = X502_ERR_INVALID_LTABLE_SIZE;
        return dev->last_error;
    }
    if (dev->stream_running) {
        stop_and_disable_stream(dev);
    }
    /* Автоматически применяем настройки, если они менялись до чтения */
    if (dev->config_dirty) {
        int err = E502_StandApplyConfig(dev);
        if (err != X502_ERR_OK) return err;
    }
    dev->last_error = X502_AsyncGetAdcFrame(dev->hnd, X502_PROC_FLAGS_VOLT, tout_ms, volts_buf);
    return dev->last_error;
}

int E502_StandStreamStart(E502_StandDevice *dev) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (dev->stream_running) {
        dev->last_error = X502_ERR_OK;
        return X502_ERR_OK;
    }
    if (dev->config_dirty) {
        int err = E502_StandApplyConfig(dev);
        if (err != X502_ERR_OK) return err;
    }
    dev->last_error = X502_StreamsEnable(dev->hnd, X502_STREAM_ADC);
    if (dev->last_error != X502_ERR_OK) return dev->last_error;

    dev->last_error = X502_StreamsStart(dev->hnd);
    if (dev->last_error == X502_ERR_OK) {
        dev->stream_running = true;
    } else {
        X502_StreamsDisable(dev->hnd, X502_STREAM_ADC);
    }
    return dev->last_error;
}

int E502_StandStreamStop(E502_StandDevice *dev) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->stream_running = false;
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (!dev->stream_running) {
        dev->last_error = X502_ERR_OK;
        return X502_ERR_OK;
    }
    dev->last_error = stop_and_disable_stream(dev);
    return dev->last_error;
}

int E502_StandStreamRead(E502_StandDevice *dev, uint32_t *raw_buf, double *volts_buf,
                         uint32_t max_words, uint32_t tout_ms, uint32_t *out_values) {
    if (out_values != NULL) *out_values = 0;
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (raw_buf == NULL || volts_buf == NULL) {
        dev->last_error = X502_ERR_INVALID_POINTER;
        return dev->last_error;
    }
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (!dev->stream_running) {
        dev->last_error = X502_ERR_STREAM_IS_NOT_RUNNING;
        return dev->last_error;
    }
    if (max_words == 0) {
        dev->last_error = X502_ERR_OK;
        return X502_ERR_OK;
    }

    int32_t rcv = X502_Recv(dev->hnd, raw_buf, max_words, tout_ms);
    if (rcv < 0) {
        dev->last_error = rcv;
        return dev->last_error;
    }
    if (rcv == 0) {
        dev->last_error = X502_ERR_OK;
        return X502_ERR_OK;
    }
    uint32_t proc_cnt = (uint32_t)rcv;
    dev->last_error = X502_ProcessAdcData(dev->hnd, raw_buf, volts_buf, &proc_cnt, X502_PROC_FLAGS_VOLT);
    if (dev->last_error == X502_ERR_OK && out_values != NULL) {
        *out_values = proc_cnt;
    }
    return dev->last_error;
}

int E502_StandWriteDac(E502_StandDevice *dev, uint32_t dac_ch, double volts) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (dac_ch != X502_DAC_CH1 && dac_ch != X502_DAC_CH2) {
        dev->last_error = X502_ERR_INVALID_DAC_CHANNEL;
        return dev->last_error;
    }
    if (!isfinite(volts) || volts < -X502_DAC_RANGE || volts > X502_DAC_RANGE) {
        dev->last_error = E502_STAND_ERR_DAC_RANGE;
        return dev->last_error;
    }
    uint32_t flags = X502_DAC_FLAGS_VOLT | X502_DAC_FLAGS_CALIBR;
    dev->last_error = X502_AsyncOutDac(dev->hnd, dac_ch, volts, flags);
    if (dev->last_error == X502_ERR_OK) {
        if (dac_ch == X502_DAC_CH1) dev->dac_volts[0] = volts;
        if (dac_ch == X502_DAC_CH2) dev->dac_volts[1] = volts;
    }
    return dev->last_error;
}

int E502_StandBlinkLed(E502_StandDevice *dev) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    dev->last_error = X502_LedBlink(dev->hnd);
    return dev->last_error;
}

const char* E502_StandErrorStr(int32_t err) {
    if (err == E502_STAND_ERR_DAC_RANGE) {
        return "DAC voltage out of range (-5.0..+5.0 V)";
    }
    return X502_GetErrorString(err);
}

const char* E502_StandGetErrorStr(const E502_StandDevice *dev) {
    if (dev == NULL) return "Invalid device pointer (NULL)";
    return E502_StandErrorStr(dev->last_error);
}
