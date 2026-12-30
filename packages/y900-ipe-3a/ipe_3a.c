// SPDX-License-Identifier: GPL-2.0
/*
 * Standalone Y900 SM8750 IFE980 FD 3A/calibration helper.
 *
 * Captures SC820ACS/OV13B10 Bayer through CSID IPP -> VFE PIX and programs
 * calibrated stock AWB locus / CCT CCM / 17x13 LSC mesh / GLUT / ABF using
 * the kernel FD V4L2 controls. Prototype for Dux camera FD integration.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "y900_fd_calib.h"
#include "y900_p2_tuning.h"
#include "y900_eeprom_parse.h"
#include "stock_3a_ipc.h"
#include "ipe_provider.h"
#include "ipe_3a_lib.h"

#define CID_EXPOSURE_ID 0x00980911u
#define CID_ANALOGUE_GAIN_ID 0x009E0903u
#define CID_VBLANK_ID 0x009E0901u
#define CID_FOCUS_ABS_ID 0x009a090aU

#define CID_CC131 0x00981900u
#define CID_GLUT160 0x00981901u
#define CID_GLUT160_ENABLE 0x00981902u
#define CID_LSC502_ENABLE 0x00981903u
#define CID_LSC502_MESH 0x00981904u
#define CID_AE_BG_STATS 0x00981905u
#define CID_ABF451_STRENGTH 0x00981906u
#define CID_WB141 0x00981907u
#define CID_CAF_STATS 0x00981908u
#define CID_BLS_GAIN 0x00981909u
#define CID_PDPC_CFG 0x0098190au
#define CID_ABF451_LUT 0x0098190bu
#define CID_CAF_SEQ 0x0098190cu
#define CID_AE_BG_GRID 0x0098190du
#define CID_AE_BG64_PAGE 0x0098190eu
#define CID_AE_BG64_DATA 0x0098190fu

#define P2_CAP_BLS_GAIN     (1 << 0)
#define P2_CAP_PDPC_CFG     (1 << 1)
#define P2_CAP_ABF451_LUT   (1 << 2)
#define P2_CAP_CAF_SEQ      (1 << 3)
#define P2_CAP_AE_BG_GRID   (1 << 4)
#define P2_CAP_AE_BG64_PAGE (1 << 5)
#define P2_CAP_AE_BG64_DATA (1 << 6)

#define ABF451_LUT_WORDS 103u
#define ABF451_D860_MASK 0x00111101u
#define PDPC_CFG_MASK    0x0001b301u

#define AE_BG_CELLS 256
#define AE_BG_WORDS_PER_CELL 20
#define AE_BG64_W 64
#define AE_BG64_H 48
#define AE_BG64_CELLS (AE_BG64_W * AE_BG64_H)
#define AE_BG64_PAGE_CELLS 256
#define AE_BG64_PAGES (AE_BG64_CELLS / AE_BG64_PAGE_CELLS)
#define AE_BG64_WORDS (AE_BG64_CELLS * AE_BG_WORDS_PER_CELL)
#define CAF_GRID_W 4
#define CAF_GRID_H 3
#define CAF_CELLS 12
#define CAF_CELL_WORDS 24
#define AF_FINE_HIST_MAX 16
#define LSC_NODES Y900_FD_LSC_NODES
#define LSC_CHANNELS 4

static const struct y900_fd_calib *g_cal;
static int g_calib_enabled = 1;
static int g_lsc_enabled = 1;
static int g_awb_enabled = 1;
static int g_ae_enabled = 1;
static double g_y_target = 2200.0;
static int g_y_target_cli_set = 0;
static int g_dyn_iq_default = 1; /* standalone 3A helper Mode1 unless Y900_IPE_DYN_IQ=0 */
static int g_init_ct = 0;
static double g_init_r = 0.0, g_init_b = 0.0;
static int g_ae_hold = 0;
static double g_max_exp_ms = 50.0;
static double g_fixed_lift = -999.0;
static double g_fixed_contrast = -999.0;
static int g_fixed_abf = -1;

/* ROI luma-gradient sharpness metric for CDAF. (cx, cy) are normalized [0..1]. */
static double sharpness_nv12_roi(const unsigned char *buf, int w, int h, int bpl,
                                 float cx, float cy)
{
    if (!buf || w < 64 || h < 64 || bpl < w)
        return 0.0;
    int x0, x1, y0, y1;
    if (cx == 0.5f && cy == 0.5f) {
        x0 = w * 30 / 100; x1 = w * 70 / 100;
        y0 = h * 30 / 100; y1 = h * 70 / 100;
    } else {
        if (cx < 0.15f) cx = 0.15f;
        if (cx > 0.85f) cx = 0.85f;
        if (cy < 0.15f) cy = 0.15f;
        if (cy > 0.85f) cy = 0.85f;
        int rw = w * 36 / 100;
        int rh = h * 36 / 100;
        int px = (int)lroundf(cx * (float)w);
        int py = (int)lroundf(cy * (float)h);
        x0 = px - rw / 2; x1 = px + rw / 2;
        y0 = py - rh / 2; y1 = py + rh / 2;
    }
    x0 = x0 < 4 ? 4 : x0;
    y0 = y0 < 4 ? 4 : y0;
    x1 = x1 > w - 4 ? w - 4 : x1;
    y1 = y1 > h - 4 ? h - 4 : y1;
    if (x1 <= x0 || y1 <= y0)
        return 0.0;
    double grad = 0.0, lum = 0.0;
    long n = 0;
    for (int y = y0; y < y1; y += 4) {
        const unsigned char *row = buf + (size_t)y * bpl;
        const unsigned char *up = buf + (size_t)(y - 2) * bpl;
        const unsigned char *dn = buf + (size_t)(y + 2) * bpl;
        for (int x = x0; x < x1; x += 4) {
            int gx = (int)row[x + 2] - (int)row[x - 2];
            int gy = (int)dn[x] - (int)up[x];
            grad += (double)(gx * gx + gy * gy);
            lum += row[x];
            n++;
        }
    }
    if (n <= 0)
        return 0.0;
    double my = lum / (double)n;
    return (grad / (double)n) / fmax(my * my, 100.0) * 10000.0;
}

/* Simple center-ROI luma-gradient sharpness metric for CDAF. */
static double sharpness_nv12(const unsigned char *buf, int w, int h, int bpl)
{
    return sharpness_nv12_roi(buf, w, h, bpl, 0.5f, 0.5f);
}

static int xioctl(int fd, unsigned long req, void *arg)
{
    int r;
    do { r = ioctl(fd, req, arg); } while (r < 0 && errno == EINTR);
    return r;
}

static double mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static bool set_ctrl(int fd, uint32_t id, int value)
{
    struct v4l2_control c = { .id = id, .value = value };
    return xioctl(fd, VIDIOC_S_CTRL, &c) == 0;
}

static bool get_ctrl(int fd, uint32_t id, int *value)
{
    struct v4l2_control c = { .id = id };
    if (xioctl(fd, VIDIOC_G_CTRL, &c) != 0)
        return false;
    *value = c.value;
    return true;
}

static bool set_ext_bytes(int fd, uint32_t id, const void *ptr, size_t size)
{
    struct v4l2_ext_control c = {
        .id = id, .size = (uint32_t)size, .ptr = (void *)ptr,
    };
    struct v4l2_ext_controls cs = {
        .which = 0, .count = 1, .controls = &c,
    };
    return xioctl(fd, VIDIOC_S_EXT_CTRLS, &cs) == 0;
}

static bool get_ext_bytes(int fd, uint32_t id, void *ptr, size_t size)
{
    struct v4l2_ext_control c = {
        .id = id, .size = (uint32_t)size, .ptr = ptr,
    };
    struct v4l2_ext_controls cs = {
        .which = 0, .count = 1, .controls = &c,
    };
    return xioctl(fd, VIDIOC_G_EXT_CTRLS, &cs) == 0;
}

static bool set_exp_gain_cooldown(int sensor_fd, int exp, int gain)
{
    struct v4l2_ext_control cs[2];
    memset(cs, 0, sizeof(cs));
    cs[0].id = CID_EXPOSURE_ID;
    cs[0].value = exp;
    cs[1].id = CID_ANALOGUE_GAIN_ID;
    cs[1].value = gain;
    struct v4l2_ext_controls ctrls;
    memset(&ctrls, 0, sizeof(ctrls));
    ctrls.which = 0;
    ctrls.count = 2;
    ctrls.controls = cs;
    if (xioctl(sensor_fd, VIDIOC_S_EXT_CTRLS, &ctrls) == 0)
        return true;
    bool a = set_ctrl(sensor_fd, CID_EXPOSURE_ID, exp);
    bool b = set_ctrl(sensor_fd, CID_ANALOGUE_GAIN_ID, gain);
    return a || b;
}

static bool query_range(int fd, uint32_t id, int *min, int *max, int *def)
{
    struct v4l2_queryctrl qc;
    memset(&qc, 0, sizeof(qc));
    qc.id = id;
    if (xioctl(fd, VIDIOC_QUERYCTRL, &qc) != 0 || qc.maximum < qc.minimum)
        return false;
    *min = qc.minimum;
    *max = qc.maximum;
    *def = qc.default_value;
    return true;
}

static bool probe_ctrl_exists(int fd, uint32_t id)
{
    if (fd < 0)
        return false;
    struct v4l2_query_ext_ctrl q;
    memset(&q, 0, sizeof(q));
    q.id = id;
    if (xioctl(fd, VIDIOC_QUERY_EXT_CTRL, &q) == 0 &&
        !(q.flags & V4L2_CTRL_FLAG_DISABLED))
        return true;
    struct v4l2_queryctrl qc;
    memset(&qc, 0, sizeof(qc));
    qc.id = id;
    return xioctl(fd, VIDIOC_QUERYCTRL, &qc) == 0 &&
           !(qc.flags & V4L2_CTRL_FLAG_DISABLED);
}

static int probe_p2_caps(int vfe_fd)
{
    int caps = 0;
    if (probe_ctrl_exists(vfe_fd, CID_BLS_GAIN))     caps |= P2_CAP_BLS_GAIN;
    if (probe_ctrl_exists(vfe_fd, CID_PDPC_CFG))     caps |= P2_CAP_PDPC_CFG;
    if (probe_ctrl_exists(vfe_fd, CID_ABF451_LUT))   caps |= P2_CAP_ABF451_LUT;
    if (probe_ctrl_exists(vfe_fd, CID_CAF_SEQ))      caps |= P2_CAP_CAF_SEQ;
    if (probe_ctrl_exists(vfe_fd, CID_AE_BG_GRID))   caps |= P2_CAP_AE_BG_GRID;
    if (probe_ctrl_exists(vfe_fd, CID_AE_BG64_PAGE)) caps |= P2_CAP_AE_BG64_PAGE;
    if (probe_ctrl_exists(vfe_fd, CID_AE_BG64_DATA)) caps |= P2_CAP_AE_BG64_DATA;
    return caps;
}

/* Find /dev node by sysfs video4linux name (exact or prefix). */
static int __attribute__((unused)) find_dev_node(const char *want, bool prefix, char *out, size_t outlen)
{
    DIR *dir = opendir("/sys/class/video4linux");
    if (!dir)
        return -1;
    struct dirent *de;
    int found = -1;
    while ((de = readdir(dir))) {
        if (strncmp(de->d_name, "video", 5) != 0 &&
            strncmp(de->d_name, "v4l-subdev", 10) != 0)
            continue;
        char path[512], name[128];
        snprintf(path, sizeof(path), "/sys/class/video4linux/%s/name", de->d_name);
        FILE *f = fopen(path, "r");
        if (!f)
            continue;
        if (fgets(name, sizeof(name), f)) {
            size_t n = strlen(name);
            while (n && (name[n - 1] == '\n' || name[n - 1] == '\r'))
                name[--n] = 0;
            bool match = prefix ? strncmp(name, want, strlen(want)) == 0
                                : strcmp(name, want) == 0;
            if (match) {
                snprintf(out, outlen, "/dev/%.*s",
                         (int)(outlen > 6 ? outlen - 6 : 0), de->d_name);
                found = 0;
                fclose(f);
                break;
            }
        }
        fclose(f);
    }
    closedir(dir);
    return found;
}

static double clampd(double v, double lo, double hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int env_flag_default(const char *name, int def)
{
    const char *v = getenv(name);
    if (!v || !*v) return def;
    if (!strcmp(v, "0") || !strcmp(v, "off") || !strcmp(v, "false") ||
        !strcmp(v, "OFF") || !strcmp(v, "FALSE"))
        return 0;
    return 1;
}

double ipe_3a_select_y_target(int dyn_iq, int linear_gamma152,
                              int has_explicit, double explicit_target)
{
    if (has_explicit && isfinite(explicit_target) &&
        explicit_target >= 400.0 && explicit_target <= 8000.0)
        return explicit_target;
    if (dyn_iq && linear_gamma152)
        return IPE_3A_SINGLE_GAMMA_Y_TARGET;
    return 2200.0;
}

static double env_explicit_y_target(int *has_explicit)
{
    const char *s = getenv("Y900_IPE_Y_TARGET");
    if (has_explicit) *has_explicit = 0;
    if (!s || !*s) return 0.0;
    char *end = NULL;
    double v = strtod(s, &end);
    if (end == s || !end || *end != '\0' || !isfinite(v) || v < 400.0 || v > 8000.0)
        return 0.0;
    if (has_explicit) *has_explicit = 1;
    return v;
}

static double compute_y_target_from_env(int allow_cli)
{
    int has_explicit = 0;
    double explicit_target = env_explicit_y_target(&has_explicit);
    if (allow_cli && g_y_target_cli_set) {
        has_explicit = 1;
        explicit_target = g_y_target;
    }
    int dyn_iq = env_flag_default("Y900_IPE_DYN_IQ", g_dyn_iq_default);
    /* Default 0 (#147): linear_gamma152=1 outputs raw linear (ref/255)^2.2. */
    int lin_gamma = env_flag_default("Y900_IPE_LINEAR_GAMMA152", 0);
    return ipe_3a_select_y_target(dyn_iq, lin_gamma, has_explicit, explicit_target);
}

double ipe_3a_resolve_y_target_env(void)
{
    return compute_y_target_from_env(0);
}

void ipe_3a_set_default_dyn_iq(int enabled)
{
    g_dyn_iq_default = enabled ? 1 : 0;
}

static int linear_gamma152_active(void)
{
    return g_calib_enabled && env_flag_default("Y900_IPE_DYN_IQ", g_dyn_iq_default) &&
           env_flag_default("Y900_IPE_LINEAR_GAMMA152", 0) ? 1 : 0;
}

static int __attribute__((unused)) clamp_af_max(int hw_min, int hw_max)
{
    int cap = 480;
    const char *v = getenv("Y900_IPE_AF_MAX");
    if (v && *v) {
        char *end = NULL;
        long parsed = strtol(v, &end, 10);
        if (end != v && *end == '\0' && parsed >= hw_min)
            cap = (int)parsed;
    }
    int hi = hw_max > cap ? cap : hw_max;
    if (hi < hw_min) hi = hw_min;
    return hi;
}

/* Decode Titan 980 HAF10 4x3x24-u32 CAF stats with Gaussian ROI weighting
 * against the active crop [0.125, 0.875] (CAFParseStatsAdvanced layout). */
static double caf_stats_fom_roi(const uint32_t *stats, float cx, float cy)
{
    if (!stats || !caf_roi_in_grid(cx, cy))
        return 0.0;
    double rcx = clampd((double)cx, 0.0, 1.0);
    double rcy = clampd((double)cy, 0.0, 1.0);
    const double inv_2s2 = 1.0 / (2.0 * 0.22 * 0.22);
    double wsum = 0.0, wtot = 0.0;
    for (int i = 0; i < CAF_CELLS; i++) {
        int row = i / CAF_GRID_W;
        int col = i % CAF_GRID_W;
        const uint32_t *w = stats + i * CAF_CELL_WORDS;
        double cell_fom = 0.0;
        int active_banks = 0;
        for (int b = 0; b < 6; b++) {
            uint64_t q0 = ((uint64_t)w[4 * b + 1] << 32) | (uint64_t)w[4 * b];
            uint64_t cnt = (q0 >> 39) & 0x7fffffULL;
            uint64_t sum = q0 & 0x1fffffffffULL;
            uint64_t q1 = ((uint64_t)w[4 * b + 3] << 32) | (uint64_t)w[4 * b + 2];
            uint64_t sharp = q1 & 0xffffffffffULL;
            if (cnt > 0) {
                double my = (double)sum / (double)cnt;
                double ms = (double)sharp / (double)cnt;
                cell_fom += ms / fmax(my, 16.0);
                active_banks++;
            }
        }
        if (active_banks > 0) {
            double cx_cell = 0.125 + (((double)col + 0.5) / (double)CAF_GRID_W) * 0.75;
            double cy_cell = 0.125 + (((double)row + 0.5) / (double)CAF_GRID_H) * 0.75;
            double dx = rcx - cx_cell;
            double dy = rcy - cy_cell;
            double gw = exp(-((dx * dx + dy * dy) * inv_2s2));
            wsum += gw * cell_fom;
            wtot += gw;
        }
    }
    if (wtot <= 0.0 || wsum <= 0.0)
        return 0.0;
    return wsum / wtot;
}

static int g_caf_seq_fd = -1;
static int g_caf_seq_supported = 0;

static double measure_caf_roi(int vfe_fd, float cx, float cy)
{
    if (vfe_fd < 0)
        return 0.0;
    uint32_t buf[CAF_CELLS * CAF_CELL_WORDS];
    if (env_flag_default("Y900_IPE_CAF_PAIRED", 1)) {
        if (g_caf_seq_fd != vfe_fd) {
            g_caf_seq_fd = vfe_fd;
            g_caf_seq_supported = probe_ctrl_exists(vfe_fd, CID_CAF_SEQ) ? 1 : 0;
        }
        if (g_caf_seq_supported) {
            bool paired = false;
            for (int attempt = 0; attempt < 3; attempt++) {
                uint32_t s1 = 0, s2 = 0;
                if (!get_ext_bytes(vfe_fd, CID_CAF_SEQ, &s1, sizeof(s1)))
                    return 0.0;
                memset(buf, 0, sizeof(buf));
                if (!get_ext_bytes(vfe_fd, CID_CAF_STATS, buf, sizeof(buf)))
                    return 0.0;
                if (!get_ext_bytes(vfe_fd, CID_CAF_SEQ, &s2, sizeof(s2)))
                    return 0.0;
                if (s1 == s2) {
                    paired = true;
                    break;
                }
            }
            if (!paired)
                return 0.0;
            return caf_stats_fom_roi(buf, cx, cy);
        }
    }
    memset(buf, 0, sizeof(buf));
    if (!get_ext_bytes(vfe_fd, CID_CAF_STATS, buf, sizeof(buf)))
        return 0.0;
    return caf_stats_fom_roi(buf, cx, cy);
}

static double __attribute__((unused))
measure_caf_or_nv12(int vfe_fd, const unsigned char *buf, int w, int h, int bpl,
                    float cx, float cy)
{
    if (env_flag_default("Y900_IPE_HW_CAF", 1) && vfe_fd >= 0 &&
        caf_roi_in_grid(cx, cy)) {
        double caf = measure_caf_roi(vfe_fd, cx, cy);
        if (caf > 0.0)
            return caf;
    }
    return sharpness_nv12_roi(buf, w, h, bpl, cx, cy);
}

static uint32_t clamp_wb_q10(double g)
{
    long q = lround(g * 1024.0);
    if (q < 512) q = 512;
    if (q > 4096) q = 4096;
    return (uint32_t)q;
}

/* Kernel camss-vfe-980-fd.c expects WB141 words in { G, B, R } Q10 order. */
static void pack_wb141(double rgain, double bgain, uint32_t wb[3])
{
    wb[0] = 1024u;
    wb[1] = clamp_wb_q10(bgain);
    wb[2] = clamp_wb_q10(rgain);
}

static void awb_debias_wb141(double g_sum, double r_sum, double b_sum,
                             double applied_r, double applied_b,
                             double *rt, double *bt)
{
    if (rt) *rt = (g_sum / r_sum) * applied_r;
    if (bt) *bt = (g_sum / b_sum) * applied_b;
}

static void read_rgb_trim(double *r_mult, double *b_mult)
{
    double r = 1.0, g = 1.0, b = 1.0;
    const char *env = getenv("Y900_IPE_RGB_TRIM");
    if (env && *env) {
        double pr = 1.0, pg = 1.0, pb = 1.0;
        if (sscanf(env, "%lf,%lf,%lf", &pr, &pg, &pb) == 3 &&
            isfinite(pr) && isfinite(pg) && isfinite(pb)) {
            r = clampd(pr, 0.8, 1.25);
            g = clampd(pg, 0.8, 1.25);
            b = clampd(pb, 0.8, 1.25);
        }
    }
    if (r_mult) *r_mult = r / g;
    if (b_mult) *b_mult = b / g;
}

static double awb_alpha_for(uint64_t frame, const struct y900_fd_calib *cal, double gain_x)
{
    double alpha = frame <= 4 ? 0.50 : 0.25;
    if (gain_x > 6.0 && cal && cal->name && !strcmp(cal->name, "sc820acs"))
        alpha *= clampd(6.0 / gain_x, 0.35, 1.0);
    return alpha;
}

static double awb_y_min_for(const struct y900_fd_calib *cal, double gain_x)
{
    if (gain_x > 6.0 && cal && cal->name && !strcmp(cal->name, "sc820acs"))
        return 60.0;
    return 40.0;
}

/* Softly pull off-locus AWB gain estimates toward the calibrated Planckian
 * locus in log-gain space; tightens automatically on sc820acs above 6x gain. */
static void awb_apply_planckian_constraint(const struct y900_fd_calib *cal,
                                           double gain_x, double *rt, double *bt)
{
    if (!cal || cal->locus_count <= 0 || !rt || !bt || *rt <= 1e-6 || *bt <= 1e-6)
        return;
    double lx = log(*rt);
    double ly = log(*bt);
    double best_d = 1e9;
    double best_px = lx, best_py = ly;
    if (cal->locus_count == 1) {
        best_px = log(1.0 / cal->locus[0].rg);
        best_py = log(1.0 / cal->locus[0].bg);
        best_d = hypot(lx - best_px, ly - best_py);
    } else {
        for (int i = 0; i + 1 < cal->locus_count; i++) {
            double x0 = log(1.0 / cal->locus[i].rg);
            double y0 = log(1.0 / cal->locus[i].bg);
            double x1 = log(1.0 / cal->locus[i + 1].rg);
            double y1 = log(1.0 / cal->locus[i + 1].bg);
            double dx = x1 - x0;
            double dy = y1 - y0;
            double len2 = dx * dx + dy * dy;
            double t = len2 > 1e-12
                           ? clampd(((lx - x0) * dx + (ly - y0) * dy) / len2, 0.0, 1.0)
                           : 0.0;
            double px = x0 + t * dx;
            double py = y0 + t * dy;
            double d = hypot(lx - px, ly - py);
            if (d < best_d) {
                best_d = d;
                best_px = px;
                best_py = py;
            }
        }
    }
    int is_sc820_hg = (gain_x > 6.0 && cal->name && !strcmp(cal->name, "sc820acs"));
    double thresh = is_sc820_hg ? 0.12 : 0.18;
    double max_pull = is_sc820_hg ? 0.75 : 0.65;
    if (best_d > thresh) {
        double w = clampd((best_d - thresh) / (0.55 - thresh), 0.0, 1.0) * max_pull;
        *rt = exp((1.0 - w) * lx + w * best_px);
        *bt = exp((1.0 - w) * ly + w * best_py);
    }
}

/* Align an exposure line count to the nearest 10 ms (50 Hz half-period). */
static int snap_exp_half_cycle(int exp_lines, double line_us, int exp_min, int exp_max)
{
    double exp_us = (double)exp_lines * line_us;
    if (exp_us < 10000.0)
        return exp_lines;
    double half_f = exp_us / 10000.0;
    int half = (int)floor(half_f + 0.5);
    if (half < 1)
        half = 1;
    int snapped = (int)lround((half * 10000.0) / line_us);
    return (int)clampd(snapped, exp_min, exp_max);
}

/* Compute the VBLANK value needed to raise exp_max to target_lines. */
static int compute_vblank_for_exp(int cur_exp_max, int cur_vb, int target_lines,
                                  int vb_min, int vb_max)
{
    if (target_lines <= cur_exp_max)
        return cur_vb;
    return (int)clampd((double)cur_vb + (target_lines - cur_exp_max),
                       (double)vb_min, (double)vb_max);
}

/* Compute the VBLANK value for either expanding or shrinking exp_max. */
static int compute_vblank_target(int cur_exp_max, int cur_vb, int target_lines,
                                 int vb_min, int vb_max)
{
    return (int)clampd((double)cur_vb + ((double)target_lines - (double)cur_exp_max),
                       (double)vb_min, (double)vb_max);
}

/* Floor an exposure limit to the largest 10 ms (50 Hz half-cycle) multiple
 * fitting within min(max_lines, exp_max). */
static int snap_still_exp_half_cycle(int max_lines, double line_us,
                                     int exp_min, int exp_max)
{
    int lim = max_lines < exp_max ? max_lines : exp_max;
    if (lim < exp_min)
        lim = exp_min;
    if (line_us <= 0.0)
        return lim;
    double lim_us = (double)lim * line_us;
    if (lim_us < 10000.0)
        return lim;
    /* Add half a line to tolerate lround() truncation of exact 10 ms multiples
     * (e.g. 100 ms on sc820acs: 7727 * 12.9412 = 99996.65 us). */
    int half = (int)floor((lim_us + 0.5 * line_us) / 10000.0);
    if (half < 1)
        half = 1;
    int snapped = (int)lround((half * 10000.0) / line_us);
    if (snapped > lim)
        snapped = (half > 1) ? (int)lround(((half - 1) * 10000.0) / line_us) : lim;
    return (int)clampd((double)snapped, (double)exp_min, (double)exp_max);
}

/* Gain-aware IFE980 GLUT160 shadow lift ceiling to avoid amplifying noise. */
static double compute_lift_cap(double gain_x, double y_mean, double y_target)
{
    double gx = (isfinite(gain_x) && gain_x > 1.0) ? gain_x : 1.0;
    double cap = (gx <= 2.0) ? 0.55
                             : clampd(0.55 - 0.11 * log2(gx / 2.0), 0.18, 0.55);
    if (gx >= 8.0 && y_target > 0.0 && y_mean < 0.75 * y_target)
        cap = fmin(cap, 0.18);
    return cap;
}

static double resolve_preview_max_exp_ms(void)
{
    const char *s = getenv("Y900_IPE_PREVIEW_MAX_EXP_MS");
    if (!s || !*s)
        return 66.7;
    char *end = NULL;
    double v = strtod(s, &end);
    if (end == s || !end || *end != '\0' || !isfinite(v) || v <= 0.0)
        return 66.7;
    return clampd(v, 33.3, 250.0);
}

static double resolve_still_max_exp_ms(const char *sensor_name)
{
    double def = (sensor_name && !strcmp(sensor_name, "ov13b10")) ? 125.0 : 100.0;
    const char *s = getenv("Y900_IPE_STILL_MAX_EXP_MS");
    if (!s || !*s)
        return def;
    char *end = NULL;
    double v = strtod(s, &end);
    if (end == s || !end || *end != '\0' || !isfinite(v))
        return def;
    if (v <= 0.0)
        return 0.0;
    return clampd(v, 33.3, 500.0);
}

static double vblank_tier_target_ms(int tier, double preview_max_ms)
{
    if (tier <= 0)
        return 33.3;
    if (tier == 1)
        return 50.0;
    return preview_max_ms > 50.0 ? preview_max_ms : 50.0;
}

/* Dynamic preview VBLANK tier selector with hysteresis:
 *   Tier 0 (33.3 ms, ~30 fps): shrink when exp <= 30 ms and gain_x <= 1.25x.
 *   Tier 1 (50.0 ms, ~20 fps): default/mid tier (33.3 < exp <= 50 or gain >= 1.8x).
 *   Tier 2 (preview_max_ms, ~15 fps): expand when exp >= 48 ms and gain >= 5.5x;
 *          shrink back to Tier 1 only when gain_x <= 3.5x. */
static int select_vblank_tier(int cur_tier, double target_exp_ms,
                              double gain_x, double preview_max_ms)
{
    int allow_t2 = (preview_max_ms > 50.5);
    if (cur_tier <= 0) {
        if (allow_t2 && target_exp_ms >= 48.0 && gain_x >= 5.5)
            return 2;
        if (target_exp_ms > 33.3 || gain_x >= 1.8)
            return 1;
        return 0;
    }
    if (cur_tier == 1) {
        if (target_exp_ms <= 30.0 && gain_x <= 1.25)
            return 0;
        if (allow_t2 && target_exp_ms >= 48.0 && gain_x >= 5.5)
            return 2;
        return 1;
    }
    /* cur_tier >= 2 */
    if (!allow_t2 || gain_x <= 3.5)
        return 1;
    return 2;
}

/* Pure calculation for still-capture equivalent long-exposure / lower-gain swap.
 * Returns 1 if a lower-gain swap should be applied, 0 otherwise. */
static int compute_still_exp_swap(int cur_exp, int cur_gain, int cur_exp_max,
                                  int exp_min, int gain_min, int gain_max,
                                  int gain_unity, int cur_vb, int vb_min, int vb_max,
                                  double line_us, double still_max_ms,
                                  int *out_vb, int *out_exp, int *out_gain,
                                  double *out_exp_ms, double *out_gain_x)
{
    if (still_max_ms <= 0.0 || line_us <= 0.0 || gain_unity <= 0 || cur_exp <= 0)
        return 0;
    double cur_gain_x = (double)cur_gain / (double)gain_unity;
    double cur_exp_ms = (double)cur_exp * line_us / 1000.0;
    if (cur_gain_x <= 2.2 || cur_exp_ms >= still_max_ms)
        return 0;
    double min_gx = (double)gain_min / (double)gain_unity;
    double max_gx = (double)gain_max / (double)gain_unity;
    double total_exp = (double)cur_exp * cur_gain_x;
    int max_lines = (int)lround(still_max_ms * 1000.0 / line_us);
    int energy_lines = (int)lround(clampd(total_exp / fmax(1e-6, min_gx),
                                          (double)exp_min, (double)max_lines));
    int target_lines = max_lines < energy_lines ? max_lines : energy_lines;
    int new_vb = compute_vblank_for_exp(cur_exp_max, cur_vb, target_lines,
                                        vb_min, vb_max);
    int new_exp_max = cur_exp_max + (new_vb - cur_vb);
    if (new_exp_max < exp_min)
        new_exp_max = exp_min;
    int still_exp = snap_still_exp_half_cycle(target_lines, line_us,
                                              exp_min, new_exp_max);
    if (still_exp <= cur_exp)
        return 0;
    double still_gx = clampd(total_exp / fmax(1.0, (double)still_exp), min_gx, max_gx);
    int still_gain = (int)lround(clampd(still_gx * (double)gain_unity,
                                        (double)gain_min, (double)gain_max));
    if (still_gain >= cur_gain)
        return 0;
    if (out_vb) *out_vb = new_vb;
    if (out_exp) *out_exp = still_exp;
    if (out_gain) *out_gain = still_gain;
    if (out_exp_ms) *out_exp_ms = (double)still_exp * line_us / 1000.0;
    if (out_gain_x) *out_gain_x = (double)still_gain / (double)gain_unity;
    return 1;
}

static int32_t s12(double v)
{
    long r = lround(clampd(v, -2048.0, 2047.0));
    return (int32_t)((r < 0 ? (r + 4096) : r) & 0xFFF);
}

static void locus_at(const struct y900_fd_calib *cal, double ct, double *rg, double *bg)
{
    if (ct <= cal->locus[0].ct) {
        *rg = cal->locus[0].rg; *bg = cal->locus[0].bg; return;
    }
    for (int i = 0; i + 1 < cal->locus_count; i++) {
        const struct y900_fd_locus_pt *a = &cal->locus[i], *b = &cal->locus[i + 1];
        if (ct <= b->ct) {
            double t = (ct - a->ct) / (double)(b->ct - a->ct);
            *rg = a->rg + (b->rg - a->rg) * t;
            *bg = a->bg + (b->bg - a->bg) * t;
            return;
        }
    }
    *rg = cal->locus[cal->locus_count - 1].rg;
    *bg = cal->locus[cal->locus_count - 1].bg;
}

/* Map raw WB gains (G/R, G/B) back to CCT through calibrated locus R/B ratio. */
static double cct_from_gains(const struct y900_fd_calib *cal, double rgain, double bgain)
{
    if (bgain <= 1e-6)
        return cal->locus[cal->locus_count - 1].ct;
    double ratio = rgain / bgain; /* locus bg/rg = (G/Rgain)/(G/Bgain) */
    double prev_r = cal->locus[0].bg / cal->locus[0].rg;
    if (ratio <= prev_r)
        return cal->locus[0].ct;
    for (int i = 1; i < cal->locus_count; i++) {
        double cur_r = cal->locus[i].bg / cal->locus[i].rg;
        if (ratio <= cur_r) {
            double t = (ratio - prev_r) / (cur_r - prev_r);
            return cal->locus[i - 1].ct + (cal->locus[i].ct - cal->locus[i - 1].ct) * t;
        }
        prev_r = cur_r;
    }
    return cal->locus[cal->locus_count - 1].ct;
}

static int lsc_index_at(const struct y900_fd_calib *cal, double ct)
{
    int best = 0;
    double best_dist = 1e9;
    for (int i = 0; i < cal->lsc_count; i++) {
        const struct y900_fd_lsc_map *m = &cal->lsc[i];
        if (ct >= m->ct_min && ct <= m->ct_max)
            return i;
        double d = ct < m->ct_min ? m->ct_min - ct : ct - m->ct_max;
        if (d < best_dist) { best = i; best_dist = d; }
    }
    return best;
}

static int lsc_index_hysteresis(const struct y900_fd_calib *cal, double ct,
                                int cur_idx, double hyst);

static double lsc_band_mid(const struct y900_fd_calib *cal, int i)
{
    const struct y900_fd_lsc_map *m = &cal->lsc[i];
    if (i == 0 && m->ct_min == 0)
        return (double)cal->locus[0].ct;
    if (i == cal->lsc_count - 1 && m->ct_max >= 9000)
        return fmax((double)m->ct_min, (double)cal->locus[cal->locus_count - 1].ct);
    return 0.5 * ((double)m->ct_min + (double)m->ct_max);
}

static void lsc_interp_at(const struct y900_fd_calib *cal, double ct,
                          uint16_t out[4][Y900_FD_LSC_NODES])
{
    if (!cal || cal->lsc_count <= 0)
        return;
    int n = cal->lsc_count;
    if (n == 1 || ct <= lsc_band_mid(cal, 0)) {
        memcpy(out, cal->lsc[0].mesh, sizeof(cal->lsc[0].mesh));
        return;
    }
    if (ct >= lsc_band_mid(cal, n - 1)) {
        memcpy(out, cal->lsc[n - 1].mesh, sizeof(cal->lsc[n - 1].mesh));
        return;
    }
    for (int i = 0; i + 1 < n; i++) {
        double m0 = lsc_band_mid(cal, i);
        double m1 = lsc_band_mid(cal, i + 1);
        if (ct <= m1) {
            double t = (m1 > m0) ? clampd((ct - m0) / (m1 - m0), 0.0, 1.0) : 0.0;
            const struct y900_fd_lsc_map *a = &cal->lsc[i];
            const struct y900_fd_lsc_map *b = &cal->lsc[i + 1];
            for (int ch = 0; ch < LSC_CHANNELS; ch++) {
                for (int k = 0; k < Y900_FD_LSC_NODES; k++) {
                    double v = (double)a->mesh[ch][k] * (1.0 - t) +
                               (double)b->mesh[ch][k] * t;
                    out[ch][k] = (uint16_t)lround(clampd(v, 1024.0, 16383.0));
                }
            }
            return;
        }
    }
    memcpy(out, cal->lsc[n - 1].mesh, sizeof(cal->lsc[n - 1].mesh));
}

static void ccm_at(const struct y900_fd_calib *cal, double ct, double m[3][3])
{
    const struct y900_fd_ccm_pt *a = &cal->ccm[0], *b = &cal->ccm[cal->ccm_count - 1];
    if (ct <= a->ct) {
        memcpy(m, a->m, sizeof(a->m));
        return;
    }
    if (ct >= b->ct) {
        memcpy(m, b->m, sizeof(b->m));
        return;
    }
    for (int i = 0; i + 1 < cal->ccm_count; i++) {
        a = &cal->ccm[i];
        b = &cal->ccm[i + 1];
        if (ct <= b->ct) {
            double t = (ct - a->ct) / (double)(b->ct - a->ct);
            for (int r = 0; r < 3; r++)
                for (int c = 0; c < 3; c++)
                    m[r][c] = a->m[r][c] + (b->m[r][c] - a->m[r][c]) * t;
            return;
        }
    }
}

static void pack_cc131_words(double rgain, double bgain, double ct, uint32_t words[10])
{
    double ccm[3][3], m[3][3];
    ccm_at(g_cal, ct, ccm);
    double wb[3] = { rgain, 1.0, bgain }; /* [R, G, B] */
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            m[r][c] = ccm[r][c] * wb[c] * 256.0;
    const int order[3] = { 1, 2, 0 }; /* hardware input columns G,B,R */
    memset(words, 0, sizeof(uint32_t) * 10);
    for (int ci = 0; ci < 3; ci++) {
        int in_ch = order[ci];
        int32_t cg = s12(m[1][in_ch]);
        int32_t cb = s12(m[2][in_ch]);
        int32_t cr = s12(m[0][in_ch]);
        words[ci * 2 + 0] = (uint32_t)(cg & 0xFFFF) | ((uint32_t)(cb & 0xFFFF) << 16);
        words[ci * 2 + 1] = (uint32_t)cr;
    }
    words[9] = 1;
}

static bool program_cc131(int vfe_fd, double rgain, double bgain, double ct)
{
    uint32_t words[10];
    pack_cc131_words(rgain, bgain, ct, words);
    return set_ext_bytes(vfe_fd, CID_CC131, words, sizeof(words));
}

static void build_glut160_lut(double shadow_lift, double contrast, uint32_t lut[3 * 64])
{
    int pts[65];
    for (int i = 0; i < 65; i++) {
        double x = i / 64.0;
        double xh = (x * (1.0 + shadow_lift)) / (1.0 + shadow_lift * x);
        double y = pow(clampd(xh, 0.0, 1.0), 1.0 / 2.2);
        if (contrast > 0.001) {
            double s = y * y * (3.0 - 2.0 * y);
            y = y * (1.0 - contrast) + s * contrast;
        }
        pts[i] = (int)lround(clampd(y * 1023.0, 0.0, 1023.0));
    }
    for (int i = 0; i < 64; i++) {
        uint32_t base = (uint32_t)pts[i] & 0x3FF;
        int32_t delta = pts[i + 1] - pts[i];
        uint32_t v = ((uint32_t)(delta & 0x3FF) << 10) | base;
        lut[0 * 64 + i] = v;
        lut[1 * 64 + i] = v;
        lut[2 * 64 + i] = v;
    }
}

static bool program_glut160(int vfe_fd, double shadow_lift, double contrast)
{
    uint32_t lut[3 * 64];
    build_glut160_lut(shadow_lift, contrast, lut);
    if (!set_ext_bytes(vfe_fd, CID_GLUT160, lut, sizeof(lut)))
        return false;
    return set_ctrl(vfe_fd, CID_GLUT160_ENABLE, 1);
}

static void compute_eff_wb(double rgain, double bgain, double *eff_r, double *eff_b)
{
    double r_trim = 1.0, b_trim = 1.0;
    read_rgb_trim(&r_trim, &b_trim);
    if (eff_r) *eff_r = clampd(rgain * r_trim, 0.5, 4.0);
    if (eff_b) *eff_b = clampd(bgain * b_trim, 0.5, 4.0);
}

static int awb_should_program(double cur_ct, double new_ct,
                              double last_r, double last_b,
                              double eff_r, double eff_b, uint64_t frame)
{
    return fabs(new_ct - cur_ct) >= 150.0 || frame <= 6 ||
           fabs(eff_r - last_r) >= 0.015 || fabs(eff_b - last_b) >= 0.015;
}

static int lsc_interp_should_update(double last_ct, double ct,
                                    uint64_t last_frame, uint64_t frame, int force)
{
    if (force)
        return 1;
    if (fabs(ct - last_ct) < 60.0)
        return 0;
    if (frame <= 6 || (frame >= last_frame && frame - last_frame >= 4))
        return 1;
    return 0;
}

struct wb_ccm_plan {
    int bayer_wb;
    uint32_t wb141[3];         /* {G, B, R} Q10 */
    double ccm_rgain, ccm_bgain; /* WB multipliers folded into CC131 */
    double applied_r, applied_b; /* effective WB applied via WB141 */
};

static void build_wb_ccm_plan(double rgain, double bgain, int bayer_wb,
                              struct wb_ccm_plan *plan)
{
    double eff_r = 1.0, eff_b = 1.0;
    compute_eff_wb(rgain, bgain, &eff_r, &eff_b);
    memset(plan, 0, sizeof(*plan));
    plan->bayer_wb = bayer_wb ? 1 : 0;
    if (plan->bayer_wb) {
        pack_wb141(eff_r, eff_b, plan->wb141);
        plan->ccm_rgain = 1.0;
        plan->ccm_bgain = 1.0;
        plan->applied_r = (double)plan->wb141[2] / 1024.0;
        plan->applied_b = (double)plan->wb141[1] / 1024.0;
    } else {
        plan->wb141[0] = 1024u;
        plan->wb141[1] = 1024u;
        plan->wb141[2] = 1024u;
        plan->ccm_rgain = eff_r;
        plan->ccm_bgain = eff_b;
        plan->applied_r = 1.0;
        plan->applied_b = 1.0;
    }
}

static void program_wb_and_ccm(int vfe_fd, double rgain, double bgain, double ct,
                               double *applied_r, double *applied_b)
{
    struct wb_ccm_plan plan;
    build_wb_ccm_plan(rgain, bgain, env_flag_default("Y900_IPE_BAYER_WB", 1), &plan);
    if (!set_ext_bytes(vfe_fd, CID_WB141, plan.wb141, sizeof(plan.wb141)))
        fprintf(stderr, "warn: WB141 %s failed\n", plan.bayer_wb ? "bayer" : "unity");
    if (!program_cc131(vfe_fd, plan.ccm_rgain, plan.ccm_bgain, ct))
        fprintf(stderr, "warn: CC131 failed\n");
    if (applied_r) *applied_r = plan.applied_r;
    if (applied_b) *applied_b = plan.applied_b;
}

static bool program_lsc_mesh(int vfe_fd, const uint16_t mesh[4][Y900_FD_LSC_NODES])
{
    size_t sz = sizeof(uint16_t) * 4 * Y900_FD_LSC_NODES;
    struct v4l2_ext_control qc;
    struct v4l2_ext_controls qcs;
    memset(&qc, 0, sizeof(qc));
    memset(&qcs, 0, sizeof(qcs));
    qc.id = CID_LSC502_MESH;
    qc.size = 0;
    qcs.which = 0;
    qcs.count = 1;
    qcs.controls = &qc;
    int qr = xioctl(vfe_fd, VIDIOC_G_EXT_CTRLS, &qcs);
    int qerr = errno;
    unsigned int expect = qc.size;
    /*
     * A zero-sized G_EXT_CTRLS is a size query: the kernel returns -ENOSPC
     * and fills qc.size with the expected payload size. Only a zero size or
     * an unrelated error is a real failure.
     */
    if (expect == 0 || (qr != 0 && qerr != ENOSPC)) {
        fprintf(stderr, "LSC502 probe failed rc=%d errno=%d expect=%u local=%zu\n",
                qr, qerr, expect, sz);
        return false;
    }
    unsigned int send = expect > sz ? expect : (unsigned int)sz;
    unsigned char *buf = calloc(1, send);
    if (!buf)
        return false;
    memcpy(buf, mesh, sz);
    bool ok = set_ext_bytes(vfe_fd, CID_LSC502_MESH, buf, send);
    free(buf);
    if (!ok) {
        fprintf(stderr, "LSC502 mesh failed size=%u errno=%d (%s)\n",
                send, errno, strerror(errno));
        return false;
    }
    if (!set_ctrl(vfe_fd, CID_LSC502_ENABLE, g_lsc_enabled ? 1 : 0)) {
        fprintf(stderr, "LSC502 enable failed errno=%d (%s)\n", errno, strerror(errno));
        return false;
    }
    return true;
}

static bool program_lsc(int vfe_fd, int lsc_idx)
{
    if (lsc_idx < 0 || lsc_idx >= g_cal->lsc_count)
        return false;
    return program_lsc_mesh(vfe_fd, g_cal->lsc[lsc_idx].mesh);
}

static void update_abf(int vfe_fd, double gain_x, int *last_abf)
{
    int abf = g_fixed_abf >= 0 ? g_fixed_abf :
              (int)lround(clampd(14.0 + 4.2 * gain_x, 14.0, 78.0));
    abf = (int)clampd(abf, 0.0, 100.0);
    if (*last_abf < 0 || abs(abf - *last_abf) >= 4 || g_fixed_abf >= 0) {
        if (set_ctrl(vfe_fd, CID_ABF451_STRENGTH, abf))
            *last_abf = abf;
    }
}

struct ae_result {
    double y_mean, sat_frac, r_sum, g_sum, b_sum, awb_w;
    double cell_ys[256];
    int cell_y_count;
    uint16_t bg_r_avg, bg_gr_avg, bg_gb_avg, bg_b_avg;
    uint32_t hist_bins[16];
    int grid_w, grid_h, cell_count;
    bool valid;
};

static struct ae_result decode_ae_grid(const uint32_t *stats, int grid_w, int grid_h,
                                       const double *weights, double y_min)
{
    struct ae_result r;
    memset(&r, 0, sizeof(r));
    int cells = grid_w * grid_h;
    int y_stride = cells > 256 ? (cells / 256) : 1;
    double wy = 0.0, wt = 0.0, rsum = 0.0, gsum = 0.0, bsum = 0.0, aww = 0.0;
    double wr_sum = 0.0, wgr_sum = 0.0, wgb_sum = 0.0, wb_sum = 0.0, bg_cnt = 0.0;
    uint64_t total_pix = 0, sat_pix = 0;
    double cx_mid = 0.5 * (double)(grid_w - 1);
    double cy_mid = 0.5 * (double)(grid_h - 1);
    double cx_den = cx_mid > 0.0 ? cx_mid : 1.0;
    double cy_den = cy_mid > 0.0 ? cy_mid : 1.0;
    int swap_rb = (g_cal && g_cal->swap_rb) ? 1 : 0;

    for (int cell = 0; cell < cells; cell++) {
        const uint32_t *b = stats + (size_t)cell * AE_BG_WORDS_PER_CELL;
        uint32_t c14 = b[14], c15 = b[15], c16 = b[16], c17 = b[17], c18 = b[18], c19 = b[19];
        uint32_t cnt_r = c14 ? c14 : (b[1] >> 16);
        uint32_t cnt_gr = c15 ? c15 : (b[3] >> 16);
        uint32_t cnt_gb = c16 ? c16 : (b[5] >> 16);
        uint32_t cnt_b = c17 ? c17 : (b[7] >> 16);
        uint32_t cnt_y = c18 ? c18 : (b[9] >> 16);
        uint32_t sat_y = c18 ? c19 : (b[9] & 0xFFFF);
        if (!cnt_y)
            continue;
        double y_cell = (double)b[8] / (double)cnt_y;
        if ((cell % y_stride) == 0 && r.cell_y_count < 256)
            r.cell_ys[r.cell_y_count++] = y_cell;
        int hbin = (int)(y_cell / 1024.0);
        if (hbin < 0) hbin = 0;
        if (hbin > 15) hbin = 15;
        r.hist_bins[hbin] += cnt_y;
        double w;
        if (weights) {
            w = weights[cell];
        } else {
            double gx = (double)(cell % grid_w);
            double gy = (double)(cell / grid_w);
            double dx = (gx - cx_mid) / cx_den;
            double dy = (gy - cy_mid) / cy_den;
            w = 1.0 + 1.5 * exp(-(dx * dx + dy * dy) * 2.0);
        }
        wy += y_cell * w;
        wt += w;
        sat_pix += sat_y;
        total_pix += cnt_y;
        if (cnt_r && cnt_gr && cnt_gb && cnt_b) {
            double rc = (double)b[0] / (double)cnt_r;
            double grc = (double)b[2] / (double)cnt_gr;
            double gbc = (double)b[4] / (double)cnt_gb;
            double bc = (double)b[6] / (double)cnt_b;
            if (swap_rb) {
                double t = rc; rc = bc; bc = t;
            }
            wr_sum += rc;
            wgr_sum += grc;
            wgb_sum += gbc;
            wb_sum += bc;
            bg_cnt += 1.0;
            if (y_cell > y_min && y_cell < 12000.0 && sat_y * 10 < cnt_y) {
                double gc = 0.5 * (grc + gbc);
                rsum += rc; gsum += gc; bsum += bc;
                aww += 1.0;
            }
        }
    }
    if (wt <= 0.0 || total_pix == 0)
        return r;
    r.y_mean = fmax(1.0, wy / wt);
    r.sat_frac = (double)sat_pix / (double)total_pix;
    r.r_sum = rsum; r.g_sum = gsum; r.b_sum = bsum; r.awb_w = aww;
    if (bg_cnt > 0.0) {
        r.bg_r_avg  = (uint16_t)lround(clampd(wr_sum  / bg_cnt, 0.0, 16383.0));
        r.bg_gr_avg = (uint16_t)lround(clampd(wgr_sum / bg_cnt, 0.0, 16383.0));
        r.bg_gb_avg = (uint16_t)lround(lround(clampd(wgb_sum / bg_cnt, 0.0, 16383.0)));
        r.bg_b_avg  = (uint16_t)lround(clampd(wb_sum  / bg_cnt, 0.0, 16383.0));
    }
    r.grid_w = grid_w;
    r.grid_h = grid_h;
    r.cell_count = cells;
    r.valid = true;
    return r;
}

static struct ae_result measure_ae(int vfe_fd, const double *weights,
                                   uint32_t *stats, double y_min)
{
    struct ae_result r;
    memset(&r, 0, sizeof(r));
    if (!get_ext_bytes(vfe_fd, CID_AE_BG_STATS, stats,
                       AE_BG_CELLS * AE_BG_WORDS_PER_CELL * sizeof(uint32_t))) {
        return r;
    }
    return decode_ae_grid(stats, 16, 16, weights, y_min);
}

static struct ae_result measure_ae_bg64(int vfe_fd, uint32_t *bg64_buf, double y_min)
{
    struct ae_result r;
    memset(&r, 0, sizeof(r));
    if (!bg64_buf)
        return r;
    const size_t page_words = (size_t)AE_BG64_PAGE_CELLS * AE_BG_WORDS_PER_CELL;
    const size_t page_bytes = page_words * sizeof(uint32_t);
    for (int page = 0; page < AE_BG64_PAGES; page++) {
        if (!set_ctrl(vfe_fd, CID_AE_BG64_PAGE, page))
            return r;
        if (!get_ext_bytes(vfe_fd, CID_AE_BG64_DATA,
                           bg64_buf + (size_t)page * page_words, page_bytes))
            return r;
    }
    return decode_ae_grid(bg64_buf, AE_BG64_W, AE_BG64_H, NULL, y_min);
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

struct a3_state {
    int exp_min, exp_max, gain_min, gain_max, gain_unity;
    double line_us;
    int cur_exp, cur_gain;
    double cur_isp_dg;
    double cur_r, cur_b;
    double cur_ct;
    double last_lsc_ct;
    uint64_t last_lsc_frame;
    double last_prog_r, last_prog_b;
    double applied_wb_r, applied_wb_b;
    int cur_lsc;
    double cur_lift, cur_contrast;
    double last_lift;
    double last_y, last_sat;
    int last_abf;
    uint64_t frame;
    double last_ae_write_ms;
    /* 0.3.8 dynamic preview VBLANK state */
    int vb_min, vb_max, cur_vb, vb_valid;
    int vb_tier;
    int dyn_vblank_en;
    double preview_max_exp_ms;
    uint64_t last_vb_frame;
    double last_vb_ms;
    double weights[256];
    uint32_t stats[AE_BG_CELLS * AE_BG_WORDS_PER_CELL];
    /* 0.3.7 Stock 3A worker RPC state */
    struct stock_3a_client *stock3a;
    pid_t stock3a_pid;
    char stock3a_sock[108];
    int stock3a_en;
    int stock3a_fallback;
    int stock3a_err_streak;
    int stock3a_timeout_ms;
    int stock3a_last_rc;
    int stock3a_isp_dg_warned;
    /* 0.3.7 P2 tuning & EEPROM state */
    int p2_en, eep_en, bg64_en;
    int p2_caps;
    uint16_t bls_base_q10[4];
    uint16_t bls_raw14[4];
    uint16_t bls_offset[4];
    int abf_custom_active;
    int last_abf_tier;
    int last_pdpc_tier;
    uint32_t pdpc_cfg_val;
    uint32_t abf_geom_saved[5];
    int abf_geom_valid;
    uint32_t abf_d860_val;
    uint32_t abf_last_d91c, abf_last_d920;
    uint32_t abf_last_dmi[Y900_P2_ABF_LUT_ENTRIES];
    int abf_cache_valid;
    struct y900_eep_parsed eep;
    int eep_valid;
    double wb_eep_r_scale, wb_eep_b_scale;
    uint32_t *bg64_buf;
};

struct y900_p2_tel_cache {
    int active;
    int p2_en;
    int caps;
    uint16_t bls_q10[4];
    uint16_t bls_raw14[4];
    uint16_t bls_off[4];
    int has_bls;
    uint32_t pdpc_cfg;
    int has_pdpc;
    int abf_custom;
    int abf_geom_valid;
    uint32_t abf_geom[5];
    uint32_t abf_d860;
    uint32_t abf_d91c, abf_d920;
    uint32_t abf_dmi[Y900_P2_ABF_LUT_ENTRIES];
};

static struct y900_p2_tel_cache g_p2_tel;

static struct {
    int loaded;
    int valid;
    struct y900_eep_parsed data;
} g_eep_cache[3];

static int sensor_idx_from_name(const char *name)
{
    if (name && !strcmp(name, "ov13b10")) return 0;
    if (name && !strcmp(name, "sc820acs")) return 1;
    if (name && !strcmp(name, "ov02b10")) return 2;
    return -1;
}

static const struct y900_p2_sensor_tuning *p2_tuning_for(const char *name)
{
    if (name && !strcmp(name, "ov13b10")) return &y900_p2_tuning_ov13b10;
    if (name && !strcmp(name, "sc820acs")) return &y900_p2_tuning_sc820acs;
    if (name && !strcmp(name, "ov02b10")) return &y900_p2_tuning_ov02b10;
    return NULL;
}

static void split_stock_gain(const struct a3_state *a,
                             float aec_ag, float aec_dg,
                             int *out_sensor_gain, uint16_t out_isp_q10[4],
                             double *out_isp_dg)
{
    double min_ag = (a->gain_unity > 0) ? (double)a->gain_min / a->gain_unity : 1.0;
    double max_ag = (a->gain_unity > 0) ? (double)a->gain_max / a->gain_unity : 16.0;
    double ag = (isfinite(aec_ag) && aec_ag > 0.0f) ? (double)aec_ag : min_ag;
    double dg = (isfinite(aec_dg) && aec_dg > 0.0f) ? (double)aec_dg : 1.0;
    double total = ag * dg;

    double sensor_ag = clampd(total, min_ag, max_ag);
    int gain_ctrl = (int)lround(clampd(sensor_ag * a->gain_unity,
                                       (double)a->gain_min, (double)a->gain_max));
    double actual_ag = (a->gain_unity > 0) ? (double)gain_ctrl / (double)a->gain_unity : 1.0;

    double excess_dg = clampd(total / fmax(actual_ag, 1e-6), 1.0, 31.999);
    double max_bls_comp = 1.0;
    for (int ch = 0; ch < 4; ch++) {
        double c = 16383.0 / fmax(1.0, 16383.0 - (double)a->bls_raw14[ch]);
        if (c > max_bls_comp) max_bls_comp = c;
    }
    if (excess_dg * max_bls_comp > 31.999)
        excess_dg = 31.999 / max_bls_comp;

    for (int ch = 0; ch < 4; ch++) {
        double bls_comp = 16383.0 / fmax(1.0, 16383.0 - (double)a->bls_raw14[ch]);
        long q = lround(excess_dg * bls_comp * 1024.0);
        if (q < 1024) q = 1024;
        if (q > 0x7fffL) q = 0x7fffL;
        out_isp_q10[ch] = (uint16_t)q;
    }
    if (out_sensor_gain) *out_sensor_gain = gain_ctrl;
    if (out_isp_dg) *out_isp_dg = excess_dg;
}

static bool program_bls_gain(int vfe_fd, const uint16_t q10[4],
                             const uint16_t bls_raw14[4], const uint16_t offset[4])
{
    uint16_t tbl[3][4];
    for (int ch = 0; ch < 4; ch++) {
        tbl[0][ch] = q10[ch];
        tbl[1][ch] = bls_raw14[ch];
        tbl[2][ch] = offset[ch];
    }
    return set_ext_bytes(vfe_fd, CID_BLS_GAIN, tbl, sizeof(tbl));
}

static bool program_pdpc_cfg(int vfe_fd, uint32_t val)
{
    uint32_t v = val & PDPC_CFG_MASK;
    return set_ext_bytes(vfe_fd, CID_PDPC_CFG, &v, sizeof(v));
}

static bool program_abf451_lut_rmw(int vfe_fd, struct a3_state *a,
                                   const struct y900_p2_abf_tier *tier,
                                   uint32_t d860_val)
{
    uint32_t cfg[ABF451_LUT_WORDS];
    memset(cfg, 0, sizeof(cfg));

    struct v4l2_ext_control c = {
        .id = CID_ABF451_LUT, .size = sizeof(cfg), .ptr = cfg,
    };
    struct v4l2_ext_controls cs = {
        .which = V4L2_CTRL_WHICH_CUR_VAL, .count = 1, .controls = &c,
    };
    if (xioctl(vfe_fd, VIDIOC_G_EXT_CTRLS, &cs) != 0)
        return false;

    static const size_t k_geom_idx[5] = { 4, 6, 7, 18, 19 };
    if (!a->abf_geom_valid) {
        for (int k = 0; k < 5; k++)
            a->abf_geom_saved[k] = cfg[k_geom_idx[k]];
        a->abf_geom_valid = 1;
    }

    uint32_t use_d860 = d860_val ? d860_val : cfg[0];
    cfg[0] = use_d860 & ABF451_D860_MASK;
    cfg[20] = tier->d91c;
    cfg[21] = tier->d920;
    memcpy(&cfg[23], y900_p2_abf_d928_const, Y900_P2_ABF_D928_WORDS * sizeof(uint32_t));
    memcpy(&cfg[39], tier->dmi_sel1, Y900_P2_ABF_LUT_ENTRIES * sizeof(uint32_t));

    for (int k = 0; k < 5; k++)
        cfg[k_geom_idx[k]] = a->abf_geom_saved[k];

    cs.which = V4L2_CTRL_WHICH_CUR_VAL;
    if (xioctl(vfe_fd, VIDIOC_S_EXT_CTRLS, &cs) != 0)
        return false;

    a->abf_custom_active = 1;
    a->abf_d860_val = cfg[0];
    a->abf_last_d91c = tier->d91c;
    a->abf_last_d920 = tier->d920;
    memcpy(a->abf_last_dmi, tier->dmi_sel1, sizeof(a->abf_last_dmi));
    a->abf_cache_valid = 1;
    return true;
}

static bool replay_abf451_lut_cached(int vfe_fd, const uint32_t geom[5],
                                     uint32_t d860_val, uint32_t d91c, uint32_t d920,
                                     const uint32_t dmi[Y900_P2_ABF_LUT_ENTRIES])
{
    uint32_t cfg[ABF451_LUT_WORDS];
    memset(cfg, 0, sizeof(cfg));
    struct v4l2_ext_control c = {
        .id = CID_ABF451_LUT, .size = sizeof(cfg), .ptr = cfg,
    };
    struct v4l2_ext_controls cs = {
        .which = V4L2_CTRL_WHICH_CUR_VAL, .count = 1, .controls = &c,
    };
    if (xioctl(vfe_fd, VIDIOC_G_EXT_CTRLS, &cs) != 0)
        return false;
    static const size_t k_geom_idx[5] = { 4, 6, 7, 18, 19 };
    cfg[0] = (d860_val ? d860_val : cfg[0]) & ABF451_D860_MASK;
    cfg[20] = d91c;
    cfg[21] = d920;
    memcpy(&cfg[23], y900_p2_abf_d928_const, Y900_P2_ABF_D928_WORDS * sizeof(uint32_t));
    memcpy(&cfg[39], dmi, Y900_P2_ABF_LUT_ENTRIES * sizeof(uint32_t));
    for (int k = 0; k < 5; k++)
        cfg[k_geom_idx[k]] = geom[k];
    cs.which = V4L2_CTRL_WHICH_CUR_VAL;
    return xioctl(vfe_fd, VIDIOC_S_EXT_CTRLS, &cs) == 0;
}

static int select_bls_tier_idx(const struct y900_p2_bls_inst *inst, double gain_x)
{
    if (!inst || !inst->tier_count)
        return 0;
    int best = 0;
    double best_dist = 1e9;
    for (uint32_t i = 0; i < inst->tier_count; i++) {
        double lo = inst->tiers[i].gain_min;
        double hi = inst->tiers[i].gain_max;
        if (gain_x >= lo && gain_x <= hi)
            return (int)i;
        double d = gain_x < lo ? (lo - gain_x) : (gain_x - hi);
        if (d < best_dist) {
            best_dist = d;
            best = (int)i;
        }
    }
    return best;
}

static int select_abf_tier_idx(const struct y900_p2_abf_inst *inst, double gain_x)
{
    if (!inst || !inst->tier_count)
        return 0;
    int best = 0;
    double best_dist = 1e9;
    for (uint32_t i = 0; i < inst->tier_count; i++) {
        double lo = inst->tiers[i].gain_min;
        double hi = inst->tiers[i].gain_max;
        if (gain_x >= lo && gain_x <= hi)
            return (int)i;
        double d = gain_x < lo ? (lo - gain_x) : (gain_x - hi);
        if (d < best_dist) {
            best_dist = d;
            best = (int)i;
        }
    }
    return best;
}

static void rotate_bls_raw14(const uint16_t raw[4], int bayer_swap, uint16_t out[4])
{
    /* Track B ext #4: raw [f1,f2,f3,f4] -> [f2,f3,f4,f1]; bayer 2/3 swaps [0]<->[1]. */
    out[0] = raw[1];
    out[1] = raw[2];
    out[2] = raw[3];
    out[3] = raw[0];
    if (bayer_swap) {
        uint16_t t = out[0];
        out[0] = out[1];
        out[1] = t;
    }
}

static void update_p2_tel_cache(const struct a3_state *a)
{
    g_p2_tel.active = (a->p2_en || a->cur_isp_dg > 1.001) ? 1 : 0;
    g_p2_tel.p2_en = a->p2_en;
    g_p2_tel.caps = a->p2_caps;
    if (a->p2_caps & P2_CAP_BLS_GAIN) {
        memcpy(g_p2_tel.bls_q10, a->bls_base_q10, sizeof(g_p2_tel.bls_q10));
        memcpy(g_p2_tel.bls_raw14, a->bls_raw14, sizeof(g_p2_tel.bls_raw14));
        memcpy(g_p2_tel.bls_off, a->bls_offset, sizeof(g_p2_tel.bls_off));
        g_p2_tel.has_bls = 1;
    } else {
        g_p2_tel.has_bls = 0;
    }
    g_p2_tel.pdpc_cfg = a->pdpc_cfg_val;
    g_p2_tel.has_pdpc = (a->p2_en && (a->p2_caps & P2_CAP_PDPC_CFG)) ? 1 : 0;
    g_p2_tel.abf_custom = a->abf_custom_active;
    g_p2_tel.abf_geom_valid = a->abf_geom_valid;
    if (a->abf_geom_valid)
        memcpy(g_p2_tel.abf_geom, a->abf_geom_saved, sizeof(g_p2_tel.abf_geom));
    if (a->abf_cache_valid) {
        g_p2_tel.abf_d860 = a->abf_d860_val;
        g_p2_tel.abf_d91c = a->abf_last_d91c;
        g_p2_tel.abf_d920 = a->abf_last_d920;
        memcpy(g_p2_tel.abf_dmi, a->abf_last_dmi, sizeof(g_p2_tel.abf_dmi));
    }
}

static void apply_p2_for_gain(struct a3_state *a, int vfe_fd, double total_gain,
                              int force)
{
    if (!a->p2_en)
        return;
    const struct y900_p2_sensor_tuning *p2 = p2_tuning_for(g_cal ? g_cal->name : NULL);
    if (!p2)
        return;
    int bayer_swap = env_flag_default("Y900_IPE_BLS_BAYER_SWAP", 0);
    if ((a->p2_caps & P2_CAP_BLS_GAIN) && p2->bls && p2->bls_inst_count > 0) {
        uint32_t inst_idx = (p2->bls_inst_count > 1) ? 1u : 0u;
        const char *bi = getenv("Y900_IPE_BLS_INST");
        if (bi && *bi) {
            int parsed = atoi(bi);
            if (parsed >= 0 && (uint32_t)parsed < p2->bls_inst_count)
                inst_idx = (uint32_t)parsed;
        }
        const struct y900_p2_bls_inst *binst = &p2->bls[inst_idx];
        int bt = select_bls_tier_idx(binst, total_gain);
        rotate_bls_raw14(binst->tiers[bt].bls_raw_14b, bayer_swap, a->bls_raw14);
        a->bls_offset[0] = a->bls_offset[1] = a->bls_offset[2] = a->bls_offset[3] = 0;
        uint16_t q10[4];
        int dummy_g = 0;
        double dummy_dg = 1.0;
        split_stock_gain(a, (float)total_gain, 1.0f, &dummy_g, q10, &dummy_dg);
        if (force || memcmp(q10, a->bls_base_q10, sizeof(q10)) != 0) {
            memcpy(a->bls_base_q10, q10, sizeof(q10));
            if (!program_bls_gain(vfe_fd, a->bls_base_q10, a->bls_raw14, a->bls_offset) && force)
                fprintf(stderr, "warn: BLS_GAIN (+0x1009) write failed\n");
        }
    }
    if ((a->p2_caps & P2_CAP_PDPC_CFG) && force) {
        uint32_t mask = 0u;
        const char *pm = getenv("Y900_IPE_PDPC_MASK");
        if (pm && *pm)
            mask = (uint32_t)strtoul(pm, NULL, 0) & PDPC_CFG_MASK;
        a->pdpc_cfg_val = mask;
        if (!program_pdpc_cfg(vfe_fd, a->pdpc_cfg_val))
            fprintf(stderr, "warn: PDPC_CFG (+0x100a) write failed\n");
    }
    if ((a->p2_caps & P2_CAP_ABF451_LUT) && p2->abf && p2->abf_inst_count > 0) {
        const struct y900_p2_abf_inst *ainst = &p2->abf[0];
        int at = select_abf_tier_idx(ainst, total_gain);
        if (force || at != a->last_abf_tier) {
            if (program_abf451_lut_rmw(vfe_fd, a, &ainst->tiers[at], a->abf_d860_val))
                a->last_abf_tier = at;
            else if (force)
                fprintf(stderr, "warn: ABF451_LUT (+0x100b) RMW failed\n");
        }
    }
    update_p2_tel_cache(a);
}

static void compute_eep_wb_scale(const struct y900_eep_parsed *eep,
                                 double *out_r_scale, double *out_b_scale)
{
    double rs = 1.0, bs = 1.0;
    if (eep && eep->awb.present && eep->awb.has_golden &&
        eep->awb.r_over_g > 0.05f && eep->awb.b_over_g > 0.05f &&
        eep->awb.golden_r_over_g > 0.05f && eep->awb.golden_b_over_g > 0.05f) {
        rs = clampd((double)eep->awb.golden_r_over_g / (double)eep->awb.r_over_g,
                    0.80, 1.25);
        bs = clampd((double)eep->awb.golden_b_over_g / (double)eep->awb.b_over_g,
                    0.80, 1.25);
    }
    if (out_r_scale) *out_r_scale = rs;
    if (out_b_scale) *out_b_scale = bs;
}

static bool compat_contains(const char *buf, size_t len, const char *want)
{
    size_t pos = 0;
    while (pos < len) {
        size_t slen = strnlen(buf + pos, len - pos);
        if (slen == 0) {
            pos++;
            continue;
        }
        if (strcmp(buf + pos, want) == 0)
            return true;
        pos += slen + 1;
    }
    return false;
}

static bool find_nvmem_for_sensor(int sidx, char *out_path, size_t out_len)
{
    const char *want_compat = NULL;
    const char *want_prefix = NULL;
    if (sidx == 0) want_compat = "atmel,24c64";
    else if (sidx == 1) want_compat = "atmel,24c32";
    else if (sidx == 2) want_prefix = "ov02b10-otp";
    else return false;

    DIR *dir = opendir("/sys/bus/nvmem/devices");
    if (!dir)
        return false;
    struct dirent *de;
    bool found = false;
    while ((de = readdir(dir)) != NULL) {
        if (de->d_name[0] == '.')
            continue;
        if (want_prefix) {
            if (strncmp(de->d_name, want_prefix, strlen(want_prefix)) == 0) {
                snprintf(out_path, out_len,
                         "/sys/bus/nvmem/devices/%s/nvmem", de->d_name);
                if (access(out_path, R_OK) == 0) {
                    found = true;
                    break;
                }
            }
            continue;
        }
        char cpath[512];
        snprintf(cpath, sizeof(cpath),
                 "/sys/bus/nvmem/devices/%s/of_node/compatible", de->d_name);
        int cfd = open(cpath, O_RDONLY | O_CLOEXEC);
        if (cfd < 0)
            continue;
        char cbuf[256];
        memset(cbuf, 0, sizeof(cbuf));
        ssize_t n = read(cfd, cbuf, sizeof(cbuf) - 1);
        close(cfd);
        if (n > 0 && compat_contains(cbuf, (size_t)n, want_compat)) {
            snprintf(out_path, out_len,
                     "/sys/bus/nvmem/devices/%s/nvmem", de->d_name);
            if (access(out_path, R_OK) == 0) {
                found = true;
                break;
            }
        }
    }
    closedir(dir);
    return found;
}

static bool y900_eep_load_cached(const char *sensor_name, struct y900_eep_parsed *out)
{
    int sidx = sensor_idx_from_name(sensor_name);
    if (sidx < 0)
        return false;
    if (!g_eep_cache[sidx].loaded) {
        g_eep_cache[sidx].loaded = 1;
        g_eep_cache[sidx].valid = 0;
        char nvpath[512];
        if (!find_nvmem_for_sensor(sidx, nvpath, sizeof(nvpath))) {
            fprintf(stderr, "y900-ipe-3a: eeprom nvmem not found for %s\n",
                    sensor_name);
            return false;
        }
        size_t cap = (sidx == 0) ? 8192u : ((sidx == 1) ? 4096u : Y900_OV02B10_OTP_SIZE);
        uint8_t *buf = calloc(1, cap);
        if (!buf)
            return false;
        int fd = open(nvpath, O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            fprintf(stderr, "y900-ipe-3a: eeprom open failed for %s (%s)\n",
                    sensor_name, strerror(errno));
            free(buf);
            return false;
        }
        size_t got = 0;
        while (got < cap) {
            ssize_t r = read(fd, buf + got, cap - got);
            if (r < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (r == 0)
                break;
            got += (size_t)r;
        }
        close(fd);
        struct y900_eep_opts opts;
        y900_eep_default_opts(&opts);
        int rc = y900_eep_parse((enum y900_eep_sensor)sidx, buf, got, &opts,
                                &g_eep_cache[sidx].data);
        /* Zero temporary buffer immediately; never log raw hex or serials. */
        memset(buf, 0, cap);
        free(buf);
        if (rc != Y900_EEP_OK) {
            fprintf(stderr, "y900-ipe-3a: eeprom parse failed sensor=%s bytes=%zu rc=%d\n",
                    sensor_name, got, rc);
            return false;
        }
        g_eep_cache[sidx].valid = 1;
        double rs = 1.0, bs = 1.0;
        compute_eep_wb_scale(&g_eep_cache[sidx].data, &rs, &bs);
        printf("y900-ipe-3a: eeprom loaded sensor=%s bytes=%zu awb=%u has_golden=%u "
               "wb_scale=%.4f/%.4f af=%u lsc=%u\n",
               sensor_name, got,
               (unsigned)g_eep_cache[sidx].data.awb.present,
               (unsigned)g_eep_cache[sidx].data.awb.has_golden,
               rs, bs,
               (unsigned)g_eep_cache[sidx].data.af.present,
               (unsigned)g_eep_cache[sidx].data.lsc.present);
        fflush(stdout);
    }
    if (!g_eep_cache[sidx].valid)
        return false;
    if (out)
        *out = g_eep_cache[sidx].data;
    return true;
}

static void stock_3a_teardown(struct a3_state *a)
{
    if (a->stock3a) {
        stock_3a_close(a->stock3a);
        a->stock3a = NULL;
    }
    if (a->stock3a_pid > 0) {
        int status = 0;
        pid_t w = 0;
        for (int i = 0; i < 10; i++) {
            w = waitpid(a->stock3a_pid, &status, WNOHANG);
            if (w == a->stock3a_pid || w < 0)
                break;
            usleep(10000);
        }
        if (w == 0) {
            kill(a->stock3a_pid, SIGTERM);
            for (int i = 0; i < 10; i++) {
                w = waitpid(a->stock3a_pid, &status, WNOHANG);
                if (w == a->stock3a_pid || w < 0)
                    break;
                usleep(10000);
            }
        }
        if (w == 0) {
            kill(a->stock3a_pid, SIGKILL);
            (void)waitpid(a->stock3a_pid, &status, 0);
        }
        a->stock3a_pid = 0;
    }
    if (a->stock3a_sock[0]) {
        unlink(a->stock3a_sock);
        a->stock3a_sock[0] = '\0';
    }
}

static bool stock_3a_sensor_meta(const char *name, uint32_t *out_id,
                                 const char **out_tuned_base,
                                 uint32_t *out_w, uint32_t *out_h)
{
    if (name && !strcmp(name, "ov13b10")) {
        *out_id = STOCK_3A_SENSOR_OV13B10;
        *out_tuned_base = "com.qti.tuned.txd_ov13b10_main.bin";
        *out_w = 4208u; *out_h = 3120u;
        return true;
    }
    if (name && !strcmp(name, "sc820acs")) {
        *out_id = STOCK_3A_SENSOR_SC820ACS;
        *out_tuned_base = "com.qti.tuned.ofilm_sc820acs_front.bin";
        *out_w = 3264u; *out_h = 2448u;
        return true;
    }
    if (name && !strcmp(name, "ov02b10")) {
        *out_id = STOCK_3A_SENSOR_OV02B10;
        *out_tuned_base = "com.qti.tuned.qtech_ov02b10.bin";
        *out_w = 1600u; *out_h = 1200u;
        return true;
    }
    return false;
}

static bool stock_3a_spawn_and_init(struct a3_state *a)
{
    uint32_t sensor_id = 0, sw = 0, sh = 0;
    const char *tuned_base = NULL;
    if (!stock_3a_sensor_meta(g_cal ? g_cal->name : NULL,
                              &sensor_id, &tuned_base, &sw, &sh)) {
        fprintf(stderr, "y900-ipe-3a: stock3a unsupported sensor; fallback builtin\n");
        return false;
    }

    const char *bin = getenv("Y900_IPE_STOCK_3A_BIN");
    if (!bin || !*bin)
        bin = "/usr/lib/y900-ipe/stock-3a/stock_3a_worker";
    const char *root = getenv("Y900_IPE_STOCK_3A_ROOT");
    if (!root || !*root)
        root = "/usr/lib/y900-stock-3a";
    const char *linker = getenv("Y900_IPE_STOCK_3A_LINKER");
    char linker_buf[256];
    if (!linker || !*linker) {
        snprintf(linker_buf, sizeof(linker_buf), "%s/system/bin/linker64", root);
        if (access(linker_buf, R_OK) == 0)
            linker = linker_buf;
        else if (access("/usr/lib/y900-dolby/bin/linker64", R_OK) == 0)
            linker = "/usr/lib/y900-dolby/bin/linker64";
        else
            linker = linker_buf;
    }
    int tmo = 50;
    const char *tmo_env = getenv("Y900_IPE_STOCK_3A_TIMEOUT_MS");
    if (tmo_env && *tmo_env) {
        int parsed = atoi(tmo_env);
        if (parsed >= 5 && parsed <= 500)
            tmo = parsed;
    }
    a->stock3a_timeout_ms = tmo;

    char tuned_path[192];
    int tn = snprintf(tuned_path, sizeof(tuned_path), "%s/tuning/%s", root, tuned_base);
    if (tn < 0 || (size_t)tn >= sizeof(tuned_path)) {
        fprintf(stderr, "y900-ipe-3a: stock3a tuned_bin path too long; fallback builtin\n");
        return false;
    }
    if (access(bin, R_OK) != 0 || access(linker, R_OK) != 0 ||
        access(tuned_path, R_OK) != 0) {
        fprintf(stderr,
                "y900-ipe-3a: stock3a assets missing (bin=%d linker=%d tuned=%d); fallback builtin\n",
                access(bin, R_OK) == 0, access(linker, R_OK) == 0,
                access(tuned_path, R_OK) == 0);
        return false;
    }

    const char *sock_env = getenv("Y900_IPE_STOCK_3A_SOCK");
    if (sock_env && *sock_env) {
        if (strlen(sock_env) >= sizeof(a->stock3a_sock)) {
            fprintf(stderr, "y900-ipe-3a: stock3a sock path too long; fallback builtin\n");
            return false;
        }
        snprintf(a->stock3a_sock, sizeof(a->stock3a_sock), "%s", sock_env);
    } else {
        const char *dir = "/run/y900-ipe";
        if (mkdir(dir, 0700) != 0 && errno != EEXIST)
            dir = "/tmp";
        int sn = snprintf(a->stock3a_sock, sizeof(a->stock3a_sock),
                          "%s/stock-3a.%ld.sock", dir, (long)getpid());
        if (sn < 0 || (size_t)sn >= sizeof(a->stock3a_sock)) {
            a->stock3a_sock[0] = '\0';
            fprintf(stderr, "y900-ipe-3a: stock3a sock format failed; fallback builtin\n");
            return false;
        }
    }
    unlink(a->stock3a_sock);

    char ld_path[1024];
    int ln = snprintf(ld_path, sizeof(ld_path),
                      "/usr/lib/y900-ipe/stock-3a/runtime:"
                      "%s/system/lib64/bootstrap:%s/system/lib64:"
                      "%s/vendor/lib64/camera/components:%s/vendor/lib64",
                      root, root, root, root);
    if (ln < 0 || (size_t)ln >= sizeof(ld_path)) {
        a->stock3a_sock[0] = '\0';
        return false;
    }

    pid_t parent_pid = getpid();
    pid_t pid = fork();
    if (pid < 0) {
        fprintf(stderr, "y900-ipe-3a: stock3a fork failed (%s); fallback builtin\n",
                strerror(errno));
        a->stock3a_sock[0] = '\0';
        return false;
    }
    if (pid == 0) {
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (getppid() != parent_pid)
            _exit(127);
        setenv("LD_LIBRARY_PATH", ld_path, 1);
        char *const args[] = {
            (char *)linker,
            (char *)bin,
            a->stock3a_sock,
            (char *)"--exit-on-close",
            NULL
        };
        execv(linker, args);
        _exit(127);
    }
    a->stock3a_pid = pid;

    /* Wait up to 300 ms for the worker SEQPACKET socket to appear. */
    bool sock_ready = false;
    for (int i = 0; i < 30; i++) {
        int st = 0;
        if (waitpid(pid, &st, WNOHANG) == pid) {
            a->stock3a_pid = 0;
            fprintf(stderr, "y900-ipe-3a: stock3a worker exited early; fallback builtin\n");
            unlink(a->stock3a_sock);
            a->stock3a_sock[0] = '\0';
            return false;
        }
        if (access(a->stock3a_sock, F_OK) == 0) {
            sock_ready = true;
            break;
        }
        usleep(10000);
    }
    if (!sock_ready) {
        fprintf(stderr, "y900-ipe-3a: stock3a socket timeout; fallback builtin\n");
        stock_3a_teardown(a);
        return false;
    }

    struct stock_3a_client *cli = stock_3a_connect(a->stock3a_sock, 500);
    if (!cli) {
        fprintf(stderr, "y900-ipe-3a: stock3a connect failed; fallback builtin\n");
        stock_3a_teardown(a);
        return false;
    }
    a->stock3a = cli;

    struct stock_3a_init_req ireq;
    struct stock_3a_resp iresp;
    memset(&ireq, 0, sizeof(ireq));
    memset(&iresp, 0, sizeof(iresp));
    ireq.sensor_id = sensor_id;
    ireq.width = sw;
    ireq.height = sh;
    ireq.fps_num = 30u;
    ireq.fps_den = 1u;
    ireq.enable_pdaf = 0u;
    snprintf(ireq.tuned_bin, sizeof(ireq.tuned_bin), "%s", tuned_path);

    int rc = stock_3a_init(cli, &ireq, &iresp);
    if (rc != 0) {
        fprintf(stderr, "y900-ipe-3a: stock3a init rc=%d; fallback builtin\n", rc);
        stock_3a_teardown(a);
        return false;
    }

    stock_3a_set_timeout(cli, a->stock3a_timeout_ms);
    if ((iresp.flags & 0x1u) && iresp.exp_ns > 0u && a->line_us > 0.0) {
        int new_exp = (int)lround((double)iresp.exp_ns / (a->line_us * 1000.0));
        new_exp = (int)clampd((double)new_exp, (double)a->exp_min, (double)a->exp_max);
        int new_gain = a->cur_gain;
        uint16_t q10[4];
        double isp_dg = 1.0;
        split_stock_gain(a, iresp.analog_gain, iresp.digital_gain,
                         &new_gain, q10, &isp_dg);
        a->cur_exp = new_exp;
        a->cur_gain = new_gain;
        a->cur_isp_dg = (a->p2_caps & P2_CAP_BLS_GAIN) ? isp_dg : 1.0;
        memcpy(a->bls_base_q10, q10, sizeof(q10));
    }
    printf("y900-ipe-3a: stock3a active pid=%ld sensor=%s dim=%ux%u timeout=%dms\n",
           (long)a->stock3a_pid, g_cal->name, sw, sh, a->stock3a_timeout_ms);
    fflush(stdout);
    return true;
}

static void apply_lsc_for_ct(struct a3_state *a, int vfe_fd, double ct, int force)
{
    if (env_flag_default("Y900_IPE_LSC_INTERP", 1)) {
        if (lsc_interp_should_update(a->last_lsc_ct, ct, a->last_lsc_frame,
                                     a->frame, force || a->last_lsc_ct <= 0.0)) {
            uint16_t mesh[4][Y900_FD_LSC_NODES];
            lsc_interp_at(g_cal, ct, mesh);
            if (program_lsc_mesh(vfe_fd, mesh)) {
                a->last_lsc_ct = ct;
                a->last_lsc_frame = a->frame;
                a->cur_lsc = lsc_index_at(g_cal, ct);
            } else if (force) {
                fprintf(stderr, "warn: LSC502 failed\n");
            }
        }
    } else {
        int new_lsc = lsc_index_hysteresis(g_cal, ct, force ? -1 : a->cur_lsc, 150.0);
        if (force || new_lsc != a->cur_lsc) {
            if (program_lsc(vfe_fd, new_lsc)) {
                a->cur_lsc = new_lsc;
                a->last_lsc_ct = ct;
                a->last_lsc_frame = a->frame;
            } else if (force) {
                fprintf(stderr, "warn: LSC502 failed\n");
            }
        }
    }
}

static void a3_init(struct a3_state *a, int sensor_fd, int vfe_fd)
{
    memset(a, 0, sizeof(*a));
    a->exp_min = g_cal->exp_min; a->exp_max = g_cal->exp_max;
    a->gain_min = g_cal->gain_min; a->gain_max = g_cal->gain_max;
    a->gain_unity = g_cal->gain_unity;
    a->line_us = g_cal->line_us;
    int mn, mx, df;
    if (query_range(sensor_fd, CID_EXPOSURE_ID, &mn, &mx, &df)) {
        a->exp_min = mn > 0 ? mn : 1;
        a->exp_max = mx >= a->exp_min ? mx : a->exp_max;
    }
    if (query_range(sensor_fd, CID_ANALOGUE_GAIN_ID, &mn, &mx, &df)) {
        a->gain_min = mn > 0 ? mn : 1;
        a->gain_max = mx >= a->gain_min ? mx : a->gain_max;
    }
    /* Extend VTS when the sensor's default exposure ceiling is below the
     * requested low-light exposure (e.g. SC820ACS 20fps VTS=3867 lines).
     * Keep pre-STREAMON VBLANK at 50.0 ms for cold-start stability. */
    a->dyn_vblank_en = env_flag_default("Y900_IPE_DYN_VBLANK", 1);
    a->preview_max_exp_ms = resolve_preview_max_exp_ms();
    {
        int vmn, vmx, vdf, vcur;
        if (query_range(sensor_fd, CID_VBLANK_ID, &vmn, &vmx, &vdf) &&
            get_ctrl(sensor_fd, CID_VBLANK_ID, &vcur)) {
            a->vb_min = vmn;
            a->vb_max = vmx;
            a->cur_vb = vcur;
            a->vb_valid = 1;
            if (g_max_exp_ms > 0.0) {
                int target = (int)lround(g_max_exp_ms * 1000.0 / a->line_us);
                if (target > a->exp_max) {
                    int new_vb = compute_vblank_for_exp(a->exp_max, vcur, target,
                                                        vmn, vmx);
                    if (new_vb > vcur &&
                        set_ctrl(sensor_fd, CID_VBLANK_ID, new_vb)) {
                        a->cur_vb = new_vb;
                        if (query_range(sensor_fd, CID_EXPOSURE_ID, &mn, &mx, &df) &&
                            mx >= a->exp_min)
                            a->exp_max = mx;
                        printf("extend exposure vblank=%d..%d cur->%d exp_max=%d target=%.1fms\n",
                               vmn, vmx, new_vb, a->exp_max, g_max_exp_ms);
                    }
                }
            }
        }
    }
    {
        double init_exp_max_ms = (double)a->exp_max * a->line_us / 1000.0;
        if (init_exp_max_ms <= 35.0)
            a->vb_tier = 0;
        else if (init_exp_max_ms <= 55.0)
            a->vb_tier = 1;
        else
            a->vb_tier = 2;
    }
    a->last_vb_frame = 0;
    a->last_vb_ms = mono_ms();
    int v = a->gain_min;
    if (!get_ctrl(sensor_fd, CID_ANALOGUE_GAIN_ID, &v))
        v = a->gain_min;
    a->cur_gain = v;
    v = a->exp_max;
    if (!get_ctrl(sensor_fd, CID_EXPOSURE_ID, &v))
        v = a->exp_max;
    a->cur_exp = v;
    for (int cell = 0; cell < 256; cell++) {
        double gx = (cell % 16), gy = (cell / 16);
        double dx = (gx - 7.5) / 7.5, dy = (gy - 7.5) / 7.5;
        a->weights[cell] = 1.0 + 1.5 * exp(-(dx * dx + dy * dy) * 2.0);
    }
    a->cur_ct = g_init_ct > 0 ? (double)g_init_ct : 5000.0;
    double rg, bg;
    locus_at(g_cal, a->cur_ct, &rg, &bg);
    a->cur_r = 1.0 / rg;
    a->cur_b = 1.0 / bg;
    if (g_init_r > 0.0 && g_init_b > 0.0) {
        a->cur_r = g_init_r;
        a->cur_b = g_init_b;
    }
    a->cur_lsc = lsc_index_hysteresis(g_cal, a->cur_ct, -1, 150.0);
    a->last_lsc_ct = 0.0;
    a->last_lsc_frame = 0;
    a->last_prog_r = 0.0;
    a->last_prog_b = 0.0;
    a->applied_wb_r = 1.0;
    a->applied_wb_b = 1.0;
    a->cur_lift = g_fixed_lift > -900.0 ? g_fixed_lift : 0.10;
    a->cur_contrast = g_fixed_contrast > -900.0 ? g_fixed_contrast : 0.12;
    a->last_lift = a->cur_lift;
    a->last_abf = -1;
    a->last_abf_tier = -1;
    a->last_pdpc_tier = -1;
    a->cur_isp_dg = 1.0;
    a->wb_eep_r_scale = 1.0;
    a->wb_eep_b_scale = 1.0;
    a->bls_raw14[0] = 1026u;
    a->bls_raw14[1] = 1025u;
    a->bls_raw14[2] = 1025u;
    a->bls_raw14[3] = 1025u;
    a->bls_base_q10[0] = a->bls_base_q10[1] = a->bls_base_q10[2] = a->bls_base_q10[3] = 1024u;
    a->frame = 0;
    a->last_ae_write_ms = 0.0;
    a->p2_en = env_flag_default("Y900_IPE_P2_TUNING", 1);
    a->eep_en = env_flag_default("Y900_IPE_EEPROM", 1);
    a->bg64_en = env_flag_default("Y900_IPE_AE_BG64", 0);
    a->stock3a_en = env_flag_default("Y900_IPE_STOCK_3A", 0);
    a->p2_caps = probe_p2_caps(vfe_fd);
    g_caf_seq_fd = vfe_fd;
    g_caf_seq_supported = (a->p2_caps & P2_CAP_CAF_SEQ) ? 1 : 0;
    if (a->bg64_en && (a->p2_caps & (P2_CAP_AE_BG64_PAGE | P2_CAP_AE_BG64_DATA)) ==
            (P2_CAP_AE_BG64_PAGE | P2_CAP_AE_BG64_DATA)) {
        a->bg64_buf = calloc(AE_BG64_WORDS, sizeof(uint32_t));
    }
    g_y_target = compute_y_target_from_env(1);

    if (a->eep_en && y900_eep_load_cached(g_cal->name, &a->eep)) {
        a->eep_valid = 1;
        compute_eep_wb_scale(&a->eep, &a->wb_eep_r_scale, &a->wb_eep_b_scale);
        if (g_init_r <= 0.0 && g_init_b <= 0.0 && a->eep.awb.has_golden) {
            a->cur_r = clampd(a->cur_r * a->wb_eep_r_scale, 0.75, 3.30);
            a->cur_b = clampd(a->cur_b * a->wb_eep_b_scale, 0.75, 3.30);
        }
    }

    if (a->stock3a_en) {
        if (!stock_3a_spawn_and_init(a))
            a->stock3a_fallback = 1;
    }

    printf("y900-ipe-3a: init y_target=%.1f linear_gamma152=%d bayer_wb=%d bayer_wb_post=%d "
           "stock_3a=%d p2_tuning=%d eeprom=%d ae_bg64=%d p2_caps=0x%x "
           "dyn_vblank=%d preview_max_exp_ms=%.1f vb_tier=%d vb=%d\n",
           g_y_target, linear_gamma152_active(),
           env_flag_default("Y900_IPE_BAYER_WB", 1),
           env_flag_default("Y900_IPE_BAYER_WB_POST", 0),
           a->stock3a_en, a->p2_en, a->eep_en, a->bg64_en, a->p2_caps,
           a->dyn_vblank_en, a->preview_max_exp_ms, a->vb_tier, a->cur_vb);
    fflush(stdout);

    if (!g_calib_enabled)
        return;
    if (!program_glut160(vfe_fd, a->cur_lift, a->cur_contrast))
        fprintf(stderr, "warn: GLUT160 failed\n");
    apply_lsc_for_ct(a, vfe_fd, a->cur_ct, 1);
    compute_eff_wb(a->cur_r, a->cur_b, &a->last_prog_r, &a->last_prog_b);
    program_wb_and_ccm(vfe_fd, a->cur_r, a->cur_b, a->cur_ct,
                       &a->applied_wb_r, &a->applied_wb_b);
    double gain_x = ((double)a->cur_gain / a->gain_unity) * a->cur_isp_dg;
    if (a->p2_en) {
        apply_p2_for_gain(a, vfe_fd, gain_x, 1);
    }
    if (!a->abf_custom_active)
        update_abf(vfe_fd, gain_x, &a->last_abf);
    update_p2_tel_cache(a);
    if (g_ae_enabled) {
        if (!set_exp_gain_cooldown(sensor_fd, a->cur_exp, a->cur_gain))
            fprintf(stderr, "warn: initial exposure/gain write failed\n");
    }
}

/*
 * Re-apply the current 3A state after the VFE stream is stopped/restarted
 * (for example while switching PIX output geometry for a full-resolution
 * still). camss_vfe_start() reprograms the FD defaults and clears the IQ
 * dirty mask, so every block must be written again explicitly.
 */
static void __attribute__((unused))
a3_reapply(struct a3_state *a, int sensor_fd, int vfe_fd)
{
    if (!g_calib_enabled)
        return;
    if (!program_glut160(vfe_fd, a->cur_lift, a->cur_contrast))
        fprintf(stderr, "warn: GLUT160 failed\n");
    apply_lsc_for_ct(a, vfe_fd, a->cur_ct, 1);
    compute_eff_wb(a->cur_r, a->cur_b, &a->last_prog_r, &a->last_prog_b);
    program_wb_and_ccm(vfe_fd, a->cur_r, a->cur_b, a->cur_ct,
                       &a->applied_wb_r, &a->applied_wb_b);
    double total_gain = ((double)a->cur_gain / a->gain_unity) *
                        (a->cur_isp_dg > 0.0 ? a->cur_isp_dg : 1.0);
    if ((a->p2_en || a->cur_isp_dg > 1.001) && (a->p2_caps & P2_CAP_BLS_GAIN)) {
        if (!program_bls_gain(vfe_fd, a->bls_base_q10, a->bls_raw14, a->bls_offset))
            fprintf(stderr, "warn: BLS_GAIN reapply failed\n");
    }
    if (a->p2_en && (a->p2_caps & P2_CAP_PDPC_CFG))
        program_pdpc_cfg(vfe_fd, a->pdpc_cfg_val);
    if (a->abf_custom_active && a->abf_geom_valid && a->abf_cache_valid &&
        (a->p2_caps & P2_CAP_ABF451_LUT)) {
        if (!replay_abf451_lut_cached(vfe_fd, a->abf_geom_saved, a->abf_d860_val,
                                      a->abf_last_d91c, a->abf_last_d920,
                                      a->abf_last_dmi))
            fprintf(stderr, "warn: ABF451_LUT reapply failed\n");
    } else {
        a->last_abf = -1;
        update_abf(vfe_fd, total_gain, &a->last_abf);
    }
    update_p2_tel_cache(a);
    a->last_lift = a->cur_lift;
    a->last_ae_write_ms = 0.0;
    if (g_ae_enabled &&
        !set_exp_gain_cooldown(sensor_fd, a->cur_exp, a->cur_gain))
        fprintf(stderr, "warn: exposure/gain reapply failed\n");
}

struct vblank_io {
    bool (*set_vblank)(void *ctx, int vb);
    bool (*query_exp_max)(void *ctx, int *out_max);
    bool (*set_exp_gain)(void *ctx, int exp, int gain);
};

static bool vblank_io_set_vb(void *ctx, int vb)
{
    return set_ctrl(*(int *)ctx, CID_VBLANK_ID, vb);
}

static bool vblank_io_query_exp_max(void *ctx, int *out_max)
{
    int mn = 0, mx = 0, df = 0;
    if (!query_range(*(int *)ctx, CID_EXPOSURE_ID, &mn, &mx, &df))
        return false;
    *out_max = mx;
    return true;
}

static bool vblank_io_set_eg(void *ctx, int exp, int gain)
{
    return set_exp_gain_cooldown(*(int *)ctx, exp, gain);
}

static int a3_preview_ceil_exp_lines(const struct a3_state *a)
{
    if (!a->dyn_vblank_en || !a->vb_valid || a->line_us <= 0.0)
        return a->exp_max;
    int max_lines = (int)lround(a->preview_max_exp_ms * 1000.0 / a->line_us);
    int hw_max_lines = a->exp_max + (a->vb_max - a->cur_vb);
    if (max_lines > hw_max_lines)
        max_lines = hw_max_lines;
    return max_lines > a->exp_max ? max_lines : a->exp_max;
}

static bool a3_vblank_cooldown_ready(const struct a3_state *a, double now_ms)
{
    return a->dyn_vblank_en && a->vb_valid && a->line_us > 0.0 &&
           a->frame >= a->last_vb_frame + 12u &&
           (now_ms - a->last_vb_ms) >= 600.0;
}

static int a3_eval_want_tier(const struct a3_state *a, int target_exp_lines, int new_gain)
{
    if (!a->dyn_vblank_en || !a->vb_valid || a->line_us <= 0.0 || a->gain_unity <= 0)
        return a->vb_tier;
    double min_g = (double)a->gain_min / (double)a->gain_unity;
    double max_g = (double)a->gain_max / (double)a->gain_unity;
    double total_exp = (double)target_exp_lines * ((double)new_gain / (double)a->gain_unity);
    int eval_exp_cur = target_exp_lines < a->exp_max ? target_exp_lines : a->exp_max;
    double eval_gain_x = clampd(total_exp / fmax(1.0, (double)eval_exp_cur), min_g, max_g);
    double eval_exp_ms = (double)target_exp_lines * a->line_us / 1000.0;
    return select_vblank_tier(a->vb_tier, eval_exp_ms, eval_gain_x, a->preview_max_exp_ms);
}

static int calc_gain_for_exp(const struct a3_state *a, double total_exp, int exp_lines)
{
    double min_g = (double)a->gain_min / (double)a->gain_unity;
    double max_g = (double)a->gain_max / (double)a->gain_unity;
    double gx = clampd(total_exp / fmax(1.0, (double)exp_lines), min_g, max_g);
    return (int)lround(clampd(gx * (double)a->gain_unity,
                              (double)a->gain_min, (double)a->gain_max));
}

/* Enforce VBLANK/exposure ordering:
 *   Expand: write VBLANK first -> re-query exp_max -> write EXPOSURE + GAIN.
 *   Shrink: write lower EXPOSURE + GAIN first -> write smaller VBLANK -> re-query exp_max. */
static bool a3_set_vblank_and_exp_gain_io(struct a3_state *a,
                                          const struct vblank_io *io, void *ctx,
                                          int target_exp_lines, int new_gain,
                                          double now_ms, bool *out_wrote_eg)
{
    if (out_wrote_eg)
        *out_wrote_eg = false;
    if (!a || !io || a->gain_unity <= 0)
        return false;
    double min_g = (double)a->gain_min / (double)a->gain_unity;
    double total_exp = (double)target_exp_lines * ((double)new_gain / (double)a->gain_unity);

    if (a->dyn_vblank_en && a->vb_valid && a->line_us > 0.0 &&
        a3_vblank_cooldown_ready(a, now_ms)) {
        int want_tier = a3_eval_want_tier(a, target_exp_lines, new_gain);
        if (want_tier != a->vb_tier) {
            double tier_ms = vblank_tier_target_ms(want_tier, a->preview_max_exp_ms);
            int tier_lines = (int)lround(tier_ms * 1000.0 / a->line_us);
            int target_vb = compute_vblank_target(a->exp_max, a->cur_vb,
                                                  tier_lines, a->vb_min, a->vb_max);
            if (want_tier > a->vb_tier && target_vb > a->cur_vb) {
                if (io->set_vblank(ctx, target_vb)) {
                    a->cur_vb = target_vb;
                    a->vb_tier = want_tier;
                    a->last_vb_frame = a->frame;
                    a->last_vb_ms = now_ms;
                    int qmax = a->exp_max;
                    if (io->query_exp_max(ctx, &qmax) && qmax >= a->exp_min)
                        a->exp_max = qmax;
                    int want_exp = (int)lround(clampd(total_exp / fmax(1e-6, min_g),
                                                      (double)a->exp_min,
                                                      (double)a->exp_max));
                    int final_exp = snap_exp_half_cycle(want_exp, a->line_us,
                                                        a->exp_min, a->exp_max);
                    int final_gain = calc_gain_for_exp(a, total_exp, final_exp);
                    bool ok = io->set_exp_gain(ctx, final_exp, final_gain);
                    if (ok) {
                        a->cur_exp = final_exp;
                        a->cur_gain = final_gain;
                        if (out_wrote_eg) *out_wrote_eg = true;
                    }
                    return ok;
                }
            } else if (want_tier < a->vb_tier && target_vb < a->cur_vb) {
                int safe_max = a->exp_max + (target_vb - a->cur_vb);
                if (safe_max < a->exp_min) safe_max = a->exp_min;
                if (safe_max > a->exp_max) safe_max = a->exp_max;
                int final_exp = (int)clampd((double)target_exp_lines,
                                            (double)a->exp_min, (double)safe_max);
                final_exp = snap_exp_half_cycle(final_exp, a->line_us,
                                                a->exp_min, safe_max);
                int final_gain = (final_exp != target_exp_lines)
                    ? calc_gain_for_exp(a, total_exp, final_exp)
                    : new_gain;
                if (!io->set_exp_gain(ctx, final_exp, final_gain))
                    return false;
                a->cur_exp = final_exp;
                a->cur_gain = final_gain;
                if (out_wrote_eg) *out_wrote_eg = true;
                if (io->set_vblank(ctx, target_vb)) {
                    a->cur_vb = target_vb;
                    a->vb_tier = want_tier;
                    a->last_vb_frame = a->frame;
                    a->last_vb_ms = now_ms;
                    int qmax = a->exp_max;
                    if (io->query_exp_max(ctx, &qmax) && qmax >= a->exp_min)
                        a->exp_max = qmax;
                    if (a->exp_max < a->cur_exp) {
                        int adj_exp = a->exp_max;
                        int adj_gain = calc_gain_for_exp(a, total_exp, adj_exp);
                        if (io->set_exp_gain(ctx, adj_exp, adj_gain)) {
                            a->cur_exp = adj_exp;
                            a->cur_gain = adj_gain;
                        }
                    }
                }
                return true;
            }
        }
    }

    int final_exp = (int)clampd((double)target_exp_lines,
                                (double)a->exp_min, (double)a->exp_max);
    final_exp = snap_exp_half_cycle(final_exp, a->line_us,
                                    a->exp_min, a->exp_max);
    int final_gain = (final_exp != target_exp_lines)
        ? calc_gain_for_exp(a, total_exp, final_exp)
        : new_gain;
    if (final_exp == a->cur_exp && final_gain == a->cur_gain)
        return true;
    bool ok = io->set_exp_gain(ctx, final_exp, final_gain);
    if (ok) {
        a->cur_exp = final_exp;
        a->cur_gain = final_gain;
        if (out_wrote_eg) *out_wrote_eg = true;
    }
    return ok;
}

static bool a3_set_vblank_and_exp_gain(struct a3_state *a, int sensor_fd,
                                       int target_exp_lines, int new_gain)
{
    static const struct vblank_io k_io = {
        .set_vblank = vblank_io_set_vb,
        .query_exp_max = vblank_io_query_exp_max,
        .set_exp_gain = vblank_io_set_eg,
    };
    int old_tier = a->vb_tier, old_vb = a->cur_vb;
    bool wrote_eg = false;
    bool ok = a3_set_vblank_and_exp_gain_io(a, &k_io, &sensor_fd,
                                            target_exp_lines, new_gain,
                                            mono_ms(), &wrote_eg);
    if (a->vb_tier != old_tier || a->cur_vb != old_vb) {
        double gx = a->gain_unity > 0 ? (double)a->cur_gain / (double)a->gain_unity : 1.0;
        fprintf(stderr,
                "y900-ipe-3a: vblank tier %d -> %d (vb %d -> %d, exp_max=%d, exp=%d, gain=%.2fx)\n",
                old_tier, a->vb_tier, old_vb, a->cur_vb,
                a->exp_max, a->cur_exp, gx);
    }
    return ok && wrote_eg;
}

static void a3_step(struct a3_state *a, int sensor_fd, int vfe_fd, bool verbose)
{
    a->frame++;
    double sensor_gx = a->gain_unity > 0 ? (double)a->cur_gain / a->gain_unity : 1.0;
    double isp_dg = a->cur_isp_dg > 0.0 ? a->cur_isp_dg : 1.0;
    double gain_x = sensor_gx * isp_dg;
    double y_min = awb_y_min_for(g_cal, gain_x);
    struct ae_result ae;
    if (a->bg64_en && a->bg64_buf &&
        (a->p2_caps & (P2_CAP_AE_BG64_PAGE | P2_CAP_AE_BG64_DATA)) ==
            (P2_CAP_AE_BG64_PAGE | P2_CAP_AE_BG64_DATA)) {
        ae = measure_ae_bg64(vfe_fd, a->bg64_buf, y_min);
    } else {
        ae = measure_ae(vfe_fd, a->weights, a->stats, y_min);
    }
    if (!ae.valid) {
        if (verbose)
            fprintf(stderr, "frame %llu: AE_BG stats unavailable\n",
                    (unsigned long long)a->frame);
        return;
    }
    a->last_y = ae.y_mean;
    a->last_sat = ae.sat_frac;

    int stock_used = 0;
    int stock_rc = 0;
    if (a->stock3a && !a->stock3a_fallback) {
        struct stock_3a_stats_req sreq;
        struct stock_3a_resp sresp;
        memset(&sreq, 0, sizeof(sreq));
        memset(&sresp, 0, sizeof(sresp));
        sreq.frame_id = (uint32_t)a->frame;
        sreq.grid_w = (uint32_t)(ae.grid_w > 0 ? ae.grid_w : 16);
        sreq.grid_h = (uint32_t)(ae.grid_h > 0 ? ae.grid_h : 16);
        sreq.cell_count = (uint32_t)(ae.cell_count > 0 ? ae.cell_count : 256);
        sreq.cur_exp_ns = (uint32_t)lround(fmax(0.0, (double)a->cur_exp * a->line_us * 1000.0));
        sreq.cur_analog_gain = (float)sensor_gx;
        sreq.cur_digital_gain = (float)isp_dg;
        sreq.bg_r_avg = ae.bg_r_avg;
        sreq.bg_gr_avg = ae.bg_gr_avg;
        sreq.bg_gb_avg = ae.bg_gb_avg;
        sreq.bg_b_avg = ae.bg_b_avg;
        memcpy(sreq.hist_bins, ae.hist_bins, sizeof(sreq.hist_bins));

        stock_rc = stock_3a_process(a->stock3a, &sreq, &sresp);
        a->stock3a_last_rc = stock_rc;
        if (stock_rc == 0) {
            a->stock3a_err_streak = 0;
            stock_used = 1;
            if (g_awb_enabled && (sresp.flags & 0x2u) &&
                isfinite(sresp.r_gain) && isfinite(sresp.b_gain) &&
                sresp.r_gain > 0.0f && sresp.b_gain > 0.0f) {
                double gnorm = (isfinite(sresp.g_gain) && sresp.g_gain > 1e-4f)
                               ? (double)sresp.g_gain : 1.0;
                double rt = ((double)sresp.r_gain / gnorm) * a->wb_eep_r_scale;
                double bt = ((double)sresp.b_gain / gnorm) * a->wb_eep_b_scale;
                rt = clampd(rt, 0.75, 3.30);
                bt = clampd(bt, 0.75, 3.30);
                double rb = rt / bt;
                if (rb > 3.30) rt = bt * 3.30;
                else if (rb < 0.30) bt = rt / 0.30;
                a->cur_r = rt;
                a->cur_b = bt;
                double new_ct = (sresp.cct_k >= 1500u && sresp.cct_k <= 12000u)
                                ? (double)sresp.cct_k
                                : cct_from_gains(g_cal, a->cur_r, a->cur_b);
                new_ct = clampd(new_ct, g_cal->locus[0].ct,
                                g_cal->locus[g_cal->locus_count - 1].ct);
                a->cur_ct = new_ct;
                compute_eff_wb(a->cur_r, a->cur_b, &a->last_prog_r, &a->last_prog_b);
                program_wb_and_ccm(vfe_fd, a->cur_r, a->cur_b, a->cur_ct,
                                   &a->applied_wb_r, &a->applied_wb_b);
                apply_lsc_for_ct(a, vfe_fd, new_ct, 0);
            }
            double now = mono_ms();
            if (g_ae_enabled && !g_ae_hold && (sresp.flags & 0x1u) &&
                sresp.exp_ns > 0u && (now - a->last_ae_write_ms) >= 100.0) {
                int ceil_exp = a3_preview_ceil_exp_lines(a);
                int new_exp = (int)lround((double)sresp.exp_ns / (a->line_us * 1000.0));
                new_exp = (int)clampd((double)new_exp, (double)a->exp_min, (double)ceil_exp);
                new_exp = snap_exp_half_cycle(new_exp, a->line_us, a->exp_min, ceil_exp);
                int new_gain = a->cur_gain;
                uint16_t q10[4];
                double new_isp_dg = 1.0;
                split_stock_gain(a, sresp.analog_gain, sresp.digital_gain,
                                 &new_gain, q10, &new_isp_dg);
                if (new_isp_dg > 1.001 && !(a->p2_caps & P2_CAP_BLS_GAIN)) {
                    if (!a->stock3a_isp_dg_warned) {
                        fprintf(stderr,
                                "y900-ipe-3a: isp_dg unavailable without +0x1009 (want %.2fx)\n",
                                new_isp_dg);
                        a->stock3a_isp_dg_warned = 1;
                    }
                    new_isp_dg = 1.0;
                }
                bool sensor_chg = (new_exp != a->cur_exp || new_gain != a->cur_gain);
                bool dg_chg = fabs(new_isp_dg - a->cur_isp_dg) >= 0.01;
                bool vb_chg = a3_vblank_cooldown_ready(a, now) &&
                              a3_eval_want_tier(a, new_exp, new_gain) != a->vb_tier;
                if (sensor_chg || dg_chg || vb_chg) {
                    bool ok_s = (sensor_chg || vb_chg) &&
                                a3_set_vblank_and_exp_gain(a, sensor_fd, new_exp, new_gain);
                    if (ok_s)
                        a->last_ae_write_ms = now;
                    if ((a->p2_caps & P2_CAP_BLS_GAIN) &&
                        (a->p2_en || new_isp_dg > 1.001 || a->cur_isp_dg > 1.001)) {
                        if (program_bls_gain(vfe_fd, q10, a->bls_raw14, a->bls_offset)) {
                            memcpy(a->bls_base_q10, q10, sizeof(q10));
                            a->cur_isp_dg = new_isp_dg;
                        }
                    } else {
                        a->cur_isp_dg = 1.0;
                    }
                    if (ok_s || dg_chg) {
                        double total_g = ((double)a->cur_gain / a->gain_unity) * a->cur_isp_dg;
                        if (a->p2_en)
                            apply_p2_for_gain(a, vfe_fd, total_g, 0);
                        if (!a->abf_custom_active)
                            update_abf(vfe_fd, total_g, &a->last_abf);
                        update_p2_tel_cache(a);
                    }
                }
            }
        } else {
            int fatal = (stock_rc != -ETIMEDOUT);
            if (stock_rc == -ETIMEDOUT)
                a->stock3a_err_streak++;
            if (fatal || a->stock3a_err_streak >= 3) {
                fprintf(stderr,
                        "y900-ipe-3a: stock3a fallback (rc=%d streak=%d); switching to builtin 3A\n",
                        stock_rc, a->stock3a_err_streak);
                stock_3a_teardown(a);
                a->stock3a_fallback = 1;
                a->cur_isp_dg = 1.0;
            }
        }
    }

    if (!stock_used && g_awb_enabled && ae.awb_w >= 4.0 && ae.r_sum > 1.0 && ae.b_sum > 1.0) {
        int bayer_wb = env_flag_default("Y900_IPE_BAYER_WB", 1);
        int bayer_post = bayer_wb && env_flag_default("Y900_IPE_BAYER_WB_POST", 0);
        double rt = ae.g_sum / ae.r_sum;
        double bt = ae.g_sum / ae.b_sum;
        if (bayer_post)
            awb_debias_wb141(ae.g_sum, ae.r_sum, ae.b_sum,
                             a->applied_wb_r, a->applied_wb_b, &rt, &bt);
        rt = clampd(rt, 0.75, 3.30);
        bt = clampd(bt, 0.75, 3.30);
        double rb = rt / bt;
        if (rb > 3.30) rt = bt * 3.30;
        else if (rb < 0.30) bt = rt / 0.30;
        awb_apply_planckian_constraint(g_cal, gain_x, &rt, &bt);
        double alpha = awb_alpha_for(a->frame, g_cal, gain_x);
        a->cur_r = (1.0 - alpha) * a->cur_r + alpha * rt;
        a->cur_b = (1.0 - alpha) * a->cur_b + alpha * bt;
        double new_ct = cct_from_gains(g_cal, a->cur_r, a->cur_b);
        new_ct = clampd(new_ct, g_cal->locus[0].ct,
                        g_cal->locus[g_cal->locus_count - 1].ct);
        double eff_r = a->cur_r, eff_b = a->cur_b;
        compute_eff_wb(a->cur_r, a->cur_b, &eff_r, &eff_b);
        if (awb_should_program(a->cur_ct, new_ct, a->last_prog_r, a->last_prog_b,
                               eff_r, eff_b, a->frame)) {
            a->cur_ct = new_ct;
            a->last_prog_r = eff_r;
            a->last_prog_b = eff_b;
            program_wb_and_ccm(vfe_fd, a->cur_r, a->cur_b, a->cur_ct,
                               &a->applied_wb_r, &a->applied_wb_b);
        }
        apply_lsc_for_ct(a, vfe_fd, new_ct, 0);
    }

    if (g_calib_enabled && g_fixed_lift < -900.0 && g_fixed_contrast < -900.0 &&
        (a->frame % 4) == 0 && ae.cell_y_count >= 16) {
        double ys[256];
        memcpy(ys, ae.cell_ys, sizeof(double) * ae.cell_y_count);
        qsort(ys, ae.cell_y_count, sizeof(double), cmp_double);
        double p50 = fmax(50.0, ys[ae.cell_y_count / 2]);
        double p95 = ys[(ae.cell_y_count * 95) / 100];
        double dr = p95 / p50;
        double lift_cap = compute_lift_cap(gain_x, ae.y_mean, g_y_target);
        double target_lift = clampd(0.08 + (dr - 2.5) * 0.12 + ae.sat_frac * 3.0, 0.05, lift_cap);
        double target_contrast = dr > 3.5 ? 0.10 : 0.16;
        a->cur_lift = 0.80 * a->cur_lift + 0.20 * target_lift;
        a->cur_contrast = 0.80 * a->cur_contrast + 0.20 * target_contrast;
        if (a->last_lift < 0.0 || fabs(a->cur_lift - a->last_lift) >= 0.03) {
            program_glut160(vfe_fd, a->cur_lift, a->cur_contrast);
            a->last_lift = a->cur_lift;
        }
    }

    double now = mono_ms();
    if (!stock_used && g_ae_enabled && !g_ae_hold && (a->frame % 2) == 0 && (now - a->last_ae_write_ms) >= 100.0) {
        double y_target = g_y_target;
        if (ae.sat_frac > 0.015) {
            double backoff = fmax(0.45, 1.0 - (ae.sat_frac - 0.015) * 8.0);
            y_target *= backoff;
        }
        double ratio = y_target / ae.y_mean;
        bool need_ae = (ratio < 0.94 || ratio > 1.06);
        bool vb_cd_ok = a3_vblank_cooldown_ready(a, now);
        if (need_ae || vb_cd_ok) {
            double step = need_ae ? clampd(pow(ratio, 0.5), 0.70, 1.45) : 1.0;
            int ceil_exp = a3_preview_ceil_exp_lines(a);
            double total_exp = (double)a->cur_exp * gain_x * step;
            int new_exp = (int)lround(clampd(total_exp, (double)a->exp_min, (double)ceil_exp));
            new_exp = snap_exp_half_cycle(new_exp, a->line_us,
                                          a->exp_min, ceil_exp);
            double min_g = (double)a->gain_min / a->gain_unity;
            double max_g = (double)a->gain_max / a->gain_unity;
            double new_gx = clampd(total_exp / fmax(1.0, (double)new_exp), min_g, max_g);
            int new_gain = (int)lround(clampd(new_gx * a->gain_unity,
                                              (double)a->gain_min, (double)a->gain_max));
            bool vb_chg = vb_cd_ok && (a3_eval_want_tier(a, new_exp, new_gain) != a->vb_tier);
            if ((need_ae && (new_exp != a->cur_exp || new_gain != a->cur_gain)) || vb_chg) {
                if (a3_set_vblank_and_exp_gain(a, sensor_fd, new_exp, new_gain)) {
                    a->last_ae_write_ms = now;
                    double total_g = ((double)a->cur_gain / a->gain_unity) * a->cur_isp_dg;
                    if (a->p2_en)
                        apply_p2_for_gain(a, vfe_fd, total_g, 0);
                    if (!a->abf_custom_active)
                        update_abf(vfe_fd, total_g, &a->last_abf);
                    update_p2_tel_cache(a);
                }
            }
        }
    }

    if (verbose || (a->frame % 10) == 0) {
        const char *src = stock_used ? "stock"
                          : (a->stock3a_fallback ? "fallback" : "builtin");
        double log_ag = a->gain_unity > 0 ? (double)a->cur_gain / a->gain_unity : 1.0;
        printf("frame=%llu y=%.1f sat=%.4f exp=%d gain=%d (%.2fx) "
               "awb=%.3f/%.3f awb_cells=%.0f ct=%.0f lsc=%d lift=%.2f contrast=%.2f "
               "y_target=%.1f linear_gamma152=%d bayer_wb=%d "
               "src=%s ag=%.2fx isp_dg=%.2fx stock_rc=%d vb=%d vb_tier=%d\n",
               (unsigned long long)a->frame, ae.y_mean, ae.sat_frac,
               a->cur_exp, a->cur_gain, log_ag * a->cur_isp_dg,
               a->cur_r, a->cur_b, ae.awb_w, a->cur_ct, a->cur_lsc,
               a->cur_lift, a->cur_contrast, g_y_target, linear_gamma152_active(),
               env_flag_default("Y900_IPE_BAYER_WB", 1),
               src, log_ag, a->cur_isp_dg, stock_rc, a->cur_vb, a->vb_tier);
        fflush(stdout);
    }
}

static int lsc_index_hysteresis(const struct y900_fd_calib *cal, double ct,
                                int cur_idx, double hyst)
{
    if (cur_idx >= 0 && cur_idx < cal->lsc_count) {
        const struct y900_fd_lsc_map *m = &cal->lsc[cur_idx];
        if (ct >= (double)m->ct_min - hyst && ct <= (double)m->ct_max + hyst)
            return cur_idx;
    }
    return lsc_index_at(cal, ct);
}

/* Rotate NV12 image by 180 degrees in place-compatible dimensions. */
static void rotate180_nv12(const unsigned char *src, unsigned char *dst,
                           int w, int h, int bpl)
{
    int uv_h = h / 2;
    size_t total = (size_t)bpl * h * 3 / 2;
    memset(dst, 0, total);
    for (int y = 0; y < h; y++) {
        const unsigned char *s = src + (size_t)y * bpl;
        unsigned char *d = dst + (size_t)(h - 1 - y) * bpl;
        for (int x = 0; x < w; x++)
            d[w - 1 - x] = s[x];
    }
    const unsigned char *suv = src + (size_t)bpl * h;
    unsigned char *duv = dst + (size_t)bpl * h;
    for (int y = 0; y < uv_h; y++) {
        const unsigned char *s = suv + (size_t)y * bpl;
        unsigned char *d = duv + (size_t)(uv_h - 1 - y) * bpl;
        for (int x = 0; x < w / 2; x++) {
            d[(w / 2 - 1 - x) * 2 + 0] = s[x * 2 + 0];
            d[(w / 2 - 1 - x) * 2 + 1] = s[x * 2 + 1];
        }
    }
}

struct mock_vb_log {
    int ops[16];
    int vals[16];
    int n;
    int hw_vb;
    int hw_exp_max;
};

static bool __attribute__((unused)) mock_vb_set_vb(void *ctx, int vb)
{
    struct mock_vb_log *l = (struct mock_vb_log *)ctx;
    int delta = vb - l->hw_vb;
    l->hw_vb = vb;
    l->hw_exp_max += delta;
    if (l->n < 16) { l->ops[l->n] = 1; l->vals[l->n] = vb; l->n++; }
    return true;
}

static bool __attribute__((unused)) mock_vb_query_max(void *ctx, int *out_max)
{
    struct mock_vb_log *l = (struct mock_vb_log *)ctx;
    *out_max = l->hw_exp_max;
    if (l->n < 16) { l->ops[l->n] = 2; l->vals[l->n] = *out_max; l->n++; }
    return true;
}

static bool __attribute__((unused)) mock_vb_set_eg(void *ctx, int exp, int gain)
{
    struct mock_vb_log *l = (struct mock_vb_log *)ctx;
    (void)gain;
    if (l->n < 16) { l->ops[l->n] = 3; l->vals[l->n] = exp; l->n++; }
    return true;
}

static int __attribute__((unused)) selftest(void)
{
    int fail = 0;
    const struct y900_fd_calib *cals[3] = {
        &y900_fd_calib_sc820acs, &y900_fd_calib_ov13b10, &y900_fd_calib_ov02b10,
    };
    for (int si = 0; si < 3; si++) {
        const struct y900_fd_calib *c = cals[si];
        for (int i = 0; i < c->locus_count; i++) {
            double rg, bg;
            locus_at(c, c->locus[i].ct, &rg, &bg);
            double ct = cct_from_gains(c, 1.0 / rg, 1.0 / bg);
            if (fabs(ct - c->locus[i].ct) > 2.0) {
                printf("FAIL %s locus roundtrip ct=%d got=%.2f\n", c->name, c->locus[i].ct, ct);
                fail++;
            }
        }
        for (int i = 0; i < c->lsc_count; i++) {
            const struct y900_fd_lsc_map *m = &c->lsc[i];
            double ct = (m->ct_min + m->ct_max) / 2.0;
            if (lsc_index_at(c, ct) != i) {
                printf("FAIL %s lsc select ct=%.0f idx=%d\n", c->name, ct, lsc_index_at(c, ct));
                fail++;
            }
            for (int ch = 0; ch < 4; ch++) {
                unsigned corner = m->mesh[ch][0];
                unsigned center = m->mesh[ch][6 * 17 + 8];
                if (center < 900 || center > 1200 || corner <= center + 500) {
                    printf("FAIL %s lsc mesh ch=%d center=%u corner=%u\n",
                           c->name, ch, center, corner);
                    fail++;
                }
            }
        }
        for (int i = 0; i < c->ccm_count; i++) {
            double m[3][3];
            ccm_at(c, c->ccm[i].ct, m);
            for (int r = 0; r < 3; r++) {
                double sum = m[r][0] + m[r][1] + m[r][2];
                if (fabs(sum - 1.0) > 0.01) {
                    printf("FAIL %s ccm ct=%d row=%d sum=%.3f\n", c->name, c->ccm[i].ct, r, sum);
                    fail++;
                }
            }
        }
        /* Verify the WB/CCM packing scales and clamps without overflow. */
        double m[3][3], ccm[3][3];
        ccm_at(c, 5000.0, ccm);
        double rg, bg;
        locus_at(c, 5000.0, &rg, &bg);
        double wb[3] = { 1.0 / rg, 1.0, 1.0 / bg };
        for (int r = 0; r < 3; r++)
            for (int col = 0; col < 3; col++)
                m[r][col] = ccm[r][col] * wb[col] * 256.0;
        for (int r = 0; r < 3; r++)
            for (int col = 0; col < 3; col++) {
                int32_t q = s12(m[r][col]);
                if (q < 0 || q > 0xfff) { printf("FAIL s12\n"); fail++; }
            }
    }
    /* AF sharpness metric: textured checkerboard must score far above flat. */
    {
        const int sw = 256, sh = 256;
        unsigned char *img = calloc(1, (size_t)sw * sh);
        if (!img) {
            fail++;
        } else {
            for (int y = 0; y < sh; y++)
                for (int x = 0; x < sw; x++)
                    img[y * sw + x] = ((x / 4 + y / 4) & 1) ? 200 : 60;
            double s_sharp = sharpness_nv12(img, sw, sh, sw);
            memset(img, 120, (size_t)sw * sh);
            double s_flat = sharpness_nv12(img, sw, sh, sw);
            if (!(s_sharp > 100.0 && s_flat == 0.0)) {
                printf("FAIL af sharpness sharp=%.3f flat=%.3f\n", s_sharp, s_flat);
                fail++;
            }
            free(img);
        }
    }
    /* Exposure/half-cycle snap and VBLANK extension math. */
    {
        const double lu = 12.9412;
        if (snap_exp_half_cycle(2318, lu, 2, 3863) != 2318 ||
            snap_exp_half_cycle(2496, lu, 2, 3863) != 2318 ||
            snap_exp_half_cycle(3863, lu, 2, 3863) != 3863 ||
            snap_exp_half_cycle(3200, lu, 2, 3863) != 3091 ||
            snap_exp_half_cycle(500, lu, 2, 3863) != 500) {
            printf("FAIL snap_exp_half_cycle\n");
            fail++;
        }
        if (compute_vblank_for_exp(2496, 52, 3863, 0, 22552) != 1419 ||
            compute_vblank_for_exp(2496, 52, 2000, 0, 22552) != 52 ||
            compute_vblank_for_exp(100, 0, 500, 0, 300) != 300) {
            printf("FAIL compute_vblank_for_exp\n");
            fail++;
        }
    }
    /* LSC index hysteresis at the 3400/4449/5749 K boundaries. */
    {
        const struct y900_fd_calib *c = &y900_fd_calib_ov13b10;
        if (lsc_index_at(c, 4463.0) != 2 ||
            lsc_index_hysteresis(c, 4463.0, 1, 150.0) != 1 ||
            lsc_index_hysteresis(c, 4463.0, 2, 150.0) != 2 ||
            lsc_index_hysteresis(c, 4700.0, 1, 150.0) != 2 ||
            lsc_index_hysteresis(c, 4200.0, 2, 150.0) != 1) {
            printf("FAIL lsc hysteresis\n");
            fail++;
        }
    }
    /* rotate180_nv12: 4x2 Y and 2x1 UV pairs with padded stride. */
    {
        const int w = 4, h = 2, bpl = 6;
        unsigned char src[6 * 3] = { 0 }, dst[6 * 3] = { 0 };
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                src[y * bpl + x] = (unsigned char)(y * 4 + x + 1);
        src[bpl * h + 0] = 10; src[bpl * h + 1] = 20;
        src[bpl * h + 2] = 30; src[bpl * h + 3] = 40;
        rotate180_nv12(src, dst, w, h, bpl);
        if (dst[0] != 8 || dst[1] != 7 || dst[2] != 6 || dst[3] != 5 ||
            dst[bpl + 0] != 4 || dst[bpl + 3] != 1 ||
            dst[bpl * h + 0] != 30 || dst[bpl * h + 1] != 40 ||
            dst[bpl * h + 2] != 10 || dst[bpl * h + 3] != 20 ||
            dst[4] != 0 || dst[bpl * h + 4] != 0) {
            printf("FAIL rotate180_nv12\n");
            fail++;
        }
    }
    /* GLUT160 LUT packing: channels match, base/delta monotonic 0..1023 and
     * delta fits the signed 10-bit field; cover next-window sweep presets. */
    {
        const double configs[][2] = {
            { 0.14, 0.09 }, { -0.05, 1.0 }, { 0.0, 1.0 }, { -0.45, 1.0 },
            { 0.10, 0.5 },
        };
        uint32_t lut[3 * 64];
        for (size_t ci = 0; ci < sizeof(configs) / sizeof(configs[0]); ci++) {
            build_glut160_lut(configs[ci][0], configs[ci][1], lut);
            int prev = -1;
            for (int i = 0; i < 64; i++) {
                if (lut[i] != lut[64 + i] || lut[i] != lut[128 + i]) {
                    printf("FAIL glut channel mismatch cfg=%zu i=%d\n", ci, i);
                    fail++;
                    break;
                }
                uint32_t base = lut[i] & 0x3FF, delta = (lut[i] >> 10) & 0x3FF;
                if ((int)base < prev || base > 1023 || delta > 511 ||
                    (int)(base + delta) > 1023 || (i == 0 && base != 0)) {
                    printf("FAIL glut lut cfg=%zu i=%d base=%u delta=%u\n",
                           ci, i, base, delta);
                    fail++;
                    break;
                }
                prev = (int)base;
            }
        }
    }
    /* P0-A: CAF 6-bank decoding, ROI shift, zero-fallback. */
    {
        uint32_t stats[CAF_CELLS * CAF_CELL_WORDS];
        memset(stats, 0, sizeof(stats));
        if (caf_stats_fom_roi(stats, 0.5f, 0.5f) != 0.0) {
            printf("FAIL caf zero fallback\n");
            fail++;
        }
        int target_cell = 0 * CAF_GRID_W + 0; /* top-left */
        int opp_cell = 2 * CAF_GRID_W + 3;    /* bottom-right */
        for (int b = 0; b < 6; b++) {
            uint64_t cnt = 100ULL;
            uint64_t sum = 100ULL * 200ULL;
            uint64_t sharp = (b == 0) ? 100ULL * 1000ULL : 100ULL * 200ULL;
            uint64_t q0 = (cnt << 39) | sum;
            stats[target_cell * CAF_CELL_WORDS + 4 * b + 0] = (uint32_t)(q0 & 0xffffffffULL);
            stats[target_cell * CAF_CELL_WORDS + 4 * b + 1] = (uint32_t)(q0 >> 32);
            stats[target_cell * CAF_CELL_WORDS + 4 * b + 2] = (uint32_t)(sharp & 0xffffffffULL);
            stats[target_cell * CAF_CELL_WORDS + 4 * b + 3] = (uint32_t)(sharp >> 32);
        }
        {
            uint64_t cnt = 100ULL;
            uint64_t sum = 100ULL * 4ULL; /* my=4 -> clamped to 16.0 */
            uint64_t sharp = 100ULL * 16ULL;
            uint64_t q0 = (cnt << 39) | sum;
            stats[opp_cell * CAF_CELL_WORDS + 0] = (uint32_t)(q0 & 0xffffffffULL);
            stats[opp_cell * CAF_CELL_WORDS + 1] = (uint32_t)(q0 >> 32);
            stats[opp_cell * CAF_CELL_WORDS + 2] = (uint32_t)(sharp & 0xffffffffULL);
            stats[opp_cell * CAF_CELL_WORDS + 3] = (uint32_t)(sharp >> 32);
        }
        double fom_tl = caf_stats_fom_roi(stats, 0.22f, 0.25f);
        double fom_br = caf_stats_fom_roi(stats, 0.78f, 0.75f);
        double fom_exact_tl = caf_stats_fom_roi(stats, 0.21875f, 0.25f);
        if (!(fom_tl > 8.0 && fom_br < 3.0 && fom_tl > fom_br * 3.0 &&
              fom_exact_tl > 8.5 && fom_exact_tl < 10.0)) {
            printf("FAIL caf roi fom_tl=%.4f fom_br=%.4f exact=%.4f\n",
                   fom_tl, fom_br, fom_exact_tl);
            fail++;
        }
        memset(stats, 0, sizeof(stats));
        uint64_t q0 = (50ULL << 39) | 5000ULL;
        stats[0] = (uint32_t)(q0 & 0xffffffffULL);
        stats[1] = (uint32_t)(q0 >> 32);
        if (caf_stats_fom_roi(stats, 0.5f, 0.5f) != 0.0) {
            printf("FAIL caf zero sharpness fallback\n");
            fail++;
        }
        /* Out-of-grid edge ROI must return 0.0 so caller falls back to NV12. */
        stats[2] = 100000U;
        if (caf_roi_in_grid(0.05f, 0.5f) != 0 ||
            caf_roi_in_grid(0.95f, 0.92f) != 0 ||
            caf_roi_in_grid(0.125f, 0.875f) != 1 ||
            caf_stats_fom_roi(stats, 0.05f, 0.5f) != 0.0 ||
            caf_stats_fom_roi(stats, 0.95f, 0.92f) != 0.0) {
            printf("FAIL caf edge-grid guard\n");
            fail++;
        }
    }
    /* P0-A: af_parabolic_peak accuracy, unequal spacing, and clamping. */
    {
        int p1 = af_parabolic_peak(192, 64.0, 200, 96.0, 208, 0.0, 0, 420);
        int p2 = af_parabolic_peak(192, -21.0, 200, 91.0, 208, 75.0, 0, 420);
        int p3 = af_parabolic_peak(100, 64.0, 108, 96.0, 112, 64.0, 0, 420);
        int p4 = af_parabolic_peak(100, 10.0, 108, 10.0, 116, 10.0, 0, 420);
        int p5 = af_parabolic_peak(412, 80.0, 420, 90.0, 428, 88.0, 0, 420);
        if (p1 != 198 || p2 != 203 || p3 != 106 || p4 != 108 || p5 != 420) {
            printf("FAIL af_parabolic_peak p=%d,%d,%d,%d,%d\n", p1, p2, p3, p4, p5);
            fail++;
        }
    }
    /* P0-A: LSC continuous interpolation, sc820acs anchor, monotonicity, legacy switch. */
    {
        uint16_t m_a[4][Y900_FD_LSC_NODES], m_b[4][Y900_FD_LSC_NODES];
        for (int si = 0; si < 3; si++) {
            const struct y900_fd_calib *c = cals[si];
            double prev_mid = 0.0;
            for (int i = 0; i < c->lsc_count; i++) {
                double mid = lsc_band_mid(c, i);
                if (mid <= prev_mid) {
                    printf("FAIL %s lsc mid order i=%d mid=%.1f prev=%.1f\n",
                           c->name, i, mid, prev_mid);
                    fail++;
                }
                prev_mid = mid;
                lsc_interp_at(c, mid, m_a);
                if (memcmp(m_a, c->lsc[i].mesh, sizeof(m_a)) != 0) {
                    printf("FAIL %s lsc interp center i=%d mid=%.1f\n", c->name, i, mid);
                    fail++;
                }
                lsc_interp_at(c, mid - 0.1, m_a);
                lsc_interp_at(c, mid + 0.1, m_b);
                for (int ch = 0; ch < 4; ch++) {
                    for (int k = 0; k < Y900_FD_LSC_NODES; k++) {
                        int diff = abs((int)m_a[ch][k] - (int)m_b[ch][k]);
                        if (diff > 1) {
                            printf("FAIL %s lsc discontinuity i=%d ch=%d k=%d diff=%d\n",
                                   c->name, i, ch, k, diff);
                            fail++;
                            break;
                        }
                    }
                }
            }
            lsc_interp_at(c, 1000.0, m_a);
            if (memcmp(m_a, c->lsc[0].mesh, sizeof(m_a)) != 0) {
                printf("FAIL %s lsc low clamp\n", c->name);
                fail++;
            }
            lsc_interp_at(c, 15000.0, m_a);
            if (memcmp(m_a, c->lsc[c->lsc_count - 1].mesh, sizeof(m_a)) != 0) {
                printf("FAIL %s lsc high clamp\n", c->name);
                fail++;
            }
            double mid0 = lsc_band_mid(c, 0), mid1 = lsc_band_mid(c, 1);
            lsc_interp_at(c, 0.5 * (mid0 + mid1), m_a);
            for (int ch = 0; ch < 4; ch++) {
                int expect = (int)lround(0.5 * ((double)c->lsc[0].mesh[ch][0] +
                                                (double)c->lsc[1].mesh[ch][0]));
                if (abs((int)m_a[ch][0] - expect) > 1) {
                    printf("FAIL %s lsc midpoint ch=%d got=%u exp=%d\n",
                           c->name, ch, m_a[ch][0], expect);
                    fail++;
                }
            }
        }
        if (fabs(lsc_band_mid(&y900_fd_calib_sc820acs, 0) - 2300.0) > 1e-6 ||
            fabs(lsc_band_mid(&y900_fd_calib_sc820acs, 3) - 10000.0) > 1e-6) {
            printf("FAIL sc820acs lsc anchor\n");
            fail++;
        }
        setenv("Y900_IPE_LSC_INTERP", "0", 1);
        int legacy_off = env_flag_default("Y900_IPE_LSC_INTERP", 1);
        unsetenv("Y900_IPE_LSC_INTERP");
        int legacy_def = env_flag_default("Y900_IPE_LSC_INTERP", 1);
        if (legacy_off != 0 || legacy_def != 1) {
            printf("FAIL Y900_IPE_LSC_INTERP switch\n");
            fail++;
        }
        if (lsc_interp_should_update(5000.0, 5059.0, 8, 20, 0) != 0 ||
            lsc_interp_should_update(5000.0, 5060.0, 8, 20, 0) != 1 ||
            lsc_interp_should_update(5000.0, 5200.0, 8, 10, 0) != 0 ||
            lsc_interp_should_update(5000.0, 5200.0, 8, 12, 0) != 1 ||
            lsc_interp_should_update(5000.0, 5200.0, 5, 6, 0) != 1 ||
            lsc_interp_should_update(5000.0, 5000.0, 10, 10, 1) != 1) {
            printf("FAIL lsc_interp_should_update deadband/ratelimit\n");
            fail++;
        }
    }
    /* P0-A: AWB 3.30 clamp (ov13b10 10000K 3.1307), Planckian pull, sc820acs damping. */
    {
        const struct y900_fd_calib *ov13 = &y900_fd_calib_ov13b10;
        const struct y900_fd_calib *sc820 = &y900_fd_calib_sc820acs;
        double rg = 0.0, bg = 0.0;
        locus_at(ov13, 10000.0, &rg, &bg);
        double rt = clampd(1.0 / rg, 0.75, 3.30);
        double bt = clampd(1.0 / bg, 0.75, 3.30);
        double rb = rt / bt;
        if (rb > 3.30) rt = bt * 3.30;
        else if (rb < 0.30) bt = rt / 0.30;
        if (fabs(rt - 3.130723) > 0.002 || rt <= 3.0) {
            printf("FAIL ov13b10 10000K rt=%.4f clipped\n", rt);
            fail++;
        }
        double rt0 = rt, bt0 = bt;
        awb_apply_planckian_constraint(ov13, 1.0, &rt0, &bt0);
        if (fabs(rt0 - rt) > 1e-6 || fabs(bt0 - bt) > 1e-6) {
            printf("FAIL planckian moved on-locus\n");
            fail++;
        }
        double gr_lo = 1.1, gb_lo = 0.85;
        double gr_hi = 1.1, gb_hi = 0.85;
        awb_apply_planckian_constraint(sc820, 1.0, &gr_lo, &gb_lo);
        awb_apply_planckian_constraint(sc820, 10.0, &gr_hi, &gb_hi);
        double d_orig = hypot(log(1.1 / (1.0 / 0.61434250)), log(0.85 / (1.0 / 0.60899210)));
        double d_lo = hypot(log(gr_lo / (1.0 / 0.61434250)), log(gb_lo / (1.0 / 0.60899210)));
        double d_hi = hypot(log(gr_hi / (1.0 / 0.61434250)), log(gb_hi / (1.0 / 0.60899210)));
        if (!(d_lo < d_orig && d_hi < d_lo)) {
            printf("FAIL planckian pull d_orig=%.4f d_lo=%.4f d_hi=%.4f\n", d_orig, d_lo, d_hi);
            fail++;
        }
        if (awb_alpha_for(10, sc820, 12.0) >= awb_alpha_for(10, sc820, 2.0) ||
            awb_y_min_for(sc820, 12.0) != 60.0 ||
            awb_y_min_for(sc820, 2.0) != 40.0 ||
            awb_y_min_for(ov13, 12.0) != 40.0) {
            printf("FAIL sc820acs high-gain damping\n");
            fail++;
        }
        if (awb_should_program(5000.0, 5000.0, 1.60, 1.60, 1.65, 1.60, 20) != 1 ||
            awb_should_program(5000.0, 5000.0, 1.60, 1.60, 1.60, 1.65, 20) != 1 ||
            awb_should_program(5000.0, 5000.0, 1.60, 1.60, 1.605, 1.60, 20) != 0 ||
            awb_should_program(5000.0, 5150.0, 1.60, 1.60, 1.60, 1.60, 20) != 1 ||
            awb_should_program(5000.0, 5000.0, 1.60, 1.60, 1.60, 1.60, 6) != 1) {
            printf("FAIL awb_should_program orthogonal/deadband\n");
            fail++;
        }
    }
    /* P0-A: WB141 {G,B,R} Q10 packing, post-WB141 debias, RGB trim clamp. */
    {
        uint32_t wb[3];
        pack_wb141(2.5, 1.5, wb);
        if (wb[0] != 1024u || wb[1] != 1536u || wb[2] != 2560u) {
            printf("FAIL wb141 pack {%u,%u,%u}\n", wb[0], wb[1], wb[2]);
            fail++;
        }
        pack_wb141(6.0, 0.1, wb);
        if (wb[0] != 1024u || wb[1] != 512u || wb[2] != 4096u) {
            printf("FAIL wb141 clamp {%u,%u,%u}\n", wb[0], wb[1], wb[2]);
            fail++;
        }
        double dr = 0.0, db = 0.0;
        awb_debias_wb141(1000.0, 1000.0, 1000.0, 2.0, 1.5, &dr, &db);
        if (fabs(dr - 2.0) > 1e-6 || fabs(db - 1.5) > 1e-6) {
            printf("FAIL awb_debias_wb141 %.4f %.4f\n", dr, db);
            fail++;
        }
        setenv("Y900_IPE_RGB_TRIM", "1.5,1.0,0.5", 1);
        double rm = 0.0, bm = 0.0;
        read_rgb_trim(&rm, &bm);
        unsetenv("Y900_IPE_RGB_TRIM");
        if (fabs(rm - 1.25) > 1e-6 || fabs(bm - 0.80) > 1e-6) {
            printf("FAIL rgb_trim clamp %.4f %.4f\n", rm, bm);
            fail++;
        }
    }
    /* P0-2: Y900_IPE_BAYER_WB default=1 vs override=0 (WB141 + CC131). */
    {
        const struct y900_fd_calib *saved_cal = g_cal;
        char *saved_bw = getenv("Y900_IPE_BAYER_WB") ? strdup(getenv("Y900_IPE_BAYER_WB")) : NULL;
        char *saved_trim = getenv("Y900_IPE_RGB_TRIM") ? strdup(getenv("Y900_IPE_RGB_TRIM")) : NULL;
        unsetenv("Y900_IPE_RGB_TRIM");
        g_cal = &y900_fd_calib_ov13b10;

        struct wb_ccm_plan def_p, off_p;
        uint32_t w_def[10], w_id[10], w_fold[10], w_off[10], w_off_expect[10];
        unsetenv("Y900_IPE_BAYER_WB");
        int def_flag = env_flag_default("Y900_IPE_BAYER_WB", 1);
        build_wb_ccm_plan(1.60, 1.25, def_flag, &def_p);
        pack_cc131_words(def_p.ccm_rgain, def_p.ccm_bgain, 5000.0, w_def);
        pack_cc131_words(1.0, 1.0, 5000.0, w_id);
        pack_cc131_words(1.60, 1.25, 5000.0, w_fold);

        setenv("Y900_IPE_BAYER_WB", "0", 1);
        int off_flag = env_flag_default("Y900_IPE_BAYER_WB", 1);
        build_wb_ccm_plan(1.60, 1.25, off_flag, &off_p);
        pack_cc131_words(off_p.ccm_rgain, off_p.ccm_bgain, 5000.0, w_off);
        pack_cc131_words(off_p.ccm_rgain, off_p.ccm_bgain, 5000.0, w_off_expect);

        setenv("Y900_IPE_BAYER_WB", "1", 1);
        int on_flag = env_flag_default("Y900_IPE_BAYER_WB", 1);
        if (def_flag != 1 || on_flag != 1 || off_flag != 0 ||
            def_p.bayer_wb != 1 || def_p.wb141[0] != 1024u ||
            def_p.wb141[1] != 1280u || def_p.wb141[2] != 1638u ||
            def_p.ccm_rgain != 1.0 || def_p.ccm_bgain != 1.0 ||
            memcmp(w_def, w_id, sizeof(w_id)) != 0 ||
            memcmp(w_def, w_fold, sizeof(w_fold)) == 0 ||
            off_p.bayer_wb != 0 || off_p.wb141[0] != 1024u ||
            off_p.wb141[1] != 1024u || off_p.wb141[2] != 1024u ||
            fabs(off_p.ccm_rgain - 1.60) > 1e-9 || fabs(off_p.ccm_bgain - 1.25) > 1e-9 ||
            off_p.applied_r != 1.0 || off_p.applied_b != 1.0 ||
            memcmp(w_off, w_fold, sizeof(w_fold)) != 0 ||
            memcmp(w_off, w_off_expect, sizeof(w_off_expect)) != 0 ||
            env_flag_default("Y900_IPE_BAYER_WB_POST", 0) != 0) {
            printf("FAIL bayer_wb default/override WB141 or CC131 packing\n");
            fail++;
        } else {
            printf("PASS bayer_wb default=1 wb141={%u,%u,%u} cc131_wb=unity; override=0 wb141 unity + cc131 fold\n",
                   def_p.wb141[0], def_p.wb141[1], def_p.wb141[2]);
        }

        if (saved_bw) { setenv("Y900_IPE_BAYER_WB", saved_bw, 1); free(saved_bw); }
        else unsetenv("Y900_IPE_BAYER_WB");
        if (saved_trim) { setenv("Y900_IPE_RGB_TRIM", saved_trim, 1); free(saved_trim); }
        else unsetenv("Y900_IPE_RGB_TRIM");
        g_cal = saved_cal;
    }
    /* 0.3.6-2: g_y_target coupling (default linear=0 -> 2200.0; opt-in linear=1 -> 3075.0). */
    {
        char *saved_yt = getenv("Y900_IPE_Y_TARGET") ? strdup(getenv("Y900_IPE_Y_TARGET")) : NULL;
        char *saved_dyn = getenv("Y900_IPE_DYN_IQ") ? strdup(getenv("Y900_IPE_DYN_IQ")) : NULL;
        char *saved_lin = getenv("Y900_IPE_LINEAR_GAMMA152") ? strdup(getenv("Y900_IPE_LINEAR_GAMMA152")) : NULL;
        int saved_calib_en = g_calib_enabled;
        int saved_cli_set = g_y_target_cli_set;
        double sel_target = IPE_3A_SINGLE_GAMMA_Y_TARGET;
        double m0 = ipe_3a_select_y_target(0, 1, 0, 0.0);
        double m0l = ipe_3a_select_y_target(0, 0, 0, 0.0);
        double m1_l0 = ipe_3a_select_y_target(1, 0, 0, 0.0);
        double m1_l1 = ipe_3a_select_y_target(1, 1, 0, 0.0);
        double exp_ok = ipe_3a_select_y_target(1, 1, 1, 2450.0);
        double exp_lo = ipe_3a_select_y_target(1, 1, 1, 100.0);
        double exp_hi = ipe_3a_select_y_target(1, 1, 1, 9000.0);
        double exp_nan = ipe_3a_select_y_target(1, 1, 1, NAN);
        double exp_inf = ipe_3a_select_y_target(0, 1, 1, INFINITY);

        unsetenv("Y900_IPE_Y_TARGET");
        unsetenv("Y900_IPE_DYN_IQ");
        unsetenv("Y900_IPE_LINEAR_GAMMA152");
        g_calib_enabled = 1;
        g_y_target_cli_set = 0;
        double env_def = ipe_3a_resolve_y_target_env();
        int def_lin_flag = env_flag_default("Y900_IPE_LINEAR_GAMMA152", 0);
        int def_lin_active = linear_gamma152_active();

        setenv("Y900_IPE_LINEAR_GAMMA152", "1", 1);
        setenv("Y900_IPE_DYN_IQ", "1", 1);
        double env_optin = ipe_3a_resolve_y_target_env();
        int optin_lin_active = linear_gamma152_active();

        g_calib_enabled = 0;
        int nocal_lin_active = linear_gamma152_active();
        g_calib_enabled = 1;

        setenv("Y900_IPE_DYN_IQ", "0", 1);
        double env_mode0 = ipe_3a_resolve_y_target_env();
        int m0_lin_active = linear_gamma152_active();

        setenv("Y900_IPE_DYN_IQ", "1", 1);
        setenv("Y900_IPE_Y_TARGET", "2900.5", 1);
        double env_ov = ipe_3a_resolve_y_target_env();
        setenv("Y900_IPE_Y_TARGET", "NaN", 1);
        double env_nan = ipe_3a_resolve_y_target_env();
        setenv("Y900_IPE_Y_TARGET", "50", 1);
        double env_lo = ipe_3a_resolve_y_target_env();
        setenv("Y900_IPE_Y_TARGET", "not-a-number", 1);
        double env_str = ipe_3a_resolve_y_target_env();
        setenv("Y900_IPE_LINEAR_GAMMA152", "0", 1);
        double env_nan_l0 = ipe_3a_resolve_y_target_env();

        if (fabs(m0 - 2200.0) > 1e-9 || fabs(m0l - 2200.0) > 1e-9 ||
            fabs(m1_l0 - 2200.0) > 1e-9 || fabs(m1_l1 - 3075.0) > 1e-9 ||
            fabs(sel_target - 3075.0) > 1e-9 ||
            fabs(exp_ok - 2450.0) > 1e-9 || fabs(exp_lo - sel_target) > 1e-9 ||
            fabs(exp_hi - sel_target) > 1e-9 || fabs(exp_nan - sel_target) > 1e-9 ||
            fabs(exp_inf - 2200.0) > 1e-9 || fabs(env_def - 2200.0) > 1e-9 ||
            def_lin_flag != 0 || def_lin_active != 0 ||
            fabs(env_optin - 3075.0) > 1e-9 || optin_lin_active != 1 ||
            nocal_lin_active != 0 || m0_lin_active != 0 ||
            fabs(env_ov - 2900.5) > 1e-9 || fabs(env_nan - sel_target) > 1e-9 ||
            fabs(env_lo - sel_target) > 1e-9 || fabs(env_str - sel_target) > 1e-9 ||
            fabs(env_nan_l0 - 2200.0) > 1e-9 || fabs(env_mode0 - 2200.0) > 1e-9) {
            printf("FAIL y_target coupling def=%.1f optin=%.1f def_act=%d optin_act=%d nocal=%d m0=%d\n",
                   env_def, env_optin, def_lin_active, optin_lin_active,
                   nocal_lin_active, m0_lin_active);
            fail++;
        } else {
            printf("PASS y_target/linear_gamma152 default=0 y_target=%.1f; opt-in=1 y_target=%.1f; nocal/Mode0 active=0\n",
                   env_def, env_optin);
        }
        g_calib_enabled = saved_calib_en;
        g_y_target_cli_set = saved_cli_set;
        if (saved_yt) { setenv("Y900_IPE_Y_TARGET", saved_yt, 1); free(saved_yt); }
        else unsetenv("Y900_IPE_Y_TARGET");
        if (saved_dyn) { setenv("Y900_IPE_DYN_IQ", saved_dyn, 1); free(saved_dyn); }
        else unsetenv("Y900_IPE_DYN_IQ");
        if (saved_lin) { setenv("Y900_IPE_LINEAR_GAMMA152", saved_lin, 1); free(saved_lin); }
        else unsetenv("Y900_IPE_LINEAR_GAMMA152");
    }
    /* 0.3.8: Dynamic VBLANK tiering, hysteresis, cooldown, ordering, still swap, lift cap. */
    {
        /* Tier selection & hysteresis (Tier 0=33.3ms, 1=50ms, 2=66.7ms). */
        if (select_vblank_tier(1, 25.0, 1.0, 66.7) != 0 ||
            select_vblank_tier(1, 31.0, 1.0, 66.7) != 1 ||
            select_vblank_tier(1, 28.0, 1.5, 66.7) != 1 ||
            select_vblank_tier(0, 28.0, 1.5, 66.7) != 0 ||
            select_vblank_tier(0, 35.0, 1.0, 66.7) != 1 ||
            select_vblank_tier(0, 30.0, 1.9, 66.7) != 1 ||
            select_vblank_tier(1, 49.0, 5.4, 66.7) != 1 ||
            select_vblank_tier(1, 48.0, 5.5, 66.7) != 2 ||
            select_vblank_tier(2, 60.0, 3.6, 66.7) != 2 ||
            select_vblank_tier(2, 60.0, 3.5, 66.7) != 1 ||
            select_vblank_tier(2, 60.0, 1.0, 66.7) != 1 ||
            select_vblank_tier(1, 60.0, 10.0, 50.0) != 1) {
            printf("FAIL dyn_vblank tier hysteresis\n");
            fail++;
        }
        /* Ordering mock: expand => SET_VBLANK -> QUERY_EXP_MAX -> SET_EXP_GAIN;
         * shrink => SET_EXP_GAIN -> SET_VBLANK -> QUERY_EXP_MAX. */
        struct mock_vb_log log_exp, log_shr;
        memset(&log_exp, 0, sizeof(log_exp));
        memset(&log_shr, 0, sizeof(log_shr));
        static const struct vblank_io k_mock_io = {
            .set_vblank = mock_vb_set_vb,
            .query_exp_max = mock_vb_query_max,
            .set_exp_gain = mock_vb_set_eg,
        };
        struct a3_state sa;
        memset(&sa, 0, sizeof(sa));
        sa.exp_min = 4; sa.exp_max = 4762; sa.gain_min = 128; sa.gain_max = 1984;
        sa.gain_unity = 128; sa.line_us = 10.50;
        sa.vb_min = 100; sa.vb_max = 20000; sa.cur_vb = 1642; sa.vb_valid = 1;
        sa.vb_tier = 1; sa.dyn_vblank_en = 1; sa.preview_max_exp_ms = 66.7;
        sa.cur_exp = 4762; sa.cur_gain = 1984; sa.frame = 5; sa.last_vb_frame = 0; sa.last_vb_ms = 1000.0;
        log_exp.hw_vb = 1642; log_exp.hw_exp_max = 4762;
        bool wrote = false;
        /* Cooldown blocked (<12 frames or <600 ms): must NOT call set_vblank (op=1). */
        a3_set_vblank_and_exp_gain_io(&sa, &k_mock_io, &log_exp, 6352, 1487, 1300.0, &wrote);
        int saw_vb_cd1 = 0;
        for (int i = 0; i < log_exp.n; i++) if (log_exp.ops[i] == 1) saw_vb_cd1 = 1;
        if (saw_vb_cd1 || sa.vb_tier != 1 || sa.cur_vb != 1642 || sa.cur_exp > 4762) {
            printf("FAIL dyn_vblank cooldown gate (both) n=%d vb=%d tier=%d\n",
                   log_exp.n, saw_vb_cd1, sa.vb_tier);
            fail++;
        }
        sa.frame = 12;
        memset(&log_exp, 0, sizeof(log_exp));
        log_exp.hw_vb = 1642; log_exp.hw_exp_max = 4762;
        a3_set_vblank_and_exp_gain_io(&sa, &k_mock_io, &log_exp, 6352, 1487, 1599.0, &wrote);
        int saw_vb_cd2 = 0;
        for (int i = 0; i < log_exp.n; i++) if (log_exp.ops[i] == 1) saw_vb_cd2 = 1;
        if (saw_vb_cd2 || sa.vb_tier != 1 || sa.cur_vb != 1642) {
            printf("FAIL dyn_vblank cooldown gate (time) n=%d vb=%d tier=%d\n",
                   log_exp.n, saw_vb_cd2, sa.vb_tier);
            fail++;
        }
        sa.frame = 11;
        memset(&log_exp, 0, sizeof(log_exp));
        log_exp.hw_vb = 1642; log_exp.hw_exp_max = 4762;
        a3_set_vblank_and_exp_gain_io(&sa, &k_mock_io, &log_exp, 6352, 1487, 2000.0, &wrote);
        int saw_vb_cd3 = 0;
        for (int i = 0; i < log_exp.n; i++) if (log_exp.ops[i] == 1) saw_vb_cd3 = 1;
        if (saw_vb_cd3 || sa.vb_tier != 1 || sa.cur_vb != 1642) {
            printf("FAIL dyn_vblank cooldown gate (frames) n=%d vb=%d tier=%d\n",
                   log_exp.n, saw_vb_cd3, sa.vb_tier);
            fail++;
        }
        /* Cooldown satisfied: expand Tier 1 -> Tier 2. */
        sa.frame = 12;
        memset(&log_exp, 0, sizeof(log_exp));
        log_exp.hw_vb = 1642; log_exp.hw_exp_max = 4762;
        a3_set_vblank_and_exp_gain_io(&sa, &k_mock_io, &log_exp, 6352, 1487, 1600.0, &wrote);
        if (log_exp.n != 3 || log_exp.ops[0] != 1 || log_exp.ops[1] != 2 || log_exp.ops[2] != 3 ||
            sa.vb_tier != 2 || sa.exp_max != 6352 || sa.cur_exp <= 4762 || sa.cur_gain >= 1984) {
            printf("FAIL dyn_vblank expand order n=%d ops=%d,%d,%d tier=%d exp_max=%d exp=%d gain=%d\n",
                   log_exp.n, log_exp.ops[0], log_exp.ops[1], log_exp.ops[2],
                   sa.vb_tier, sa.exp_max, sa.cur_exp, sa.cur_gain);
            fail++;
        }
        /* Shrink Tier 2 -> Tier 1 when gain <= 3.5x. */
        sa.frame = 24;
        log_shr.hw_vb = sa.cur_vb; log_shr.hw_exp_max = sa.exp_max;
        a3_set_vblank_and_exp_gain_io(&sa, &k_mock_io, &log_shr, 6352, 384, 2200.0, &wrote);
        if (log_shr.n != 3 || log_shr.ops[0] != 3 || log_shr.ops[1] != 1 || log_shr.ops[2] != 2 ||
            sa.vb_tier != 1 || sa.cur_exp > 4762 || sa.exp_max != 4762) {
            printf("FAIL dyn_vblank shrink order n=%d ops=%d,%d,%d tier=%d exp_max=%d exp=%d\n",
                   log_shr.n, log_shr.ops[0], log_shr.ops[1], log_shr.ops[2],
                   sa.vb_tier, sa.exp_max, sa.cur_exp);
            fail++;
        }
        /* Shrink Tier 1 -> Tier 0 when exp <= 30ms and gain <= 1.25x.
         * Note: vb_min=100 caps the minimum reachable exp_max at 3220 (33.8 ms). */
        sa.frame = 36;
        memset(&log_shr, 0, sizeof(log_shr));
        log_shr.hw_vb = sa.cur_vb; log_shr.hw_exp_max = sa.exp_max;
        a3_set_vblank_and_exp_gain_io(&sa, &k_mock_io, &log_shr, 2000, 128, 2800.0, &wrote);
        if (log_shr.n != 3 || log_shr.ops[0] != 3 || log_shr.ops[1] != 1 || log_shr.ops[2] != 2 ||
            sa.vb_tier != 0 || sa.cur_vb != sa.vb_min || sa.cur_exp > sa.exp_max || sa.exp_max != 3220) {
            printf("FAIL dyn_vblank shrink 1->0 n=%d ops=%d,%d,%d tier=%d vb=%d exp_max=%d exp=%d\n",
                   log_shr.n, log_shr.ops[0], log_shr.ops[1], log_shr.ops[2],
                   sa.vb_tier, sa.cur_vb, sa.exp_max, sa.cur_exp);
            fail++;
        }
        /* Still exposure swap math: ov13b10 50ms/15.5x -> ~120ms/~6.46x;
         * sc820acs 50ms/16x -> ~100ms/~8.0x; ov02b10 50ms/15.5x -> ~100ms/~7.75x. */
        int svb = 0, sexp = 0, sgain = 0;
        double sexp_ms = 0.0, sgx = 0.0;
        int sw_ok = compute_still_exp_swap(4762, 1984, 4762, 4, 128, 1984, 128,
                                           1642, 100, 20000, 10.50, 125.0,
                                           &svb, &sexp, &sgain, &sexp_ms, &sgx);
        int svb_sc = 0, sexp_sc = 0, sgain_sc = 0;
        double sexp_ms_sc = 0.0, sgx_sc = 0.0;
        int sw_sc = compute_still_exp_swap(3863, 256, 3863, 2, 16, 256, 16,
                                           1419, 0, 22552, 12.9412, 100.0,
                                           &svb_sc, &sexp_sc, &sgain_sc, &sexp_ms_sc, &sgx_sc);
        int svb_ov02 = 0, sexp_ov02 = 0, sgain_ov02 = 0;
        double sexp_ms_ov02 = 0.0, sgx_ov02 = 0.0;
        int sw_ov02 = compute_still_exp_swap(1842, 248, 1842, 4, 16, 248, 16,
                                             627, 0, 20000, 27.151515, 100.0,
                                             &svb_ov02, &sexp_ov02, &sgain_ov02, &sexp_ms_ov02, &sgx_ov02);
        int sw_low = compute_still_exp_swap(4762, 256, 4762, 4, 128, 1984, 128,
                                            1642, 100, 20000, 10.50, 125.0,
                                            &svb, &sexp, &sgain, &sexp_ms, &sgx);
        int sw_off = compute_still_exp_swap(4762, 1984, 4762, 4, 128, 1984, 128,
                                            1642, 100, 20000, 10.50, 0.0,
                                            &svb, &sexp, &sgain, &sexp_ms, &sgx);
        if (sw_ok != 1 || fabs(sexp_ms - 120.0) > 0.1 || fabs(sgx - 6.46) > 0.03 ||
            sw_sc != 1 || fabs(sexp_ms_sc - 100.0) > 0.1 || fabs(sgx_sc - 8.0) > 0.08 ||
            sw_ov02 != 1 || fabs(sexp_ms_ov02 - 100.0) > 0.1 || fabs(sgx_ov02 - 7.75) > 0.08 ||
            sw_low != 0 || sw_off != 0) {
            printf("FAIL still_exp_swap ov13=%d(%.2f/%.3f) sc=%d(%.2f/%.3f) ov02=%d(%.2f/%.3f) low=%d off=%d\n",
                   sw_ok, sexp_ms, sgx, sw_sc, sexp_ms_sc, sgx_sc,
                   sw_ov02, sexp_ms_ov02, sgx_ov02, sw_low, sw_off);
            fail++;
        } else {
            printf("PASS dyn_vblank hysteresis/order + still_exp_swap ov13=%.1fms/%.2fx sc=%.1fms/%.2fx ov02=%.1fms/%.2fx\n",
                   sexp_ms, sgx, sexp_ms_sc, sgx_sc, sexp_ms_ov02, sgx_ov02);
        }
        /* High-gain lift cap (<= 0.18 at 15.5x underexposed). */
        double lc_lo = compute_lift_cap(1.5, 2200.0, 2200.0);
        double lc_mid = compute_lift_cap(6.46, 2200.0, 2200.0);
        double lc_hi_ok = compute_lift_cap(15.5, 2200.0, 2200.0);
        double lc_hi_ue = compute_lift_cap(15.5, 1200.0, 2200.0);
        if (fabs(lc_lo - 0.55) > 1e-6 || !(lc_mid < 0.40 && lc_mid > 0.30) ||
            !(lc_hi_ok < 0.25 && lc_hi_ok >= 0.18) || lc_hi_ue > 0.18 + 1e-9) {
            printf("FAIL compute_lift_cap lo=%.3f mid=%.3f hi=%.3f ue=%.3f\n",
                   lc_lo, lc_mid, lc_hi_ok, lc_hi_ue);
            fail++;
        } else {
            printf("PASS lift_cap lo=%.2f mid=%.2f hi15.5x=%.2f hi15.5x_ue=%.2f\n",
                   lc_lo, lc_mid, lc_hi_ok, lc_hi_ue);
        }
    }
    printf("SELFTEST %s\n", fail ? "FAIL" : "PASS");
    return fail ? 1 : 0;
}

#ifndef IPE_3A_NO_MAIN

int main(int argc, char **argv)
{
    const char *sensor_arg = "sc820acs";
    const char *out_path = "/tmp/fd_3a_final.nv12";
    const char *snap_prefix = NULL;
    const char *video_arg = NULL, *vfe_arg = NULL, *sensor_dev_arg = NULL;
    int frames = 90;
    int baseline = 0;
    int verbose = 0;
    int out_w = 0, out_h = 0;
    int focus_pos = -1;
    int af_enable = 0;
    int rotate_deg = 0;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--sensor") && i + 1 < argc) sensor_arg = argv[++i];
        else if (!strcmp(argv[i], "--out") && i + 1 < argc) out_path = argv[++i];
        else if (!strcmp(argv[i], "--snapshots") && i + 1 < argc) snap_prefix = argv[++i];
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--out-size") && i + 1 < argc) {
            if (sscanf(argv[++i], "%dx%d", &out_w, &out_h) != 2) {
                fprintf(stderr, "--out-size expects WxH\n");
                return 2;
            }
        }
        else if (!strcmp(argv[i], "--focus-pos") && i + 1 < argc) focus_pos = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--af")) af_enable = 1;
        else if (!strcmp(argv[i], "--rotate") && i + 1 < argc) rotate_deg = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--video") && i + 1 < argc) video_arg = argv[++i];
        else if (!strcmp(argv[i], "--vfe-subdev") && i + 1 < argc) vfe_arg = argv[++i];
        else if (!strcmp(argv[i], "--sensor-subdev") && i + 1 < argc) sensor_dev_arg = argv[++i];
        else if (!strcmp(argv[i], "--baseline")) baseline = 1;
        else if (!strcmp(argv[i], "--selftest")) return selftest();
        else if (!strcmp(argv[i], "--y-target") && i + 1 < argc) { g_y_target = atof(argv[++i]); g_y_target_cli_set = 1; }
        else if (!strcmp(argv[i], "--max-exp-ms") && i + 1 < argc) g_max_exp_ms = atof(argv[++i]);
        else if (!strcmp(argv[i], "--lift") && i + 1 < argc) g_fixed_lift = atof(argv[++i]);
        else if (!strcmp(argv[i], "--contrast") && i + 1 < argc) g_fixed_contrast = atof(argv[++i]);
        else if (!strcmp(argv[i], "--abf") && i + 1 < argc) g_fixed_abf = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--ct") && i + 1 < argc) g_init_ct = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--gains") && i + 1 < argc) {
            if (sscanf(argv[++i], "%lf,%lf", &g_init_r, &g_init_b) != 2) {
                fprintf(stderr, "--gains expects R,B\n");
                return 2;
            }
        }
        else if (!strcmp(argv[i], "--verbose")) verbose = 1;
        else if (!strcmp(argv[i], "--no-lsc")) g_lsc_enabled = 0;
        else if (!strcmp(argv[i], "--no-awb")) g_awb_enabled = 0;
        else if (!strcmp(argv[i], "--no-ae")) g_ae_enabled = 0;
        else if (!strcmp(argv[i], "--no-calib")) g_calib_enabled = 0;
        else {
            fprintf(stderr, "unknown arg: %s\n", argv[i]);
            return 2;
        }
    }
    const char *vfe_name = NULL, *video_name = NULL;
    if (!strcmp(sensor_arg, "sc820acs")) {
        g_cal = &y900_fd_calib_sc820acs;
        vfe_name = "msm_vfe1_pix";
        video_name = "msm_vfe1_video3";
        if (!out_w) { out_w = 1632; out_h = 1224; }
    } else if (!strcmp(sensor_arg, "ov13b10")) {
        g_cal = &y900_fd_calib_ov13b10;
        vfe_name = "msm_vfe0_pix";
        video_name = "msm_vfe0_video3";
        if (!out_w) { out_w = 1400; out_h = 1040; }
    } else if (!strcmp(sensor_arg, "ov02b10")) {
        g_cal = &y900_fd_calib_ov02b10;
        vfe_name = "msm_vfe2_pix";
        video_name = "msm_vfe2_video3";
        if (!out_w) { out_w = 800; out_h = 600; }
    } else {
        fprintf(stderr, "unknown sensor %s\n", sensor_arg);
        return 2;
    }
    if (baseline) {
        g_calib_enabled = 0; g_lsc_enabled = 0; g_awb_enabled = 0; g_ae_enabled = 0;
    }

    char video[64], vfe_dev[64], sensor_dev[64];
    if (video_arg) snprintf(video, sizeof(video), "%s", video_arg);
    else if (find_dev_node(video_name, false, video, sizeof(video)) != 0) {
        fprintf(stderr, "cannot find %s\n", video_name); return 1;
    }
    if (vfe_arg) snprintf(vfe_dev, sizeof(vfe_dev), "%s", vfe_arg);
    else if (find_dev_node(vfe_name, false, vfe_dev, sizeof(vfe_dev)) != 0) {
        fprintf(stderr, "cannot find %s subdev\n", vfe_name); return 1;
    }
    if (sensor_dev_arg) snprintf(sensor_dev, sizeof(sensor_dev), "%s", sensor_dev_arg);
    else if (find_dev_node(sensor_arg, true, sensor_dev, sizeof(sensor_dev)) != 0) {
        fprintf(stderr, "cannot find %s sensor subdev\n", sensor_arg); return 1;
    }
    printf("devices video=%s vfe=%s sensor=%s calib=%s\n",
           video, vfe_dev, sensor_dev, baseline ? "baseline" : "calibrated");

    int vfe_fd = open(vfe_dev, O_RDWR | O_CLOEXEC);
    int sensor_fd = open(sensor_dev, O_RDWR | O_CLOEXEC);
    int vfd = open(video, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (vfe_fd < 0 || sensor_fd < 0 || vfd < 0) {
        perror("open devices");
        return 1;
    }
    int lens_fd = -1;
    int af_min = 0, af_max = 400;
    if (focus_pos >= 0 || af_enable) {
        char lens_dev[64];
        if (find_dev_node("gt9772b", true, lens_dev, sizeof(lens_dev)) == 0) {
            lens_fd = open(lens_dev, O_RDWR | O_CLOEXEC);
            if (lens_fd >= 0) {
                int mn, mx, df;
                if (query_range(lens_fd, CID_FOCUS_ABS_ID, &mn, &mx, &df)) {
                    af_min = mn;
                    af_max = clamp_af_max(mn, mx);
                } else if (af_max > 480) {
                    af_max = 480;
                }
                printf("lens=%s range=%d..%d default=%d\n", lens_dev, af_min, af_max, df);
                if (focus_pos >= 0) {
                    bool ok = set_ctrl(lens_fd, CID_FOCUS_ABS_ID, focus_pos);
                    printf("focus lens=%s pos=%d ok=%d\n", lens_dev, focus_pos, ok);
                }
            } else {
                fprintf(stderr, "warn: open %s failed\n", lens_dev);
            }
        } else {
            fprintf(stderr, "warn: no gt9772b lens subdev\n");
        }
    }

    struct a3_state a3;
    a3_init(&a3, sensor_fd, vfe_fd);
    printf("start exp_range=%d..%d gain_range=%d..%d unity=%d line_us=%.4f "
           "init_exp=%d init_gain=%d init_ct=%.0f init_awb=%.3f/%.3f\n",
           a3.exp_min, a3.exp_max, a3.gain_min, a3.gain_max, a3.gain_unity,
           a3.line_us, a3.cur_exp, a3.cur_gain, a3.cur_ct, a3.cur_r, a3.cur_b);

    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.type = type;
    fmt.fmt.pix_mp.width = (uint32_t)out_w;
    fmt.fmt.pix_mp.height = (uint32_t)out_h;
    fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
    fmt.fmt.pix_mp.num_planes = 1;
    if (xioctl(vfd, VIDIOC_S_FMT, &fmt) != 0) { perror("S_FMT"); return 1; }
    printf("capture fmt=%ux%u bpl=%u sizeimage=%u fourcc=%c%c%c%c\n",
           fmt.fmt.pix_mp.width, fmt.fmt.pix_mp.height,
           fmt.fmt.pix_mp.plane_fmt[0].bytesperline,
           fmt.fmt.pix_mp.plane_fmt[0].sizeimage,
           (char)(fmt.fmt.pix_mp.pixelformat & 0xff),
           (char)((fmt.fmt.pix_mp.pixelformat >> 8) & 0xff),
           (char)((fmt.fmt.pix_mp.pixelformat >> 16) & 0xff),
           (char)((fmt.fmt.pix_mp.pixelformat >> 24) & 0xff));

    struct v4l2_requestbuffers req;
    memset(&req, 0, sizeof(req));
    req.count = 4; req.type = type; req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(vfd, VIDIOC_REQBUFS, &req) != 0) { perror("REQBUFS"); return 1; }
    void *maps[4] = {0};
    size_t lens[4] = {0};
    for (unsigned i = 0; i < req.count && i < 4; i++) {
        struct v4l2_buffer b; struct v4l2_plane pl;
        memset(&b, 0, sizeof(b)); memset(&pl, 0, sizeof(pl));
        b.type = type; b.memory = V4L2_MEMORY_MMAP; b.index = i;
        b.m.planes = &pl; b.length = 1;
        if (xioctl(vfd, VIDIOC_QUERYBUF, &b) != 0) { perror("QUERYBUF"); return 1; }
        lens[i] = pl.length;
        maps[i] = mmap(NULL, lens[i], PROT_READ | PROT_WRITE, MAP_SHARED, vfd,
                       pl.m.mem_offset);
        if (maps[i] == MAP_FAILED) { maps[i] = NULL; perror("mmap"); return 1; }
        if (xioctl(vfd, VIDIOC_QBUF, &b) != 0) { perror("QBUF init"); return 1; }
    }
    if (xioctl(vfd, VIDIOC_STREAMON, &type) != 0) { perror("STREAMON"); return 1; }

    int saved_final = 0, snaps = 0;
    int af_state = 0, af_wait = 0;
    int af_coarse_step = (af_max - af_min) / 15;
    if (af_coarse_step < 24) af_coarse_step = 24;
    if (af_coarse_step > 40) af_coarse_step = 40;
    int af_coarse_pos = af_min, af_coarse_samples = 0, af_coarse_drops = 0;
    int af_best_pos = af_min, af_fine_pos = af_min, af_fine_end = af_min;
    int af_fine_step = 8, af_fine_wait = 0, af_fine_best_pos = af_min;
    int af_fine_hist_pos[AF_FINE_HIST_MAX], af_fine_count = 0;
    double af_fine_hist_fom[AF_FINE_HIST_MAX];
    double af_best_fom = -1.0, af_fine_best = -1.0;
    for (int f = 0; f < frames; f++) {
        struct pollfd pfd = { .fd = vfd, .events = POLLIN | POLLERR };
        int pr = poll(&pfd, 1, 5000);
        if (pr <= 0) { fprintf(stderr, "poll timeout frame %d\n", f); break; }
        struct v4l2_buffer b; struct v4l2_plane pl;
        memset(&b, 0, sizeof(b)); memset(&pl, 0, sizeof(pl));
        b.type = type; b.memory = V4L2_MEMORY_MMAP; b.m.planes = &pl; b.length = 1;
        if (xioctl(vfd, VIDIOC_DQBUF, &b) != 0) {
            if (errno == EAGAIN) { f--; continue; }
            perror("DQBUF"); break;
        }
        a3_step(&a3, sensor_fd, vfe_fd, verbose);
        if (lens_fd >= 0 && af_enable) {
            if (af_state == 0 && f >= 12) {
                g_ae_hold = 1;
                af_coarse_pos = af_min;
                af_coarse_samples = 0;
                af_coarse_drops = 0;
                af_best_fom = -1.0;
                af_best_pos = af_min;
                set_ctrl(lens_fd, CID_FOCUS_ABS_ID, af_coarse_pos);
                af_wait = 2;
                af_state = 1;
            } else if (af_state == 1) {
                if (af_wait > 0) {
                    af_wait--;
                } else if (b.index < req.count && maps[b.index]) {
                    double fom = measure_caf_or_nv12(vfe_fd, maps[b.index],
                                                     fmt.fmt.pix_mp.width,
                                                     fmt.fmt.pix_mp.height,
                                                     fmt.fmt.pix_mp.plane_fmt[0].bytesperline,
                                                     0.5f, 0.5f);
                    af_coarse_samples++;
                    if (fom > af_best_fom) {
                        af_best_fom = fom;
                        af_best_pos = af_coarse_pos;
                        af_coarse_drops = 0;
                    } else if (af_best_fom > 1e-3 && af_coarse_samples >= 3 &&
                               fom < af_best_fom * 0.88) {
                        af_coarse_drops++;
                    } else {
                        af_coarse_drops = 0;
                    }
                    printf("AF coarse pos=%d fom=%.3f\n", af_coarse_pos, fom);
                    if (af_coarse_drops >= 2 || af_coarse_pos + af_coarse_step > af_max) {
                        int fstart = af_best_pos - af_coarse_step;
                        if (fstart < af_min) fstart = af_min;
                        int fend = af_best_pos + af_coarse_step;
                        if (fend > af_max) fend = af_max;
                        int jump = abs(fstart - af_coarse_pos);
                        af_fine_pos = fstart;
                        af_fine_end = fend;
                        af_fine_best = -1.0;
                        af_fine_best_pos = fstart;
                        af_fine_count = 0;
                        set_ctrl(lens_fd, CID_FOCUS_ABS_ID, af_fine_pos);
                        af_fine_wait = (jump > 80) ? 2 : 1;
                        af_state = 2;
                    } else {
                        int next = af_coarse_pos + af_coarse_step;
                        int jump = abs(next - af_coarse_pos);
                        af_coarse_pos = next;
                        set_ctrl(lens_fd, CID_FOCUS_ABS_ID, af_coarse_pos);
                        af_wait = (jump > 80) ? 2 : 1;
                    }
                }
            } else if (af_state == 2) {
                if (af_fine_wait > 0) {
                    af_fine_wait--;
                } else if (b.index < req.count && maps[b.index]) {
                    double fom = measure_caf_or_nv12(vfe_fd, maps[b.index],
                                                     fmt.fmt.pix_mp.width,
                                                     fmt.fmt.pix_mp.height,
                                                     fmt.fmt.pix_mp.plane_fmt[0].bytesperline,
                                                     0.5f, 0.5f);
                    if (af_fine_count < AF_FINE_HIST_MAX) {
                        af_fine_hist_pos[af_fine_count] = af_fine_pos;
                        af_fine_hist_fom[af_fine_count] = fom;
                        af_fine_count++;
                    }
                    if (fom > af_fine_best) {
                        af_fine_best = fom;
                        af_fine_best_pos = af_fine_pos;
                    }
                    printf("AF fine pos=%d fom=%.3f\n", af_fine_pos, fom);
                    if (af_fine_pos + af_fine_step <= af_fine_end) {
                        af_fine_pos += af_fine_step;
                        set_ctrl(lens_fd, CID_FOCUS_ABS_ID, af_fine_pos);
                        af_fine_wait = 1;
                    } else {
                        int final_pos = af_fine_best_pos;
                        int best_idx = -1;
                        double best_val = -1.0;
                        for (int hi = 0; hi < af_fine_count; hi++) {
                            if (af_fine_hist_fom[hi] > best_val) {
                                best_val = af_fine_hist_fom[hi];
                                best_idx = hi;
                            }
                        }
                        if (best_idx > 0 && best_idx + 1 < af_fine_count) {
                            final_pos = af_parabolic_peak(
                                af_fine_hist_pos[best_idx - 1], af_fine_hist_fom[best_idx - 1],
                                af_fine_hist_pos[best_idx],     af_fine_hist_fom[best_idx],
                                af_fine_hist_pos[best_idx + 1], af_fine_hist_fom[best_idx + 1],
                                af_min, af_max);
                        }
                        set_ctrl(lens_fd, CID_FOCUS_ABS_ID, final_pos);
                        printf("AF best=%d coarse_fom=%.3f fine_fom=%.3f frames=%d\n",
                               final_pos, af_best_fom, af_fine_best, f);
                        af_state = 3;
                        g_ae_hold = 0;
                    }
                }
            }
        }
        int save_snap = snap_prefix && (f == 0 || f == 9 || f == 24 || f == 49 || f == frames - 1);
        int save_final = (f == frames - 1);
        if ((save_snap || save_final) && b.index < req.count && maps[b.index]) {
            size_t used = pl.bytesused;
            if (used > lens[b.index]) used = lens[b.index];
            if (save_snap) {
                char path[512];
                snprintf(path, sizeof(path), "%s-%03d.nv12", snap_prefix, f);
                FILE *fp = fopen(path, "wb");
                if (fp) {
                    if (rotate_deg == 180) {
                        unsigned char *rot = calloc(1, used);
                        if (rot) {
                            rotate180_nv12(maps[b.index], rot, fmt.fmt.pix_mp.width,
                                           fmt.fmt.pix_mp.height,
                                           fmt.fmt.pix_mp.plane_fmt[0].bytesperline);
                            fwrite(rot, 1, used, fp);
                            free(rot);
                        }
                    } else {
                        fwrite(maps[b.index], 1, used, fp);
                    }
                    fclose(fp);
                    snaps++;
                }
            }
            if (save_final) {
                FILE *fp = fopen(out_path, "wb");
                if (fp) {
                    if (rotate_deg == 180) {
                        unsigned char *rot = calloc(1, used);
                        if (rot) {
                            rotate180_nv12(maps[b.index], rot, fmt.fmt.pix_mp.width,
                                           fmt.fmt.pix_mp.height,
                                           fmt.fmt.pix_mp.plane_fmt[0].bytesperline);
                            fwrite(rot, 1, used, fp);
                            free(rot);
                        }
                    } else {
                        fwrite(maps[b.index], 1, used, fp);
                    }
                    fclose(fp);
                    saved_final = 1;
                }
            }
        }
        if (xioctl(vfd, VIDIOC_QBUF, &b) != 0) { perror("QBUF"); break; }
    }
    g_ae_hold = 0;
    if (xioctl(vfd, VIDIOC_STREAMOFF, &type) != 0) perror("STREAMOFF");
    printf("FINAL frames=%llu y=%.1f sat=%.4f exp=%d gain=%d awb=%.3f/%.3f ct=%.0f lsc=%d rotate=%d saved_final=%d snaps=%d\n",
           (unsigned long long)a3.frame, a3.last_y, a3.last_sat, a3.cur_exp,
           a3.cur_gain, a3.cur_r, a3.cur_b, a3.cur_ct, a3.cur_lsc, rotate_deg,
           saved_final, snaps);
    for (unsigned i = 0; i < req.count && i < 4; i++)
        if (maps[i]) munmap(maps[i], lens[i]);
    if (lens_fd >= 0) close(lens_fd);
    close(vfd); close(vfe_fd); close(sensor_fd);
    return saved_final ? 0 : 1;
}

#endif /* IPE_3A_NO_MAIN */

/* Library entry points for the persistent IPE provider (ipe_provider.c). */
void y900_ipe_a3_select(const char *sensor)
{
    if (sensor && !strcmp(sensor, "ov13b10"))
        g_cal = &y900_fd_calib_ov13b10;
    else if (sensor && !strcmp(sensor, "ov02b10"))
        g_cal = &y900_fd_calib_ov02b10;
    else
        g_cal = &y900_fd_calib_sc820acs;
}
void y900_ipe_a3_pre_streamon(int vfe_fd)
{
    if (vfe_fd < 0)
        return;
    int bg64 = env_flag_default("Y900_IPE_AE_BG64", 0);
    if (!probe_ctrl_exists(vfe_fd, CID_AE_BG_GRID)) {
        if (bg64)
            fprintf(stderr, "y900-ipe-3a: AE_BG_GRID (+0x100d) unavailable; keeping 16x16\n");
        return;
    }
    if (!set_ctrl(vfe_fd, CID_AE_BG_GRID, bg64 ? 1 : 0)) {
        fprintf(stderr, "y900-ipe-3a: pre-STREAMON AE_BG_GRID=%d failed (%s)\n",
                bg64 ? 1 : 0, strerror(errno));
    } else if (bg64) {
        printf("y900-ipe-3a: pre-STREAMON AE_BG_GRID=1 (64x48) enabled\n");
        fflush(stdout);
    }
}
int y900_ipe_a3_focus_seed(const char *sensor, int hw_min, int hw_max,
                           int *out_inf, int *out_macro)
{
    if (!sensor || strcmp(sensor, "ov13b10") != 0 || hw_max <= hw_min)
        return -1;
    struct y900_eep_parsed eep;
    if (!y900_eep_load_cached(sensor, &eep))
        return -1;
    if (!eep.af.present || eep.af.macro_dac <= eep.af.inf_dac ||
        eep.af.macro_dac > 1023u)
        return -1;
    int inf = (int)eep.af.inf_dac;
    int mac = (int)eep.af.macro_dac;
    if (inf < hw_min) inf = hw_min;
    if (inf > hw_max) inf = hw_max;
    if (mac < inf) mac = inf;
    if (mac > hw_max) mac = hw_max;
    if (out_inf) *out_inf = inf;
    if (out_macro) *out_macro = mac;
    return 0;
}
static void y900_a3_lib_deinit(void *st)
{
    if (!st) return;
    struct a3_state *a = (struct a3_state *)st;
    stock_3a_teardown(a);
    free(a->bg64_buf);
    a->bg64_buf = NULL;
}
static void y900_a3_lib_init(void *st, int sensor_fd, int vfe_fd)
{
    a3_init((struct a3_state *)st, sensor_fd, vfe_fd);
}
static void y900_a3_lib_step(void *st, int sensor_fd, int vfe_fd, int verbose)
{
    a3_step((struct a3_state *)st, sensor_fd, vfe_fd, verbose != 0);
}
static double y900_a3_lib_sharpness(const unsigned char *buf, int w, int h, int bpl)
{
    return sharpness_nv12(buf, w, h, bpl);
}
static double y900_a3_lib_sharpness_roi(const unsigned char *buf, int w, int h, int bpl,
                                        float cx, float cy)
{
    return sharpness_nv12_roi(buf, w, h, bpl, cx, cy);
}
static void y900_a3_lib_set_ae_hold(int hold)
{
    int next = hold ? 1 : 0;
    if (g_ae_hold != next) {
        fprintf(stderr, "y900-ipe-3a: ae_hold %d -> %d\n", g_ae_hold, next);
        g_ae_hold = next;
    }
}
static void y900_a3_lib_reapply(void *st, int sensor_fd, int vfe_fd)
{
    if (!st) return;
    a3_reapply((struct a3_state *)st, sensor_fd, vfe_fd);
}
static void y900_a3_lib_telemetry(const void *st, struct ipe_a3_telemetry *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!st) return;
    const struct a3_state *a = (const struct a3_state *)st;
    double ag = a->gain_unity > 0 ? (double)a->cur_gain / (double)a->gain_unity : 1.0;
    double dg = a->cur_isp_dg > 0.0 ? a->cur_isp_dg : 1.0;
    out->gain_x = ag * dg;
    out->exp_ms = (double)a->cur_exp * a->line_us / 1000.0;
    out->y_mean = a->last_y;
    out->sat_frac = a->last_sat;
    out->ct = a->cur_ct;
    out->wb_r = a->cur_r;
    out->wb_b = a->cur_b;
    out->lift = a->cur_lift;
    out->contrast = a->cur_contrast;
    out->calib_active = g_calib_enabled ? 1 : 0;
    out->frame = a->frame;
}
static double y900_a3_lib_caf_fom_roi(int vfe_fd, float cx, float cy)
{
    return measure_caf_roi(vfe_fd, cx, cy);
}
static int probe_wait_frames(int vfd, int count)
{
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    for (int i = 0; i < count; i++) {
        struct pollfd pfd = { .fd = vfd, .events = POLLIN | POLLERR };
        int pr = poll(&pfd, 1, 5000);
        if (pr <= 0)
            return -1;
        struct v4l2_buffer b;
        struct v4l2_plane pl;
        memset(&b, 0, sizeof(b));
        memset(&pl, 0, sizeof(pl));
        b.type = type;
        b.memory = V4L2_MEMORY_MMAP;
        b.m.planes = &pl;
        b.length = 1;
        if (xioctl(vfd, VIDIOC_DQBUF, &b) != 0) {
            if (errno == EAGAIN) { i--; continue; }
            return -1;
        }
        if (xioctl(vfd, VIDIOC_QBUF, &b) != 0)
            return -1;
    }
    return 0;
}

int y900_ipe_probe_wb_tap(const char *sensor, const char *video_path,
                          const char *vfe_subdev, const char *sensor_subdev)
{
    const char *vfe_name = NULL, *video_name = NULL;
    int out_w = 0, out_h = 0;
    if (!sensor || !strcmp(sensor, "sc820acs")) {
        g_cal = &y900_fd_calib_sc820acs;
        vfe_name = "msm_vfe1_pix";
        video_name = "msm_vfe1_video3";
        out_w = 1632; out_h = 1224;
        sensor = "sc820acs";
    } else if (!strcmp(sensor, "ov13b10")) {
        g_cal = &y900_fd_calib_ov13b10;
        vfe_name = "msm_vfe0_pix";
        video_name = "msm_vfe0_video3";
        out_w = 1400; out_h = 1040;
    } else if (!strcmp(sensor, "ov02b10")) {
        g_cal = &y900_fd_calib_ov02b10;
        vfe_name = "msm_vfe2_pix";
        video_name = "msm_vfe2_video3";
        out_w = 800; out_h = 600;
    } else {
        fprintf(stderr, "probe-wb-tap: unknown sensor %s\n", sensor);
        return 2;
    }
    char video[64], vfe_dev[64], sensor_dev[64];
    if (video_path) snprintf(video, sizeof(video), "%s", video_path);
    else if (find_dev_node(video_name, false, video, sizeof(video)) != 0) {
        fprintf(stderr, "probe-wb-tap: cannot find %s\n", video_name);
        return 1;
    }
    if (vfe_subdev) snprintf(vfe_dev, sizeof(vfe_dev), "%s", vfe_subdev);
    else if (find_dev_node(vfe_name, false, vfe_dev, sizeof(vfe_dev)) != 0) {
        fprintf(stderr, "probe-wb-tap: cannot find %s\n", vfe_name);
        return 1;
    }
    if (sensor_subdev) snprintf(sensor_dev, sizeof(sensor_dev), "%s", sensor_subdev);
    else if (find_dev_node(sensor, true, sensor_dev, sizeof(sensor_dev)) != 0) {
        fprintf(stderr, "probe-wb-tap: cannot find %s\n", sensor);
        return 1;
    }
    int vfe_fd = open(vfe_dev, O_RDWR | O_CLOEXEC);
    int sensor_fd = open(sensor_dev, O_RDWR | O_CLOEXEC);
    int vfd = open(video, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (vfe_fd < 0 || sensor_fd < 0 || vfd < 0) {
        perror("probe-wb-tap open");
        if (vfe_fd >= 0) close(vfe_fd);
        if (sensor_fd >= 0) close(sensor_fd);
        if (vfd >= 0) close(vfd);
        return 1;
    }
    int rc = 1, streaming = 0;
    void *maps[4] = { 0 };
    size_t lens[4] = { 0 };
    unsigned nbufs = 0;
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.type = type;
    fmt.fmt.pix_mp.width = (uint32_t)out_w;
    fmt.fmt.pix_mp.height = (uint32_t)out_h;
    fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
    fmt.fmt.pix_mp.num_planes = 1;
    if (xioctl(vfd, VIDIOC_S_FMT, &fmt) != 0) {
        perror("probe-wb-tap S_FMT");
        goto out;
    }
    struct v4l2_requestbuffers req;
    memset(&req, 0, sizeof(req));
    req.count = 4;
    req.type = type;
    req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(vfd, VIDIOC_REQBUFS, &req) != 0 || req.count < 1) {
        perror("probe-wb-tap REQBUFS");
        goto out;
    }
    nbufs = req.count > 4 ? 4 : req.count;
    for (unsigned i = 0; i < nbufs; i++) {
        struct v4l2_buffer b;
        struct v4l2_plane pl;
        memset(&b, 0, sizeof(b));
        memset(&pl, 0, sizeof(pl));
        b.type = type;
        b.memory = V4L2_MEMORY_MMAP;
        b.index = i;
        b.m.planes = &pl;
        b.length = 1;
        if (xioctl(vfd, VIDIOC_QUERYBUF, &b) != 0) {
            perror("probe-wb-tap QUERYBUF");
            goto out;
        }
        lens[i] = pl.length;
        maps[i] = mmap(NULL, lens[i], PROT_READ | PROT_WRITE, MAP_SHARED, vfd,
                       pl.m.mem_offset);
        if (maps[i] == MAP_FAILED) {
            maps[i] = NULL;
            perror("probe-wb-tap mmap");
            goto out;
        }
        if (xioctl(vfd, VIDIOC_QBUF, &b) != 0) {
            perror("probe-wb-tap QBUF");
            goto out;
        }
    }
    if (xioctl(vfd, VIDIOC_STREAMON, &type) != 0) {
        perror("probe-wb-tap STREAMON");
        goto out;
    }
    streaming = 1;

    uint32_t wb_unity[3] = { 1024u, 1024u, 1024u };
    uint32_t wb_b2[3] = { 1024u, 2048u, 1024u };
    uint32_t wb_r2[3] = { 1024u, 1024u, 2048u };
    double weights[256];
    uint32_t stats[AE_BG_CELLS * AE_BG_WORDS_PER_CELL];
    for (int i = 0; i < 256; i++) weights[i] = 1.0;

    set_ext_bytes(vfe_fd, CID_WB141, wb_unity, sizeof(wb_unity));
    if (probe_wait_frames(vfd, 12) != 0) {
        fprintf(stderr, "probe-wb-tap: warmup frame timeout\n");
        goto restore;
    }
    struct ae_result a0 = measure_ae(vfe_fd, weights, stats, 40.0);

    set_ext_bytes(vfe_fd, CID_WB141, wb_b2, sizeof(wb_b2));
    if (probe_wait_frames(vfd, 4) != 0) {
        fprintf(stderr, "probe-wb-tap: B2x frame timeout\n");
        goto restore;
    }
    struct ae_result a1 = measure_ae(vfe_fd, weights, stats, 40.0);

    set_ext_bytes(vfe_fd, CID_WB141, wb_r2, sizeof(wb_r2));
    if (probe_wait_frames(vfd, 4) != 0) {
        fprintf(stderr, "probe-wb-tap: R2x frame timeout\n");
        goto restore;
    }
    struct ae_result a2 = measure_ae(vfe_fd, weights, stats, 40.0);

    set_ext_bytes(vfe_fd, CID_WB141, wb_unity, sizeof(wb_unity));

    double r0 = a0.awb_w > 0 ? a0.r_sum / a0.awb_w : 0.0;
    double g0 = a0.awb_w > 0 ? a0.g_sum / a0.awb_w : 0.0;
    double b0 = a0.awb_w > 0 ? a0.b_sum / a0.awb_w : 0.0;
    double r1 = a1.awb_w > 0 ? a1.r_sum / a1.awb_w : 0.0;
    double g1 = a1.awb_w > 0 ? a1.g_sum / a1.awb_w : 0.0;
    double b1 = a1.awb_w > 0 ? a1.b_sum / a1.awb_w : 0.0;
    double r2 = a2.awb_w > 0 ? a2.r_sum / a2.awb_w : 0.0;
    double g2 = a2.awb_w > 0 ? a2.g_sum / a2.awb_w : 0.0;
    double b2 = a2.awb_w > 0 ? a2.b_sum / a2.awb_w : 0.0;

    double b_ratio = 0.0, r_ratio = 0.0;
    const char *verdict = "INCONCLUSIVE";
    if (a0.valid && a1.valid && a2.valid &&
        a0.awb_w >= 4.0 && a1.awb_w >= 4.0 && a2.awb_w >= 4.0 &&
        g0 > 1.0 && b0 > 1.0 && r0 > 1.0 && g1 > 1.0 && g2 > 1.0) {
        b_ratio = (b1 / g1) / (b0 / g0);
        r_ratio = (r2 / g2) / (r0 / g0);
        if (b_ratio >= 1.6 && b_ratio <= 2.4 && r_ratio >= 1.6 && r_ratio <= 2.4)
            verdict = "POST_WB141";
        else if (b_ratio >= 0.85 && b_ratio <= 1.15 && r_ratio >= 0.85 && r_ratio <= 1.15)
            verdict = "PRE_WB141";
    }
    printf("sensor=%s video=%s vfe=%s sensor_dev=%s\n",
           sensor, video, vfe_dev, sensor_dev);
    printf("base: cells=%.0f y=%.1f r=%.2f g=%.2f b=%.2f\n",
           a0.awb_w, a0.y_mean, r0, g0, b0);
    printf("b2x:  cells=%.0f y=%.1f r=%.2f g=%.2f b=%.2f\n",
           a1.awb_w, a1.y_mean, r1, g1, b1);
    printf("r2x:  cells=%.0f y=%.1f r=%.2f g=%.2f b=%.2f\n",
           a2.awb_w, a2.y_mean, r2, g2, b2);
    printf("b_ratio=%.4f r_ratio=%.4f TAP_ORDER=%s\n", b_ratio, r_ratio, verdict);
    fflush(stdout);
    rc = 0;

restore:
    set_ext_bytes(vfe_fd, CID_WB141, wb_unity, sizeof(wb_unity));
out:
    if (streaming)
        xioctl(vfd, VIDIOC_STREAMOFF, &type);
    for (unsigned i = 0; i < nbufs; i++)
        if (maps[i]) munmap(maps[i], lens[i]);
    close(vfd);
    close(vfe_fd);
    close(sensor_fd);
    return rc;
}

void y900_ipe_a3_apply_telemetry(const struct ipe_a3_telemetry *t, int vfe_fd)
{
    if (!t || !t->calib_active || vfe_fd < 0 || !g_cal)
        return;
    double ct = t->ct > 0.0 ? t->ct : 5000.0;
    program_glut160(vfe_fd, t->lift, t->contrast);
    if (env_flag_default("Y900_IPE_LSC_INTERP", 1)) {
        uint16_t mesh[4][Y900_FD_LSC_NODES];
        lsc_interp_at(g_cal, ct, mesh);
        program_lsc_mesh(vfe_fd, mesh);
    } else {
        int lsc = lsc_index_at(g_cal, ct);
        program_lsc(vfe_fd, lsc);
    }
    double wr = t->wb_r > 0.1 ? t->wb_r : 1.0;
    double wb = t->wb_b > 0.1 ? t->wb_b : 1.0;
    program_wb_and_ccm(vfe_fd, wr, wb, ct, NULL, NULL);
    if (g_p2_tel.active) {
        if (g_p2_tel.has_bls && (g_p2_tel.caps & P2_CAP_BLS_GAIN))
            program_bls_gain(vfe_fd, g_p2_tel.bls_q10,
                             g_p2_tel.bls_raw14, g_p2_tel.bls_off);
        if (g_p2_tel.has_pdpc && (g_p2_tel.caps & P2_CAP_PDPC_CFG))
            program_pdpc_cfg(vfe_fd, g_p2_tel.pdpc_cfg);
        if (g_p2_tel.abf_custom && g_p2_tel.abf_geom_valid &&
            (g_p2_tel.caps & P2_CAP_ABF451_LUT)) {
            uint32_t d91c = g_p2_tel.abf_d91c;
            uint32_t d920 = g_p2_tel.abf_d920;
            const uint32_t *dmi = g_p2_tel.abf_dmi;
            if (g_p2_tel.p2_en && t->gain_x > 0.0) {
                const struct y900_p2_sensor_tuning *p2 = p2_tuning_for(g_cal->name);
                if (p2 && p2->abf && p2->abf_inst_count > 0) {
                    const struct y900_p2_abf_inst *ainst = &p2->abf[0];
                    int at = select_abf_tier_idx(ainst, t->gain_x);
                    d91c = ainst->tiers[at].d91c;
                    d920 = ainst->tiers[at].d920;
                    dmi = ainst->tiers[at].dmi_sel1;
                }
            }
            replay_abf451_lut_cached(vfe_fd, g_p2_tel.abf_geom,
                                     g_p2_tel.abf_d860, d91c, d920, dmi);
            return;
        }
    }
    int abf_last = -1;
    update_abf(vfe_fd, t->gain_x > 0.0 ? t->gain_x : 1.0, &abf_last);
}

int y900_ipe_a3_prepare_still_exposure(int sensor_fd, int vfe_fd,
                                       const struct ipe_a3_telemetry *preview_tel,
                                       struct ipe_still_exp_saved *saved,
                                       struct ipe_a3_telemetry *still_tel)
{
    (void)vfe_fd;
    if (saved)
        memset(saved, 0, sizeof(*saved));
    if (still_tel && preview_tel)
        *still_tel = *preview_tel;
    if (sensor_fd < 0 || !preview_tel || !saved || !still_tel || !g_cal)
        return 0;

    double still_max_ms = resolve_still_max_exp_ms(g_cal->name);
    if (still_max_ms <= 0.0 || preview_tel->gain_x <= 2.2 ||
        preview_tel->exp_ms >= still_max_ms)
        return 0;

    int exp_min = g_cal->exp_min, exp_max = g_cal->exp_max, exp_def = 0;
    int gain_min = g_cal->gain_min, gain_max = g_cal->gain_max, gain_def = 0;
    int vb_min = 0, vb_max = 0, vb_def = 0, cur_vb = 0;
    int cur_exp = 0, cur_gain = 0;
    if (!query_range(sensor_fd, CID_EXPOSURE_ID, &exp_min, &exp_max, &exp_def) ||
        !query_range(sensor_fd, CID_ANALOGUE_GAIN_ID, &gain_min, &gain_max, &gain_def) ||
        !get_ctrl(sensor_fd, CID_EXPOSURE_ID, &cur_exp) ||
        !get_ctrl(sensor_fd, CID_ANALOGUE_GAIN_ID, &cur_gain))
        return 0;
    bool have_vb = query_range(sensor_fd, CID_VBLANK_ID, &vb_min, &vb_max, &vb_def) &&
                   get_ctrl(sensor_fd, CID_VBLANK_ID, &cur_vb);
    if (!have_vb) {
        vb_min = 0; vb_max = 0; cur_vb = 0;
    }

    int target_vb = cur_vb, still_exp = cur_exp, still_gain = cur_gain;
    double still_exp_ms = 0.0, still_gain_x = 0.0;
    if (!compute_still_exp_swap(cur_exp, cur_gain, exp_max,
                                exp_min, gain_min, gain_max, g_cal->gain_unity,
                                cur_vb, vb_min, vb_max, g_cal->line_us, still_max_ms,
                                &target_vb, &still_exp, &still_gain,
                                &still_exp_ms, &still_gain_x))
        return 0;

    saved->valid = 1;
    saved->vb_saved = have_vb && (target_vb > cur_vb) ? 1 : 0;
    saved->cur_vb = cur_vb;
    saved->cur_exp = cur_exp;
    saved->cur_gain = cur_gain;
    saved->cur_exp_max = exp_max;
    saved->cur_exp_ms = (double)cur_exp * g_cal->line_us / 1000.0;
    saved->cur_gain_x = (double)cur_gain / (double)g_cal->gain_unity;

    /* Expand ordering: write VBLANK FIRST -> re-query exp_max -> write EXP+GAIN. */
    int eff_exp_max = exp_max;
    if (saved->vb_saved) {
        if (!set_ctrl(sensor_fd, CID_VBLANK_ID, target_vb)) {
            memset(saved, 0, sizeof(*saved));
            return -errno ? -errno : -EIO;
        }
        int mn = 0, mx = 0, df = 0;
        if (query_range(sensor_fd, CID_EXPOSURE_ID, &mn, &mx, &df) && mx >= exp_min)
            eff_exp_max = mx;
    }

    double min_gx = (double)gain_min / (double)g_cal->gain_unity;
    double max_gx = (double)gain_max / (double)g_cal->gain_unity;
    double total_exp = (double)cur_exp * saved->cur_gain_x;
    int max_lines = (int)lround(still_max_ms * 1000.0 / g_cal->line_us);
    int energy_lines = (int)lround(clampd(total_exp / fmax(1e-6, min_gx),
                                          (double)exp_min, (double)max_lines));
    int target_lines = max_lines < energy_lines ? max_lines : energy_lines;
    still_exp = snap_still_exp_half_cycle(target_lines, g_cal->line_us,
                                          exp_min, eff_exp_max);
    still_gain_x = clampd(total_exp / fmax(1.0, (double)still_exp), min_gx, max_gx);
    still_gain = (int)lround(clampd(still_gain_x * (double)g_cal->gain_unity,
                                    (double)gain_min, (double)gain_max));
    still_gain_x = (double)still_gain / (double)g_cal->gain_unity;
    still_exp_ms = (double)still_exp * g_cal->line_us / 1000.0;

    if (still_exp <= cur_exp || still_gain >= cur_gain) {
        if (saved->vb_saved)
            set_ctrl(sensor_fd, CID_VBLANK_ID, cur_vb);
        memset(saved, 0, sizeof(*saved));
        return 0;
    }
    if (!set_exp_gain_cooldown(sensor_fd, still_exp, still_gain)) {
        if (saved->vb_saved)
            set_ctrl(sensor_fd, CID_VBLANK_ID, cur_vb);
        memset(saved, 0, sizeof(*saved));
        return -EIO;
    }

    saved->still_exp_ms = still_exp_ms;
    saved->still_gain_x = still_gain_x;
    still_tel->exp_ms = still_exp_ms;
    still_tel->gain_x = still_gain_x;
    still_tel->lift = fmin(preview_tel->lift,
                           compute_lift_cap(still_gain_x, preview_tel->y_mean, g_y_target));
    fprintf(stderr,
            "y900-ipe-3a: still exp swap: preview=%.1fms/%.2fx -> still=%.1fms/%.2fx\n",
            preview_tel->exp_ms, preview_tel->gain_x,
            still_tel->exp_ms, still_tel->gain_x);
    return 1;
}

void y900_ipe_a3_restore_preview_exposure(int sensor_fd,
                                          const struct ipe_still_exp_saved *saved)
{
    if (sensor_fd < 0 || !saved || !saved->valid)
        return;
    /* Shrink ordering: restore lower EXPOSURE + GAIN FIRST, then smaller VBLANK. */
    if (!set_exp_gain_cooldown(sensor_fd, saved->cur_exp, saved->cur_gain))
        fprintf(stderr, "warn: still preview exp/gain restore failed\n");
    if (saved->vb_saved && !set_ctrl(sensor_fd, CID_VBLANK_ID, saved->cur_vb))
        fprintf(stderr, "warn: still preview vblank restore failed\n");
}
static const struct ipe_a3_ops y900_ipe_a3_ops_impl = {
    .state_size = sizeof(struct a3_state),
    .init = y900_a3_lib_init,
    .step = y900_a3_lib_step,
    .sharpness = y900_a3_lib_sharpness,
    .reapply = y900_a3_lib_reapply,
    .telemetry = y900_a3_lib_telemetry,
    .sharpness_roi = y900_a3_lib_sharpness_roi,
    .set_ae_hold = y900_a3_lib_set_ae_hold,
    .caf_fom_roi = y900_a3_lib_caf_fom_roi,
    .deinit = y900_a3_lib_deinit,
};
const struct ipe_a3_ops *y900_ipe_a3_ops(void)
{
    return &y900_ipe_a3_ops_impl;
}
