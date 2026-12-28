/* Low-latency binary IPC contract between glibc y900-ipe-3a (ipe_3a.c)
 * and the standalone Bionic worker running Y900's vendor com.qti.stats.*
 * (AEC/AWB/AF/PDLib) engines. Zero Bionic-in-glibc ABI clash. */
#ifndef Y900_STOCK_3A_IPC_H
#define Y900_STOCK_3A_IPC_H

#include <stdint.h>

#define STOCK_3A_MAGIC   0x59334131u /* "Y3A1" */
#define STOCK_3A_VERSION 1u
#define STOCK_3A_MAX_CELLS (64u * 48u)

enum stock_3a_sensor_id {
    STOCK_3A_SENSOR_OV13B10  = 0,
    STOCK_3A_SENSOR_SC820ACS = 1,
    STOCK_3A_SENSOR_OV02B10  = 2,
};

enum stock_3a_cmd {
    STOCK_3A_CMD_PING    = 1,
    STOCK_3A_CMD_INIT    = 2,
    STOCK_3A_CMD_PROCESS = 3,
    STOCK_3A_CMD_CLOSE   = 4,
};

struct stock_3a_hdr {
    uint32_t magic;
    uint16_t version;
    uint16_t cmd;
    uint32_t seq;
    uint32_t payload_len;
};

struct stock_3a_init_req {
    uint32_t sensor_id;      /* enum stock_3a_sensor_id */
    uint32_t width;
    uint32_t height;
    uint32_t fps_num;
    uint32_t fps_den;
    uint32_t enable_pdaf;
    char tuned_bin[192];     /* e.g. /usr/lib/y900-stock-3a/tuning/... */
};

struct stock_3a_stats_req {
    uint32_t frame_id;
    uint32_t grid_w;         /* up to 64 */
    uint32_t grid_h;         /* up to 48 */
    uint32_t cur_exp_ns;
    float    cur_analog_gain;
    float    cur_digital_gain;
    float    cur_lens_pos;   /* normalized 0..1 for gt9772b */
    uint16_t bg_r_avg;
    uint16_t bg_gr_avg;
    uint16_t bg_gb_avg;
    uint16_t bg_b_avg;
    int32_t  pdaf_phase_q8;  /* signed Q8 phase diff from PD stats */
    uint32_t pdaf_conf;
    uint32_t cell_count;
    uint32_t hist_bins[16];  /* compact luma histogram summary */
};

struct stock_3a_resp {
    int32_t  status;         /* 0 = ok */
    uint32_t flags;          /* bit0=aec, bit1=awb, bit2=pdaf, bit3=af */
    uint32_t exp_ns;
    float    analog_gain;
    float    digital_gain;
    float    r_gain;
    float    g_gain;
    float    b_gain;
    uint32_t cct_k;
    float    lux_index;
    float    lens_pos;       /* 0..1 normalized target for gt9772b */
    uint32_t af_state;       /* 0=idle,1=scanning,2=locked */
};

struct stock_3a_client;

/* Connects to Unix SEQPACKET socket path (or NULL to disable/fallback).
 * Honors Y900_IPE_STOCK_3A=1 opt-in env var (unset/0 disables). */
struct stock_3a_client *stock_3a_connect(const char *sock_path, int timeout_ms);
void stock_3a_set_timeout(struct stock_3a_client *c, int timeout_ms);
int stock_3a_init(struct stock_3a_client *c, const struct stock_3a_init_req *req,
                  struct stock_3a_resp *out);
int stock_3a_process(struct stock_3a_client *c, const struct stock_3a_stats_req *req,
                     struct stock_3a_resp *out);
void stock_3a_close(struct stock_3a_client *c);

#endif
