// SPDX-License-Identifier: GPL-2.0-or-later
/* Route D Phase 2 persistent IPE provider backend.
 * Real VFE 4-slot dma-buf ring, persistent IPE dev_handle(s), B_OUT/B_OUTUV
 * ping-pong and qcom-jenc still encode.  No per-preview-frame allocation or
 * file I/O; VFE slots are mapped once at stream start. */
#define _GNU_SOURCE
#include "ipe_provider.h"
#include "ipe_3a_lib.h"
#include "ipe_still_crop.h"
#include "fd_gpu.h"
#include "iq_patch.h"
#include "anr142_patch.h"
#include "tf241.h"
#include "ipe_striping.h"

extern int y900_ipe_probe_wb_tap(const char *sensor, const char *video_path,
                                 const char *vfe_subdev, const char *sensor_subdev);
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/types.h>
#include <linux/videodev2.h>
#include <media/cam_defs.h>
#include <media/cam_req_mgr.h>
#include <media/cam_icp.h>
#include <media/cam_sync.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <turbojpeg.h>

#ifndef __packed
#define __packed __attribute__((packed))
#endif
#define FW_IPE_IMAGE_COUNT 73
#define FW_IPE_EXTRA_PASS_COUNT 7
#define FW_IPE_SCRATCH_COUNT 12
struct fw_image_info {
    uint32_t format, width, height, bayer_order, pixel_packing_alignment, yuv422_order;
    uint32_t enable_byte_swap, ubwc_version, ubwc_lossy_mode, ubwc_bw_limit;
    uint32_t ubwc_thresh_lossy0, ubwc_thresh_lossy1, argb_alpha, ubwc_offsets_var_lossy;
    uint32_t from_downscale, is_hdr_content;
} __packed;
struct fw_buffer_layout { uint32_t stride, height; } __packed;
struct fw_image_desc { struct fw_image_info info; struct fw_buffer_layout buffer_layout[3]; struct fw_buffer_layout metadata_buffer_layout[3]; } __packed;
struct fw_extra_pass_config { struct fw_image_desc images[7]; uint32_t stabilization_width, stabilization_height, mux_mode, ica_max_upscaling_q16, demosrc_sel, topology_type; } __packed;
struct fw_scratch_intermediate { uint32_t offset[4], size[4]; } __packed;
struct fw_ipe_config { struct fw_image_desc images[FW_IPE_IMAGE_COUNT]; uint32_t stabilization_width, stabilization_height, secure_mode, ica_max_upscaling_q16, max_batch_size, mux_mode, topology_type, num_extra_passes; struct fw_extra_pass_config extra_pass_config[FW_IPE_EXTRA_PASS_COUNT]; struct fw_scratch_intermediate scratch[FW_IPE_SCRATCH_COUNT]; uint32_t demosrc_sel; } __packed;
_Static_assert(sizeof(struct fw_image_desc) == 112, "fw_image_desc");
_Static_assert(sizeof(struct fw_ipe_config) == 14252, "fw_ipe_config");

#define N_VFE_SLOTS 4
#define N_OUT_SLOTS 2
#define B_UV_DIV 3
#define CMD_FLAGS (CAM_MEM_FLAG_HW_READ_WRITE | CAM_MEM_FLAG_KMD_ACCESS | CAM_MEM_FLAG_UMD_ACCESS)
#define IMG_FLAGS CMD_FLAGS
#define PKT_FLAGS (CMD_FLAGS | CAM_MEM_FLAG_CMD_BUF_TYPE | CAM_MEM_FLAG_PACKET_BUF_TYPE)

struct ibuf { uint32_t h; int fd; size_t len; uint8_t *m; };
struct vfe_slot { struct ibuf in; uint32_t idx; };
struct vfe_ring { int fd; int streaming; int vfe_w, vfe_h, bpl; char video[PATH_MAX]; struct vfe_slot slots[N_VFE_SLOTS]; int n; };
struct ipe_dev {
    int crm, icp, syncfd;
    uint32_t session, dev_handle;
    uint32_t iommu;
    size_t scratch_size;
    struct ibuf cfg;
    struct ibuf b[B_COUNT];
    struct ibuf tf_ref[IPE_TF241_RING_BUFS][IPE_TF241_MAX_LEVELS];
    struct ipe_tf241_state tf;
    struct ipe_iq_index iq_idx;
    int iq_idx_ok;
    int iq_verified;
    int dmi_dirty;
    uint8_t *dyn_strp;
    size_t dyn_strp_len;
    int force_dyn_iq_off;
    uint64_t req_id;
    uint32_t in_sync, out_sync;
    uint32_t frame_in_sync, frame_out_sync;
    int frame_sync_pending;
};
struct ipe_real {
    int crm;
    uint32_t iommu;
    const struct ipe_camera *cam;
    struct ipe_pkg *prev, *still_pkg;
    char still_dir[1024];
    struct ipe_dev prev_dev, still_dev;
    struct ibuf out[N_OUT_SLOTS], outuv[N_OUT_SLOTS];
    struct ibuf s_out, s_outuv;
    struct vfe_ring ring;
    struct ipe_a3_telemetry a3_tel;
    int a3_tel_valid;
    int dyn_iq_checked;
    int dyn_iq_fallback;
    int sensor_fd, vfe_subdev_fd, lens_fd;
    int have_still, active_preview;
    int focus_min, focus_max;
    int out_sel;
    char pkg_root[PATH_MAX];
};

static int env_dyn_iq_enabled(void)
{
    const char *v = getenv("Y900_IPE_DYN_IQ");
    if (!v || !*v) return 0; /* default Mode0; 0.3.1 opt-in only */
    if (!strcmp(v, "0") || !strcmp(v, "off") || !strcmp(v, "false")) return 0;
    return 1;
}
static int env_flag_on(const char *name, int def)
{
    const char *v = getenv(name);
    if (!v || !*v) return def;
    if (!strcmp(v, "0") || !strcmp(v, "off") || !strcmp(v, "false") ||
        !strcmp(v, "OFF") || !strcmp(v, "FALSE"))
        return 0;
    return 1;
}

/* First-frame dynamic IQ brightness guard.
 * Default HWL gamma (linear_gamma152=0): legacy rule, reject if cur < 80% of ref.
 * Opt-in single-layer gamma (linear_gamma152=1): 1:1 Gamma152 emits raw linear
 * ~(ref/255)^2.2 (board #147 cur/ref ~0.30..0.43); black-crush guard kept for A/B. */
static int dyn_iq_brightness_guard_ok(double ref, double cur, int linear_gamma152)
{
    if (ref < 25.0)
        return !(ref >= 15.0 && cur < 5.0);
    if (linear_gamma152) {
        if (cur < 15.0 || cur < ref * 0.35)
            return 0;
        return 1;
    }
    return !(cur < ref * 0.80);
}

static int hw_selftest(void)
{
    int fail = 0;
    char *s_bw = getenv("Y900_IPE_BAYER_WB") ? strdup(getenv("Y900_IPE_BAYER_WB")) : NULL;
    char *s_lg = getenv("Y900_IPE_LINEAR_GAMMA152") ? strdup(getenv("Y900_IPE_LINEAR_GAMMA152")) : NULL;
    char *s_dq = getenv("Y900_IPE_DYN_IQ") ? strdup(getenv("Y900_IPE_DYN_IQ")) : NULL;
    char *s_yt = getenv("Y900_IPE_Y_TARGET") ? strdup(getenv("Y900_IPE_Y_TARGET")) : NULL;

    /* 1. Brightness guard matrix (opt-in linear_gamma152=1 path preserved). */
    struct { double ref, cur; int lin, want; } g[] = {
        { 200.0, 150.0, 0, 0 }, /* 0.75 * ref rejected for default HWL gamma */
        { 200.0, 170.0, 0, 1 }, /* 0.85 * ref accepted for default HWL gamma */
        { 175.0, 105.0, 1, 1 }, /* opt-in linear: 60% ratio passes legacy guard */
        { 120.0, 10.0, 1, 0 },  /* black-crush (<15) rejected */
        { 175.0, 50.0, 1, 0 },  /* 28.6% (<35%) crush rejected */
        { 10.0, 8.0, 1, 1 },    /* already-dark scene ref<25 not false-fallback */
        { 100.0, 35.0, 1, 1 },  /* exact 35% boundary accepted */
        { 100.0, 14.0, 1, 0 },  /* below 15 floor rejected */
        { 22.86, 17.70, 0, 1 }, /* dark scene ref<25 not false-fallback (21:10:49 case) */
        { 20.0, 2.0, 0, 0 },    /* dark scene crush (15<=ref<25, cur<5) rejected */
        { 10.0, 4.0, 0, 1 },    /* very dark scene ref<15 not false-fallback */
    };
    for (size_t i = 0; i < sizeof(g) / sizeof(g[0]); i++) {
        int got = dyn_iq_brightness_guard_ok(g[i].ref, g[i].cur, g[i].lin);
        if (got != g[i].want) {
            printf("FAIL brightness_guard ref=%.1f cur=%.1f lin=%d got=%d want=%d\n",
                   g[i].ref, g[i].cur, g[i].lin, got, g[i].want);
            fail++;
        }
    }
    printf("PASS brightness_guard_matrix (%zu cases, default-HWL/opt-in linear guard rules)\n",
           sizeof(g) / sizeof(g[0]));

    /* 2. 0.3.6-2: Y900_IPE_LINEAR_GAMMA152 default=0, opt-in=1 coupling with
     * DYN_IQ, calib_active and y_target; Y900_IPE_BAYER_WB default=1. */
    unsetenv("Y900_IPE_Y_TARGET");
    unsetenv("Y900_IPE_LINEAR_GAMMA152");
    setenv("Y900_IPE_DYN_IQ", "1", 1);
    struct ipe_iq_3a_state a3 = { .sensor_id = "sc820acs", .gain_x = 1.0f, .calib_active = 1 };
    struct ipe_iq_dyn_params p_def, p_off, p_on, p_nocal, p_m0, p_unsetdyn;
    ipe_iq_compute_params(&a3, &p_def);
    double y_def = ipe_3a_resolve_y_target_env();
    int startup_lg_def = (env_dyn_iq_enabled() && linear_gamma152_enabled()) ? 1 : 0;

    setenv("Y900_IPE_LINEAR_GAMMA152", "0", 1);
    ipe_iq_compute_params(&a3, &p_off);

    setenv("Y900_IPE_LINEAR_GAMMA152", "1", 1);
    ipe_iq_compute_params(&a3, &p_on);
    double y_optin = ipe_3a_resolve_y_target_env();

    a3.calib_active = 0; /* env is still LINEAR_GAMMA152=1, DYN_IQ=1 */
    ipe_iq_compute_params(&a3, &p_nocal);

    a3.calib_active = 1;
    setenv("Y900_IPE_DYN_IQ", "0", 1); /* env is still LINEAR_GAMMA152=1 */
    ipe_iq_compute_params(&a3, &p_m0);
    int lin_m0_env = linear_gamma152_enabled();
    double y_m0 = ipe_3a_resolve_y_target_env();

    unsetenv("Y900_IPE_DYN_IQ");
    unsetenv("Y900_IPE_LINEAR_GAMMA152");
    ipe_iq_compute_params(&a3, &p_unsetdyn);

    unsetenv("Y900_IPE_BAYER_WB");
    int bw_def = env_flag_on("Y900_IPE_BAYER_WB", 1);
    setenv("Y900_IPE_BAYER_WB", "0", 1);
    int bw_off = env_flag_on("Y900_IPE_BAYER_WB", 1);

    if (p_def.linearize_gamma152 != 0 || y_def != 2200.0 || startup_lg_def != 0 ||
        p_off.linearize_gamma152 != 0 ||
        p_on.linearize_gamma152 != 1 || y_optin != 3075.0 ||
        p_nocal.linearize_gamma152 != 0 ||
        p_m0.linearize_gamma152 != 0 || lin_m0_env != 0 || y_m0 != 2200.0 ||
        p_unsetdyn.linearize_gamma152 != 0 ||
        bw_def != 1 || bw_off != 0 ||
        p_def.ltm_scale != 0.0f || p_on.ltm_scale != 0.0f) {
        printf("FAIL linear_gamma152 defaults/coupling def=%d(y=%.1f,log=%d) optin=%d(y=%.1f) nocal=%d m0=%d(bw=%d/%d)\n",
               p_def.linearize_gamma152, y_def, startup_lg_def,
               p_on.linearize_gamma152, y_optin,
               p_nocal.linearize_gamma152, p_m0.linearize_gamma152, bw_def, bw_off);
        fail++;
    } else {
        printf("PASS linear_gamma152 default=0 (y_target=2200.0) opt-in=1 (y_target=3075.0) nocal/Mode0=0 bayer_wb_default=1 ltm_scale=0\n");
    }

    /* 3. 0.3.8: High-ISO ASF352 taper, CE121 rolloff, and HNR111 shadow floor. */
    {
        static const char *const k_sensors[3] = { "ov13b10", "sc820acs", "ov02b10" };
        for (int si = 0; si < 3; si++) {
            struct ipe_iq_3a_state hi = {
                .sensor_id = k_sensors[si], .gain_x = 15.5f,
                .y_mean = 2200.0f, .calib_active = 1, .is_still = 1,
            };
            struct ipe_iq_3a_state lo = hi;
            lo.gain_x = 1.0f;
            struct ipe_iq_dyn_params phi, plo;
            ipe_iq_compute_params(&hi, &phi);
            ipe_iq_compute_params(&lo, &plo);
            if (!(phi.asf_scale <= 0.45f && phi.asf_scale >= 0.25f &&
                  plo.asf_scale >= 1.15f &&
                  phi.hnr_floor > 20.0f && plo.hnr_floor == 0.0f &&
                  phi.ce121_u <= 0.78f && plo.ce121_u == 1.0f)) {
                printf("FAIL high_iso_iq %s asf=%.2f/%.2f hnr_floor=%.1f/%.1f ce=%.2f/%.2f\n",
                       k_sensors[si], phi.asf_scale, plo.asf_scale,
                       phi.hnr_floor, plo.hnr_floor, phi.ce121_u, plo.ce121_u);
                fail++;
            }
        }
        /* Synthetic HNR111 LUT patch check (33 entries, word 8 upper bytes preserved). */
        uint8_t orig[64], patched[64];
        memset(orig, 0, sizeof(orig));
        const uint8_t lut[33] = {
            0, 4, 8, 16, 24, 32, 40, 56,
            64, 72, 80, 88, 96, 104, 112, 120,
            128, 128, 128, 128, 128, 128, 128, 128,
            128, 128, 128, 128, 128, 128, 128, 128, 128,
        };
        memcpy(orig, lut, sizeof(lut));
        orig[33] = 0xab; orig[34] = 0xcd; orig[35] = 0xef;
        memcpy(patched, orig, sizeof(patched));
        struct ipe_iq_index tidx;
        memset(&tidx, 0, sizeof(tidx));
        tidx.valid_flags = 1;
        tidx.streams_len = sizeof(patched);
        tidx.hnr111_lut_off = 0;
        /* Use non-zero offset (4) to match index validation conventions. */
        memmove(orig + 4, orig, 36);
        memcpy(patched, orig, sizeof(patched));
        tidx.hnr111_lut_off = 4;
        struct ipe_iq_3a_state ov_hi = {
            .sensor_id = "ov13b10", .gain_x = 15.5f, .calib_active = 1, .is_still = 1,
        };
        struct ipe_iq_dyn_params pov;
        ipe_iq_compute_params(&ov_hi, &pov);
        int hrc = ipe_iq_patch_hnr111_strength_floor(&tidx, patched, orig,
                                                     pov.hnr_scale, pov.hnr_floor);
        int mono_ok = 1;
        for (int i = 1; i < 33; i++) {
            if (patched[4 + i] < patched[4 + i - 1]) { mono_ok = 0; break; }
        }
        if (hrc != 0 || !mono_ok || patched[4 + 0] <= 20 || patched[4 + 32] != 128 ||
            patched[4 + 33] != 0xab || patched[4 + 34] != 0xcd || patched[4 + 35] != 0xef) {
            printf("FAIL hnr111_floor rc=%d mono=%d b0=%u b32=%u tail=%02x%02x%02x\n",
                   hrc, mono_ok, patched[4 + 0], patched[4 + 32],
                   patched[4 + 33], patched[4 + 34], patched[4 + 35]);
            fail++;
        } else {
            printf("PASS high_iso_iq ASF352/CE121/HNR111_floor (ov13 15.5x asf=%.2f ce=%.2f hnr=%.2f+%.1f b0=%u b32=%u)\n",
                   pov.asf_scale, pov.ce121_u, pov.hnr_scale, pov.hnr_floor,
                   patched[4 + 0], patched[4 + 32]);
        }
    }

    if (s_yt) { setenv("Y900_IPE_Y_TARGET", s_yt, 1); free(s_yt); }
    else unsetenv("Y900_IPE_Y_TARGET");
    if (s_bw) { setenv("Y900_IPE_BAYER_WB", s_bw, 1); free(s_bw); }
    else unsetenv("Y900_IPE_BAYER_WB");
    if (s_lg) { setenv("Y900_IPE_LINEAR_GAMMA152", s_lg, 1); free(s_lg); }
    else unsetenv("Y900_IPE_LINEAR_GAMMA152");
    if (s_dq) { setenv("Y900_IPE_DYN_IQ", s_dq, 1); free(s_dq); }
    else unsetenv("Y900_IPE_DYN_IQ");
    printf("IFE980_IPE_HW_SELFTEST %s\n", fail ? "FAIL" : "PASS");
    return fail ? 1 : 0;
}
static int env_tf241_mode(void)
{
    return ipe_tf241_parse_mode(getenv("Y900_IPE_TF241"));
}
static int env_verify_iq(void)
{
    const char *v = getenv("Y900_IPE_VERIFY_IQ");
    return (v && *v && strcmp(v, "0") != 0) ? 1 : 0;
}
static int pkg_is_single_pass(const struct ipe_pkg *pkg)
{
    if (!pkg || !pkg->cfg || pkg->cfg_size < sizeof(struct fw_ipe_config))
        return 0;
    const struct fw_ipe_config *fc = (const struct fw_ipe_config *)pkg->cfg;
    return fc->num_extra_passes == 0u ? 1 : 0;
}

static void rlog(const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    fprintf(stderr, "IPE_HW: "); vfprintf(stderr, fmt, ap); fprintf(stderr, "\n");
    va_end(ap);
}
static int cam_ctrl(int fd, uint32_t op, void *payload, uint32_t size)
{
    struct cam_control c; memset(&c, 0, sizeof(c));
    c.op_code = op; c.size = size; c.handle_type = 1;
    c.handle = (__u64)(uintptr_t)payload;
    int rc = ioctl(fd, VIDIOC_CAM_CONTROL, &c);
    return rc < 0 ? -errno : rc;
}
static int xioctl(int fd, unsigned long req, void *arg)
{ int r; do { r = ioctl(fd, req, arg); } while (r < 0 && errno == EINTR); return r; }

static int find_v4l(const char *want, char *out, size_t outlen)
{
    DIR *d = opendir("/sys/class/video4linux"); if (!d) return -1;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (de->d_name[0] == '.') continue;
        char p[PATH_MAX], name[128] = "";
        snprintf(p, sizeof(p), "/sys/class/video4linux/%s/name", de->d_name);
        FILE *f = fopen(p, "r"); if (!f) continue;
        if (!fgets(name, sizeof(name), f)) { fclose(f); continue; }
        fclose(f); name[strcspn(name, "\n")] = 0;
        if (!strcmp(name, want)) { snprintf(out, outlen, "/dev/%s", de->d_name); closedir(d); return 0; }
    }
    closedir(d); return -1;
}
static int find_v4l_prefix(const char *prefix, char *out, size_t outlen)
{
    DIR *d = opendir("/sys/class/video4linux"); if (!d) return -1;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (de->d_name[0] == '.') continue;
        char p[PATH_MAX], name[128] = "";
        snprintf(p, sizeof(p), "/sys/class/video4linux/%s/name", de->d_name);
        FILE *f = fopen(p, "r"); if (!f) continue;
        if (!fgets(name, sizeof(name), f)) { fclose(f); continue; }
        fclose(f); name[strcspn(name, "\n")] = 0;
        if (!strncmp(name, prefix, strlen(prefix))) { snprintf(out, outlen, "/dev/%s", de->d_name); closedir(d); return 0; }
    }
    closedir(d); return -1;
}
static int route_cmd(const char *sensor, int w, int h, char *video, size_t vlen)
{
    const char *script = getenv("Y900_FD_ROUTE"); if (!script || !*script) script = "/usr/lib/y900-fd-3a/fd_route.sh";
    char cmd[256];
    if (!sensor) snprintf(cmd, sizeof(cmd), "%s down", script);
    else if (w > 0) snprintf(cmd, sizeof(cmd), "%s fmt %s %d %d", script, sensor, w, h);
    else snprintf(cmd, sizeof(cmd), "%s up %s", script, sensor);
    FILE *fp = popen(cmd, "r"); if (!fp) return -1;
    char line[128] = "";
    if (video && vlen) {
        while (fgets(line, sizeof(line), fp)) if (!strncmp(line, "/dev/", 5)) break;
        size_t n = strlen(line); while (n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0;
        snprintf(video, vlen, "%s", line);
    } else while (fgets(line, sizeof(line), fp)) ;
    return pclose(fp) == 0 ? 0 : -1;
}
static void ibuf_free(int crm, struct ibuf *b)
{
    if (b->m) { munmap(b->m, b->len); b->m = NULL; }
    if (b->fd > 2) { close(b->fd); b->fd = -1; }
    if (b->h) { struct cam_mem_mgr_release_cmd r = { .buf_handle = (__s32)b->h }; if (crm >= 0) cam_ctrl(crm, CAM_REQ_MGR_RELEASE_BUF, &r, sizeof(r)); b->h = 0; }
    b->len = 0;
}
static int ibuf_alloc(int crm, uint32_t mmu, size_t len, uint32_t flags, struct ibuf *b)
{
    memset(b, 0, sizeof(*b)); b->fd = -1;
    len = (len + 4095) & ~(size_t)4095; if (len < 4096) len = 4096;
    struct cam_mem_mgr_alloc_cmd a; memset(&a, 0, sizeof(a));
    a.len = (uint32_t)len; a.align = 4096; a.mmu_hdls[0] = mmu; a.num_hdl = 1; a.flags = flags;
    int rc = cam_ctrl(crm, CAM_REQ_MGR_ALLOC_BUF, &a, sizeof(a)); if (rc) return rc;
    b->h = a.out.buf_handle; b->fd = a.out.fd; b->len = len;
    b->m = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, b->fd, 0);
    if (b->m == MAP_FAILED) { b->m = NULL; return -errno; }
    memset(b->m, 0, len); return 0;
}
static int mem_clean(int crm, uint32_t h, uint32_t op)
{
    struct cam_mem_cache_ops_cmd c = { .buf_handle = (__s32)h, .mem_cache_ops = op };
    return cam_ctrl(crm, CAM_REQ_MGR_CACHE_OPS, &c, sizeof(c));
}
static int sync_cmd(int fd, uint32_t id, void *p, uint32_t size, uint32_t *res)
{
    struct cam_private_ioctl_arg a; memset(&a, 0, sizeof(a));
    a.id = id; a.size = size; a.ioctl_ptr = (uint64_t)(uintptr_t)p;
    int rc = ioctl(fd, CAM_PRIVATE_IOCTL_CMD, &a);
    if (res) *res = a.result;
    return rc < 0 ? -errno : rc;
}
static int sync_new(int fd, const char *name, uint32_t *obj)
{
    struct cam_sync_info i; memset(&i, 0, sizeof(i)); strncpy(i.name, name, sizeof(i.name) - 1);
    int rc = sync_cmd(fd, CAM_SYNC_CREATE, &i, sizeof(i), NULL); if (!rc) *obj = i.sync_obj; return rc;
}
static void sync_del(int fd, uint32_t obj)
{
    if (!obj) return;
    struct cam_sync_info i; memset(&i, 0, sizeof(i)); i.sync_obj = obj;
    sync_cmd(fd, CAM_SYNC_DESTROY, &i, sizeof(i), NULL);
}
static int find_jpeg_dev(char *out, size_t outlen)
{
    if (!out || outlen == 0)
        return -EINVAL;
    const char *override = getenv("Y900_JPEG_DEVICE");
    if (override && override[0]) {
        if (strlen(override) >= outlen)
            return -ENAMETOOLONG;
        snprintf(out, outlen, "%s", override);
        return 0;
    }
    return find_v4l("qcom-jpeg-enc", out, outlen) == 0 ? 0 : -ENODEV;
}
static int dmabuf_jpeg(int yfd, int uvfd, unsigned w, unsigned h, int q, unsigned char **out, size_t *olen)
{
    char dev[64]; int fd = -1, rc = 0, son = 0, scap = 0; void *cmap = MAP_FAILED; size_t clen = 0;
    struct v4l2_format of, cf; struct v4l2_requestbuffers rq; struct v4l2_plane op[2], cp[1]; struct v4l2_buffer ob, cb; unsigned ysz, uvsz, csz; (void)csz;
    *out = NULL; *olen = 0;
    if (find_jpeg_dev(dev, sizeof(dev))) return -ENODEV;
    fd = open(dev, O_RDWR | O_NONBLOCK | O_CLOEXEC); if (fd < 0) return -errno;
    int qq = q < 1 ? 1 : (q > 100 ? 100 : q); struct v4l2_control ctl = { .id = V4L2_CID_JPEG_COMPRESSION_QUALITY, .value = qq };
    if (xioctl(fd, VIDIOC_S_CTRL, &ctl)) { rc = -errno; goto out; }
    memset(&of, 0, sizeof(of)); of.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE; of.fmt.pix_mp.width = w; of.fmt.pix_mp.height = h; of.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12M; of.fmt.pix_mp.num_planes = 2;
    if (xioctl(fd, VIDIOC_S_FMT, &of)) { rc = -errno; goto out; }
    ysz = of.fmt.pix_mp.plane_fmt[0].sizeimage; uvsz = of.fmt.pix_mp.plane_fmt[1].sizeimage;
    memset(&cf, 0, sizeof(cf)); cf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; cf.fmt.pix_mp.width = w; cf.fmt.pix_mp.height = h; cf.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_JPEG; cf.fmt.pix_mp.num_planes = 1;
    if (xioctl(fd, VIDIOC_S_FMT, &cf)) { rc = -errno; goto out; }
    csz = cf.fmt.pix_mp.plane_fmt[0].sizeimage;
    memset(&rq, 0, sizeof(rq)); rq.count = 1; rq.memory = V4L2_MEMORY_DMABUF; rq.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
    if (xioctl(fd, VIDIOC_REQBUFS, &rq)) { rc = -errno; goto out; }
    memset(&rq, 0, sizeof(rq)); rq.count = 1; rq.memory = V4L2_MEMORY_MMAP; rq.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (xioctl(fd, VIDIOC_REQBUFS, &rq)) { rc = -errno; goto out; }
    memset(cp, 0, sizeof(cp)); memset(&cb, 0, sizeof(cb)); cb.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; cb.memory = V4L2_MEMORY_MMAP; cb.index = 0; cb.m.planes = cp; cb.length = 1;
    if (xioctl(fd, VIDIOC_QUERYBUF, &cb)) { rc = -errno; goto out; }
    clen = cp[0].length; cmap = mmap(NULL, clen, PROT_READ | PROT_WRITE, MAP_SHARED, fd, cp[0].m.mem_offset); if (cmap == MAP_FAILED) { cmap = NULL; rc = -errno; goto out; }
    { int t = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE; if (xioctl(fd, VIDIOC_STREAMON, &t)) { rc = -errno; goto out; } son = 1; }
    { int t = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; if (xioctl(fd, VIDIOC_STREAMON, &t)) { rc = -errno; goto out; } scap = 1; }
    memset(op, 0, sizeof(op)); op[0].m.fd = yfd; op[0].bytesused = ysz; op[0].length = ysz; op[1].m.fd = uvfd; op[1].bytesused = uvsz; op[1].length = uvsz;
    memset(&ob, 0, sizeof(ob)); ob.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE; ob.memory = V4L2_MEMORY_DMABUF; ob.index = 0; ob.field = V4L2_FIELD_NONE; ob.m.planes = op; ob.length = 2;
    memset(cp, 0, sizeof(cp)); cp[0].length = clen; memset(&cb, 0, sizeof(cb)); cb.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; cb.memory = V4L2_MEMORY_MMAP; cb.index = 0; cb.m.planes = cp; cb.length = 1;
    if (xioctl(fd, VIDIOC_QBUF, &cb)) { rc = -errno; goto out; }
    if (xioctl(fd, VIDIOC_QBUF, &ob)) { rc = -errno; goto out; }
    struct pollfd pfd = { .fd = fd, .events = POLLIN | POLLERR };
    if (poll(&pfd, 1, 5000) <= 0) { rc = -ETIMEDOUT; goto out; }
    if (xioctl(fd, VIDIOC_DQBUF, &cb)) { rc = -errno; goto out; }
    if (xioctl(fd, VIDIOC_DQBUF, &ob)) { rc = -errno; goto out; }
    { size_t used = cp[0].bytesused; unsigned char *b = cmap; if (used < 4 || used > clen) { rc = -EIO; goto out; }
      if (b[0] != 0xff || b[1] != 0xd8 || b[used-2] != 0xff || b[used-1] != 0xd9) { rc = -EIO; goto out; }
      unsigned char *jpg = malloc(used); if (!jpg) { rc = -ENOMEM; goto out; } memcpy(jpg, b, used); *out = jpg; *olen = used; }
out:
    if (scap) { int t = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; xioctl(fd, VIDIOC_STREAMOFF, &t); }
    if (son) { int t = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE; xioctl(fd, VIDIOC_STREAMOFF, &t); }
    if (cmap) munmap(cmap, clen);
    close(fd); return rc;
}

static int ipe_open_common(struct ipe_real *r, int *pcrm, int *picp, uint32_t *psess, uint32_t *piommu)
{
    (void)r;
    char p[PATH_MAX] = "", q[PATH_MAX] = "", s[PATH_MAX] = "";
    if (find_v4l("cam-req-mgr", p, sizeof(p)) || find_v4l("cam-icp0", q, sizeof(q)) ||
        find_v4l("cam_sync", s, sizeof(s))) return -ENODEV;
    int crm = open(p, O_RDWR | O_CLOEXEC), icp = open(q, O_RDWR | O_CLOEXEC), syncfd = open(s, O_RDWR | O_CLOEXEC);
    if (crm < 0 || icp < 0 || syncfd < 0) { if (crm >= 0) close(crm); if (icp >= 0) close(icp); if (syncfd >= 0) close(syncfd); return -errno; }
    struct cam_req_mgr_session_info ses; memset(&ses, 0, sizeof(ses));
    int rc = cam_ctrl(crm, CAM_REQ_MGR_CREATE_SESSION, &ses, sizeof(ses));
    if (rc || !ses.session_hdl) { close(crm); close(icp); close(syncfd); return rc ? rc : -EIO; }
    struct cam_icp_query_cap_cmd_v2 caps; memset(&caps, 0, sizeof(caps)); struct cam_query_cap_cmd qc; memset(&qc, 0, sizeof(qc));
    qc.size = sizeof(caps); qc.handle_type = 1; qc.caps_handle = (__u64)(uintptr_t)&caps;
    rc = cam_ctrl(icp, CAM_QUERY_CAP_V2, &qc, sizeof(qc));
    if (rc) { struct cam_req_mgr_session_info ds = ses; cam_ctrl(crm, CAM_REQ_MGR_DESTROY_SESSION, &ds, sizeof(ds)); close(crm); close(icp); close(syncfd); return rc; }
    *pcrm = crm; *picp = icp; *psess = ses.session_hdl; *piommu = caps.dev_iommu_handle.non_secure;
    return syncfd;
}
static int load_buf_from_pkg(struct ipe_dev *d, int id, const uint8_t *src, size_t len, size_t cap, uint32_t flags)
{
    if (ibuf_alloc(d->crm, d->iommu, cap, flags, &d->b[id])) return -ENOMEM;
    if (len > d->b[id].len) return -ENOSPC;
    if (len && src) memcpy(d->b[id].m, src, len);
    return 0;
}

static const char *cam_vfe_name(const char *id)
{
    if (!strcmp(id, "sc820acs")) return "msm_vfe1_pix";
    if (!strcmp(id, "ov13b10")) return "msm_vfe0_pix";
    if (!strcmp(id, "ov02b10")) return "msm_vfe2_pix";
    return NULL;
}
static void cam_still_geom(const char *id, int *w, int *h)
{
    if (!strcmp(id, "sc820acs")) { *w = 3260; *h = 2448; }
    else if (!strcmp(id, "ov13b10")) { *w = 4204; *h = 3120; }
    else { *w = 1596; *h = 1200; }
}

static void ipe_dev_release(struct ipe_dev *d)
{
    /* Release the ICP dev_handle before destroying sync objects or freeing
     * packet buffers: firmware may still signal/deref a timed-out frame sync
     * until the device has been torn down. */
    if (d->dev_handle && d->icp >= 0) {
        struct cam_release_dev_cmd r; memset(&r, 0, sizeof(r));
        r.session_handle = d->session; r.dev_handle = d->dev_handle;
        int rrc = cam_ctrl(d->icp, CAM_RELEASE_DEV, &r, sizeof(r));
        if (rrc) rlog("release dev_handle=0x%x rc=%d", d->dev_handle, rrc);
    }
    d->dev_handle = 0;
    if (d->frame_in_sync) { sync_del(d->syncfd, d->frame_in_sync); d->frame_in_sync = 0; }
    if (d->frame_out_sync) { sync_del(d->syncfd, d->frame_out_sync); d->frame_out_sync = 0; }
    d->frame_sync_pending = 0;
    sync_del(d->syncfd, d->in_sync); sync_del(d->syncfd, d->out_sync);
    d->in_sync = d->out_sync = 0;
    ibuf_free(d->crm, &d->cfg);
    for (int i = 0; i < B_COUNT; i++) ibuf_free(d->crm, &d->b[i]);
    for (unsigned r = 0; r < IPE_TF241_RING_BUFS; r++)
        for (unsigned l = 0; l < IPE_TF241_MAX_LEVELS; l++)
            ibuf_free(d->crm, &d->tf_ref[r][l]);
    free(d->dyn_strp);
    d->dyn_strp = NULL;
    d->dyn_strp_len = 0;
    memset(&d->tf, 0, sizeof(d->tf));
    d->iq_idx_ok = 0;
    d->iq_verified = 0;
    d->dmi_dirty = 0;
    d->force_dyn_iq_off = 0;
}

static int ipe_dev_acquire(struct ipe_dev *d, const struct ipe_pkg *pkg, int allow_tf241)
{
    const uint32_t cmd_flags = CAM_MEM_FLAG_HW_READ_WRITE | CAM_MEM_FLAG_KMD_ACCESS |
                               CAM_MEM_FLAG_UMD_ACCESS | CAM_MEM_FLAG_CMD_BUF_TYPE;
    const uint32_t img_flags = CAM_MEM_FLAG_HW_READ_WRITE | CAM_MEM_FLAG_KMD_ACCESS |
                               CAM_MEM_FLAG_UMD_ACCESS;
    memset(&d->tf, 0, sizeof(d->tf));
    d->iq_idx_ok = 0;
    d->iq_verified = 0;
    d->dmi_dirty = 0;
    d->dyn_strp = NULL;
    d->dyn_strp_len = 0;
    d->force_dyn_iq_off = 0;

    if (pkg->patches_raw && pkg->patches_raw_len > 0) {
        int irc = ipe_iq_index_init(&d->iq_idx, pkg->fw, pkg->fw_len,
                                    pkg->cdmarr, pkg->cdmarr_len,
                                    pkg->streams, pkg->streams_len,
                                    pkg->dmi_len,
                                    pkg->patches_raw, pkg->patches_raw_len);
        if (irc == 0) {
            d->iq_idx_ok = 1;
            rlog("dyn_iq index ready (%s: prot=%zu hdrs=%zu enabled=%d)",
                 pkg->dir, d->iq_idx.n_protected, d->iq_idx.n_reg_hdrs,
                 env_dyn_iq_enabled());
        } else {
            rlog("dyn_iq index init skipped for %s (rc=%d); using static HWL",
                 pkg->dir, irc);
        }
    }

    size_t cfg_sz = pkg->cfg_size ? pkg->cfg_size : sizeof(struct fw_ipe_config);
    if (ibuf_alloc(d->crm, d->iommu, cfg_sz, cmd_flags, &d->cfg)) return -ENOMEM;
    memcpy(d->cfg.m, pkg->cfg, pkg->cfg_size < d->cfg.len ? pkg->cfg_size : d->cfg.len);

    int tf_mode = allow_tf241 ? env_tf241_mode() : 0;
    if (tf_mode > 0) {
        uint32_t cap_lvls = 0;
        int capable = ipe_tf241_pkg_capable(pkg, &cap_lvls);
        if (!capable && tf_mode == 1) {
            rlog("TF241: %s is single-input (cfg images[4/10] empty); auto-disabled safely",
                 pkg->dir);
        } else {
            uint32_t lvls = capable ? cap_lvls
                                    : ipe_tf241_calc_level_sizes(pkg, d->tf.ref_sizes);
            if (capable)
                ipe_tf241_calc_level_sizes(pkg, d->tf.ref_sizes);
            if (lvls > 0 && lvls <= IPE_TF241_MAX_LEVELS) {
                if (!capable && tf_mode == 2) {
                    if (ipe_tf241_patch_cfg_ports(d->cfg.m, d->cfg.len, lvls) == 0) {
                        rlog("TF241: experimental force-probe on single-input %s (levels=%u; strp.bin is single-input)",
                             pkg->dir, lvls);
                        d->tf.force_mode = 1;
                    }
                }
                if (capable || d->tf.force_mode) {
                    d->tf.enabled = 1;
                    d->tf.n_levels = lvls;
                    d->tf.frame_idx = 0;
                }
            }
        }
    }

    const char *sl_helper = getenv("Y900_IPE_STRIPING_HELPER");
    if (sl_helper && *sl_helper) {
        int slrc = ipe_striping_maybe_exec_helper(pkg, d->cfg.m, cfg_sz,
                                                  sl_helper,
                                                  &d->dyn_strp, &d->dyn_strp_len);
        if (slrc == 0)
            rlog("dynamic striping active via %s (%zu B)", sl_helper, d->dyn_strp_len);
        else if (slrc < 0)
            rlog("dynamic striping helper %s failed rc=%d; falling back to static strp.bin",
                 sl_helper, slrc);
    }

    mem_clean(d->crm, d->cfg.h, CAM_MEM_CLEAN_CACHE);
    struct cam_icp_acquire_dev_info acqinfo; memset(&acqinfo, 0, sizeof(acqinfo));
    acqinfo.dev_type = CAM_ICP_RES_TYPE_IPE;
    acqinfo.io_config_cmd_size = (uint32_t)cfg_sz;
    acqinfo.io_config_cmd_handle = (__s32)d->cfg.h;
    acqinfo.secure_mode = CAM_SECURE_MODE_NON_SECURE;
    acqinfo.in_res.format = CAM_FORMAT_NV12; acqinfo.in_res.width = (uint32_t)pkg->width;
    acqinfo.in_res.height = (uint32_t)pkg->height; acqinfo.in_res.fps = 30;
    acqinfo.num_out_res = 1; acqinfo.out_res[0].format = CAM_FORMAT_NV12;
    acqinfo.out_res[0].width = (uint32_t)pkg->width; acqinfo.out_res[0].height = (uint32_t)pkg->height;
    acqinfo.out_res[0].fps = 30;
    struct cam_acquire_dev_cmd acq; memset(&acq, 0, sizeof(acq));
    acq.session_handle = d->session; acq.handle_type = 1; acq.num_resources = 1;
    acq.resource_hdl = (__u64)(uintptr_t)&acqinfo;
    int rc = cam_ctrl(d->icp, CAM_ACQUIRE_DEV, &acq, sizeof(acq));
    if (rc || !acq.dev_handle) return rc ? rc : -EIO;
    d->dev_handle = acq.dev_handle;
    d->scratch_size = acqinfo.scratch_mem_size;
    if (!d->scratch_size) d->scratch_size = (size_t)pkg->width * pkg->height * 2;
    const uint8_t *strp_src = d->dyn_strp ? d->dyn_strp : pkg->strp;
    size_t strp_src_len = d->dyn_strp ? d->dyn_strp_len : pkg->strp_len;
    if (load_buf_from_pkg(d, B_FW, pkg->fw, pkg->fw_len, pkg->fw_len, cmd_flags) ||
        load_buf_from_pkg(d, B_IQ, pkg->iq, pkg->iq_len, pkg->iq_size, cmd_flags) ||
        load_buf_from_pkg(d, B_STRP, strp_src, strp_src_len, pkg->strp_size, cmd_flags) ||
        load_buf_from_pkg(d, B_CDM, NULL, 0, pkg->cdm_size, cmd_flags) ||
        load_buf_from_pkg(d, B_CDMARR, pkg->cdmarr, pkg->cdmarr_len, pkg->cdmarr_size, cmd_flags) ||
        load_buf_from_pkg(d, B_STREAMS, pkg->streams, pkg->streams_len, pkg->streams_size, cmd_flags) ||
        load_buf_from_pkg(d, B_DMI, pkg->dmi, pkg->dmi_len, pkg->dmi_size, cmd_flags) ||
        load_buf_from_pkg(d, B_CLK, pkg->clk, pkg->clk_len, pkg->clk_len, cmd_flags) ||
        ibuf_alloc(d->crm, d->iommu, d->scratch_size, img_flags, &d->b[B_SCRATCH]) ||
        ibuf_alloc(d->crm, d->iommu, pkg->int_sizes[0], img_flags, &d->b[B_INT0]) ||
        ibuf_alloc(d->crm, d->iommu, pkg->int_sizes[1], img_flags, &d->b[B_INT1]) ||
        ibuf_alloc(d->crm, d->iommu, pkg->int_sizes[2], img_flags, &d->b[B_INT2]) ||
        ibuf_alloc(d->crm, d->iommu, 65536, cmd_flags | CAM_MEM_FLAG_PACKET_BUF_TYPE, &d->b[B_PKT])) {
        rc = -ENOMEM; goto fail;
    }
    if (d->tf.enabled) {
        size_t total_ref_bytes = 0;
        for (unsigned r = 0; r < IPE_TF241_RING_BUFS; r++) {
            for (uint32_t l = 0; l < d->tf.n_levels; l++) {
                if (ibuf_alloc(d->crm, d->iommu, d->tf.ref_sizes[l], img_flags, &d->tf_ref[r][l])) {
                    rc = -ENOMEM; goto fail;
                }
                d->tf.ref_handles[r][l] = d->tf_ref[r][l].h;
                mem_clean(d->crm, d->tf_ref[r][l].h, CAM_MEM_CLEAN_CACHE);
                total_ref_bytes += d->tf_ref[r][l].len;
            }
        }
        rlog("TF241: ping-pong active (%s levels=%u ring=%ux total_ref=%zuB force=%d)",
             pkg->dir, d->tf.n_levels, IPE_TF241_RING_BUFS, total_ref_bytes, d->tf.force_mode);
    }
    { int ids[] = { B_FW, B_IQ, B_STRP, B_CDMARR, B_STREAMS, B_DMI, B_CLK, B_INT0, B_INT1, B_INT2 };
      for (unsigned i = 0; i < sizeof(ids)/sizeof(ids[0]); i++) mem_clean(d->crm, d->b[ids[i]].h, CAM_MEM_CLEAN_CACHE); }
    rc = sync_new(d->syncfd, "y900_ipe_in", &d->in_sync);
    if (!rc) rc = sync_new(d->syncfd, "y900_ipe_out", &d->out_sync);
    if (rc) goto fail;
    return 0;
fail:
    ipe_dev_release(d); return rc ? rc : -EIO;
}

static void vfe_ring_stop(struct ipe_real *r)
{
    struct vfe_ring *g = &r->ring;
    if (g->fd >= 0) {
        if (g->streaming) { enum v4l2_buf_type t = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; xioctl(g->fd, VIDIOC_STREAMOFF, &t); g->streaming = 0; }
        for (int i = 0; i < N_VFE_SLOTS; i++) {
            if (g->slots[i].in.h) {
                struct cam_mem_mgr_release_cmd rb = { .buf_handle = (__s32)g->slots[i].in.h };
                cam_ctrl(r->crm, CAM_REQ_MGR_RELEASE_BUF, &rb, sizeof(rb));
                g->slots[i].in.h = 0;
            }
            if (g->slots[i].in.m) { munmap(g->slots[i].in.m, g->slots[i].in.len); g->slots[i].in.m = NULL; }
            g->slots[i].in.len = 0;
        }
        struct v4l2_requestbuffers rq; memset(&rq, 0, sizeof(rq)); rq.count = 0; rq.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; rq.memory = V4L2_MEMORY_MMAP;
        xioctl(g->fd, VIDIOC_REQBUFS, &rq);
        close(g->fd); g->fd = -1;
    }
    g->n = 0;
}

static int vfe_ring_warmup_discard(struct ipe_real *r, int warm, char *err, size_t elen)
{
    struct vfe_ring *g = &r->ring;
    if (g->fd < 0 || !g->streaming || warm <= 0)
        return 0;
    for (int wi = 0; wi < warm; wi++) {
        struct pollfd p = { .fd = g->fd, .events = POLLIN | POLLERR };
        int pr = poll(&p, 1, 2000);
        if (pr <= 0) {
            rlog("preview warmup %d/%d poll=%d revents=0x%x (continuing)",
                 wi + 1, warm, pr, p.revents);
            break;
        }
        struct v4l2_plane pl;
        struct v4l2_buffer b;
        memset(&pl, 0, sizeof(pl));
        memset(&b, 0, sizeof(b));
        b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        b.memory = V4L2_MEMORY_MMAP;
        b.m.planes = &pl;
        b.length = 1;
        if (xioctl(g->fd, VIDIOC_DQBUF, &b) != 0) {
            rlog("preview warmup %d/%d DQBUF fail: %s (continuing)",
                 wi + 1, warm, strerror(errno));
            break;
        }
        if (xioctl(g->fd, VIDIOC_QBUF, &b) != 0) {
            snprintf(err, elen, "preview warmup %d/%d QBUF fail: %s",
                     wi + 1, warm, strerror(errno));
            return -1;
        }
    }
    return 0;
}

static int vfe_ring_start(struct ipe_real *r, const struct ipe_camera *cam, const struct ipe_pkg *pkg, int vfe_w, int vfe_h, char *err, size_t elen)
{
    struct vfe_ring *g = &r->ring; vfe_ring_stop(r);
    if (!g->video[0] && route_cmd(cam->id, 0, 0, g->video, sizeof(g->video)) != 0) { snprintf(err, elen, "route up %s failed", cam->id); return -1; }
    if (route_cmd(cam->id, vfe_w, vfe_h, NULL, 0) != 0) { snprintf(err, elen, "route fmt %s %dx%d failed", cam->id, vfe_w, vfe_h); return -1; }
    g->fd = open(g->video, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (g->fd < 0) { snprintf(err, elen, "open VFE %s failed", g->video); return -1; }
    struct v4l2_format fmt; memset(&fmt, 0, sizeof(fmt));
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; fmt.fmt.pix_mp.width = (uint32_t)vfe_w;
    fmt.fmt.pix_mp.height = (uint32_t)vfe_h; fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12; fmt.fmt.pix_mp.num_planes = 1;
    if (xioctl(g->fd, VIDIOC_S_FMT, &fmt) != 0) { snprintf(err, elen, "VFE S_FMT failed: %s", strerror(errno)); goto fail; }
    g->vfe_w = (int)fmt.fmt.pix_mp.width; g->vfe_h = (int)fmt.fmt.pix_mp.height; g->bpl = (int)fmt.fmt.pix_mp.plane_fmt[0].bytesperline;
    if (g->bpl != pkg->width) {
        snprintf(err, elen, "VFE S_FMT readback bpl=%d != preview HWL stride %d (fmt %dx%d, active %dx%d)",
                 g->bpl, pkg->width, g->vfe_w, g->vfe_h, vfe_w, vfe_h);
        goto fail;
    }
    if (g->vfe_h != pkg->height || g->vfe_w > pkg->width) {
        snprintf(err, elen, "VFE S_FMT readback %dx%d incompatible with preview HWL %dx%d (active %dx%d)",
                 g->vfe_w, g->vfe_h, pkg->width, pkg->height, vfe_w, vfe_h);
        goto fail;
    }
    struct v4l2_requestbuffers rq; memset(&rq, 0, sizeof(rq)); rq.count = N_VFE_SLOTS; rq.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; rq.memory = V4L2_MEMORY_MMAP;
    if (xioctl(g->fd, VIDIOC_REQBUFS, &rq) != 0 || rq.count < 1 || rq.count > N_VFE_SLOTS) { snprintf(err, elen, "VFE REQBUFS failed"); goto fail; }
    for (unsigned i = 0; i < rq.count; i++) {
        struct v4l2_buffer b; struct v4l2_plane pl; memset(&pl, 0, sizeof(pl)); memset(&b, 0, sizeof(b));
        b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; b.memory = V4L2_MEMORY_MMAP; b.index = i; b.m.planes = &pl; b.length = 1;
        if (xioctl(g->fd, VIDIOC_QUERYBUF, &b) != 0) { snprintf(err, elen, "VFE QUERYBUF %u failed", i); goto fail; }
        struct v4l2_exportbuffer ex; memset(&ex, 0, sizeof(ex)); ex.type = b.type; ex.index = i; ex.flags = O_CLOEXEC;
        if (xioctl(g->fd, VIDIOC_EXPBUF, &ex) != 0) { snprintf(err, elen, "VFE EXPBUF %u failed", i); goto fail; }
        struct cam_mem_mgr_map_cmd_v2 map; memset(&map, 0, sizeof(map)); map.fd = ex.fd; map.flags = CAM_MEM_FLAG_HW_READ_WRITE;
        map.mmu_hdls[0] = r->iommu; map.num_hdl = 1; strncpy(map.buf_name, "y900_vfe_in", sizeof(map.buf_name) - 1);
        int rc = cam_ctrl(r->crm, CAM_REQ_MGR_MAP_BUF_V2, &map, sizeof(map));
        close(ex.fd);
        if (rc) { snprintf(err, elen, "VFE MAP_BUF_V2 %u rc=%d", i, rc); goto fail; }
        void *m = mmap(NULL, pl.length, PROT_READ | PROT_WRITE, MAP_SHARED, g->fd, pl.m.mem_offset);
        if (m == MAP_FAILED) { struct cam_mem_mgr_release_cmd rb = { .buf_handle = (__s32)map.out.buf_handle }; cam_ctrl(r->crm, CAM_REQ_MGR_RELEASE_BUF, &rb, sizeof(rb)); snprintf(err, elen, "VFE mmap %u failed", i); goto fail; }
        g->slots[i].in.h = map.out.buf_handle; g->slots[i].in.len = pl.length; g->slots[i].in.m = m; g->slots[i].idx = i;
        memset(&pl, 0, sizeof(pl)); memset(&b, 0, sizeof(b)); b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; b.memory = V4L2_MEMORY_MMAP; b.index = i; b.m.planes = &pl; b.length = 1;
        if (xioctl(g->fd, VIDIOC_QBUF, &b) != 0) { snprintf(err, elen, "VFE QBUF %u failed", i); goto fail; }
    }
    g->n = (int)rq.count;
    if (r->vfe_subdev_fd >= 0)
        y900_ipe_a3_pre_streamon(r->vfe_subdev_fd);
    enum v4l2_buf_type t = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (xioctl(g->fd, VIDIOC_STREAMON, &t) != 0) { snprintf(err, elen, "VFE STREAMON failed: %s", strerror(errno)); goto fail; }
    g->streaming = 1;
    if (g->n >= 2 && vfe_ring_warmup_discard(r, 2, err, elen) != 0)
        goto fail;
    return 0;
fail:
    vfe_ring_stop(r); return -1;
}

static int vfe_dequeue(struct ipe_real *r, struct ipe_vfe_frame *f, int timeout_ms)
{
    struct vfe_ring *g = &r->ring; if (g->fd < 0) return -1;
    struct pollfd p = { .fd = g->fd, .events = POLLIN | POLLERR };
    int pr = poll(&p, 1, timeout_ms); if (pr <= 0) return -1;
    struct v4l2_plane pl; struct v4l2_buffer b; memset(&pl, 0, sizeof(pl)); memset(&b, 0, sizeof(b));
    b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; b.memory = V4L2_MEMORY_MMAP; b.m.planes = &pl; b.length = 1;
    if (xioctl(g->fd, VIDIOC_DQBUF, &b) != 0) return -1;
    unsigned idx = b.index; if (idx >= (unsigned)g->n) return -1;
    memset(f, 0, sizeof(*f)); f->slot = (int)idx; f->map = g->slots[idx].in.m; f->len = g->slots[idx].in.len;
    f->width = g->vfe_w; f->height = g->vfe_h; f->pitch = g->bpl; f->dmabuf_fd = -1;
    return 0;
}
static int vfe_requeue(struct ipe_real *r, int slot)
{
    struct vfe_ring *g = &r->ring; if (g->fd < 0 || slot < 0 || slot >= g->n) return -1;
    struct v4l2_plane pl; struct v4l2_buffer b; memset(&pl, 0, sizeof(pl)); memset(&b, 0, sizeof(b));
    b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; b.memory = V4L2_MEMORY_MMAP; b.index = (uint32_t)slot; b.m.planes = &pl; b.length = 1;
    return xioctl(g->fd, VIDIOC_QBUF, &b) == 0 ? 0 : -errno;
}

static uint32_t patch_handle(struct ipe_dev *d, int id, uint32_t in_h,
                             const struct ibuf *out, const struct ibuf *outuv)
{
    switch (id) {
    case B_IN: return in_h;
    case B_OUT: return out ? out->h : 0;
    case B_OUTUV: return outuv ? outuv->h : 0;
    default: return (id >= 0 && id < B_COUNT) ? d->b[id].h : 0;
    }
}
static int run_frame(struct ipe_dev *d, const struct ipe_pkg *pkg, uint32_t in_h,
                     const struct ibuf *out, const struct ibuf *outuv,
                     const struct ipe_iq_3a_state *a3_state,
                     char *err, size_t elen)
{
    if (!out || !out->h || !outuv || !outuv->h) { snprintf(err, elen, "missing IPE output buffer"); return -1; }
    /* CAMERA_ICP.elf relocates B_STRP/B_FW in place and writes B_CDM on the
     * first frame (init_structs/getBasePtr).  The persistent provider reuses
     * these buffers for every preview frame; without restoring the pristine
     * package blobs the second frame repeats relocation on already-relocated
     * copies and faults (SMMU iova=0x01e40467, CAMNOC SLAVE IRQ, ICP
     * watchdog). */
    const uint8_t *strp_src = d->dyn_strp ? d->dyn_strp : pkg->strp;
    size_t strp_src_len = d->dyn_strp ? d->dyn_strp_len : pkg->strp_len;
    if (pkg->fw_len > d->b[B_FW].len || pkg->iq_len > d->b[B_IQ].len ||
        strp_src_len > d->b[B_STRP].len ||
        pkg->cdmarr_len > d->b[B_CDMARR].len ||
        pkg->streams_len > d->b[B_STREAMS].len ||
        pkg->dmi_len > d->b[B_DMI].len ||
        pkg->clk_len > d->b[B_CLK].len) {
        snprintf(err, elen, "IPE package blob exceeds buffer");
        return -ENOSPC;
    }
    memset(d->b[B_FW].m, 0, d->b[B_FW].len);
    memcpy(d->b[B_FW].m, pkg->fw, pkg->fw_len);
    memset(d->b[B_IQ].m, 0, d->b[B_IQ].len);
    memcpy(d->b[B_IQ].m, pkg->iq, pkg->iq_len);
    memset(d->b[B_STRP].m, 0, d->b[B_STRP].len);
    memcpy(d->b[B_STRP].m, strp_src, strp_src_len);
    memset(d->b[B_CDM].m, 0, d->b[B_CDM].len);
    memset(d->b[B_CDMARR].m, 0, d->b[B_CDMARR].len);
    memcpy(d->b[B_CDMARR].m, pkg->cdmarr, pkg->cdmarr_len);
    memset(d->b[B_STREAMS].m, 0, d->b[B_STREAMS].len);
    memcpy(d->b[B_STREAMS].m, pkg->streams, pkg->streams_len);
    memset(d->b[B_CLK].m, 0, d->b[B_CLK].len);
    memcpy(d->b[B_CLK].m, pkg->clk, pkg->clk_len);

    int dyn_iq = env_dyn_iq_enabled() && !d->force_dyn_iq_off;
    int dmi_need_clean = 0;
    if (dyn_iq && d->iq_idx_ok) {
        /* Restore B_DMI from pristine pkg->dmi before applying dynamic Gamma152/LTM203. */
        memcpy(d->b[B_DMI].m, pkg->dmi, pkg->dmi_len);
        if (d->b[B_DMI].len > pkg->dmi_len)
            memset(d->b[B_DMI].m + pkg->dmi_len, 0, d->b[B_DMI].len - pkg->dmi_len);
        struct ipe_iq_dyn_params dyn;
        ipe_iq_compute_params(a3_state, &dyn);
        int dmi_mutated = 0;
        int irc = ipe_iq_apply_dynamic(&d->iq_idx,
                                       d->b[B_STREAMS].m, pkg->streams,
                                       d->b[B_DMI].m, pkg->dmi,
                                       &dyn, &dmi_mutated);
        if (irc != 0) {
            snprintf(err, elen, "dyn_iq apply failed rc=%d", irc);
            return irc;
        }
        int anr_on = ipe_anr142_enabled();
        if (anr_on && a3_state && a3_state->sensor_id) {
            int anr_dmi_mut = 0;
            irc = ipe_anr142_apply(&d->iq_idx,
                                   d->b[B_STREAMS].m, pkg->streams,
                                   d->b[B_DMI].m, pkg->dmi,
                                   a3_state->sensor_id, a3_state->gain_x,
                                   a3_state->is_still, &anr_dmi_mut);
            if (irc != 0) {
                snprintf(err, elen, "dyn_anr142 apply failed rc=%d", irc);
                return irc;
            }
            if (anr_dmi_mut)
                dmi_mutated = 1;
        }
        if (!d->iq_verified || env_verify_iq()) {
            int vrc = ipe_iq_verify_framing(&d->iq_idx, d->b[B_STREAMS].m,
                                            pkg->streams, d->b[B_DMI].m);
            if (!vrc && anr_on && a3_state && a3_state->sensor_id)
                vrc = ipe_anr142_verify(&d->iq_idx, d->b[B_STREAMS].m, pkg->streams);
            if (vrc != 0) {
                snprintf(err, elen, "dyn_iq framing verification failed rc=%d", vrc);
                return vrc;
            }
            d->iq_verified = 1;
        }
        dmi_need_clean = (dmi_mutated || d->dmi_dirty) ? 1 : 0;
        d->dmi_dirty = dmi_mutated;
    } else if (d->dmi_dirty) {
        memcpy(d->b[B_DMI].m, pkg->dmi, pkg->dmi_len);
        if (d->b[B_DMI].len > pkg->dmi_len)
            memset(d->b[B_DMI].m + pkg->dmi_len, 0, d->b[B_DMI].len - pkg->dmi_len);
        dmi_need_clean = 1;
        d->dmi_dirty = 0;
    }

    struct ipe_tf241_patch tf_patches[IPE_TF241_MAX_PATCHES];
    size_t n_tf_patches = 0;
    if (d->tf.enabled) {
        float gx = (a3_state && a3_state->gain_x > 0.0f) ? a3_state->gain_x : 1.0f;
        int trc = ipe_tf241_prepare_frame(&d->tf, pkg,
                                          d->iq_idx_ok ? &d->iq_idx : NULL,
                                          gx,
                                          d->b[B_FW].m, pkg->fw_len,
                                          d->b[B_IQ].m, pkg->iq_len,
                                          d->b[B_CDMARR].m, pkg->cdmarr_len,
                                          d->b[B_STREAMS].m,
                                          tf_patches, IPE_TF241_MAX_PATCHES,
                                          &n_tf_patches);
        if (trc != 0) {
            snprintf(err, elen, "TF241 prepare failed rc=%d", trc);
            ipe_tf241_reset(&d->tf);
            return trc;
        }
    }

    size_t payload_off = offsetof(struct cam_packet, payload);
    size_t cmdbuf_off = 0;
    size_t io_off = (2 * sizeof(struct cam_cmd_buf_desc) + 7) & ~(size_t)7;
    size_t patch_off = (io_off + 2 * sizeof(struct cam_buf_io_cfg) + 7) & ~(size_t)7;
    size_t max_total = payload_off + patch_off +
                       ((size_t)pkg->npatches + n_tf_patches) * sizeof(struct cam_patch_desc);
    if (max_total > d->b[B_PKT].len) { snprintf(err, elen, "packet too big %zu", max_total); return -ENOMEM; }
    struct cam_packet *p = (struct cam_packet *)d->b[B_PKT].m;
    memset(p, 0, d->b[B_PKT].len);
    p->header.op_code = CAM_ICP_OPCODE_IPE_UPDATE;
    d->req_id++;
    if (!d->req_id) d->req_id = 1;
    p->header.request_id = d->req_id;
    p->cmd_buf_offset = (uint32_t)cmdbuf_off; p->num_cmd_buf = 2;
    p->io_configs_offset = (uint32_t)io_off; p->num_io_configs = 2;
    p->patch_offset = (uint32_t)patch_off;
    p->kmd_cmd_buf_index = 0; p->kmd_cmd_buf_offset = 0;
    uint8_t *plp = (uint8_t *)p->payload;
    struct cam_cmd_buf_desc *cd = (struct cam_cmd_buf_desc *)(plp + cmdbuf_off);
    cd[0].mem_handle = (int32_t)d->b[B_FW].h; cd[0].offset = 0; cd[0].size = (uint32_t)pkg->fw_len; cd[0].length = (uint32_t)pkg->fw_len;
    cd[0].type = CAM_CMD_BUF_FW; cd[0].meta_data = 0;
    cd[1].mem_handle = (int32_t)d->b[B_CLK].h; cd[1].offset = 0; cd[1].size = (uint32_t)pkg->clk_len; cd[1].length = (uint32_t)pkg->clk_len;
    cd[1].type = CAM_CMD_BUF_GENERIC; cd[1].meta_data = CAM_ICP_CMD_META_GENERIC_BLOB;
    struct cam_buf_io_cfg *io = (struct cam_buf_io_cfg *)(plp + io_off);
    io[0].mem_handle[0] = (int32_t)in_h; io[0].offsets[0] = 0;
    io[0].planes[0].width = (uint32_t)pkg->width; io[0].planes[0].height = (uint32_t)pkg->height; io[0].planes[0].plane_stride = (uint32_t)pkg->width;
    io[0].planes[1].width = (uint32_t)pkg->width / 2; io[0].planes[1].height = (uint32_t)pkg->height / 2; io[0].planes[1].plane_stride = (uint32_t)pkg->width;
    io[0].format = CAM_FORMAT_NV12; io[0].resource_type = CAM_ICP_IPE_INPUT_IMAGE_FULL; io[0].direction = CAM_BUF_INPUT;
    io[1].mem_handle[0] = (int32_t)out->h; io[1].offsets[0] = 0;
    io[1].planes[0].width = (uint32_t)pkg->width; io[1].planes[0].height = (uint32_t)pkg->height; io[1].planes[0].plane_stride = (uint32_t)pkg->width;
    io[1].planes[1].width = (uint32_t)pkg->width / 2; io[1].planes[1].height = (uint32_t)pkg->height / 2; io[1].planes[1].plane_stride = (uint32_t)pkg->width;
    io[1].format = CAM_FORMAT_NV12; io[1].resource_type = CAM_ICP_IPE_OUTPUT_IMAGE_DISPLAY; io[1].direction = CAM_BUF_OUTPUT;
    struct cam_patch_desc *pd = (struct cam_patch_desc *)(plp + patch_off);
    size_t np = 0;
    for (int i = 0; i < pkg->npatches; i++) {
        memset(&pd[np], 0, sizeof(pd[np]));
        pd[np].dst_buf_hdl = (int32_t)patch_handle(d, pkg->patches[i].dst, in_h, out, outuv);
        pd[np].dst_offset = pkg->patches[i].dst_off;
        pd[np].src_buf_hdl = (int32_t)patch_handle(d, pkg->patches[i].src, in_h, out, outuv);
        pd[np].src_offset = pkg->patches[i].src_off;
        np++;
    }
    for (size_t i = 0; i < n_tf_patches; i++) {
        int replaced = 0;
        for (size_t j = 0; j < np; j++) {
            if (pd[j].dst_buf_hdl == (int32_t)d->b[B_FW].h &&
                pd[j].dst_offset == tf_patches[i].fw_off) {
                pd[j].src_buf_hdl = (int32_t)tf_patches[i].src_handle;
                pd[j].src_offset = tf_patches[i].src_off;
                replaced = 1;
                break;
            }
        }
        if (!replaced) {
            memset(&pd[np], 0, sizeof(pd[np]));
            pd[np].dst_buf_hdl = (int32_t)d->b[B_FW].h;
            pd[np].dst_offset = tf_patches[i].fw_off;
            pd[np].src_buf_hdl = (int32_t)tf_patches[i].src_handle;
            pd[np].src_offset = tf_patches[i].src_off;
            np++;
        }
    }
    p->num_patches = (uint32_t)np;
    p->header.size = (uint32_t)(payload_off + patch_off + np * sizeof(struct cam_patch_desc));
    if (d->frame_sync_pending) {
        snprintf(err, elen, "previous frame sync pending cleanup");
        return -EBUSY;
    }
    uint32_t in_sync = 0, out_sync = 0;
    int rc = sync_new(d->syncfd, "y900_ipe_in", &in_sync);
    if (!rc) rc = sync_new(d->syncfd, "y900_ipe_out", &out_sync);
    if (rc) {
        if (in_sync) sync_del(d->syncfd, in_sync);
        if (out_sync) sync_del(d->syncfd, out_sync);
        snprintf(err, elen, "sync_new rc=%d", rc);
        return rc ? rc : -EIO;
    }
    /* Keep the per-frame fences alive until the device is released if
     * anything after CONFIG_DEV fails; firmware may still signal them. */
    d->frame_in_sync = in_sync;
    d->frame_out_sync = out_sync;
    io[0].fence = in_sync; io[1].fence = out_sync;
    mem_clean(d->crm, d->b[B_FW].h, CAM_MEM_CLEAN_CACHE);
    mem_clean(d->crm, d->b[B_IQ].h, CAM_MEM_CLEAN_CACHE);
    mem_clean(d->crm, d->b[B_STRP].h, CAM_MEM_CLEAN_CACHE);
    mem_clean(d->crm, d->b[B_CDM].h, CAM_MEM_CLEAN_CACHE);
    mem_clean(d->crm, d->b[B_CDMARR].h, CAM_MEM_CLEAN_CACHE);
    mem_clean(d->crm, d->b[B_STREAMS].h, CAM_MEM_CLEAN_CACHE);
    if (dmi_need_clean)
        mem_clean(d->crm, d->b[B_DMI].h, CAM_MEM_CLEAN_CACHE);
    mem_clean(d->crm, d->b[B_CLK].h, CAM_MEM_CLEAN_CACHE);
    mem_clean(d->crm, d->b[B_PKT].h, CAM_MEM_CLEAN_CACHE);
    struct cam_config_dev_cmd cc; memset(&cc, 0, sizeof(cc));
    cc.session_handle = d->session; cc.dev_handle = d->dev_handle; cc.offset = 0; cc.packet_handle = d->b[B_PKT].h;
    rc = cam_ctrl(d->icp, CAM_CONFIG_DEV, &cc, sizeof(cc));
    if (rc) { snprintf(err, elen, "CONFIG_DEV rc=%d", rc); d->frame_sync_pending = 1; ipe_tf241_reset(&d->tf); return rc; }
    mem_clean(d->crm, d->b[B_FW].h, CAM_MEM_CLEAN_CACHE);
    mem_clean(d->crm, d->b[B_CDMARR].h, CAM_MEM_CLEAN_CACHE);
    mem_clean(d->crm, d->b[B_STREAMS].h, CAM_MEM_CLEAN_CACHE);
    mem_clean(d->crm, d->b[B_CLK].h, CAM_MEM_CLEAN_CACHE);
    struct cam_sync_signal sig = { .sync_obj = in_sync, .sync_state = CAM_SYNC_STATE_SIGNALED_SUCCESS };
    rc = sync_cmd(d->syncfd, CAM_SYNC_SIGNAL, &sig, sizeof(sig), NULL);
    if (rc) { snprintf(err, elen, "SYNC_SIGNAL rc=%d", rc); d->frame_sync_pending = 1; ipe_tf241_reset(&d->tf); return rc; }
    struct cam_sync_wait w = { .sync_obj = out_sync, .timeout_ms = 5000 }; uint32_t wres = 0;
    int wrc = sync_cmd(d->syncfd, CAM_SYNC_WAIT, &w, sizeof(w), &wres);
    if (wrc || wres) {
        snprintf(err, elen, "SYNC_WAIT rc=%d result=%u", wrc, wres);
        d->frame_sync_pending = 1;
        ipe_tf241_reset(&d->tf);
        return wrc ? wrc : -EIO;
    }
    mem_clean(d->crm, out->h, CAM_MEM_CLEAN_INV_CACHE);
    mem_clean(d->crm, outuv->h, CAM_MEM_CLEAN_INV_CACHE);
    /* Fully completed frame: fences are safe to destroy now. */
    sync_del(d->syncfd, in_sync); sync_del(d->syncfd, out_sync);
    d->frame_in_sync = d->frame_out_sync = 0;
    if (d->tf.enabled)
        ipe_tf241_advance(&d->tf);
    return 0;
}

static void vfe_reqbufs_zero(int fd)
{
    struct v4l2_requestbuffers rq; memset(&rq, 0, sizeof(rq));
    rq.count = 0; rq.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; rq.memory = V4L2_MEMORY_MMAP;
    xioctl(fd, VIDIOC_REQBUFS, &rq);
}

static int capture_vfe_one(struct ipe_real *r, int vfe_w, int vfe_h, int pkg_w, int pkg_h,
                           const struct ipe_a3_telemetry *cap_tel, int exp_swapped,
                           struct ibuf *in, char *err, size_t elen)
{
    memset(in, 0, sizeof(*in)); in->fd = -1;
    int streaming = 0;
    char video[PATH_MAX];
    snprintf(video, sizeof(video), "%s", r->ring.video);
    /* Preview stop can leave the media route down or its VFE PIX source pad
     * at preview geometry.  Re-apply the route explicitly before switching to
     * full-res, and give the sensor/CSID/VFE pipeline time to settle. */
    if (route_cmd(r->cam->id, 0, 0, video, sizeof(video)) != 0) {
        snprintf(err, elen, "still route up failed"); return -1;
    }
    if (!video[0]) snprintf(video, sizeof(video), "%s", r->ring.video);
    if (route_cmd(r->cam->id, vfe_w, vfe_h, NULL, 0) != 0) {
        snprintf(err, elen, "still route fmt failed"); return -1;
    }
    usleep(50000);
    int fd = open(video, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { snprintf(err, elen, "still open VFE %s failed", video); return -1; }
    struct v4l2_format fmt; memset(&fmt, 0, sizeof(fmt)); fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    fmt.fmt.pix_mp.width = (uint32_t)vfe_w; fmt.fmt.pix_mp.height = (uint32_t)vfe_h; fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12; fmt.fmt.pix_mp.num_planes = 1;
    if (xioctl(fd, VIDIOC_S_FMT, &fmt) != 0) {
        snprintf(err, elen, "still VFE S_FMT failed: %s", strerror(errno)); close(fd); return -1;
    }
    if ((int)fmt.fmt.pix_mp.plane_fmt[0].bytesperline != pkg_w || (int)fmt.fmt.pix_mp.height != pkg_h) {
        snprintf(err, elen, "still VFE S_FMT mismatch %ux%u bpl=%u (expected %dx%d)",
                 fmt.fmt.pix_mp.width, fmt.fmt.pix_mp.height,
                 fmt.fmt.pix_mp.plane_fmt[0].bytesperline, pkg_w, pkg_h);
        close(fd); return -1;
    }
    /* Match the validated camtest path: queue N_VFE_SLOTS buffers, not one. */
    struct v4l2_requestbuffers rq; memset(&rq, 0, sizeof(rq)); rq.count = N_VFE_SLOTS;
    rq.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; rq.memory = V4L2_MEMORY_MMAP;
    if (xioctl(fd, VIDIOC_REQBUFS, &rq) != 0) {
        snprintf(err, elen, "still REQBUFS fail: %s", strerror(errno)); close(fd); return -1;
    }
    if (rq.count < 1 || rq.count > N_VFE_SLOTS) {
        snprintf(err, elen, "still REQBUFS count=%u", rq.count); vfe_reqbufs_zero(fd); close(fd); return -1;
    }
    unsigned nbuf = rq.count, queued = 0;
    for (unsigned i = 0; i < nbuf; i++) {
        struct v4l2_buffer b; struct v4l2_plane pl; memset(&pl, 0, sizeof(pl)); memset(&b, 0, sizeof(b));
        b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; b.memory = V4L2_MEMORY_MMAP; b.index = i; b.m.planes = &pl; b.length = 1;
        if (xioctl(fd, VIDIOC_QUERYBUF, &b) != 0) {
            snprintf(err, elen, "still QUERYBUF %u fail: %s", i, strerror(errno)); goto ret_reqbufs;
        }
        if (xioctl(fd, VIDIOC_QBUF, &b) != 0) {
            snprintf(err, elen, "still QBUF %u fail: %s", i, strerror(errno)); goto ret_reqbufs;
        }
        queued++;
    }
    enum v4l2_buf_type t = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (xioctl(fd, VIDIOC_STREAMON, &t) != 0) {
        snprintf(err, elen, "still STREAMON fail: %s", strerror(errno)); goto ret_reqbufs;
    }
    streaming = 1;
    /* 0.3.0: camss_vfe_start() resets FD defaults on STREAMON; re-apply live
     * (or still-swapped) 3A/IQ and discard 2 warmup frames so CC131/GLUT160/LSC502
     * and any swapped sensor exposure/gain latch cleanly. */
    if (r->vfe_subdev_fd >= 0 && cap_tel && cap_tel->calib_active)
        y900_ipe_a3_apply_telemetry(cap_tel, r->vfe_subdev_fd);
    int warm = (nbuf >= 2 && ((cap_tel && cap_tel->calib_active) || exp_swapped > 0)) ? 2 : 0;
    struct v4l2_buffer b; struct v4l2_plane pl;
    for (int wi = 0; wi <= warm; wi++) {
        struct pollfd pfd = { .fd = fd, .events = POLLIN | POLLERR };
        int pr = poll(&pfd, 1, 5000);
        if (pr <= 0) {
            struct v4l2_format gfmt; memset(&gfmt, 0, sizeof(gfmt)); gfmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
            int grc = xioctl(fd, VIDIOC_G_FMT, &gfmt);
            rlog("still VFE timeout: cam=%s video=%s route=%dx%d pkg=%dx%d req=%u queued=%u warm=%d "
                 "fmt=%ux%u bpl=%u size=%u gfmt_rc=%d poll=%d revents=0x%x",
                 r->cam->id, video, vfe_w, vfe_h, pkg_w, pkg_h, nbuf, queued, warm,
                 gfmt.fmt.pix_mp.width, gfmt.fmt.pix_mp.height,
                 gfmt.fmt.pix_mp.plane_fmt[0].bytesperline,
                 gfmt.fmt.pix_mp.plane_fmt[0].sizeimage, grc, pr, pfd.revents);
            snprintf(err, elen, "still VFE timeout (cam=%s video=%s route=%dx%d req=%u queued=%u warm=%d "
                     "fmt=%ux%u bpl=%u poll=%d revents=0x%x)",
                     r->cam->id, video, vfe_w, vfe_h, nbuf, queued, warm,
                     gfmt.fmt.pix_mp.width, gfmt.fmt.pix_mp.height,
                     gfmt.fmt.pix_mp.plane_fmt[0].bytesperline, pr, pfd.revents);
            goto ret_stream;
        }
        memset(&pl, 0, sizeof(pl)); memset(&b, 0, sizeof(b));
        b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; b.memory = V4L2_MEMORY_MMAP; b.m.planes = &pl; b.length = 1;
        if (xioctl(fd, VIDIOC_DQBUF, &b) != 0) {
            snprintf(err, elen, "still DQBUF fail: %s", strerror(errno)); goto ret_stream;
        }
        if (wi < warm) {
            if (xioctl(fd, VIDIOC_QBUF, &b) != 0) {
                snprintf(err, elen, "still warm QBUF fail: %s", strerror(errno)); goto ret_stream;
            }
        }
    }
    /* Query mem_offset/length of the dequeued frame for mmap. */
    { struct v4l2_buffer qb; struct v4l2_plane qpl; memset(&qpl, 0, sizeof(qpl)); memset(&qb, 0, sizeof(qb));
      qb.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; qb.memory = V4L2_MEMORY_MMAP; qb.index = b.index; qb.m.planes = &qpl; qb.length = 1;
      if (xioctl(fd, VIDIOC_QUERYBUF, &qb) != 0) {
          snprintf(err, elen, "still QUERYBUF fail: %s", strerror(errno)); goto ret_stream;
      }
      pl = qpl; }
    rlog("still VFE DQBUF idx=%u bytes=%u queued=%u warm=%d", b.index, pl.bytesused, queued, warm);
    struct v4l2_exportbuffer ex; memset(&ex, 0, sizeof(ex)); ex.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; ex.index = b.index; ex.flags = O_CLOEXEC;
    if (xioctl(fd, VIDIOC_EXPBUF, &ex) != 0) {
        snprintf(err, elen, "still EXPBUF fail: %s", strerror(errno)); goto ret_stream;
    }
    struct cam_mem_mgr_map_cmd_v2 map; memset(&map, 0, sizeof(map)); map.fd = ex.fd; map.flags = CAM_MEM_FLAG_HW_READ_WRITE;
    map.mmu_hdls[0] = r->prev_dev.iommu; map.num_hdl = 1; strncpy(map.buf_name, "y900_ipe_still_in", sizeof(map.buf_name) - 1);
    int rc = cam_ctrl(r->prev_dev.crm, CAM_REQ_MGR_MAP_BUF_V2, &map, sizeof(map)); close(ex.fd);
    if (rc) { snprintf(err, elen, "still MAP_BUF_V2 rc=%d", rc); goto ret_stream; }
    void *m = mmap(NULL, pl.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, pl.m.mem_offset);
    if (m == MAP_FAILED) {
        struct cam_mem_mgr_release_cmd rb = { .buf_handle = (__s32)map.out.buf_handle };
        cam_ctrl(r->prev_dev.crm, CAM_REQ_MGR_RELEASE_BUF, &rb, sizeof(rb));
        snprintf(err, elen, "still mmap fail"); goto ret_stream;
    }
    in->h = map.out.buf_handle;
    { enum v4l2_buf_type off = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; xioctl(fd, VIDIOC_STREAMOFF, &off); }
    /* Drop the user VMA before REQBUFS(0) so vb2 can release the queue; the
     * ICP SMMU mapping (in->h) keeps the dma-buf alive for run_frame(). */
    munmap(m, pl.length); in->m = NULL; in->len = 0;
    vfe_reqbufs_zero(fd);
    close(fd); return 0;
ret_stream:
    if (streaming) { enum v4l2_buf_type off = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; xioctl(fd, VIDIOC_STREAMOFF, &off); }
ret_reqbufs:
    vfe_reqbufs_zero(fd);
    close(fd); return -1;
}

static int clamp_af_max(int hw_min, int hw_max)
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

static void real_close(void *ctx);
static int real_open(void *ctx, const struct ipe_camera *cam, const struct ipe_pkg *preview,
                     const char *still_dir, void **out, char *err, size_t elen)
{
    (void)ctx;
    struct ipe_real *r = calloc(1, sizeof(*r)); if (!r) return -1;
    r->prev_dev.crm = r->prev_dev.icp = r->prev_dev.syncfd = -1;
    r->still_dev.crm = r->still_dev.icp = r->still_dev.syncfd = -1;
    r->cam = cam; r->prev = (struct ipe_pkg *)preview; r->out_sel = 0;
    r->ring.fd = -1; r->sensor_fd = r->vfe_subdev_fd = r->lens_fd = -1;
    snprintf(r->still_dir, sizeof(r->still_dir), "%s", still_dir ? still_dir : "");
    if (still_dir && *still_dir) {
        if (ipe_pkg_load(still_dir, &r->still_pkg, err, elen) == 0) r->have_still = 1;
        else rlog("still package unavailable: %s", err && *err ? err : still_dir);
    }
    int crm = -1, icp = -1; uint32_t sess = 0, iommu = 0;
    int syncfd = ipe_open_common(r, &crm, &icp, &sess, &iommu);
    if (syncfd < 0) { snprintf(err, elen, "open cam devices failed: %s", strerror(errno)); free(r); return -1; }
    r->crm = crm; r->iommu = iommu;
    r->prev_dev.crm = crm; r->prev_dev.icp = icp; r->prev_dev.syncfd = syncfd;
    r->prev_dev.session = sess; r->prev_dev.iommu = iommu;
    int rc = ipe_dev_acquire(&r->prev_dev, r->prev, 1);
    if (rc) { snprintf(err, elen, "acquire preview IPE dev rc=%d", rc); goto fail; }
    for (int i = 0; i < N_OUT_SLOTS; i++) {
        if (ibuf_alloc(crm, iommu, (size_t)preview->img_size, IMG_FLAGS, &r->out[i]) ||
            ibuf_alloc(crm, iommu, (size_t)preview->img_size / B_UV_DIV, IMG_FLAGS, &r->outuv[i])) {
            snprintf(err, elen, "alloc preview output failed"); rc = -ENOMEM; goto fail;
        }
    }
    if (r->have_still) {
        r->still_dev.crm = crm; r->still_dev.icp = icp; r->still_dev.syncfd = syncfd;
        r->still_dev.session = sess; r->still_dev.iommu = iommu;
        rc = ipe_dev_acquire(&r->still_dev, r->still_pkg, 0);
        if (rc) { snprintf(err, elen, "acquire still IPE dev rc=%d", rc); goto fail; }
        if (ibuf_alloc(crm, iommu, (size_t)r->still_pkg->img_size, IMG_FLAGS, &r->s_out) ||
            ibuf_alloc(crm, iommu, (size_t)r->still_pkg->img_size / B_UV_DIV, IMG_FLAGS, &r->s_outuv)) {
            snprintf(err, elen, "alloc still output failed"); rc = -ENOMEM; goto fail;
        }
    }
    char vfe_name[128]; snprintf(vfe_name, sizeof(vfe_name), "%s", cam_vfe_name(cam->id) ? cam_vfe_name(cam->id) : "");
    if (vfe_name[0]) {
        char p[PATH_MAX] = "";
        if (!find_v4l(vfe_name, p, sizeof(p))) r->vfe_subdev_fd = open(p, O_RDWR | O_CLOEXEC);
    }
    { char p[PATH_MAX] = ""; if (!find_v4l_prefix(cam->id, p, sizeof(p))) r->sensor_fd = open(p, O_RDWR | O_CLOEXEC); }
    if (!strcmp(cam->id, "ov13b10")) {
        char p[PATH_MAX] = "";
        if (!find_v4l_prefix("gt9772b", p, sizeof(p))) r->lens_fd = open(p, O_RDWR | O_CLOEXEC);
    }
    y900_ipe_a3_select(cam->id);
    if (r->lens_fd >= 0) {
        struct v4l2_queryctrl q; memset(&q, 0, sizeof(q)); q.id = V4L2_CID_FOCUS_ABSOLUTE;
        if (xioctl(r->lens_fd, VIDIOC_QUERYCTRL, &q) == 0 && !(q.flags & V4L2_CTRL_FLAG_DISABLED) && q.maximum > q.minimum) {
            r->focus_min = q.minimum;
            r->focus_max = clamp_af_max(q.minimum, q.maximum);
            if (r->focus_max <= r->focus_min) r->focus_min = r->focus_max = 0;
            if (env_flag_on("Y900_IPE_EEPROM", 1) && r->focus_max > r->focus_min) {
                int eep_inf = 0, eep_macro = 0;
                if (y900_ipe_a3_focus_seed(cam->id, r->focus_min, r->focus_max,
                                           &eep_inf, &eep_macro) == 0) {
                    rlog("eeprom af seed: cam=%s inf=%d macro=%d (range %d..%d)",
                         cam->id, eep_inf, eep_macro, r->focus_min, r->focus_max);
                }
            }
        }
    }
    if (route_cmd(cam->id, 0, 0, r->ring.video, sizeof(r->ring.video)) != 0) {
        snprintf(err, elen, "route up %s failed", cam->id); rc = -ENODEV; goto fail;
    }
    *out = r;
    return 0;
fail:
    real_close(r); return rc ? rc : -1;
}

static void real_close(void *ctx)
{
    struct ipe_real *r = ctx; if (!r) return;
    vfe_ring_stop(r);
    route_cmd(NULL, 0, 0, NULL, 0);
    if (r->still_dev.dev_handle || r->still_dev.cfg.h) ipe_dev_release(&r->still_dev);
    if (r->prev_dev.dev_handle || r->prev_dev.cfg.h) ipe_dev_release(&r->prev_dev);
    int crm = r->prev_dev.crm;
    for (int i = 0; i < N_OUT_SLOTS; i++) { ibuf_free(crm, &r->out[i]); ibuf_free(crm, &r->outuv[i]); }
    ibuf_free(crm, &r->s_out); ibuf_free(crm, &r->s_outuv);
    if (r->sensor_fd >= 0) close(r->sensor_fd);
    if (r->lens_fd >= 0) close(r->lens_fd);
    if (r->vfe_subdev_fd >= 0) close(r->vfe_subdev_fd);
    if (r->prev_dev.crm >= 0) {
        if (r->prev_dev.session && r->prev_dev.crm >= 0) {
            struct cam_req_mgr_session_info ds; memset(&ds, 0, sizeof(ds)); ds.session_hdl = r->prev_dev.session;
            cam_ctrl(r->prev_dev.crm, CAM_REQ_MGR_DESTROY_SESSION, &ds, sizeof(ds));
        }
        if (r->prev_dev.syncfd >= 0) close(r->prev_dev.syncfd);
        if (r->prev_dev.icp >= 0) close(r->prev_dev.icp);
        if (r->prev_dev.crm >= 0) close(r->prev_dev.crm);
    }
    ipe_pkg_free(r->still_pkg);
    free(r);
}

static void build_a3_state_tel(const struct ipe_real *r, const struct ipe_pkg *pkg,
                               const struct ipe_a3_telemetry *tel,
                               int is_still, struct ipe_iq_3a_state *out)
{
    memset(out, 0, sizeof(*out));
    out->sensor_id = (r && r->cam) ? r->cam->id : NULL;
    out->gain_x = (tel && tel->gain_x > 0.0) ? (float)tel->gain_x : 1.0f;
    out->exp_ms = tel ? (float)tel->exp_ms : 16.0f;
    out->y_mean = (tel && tel->y_mean > 0.0) ? (float)tel->y_mean : 2200.0f;
    out->sat_frac = tel ? (float)tel->sat_frac : 0.0f;
    out->ct = (tel && tel->ct > 0.0) ? (float)tel->ct : 5000.0f;
    out->wb_r = (tel && tel->wb_r > 0.0) ? (float)tel->wb_r : 1.0f;
    out->wb_b = (tel && tel->wb_b > 0.0) ? (float)tel->wb_b : 1.0f;
    out->lift = tel ? (float)tel->lift : 0.10f;
    out->contrast = tel ? (float)tel->contrast : 0.12f;
    out->calib_active = tel ? tel->calib_active : 1;
    out->is_still = is_still ? 1 : 0;
    out->is_single_pass = pkg_is_single_pass(pkg);
}

static void build_a3_state(const struct ipe_real *r, const struct ipe_pkg *pkg,
                           int is_still, struct ipe_iq_3a_state *out)
{
    build_a3_state_tel(r, pkg, (r && r->a3_tel_valid) ? &r->a3_tel : NULL,
                       is_still, out);
}

static int real_start_preview(void *ctx, int width, int height, int pitch, int nslots, char *err, size_t elen)
{
    struct ipe_real *r = ctx; (void)nslots;
    if (!r || !r->prev || !r->cam) { snprintf(err, elen, "preview backend not initialized"); return -1; }
    /* width/height are active pixels; pitch is the VFE/HWL stride (bpl). */
    if (width != r->cam->preview_w || height != r->cam->preview_h ||
        pitch != r->prev->width) {
        snprintf(err, elen, "preview request active %dx%d pitch=%d mismatches %dx%d/HWL stride %d",
                 width, height, pitch, r->cam->preview_w, r->cam->preview_h, r->prev->width);
        return -1;
    }
    ipe_tf241_reset(&r->prev_dev.tf);
    if (vfe_ring_start(r, r->cam, r->prev, width, height, err, elen) != 0) return -1;
    r->active_preview = 1; return 0;
}
static void real_stop_preview(void *ctx)
{
    struct ipe_real *r = ctx; if (!r) return;
    ipe_tf241_reset(&r->prev_dev.tf);
    vfe_ring_stop(r); r->active_preview = 0;
}
static int real_dequeue(void *ctx, struct ipe_vfe_frame *f, int timeout_ms)
{
    struct ipe_real *r = ctx; return vfe_dequeue(r, f, timeout_ms);
}
static int real_requeue(void *ctx, int slot)
{
    return vfe_requeue(ctx, slot);
}
static double buf_mean_y(const struct ibuf *b, size_t n)
{
    if (!b || !b->m || !n) return 0.0;
    if (n > b->len) n = b->len;
    uint64_t sum = 0;
    for (size_t i = 0; i < n; i++) sum += b->m[i];
    return n ? (double)sum / (double)n : 0.0;
}

static int real_process_preview(void *ctx, int vfe_slot, int out_slot, int *y_fd, int *uv_fd,
                                int *src_w, int *src_h, int *y_pitch, int *uv_pitch, char *err, size_t elen)
{
    struct ipe_real *r = ctx; if (!r || vfe_slot < 0 || vfe_slot >= N_VFE_SLOTS || out_slot < 0 || out_slot >= N_OUT_SLOTS) return -1;
    struct ibuf *out = &r->out[out_slot], *uv = &r->outuv[out_slot];
    struct ipe_iq_3a_state a3s;
    build_a3_state(r, r->prev, 0, &a3s);
    int dyn_optin = env_dyn_iq_enabled();
    if (dyn_optin && !r->dyn_iq_checked && r->a3_tel_valid && r->a3_tel.frame >= 1) {
        /* One-shot Mode0 reference frame vs DYN_IQ frame: threshold depends on
         * whether Gamma152 was linearized (single-layer vs double-gamma). */
        struct ipe_iq_dyn_params dyn;
        ipe_iq_compute_params(&a3s, &dyn);
        size_t mean_n = (size_t)r->prev->width * (size_t)r->prev->height;
        r->prev_dev.force_dyn_iq_off = 1;
        if (run_frame(&r->prev_dev, r->prev, r->ring.slots[vfe_slot].in.h, out, uv, &a3s, err, elen) != 0) {
            r->prev_dev.force_dyn_iq_off = 0; return -1;
        }
        double ref = buf_mean_y(out, mean_n);
        r->prev_dev.force_dyn_iq_off = 0;
        if (run_frame(&r->prev_dev, r->prev, r->ring.slots[vfe_slot].in.h, out, uv, &a3s, err, elen) != 0)
            return -1;
        double cur = buf_mean_y(out, mean_n);
        if (!dyn_iq_brightness_guard_ok(ref, cur, dyn.linearize_gamma152)) {
            rlog("dyn_iq brightness guard: ref=%.2f dyn=%.2f (%.1f%%) linear_gamma152=%d REJECT; fallback Mode0",
                 ref, cur, ref > 0.0 ? 100.0 * cur / ref : 0.0, dyn.linearize_gamma152);
            r->dyn_iq_fallback = 1;
            r->prev_dev.force_dyn_iq_off = 1;
            if (run_frame(&r->prev_dev, r->prev, r->ring.slots[vfe_slot].in.h, out, uv, &a3s, err, elen) != 0) {
                r->prev_dev.force_dyn_iq_off = 0; return -1;
            }
            r->prev_dev.force_dyn_iq_off = 0;
        } else {
            rlog("dyn_iq brightness guard: ref=%.2f dyn=%.2f (%.1f%%) linear_gamma152=%d OK",
                 ref, cur, ref > 0.0 ? 100.0 * cur / ref : 0.0, dyn.linearize_gamma152);
        }
        r->dyn_iq_checked = 1;
    } else {
        if (r->dyn_iq_fallback) r->prev_dev.force_dyn_iq_off = 1;
        int rc = run_frame(&r->prev_dev, r->prev, r->ring.slots[vfe_slot].in.h, out, uv, &a3s, err, elen);
        r->prev_dev.force_dyn_iq_off = 0;
        if (rc != 0) return -1;
    }
    *y_fd = out->fd; *uv_fd = uv->fd;
    /* HWL output buffer is stride-wide (pkg->width); provider crops to the
     * active width/height when rendering into the broker slot. */
    *src_w = r->prev->width; *src_h = r->prev->height;
    *y_pitch = r->prev->width; *uv_pitch = r->prev->width;
    return 0;
}
static void real_release_preview_out(void *ctx, int out_slot)
{
    struct ipe_real *r = ctx; (void)out_slot; if (r) r->out_sel ^= 1;
}
static int still_crop_buffers(struct ipe_real *r, int active_w, int active_h,
                              int crop_w, int rotate, int mirror,
                              struct ibuf *cy, struct ibuf *cu,
                              char *err, size_t elen)
{
    memset(cy, 0, sizeof(*cy)); cy->fd = -1;
    memset(cu, 0, sizeof(*cu)); cu->fd = -1;
    int padded_w = r->still_pkg->width, padded_h = r->still_pkg->height;
    if (active_w <= 0 || crop_w < active_w || crop_w > padded_w ||
        active_h != padded_h || (active_w & 1) || (active_h & 1) ||
        (crop_w & 15)) {
        snprintf(err, elen, "still crop dims %dx%d/%dx%d invalid for padded %dx%d",
                 active_w, active_h, crop_w, active_h, padded_w, padded_h);
        return -1;
    }
    if (ibuf_alloc(r->prev_dev.crm, r->prev_dev.iommu,
                   (size_t)crop_w * (size_t)active_h, IMG_FLAGS, cy) != 0 ||
        ibuf_alloc(r->prev_dev.crm, r->prev_dev.iommu,
                   (size_t)crop_w * (size_t)active_h / 2, IMG_FLAGS, cu) != 0) {
        snprintf(err, elen, "still crop buffer alloc failed");
        ibuf_free(r->prev_dev.crm, cy); ibuf_free(r->prev_dev.crm, cu);
        return -1;
    }
    if (!r->s_out.m || !r->s_outuv.m ||
        ipe_crop_transform_nv12(r->s_out.m, r->s_outuv.m, padded_w, padded_h,
                                active_w, active_h, crop_w, rotate, mirror,
                                cy->m, cu->m) != 0) {
        snprintf(err, elen, "still crop/xform %dx%d->%dx%d rot=%d mir=%d from %dx%d failed",
                 active_w, active_h, crop_w, active_h, rotate, mirror, padded_w, padded_h);
        ibuf_free(r->prev_dev.crm, cy); ibuf_free(r->prev_dev.crm, cu);
        return -1;
    }
    mem_clean(r->prev_dev.crm, cy->h, CAM_MEM_CLEAN_CACHE);
    mem_clean(r->prev_dev.crm, cu->h, CAM_MEM_CLEAN_CACHE);
    return 0;
}

/* qcom-jenc requires width/height step 16 (4204/3260/1596 round up to
 * 4208/3264/1600), so encode at the 16-aligned width and then losslessly
 * remove the remaining right-edge padding columns with libjpeg-turbo. */
static int jpeg_crop_lossless(const unsigned char *in, size_t inlen,
                              int active_w, int active_h,
                              unsigned char **out, size_t *olen,
                              char *err, size_t elen)
{
    *out = NULL; *olen = 0;
    if (!in || !inlen || active_w <= 0 || active_h <= 0) {
        snprintf(err, elen, "JPEG crop invalid args"); return -1;
    }
    tjhandle h = tjInitTransform();
    if (!h) { snprintf(err, elen, "JPEG crop init failed: %s", tjGetErrorStr()); return -1; }
    tjtransform t; memset(&t, 0, sizeof(t));
    t.r.x = 0; t.r.y = 0; t.r.w = active_w; t.r.h = active_h;
    t.op = TJXOP_NONE; t.options = TJXOPT_CROP;
    unsigned char *dst = NULL; unsigned long dlen = 0;
    int rc = tjTransform(h, in, (unsigned long)inlen, 1, &dst, &dlen, &t, 0);
    if (rc != 0) {
        snprintf(err, elen, "JPEG crop failed: %s", tjGetErrorStr());
        tjDestroy(h); return -1;
    }
    tjDestroy(h);
    if (!dst || dlen == 0) { if (dst) tjFree(dst); snprintf(err, elen, "JPEG crop empty"); return -1; }
    unsigned char *buf = malloc((size_t)dlen);
    if (!buf) { tjFree(dst); snprintf(err, elen, "JPEG crop OOM"); return -1; }
    memcpy(buf, dst, (size_t)dlen);
    tjFree(dst);
    *out = buf; *olen = (size_t)dlen;
    return 0;
}

static int real_capture_still(void *ctx, const struct ipe_pkg *still_pkg, unsigned char **jpeg, size_t *jpeg_len, char *err, size_t elen)
{
    struct ipe_real *r = ctx; (void)still_pkg;
    if (!r || !r->have_still || !r->still_pkg) { snprintf(err, elen, "still package not loaded"); return -1; }
    if (!r->active_preview) { snprintf(err, elen, "preview ring not active"); return -1; }
    int sw, sh; cam_still_geom(r->cam->id, &sw, &sh);
    vfe_ring_stop(r); r->active_preview = 0;
    ipe_tf241_reset(&r->prev_dev.tf);
    struct ipe_still_exp_saved saved_exp;
    memset(&saved_exp, 0, sizeof(saved_exp));
    struct ipe_a3_telemetry still_tel;
    memset(&still_tel, 0, sizeof(still_tel));
    int exp_swapped = 0;
    if (r->sensor_fd >= 0 && r->a3_tel_valid) {
        still_tel = r->a3_tel;
        exp_swapped = y900_ipe_a3_prepare_still_exposure(
            r->sensor_fd, r->vfe_subdev_fd, &r->a3_tel, &saved_exp, &still_tel);
    }
    const struct ipe_a3_telemetry *cap_tel =
        (exp_swapped > 0) ? &still_tel : (r->a3_tel_valid ? &r->a3_tel : NULL);
    struct ibuf in;
    int rc = capture_vfe_one(r, sw, sh, r->still_pkg->width, r->still_pkg->height,
                             cap_tel, exp_swapped, &in, err, elen);
    if (rc == 0) {
        char e[128] = "";
        struct ipe_iq_3a_state a3s;
        build_a3_state_tel(r, r->still_pkg, cap_tel, 1, &a3s);
        if (r->dyn_iq_fallback) r->still_dev.force_dyn_iq_off = 1;
        rc = run_frame(&r->still_dev, r->still_pkg, in.h, &r->s_out, &r->s_outuv, &a3s, e, sizeof(e));
        r->still_dev.force_dyn_iq_off = 0;
        if (rc) snprintf(err, elen, "still IPE: %s", e);
    }
    if (rc == 0) {
        int crop_w = (sw + 15) & ~15;
        struct ibuf cy, cu; memset(&cy, 0, sizeof(cy)); memset(&cu, 0, sizeof(cu));
        cy.fd = cu.fd = -1;
        int need_xform = (crop_w != r->still_pkg->width) ||
                         (r->cam->mirror != 0) ||
                         (r->cam->rotate == 180);
        if (need_xform && still_crop_buffers(r, sw, sh, crop_w, r->cam->rotate,
                                             r->cam->mirror, &cy, &cu, err, elen) != 0)
            rc = -1;
        if (rc == 0) {
            rlog("still JPEG active=%dx%d encoded=%dx%d padded=%dx%d rot=%d mir=%d",
                 sw, sh, crop_w, sh, r->still_pkg->width, r->still_pkg->height,
                 r->cam->rotate, r->cam->mirror);
            rc = dmabuf_jpeg(need_xform ? cy.fd : r->s_out.fd,
                             need_xform ? cu.fd : r->s_outuv.fd,
                             (unsigned)crop_w, (unsigned)sh, 92, jpeg, jpeg_len);
        }
        if (rc == 0 && sw != crop_w) {
            unsigned char *cropped = NULL; size_t clen = 0;
            if (jpeg_crop_lossless(*jpeg, *jpeg_len, sw, sh, &cropped, &clen, err, elen) == 0) {
                free(*jpeg); *jpeg = cropped; *jpeg_len = clen;
            } else {
                rc = -1;
            }
        }
        ibuf_free(r->prev_dev.crm, &cy);
        ibuf_free(r->prev_dev.crm, &cu);
    }
    if (rc == 0 && (!*jpeg || !*jpeg_len)) { snprintf(err, elen, "empty JPEG"); rc = -EIO; }
    if (rc != 0) rlog("still capture failed: %s; restoring preview", err && *err ? err : "unknown");
    ibuf_free(r->prev_dev.crm, &in);
    if (saved_exp.valid)
        y900_ipe_a3_restore_preview_exposure(r->sensor_fd, &saved_exp);
    /* Always restore preview, even when still failed before/inside VFE or IPE.
     * Re-route up first: a failed still may have left the media route down or
     * the VFE PIX source pad at full-res geometry. */
    if (route_cmd(r->cam->id, 0, 0, NULL, 0) != 0)
        rlog("still preview route up failed for %s", r->cam->id);
    route_cmd(r->cam->id, r->cam->preview_w, r->cam->preview_h, NULL, 0);
    if (vfe_ring_start(r, r->cam, r->prev, r->cam->preview_w, r->cam->preview_h, err, elen) == 0) r->active_preview = 1;
    else {
        rlog("still preview restore failed: %s", err && *err ? err : "unknown");
        if (!rc) { snprintf(err, elen, "preview restore failed"); rc = -EIO; }
    }
    return rc;
}
static int real_set_focus(void *ctx, int pos)
{
    struct ipe_real *r = ctx; if (!r || r->lens_fd < 0) return -1;
    struct v4l2_control c; memset(&c, 0, sizeof(c)); c.id = V4L2_CID_FOCUS_ABSOLUTE; c.value = pos;
    return xioctl(r->lens_fd, VIDIOC_S_CTRL, &c) == 0 ? 0 : -errno;
}
static void real_focus_range(void *ctx, int *lo, int *hi)
{
    struct ipe_real *r = ctx; *lo = r ? r->focus_min : 0; *hi = r ? r->focus_max : 0;
}
static void real_a3_fds(void *ctx, int *sensor_fd, int *vfe_fd)
{
    struct ipe_real *r = ctx; *sensor_fd = r ? r->sensor_fd : -1; *vfe_fd = r ? r->vfe_subdev_fd : -1;
}
static void real_set_manual(void *ctx, int manual, float ev, float exposure_us, float gain, float wb_ct)
{
    (void)ctx; (void)exposure_us; (void)gain; (void)wb_ct;
    if (manual) rlog("manual mode requested (ev=%.2f) handled by 3A controls", ev);
}
static void real_update_a3(void *ctx, const struct ipe_a3_telemetry *t)
{
    struct ipe_real *r = ctx;
    if (!r || !t) return;
    r->a3_tel = *t;
    r->a3_tel_valid = 1;
}
static const struct ipe_backend_ops y900_ipe_backend_ops = {
    .open = real_open, .close = real_close,
    .start_preview = real_start_preview, .stop_preview = real_stop_preview,
    .dequeue = real_dequeue, .requeue = real_requeue,
    .process_preview = real_process_preview, .release_preview_out = real_release_preview_out,
    .capture_still = real_capture_still,
    .set_focus = real_set_focus, .focus_range = real_focus_range,
    .a3_fds = real_a3_fds, .set_manual = real_set_manual,
    .update_a3 = real_update_a3,
};

static int recv_req(int fd, unsigned char *buf, size_t cap, int *in_fd)
{
    struct iovec iov = { .iov_base = buf, .iov_len = cap };
    char ctrl[CMSG_SPACE(sizeof(int))]; memset(ctrl, 0, sizeof(ctrl));
    struct msghdr m; memset(&m, 0, sizeof(m)); m.msg_iov = &iov; m.msg_iovlen = 1; m.msg_control = ctrl; m.msg_controllen = sizeof(ctrl);
    ssize_t n;
    for (;;) { n = recvmsg(fd, &m, MSG_CMSG_CLOEXEC); if (n >= 0) break; if (errno != EINTR) return -1; }
    if (n == 0) return -1;
    for (struct cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
            int fd_in; memcpy(&fd_in, CMSG_DATA(c), sizeof(fd_in));
            if (*in_fd < 0) *in_fd = fd_in; else close(fd_in);
        }
    }
    return (int)n;
}
static int write_bin_file(const char *dir, const char *name, const uint8_t *buf, size_t len)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return -errno;
    size_t put = fwrite(buf, 1, len, f);
    if (fclose(f) != 0 || put != len) return -EIO;
    return 0;
}

static int cmd_patch_hwl(const char *dir, const char *sensor, float gain_x,
                         float lift, float y_mean, int calib_active)
{
    char err[256] = "";
    struct ipe_pkg *pkg = NULL;
    if (ipe_pkg_load(dir, &pkg, err, sizeof(err)) != 0) {
        fprintf(stderr, "IPE_HW: patch-hwl load %s failed: %s\n", dir, err);
        return 1;
    }
    struct ipe_iq_index idx;
    int rc = ipe_iq_index_init(&idx, pkg->fw, pkg->fw_len,
                               pkg->cdmarr, pkg->cdmarr_len,
                               pkg->streams, pkg->streams_len,
                               pkg->dmi_len,
                               pkg->patches_raw, pkg->patches_raw_len);
    if (rc != 0) {
        fprintf(stderr, "IPE_HW: patch-hwl index_init %s rc=%d\n", dir, rc);
        ipe_pkg_free(pkg);
        return 1;
    }
    uint8_t *st = malloc(pkg->streams_len);
    uint8_t *dm = malloc(pkg->dmi_len);
    if (!st || !dm) {
        free(st); free(dm); ipe_pkg_free(pkg); return 1;
    }
    memcpy(st, pkg->streams, pkg->streams_len);
    memcpy(dm, pkg->dmi, pkg->dmi_len);

    struct ipe_iq_3a_state a3s;
    memset(&a3s, 0, sizeof(a3s));
    a3s.sensor_id = sensor;
    a3s.gain_x = gain_x > 0.0f ? gain_x : 1.0f;
    a3s.y_mean = y_mean > 0.0f ? y_mean : 2200.0f;
    a3s.lift = lift;
    a3s.contrast = 0.12f;
    a3s.calib_active = calib_active;
    a3s.is_still = 1;
    a3s.is_single_pass = pkg_is_single_pass(pkg);

    struct ipe_iq_dyn_params dyn;
    ipe_iq_compute_params(&a3s, &dyn);
    int dmi_mutated = 0;
    int anr_on = ipe_anr142_enabled();
    rc = ipe_iq_apply_dynamic(&idx, st, pkg->streams, dm, pkg->dmi, &dyn, &dmi_mutated);
    if (!rc && anr_on && a3s.sensor_id) {
        int anr_dmi_mut = 0;
        rc = ipe_anr142_apply(&idx, st, pkg->streams, dm, pkg->dmi,
                              a3s.sensor_id, a3s.gain_x, a3s.is_still, &anr_dmi_mut);
        if (anr_dmi_mut)
            dmi_mutated = 1;
    }
    if (!rc)
        rc = ipe_iq_verify_framing(&idx, st, pkg->streams, dm);
    if (!rc && anr_on && a3s.sensor_id)
        rc = ipe_anr142_verify(&idx, st, pkg->streams);
    if (!rc)
        rc = write_bin_file(dir, "streams.bin", st, pkg->streams_len);
    if (!rc && dmi_mutated)
        rc = write_bin_file(dir, "dmi.bin", dm, pkg->dmi_len);
    if (rc != 0) {
        fprintf(stderr, "IPE_HW: patch-hwl %s failed rc=%d\n", dir, rc);
    } else {
        fprintf(stderr,
                "IPE_HW: patch-hwl %s ok sensor=%s gain=%.2fx cc141_id=%d gamma_lin=%d ce=%.2f hnr=%.2f+%.1f asf=%.2f ltm=%.2f anr142=%d\n",
                dir, sensor ? sensor : "?", a3s.gain_x,
                dyn.neutralize_cc141, dyn.linearize_gamma152,
                dyn.ce121_u, dyn.hnr_scale, dyn.hnr_floor, dyn.asf_scale, dyn.ltm_scale,
                anr_on);
    }
    free(st); free(dm); ipe_pkg_free(pkg);
    return rc == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
    int sock = -1;
    const char *patch_dir = NULL;
    const char *patch_sensor = NULL;
    const char *probe_sensor = NULL;
    const char *probe_video = NULL;
    const char *probe_vfe = NULL;
    const char *probe_sdev = NULL;
    float patch_gain = 1.0f, patch_lift = 0.10f, patch_y = 2200.0f;
    int patch_calib = 1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--fd") && i + 1 < argc) sock = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--patch-hwl") && i + 1 < argc) patch_dir = argv[++i];
        else if (!strcmp(argv[i], "--probe-wb-tap") && i + 1 < argc) probe_sensor = argv[++i];
        else if (!strcmp(argv[i], "--video") && i + 1 < argc) probe_video = argv[++i];
        else if (!strcmp(argv[i], "--vfe-subdev") && i + 1 < argc) probe_vfe = argv[++i];
        else if (!strcmp(argv[i], "--sensor-subdev") && i + 1 < argc) probe_sdev = argv[++i];
        else if (!strcmp(argv[i], "--sensor") && i + 1 < argc) patch_sensor = argv[++i];
        else if (!strcmp(argv[i], "--gain") && i + 1 < argc) patch_gain = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--lift") && i + 1 < argc) patch_lift = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--y-mean") && i + 1 < argc) patch_y = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--no-calib")) patch_calib = 0;
        else if (!strcmp(argv[i], "--selftest")) return hw_selftest();
    }
    if (probe_sensor)
        return y900_ipe_probe_wb_tap(probe_sensor, probe_video, probe_vfe, probe_sdev);
    if (patch_dir)
        return cmd_patch_hwl(patch_dir, patch_sensor, patch_gain, patch_lift, patch_y, patch_calib);
    if (sock < 0) {
        fprintf(stderr, "usage: %s --fd <seqpacket-fd>\n"
                        "       %s --patch-hwl <dir> [--sensor <id>] [--gain <x>] [--lift <v>] [--y-mean <v>]\n"
                        "       %s --probe-wb-tap <sensor> [--video <dev>] [--vfe-subdev <dev>] [--sensor-subdev <dev>]\n"
                        "       %s --selftest\n",
                argv[0], argv[0], argv[0], argv[0]);
        return 2;
    }
    signal(SIGPIPE, SIG_IGN);
    ipe_3a_set_default_dyn_iq(env_dyn_iq_enabled());
    rlog("startup: dyn_iq=%d y_target=%.1f linear_gamma152=%d bayer_wb=%d stock_3a=%d p2_tuning=%d eeprom=%d ae_bg64=%d dyn_vblank=%d preview_max_exp_ms=%s still_max_exp_ms=%s dyn_anr142=%d",
         env_dyn_iq_enabled(), ipe_3a_resolve_y_target_env(),
         (env_dyn_iq_enabled() && linear_gamma152_enabled()) ? 1 : 0,
         env_flag_on("Y900_IPE_BAYER_WB", 1),
         env_flag_on("Y900_IPE_STOCK_3A", 0),
         env_flag_on("Y900_IPE_P2_TUNING", 1),
         env_flag_on("Y900_IPE_EEPROM", 1),
         env_flag_on("Y900_IPE_AE_BG64", 0),
         env_flag_on("Y900_IPE_DYN_VBLANK", 1),
         getenv("Y900_IPE_PREVIEW_MAX_EXP_MS") ? getenv("Y900_IPE_PREVIEW_MAX_EXP_MS") : "66.7",
         getenv("Y900_IPE_STILL_MAX_EXP_MS") ? getenv("Y900_IPE_STILL_MAX_EXP_MS") : "auto",
         env_flag_on("Y900_IPE_DYN_ANR142", 0));
    const char *root = getenv("Y900_IPE_PKG_ROOT"); if (!root || !*root) root = "/usr/lib/y900-ipe/hwl";
    struct ipe_provider_cfg cfg; memset(&cfg, 0, sizeof(cfg));
    cfg.pkg_root = root;
    char pp[PATH_MAX], sp[PATH_MAX];
    snprintf(pp, sizeof(pp), "%s/preview-hwl", root);
    snprintf(sp, sizeof(sp), "%s/still-hwl", root);
    cfg.preview_subdir = access(pp, X_OK) == 0 ? "preview-hwl" : "";
    cfg.still_subdir = access(sp, X_OK) == 0 ? "still-hwl" : "";
    cfg.backend = &y900_ipe_backend_ops; cfg.a3 = y900_ipe_a3_ops();
    cfg.enable_gpu = getenv("Y900_IPE_NO_GPU") ? 0 : 1;
    char err[256] = "";
    struct ipe_provider *p = ipe_provider_create(&cfg, err, sizeof(err));
    if (!p) { fprintf(stderr, "provider create: %s\n", err); return 1; }
    for (;;) {
        struct pollfd pfd = { .fd = sock, .events = POLLIN | POLLHUP | POLLERR };
        int timeout_ms = ipe_provider_active(p) ? 0 : 5;
        int pr = poll(&pfd, 1, timeout_ms);
        if (pr > 0) {
            unsigned char buf[256]; int in_fd = -1; int n = recv_req(sock, buf, sizeof(buf), &in_fd);
            if (n < 0) { if (in_fd >= 0) close(in_fd); break; }
            int kind = n > 0 ? buf[0] : 0;
            ipe_provider_request(p, buf, n, in_fd, sock);
            (void)kind;
        }
        if (ipe_provider_active(p)) ipe_provider_step(p);
    }
    ipe_provider_destroy(p); close(sock); return 0;
}
