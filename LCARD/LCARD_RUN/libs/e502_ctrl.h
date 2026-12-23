#ifndef E502_CTRL_H
#define E502_CTRL_H

/**
 * @file e502_ctrl.h
 * @brief Высокоуровневый программный интерфейс управления модулем сбора данных L-Card E-502.
 *
 * ============================================================================
 * НАЗНАЧЕНИЕ И ВОЗМОЖНОСТИ МОДУЛЯ
 * ============================================================================
 * Модуль предоставляет безопасную и удобную обёртку над драйвером L-Card X502/E502 SDK
 * для решения задач многоканального сбора аналоговых данных:
 *   1. Подключение к модулю E-502 по USB 2.0 и Ethernet (TCP/IP), сканирование шины USB.
 *   2. Считывание с одного и более каналов (базовый режим задания 1..4 канала,
 *      поддержка стенда до STAND_MAX_CHANNELS = 32 каналов, аппаратный предел ПЛИС — 256).
 *   3. Измерение текущего напряжения (по одному каналу, по всем каналам сразу, а также
 *      неблокирующий доступ к последним измеренным значениям во время потока).
 *   4. Настройка размера (длины) блока, синхронное считывание блока заданной длины,
 *      подсчёт фактического размера блока (кадры, отсчёты, байты, длительность),
 *      статистики по каналам (текущее/MIN/MAX/AVG/RMS) и наглядное отображение.
 *   5. Непрерывное потоковое считывание АЦП — как на уровне «сырых» буферов
 *      (E502_StandStreamStart / Read / Stop), так и на уровне готовых блоков
 *      с функцией обратного вызова (E502_StandStreamReadBlock / E502_StandStreamRun).
 *   6. Управление 16-разрядным двухканальным ЦАП (-5.0..+5.0 В) и светодиодом LED1.
 *
 * ============================================================================
 * ИСПОЛЬЗУЕМЫЕ БИБЛИОТЕКИ И ЗАВИСИМОСТИ
 * ============================================================================
 * 1. Библиотека L-Card X502 API:
 *    - Заголовок: "x502api.h"
 *    - Библиотека: x502api.dll (Windows) / libx502api.so (Linux)
 *    - Назначение: создание/удаление дескриптора (X502_Create, X502_Close, X502_Free),
 *      паспорт прибора (X502_GetDevInfo), режим ПЛИС (X502_SetMode), логическая таблица
 *      (X502_SetLChannelCount, X502_SetLChannel), подтяжка цифровых входов (X502_SetDigInPullup),
 *      частота АЦП (X502_SetAdcFreq), запись конфигурации (X502_Configure),
 *      одиночный кадр (X502_AsyncGetAdcFrame), синхронный поток (X502_StreamsEnable,
 *      X502_StreamsDisable, X502_StreamsStart, X502_StreamsStop, X502_Recv, X502_ProcessAdcData),
 *      ЦАП (X502_AsyncOutDac), индикация (X502_LedBlink), тексты ошибок (X502_GetErrorString).
 *
 * 2. Библиотека L-Card E502 API:
 *    - Заголовок: "e502api.h"
 *    - Библиотека: e502api.dll (Windows) / libe502api.so (Linux)
 *    - Назначение: поиск и открытие E-502 по USB и Ethernet
 *      (E502_UsbGetSerialList, E502_OpenUsb, E502_OpenByIpAddr).
 *    - Примечание: при сборке со стендовым мостом e502_sim.c динамические библиотеки
 *      x502api.dll и e502api.dll загружаются автоматически через Win32 LoadLibrary;
 *      если драйвер L-Card не установлен, прозрачно работает виртуальный имитатор E-502.
 *
 * 3. Стандартные библиотеки языка C (C99 / C11):
 *    - <stdint.h>  — типы фиксированной ширины (uint32_t, int32_t, uint64_t).
 *    - <stdbool.h> — логический тип bool (true / false).
 *    - <stddef.h>  — тип size_t и макрос NULL.
 *    - <math.h>    — проверка конечности isfinite(), расчёт СКЗ sqrt() (линковка: -lm).
 *    - <string.h>  — работа с памятью и строками (memset, memcpy).
 *    - <stdlib.h>  — динамический буфер для непрерывного сбора (malloc, free).
 *    - <stdio.h>   — форматирование и вывод сводки блока (snprintf, printf).
 *
 * ============================================================================
 * АППАРАТНЫЕ ХАРАКТЕРИСТИКИ МОДУЛЯ L-CARD E-502
 * ============================================================================
 *   - Разрядность АЦП:          16 бит (E502_ADC_BIT_DEPTH = 16);
 *                               потоковое слово X502_Recv: 32 бита (24-битный знаковый код,
 *                               максимум шкалы X502_ADC_SCALE_CODE_MAX = 6 000 000).
 *   - Опорная частота АЦП:      2 000 000 Гц (2 МГц); делитель 1 .. 1 048 576.
 *   - Частота кадров (на канал):f_frame <= f_acq / ch_count (при 4 каналах до 500 кГц/канал).
 *   - Число каналов:            до 32 с общей землёй (COMM: 0..31) или до 16 дифф. (DIFF: 0..15).
 *   - Поддиапазоны АЦП и цена младшего разряда (МЗР = 2 * Vmax / 2^16):
 *       X502_ADC_RANGE_10 (0): +/-10.0 В  (МЗР ~ 0.30518 мВ)
 *       X502_ADC_RANGE_5  (1): +/-5.0  В  (МЗР ~ 0.15259 мВ)
 *       X502_ADC_RANGE_2  (2): +/-2.0  В  (МЗР ~ 0.06104 мВ)
 *       X502_ADC_RANGE_1  (3): +/-1.0  В  (МЗР ~ 0.03052 мВ)
 *       X502_ADC_RANGE_05 (4): +/-0.5  В  (МЗР ~ 0.01526 мВ)
 *       X502_ADC_RANGE_02 (5): +/-0.2  В  (МЗР ~ 0.00610 мВ)
 *   - Разрядность ЦАП:          16 бит (2 канала: X502_DAC_CH1 = 0, X502_DAC_CH2 = 1, +/-5.0 В).
 *
 * ============================================================================
 * ПРИМЕР ИСПОЛЬЗОВАНИЯ: НОМЕРА КАНАЛОВ, ЧАСТОТА ДИСКРЕТИЗАЦИИ, РАЗРЯДНОСТЬ, ДЛИНА БЛОКА
 * ============================================================================
 * @code
 * #include <stdio.h>
 * #include "e502_ctrl.h"
 *
 * // Обработчик каждого блока при непрерывном считывании
 * static bool on_block(const E502_StandDevice *dev, const E502_BlockInfo *info,
 *                      const double *volts, void *user_data) {
 *     uint32_t *counter = (uint32_t *)user_data;
 *     (*counter)++;
 *     printf("\n--- Непрерывный блок #%u ---\n", *counter);
 *     E502_StandPrintBlock(dev, info, volts, 3); // Размер блока + текущие напряжения + 3 кадра
 *     return (*counter < 5); // Считать 5 блоков и остановиться (для бесконечного: return true)
 * }
 *
 * int example_4ch_acquisition(void) {
 *     E502_StandDevice dev;
 *     E502_StandInitStruct(&dev);
 *
 *     // 1. Подключение к первому найденному модулю E-502 по USB
 *     if (E502_StandConnectUSB(&dev, NULL) != X502_ERR_OK) {
 *         printf("Ошибка подключения: %s\n", E502_StandGetErrorStr(&dev));
 *         return -1;
 *     }
 *
 *     // 2. Задание параметров:
 *     //    - Каналы:               4 канала (физические входы 0, 1, 2, 3)
 *     //    - Частота дискретизации:1000.0 Гц на канал (суммарно 4000 отсчётов/с)
 *     //    - Разрядность АЦП:      16 бит (E502_ADC_BIT_DEPTH)
 *     //    - Длина блока:          256 кадров на канал (= 1024 отсчёта = 4096 байт)
 *     E502_AcqParams cfg = {0};
 *     cfg.channel_count   = 4;
 *     cfg.phy_channels[0] = 0;
 *     cfg.phy_channels[1] = 1;
 *     cfg.phy_channels[2] = 2;
 *     cfg.phy_channels[3] = 3;
 *     cfg.mode            = X502_LCH_MODE_COMM;    // Общая земля (0..31)
 *     cfg.range           = X502_ADC_RANGE_10;     // Диапазон +/-10 В
 *     cfg.avg             = 1;                     // Без доп. усреднения
 *     cfg.sample_rate_hz  = 1000.0;                // Частота дискретизации, Гц
 *     cfg.bit_depth       = E502_ADC_BIT_DEPTH;    // Разрядность 16 бит
 *     cfg.block_length    = 256;                   // Длина блока (кадров/канал)
 *
 *     if (E502_StandConfigureAcq(&dev, &cfg) != X502_ERR_OK) {
 *         printf("Ошибка настройки: %s\n", E502_StandGetErrorStr(&dev));
 *         E502_StandDisconnect(&dev);
 *         return -1;
 *     }
 *
 *     // 3. Считывание текущего напряжения (1 канал и все 4 канала)
 *     double v0 = 0.0;
 *     E502_StandReadVoltage(&dev, 0, &v0, 500);
 *     printf("Текущее напряжение CH0: %+.4f В (разрядность %u бит, МЗР %.5f В)\n",
 *            v0, E502_ADC_BIT_DEPTH, E502_StandGetLsbVolts(X502_ADC_RANGE_10));
 *
 *     double cur_v[4] = {0};
 *     uint32_t ch_cnt = 0;
 *     E502_StandReadVoltages(&dev, cur_v, 4, &ch_cnt, 500);
 *     for (uint32_t c = 0; c < ch_cnt; c++) {
 *         printf("  CH%u = %+.4f В\n", c, cur_v[c]);
 *     }
 *
 *     // 4. Считывание одного блока длиной 256 кадров и отображение его размера
 *     double block_volts[256 * 4];
 *     E502_BlockInfo info;
 *     if (E502_StandReadBlock(&dev, block_volts, 256 * 4, 256, 1000, &info) == X502_ERR_OK) {
 *         E502_StandPrintBlock(&dev, &info, block_volts, 5);
 *     }
 *
 *     // 5. Непрерывное считывание блоками по 256 кадров (5 блоков подряд)
 *     uint32_t blocks_done = 0;
 *     E502_StandStreamRun(&dev, 256, 5, 1000, on_block, &blocks_done);
 *
 *     E502_StandDisconnect(&dev);
 *     return 0;
 * }
 * @endcode
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "x502api.h"
#include "e502api.h"

/* ============================================================================
 * Константы стенда, аппаратные параметры и коды ошибок обёртки
 * ============================================================================ */

#define STAND_MAX_CHANNELS        32          /**< Максимум логических каналов стенда (API ПЛИС: до 256) */
#define E502_TASK_MAX_CHANNELS    4U          /**< Типовой предел задания преподавателя: 1..4 канала */
#define E502_ADC_BIT_DEPTH        16U         /**< Аппаратная разрядность АЦП модуля L-Card E-502, бит */
#define E502_ADC_RAW_WORD_BITS    32U         /**< Размер сырого слова потока X502_Recv, бит (24-бит код) */
#define E502_DAC_BIT_DEPTH        16U         /**< Аппаратная разрядность ЦАП модуля L-Card E-502, бит */
#define E502_DEFAULT_BLOCK_FRAMES 256U        /**< Длина блока по умолчанию (кадров на 1 канал) */
#define E502_MAX_BLOCK_FRAMES     65536U      /**< Максимальная длина одного блока (кадров на 1 канал) */
#define E502_STAND_MAGIC          0x45353032U /**< Сигнатура инициализированной структуры ('E502') */

/* Коды ошибок уровня обёртки стенда (не пересекаются с кодами X502_ERR_*) */
#define E502_STAND_ERR_DAC_RANGE  (-1001) /**< Напряжение ЦАП вне [-5.0; +5.0] В или NaN/Inf */
#define E502_STAND_ERR_BLOCK_SIZE (-1002) /**< Недопустимая длина блока (0 или > E502_MAX_BLOCK_FRAMES) */
#define E502_STAND_ERR_BIT_DEPTH  (-1003) /**< Неподдерживаемая разрядность АЦП (для E-502: 0 или 16 бит) */
#define E502_STAND_ERR_NO_DATA    (-1004) /**< Нет ранее измеренных данных (не выполнялось чтение АЦП) */

/* ============================================================================
 * Структуры данных стенда
 * ============================================================================ */

/**
 * @brief Настройки одного слота логической таблицы АЦП.
 */
typedef struct {
    uint32_t phy_ch; /**< Физический вход: 0..31 (COMM/ZERO) или 0..15 (DIFF) */
    uint32_t mode;   /**< Режим измерения t_x502_lch_mode: 0=COMM, 1=DIFF, 2=ZERO */
    uint32_t range;  /**< Диапазон t_x502_adc_range: 0=±10В, 1=±5В, 2=±2В, 3=±1В, 4=±0.5В, 5=±0.2В */
    uint32_t avg;    /**< Аппаратное усреднение в ПЛИС: 0 (по умолчанию=1) или 1..128 */
} E502_ChannelConfig;

/**
 * @brief Сводные параметры сбора данных (каналы, частота дискретизации, разрядность, длина блока).
 *
 * Используется в E502_StandConfigureAcq() для быстрой настройки всех параметров одним вызовом
 * и в E502_StandGetAcqParams() для считывания фактических аппаратных параметров.
 */
typedef struct {
    uint32_t channel_count;                   /**< Число активных каналов: 1..4 (до STAND_MAX_CHANNELS = 32) */
    uint32_t phy_channels[STAND_MAX_CHANNELS];/**< Номера физ. входов для LCH[0..channel_count-1] */
    uint32_t mode;                            /**< Общий режим измерения: X502_LCH_MODE_COMM/DIFF/ZERO */
    uint32_t range;                           /**< Общий диапазон: X502_ADC_RANGE_10..X502_ADC_RANGE_02 */
    uint32_t avg;                             /**< Аппаратное усреднение: 0 или 1..128 */
    double   sample_rate_hz;                  /**< Частота дискретизации на канал (f_frame), Гц (> 0) */
    double   acq_rate_hz;                     /**< Частота преобразований АЦП (f_acq), Гц (0 = авто 2 МГц) */
    uint32_t bit_depth;                       /**< Разрядность АЦП: 0 (авто) или 16 (E502_ADC_BIT_DEPTH) */
    uint32_t block_length;                    /**< Длина блока (кадров на 1 канал): 1..E502_MAX_BLOCK_FRAMES */
    double   lsb_volts;                       /**< [out] Цена младшего разряда 16-бит АЦП, В (вычисляется) */
} E502_AcqParams;

/**
 * @brief Метаданные и статистика считанного блока АЦП.
 *
 * Заполняется функциями E502_StandReadBlock() и E502_StandStreamReadBlock().
 * Позволяет мгновенно отобразить фактический размер блока (в кадрах, отсчётах, байтах и секундах),
 * разрядность, частоту дискретизации и текущее напряжение каждого канала.
 */
typedef struct {
    uint32_t ch_count;                           /**< Число каналов в блоке (1..STAND_MAX_CHANNELS) */
    uint32_t frames_requested;                   /**< Запрошенная длина блока (кадров на канал) */
    uint32_t frames_read;                        /**< Фактически считано полных кадров на канал */
    uint32_t samples_read;                       /**< Всего считано отсчётов: frames_read * ch_count */
    uint32_t raw_bytes;                          /**< Размер сырого блока (32-бит слов) в байтах */
    uint32_t volts_bytes;                        /**< Размер обработанного блока (double) в байтах */
    uint32_t adc_bits;                           /**< Аппаратная разрядность АЦП (16 бит для E-502) */
    double   sample_rate_hz;                     /**< Фактическая частота дискретизации на канал, Гц */
    double   acq_rate_hz;                        /**< Фактическая частота преобразований АЦП, Гц */
    double   duration_sec;                       /**< Длительность считанного блока, с */
    double   current_volts[STAND_MAX_CHANNELS];  /**< Текущее (последнее в блоке) напряжение канала, В */
    double   min_volts[STAND_MAX_CHANNELS];      /**< Минимальное напряжение канала в блоке, В */
    double   max_volts[STAND_MAX_CHANNELS];      /**< Максимальное напряжение канала в блоке, В */
    double   avg_volts[STAND_MAX_CHANNELS];      /**< Среднее напряжение канала в блоке, В */
    double   rms_volts[STAND_MAX_CHANNELS];      /**< Действующее (СКЗ / RMS) напряжение канала, В */
} E502_BlockInfo;

/**
 * @brief Полный контекст устройства стенда (используется в библиотеке, CLI и GUI).
 */
typedef struct {
    t_x502_hnd hnd;                                  /**< Описатель модуля L-Card (из x502api.h) */
    t_x502_info dev_info;                            /**< Паспортная информация о модуле */
    bool is_connected;                               /**< true, если соединение с модулем открыто */
    bool config_dirty;                               /**< true, если настройки ещё не записаны в ПЛИС */
    bool stream_running;                             /**< true, если запущен синхронный поток сбора АЦП */
    uint32_t lch_count;                              /**< Количество активных логических каналов (1..32) */
    E502_ChannelConfig lch_cfg[STAND_MAX_CHANNELS];  /**< Текущая конфигурация логической таблицы */
    uint32_t pullups_mask;                           /**< Маска подтягивающих резисторов (0x00..0x3C) */
    double adc_freq_acq;                             /**< Фактическая частота преобразований АЦП (f_acq), Гц */
    double adc_freq_frame;                           /**< Фактическая частота кадров на канал (f_frame), Гц */
    double dac_volts[2];                             /**< Последние установленные напряжения ЦАП1 и ЦАП2, В */
    int32_t last_error;                              /**< Код последней ошибки (X502_ERR_* / E502_STAND_ERR_*) */
    uint32_t init_magic;                             /**< Маркер инициализации E502_STAND_MAGIC */
    uint32_t block_frames;                           /**< Настроенная длина блока (кадров на канал) */
    uint32_t last_block_frames;                      /**< Размер последнего считанного блока (кадров/канал) */
    uint32_t last_block_samples;                     /**< Всего отсчётов в последнем считанном блоке */
    uint32_t last_block_bytes;                       /**< Размер последнего блока сырых слов, байт */
    uint64_t total_frames_read;                      /**< Суммарное число кадров, считанных за сеанс */
    double last_volts[STAND_MAX_CHANNELS];           /**< Последние измеренные (текущие) напряжения, В */
    bool has_last_volts;                             /**< true после первого успешного чтения АЦП */
} E502_StandDevice;

/**
 * @brief Функция обратного вызова для непрерывного блочного сбора E502_StandStreamRun().
 *
 * Вызывается после приёма каждого очередного блока данных.
 *
 * @param[in] dev                Указатель на контекст устройства.
 * @param[in] info               Указатель на сводку считанного блока (размер, частота, текущие U, статистика).
 * @param[in] volts_interleaved  Буфер напряжений в Вольтах длиной info->samples_read элементов
 *                               в чередующемся порядке [frame * ch_count + ch].
 * @param[in] user_data          Произвольный пользовательский указатель, переданный в E502_StandStreamRun().
 * @return true — продолжить непрерывное считывание следующего блока;
 *         false — корректно завершить непрерывный сбор и остановить поток.
 */
typedef bool (*E502_StreamBlockCallback)(const E502_StandDevice *dev,
                                         const E502_BlockInfo *info,
                                         const double *volts_interleaved,
                                         void *user_data);


/* ============================================================================
 * 1. Инициализация структуры и управление соединением с модулем E-502
 * ============================================================================ */

/**
 * @brief Инициализирует структуру контекста устройства значениями по умолчанию.
 *
 * Обнуляет память структуры и задаёт безопасные значения по умолчанию:
 *   - lch_count = 1;
 *   - все 32 слота lch_cfg[i]: phy_ch = i % 32, mode = X502_LCH_MODE_COMM (0),
 *     range = X502_ADC_RANGE_10 (0, +/-10 В), avg = 0;
 *   - pullups_mask = 0x00;
 *   - adc_freq_acq = 2 000 000.0 Гц, adc_freq_frame = 1000.0 Гц;
 *   - block_frames = E502_DEFAULT_BLOCK_FRAMES (256 кадров/канал);
 *   - config_dirty = true, has_last_volts = false, init_magic = E502_STAND_MAGIC.
 * Перед повторной инициализацией уже подключённого устройства вызовите E502_StandDisconnect(dev).
 *
 * @note Библиотеки и вызовы: стандартная библиотека C (<string.h>: memset);
 *       константы X502_* из "x502api.h". К драйверу не обращается.
 *
 * @param[in,out] dev  Указатель на структуру E502_StandDevice.
 *                     Допустимые значения: валидный указатель на структуру или NULL (игнорируется).
 */
void E502_StandInitStruct(E502_StandDevice *dev);

/**
 * @brief Сканирует шину USB и получает список серийных номеров подключённых модулей E-502.
 *
 * @note Библиотеки и вызовы: "e502api.h" (e502api.dll / libe502api.so) -> E502_UsbGetSerialList();
 *       "x502api.h" (константы X502_SERIAL_SIZE = 32, X502_ERR_*).
 *
 * @param[out] serials      Двумерный буфер строк [max_count][X502_SERIAL_SIZE] для записи
 *                          нуль-терминированных серийных номеров.
 *                          Допустимые значения: валидный указатель при max_count > 0;
 *                          NULL допускается только при max_count == 0 (для подсчёта модулей).
 * @param[in]  max_count    Максимальное количество серийных номеров в буфере serials.
 *                          Допустимые значения: 0 .. 256 (0 — вернуть только общее число в found_count).
 * @param[out] found_count  Указатель для записи числа найденных устройств (при max_count > 0 —
 *                          число записанных в serials; при max_count == 0 — общее число на шине).
 *                          Допустимые значения: валидный указатель или NULL.
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7), если serials == NULL при max_count > 0;
 *         иной отрицательный код ошибки X502_ERR_* от драйвера.
 */
int E502_StandListUSB(char serials[][X502_SERIAL_SIZE], uint32_t max_count, uint32_t *found_count);

/**
 * @brief Открывает соединение с модулем E-502 по USB 2.0, считывает паспорт и настраивает ПЛИС.
 *
 * При наличии ранее открытого соединения автоматически закрывает его (E502_StandDisconnect),
 * затем сбрасывает структуру через E502_StandInitStruct(), создаёт дескриптор, открывает прибор,
 * читает паспортные данные в dev->dev_info и применяет начальную конфигурацию ПЛИС.
 * При сбое на любом этапе гарантированно освобождает дескриптор без утечек.
 *
 * @note Библиотеки и вызовы:
 *       - "x502api.h" (x502api.dll / libx502api.so): X502_Create(), X502_GetDevInfo(),
 *         X502_Close(), X502_Free() + вызовы внутри E502_StandApplyConfig();
 *       - "e502api.h" (e502api.dll / libe502api.so): E502_OpenUsb().
 *
 * @param[in,out] dev     Указатель на контекст E502_StandDevice (не NULL).
 * @param[in]     serial  Строка с серийным номером целевого прибора (до 31 символа, например "E502-SIM-0001").
 *                        Допустимые значения: NULL или "" — автоподключение к первому найденному модулю USB;
 *                        либо конкретный серийный номер из E502_StandListUSB().
 * @return X502_ERR_OK (0) при успешном подключении;
 *         X502_ERR_INVALID_POINTER (-7) при dev == NULL;
 *         X502_ERR_MEMORY_ALLOC (-2) при нехватке памяти для дескриптора;
 *         X502_ERR_DEVICE_NOT_FOUND (-4) если прибор не найден;
 *         X502_ERR_DEVICE_ACCESS_DENIED (-5) если прибор занят другим процессом;
 *         X502_ERR_FPGA_NOT_LOADED (-33) или иной код ошибки X502_ERR_*.
 */
int E502_StandConnectUSB(E502_StandDevice *dev, const char *serial);

/**
 * @brief Открывает сетевое соединение с модулем E-502 по Ethernet (TCP/IP) и настраивает ПЛИС.
 *
 * Выполняет безопасное переподключение, создание дескриптора, установку TCP-сессии,
 * чтение dev->dev_info и транзакционную запись конфигурации в ПЛИС.
 *
 * @note Библиотеки и вызовы:
 *       - "x502api.h" (x502api.dll / libx502api.so): X502_Create(), X502_GetDevInfo(),
 *         X502_Close(), X502_Free() + вызовы внутри E502_StandApplyConfig();
 *       - "e502api.h" (e502api.dll / libe502api.so): E502_OpenByIpAddr().
 *
 * @param[in,out] dev      Указатель на контекст E502_StandDevice (не NULL).
 * @param[in]     ip_addr  IPv4-адрес прибора в хост-порядке байт (например, для 192.168.1.100:
 *                         (192U << 24) | (168U << 16) | (1U << 8) | 100U = 0xC0A80164).
 *                         Допустимые значения: ненулевой 32-битный IPv4-адрес (при 0 -> HOST_UNREACHABLE).
 * @param[in]     tout_ms  Таймаут ожидания установки TCP-соединения, миллисекунды.
 *                         Допустимые значения: > 0, рекомендуется 500 .. 5000 мс.
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7) при dev == NULL;
 *         X502_ERR_MEMORY_ALLOC (-2), X502_ERR_HOST_UNREACHABLE (-154),
 *         X502_ERR_CONNECTION_TOUT (-148) или иной код X502_ERR_*.
 */
int E502_StandConnectIP(E502_StandDevice *dev, uint32_t ip_addr, uint32_t tout_ms);

/**
 * @brief Останавливает активный поток, закрывает соединение и освобождает дескриптор t_x502_hnd.
 *
 * Функция идемпотентна: повторный вызов для уже отключённого устройства или NULL безопасен.
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) ->
 *       X502_StreamsStop(), X502_StreamsDisable(), X502_Close(), X502_Free().
 *
 * @param[in,out] dev  Указатель на контекст устройства (валидный указатель или NULL).
 */
void E502_StandDisconnect(E502_StandDevice *dev);


/* ============================================================================
 * 2. Настройка каналов (1..4 и до 32), частоты, разрядности, размера блока и ПЛИС
 * ============================================================================ */

/**
 * @brief Быстрая настройка от 1 до 32 каналов (типовой режим задания: 1..4 канала) одним вызовом.
 *
 * Последовательно устанавливает количество каналов, параметры каждого канала,
 * частоту дискретизации на канал (при f_frame > 0) и сразу записывает конфигурацию
 * в регистры ПЛИС вызовом E502_StandApplyConfig().
 *
 * @note Библиотеки и вызовы:
 *       - "x502api.h" (x502api.dll / libx502api.so): X502_SetMode(), X502_SetLChannelCount(),
 *         X502_SetLChannel(), X502_SetDigInPullup(), X502_SetAdcFreq(), X502_Configure();
 *       - <math.h> (-lm): isfinite().
 *
 * @param[in,out] dev           Указатель на подключённый контекст E502_StandDevice (не NULL).
 * @param[in]     ch_count      Количество активных каналов.
 *                              Допустимые значения: 1 .. STAND_MAX_CHANNELS (1..32; по заданию 1..4).
 * @param[in]     phy_channels  Массив номеров физических входов длиной ch_count (или NULL).
 *                              Допустимые значения:
 *                              - NULL — автоназначение физических входов 0, 1, ..., ch_count-1;
 *                              - массив из ch_count элементов: 0..31 для COMM/ZERO, 0..15 для DIFF.
 * @param[in]     mode          Режим подключения всех каналов (t_x502_lch_mode):
 *                              - X502_LCH_MODE_COMM (0) — общая земля (32 канала: 0..31);
 *                              - X502_LCH_MODE_DIFF (1) — дифференциальный (16 каналов: 0..15);
 *                              - X502_LCH_MODE_ZERO (2) — калибровка собственного нуля.
 * @param[in]     range         Диапазон входного напряжения (t_x502_adc_range):
 *                              - X502_ADC_RANGE_10 (0) — +/-10 В;
 *                              - X502_ADC_RANGE_5  (1) — +/-5 В;
 *                              - X502_ADC_RANGE_2  (2) — +/-2 В;
 *                              - X502_ADC_RANGE_1  (3) — +/-1 В;
 *                              - X502_ADC_RANGE_05 (4) — +/-0.5 В;
 *                              - X502_ADC_RANGE_02 (5) — +/-0.2 В.
 * @param[in]     avg           Коэффициент аппаратного усреднения в ПЛИС:
 *                              - 0 — по умолчанию (эквивалентно 1, без усреднения);
 *                              - 1 .. 128 (X502_LCH_AVG_SIZE_MAX).
 * @param[in]     f_frame       Желаемая частота дискретизации на один канал, Гц.
 *                              Допустимые значения: > 0.0 (до 2 000 000.0 / (ch_count * max(1, avg)));
 *                              если передано 0.0 — сохраняется текущая частота dev->adc_freq_frame.
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31),
 *         X502_ERR_INVALID_LTABLE_SIZE (-102), X502_ERR_INVALID_LCH_MODE (-105),
 *         X502_ERR_INVALID_LCH_PHY_NUMBER (-106), X502_ERR_INVALID_LCH_RANGE (-104),
 *         X502_ERR_INVALID_LCH_AVG_SIZE (-107), X502_ERR_INVALID_ADC_FREQ_DIV (-108).
 */
int E502_StandSetupChannels(E502_StandDevice *dev, uint32_t ch_count, const uint32_t *phy_channels,
                            uint32_t mode, uint32_t range, uint32_t avg, double f_frame);

/**
 * @brief Настраивает сбор данных по единой структуре параметров (каналы, частота, разрядность, длина блока).
 *
 * Проверяет все поля структуры E502_AcqParams (включая соответствие разрядности E-502 = 16 бит
 * и допустимость длины блока), конфигурирует логическую таблицу, частоту АЦП, размер блока
 * и транзакционно применяет настройки в ПЛИС.
 *
 * @note Библиотеки и вызовы:
 *       - "x502api.h" (x502api.dll / libx502api.so): X502_SetMode(), X502_SetLChannelCount(),
 *         X502_SetLChannel(), X502_SetDigInPullup(), X502_SetAdcFreq(), X502_Configure();
 *       - <math.h> (-lm): isfinite().
 *
 * @param[in,out] dev     Указатель на подключённый контекст E502_StandDevice (не NULL).
 * @param[in]     params  Указатель на структуру E502_AcqParams (не NULL). Допустимые значения полей:
 *                        - channel_count:  1 .. STAND_MAX_CHANNELS (1..32; типовое задание 1..4);
 *                        - phy_channels[]: 0..31 (COMM/ZERO) или 0..15 (DIFF);
 *                        - mode:           0 (COMM), 1 (DIFF), 2 (ZERO);
 *                        - range:          0 (+/-10В) .. 5 (+/-0.2В);
 *                        - avg:            0 или 1..128;
 *                        - sample_rate_hz: > 0.0 (частота дискретизации на канал, Гц);
 *                        - acq_rate_hz:    0.0 (авто 2 МГц) или > 0.0 (частота АЦП, Гц);
 *                        - bit_depth:      0 (авто = 16) или 16 (E502_ADC_BIT_DEPTH);
 *                        - block_length:   0 (сохранить текущую) или 1 .. E502_MAX_BLOCK_FRAMES (65536).
 * @return X502_ERR_OK (0) при успехе;
 *         E502_STAND_ERR_BIT_DEPTH (-1003) при bit_depth != 0 и != 16;
 *         E502_STAND_ERR_BLOCK_SIZE (-1002) при block_length > E502_MAX_BLOCK_FRAMES;
 *         либо код ошибки валидации / драйвера X502_ERR_*.
 */
int E502_StandConfigureAcq(E502_StandDevice *dev, const E502_AcqParams *params);

/**
 * @brief Возвращает текущие фактические параметры сбора (каналы, частота, разрядность, длина блока, МЗР).
 *
 * @note Библиотеки и вызовы: стандартная библиотека C (<string.h>: memset);
 *       константы "x502api.h". К драйверу не обращается (читает контекст dev).
 *
 * @param[in]  dev         Указатель на контекст E502_StandDevice (не NULL).
 * @param[out] out_params  Указатель на заполняемую структуру E502_AcqParams (не NULL).
 *                         Заполняются фактические channel_count, phy_channels[], mode, range, avg,
 *                         sample_rate_hz (= dev->adc_freq_frame), acq_rate_hz (= dev->adc_freq_acq),
 *                         bit_depth (= 16), block_length (= dev->block_frames), lsb_volts.
 * @return X502_ERR_OK (0) при успехе; X502_ERR_INVALID_POINTER (-7) при NULL-указателе.
 */
int E502_StandGetAcqParams(const E502_StandDevice *dev, E502_AcqParams *out_params);

/**
 * @brief Задаёт количество активных логических каналов в таблице опроса АЦП.
 *
 * Передаёт размер таблицы в описатель драйвера, сохраняет в dev->lch_count и выставляет
 * dev->config_dirty = true. Для записи в ПЛИС вызовите E502_StandApplyConfig().
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) -> X502_SetLChannelCount().
 *
 * @param[in,out] dev    Указатель на подключённый контекст устройства (не NULL).
 * @param[in]     count  Количество логических каналов.
 *                       Допустимые значения: 1 .. STAND_MAX_CHANNELS (1..32).
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7) при dev == NULL;
 *         X502_ERR_DEVICE_NOT_OPENED (-31) если модуль не подключён;
 *         X502_ERR_INVALID_LTABLE_SIZE (-102) при count == 0 или count > 32.
 */
int E502_StandSetChannelCount(E502_StandDevice *dev, uint32_t count);

/**
 * @brief Настраивает параметры одного слота логической таблицы АЦП с проверкой границ.
 *
 * Проверяет совместимость режима, физического канала, диапазона и усреднения,
 * передаёт слот в описатель драйвера, сохраняет в dev->lch_cfg[lch] и ставит dev->config_dirty = true.
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) -> X502_SetLChannel().
 *
 * @param[in,out] dev     Указатель на подключённый контекст устройства (не NULL).
 * @param[in]     lch     Индекс логического канала: 0 .. (dev->lch_count - 1), не более 31.
 * @param[in]     phy_ch  Номер физического аналогового входа АЦП:
 *                        - для X502_LCH_MODE_COMM (0): 0 .. 31 (относительно AGND);
 *                        - для X502_LCH_MODE_DIFF (1): 0 .. 15 (разность phy_ch и phy_ch + 16);
 *                        - для X502_LCH_MODE_ZERO (2): 0 .. 31 (обычно 0, собственный ноль).
 * @param[in]     mode    Режим подключения входа (t_x502_lch_mode):
 *                        - X502_LCH_MODE_COMM (0) — общая земля;
 *                        - X502_LCH_MODE_DIFF (1) — дифференциальный вход;
 *                        - X502_LCH_MODE_ZERO (2) — калибровка нуля.
 * @param[in]     range   Код входного поддиапазона АЦП (t_x502_adc_range):
 *                        - X502_ADC_RANGE_10 (0) — +/-10 В;
 *                        - X502_ADC_RANGE_5  (1) — +/-5 В;
 *                        - X502_ADC_RANGE_2  (2) — +/-2 В;
 *                        - X502_ADC_RANGE_1  (3) — +/-1 В;
 *                        - X502_ADC_RANGE_05 (4) — +/-0.5 В;
 *                        - X502_ADC_RANGE_02 (5) — +/-0.2 В.
 * @param[in]     avg     Коэффициент аппаратного усреднения в ПЛИС:
 *                        0 (по умолчанию = 1) или 1 .. 128 (X502_LCH_AVG_SIZE_MAX).
 *                        Снижает СКО случайного шума в sqrt(avg) раз.
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31),
 *         X502_ERR_INVALID_LCH_NUMBER (-103), X502_ERR_INVALID_LCH_MODE (-105),
 *         X502_ERR_INVALID_LCH_PHY_NUMBER (-106), X502_ERR_INVALID_LCH_RANGE (-104),
 *         X502_ERR_INVALID_LCH_AVG_SIZE (-107).
 */
int E502_StandConfigChannel(E502_StandDevice *dev, uint32_t lch, uint32_t phy_ch,
                            uint32_t mode, uint32_t range, uint32_t avg);

/**
 * @brief Задаёт битовую маску резисторов подтяжки (pull-up / pull-down) цифровых линий E-502.
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) -> X502_SetDigInPullup().
 *
 * @param[in,out] dev           Указатель на подключённый контекст устройства (не NULL).
 * @param[in]     pullups_mask  Битовая маска подтяжки (подмножество 0x3C из t_x502_pullups):
 *                              - 0x00 — все подтяжки отключены;
 *                              - X502_PULLUPS_DI_SYN1   (0x04) — подтяжка линии SYN1;
 *                              - X502_PULLUPS_DI_SYN2   (0x08) — подтяжка линии SYN2;
 *                              - X502_PULLDOWN_CONV_IN  (0x10) — подтяжка к 0 линии CONV_IN;
 *                              - X502_PULLDOWN_START_IN (0x20) — подтяжка к 0 линии START_IN.
 *                              Биты 0x01 (DI_H) и 0x02 (DI_L) поддерживаются только на L-502 и отклоняются.
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31),
 *         X502_ERR_INVALID_OP_FOR_IFACE (-32) при недопустимых битах маски.
 */
int E502_StandSetPullups(E502_StandDevice *dev, uint32_t pullups_mask);

/**
 * @brief Задаёт частоту преобразований АЦП (f_acq) и частоту дискретизации на канал (f_frame).
 *
 * Автоматически согласует f_acq с аппаратными ограничениями ПЛИС E-502 (делитель частоты
 * при аппаратном усреднении avg > 1 и 21-битная межкадровая задержка при низких f_frame),
 * сохраняет фактически установленные частоты в dev->adc_freq_acq и dev->adc_freq_frame
 * и выставляет dev->config_dirty = true.
 *
 * @note Библиотеки и вызовы:
 *       - "x502api.h" (x502api.dll / libx502api.so): X502_SetAdcFreq();
 *       - <math.h> (-lm): isfinite().
 *
 * @param[in,out] dev      Указатель на подключённый контекст устройства (не NULL).
 * @param[in]     f_acq    Желаемая частота преобразований АЦП, Гц.
 *                         Допустимые значения: конечное число > 0.0 (аппаратно ~1.91 Гц .. 2 000 000.0 Гц).
 * @param[in]     f_frame  Желаемая частота кадров (дискретизации на каждый канал), Гц.
 *                         Допустимые значения: конечное число > 0.0 (до f_acq / dev->lch_count).
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31),
 *         X502_ERR_INVALID_ADC_FREQ_DIV (-108) при неположительных или NaN/Inf частотах.
 */
int E502_StandSetAdcFreq(E502_StandDevice *dev, double f_acq, double f_frame);

/**
 * @brief Задаёт длину (размер) считываемого блока в кадрах на один канал.
 *
 * Общее число отсчётов в блоке равно (frames_per_ch * dev->lch_count),
 * а размер сырого блока в байтах равен (frames_per_ch * dev->lch_count * 4).
 *
 * @note Библиотеки и вызовы: только обновление поля контекста dev->block_frames (к драйверу не обращается).
 *
 * @param[in,out] dev            Указатель на контекст устройства (не NULL).
 * @param[in]     frames_per_ch  Длина блока в кадрах на один канал.
 *                               Допустимые значения: 1 .. E502_MAX_BLOCK_FRAMES (1 .. 65536),
 *                               например 64, 128, 256, 512, 1024, 4096.
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7) при dev == NULL;
 *         E502_STAND_ERR_BLOCK_SIZE (-1002) при frames_per_ch == 0 или > E502_MAX_BLOCK_FRAMES.
 */
int E502_StandSetBlockSize(E502_StandDevice *dev, uint32_t frames_per_ch);

/**
 * @brief Возвращает настроенный размер блока (в кадрах, в суммарных отсчётах и в байтах).
 *
 * @note Библиотеки и вызовы: стандартная библиотека C (<stdint.h>); к драйверу не обращается.
 *
 * @param[in]  dev                Указатель на контекст устройства (не NULL).
 * @param[out] out_frames_per_ch  [опционально, может быть NULL] Длина блока в кадрах на 1 канал.
 * @param[out] out_total_samples  [опционально, может быть NULL] Всего отсчётов: frames_per_ch * lch_count.
 * @param[out] out_raw_bytes      [опционально, может быть NULL] Размер сырого блока в байтах (total_samples * 4).
 * @return X502_ERR_OK (0) при успехе; X502_ERR_INVALID_POINTER (-7) при dev == NULL.
 */
int E502_StandGetBlockSize(const E502_StandDevice *dev, uint32_t *out_frames_per_ch,
                           uint32_t *out_total_samples, uint32_t *out_raw_bytes);

/**
 * @brief Транзакционно записывает всю конфигурацию каналов, подтяжек и частот в регистры ПЛИС (FPGA).
 *
 * Если активен синхронный поток, предварительно корректно останавливает его.
 * Выполняет полную последовательность настройки:
 *   1) X502_SetMode(hnd, X502_MODE_FPGA)
 *   2) X502_SetLChannelCount(hnd, lch_count)
 *   3) X502_SetLChannel(hnd, i, ...) для i = 0 .. lch_count - 1
 *   4) X502_SetDigInPullup(hnd, pullups_mask)
 *   5) X502_SetAdcFreq(hnd, &f_acq, &f_frame)
 *   6) X502_Configure(hnd, 0)
 * При успехе сбрасывает флаг dev->config_dirty = false.
 *
 * @note Библиотеки и вызовы:
 *       - "x502api.h" (x502api.dll / libx502api.so): X502_StreamsStop(), X502_StreamsDisable(),
 *         X502_SetMode(), X502_SetLChannelCount(), X502_SetLChannel(), X502_SetDigInPullup(),
 *         X502_SetAdcFreq(), X502_Configure();
 *       - <math.h> (-lm): isfinite().
 *
 * @param[in,out] dev  Указатель на контекст открытого устройства (не NULL, dev->is_connected == true).
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31),
 *         X502_ERR_INVALID_LTABLE_SIZE (-102), X502_ERR_FPGA_REG_WRITE (-21) или иной X502_ERR_*.
 */
int E502_StandApplyConfig(E502_StandDevice *dev);


/* ============================================================================
 * 3. Считывание текущего напряжения (1..4 и до 32 каналов)
 * ============================================================================ */

/**
 * @brief Считывает один полный синхронный кадр текущих напряжений АЦП по всем активным каналам.
 *
 * При наличии несохранённых изменений (dev->config_dirty == true) автоматически вызывает
 * E502_StandApplyConfig(). Если был активен синхронный поток, останавливает его перед
 * асинхронным захватом кадра. Сохраняет измеренные значения в dev->last_volts[].
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) ->
 *       X502_AsyncGetAdcFrame() с флагом X502_PROC_FLAGS_VOLT (перевод в Вольты с заводской калибровкой),
 *       а также при необходимости X502_StreamsStop/Disable и E502_StandApplyConfig().
 *
 * @param[in,out] dev        Указатель на подключённый контекст устройства (не NULL).
 * @param[out]    volts_buf  Выходной буфер типа double размером не менее dev->lch_count элементов (не NULL).
 *                           Элемент volts_buf[i] получает текущее напряжение канала LCH[i] в Вольтах.
 * @param[in]     tout_ms    Таймаут ожидания кадра АЦП, миллисекунды (рекомендуется 100 .. 1000 мс).
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31),
 *         X502_ERR_INVALID_LTABLE_SIZE (-102) или иной код ошибки X502_ERR_*.
 */
int E502_StandReadAdcFrame(E502_StandDevice *dev, double *volts_buf, uint32_t tout_ms);

/**
 * @brief Считывает текущее напряжение (в Вольтах) одного выбранного логического канала.
 *
 * Выполняет свежее чтение кадра через E502_StandReadAdcFrame() (обновляя dev->last_volts[]
 * для всех активных каналов) и возвращает напряжение канала lch.
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) -> X502_AsyncGetAdcFrame()
 *       (через E502_StandReadAdcFrame).
 *
 * @param[in,out] dev        Указатель на подключённый контекст устройства (не NULL).
 * @param[in]     lch        Индекс логического канала: 0 .. (dev->lch_count - 1).
 * @param[out]    out_volts  Указатель для записи текущего напряжения в Вольтах (не NULL).
 * @param[in]     tout_ms    Таймаут ожидания измерения, мс (рекомендуется 100 .. 1000 мс).
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31),
 *         X502_ERR_INVALID_LCH_NUMBER (-103) при lch >= dev->lch_count.
 */
int E502_StandReadVoltage(E502_StandDevice *dev, uint32_t lch, double *out_volts, uint32_t tout_ms);

/**
 * @brief Безопасно считывает текущие напряжения всех активных каналов с проверкой размера буфера.
 *
 * Рекомендуемая замена прямому E502_StandReadAdcFrame() при чтении 1..4 (и более) каналов,
 * так как контролирует max_channels >= dev->lch_count и исключает выход за границы массива.
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) -> X502_AsyncGetAdcFrame()
 *       (через E502_StandReadAdcFrame).
 *
 * @param[in,out] dev           Указатель на подключённый контекст устройства (не NULL).
 * @param[out]    volts_buf     Выходной массив напряжений (В) длиной max_channels элементов (не NULL).
 * @param[in]     max_channels  Вместимость буфера volts_buf (должна быть >= dev->lch_count).
 * @param[out]    out_ch_count  [опционально, может быть NULL] Фактическое число записанных каналов.
 * @param[in]     tout_ms       Таймаут ожидания измерения, мс (рекомендуется 100 .. 1000 мс).
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INSUFFICIENT_ARRAY_SIZE (-19) если max_channels < dev->lch_count;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31) или иной X502_ERR_*.
 */
int E502_StandReadVoltages(E502_StandDevice *dev, double *volts_buf, uint32_t max_channels,
                           uint32_t *out_ch_count, uint32_t tout_ms);

/**
 * @brief Неблокирующее получение последнего измеренного (текущего) напряжения канала lch.
 *
 * Возвращает значение из кэша dev->last_volts[lch], обновляемого любым чтением АЦП
 * (одиночным кадром, блоком или непрерывным потоком), не прерывая активный поток сбора.
 *
 * @note Библиотеки и вызовы: к драйверу не обращается (читает кэш контекста dev).
 *
 * @param[in]  dev        Указатель на контекст устройства (не NULL).
 * @param[in]  lch        Индекс логического канала: 0 .. (dev->lch_count - 1).
 * @param[out] out_volts  Указатель для записи напряжения в Вольтах (не NULL).
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7) при NULL;
 *         X502_ERR_INVALID_LCH_NUMBER (-103) при lch >= dev->lch_count;
 *         E502_STAND_ERR_NO_DATA (-1004) если ещё не было ни одного чтения АЦП.
 */
int E502_StandGetLastVoltage(const E502_StandDevice *dev, uint32_t lch, double *out_volts);


/* ============================================================================
 * 4. Считывание и отображение блока данных (размер блока, статистика, каналы)
 * ============================================================================ */

/**
 * @brief Считывает синхронный блок заданной длины по всем активным каналам и рассчитывает сводку.
 *
 * Работает в двух режимах:
 *   - если синхронный поток НЕ запущен: автоматически применяет конфигурацию ПЛИС, запускает
 *     поток АЦП, считывает ровно frames_per_ch кадров, и корректно останавливает поток;
 *   - если синхронный поток УЖЕ запущен: считывает очередной блок прямо из потока, не прерывая его.
 * Пользователю не требуется вручную выделять буфер сырых 32-битных слов.
 * В выходной буфер volts_buf данные записываются в чередующемся порядке:
 *   volts_buf[frame * ch_count + ch], где frame = 0..frames_read-1, ch = 0..ch_count-1.
 *
 * @note Библиотеки и вызовы:
 *       - "x502api.h" (x502api.dll / libx502api.so): X502_StreamsEnable(), X502_StreamsStart(),
 *         X502_Recv(), X502_ProcessAdcData(..., X502_PROC_FLAGS_VOLT),
 *         X502_StreamsStop(), X502_StreamsDisable();
 *       - <math.h> (-lm): sqrt(); <string.h>: memset().
 *
 * @param[in,out] dev            Указатель на подключённый контекст устройства (не NULL).
 * @param[out]    volts_buf      Выходной буфер напряжений (В) длиной >= frames_per_ch * dev->lch_count (не NULL).
 * @param[in]     max_samples    Вместимость буфера volts_buf в элементах double
 *                               (должна быть >= frames_per_ch * dev->lch_count).
 * @param[in]     frames_per_ch  Запрашиваемая длина блока (кадров на 1 канал):
 *                               - 0 — использовать настроенное значение dev->block_frames;
 *                               - 1 .. E502_MAX_BLOCK_FRAMES (65536).
 * @param[in]     tout_ms        Таймаут ожидания данных блока, миллисекунды (рекомендуется 200..5000 мс).
 * @param[out]    out_info       [опционально, может быть NULL] Структура E502_BlockInfo с фактическим
 *                               размером блока (кадры, отсчёты, байты, длительность), разрядностью (16 бит),
 *                               частотой дискретизации и текущим/MIN/MAX/AVG/RMS напряжением каждого канала.
 * @return X502_ERR_OK (0) при успешном считывании блока;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31),
 *         E502_STAND_ERR_BLOCK_SIZE (-1002) при длине блока > E502_MAX_BLOCK_FRAMES,
 *         X502_ERR_INSUFFICIENT_ARRAY_SIZE (-19) при недостаточном размере volts_buf,
 *         X502_ERR_RECV_INSUFFICIENT_WORDS (-136) если за tout_ms не получено ни одного полного кадра,
 *         либо иной код ошибки X502_ERR_*.
 */
int E502_StandReadBlock(E502_StandDevice *dev, double *volts_buf, uint32_t max_samples,
                        uint32_t frames_per_ch, uint32_t tout_ms, E502_BlockInfo *out_info);

/**
 * @brief Извлекает массив отсчётов одного логического канала из чередующегося блока АЦП.
 *
 * Удобно для построения графика, БПФ или сохранения одного канала в файл из многоканального блока.
 *
 * @note Библиотеки и вызовы: стандартная библиотека C (<stdint.h>); к драйверу не обращается.
 *
 * @param[in]  interleaved_volts  Входной многоканальный блок [frames * ch_count] (не NULL).
 * @param[in]  frames             Число кадров на канал в блоке (> 0).
 * @param[in]  ch_count           Число каналов в блоке (1 .. STAND_MAX_CHANNELS).
 * @param[in]  lch                Индекс извлекаемого канала (0 .. ch_count - 1).
 * @param[out] out_ch_volts       Выходной массив одного канала длиной не менее frames элементов (не NULL).
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_INVALID_LTABLE_SIZE (-102),
 *         X502_ERR_INVALID_LCH_NUMBER (-103).
 */
int E502_StandExtractChannel(const double *interleaved_volts, uint32_t frames,
                             uint32_t ch_count, uint32_t lch, double *out_ch_volts);

/**
 * @brief Формирует читаемый текстовый отчёт о размере считанного блока, параметрах и напряжениях.
 *
 * Включает: фактический и запрошенный размер блока (кадров/канал, всего отсчётов, байт сырых
 * и обработанных данных, длительность в мс/с), частоту дискретизации, разрядность (16 бит),
 * а также таблицу по каналам (физ. вход, режим, диапазон, текущее напряжение, MIN, MAX, AVG, RMS).
 *
 * @note Библиотеки и вызовы: стандартная библиотека C (<stdio.h>: snprintf). К драйверу не обращается.
 *
 * @param[in]  dev           [опционально, может быть NULL] Контекст устройства для вывода Phy/Mode/Range.
 * @param[in]  info          Указатель на заполненную структуру E502_BlockInfo (не NULL).
 * @param[out] out_buf       Выходной строковый буфер для записи нуль-терминированного текста (не NULL).
 * @param[in]  out_buf_size  Размер буфера out_buf в байтах (рекомендуется >= 1024 байт).
 * @return Количество записанных символов (без '\0'), либо отрицательный код X502_ERR_INVALID_POINTER (-7).
 */
int E502_StandFormatBlockInfo(const E502_StandDevice *dev, const E502_BlockInfo *info,
                              char *out_buf, size_t out_buf_size);

/**
 * @brief Отображает (печатает в stdout) размер считанного блока, текущие напряжения и первые кадры.
 *
 * @note Библиотеки и вызовы: стандартная библиотека C (<stdio.h>: printf, snprintf). К драйверу не обращается.
 *
 * @param[in] dev                 [опционально, может быть NULL] Контекст устройства.
 * @param[in] info                Указатель на заполненную структуру E502_BlockInfo (не NULL).
 * @param[in] volts_buf           [опционально, может быть NULL] Массив отсчётов блока для печати
 *                                первых кадров (используется при max_preview_frames > 0).
 * @param[in] max_preview_frames  Сколько первых кадров блока напечатать (0 — только сводка и текущие U).
 */
void E502_StandPrintBlock(const E502_StandDevice *dev, const E502_BlockInfo *info,
                          const double *volts_buf, uint32_t max_preview_frames);


/* ============================================================================
 * 5. Непрерывное потоковое считывание АЦП
 * ============================================================================ */

/**
 * @brief Запускает непрерывный синхронный поток сбора данных АЦП (X502_STREAM_ADC).
 *
 * При наличии несохранённых настроек (dev->config_dirty == true) автоматически применяет
 * конфигурацию в ПЛИС, разрешает поток АЦП и запускает аппаратный сбор с частотой dev->adc_freq_frame.
 * Повторный вызов для уже запущенного потока безопасен и возвращает X502_ERR_OK.
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) ->
 *       X502_StreamsEnable(..., X502_STREAM_ADC), X502_StreamsStart(),
 *       при сбое запуска — X502_StreamsDisable(..., X502_STREAM_ADC).
 *
 * @param[in,out] dev  Указатель на подключённый контекст устройства (не NULL).
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31) или код X502_ERR_*.
 */
int E502_StandStreamStart(E502_StandDevice *dev);

/**
 * @brief Останавливает активный синхронный поток сбора АЦП и отключает канал потока.
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) ->
 *       X502_StreamsStop(), X502_StreamsDisable(..., X502_STREAM_ADC).
 *
 * @param[in,out] dev  Указатель на контекст устройства (не NULL).
 * @return X502_ERR_OK (0) при успехе (в том числе если поток уже был остановлен);
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31) или код X502_ERR_*.
 */
int E502_StandStreamStop(E502_StandDevice *dev);

/**
 * @brief Считывает порцию сырых слов из активного синхронного потока и переводит их в Вольты.
 *
 * Низкоуровневая функция непрерывного чтения (используется, например, в фоновом потоке GUI).
 * Обновляет кэш текущих напряжений dev->last_volts[] и счётчики размера последнего блока.
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) ->
 *       X502_Recv(), X502_ProcessAdcData(..., X502_PROC_FLAGS_VOLT).
 *
 * @param[in,out] dev         Указатель на подключённый контекст с запущенным потоком (не NULL).
 * @param[out]    raw_buf     Буфер сырых 32-битных слов размером >= max_words элементов (не NULL).
 * @param[out]    volts_buf   Выходной буфер напряжений (В) размером >= max_words элементов (не NULL).
 * @param[in]     max_words   Максимальное число слов для чтения (рекомендуется кратное dev->lch_count;
 *                            при 0 функция сразу возвращает X502_ERR_OK и *out_values = 0).
 * @param[in]     tout_ms     Таймаут ожидания данных в драйвере, мс (например 20 .. 1000 мс).
 * @param[out]    out_values  [опционально, может быть NULL] Фактическое число полученных отсчётов double.
 * @return X502_ERR_OK (0) при успехе (даже если за tout_ms пришло 0 слов);
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31),
 *         X502_ERR_STREAM_IS_NOT_RUNNING (-22), X502_ERR_STREAM_OVERFLOW (-11) или иной X502_ERR_*.
 */
int E502_StandStreamRead(E502_StandDevice *dev, uint32_t *raw_buf, double *volts_buf,
                         uint32_t max_words, uint32_t tout_ms, uint32_t *out_values);

/**
 * @brief Считывает очередной полный блок из уже запущенного непрерывного потока сбора АЦП.
 *
 * Удобная альтернатива E502_StandStreamRead(): не требует выделять raw_buf, собирает полный
 * запрошенный блок размером frames_per_ch кадров, обновляет текущие напряжения и заполняет E502_BlockInfo.
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) ->
 *       X502_Recv(), X502_ProcessAdcData(..., X502_PROC_FLAGS_VOLT); <math.h> (-lm): sqrt().
 *
 * @param[in,out] dev            Указатель на подключённый контекст с запущенным потоком (не NULL).
 * @param[out]    volts_buf      Выходной буфер напряжений (В) длиной >= frames_per_ch * lch_count (не NULL).
 * @param[in]     max_samples    Вместимость volts_buf в элементах double.
 * @param[in]     frames_per_ch  Длина блока в кадрах/канал (0 = dev->block_frames; иначе 1..65536).
 * @param[in]     tout_ms        Таймаут ожидания данных блока, мс.
 * @param[out]    out_info       [опционально, может быть NULL] Сводка считанного блока E502_BlockInfo.
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_STREAM_IS_NOT_RUNNING (-22) если поток не был запущен через E502_StandStreamStart();
 *         X502_ERR_INSUFFICIENT_ARRAY_SIZE (-19), E502_STAND_ERR_BLOCK_SIZE (-1002),
 *         X502_ERR_RECV_INSUFFICIENT_WORDS (-136) или иной код X502_ERR_*.
 */
int E502_StandStreamReadBlock(E502_StandDevice *dev, double *volts_buf, uint32_t max_samples,
                              uint32_t frames_per_ch, uint32_t tout_ms, E502_BlockInfo *out_info);

/**
 * @brief Выполняет непрерывное потоковое считывание блоками с передачей каждого блока в callback.
 *
 * Самый удобный способ организовать непрерывное считывание:
 *   1) Выделяет временный буфер под один блок размером frames_per_ch * dev->lch_count;
 *   2) Запускает синхронный поток E502_StandStreamStart() (если ещё не был запущен);
 *   3) В цикле считывает блоки через E502_StandStreamReadBlock() и передаёт каждый блок в callback;
 *   4) Останавливается, когда callback вернёт false или будет принято max_blocks блоков
 *      (при max_blocks == 0 цикл работает непрерывно до возврата false из callback);
 *   5) Гарантированно останавливает поток (если запускала его сама) и освобождает память.
 *
 * @note Библиотеки и вызовы:
 *       - "x502api.h" (x502api.dll / libx502api.so): X502_StreamsEnable(), X502_StreamsStart(),
 *         X502_Recv(), X502_ProcessAdcData(), X502_StreamsStop(), X502_StreamsDisable();
 *       - <stdlib.h>: malloc(), free(); <math.h> (-lm): sqrt().
 *
 * @param[in,out] dev            Указатель на подключённый контекст устройства (не NULL).
 * @param[in]     frames_per_ch  Длина каждого блока (кадров на канал): 0 = dev->block_frames,
 *                               либо 1 .. E502_MAX_BLOCK_FRAMES (65536).
 * @param[in]     max_blocks     Ограничение числа считываемых блоков:
 *                               - 0 — бесконечное непрерывное считывание (до возврата false из callback);
 *                               - > 0 — считать не более max_blocks блоков.
 * @param[in]     tout_ms        Таймаут ожидания одного блока, мс (рекомендуется 200 .. 5000 мс).
 * @param[in]     callback       Функция обработки каждого считанного блока (не NULL).
 * @param[in]     user_data      Произвольный указатель пользовательского контекста (может быть NULL).
 * @return X502_ERR_OK (0) при штатном завершении;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31),
 *         X502_ERR_MEMORY_ALLOC (-2), E502_STAND_ERR_BLOCK_SIZE (-1002) или иной X502_ERR_*.
 */
int E502_StandStreamRun(E502_StandDevice *dev, uint32_t frames_per_ch, uint32_t max_blocks,
                        uint32_t tout_ms, E502_StreamBlockCallback callback, void *user_data);


/* ============================================================================
 * 6. ЦАП, индикация, характеристики разрядности/диапазонов и диагностика ошибок
 * ============================================================================ */

/**
 * @brief Устанавливает постоянное калиброванное напряжение на выбранном выходе 16-битного ЦАП.
 *
 * @note Библиотеки и вызовы:
 *       - "x502api.h" (x502api.dll / libx502api.so): X502_AsyncOutDac()
 *         с флагами X502_DAC_FLAGS_VOLT | X502_DAC_FLAGS_CALIBR;
 *       - <math.h> (-lm): isfinite().
 *
 * @param[in,out] dev     Указатель на подключённый контекст устройства (не NULL).
 * @param[in]     dac_ch  Номер канала ЦАП (t_x502_dac_ch):
 *                        - X502_DAC_CH1 (0) — первый выход ЦАП;
 *                        - X502_DAC_CH2 (1) — второй выход ЦАП.
 * @param[in]     volts   Выходное напряжение в Вольтах.
 *                        Допустимые значения: конечное число в отрезке [-5.0; +5.0] В (X502_DAC_RANGE).
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31),
 *         X502_ERR_INVALID_DAC_CHANNEL (-111) при неверном номере канала,
 *         E502_STAND_ERR_DAC_RANGE (-1001) при |volts| > 5.0 или NaN/Inf,
 *         X502_ERR_DAC_NOT_PRESENT (-137) на модификации E-502 без ЦАП.
 */
int E502_StandWriteDac(E502_StandDevice *dev, uint32_t dac_ch, double volts);

/**
 * @brief Выполняет однократное мигание светодиода LED1 на лицевой панели модуля E-502.
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) -> X502_LedBlink().
 *
 * @param[in,out] dev  Указатель на подключённый контекст устройства (не NULL).
 * @return X502_ERR_OK (0) при успехе;
 *         X502_ERR_INVALID_POINTER (-7), X502_ERR_DEVICE_NOT_OPENED (-31) или код X502_ERR_*.
 */
int E502_StandBlinkLed(E502_StandDevice *dev);

/**
 * @brief Возвращает максимальное напряжение (предел шкалы) для кода диапазона АЦП.
 *
 * @note Библиотеки и вызовы: константы t_x502_adc_range из "x502api.h". К драйверу не обращается.
 *
 * @param[in] range  Код поддиапазона АЦП:
 *                   0 (RANGE_10 -> 10.0), 1 (RANGE_5 -> 5.0), 2 (RANGE_2 -> 2.0),
 *                   3 (RANGE_1 -> 1.0), 4 (RANGE_05 -> 0.5), 5 (RANGE_02 -> 0.2).
 * @return Предел шкалы в Вольтах (10.0 .. 0.2), либо 0.0 при некорректном коде range.
 */
double E502_StandGetRangeVolts(uint32_t range);

/**
 * @brief Возвращает цену младшего разряда (МЗР / LSB) 16-разрядного АЦП E-502 в Вольтах.
 *
 * Рассчитывается по формуле: LSB = (2 * V_range) / 2^16 = V_range / 32768.0.
 * Например, для диапазона +/-10 В: LSB = 20.0 / 65536 = 0.00030517578 В (~0.305 мВ).
 *
 * @note Библиотеки и вызовы: константы t_x502_adc_range из "x502api.h". К драйверу не обращается.
 *
 * @param[in] range  Код поддиапазона АЦП (X502_ADC_RANGE_10 .. X502_ADC_RANGE_02, значения 0..5).
 * @return Цена младшего разряда в Вольтах, либо 0.0 при некорректном коде range.
 */
double E502_StandGetLsbVolts(uint32_t range);

/**
 * @brief Возвращает короткое текстовое имя режима подключения входа АЦП.
 *
 * @note Библиотеки и вызовы: константы t_x502_lch_mode из "x502api.h". К драйверу не обращается.
 *
 * @param[in] mode  Режим измерения: 0 (COMM), 1 (DIFF), 2 (ZERO).
 * @return Статическая строка ("COMM", "DIFF", "ZERO" или "UNKNOWN").
 */
const char* E502_StandModeStr(uint32_t mode);

/**
 * @brief Возвращает короткое текстовое обозначение входного диапазона напряжения АЦП.
 *
 * @note Библиотеки и вызовы: константы t_x502_adc_range из "x502api.h". К драйверу не обращается.
 *
 * @param[in] range  Код поддиапазона АЦП (0..5).
 * @return Статическая строка ("+/-10 V", "+/-5 V", "+/-2 V", "+/-1 V", "+/-0.5 V", "+/-0.2 V" или "UNKNOWN").
 */
const char* E502_StandRangeStr(uint32_t range);

/**
 * @brief Возвращает человекочитаемое строковое описание произвольного кода ошибки.
 *
 * Потокобезопасна при использовании локального кода возврата err.
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) -> X502_GetErrorString().
 *
 * @param[in] err  Код ошибки: X502_ERR_* (0 и отрицательные) или E502_STAND_ERR_* (-1001..-1004).
 * @return Указатель на статическую нуль-терминированную строку с описанием ошибки.
 */
const char* E502_StandErrorStr(int32_t err);

/**
 * @brief Возвращает человекочитаемое строковое описание последней ошибки dev->last_error.
 *
 * @note Библиотеки и вызовы: "x502api.h" (x502api.dll / libx502api.so) -> X502_GetErrorString()
 *       (через E502_StandErrorStr).
 *
 * @param[in] dev  Указатель на контекст устройства (при NULL возвращает "Invalid device pointer (NULL)").
 * @return Указатель на статическую нуль-терминированную строку с описанием ошибки.
 */
const char* E502_StandGetErrorStr(const E502_StandDevice *dev);

#endif /* E502_CTRL_H */
