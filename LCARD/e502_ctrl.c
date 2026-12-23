#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "e502_ctrl.h"

/* Допустимые биты подтяжки именно для E-502 (DI_H=0x01 и DI_L=0x02 поддерживаются только на L-502) */
#define STAND_VALID_PULLUPS_MASK (X502_PULLUPS_DI_SYN1 | X502_PULLUPS_DI_SYN2 | \
                                  X502_PULLDOWN_CONV_IN | X502_PULLDOWN_START_IN)

/* Размер внутреннего стекового чанка сырых 32-битных слов при блочном чтении */
#define STAND_RAW_CHUNK_WORDS 2048U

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

/* ============================================================================
 * 1. Инициализация структуры и управление соединением
 * ============================================================================ */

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
    dev->block_frames   = E502_DEFAULT_BLOCK_FRAMES;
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

/* ============================================================================
 * 2. Настройка каналов, частоты, разрядности, размера блока и ПЛИС
 * ============================================================================ */

int E502_StandSetupChannels(E502_StandDevice *dev, uint32_t ch_count, const uint32_t *phy_channels,
                            uint32_t mode, uint32_t range, uint32_t avg, double f_frame) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (ch_count == 0 || ch_count > STAND_MAX_CHANNELS) {
        dev->last_error = X502_ERR_INVALID_LTABLE_SIZE;
        return dev->last_error;
    }
    if (!isfinite(f_frame) || f_frame < 0.0) {
        dev->last_error = X502_ERR_INVALID_ADC_FREQ_DIV;
        return dev->last_error;
    }

    /* Предварительная атомарная валидация всех каналов до изменения состояния */
    for (uint32_t i = 0; i < ch_count; i++) {
        uint32_t phy = (phy_channels != NULL) ? phy_channels[i] : i;
        int v_err = validate_channel_params(phy, mode, range, avg);
        if (v_err != X502_ERR_OK) {
            dev->last_error = v_err;
            return dev->last_error;
        }
    }

    dev->lch_count = ch_count;
    for (uint32_t i = 0; i < ch_count; i++) {
        dev->lch_cfg[i].phy_ch = (phy_channels != NULL) ? phy_channels[i] : i;
        dev->lch_cfg[i].mode   = mode;
        dev->lch_cfg[i].range  = range;
        dev->lch_cfg[i].avg    = avg;
    }
    if (f_frame > 0.0) {
        dev->adc_freq_acq   = 2000000.0;
        dev->adc_freq_frame = f_frame;
    }
    dev->config_dirty = true;
    return E502_StandApplyConfig(dev);
}

int E502_StandConfigureAcq(E502_StandDevice *dev, const E502_AcqParams *params) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (params == NULL) {
        dev->last_error = X502_ERR_INVALID_POINTER;
        return dev->last_error;
    }
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (params->bit_depth != 0 && params->bit_depth != E502_ADC_BIT_DEPTH) {
        dev->last_error = E502_STAND_ERR_BIT_DEPTH;
        return dev->last_error;
    }
    if (params->block_length > E502_MAX_BLOCK_FRAMES) {
        dev->last_error = E502_STAND_ERR_BLOCK_SIZE;
        return dev->last_error;
    }
    if (params->channel_count == 0 || params->channel_count > STAND_MAX_CHANNELS) {
        dev->last_error = X502_ERR_INVALID_LTABLE_SIZE;
        return dev->last_error;
    }
    if (!isfinite(params->sample_rate_hz) || params->sample_rate_hz <= 0.0) {
        dev->last_error = X502_ERR_INVALID_ADC_FREQ_DIV;
        return dev->last_error;
    }
    if (!isfinite(params->acq_rate_hz) || params->acq_rate_hz < 0.0) {
        dev->last_error = X502_ERR_INVALID_ADC_FREQ_DIV;
        return dev->last_error;
    }

    for (uint32_t i = 0; i < params->channel_count; i++) {
        int v_err = validate_channel_params(params->phy_channels[i],
                                            params->mode,
                                            params->range,
                                            params->avg);
        if (v_err != X502_ERR_OK) {
            dev->last_error = v_err;
            return dev->last_error;
        }
    }

    dev->lch_count = params->channel_count;
    for (uint32_t i = 0; i < params->channel_count; i++) {
        dev->lch_cfg[i].phy_ch = params->phy_channels[i];
        dev->lch_cfg[i].mode   = params->mode;
        dev->lch_cfg[i].range  = params->range;
        dev->lch_cfg[i].avg    = params->avg;
    }
    dev->adc_freq_acq   = (params->acq_rate_hz > 0.0) ? params->acq_rate_hz : 2000000.0;
    dev->adc_freq_frame = params->sample_rate_hz;
    if (params->block_length > 0) {
        dev->block_frames = params->block_length;
    }
    dev->config_dirty = true;
    return E502_StandApplyConfig(dev);
}

int E502_StandGetAcqParams(const E502_StandDevice *dev, E502_AcqParams *out_params) {
    if (dev == NULL || out_params == NULL) return X502_ERR_INVALID_POINTER;
    memset(out_params, 0, sizeof(E502_AcqParams));

    uint32_t cnt = (dev->lch_count > 0 && dev->lch_count <= STAND_MAX_CHANNELS) ? dev->lch_count : 1U;
    out_params->channel_count = cnt;
    for (uint32_t i = 0; i < cnt; i++) {
        out_params->phy_channels[i] = dev->lch_cfg[i].phy_ch;
    }
    out_params->mode           = dev->lch_cfg[0].mode;
    out_params->range          = dev->lch_cfg[0].range;
    out_params->avg            = dev->lch_cfg[0].avg;
    out_params->sample_rate_hz = dev->adc_freq_frame;
    out_params->acq_rate_hz    = dev->adc_freq_acq;
    out_params->bit_depth      = E502_ADC_BIT_DEPTH;
    out_params->block_length   = (dev->block_frames > 0) ? dev->block_frames : E502_DEFAULT_BLOCK_FRAMES;
    out_params->lsb_volts      = E502_StandGetLsbVolts(out_params->range);
    return X502_ERR_OK;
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

int E502_StandSetBlockSize(E502_StandDevice *dev, uint32_t frames_per_ch) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (frames_per_ch == 0 || frames_per_ch > E502_MAX_BLOCK_FRAMES) {
        dev->last_error = E502_STAND_ERR_BLOCK_SIZE;
        return dev->last_error;
    }
    dev->block_frames = frames_per_ch;
    dev->last_error = X502_ERR_OK;
    return X502_ERR_OK;
}

int E502_StandGetBlockSize(const E502_StandDevice *dev, uint32_t *out_frames_per_ch,
                           uint32_t *out_total_samples, uint32_t *out_raw_bytes) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    uint32_t frames = (dev->block_frames > 0 && dev->block_frames <= E502_MAX_BLOCK_FRAMES)
                          ? dev->block_frames
                          : E502_DEFAULT_BLOCK_FRAMES;
    uint32_t ch_cnt = (dev->lch_count > 0 && dev->lch_count <= STAND_MAX_CHANNELS)
                          ? dev->lch_count
                          : 1U;
    uint32_t total = frames * ch_cnt;
    if (out_frames_per_ch != NULL) *out_frames_per_ch = frames;
    if (out_total_samples != NULL) *out_total_samples = total;
    if (out_raw_bytes != NULL)     *out_raw_bytes     = total * (uint32_t)sizeof(uint32_t);
    return X502_ERR_OK;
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

/* ============================================================================
 * 3. Считывание текущего напряжения (1..4 и до 32 каналов)
 * ============================================================================ */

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
    if (dev->last_error == X502_ERR_OK) {
        for (uint32_t c = 0; c < dev->lch_count; c++) {
            dev->last_volts[c] = volts_buf[c];
        }
        dev->has_last_volts     = true;
        dev->last_block_frames  = 1U;
        dev->last_block_samples = dev->lch_count;
        dev->last_block_bytes   = dev->lch_count * (uint32_t)sizeof(uint32_t);
        dev->total_frames_read += 1U;
    }
    return dev->last_error;
}

int E502_StandReadVoltage(E502_StandDevice *dev, uint32_t lch, double *out_volts, uint32_t tout_ms) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (out_volts == NULL) {
        dev->last_error = X502_ERR_INVALID_POINTER;
        return dev->last_error;
    }
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (lch >= STAND_MAX_CHANNELS || lch >= dev->lch_count) {
        dev->last_error = X502_ERR_INVALID_LCH_NUMBER;
        return dev->last_error;
    }
    double frame[STAND_MAX_CHANNELS];
    int err = E502_StandReadAdcFrame(dev, frame, tout_ms);
    if (err == X502_ERR_OK) {
        *out_volts = frame[lch];
    }
    return err;
}

int E502_StandReadVoltages(E502_StandDevice *dev, double *volts_buf, uint32_t max_channels,
                           uint32_t *out_ch_count, uint32_t tout_ms) {
    if (out_ch_count != NULL) *out_ch_count = 0;
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (volts_buf == NULL) {
        dev->last_error = X502_ERR_INVALID_POINTER;
        return dev->last_error;
    }
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (dev->lch_count == 0 || dev->lch_count > STAND_MAX_CHANNELS) {
        dev->last_error = X502_ERR_INVALID_LTABLE_SIZE;
        return dev->last_error;
    }
    if (max_channels < dev->lch_count) {
        dev->last_error = X502_ERR_INSUFFICIENT_ARRAY_SIZE;
        return dev->last_error;
    }
    int err = E502_StandReadAdcFrame(dev, volts_buf, tout_ms);
    if (err == X502_ERR_OK && out_ch_count != NULL) {
        *out_ch_count = dev->lch_count;
    }
    return err;
}

int E502_StandGetLastVoltage(const E502_StandDevice *dev, uint32_t lch, double *out_volts) {
    if (dev == NULL || out_volts == NULL) return X502_ERR_INVALID_POINTER;
    if (lch >= STAND_MAX_CHANNELS || lch >= dev->lch_count) return X502_ERR_INVALID_LCH_NUMBER;
    if (!dev->has_last_volts) return E502_STAND_ERR_NO_DATA;
    *out_volts = dev->last_volts[lch];
    return X502_ERR_OK;
}

/* ============================================================================
 * 4. Считывание и отображение блока данных
 * ============================================================================ */

static void compute_block_info(const E502_StandDevice *dev, const double *volts_buf,
                               uint32_t ch_cnt, uint32_t frames_req, uint32_t frames_read,
                               E502_BlockInfo *info) {
    memset(info, 0, sizeof(E502_BlockInfo));
    info->ch_count         = ch_cnt;
    info->frames_requested = frames_req;
    info->frames_read      = frames_read;
    info->samples_read     = frames_read * ch_cnt;
    info->raw_bytes        = info->samples_read * (uint32_t)sizeof(uint32_t);
    info->volts_bytes      = info->samples_read * (uint32_t)sizeof(double);
    info->adc_bits         = E502_ADC_BIT_DEPTH;
    info->sample_rate_hz   = dev->adc_freq_frame;
    info->acq_rate_hz      = dev->adc_freq_acq;
    info->duration_sec     = (dev->adc_freq_frame > 0.0)
                                 ? ((double)frames_read / dev->adc_freq_frame)
                                 : 0.0;

    if (frames_read == 0 || volts_buf == NULL) return;

    for (uint32_t c = 0; c < ch_cnt; c++) {
        double first = volts_buf[c];
        double vmin = first;
        double vmax = first;
        double sum  = 0.0;
        double sq   = 0.0;
        for (uint32_t f = 0; f < frames_read; f++) {
            double v = volts_buf[f * ch_cnt + c];
            if (v < vmin) vmin = v;
            if (v > vmax) vmax = v;
            sum += v;
            sq  += v * v;
        }
        info->current_volts[c] = volts_buf[(frames_read - 1U) * ch_cnt + c];
        info->min_volts[c]     = vmin;
        info->max_volts[c]     = vmax;
        info->avg_volts[c]     = sum / (double)frames_read;
        info->rms_volts[c]     = sqrt(sq / (double)frames_read);
    }
}

static int read_block_from_active_stream(E502_StandDevice *dev, double *volts_buf,
                                         uint32_t max_samples, uint32_t req_frames,
                                         uint32_t tout_ms, E502_BlockInfo *out_info) {
    uint32_t ch_cnt = dev->lch_count;
    uint64_t need_words_64 = (uint64_t)req_frames * (uint64_t)ch_cnt;
    if (need_words_64 == 0 || need_words_64 > (uint64_t)max_samples) {
        dev->last_error = X502_ERR_INSUFFICIENT_ARRAY_SIZE;
        return dev->last_error;
    }
    uint32_t need_words = (uint32_t)need_words_64;
    uint32_t raw_chunk[STAND_RAW_CHUNK_WORDS];
    uint32_t max_chunk = (STAND_RAW_CHUNK_WORDS / ch_cnt) * ch_cnt;
    if (max_chunk < ch_cnt) max_chunk = ch_cnt;

    uint32_t got_words = 0;
    while (got_words < need_words) {
        uint32_t rem = need_words - got_words;
        uint32_t ask = (rem < max_chunk) ? rem : max_chunk;

        int32_t rcv = X502_Recv(dev->hnd, raw_chunk, ask, tout_ms);
        if (rcv < 0) {
            dev->last_error = rcv;
            return dev->last_error;
        }
        if (rcv == 0) {
            break; /* Таймаут: новых данных в буфере больше нет */
        }

        uint32_t proc_cnt = (uint32_t)rcv;
        if (got_words + proc_cnt > max_samples) {
            proc_cnt = max_samples - got_words;
        }
        dev->last_error = X502_ProcessAdcData(dev->hnd, raw_chunk, &volts_buf[got_words],
                                              &proc_cnt, X502_PROC_FLAGS_VOLT);
        if (dev->last_error != X502_ERR_OK) {
            return dev->last_error;
        }
        got_words += proc_cnt;
    }

    uint32_t frames_read = got_words / ch_cnt;
    if (frames_read == 0) {
        if (out_info != NULL) {
            compute_block_info(dev, volts_buf, ch_cnt, req_frames, 0, out_info);
        }
        dev->last_error = X502_ERR_RECV_INSUFFICIENT_WORDS;
        return dev->last_error;
    }

    uint32_t samples_read = frames_read * ch_cnt;
    for (uint32_t c = 0; c < ch_cnt; c++) {
        dev->last_volts[c] = volts_buf[(frames_read - 1U) * ch_cnt + c];
    }
    dev->has_last_volts     = true;
    dev->last_block_frames  = frames_read;
    dev->last_block_samples = samples_read;
    dev->last_block_bytes   = samples_read * (uint32_t)sizeof(uint32_t);
    dev->total_frames_read += frames_read;

    if (out_info != NULL) {
        compute_block_info(dev, volts_buf, ch_cnt, req_frames, frames_read, out_info);
    }
    dev->last_error = X502_ERR_OK;
    return X502_ERR_OK;
}

int E502_StandReadBlock(E502_StandDevice *dev, double *volts_buf, uint32_t max_samples,
                        uint32_t frames_per_ch, uint32_t tout_ms, E502_BlockInfo *out_info) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (volts_buf == NULL) {
        dev->last_error = X502_ERR_INVALID_POINTER;
        return dev->last_error;
    }
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (dev->lch_count == 0 || dev->lch_count > STAND_MAX_CHANNELS) {
        dev->last_error = X502_ERR_INVALID_LTABLE_SIZE;
        return dev->last_error;
    }

    uint32_t req_frames = (frames_per_ch == 0)
                              ? ((dev->block_frames > 0) ? dev->block_frames : E502_DEFAULT_BLOCK_FRAMES)
                              : frames_per_ch;
    if (req_frames == 0 || req_frames > E502_MAX_BLOCK_FRAMES) {
        dev->last_error = E502_STAND_ERR_BLOCK_SIZE;
        return dev->last_error;
    }
    if ((uint64_t)req_frames * (uint64_t)dev->lch_count > (uint64_t)max_samples) {
        dev->last_error = X502_ERR_INSUFFICIENT_ARRAY_SIZE;
        return dev->last_error;
    }

    bool was_running = dev->stream_running;
    if (!was_running) {
        int start_err = E502_StandStreamStart(dev);
        if (start_err != X502_ERR_OK) return start_err;
    }

    int err = read_block_from_active_stream(dev, volts_buf, max_samples, req_frames, tout_ms, out_info);

    if (!was_running) {
        int stop_err = E502_StandStreamStop(dev);
        if (err == X502_ERR_OK && stop_err != X502_ERR_OK) {
            err = stop_err;
        }
        dev->last_error = err;
    }
    return err;
}

int E502_StandExtractChannel(const double *interleaved_volts, uint32_t frames,
                             uint32_t ch_count, uint32_t lch, double *out_ch_volts) {
    if (interleaved_volts == NULL || out_ch_volts == NULL) return X502_ERR_INVALID_POINTER;
    if (ch_count == 0 || ch_count > STAND_MAX_CHANNELS) return X502_ERR_INVALID_LTABLE_SIZE;
    if (lch >= ch_count) return X502_ERR_INVALID_LCH_NUMBER;
    for (uint32_t f = 0; f < frames; f++) {
        out_ch_volts[f] = interleaved_volts[f * ch_count + lch];
    }
    return X502_ERR_OK;
}

int E502_StandFormatBlockInfo(const E502_StandDevice *dev, const E502_BlockInfo *info,
                              char *out_buf, size_t out_buf_size) {
    if (info == NULL || out_buf == NULL || out_buf_size == 0) {
        return X502_ERR_INVALID_POINTER;
    }

    size_t pos = 0;
    int n = snprintf(out_buf + pos, out_buf_size - pos,
                     "Block Size  : %u / %u frames/ch | %u total samples | %u B raw (%u B double)\n"
                     "Acquisition : %u ch | Fs = %.2f Hz/ch (Fadc = %.2f Hz) | %u-bit ADC | T = %.4f s\n",
                     info->frames_read, info->frames_requested,
                     info->samples_read, info->raw_bytes, info->volts_bytes,
                     info->ch_count, info->sample_rate_hz, info->acq_rate_hz,
                     info->adc_bits, info->duration_sec);
    if (n > 0) {
        pos += ((size_t)n < out_buf_size - pos) ? (size_t)n : (out_buf_size - pos - 1U);
    }

    uint32_t ch_limit = (info->ch_count <= STAND_MAX_CHANNELS) ? info->ch_count : STAND_MAX_CHANNELS;
    for (uint32_t c = 0; c < ch_limit && pos + 1U < out_buf_size; c++) {
        if (dev != NULL && c < dev->lch_count) {
            n = snprintf(out_buf + pos, out_buf_size - pos,
                         "  LCH[%2u] (Phy %2u, %-4s, %-7s, LSB %.5f V): "
                         "Cur=%+8.4f V | Min=%+8.4f | Max=%+8.4f | Avg=%+8.4f | RMS=%7.4f V\n",
                         c, dev->lch_cfg[c].phy_ch,
                         E502_StandModeStr(dev->lch_cfg[c].mode),
                         E502_StandRangeStr(dev->lch_cfg[c].range),
                         E502_StandGetLsbVolts(dev->lch_cfg[c].range),
                         info->current_volts[c], info->min_volts[c],
                         info->max_volts[c], info->avg_volts[c], info->rms_volts[c]);
        } else {
            n = snprintf(out_buf + pos, out_buf_size - pos,
                         "  LCH[%2u]: Cur=%+8.4f V | Min=%+8.4f | Max=%+8.4f | Avg=%+8.4f | RMS=%7.4f V\n",
                         c, info->current_volts[c], info->min_volts[c],
                         info->max_volts[c], info->avg_volts[c], info->rms_volts[c]);
        }
        if (n > 0) {
            pos += ((size_t)n < out_buf_size - pos) ? (size_t)n : (out_buf_size - pos - 1U);
        }
    }
    return (int)pos;
}

void E502_StandPrintBlock(const E502_StandDevice *dev, const E502_BlockInfo *info,
                          const double *volts_buf, uint32_t max_preview_frames) {
    if (info == NULL) return;
    char report[4096];
    if (E502_StandFormatBlockInfo(dev, info, report, sizeof(report)) > 0) {
        printf("%s", report);
    }
    if (volts_buf != NULL && max_preview_frames > 0 && info->frames_read > 0 && info->ch_count > 0) {
        uint32_t show = (max_preview_frames < info->frames_read) ? max_preview_frames : info->frames_read;
        uint32_t ch_limit = (info->ch_count <= STAND_MAX_CHANNELS) ? info->ch_count : STAND_MAX_CHANNELS;
        printf("First %u frame(s) of %u:\n", show, info->frames_read);
        for (uint32_t f = 0; f < show; f++) {
            printf("  [%04u] ", f);
            for (uint32_t c = 0; c < ch_limit; c++) {
                printf("CH%u:%+8.4fV ", c, volts_buf[f * info->ch_count + c]);
            }
            printf("\n");
        }
    }
}

/* ============================================================================
 * 5. Непрерывное потоковое считывание АЦП
 * ============================================================================ */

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
    if (dev->last_error == X502_ERR_OK) {
        if (out_values != NULL) {
            *out_values = proc_cnt;
        }
        uint32_t ch_cnt = dev->lch_count;
        if (ch_cnt > 0 && ch_cnt <= STAND_MAX_CHANNELS && proc_cnt >= ch_cnt) {
            uint32_t full_frames = proc_cnt / ch_cnt;
            uint32_t base = (full_frames - 1U) * ch_cnt;
            for (uint32_t c = 0; c < ch_cnt; c++) {
                dev->last_volts[c] = volts_buf[base + c];
            }
            dev->has_last_volts     = true;
            dev->last_block_frames  = full_frames;
            dev->last_block_samples = proc_cnt;
            dev->last_block_bytes   = proc_cnt * (uint32_t)sizeof(uint32_t);
            dev->total_frames_read += full_frames;
        }
    }
    return dev->last_error;
}

int E502_StandStreamReadBlock(E502_StandDevice *dev, double *volts_buf, uint32_t max_samples,
                              uint32_t frames_per_ch, uint32_t tout_ms, E502_BlockInfo *out_info) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (volts_buf == NULL) {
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
    if (dev->lch_count == 0 || dev->lch_count > STAND_MAX_CHANNELS) {
        dev->last_error = X502_ERR_INVALID_LTABLE_SIZE;
        return dev->last_error;
    }

    uint32_t req_frames = (frames_per_ch == 0)
                              ? ((dev->block_frames > 0) ? dev->block_frames : E502_DEFAULT_BLOCK_FRAMES)
                              : frames_per_ch;
    if (req_frames == 0 || req_frames > E502_MAX_BLOCK_FRAMES) {
        dev->last_error = E502_STAND_ERR_BLOCK_SIZE;
        return dev->last_error;
    }
    return read_block_from_active_stream(dev, volts_buf, max_samples, req_frames, tout_ms, out_info);
}

int E502_StandStreamRun(E502_StandDevice *dev, uint32_t frames_per_ch, uint32_t max_blocks,
                        uint32_t tout_ms, E502_StreamBlockCallback callback, void *user_data) {
    if (dev == NULL) return X502_ERR_INVALID_POINTER;
    if (callback == NULL) {
        dev->last_error = X502_ERR_INVALID_POINTER;
        return dev->last_error;
    }
    if (!dev->is_connected || dev->hnd == NULL) {
        dev->last_error = X502_ERR_DEVICE_NOT_OPENED;
        return dev->last_error;
    }
    if (dev->lch_count == 0 || dev->lch_count > STAND_MAX_CHANNELS) {
        dev->last_error = X502_ERR_INVALID_LTABLE_SIZE;
        return dev->last_error;
    }

    uint32_t req_frames = (frames_per_ch == 0)
                              ? ((dev->block_frames > 0) ? dev->block_frames : E502_DEFAULT_BLOCK_FRAMES)
                              : frames_per_ch;
    if (req_frames == 0 || req_frames > E502_MAX_BLOCK_FRAMES) {
        dev->last_error = E502_STAND_ERR_BLOCK_SIZE;
        return dev->last_error;
    }

    uint32_t need_samples = req_frames * dev->lch_count;
    double *block_buf = (double *)malloc((size_t)need_samples * sizeof(double));
    if (block_buf == NULL) {
        dev->last_error = X502_ERR_MEMORY_ALLOC;
        return dev->last_error;
    }

    bool was_running = dev->stream_running;
    int err = X502_ERR_OK;
    if (!was_running) {
        err = E502_StandStreamStart(dev);
    }

    uint32_t blocks_done = 0;
    while (err == X502_ERR_OK) {
        E502_BlockInfo info;
        err = E502_StandStreamReadBlock(dev, block_buf, need_samples, req_frames, tout_ms, &info);
        if (err != X502_ERR_OK) {
            break;
        }
        bool keep_going = callback(dev, &info, block_buf, user_data);
        blocks_done++;
        if (!keep_going || (max_blocks > 0 && blocks_done >= max_blocks)) {
            break;
        }
    }

    if (!was_running && dev->stream_running) {
        int stop_err = E502_StandStreamStop(dev);
        if (err == X502_ERR_OK && stop_err != X502_ERR_OK) {
            err = stop_err;
        }
        dev->last_error = err;
    }

    free(block_buf);
    return err;
}

/* ============================================================================
 * 6. ЦАП, индикация, характеристики разрядности/диапазонов и ошибки
 * ============================================================================ */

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

double E502_StandGetRangeVolts(uint32_t range) {
    switch (range) {
        case X502_ADC_RANGE_10: return 10.0;
        case X502_ADC_RANGE_5:  return 5.0;
        case X502_ADC_RANGE_2:  return 2.0;
        case X502_ADC_RANGE_1:  return 1.0;
        case X502_ADC_RANGE_05: return 0.5;
        case X502_ADC_RANGE_02: return 0.2;
        default:                return 0.0;
    }
}

double E502_StandGetLsbVolts(uint32_t range) {
    double vmax = E502_StandGetRangeVolts(range);
    if (vmax <= 0.0) return 0.0;
    return (2.0 * vmax) / (double)(1UL << E502_ADC_BIT_DEPTH);
}

const char* E502_StandModeStr(uint32_t mode) {
    switch (mode) {
        case X502_LCH_MODE_COMM: return "COMM";
        case X502_LCH_MODE_DIFF: return "DIFF";
        case X502_LCH_MODE_ZERO: return "ZERO";
        default:                 return "UNKNOWN";
    }
}

const char* E502_StandRangeStr(uint32_t range) {
    switch (range) {
        case X502_ADC_RANGE_10: return "+/-10 V";
        case X502_ADC_RANGE_5:  return "+/-5 V";
        case X502_ADC_RANGE_2:  return "+/-2 V";
        case X502_ADC_RANGE_1:  return "+/-1 V";
        case X502_ADC_RANGE_05: return "+/-0.5 V";
        case X502_ADC_RANGE_02: return "+/-0.2 V";
        default:                return "UNKNOWN";
    }
}

const char* E502_StandErrorStr(int32_t err) {
    switch (err) {
        case E502_STAND_ERR_DAC_RANGE:
            return "DAC voltage out of range (-5.0..+5.0 V)";
        case E502_STAND_ERR_BLOCK_SIZE:
            return "Invalid block length (must be 1..65536 frames/ch)";
        case E502_STAND_ERR_BIT_DEPTH:
            return "Unsupported ADC bit depth (E-502 hardware ADC is 16-bit)";
        case E502_STAND_ERR_NO_DATA:
            return "No ADC measurements available yet";
        default:
            return X502_GetErrorString(err);
    }
}

const char* E502_StandGetErrorStr(const E502_StandDevice *dev) {
    if (dev == NULL) return "Invalid device pointer (NULL)";
    return E502_StandErrorStr(dev->last_error);
}
