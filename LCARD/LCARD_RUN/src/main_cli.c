#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <math.h>
#include <ctype.h>
#include <errno.h>
#include "e502_ctrl.h"
#include "e502_sim.h"

#define CLI_MAX_ADC_FRAMES 10000U
#define LCARD_DRIVER_URL "https://www.lcard.ru/download/lpcie_setup.exe"

static volatile sig_atomic_t g_stop_requested = 0;

static void handle_sigint(int sig) {
    (void)sig;
    g_stop_requested = 1;
}

/* Parse strict unsigned 32-bit integer (rejects negative sign and trailing garbage) */
static bool parse_u32_strict(const char *str, int base, uint32_t *out) {
    if (str == NULL || out == NULL) return false;
    while (isspace((unsigned char)*str)) str++;
    if (*str == '\0' || *str == '-' || *str == '+') return false;
    errno = 0;
    char *end = NULL;
    unsigned long val = strtoul(str, &end, base);
    if (errno != 0 || end == str || *end != '\0' || val > UINT32_MAX) return false;
    *out = (uint32_t)val;
    return true;
}

/* Parse strict finite double */
static bool parse_double_strict(const char *str, double *out) {
    if (str == NULL || out == NULL) return false;
    while (isspace((unsigned char)*str)) str++;
    if (*str == '\0') return false;
    errno = 0;
    char *end = NULL;
    double val = strtod(str, &end);
    if (errno != 0 || end == str || *end != '\0' || !isfinite(val)) return false;
    *out = val;
    return true;
}

/* Helper to convert ADC range constants to readable string */
static const char* range_to_str(uint32_t range) {
    switch (range) {
        case X502_ADC_RANGE_10:  return "+/-10 V";
        case X502_ADC_RANGE_5:   return "+/-5 V";
        case X502_ADC_RANGE_2:   return "+/-2 V";
        case X502_ADC_RANGE_1:   return "+/-1 V";
        case X502_ADC_RANGE_05:  return "+/-0.5 V";
        case X502_ADC_RANGE_02:  return "+/-0.2 V";
        default:                 return "UNKNOWN";
    }
}

/* Helper to convert input connection mode to readable string */
static const char* mode_to_str(uint32_t mode) {
    switch (mode) {
        case X502_LCH_MODE_COMM: return "COMM (Common Ground)";
        case X502_LCH_MODE_DIFF: return "DIFF (Differential)";
        case X502_LCH_MODE_ZERO: return "ZERO (Zero Calibration)";
        default:                 return "UNKNOWN";
    }
}

/* Print command line reference */
static void print_help(void) {
    printf("\n==================== L-Card E-502 CLI Commands ====================\n"
           "  scan                           - Scan USB bus for available modules\n"
           "  open [serial]                  - Connect via USB (first found if omitted)\n"
           "  info                           - Show hardware info, params, block size & status\n"
           "  setup <N> <fs_hz> [block_len]  - Quick setup: N channels (1..4..%d), Fs (Hz), block len\n"
           "  ch_cnt <N>                     - Set number of active logical channels (1..%d)\n"
           "  ch_set <lch> <phy> <m> <r> <a> - Configure logical channel <lch>:\n"
           "                                   <phy>: physical ch (0..31 COMM, 0..15 DIFF)\n"
           "                                   <m>  : mode (0=COMM, 1=DIFF, 2=ZERO)\n"
           "                                   <r>  : range (0=10V, 1=5V, 2=2V, 3=1V, 4=0.5V, 5=0.2V)\n"
           "                                   <a>  : averaging factor (0=off/auto, 1..128)\n"
           "  freq <f_frame_hz>              - Set per-channel sampling rate (Hz)\n"
           "  block_sz <frames>              - Set default block length (1..%u frames/ch)\n"
           "  pullup <hex_mask>              - Set pull-up/pull-down bitmask (e.g. 0x04 for SYN1)\n"
           "  apply                          - Commit and write configuration to FPGA registers\n"
           "  volts                          - Read & display current voltage of all active channels\n"
           "  adc [count]                    - Read and display 1 or [count] ADC frames (in Volts)\n"
           "  block [len] [preview]          - Read block, display block size, stats & preview frames\n"
           "  stream [len] [blocks]          - Continuous streaming (blocks=0 -> until Ctrl+C)\n"
           "  dac <1|2> <volts>              - Output voltage <volts> (-5.0..+5.0 V) to DAC1 or DAC2\n"
           "  blink                          - Blink LED1 on front panel for visual identification\n"
           "  close                          - Disconnect and release device handle\n"
           "  help                           - Show this help message\n"
           "  exit                           - Disconnect and exit CLI\n"
           "===================================================================\n\n",
           STAND_MAX_CHANNELS, STAND_MAX_CHANNELS, E502_MAX_BLOCK_FRAMES);
}

static bool cli_stream_callback(const E502_StandDevice *dev, const E502_BlockInfo *info,
                                const double *volts, void *user_data) {
    uint32_t *blk_idx = (uint32_t *)user_data;
    (*blk_idx)++;
    printf("\n=== Stream Block #%u ===\n", *blk_idx);
    E502_StandPrintBlock(dev, info, volts, 0);
    fflush(stdout);
    return !g_stop_requested;
}

/* Print current hardware info and channel mapping */
static void print_status(const E502_StandDevice *dev) {
    if (dev == NULL || !dev->is_connected) {
        printf("[STATUS] Device is NOT connected.\n");
        return;
    }

    printf("\n=== Device Information (S/N: %.31s) ===\n", dev->dev_info.serial);
    printf("  Model Name        : %.31s\n", dev->dev_info.name);
    printf("  FPGA Version      : %u.%u\n",
           (dev->dev_info.fpga_ver >> 8) & 0xFF, dev->dev_info.fpga_ver & 0xFF);
    printf("  Board Revision    : %u (PLDA: %u)\n",
           dev->dev_info.board_rev, dev->dev_info.plda_ver);
    printf("  Cortex-M4 Firmware: %u.%u.%u.%u\n",
           (dev->dev_info.mcu_firmware_ver >> 24) & 0xFF,
           (dev->dev_info.mcu_firmware_ver >> 16) & 0xFF,
           (dev->dev_info.mcu_firmware_ver >> 8) & 0xFF,
           dev->dev_info.mcu_firmware_ver & 0xFF);
    printf("  BlackFin DSP      : %s\n",
           (dev->dev_info.devflags & X502_DEVFLAGS_BF_PRESENT) ? "PRESENT" : "ABSENT");
    printf("  FPGA Config Sync  : %s\n",
           dev->config_dirty ? "DIRTY (needs 'apply')" : "SYNCHRONIZED");
    printf("  Digital Pull-ups  : 0x%02X\n", dev->pullups_mask);
    printf("  ADC Sampling Rate : %.2f Hz/ch (F_acq = %.2f Hz) | Resolution: %u-bit\n",
           dev->adc_freq_frame, dev->adc_freq_acq, E502_ADC_BIT_DEPTH);
    uint32_t blk_f = 0, blk_s = 0, blk_b = 0;
    E502_StandGetBlockSize(dev, &blk_f, &blk_s, &blk_b);
    printf("  Block Size Config : %u frames/ch (%u samples, %u bytes raw)\n", blk_f, blk_s, blk_b);
    printf("  Last Read Block   : %u frames/ch (%u samples, %u bytes raw) | Total frames: %llu\n",
           dev->last_block_frames, dev->last_block_samples, dev->last_block_bytes,
           (unsigned long long)dev->total_frames_read);
    printf("  DAC Outputs       : DAC1 = %.3f V | DAC2 = %.3f V\n",
           dev->dac_volts[0], dev->dac_volts[1]);

    uint32_t ch_limit = (dev->lch_count <= STAND_MAX_CHANNELS) ? dev->lch_count : STAND_MAX_CHANNELS;
    printf("\n--- Active Logical Channels (%u channel(s)) ---\n", ch_limit);
    for (uint32_t i = 0; i < ch_limit; i++) {
        printf("  LCH[%2u] -> PhyInput: %2u | Mode: %-22s | Range: %-8s | Avg: %u\n",
               i,
               dev->lch_cfg[i].phy_ch,
               mode_to_str(dev->lch_cfg[i].mode),
               range_to_str(dev->lch_cfg[i].range),
               dev->lch_cfg[i].avg);
    }
    printf("===================================================\n\n");
}

int main(void) {
    E502_StandDevice stand;
    E502_StandInitStruct(&stand);
    signal(SIGINT, handle_sigint);

    char line[256];
    printf("L-Card E-502 Console Interface initialized.\nType 'help' to view available commands.\n");
    if (!E502_SimHasRealDriver()) {
        printf("[WARN] L-Card system drivers (x502api.dll / e502api.dll) were not found.\n"
               "       Running in virtual simulator mode (E502-SIM-0001).\n"
               "       To work with a real L-Card E-502 board, download and install the driver:\n"
               "       %s\n", LCARD_DRIVER_URL);
    }
    printf("\n");

    while (!g_stop_requested) {
        /* Prompt reflects current online/offline and dirty configuration state */
        printf("E502%s> ", stand.is_connected ? (stand.config_dirty ? "* (unapplied)" : " (online)") : " (offline)");
        fflush(stdout);
        if (fgets(line, sizeof(line), stdin) == NULL) {
            break;
        }

        /* Reject overlong input lines and flush remaining characters to prevent command injection */
        if (strchr(line, '\n') == NULL && !feof(stdin)) {
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF) {}
            printf("[ERROR] Input line exceeds maximum length (%zu chars).\n", sizeof(line) - 2);
            continue;
        }

        char cmd[32] = {0};
        if (sscanf(line, "%31s", cmd) != 1) {
            continue;
        }

        if (strcmp(cmd, "exit") == 0 || strcmp(cmd, "quit") == 0) {
            break;
        } else if (strcmp(cmd, "help") == 0) {
            print_help();
        } else if (strcmp(cmd, "scan") == 0) {
            if (!E502_SimHasRealDriver()) {
                printf("[WARN] L-Card driver not installed. Download: %s\n", LCARD_DRIVER_URL);
            }
            char serials[8][X502_SERIAL_SIZE];
            uint32_t found = 0;
            if (E502_StandListUSB(serials, 8, &found) == X502_ERR_OK) {
                printf("Found %u USB device(s):\n", found);
                for (uint32_t i = 0; i < found && i < 8; i++) {
                    printf("  [%u] S/N: %.31s\n", i, serials[i]);
                }
            } else {
                printf("[ERROR] Failed to query USB devices.\n");
            }
        } else if (strcmp(cmd, "open") == 0) {
            char arg_buf[64] = {0};
            char extra[2] = {0};
            int n = sscanf(line, "%*s %63s %1s", arg_buf, extra);
            if (n == 2 || strlen(arg_buf) >= X502_SERIAL_SIZE) {
                printf("Usage: open [serial (max %d chars)]\n", X502_SERIAL_SIZE - 1);
                continue;
            }
            E502_StandDisconnect(&stand);
            if (E502_StandConnectUSB(&stand, (n == 1 && arg_buf[0]) ? arg_buf : NULL) == X502_ERR_OK) {
                printf("[SUCCESS] Connected to %.31s (S/N: %.31s)\n",
                       stand.dev_info.name, stand.dev_info.serial);
            } else {
                printf("[ERROR] Connection failed: %s (code %d)\n",
                       E502_StandGetErrorStr(&stand), stand.last_error);
            }
        } else if (strcmp(cmd, "info") == 0 || strcmp(cmd, "status") == 0) {
            print_status(&stand);
        } else if (strcmp(cmd, "setup") == 0) {
            char t_ch[32] = {0}, t_fs[64] = {0}, t_bl[32] = {0}, extra[2] = {0};
            uint32_t cnt = 0, bl = 0;
            double fs = 0.0;
            int n = sscanf(line, "%*s %31s %63s %31s %1s", t_ch, t_fs, t_bl, extra);
            if ((n == 2 || n == 3) &&
                parse_u32_strict(t_ch, 10, &cnt) &&
                parse_double_strict(t_fs, &fs) &&
                (n == 2 || parse_u32_strict(t_bl, 10, &bl))) {
                E502_AcqParams cfg;
                memset(&cfg, 0, sizeof(cfg));
                cfg.channel_count  = cnt;
                for (uint32_t i = 0; i < cnt && i < STAND_MAX_CHANNELS; i++) {
                    cfg.phy_channels[i] = i;
                }
                cfg.mode           = X502_LCH_MODE_COMM;
                cfg.range          = X502_ADC_RANGE_10;
                cfg.avg            = 1;
                cfg.sample_rate_hz = fs;
                cfg.bit_depth      = E502_ADC_BIT_DEPTH;
                cfg.block_length   = (n == 3) ? bl : stand.block_frames;
                if (E502_StandConfigureAcq(&stand, &cfg) == X502_ERR_OK) {
                    E502_AcqParams actual;
                    E502_StandGetAcqParams(&stand, &actual);
                    printf("[OK] Configured %u ch, Fs=%.2f Hz/ch, %u-bit (LSB=%.5f V), block=%u frames/ch.\n",
                           actual.channel_count, actual.sample_rate_hz,
                           actual.bit_depth, actual.lsb_volts, actual.block_length);
                } else {
                    printf("[ERROR] Setup failed: %s\n", E502_StandGetErrorStr(&stand));
                }
            } else {
                printf("Usage: setup <ch_cnt 1..%d> <fs_hz> [block_len]\n", STAND_MAX_CHANNELS);
            }
        } else if (strcmp(cmd, "freq") == 0) {
            char tok[64] = {0}, extra[2] = {0};
            double fs = 0.0;
            if (sscanf(line, "%*s %63s %1s", tok, extra) == 1 && parse_double_strict(tok, &fs)) {
                if (E502_StandSetAdcFreq(&stand, 2000000.0, fs) == X502_ERR_OK) {
                    printf("[OK] ADC freq set: f_frame=%.2f Hz/ch, f_acq=%.2f Hz. Run 'apply' to commit.\n",
                           stand.adc_freq_frame, stand.adc_freq_acq);
                } else {
                    printf("[ERROR] Set freq failed: %s\n", E502_StandGetErrorStr(&stand));
                }
            } else {
                printf("Usage: freq <f_frame_hz>\n");
            }
        } else if (strcmp(cmd, "block_sz") == 0) {
            char tok[32] = {0}, extra[2] = {0};
            uint32_t bl = 0;
            if (sscanf(line, "%*s %31s %1s", tok, extra) == 1 && parse_u32_strict(tok, 10, &bl)) {
                if (E502_StandSetBlockSize(&stand, bl) == X502_ERR_OK) {
                    uint32_t f = 0, s = 0, b = 0;
                    E502_StandGetBlockSize(&stand, &f, &s, &b);
                    printf("[OK] Block size set: %u frames/ch (%u samples, %u bytes raw).\n", f, s, b);
                } else {
                    printf("[ERROR] Block size failed: %s\n", E502_StandGetErrorStr(&stand));
                }
            } else {
                printf("Usage: block_sz <frames 1..%u>\n", E502_MAX_BLOCK_FRAMES);
            }
        } else if (strcmp(cmd, "volts") == 0) {
            double volts[STAND_MAX_CHANNELS];
            uint32_t ch_cnt = 0;
            if (E502_StandReadVoltages(&stand, volts, STAND_MAX_CHANNELS, &ch_cnt, 1000) == X502_ERR_OK) {
                printf("Current Voltages (%u ch, %u-bit ADC):\n", ch_cnt, E502_ADC_BIT_DEPTH);
                for (uint32_t c = 0; c < ch_cnt; c++) {
                    printf("  LCH[%2u] (Phy %2u, %s, %s): %+8.4f V\n",
                           c, stand.lch_cfg[c].phy_ch,
                           E502_StandModeStr(stand.lch_cfg[c].mode),
                           E502_StandRangeStr(stand.lch_cfg[c].range),
                           volts[c]);
                }
            } else {
                printf("[ERROR] Read voltages failed: %s\n", E502_StandGetErrorStr(&stand));
            }
        } else if (strcmp(cmd, "block") == 0) {
            char t_len[32] = {0}, t_prev[32] = {0}, extra[2] = {0};
            uint32_t len = 0, prev = 3;
            int n = sscanf(line, "%*s %31s %31s %1s", t_len, t_prev, extra);
            bool ok = (n <= 0);
            if (n == 1) ok = parse_u32_strict(t_len, 10, &len);
            else if (n == 2) ok = parse_u32_strict(t_len, 10, &len) && parse_u32_strict(t_prev, 10, &prev);
            if (!ok) {
                printf("Usage: block [frames_per_ch] [preview_frames]\n");
                continue;
            }
            uint32_t use_len = (len > 0) ? len : stand.block_frames;
            uint32_t ch_cnt = (stand.lch_count > 0 && stand.lch_count <= STAND_MAX_CHANNELS) ? stand.lch_count : 1U;
            if (use_len == 0 || use_len > E502_MAX_BLOCK_FRAMES) {
                printf("[ERROR] Invalid block length (1..%u).\n", E502_MAX_BLOCK_FRAMES);
                continue;
            }
            uint32_t total = use_len * ch_cnt;
            double *buf = (double *)malloc((size_t)total * sizeof(double));
            if (buf == NULL) {
                printf("[ERROR] Out of memory.\n");
                continue;
            }
            E502_BlockInfo info;
            if (E502_StandReadBlock(&stand, buf, total, use_len, 2000, &info) == X502_ERR_OK) {
                E502_StandPrintBlock(&stand, &info, buf, prev);
            } else {
                printf("[ERROR] Block read failed: %s\n", E502_StandGetErrorStr(&stand));
            }
            free(buf);
        } else if (strcmp(cmd, "stream") == 0) {
            char t_len[32] = {0}, t_cnt[32] = {0}, extra[2] = {0};
            uint32_t len = 0, blk_cnt = 5;
            int n = sscanf(line, "%*s %31s %31s %1s", t_len, t_cnt, extra);
            bool ok = (n <= 0);
            if (n == 1) ok = parse_u32_strict(t_len, 10, &len);
            else if (n == 2) ok = parse_u32_strict(t_len, 10, &len) && parse_u32_strict(t_cnt, 10, &blk_cnt);
            if (!ok) {
                printf("Usage: stream [frames_per_ch] [max_blocks (0=infinite)]\n");
                continue;
            }
            uint32_t idx = 0;
            g_stop_requested = 0;
            int err = E502_StandStreamRun(&stand, len, blk_cnt, 2000, cli_stream_callback, &idx);
            if (err != X502_ERR_OK) {
                printf("[ERROR] Stream failed: %s\n", E502_StandGetErrorStr(&stand));
            } else {
                printf("[OK] Continuous stream completed (%u block(s) read).\n", idx);
            }
            g_stop_requested = 0;
        } else if (strcmp(cmd, "ch_cnt") == 0) {
            char tok[32] = {0}, extra[2] = {0};
            uint32_t cnt = 0;
            if (sscanf(line, "%*s %31s %1s", tok, extra) == 1 && parse_u32_strict(tok, 10, &cnt)) {
                if (E502_StandSetChannelCount(&stand, cnt) == X502_ERR_OK) {
                    printf("[OK] Logical channel count set to %u. Run 'apply' to write to FPGA.\n", cnt);
                } else {
                    printf("[ERROR] Failed to set channel count: %s\n", E502_StandGetErrorStr(&stand));
                }
            } else {
                printf("Usage: ch_cnt <count 1..%d>\n", STAND_MAX_CHANNELS);
            }
        } else if (strcmp(cmd, "ch_set") == 0) {
            char t_lch[32], t_phy[32], t_m[32], t_r[32], t_avg[32], extra[2];
            uint32_t lch, phy, m_idx, r_idx, avg;
            if (sscanf(line, "%*s %31s %31s %31s %31s %31s %1s",
                       t_lch, t_phy, t_m, t_r, t_avg, extra) == 5 &&
                parse_u32_strict(t_lch, 10, &lch) &&
                parse_u32_strict(t_phy, 10, &phy) &&
                parse_u32_strict(t_m, 10, &m_idx) &&
                parse_u32_strict(t_r, 10, &r_idx) &&
                parse_u32_strict(t_avg, 10, &avg)) {
                uint32_t modes[3]  = {X502_LCH_MODE_COMM, X502_LCH_MODE_DIFF, X502_LCH_MODE_ZERO};
                uint32_t ranges[6] = {X502_ADC_RANGE_10, X502_ADC_RANGE_5, X502_ADC_RANGE_2,
                                      X502_ADC_RANGE_1, X502_ADC_RANGE_05, X502_ADC_RANGE_02};
                if (m_idx < 3 && r_idx < 6) {
                    if (E502_StandConfigChannel(&stand, lch, phy, modes[m_idx], ranges[r_idx], avg) == X502_ERR_OK) {
                        printf("[OK] Channel LCH[%u] configured. Run 'apply' to write to FPGA.\n", lch);
                    } else {
                        printf("[ERROR] Channel config failed: %s\n", E502_StandGetErrorStr(&stand));
                    }
                } else {
                    printf("[ERROR] Invalid mode index (0..2) or range index (0..5).\n");
                }
            } else {
                printf("Usage: ch_set <lch> <phy> <mode 0..2> <range 0..5> <avg 0..128>\n");
            }
        } else if (strcmp(cmd, "pullup") == 0) {
            char tok[32] = {0}, extra[2] = {0};
            uint32_t mask = 0;
            if (sscanf(line, "%*s %31s %1s", tok, extra) == 1 && parse_u32_strict(tok, 16, &mask)) {
                if (E502_StandSetPullups(&stand, mask) == X502_ERR_OK) {
                    printf("[OK] Pull-up mask set to 0x%02X. Run 'apply' to write to FPGA.\n", mask);
                } else {
                    printf("[ERROR] Pull-up setting failed: %s\n", E502_StandGetErrorStr(&stand));
                }
            } else {
                printf("Usage: pullup <hex_mask>\n");
            }
        } else if (strcmp(cmd, "apply") == 0) {
            if (E502_StandApplyConfig(&stand) == X502_ERR_OK) {
                printf("[SUCCESS] Configuration written to FPGA successfully.\n");
            } else {
                printf("[ERROR] Configuration failed: %s\n", E502_StandGetErrorStr(&stand));
            }
        } else if (strcmp(cmd, "adc") == 0) {
            char tok[32] = {0}, extra[2] = {0};
            uint32_t frames = 1;
            int n = sscanf(line, "%*s %31s %1s", tok, extra);
            if (n == 2 || (n == 1 && (!parse_u32_strict(tok, 10, &frames) || frames == 0 || frames > CLI_MAX_ADC_FRAMES))) {
                printf("Usage: adc [count 1..%u]\n", CLI_MAX_ADC_FRAMES);
                continue;
            }
            double volts[STAND_MAX_CHANNELS];
            for (uint32_t f = 0; f < frames && !g_stop_requested; f++) {
                if (E502_StandReadAdcFrame(&stand, volts, 1000) == X502_ERR_OK) {
                    printf("Frame #%03u: ", f + 1);
                    uint32_t ch_limit = (stand.lch_count <= STAND_MAX_CHANNELS) ? stand.lch_count : STAND_MAX_CHANNELS;
                    for (uint32_t c = 0; c < ch_limit; c++) {
                        printf("[CH%u: %+8.4f V] ", c, volts[c]);
                    }
                    printf("\n");
                } else {
                    printf("[ERROR] ADC read failed: %s\n", E502_StandGetErrorStr(&stand));
                    break;
                }
            }
        } else if (strcmp(cmd, "dac") == 0) {
            char t_ch[32] = {0}, t_v[64] = {0}, extra[2] = {0};
            uint32_t ch_num = 0;
            double v = 0.0;
            if (sscanf(line, "%*s %31s %63s %1s", t_ch, t_v, extra) == 2 &&
                parse_u32_strict(t_ch, 10, &ch_num) &&
                (ch_num == 1 || ch_num == 2) &&
                parse_double_strict(t_v, &v) &&
                v >= -X502_DAC_RANGE && v <= X502_DAC_RANGE) {
                uint32_t dac_const = (ch_num == 1) ? X502_DAC_CH1 : X502_DAC_CH2;
                if (E502_StandWriteDac(&stand, dac_const, v) == X502_ERR_OK) {
                    printf("[OK] DAC%u output set to %.3f V\n", ch_num, v);
                } else {
                    printf("[ERROR] DAC write failed: %s\n", E502_StandGetErrorStr(&stand));
                }
            } else {
                printf("Usage: dac <1|2> <volts -5.0..+5.0>\n");
            }
        } else if (strcmp(cmd, "blink") == 0) {
            if (E502_StandBlinkLed(&stand) == X502_ERR_OK) {
                printf("[OK] LED1 blink command sent.\n");
            } else {
                printf("[ERROR] Blink failed: %s\n", E502_StandGetErrorStr(&stand));
            }
        } else if (strcmp(cmd, "close") == 0) {
            E502_StandDisconnect(&stand);
            printf("[OK] Connection closed.\n");
        } else {
            printf("[UNKNOWN COMMAND] '%s'. Type 'help' for command list.\n", cmd);
        }
    }

    E502_StandDisconnect(&stand);
    printf("CLI terminated.\n");
    return 0;
}
