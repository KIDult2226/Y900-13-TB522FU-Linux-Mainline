/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef Y900_IPE_PROVIDER_H
#define Y900_IPE_PROVIDER_H
#include <stddef.h>
#include <stdint.h>
#include "ipe_pkg.h"

#define IPE_PREVIEW_RING_SLOTS 4
#define IPE_OUTPUT_SLOTS 2
#define IPE_BROKER_SLOTS 4

struct ipe_camera {
    const char *id;
    const char *preview_pkg;
    const char *still_pkg;
    int preview_w, preview_h;   /* broker contract / active output */
    int mirror, rotate;         /* rotate is 0 or 180 */
};

struct ipe_vfe_frame {
    int slot;
    const unsigned char *map;
    size_t len;
    int width, height, pitch;
    int dmabuf_fd;
};

struct ipe_a3_telemetry {
    double gain_x;
    double exp_ms;
    double y_mean;
    double sat_frac;
    double ct;
    double wb_r;
    double wb_b;
    double lift;
    double contrast;
    int calib_active;
    uint64_t frame;
};

struct ipe_a3_ops {
    size_t state_size;
    void (*init)(void *st, int sensor_fd, int vfe_fd);
    void (*step)(void *st, int sensor_fd, int vfe_fd, int verbose);
    double (*sharpness)(const unsigned char *, int, int, int);
    /* Optional 0.3.0 extensions (NULL-safe for mock tests): */
    void (*reapply)(void *st, int sensor_fd, int vfe_fd);
    void (*telemetry)(const void *st, struct ipe_a3_telemetry *out);
    /* Optional 0.3.4 AF extensions (NULL-safe for mock tests): */
    double (*sharpness_roi)(const unsigned char *buf, int w, int h, int bpl,
                            float cx, float cy);
    void (*set_ae_hold)(int hold);
    /* Optional 0.3.5 hardware CAF stats extension (NULL-safe for mock tests): */
    double (*caf_fom_roi)(int vfe_fd, float cx, float cy);
    /* Optional 0.3.7 teardown hook (NULL-safe for mock tests): */
    void (*deinit)(void *st);
};

/* HAF10 4x3 CAF grid active crop coverage check ([0.125, 0.875] in X and Y). */
static inline int caf_roi_in_grid(float cx, float cy)
{
    return cx >= 0.125f && cx <= 0.875f && cy >= 0.125f && cy <= 0.875f;
}

/* 3-point parabolic vertex refinement around middle peak sample x1.
 * Supports both uniform and non-uniform spacing; clamps shift to [x0, x2]
 * and rounded actuator code to [lo, hi]. */
static inline int af_parabolic_peak(int x0, double y0, int x1, double y1,
                                    int x2, double y2, int lo, int hi)
{
    if (!(x0 < x1 && x1 < x2) || !(y1 >= y0 && y1 >= y2))
        return x1 < lo ? lo : (x1 > hi ? hi : x1);
    double vx = (double)x1;
    int d0 = x1 - x0;
    int d1 = x2 - x1;
    if (d0 == d1) {
        double denom = y0 - 2.0 * y1 + y2;
        if (denom < -1e-9) {
            double shift = 0.5 * (double)d0 * (y0 - y2) / denom;
            if (shift < -(double)d0) shift = -(double)d0;
            else if (shift > (double)d0) shift = (double)d0;
            vx = (double)x1 + shift;
        }
    } else {
        double dx0 = (double)x0 - (double)x1;
        double dx2 = (double)x2 - (double)x1;
        double dy0 = y0 - y1;
        double dy2 = y2 - y1;
        double denom = dx0 * dx2 * (dx0 - dx2);
        if (denom > 1e-9 || denom < -1e-9) {
            double a = (dx2 * dy0 - dx0 * dy2) / denom;
            double b = (dx0 * dx0 * dy2 - dx2 * dx2 * dy0) / denom;
            if (a < -1e-9) {
                double shift = -b / (2.0 * a);
                if (shift < dx0) shift = dx0;
                else if (shift > dx2) shift = dx2;
                vx = (double)x1 + shift;
            }
        }
    }
    int res = (int)(vx >= 0.0 ? vx + 0.5 : vx - 0.5);
    if (res < lo) res = lo;
    if (res > hi) res = hi;
    return res;
}

struct ipe_backend_ops {
    int (*open)(void *ctx, const struct ipe_camera *cam,
                const struct ipe_pkg *preview, const char *still_dir,
                void **out, char *err, size_t elen);
    void (*close)(void *dev);
    int (*start_preview)(void *dev, int width, int height, int pitch,
                         int nslots, char *err, size_t elen);
    void (*stop_preview)(void *dev);
    int (*dequeue)(void *dev, struct ipe_vfe_frame *f, int timeout_ms);
    int (*requeue)(void *dev, int slot);
    int (*process_preview)(void *dev, int vfe_slot, int out_slot,
                           int *y_fd, int *uv_fd, int *src_w, int *src_h,
                           int *y_pitch, int *uv_pitch,
                           char *err, size_t elen);
    void (*release_preview_out)(void *dev, int out_slot);
    int (*capture_still)(void *dev, const struct ipe_pkg *still_pkg,
                         unsigned char **jpeg, size_t *jpeg_len,
                         char *err, size_t elen);
    int (*set_focus)(void *dev, int pos);
    void (*focus_range)(void *dev, int *lo, int *hi);
    void (*a3_fds)(void *dev, int *sensor_fd, int *vfe_fd);
    void (*set_manual)(void *dev, int manual, float ev, float exposure_us,
                       float gain, float wb_ct);
    void (*tick)(void *dev); /* optional housekeeping for mock/real */
    /* Optional 0.3.0 extension (NULL-safe for mock tests): */
    void (*update_a3)(void *dev, const struct ipe_a3_telemetry *t);
};

struct ipe_provider_cfg {
    const char *pkg_root;       /* directory containing preview-hwl/ and still-hwl/ */
    const char *preview_subdir; /* default "preview-hwl" */
    const char *still_subdir;   /* default "" when pkg_root is the preview-hwl dir */
    const struct ipe_backend_ops *backend;
    const struct ipe_a3_ops *a3;
    const struct ipe_camera *cameras;
    int ncams;
    void *backend_ctx;
    int broker_slots;
    int enable_gpu;
};

struct ipe_provider_stats {
    uint64_t frames, frames_sent, frames_dropped, open_count, close_count;
    uint64_t still_count, focus_count, a3_calls;
    uint64_t gpu_create, gpu_import, gpu_render, gpu_destroy;
    uint64_t out_slot_uses[IPE_OUTPUT_SLOTS];
    uint64_t vfe_slots[IPE_PREVIEW_RING_SLOTS];
    int last_open_errno;
};

struct ipe_provider;
struct ipe_provider *ipe_provider_create(const struct ipe_provider_cfg *cfg,
                                         char *err, size_t elen);
void ipe_provider_destroy(struct ipe_provider *p);
int ipe_provider_open(struct ipe_provider *p, const char *cam_id, int sock,
                      char *err, size_t elen);
int ipe_provider_step(struct ipe_provider *p);
int ipe_provider_shoot(struct ipe_provider *p, uint32_t shot, int photo_fd,
                       int sock);
int ipe_provider_focus(struct ipe_provider *p, float x, float y, int sock);
int ipe_provider_request(struct ipe_provider *p, const unsigned char *buf,
                         int len, int in_fd, int sock);
void ipe_provider_handle_release(struct ipe_provider *p, uint32_t slot);
void ipe_provider_close_stream(struct ipe_provider *p);
uint32_t ipe_provider_active_w(const struct ipe_provider *p);
uint32_t ipe_provider_active_h(const struct ipe_provider *p);
int ipe_provider_active(const struct ipe_provider *p);
const struct ipe_provider_stats *ipe_provider_get_stats(const struct ipe_provider *p);

/* Mock GPU hooks used by host tests (when compiled with -DIPE_MOCK). */
#ifdef IPE_MOCK
struct ipe_mock_gpu_stats { uint64_t create, destroy, import, render, destroy_ok; int live_slots; };
extern struct ipe_mock_gpu_stats ipe_mock_gpu;
#endif
#endif
