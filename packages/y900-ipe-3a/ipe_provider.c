/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Persistent IFE980 FD -> HWL IPE preview/still provider core.
 * Speaks the existing y900-camera-broker Braun session protocol. */
#define _GNU_SOURCE
#include "ipe_provider.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifndef IPE_MOCK
#include "fd_gpu.h"
#else
struct fd_gpu { int w, h; };
struct fd_gpu_egl_slot;
struct ipe_mock_gpu_stats ipe_mock_gpu;
static struct fd_gpu *ipe_mock_gpu_create(int w, int h)
{
    struct fd_gpu *g = calloc(1, sizeof(*g));
    if (!g) return NULL;
    ((int *)g)[0] = w;
    ((int *)g)[1] = h;
    ipe_mock_gpu.create++;
    return g;
}
static void ipe_mock_gpu_destroy(struct fd_gpu *g)
{
    if (g) { ipe_mock_gpu.destroy++; ipe_mock_gpu.destroy_ok++; }
    free(g);
}
struct fd_gpu_egl_slot { struct fd_gpu *g; int src_w, src_h, active_w, active_h; int ready; int y_fd, uv_fd; };
static struct fd_gpu_egl_slot *ipe_mock_egl_slot_create(struct fd_gpu *g, int sw, int sh, int aw, int ah)
{
    struct fd_gpu_egl_slot *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->g = g; s->src_w = sw; s->src_h = sh; s->active_w = aw; s->active_h = ah;
    return s;
}
static int ipe_mock_egl_slot_import(struct fd_gpu_egl_slot *s, int y_fd, int uv_fd, int yp, int uvp)
{
    if (!s || y_fd < 0 || uv_fd < 0 || yp < s->src_w || uvp < s->src_w) return -1;
    (void)s->g;
    s->y_fd = y_fd; s->uv_fd = uv_fd; s->ready = 1;
    ipe_mock_gpu.import++;
    return 0;
}
static int ipe_mock_egl_slot_render(struct fd_gpu_egl_slot *s, int flipx, int flipy, unsigned char *dst)
{
    if (!s || !s->ready || !dst) return -1;
    ipe_mock_gpu.render++;
    size_t n = (size_t)s->active_w * s->active_h;
    for (size_t i = 0; i < n; i++) {
        dst[i * 4 + 0] = (unsigned char)((i + (size_t)flipx) & 0xff);
        dst[i * 4 + 1] = (unsigned char)((i + (size_t)flipy) & 0xff);
        dst[i * 4 + 2] = (unsigned char)((i + s->active_w) & 0xff);
        dst[i * 4 + 3] = 255;
    }
    return 0;
}
static void ipe_mock_egl_slot_destroy(struct fd_gpu_egl_slot *s)
{
    if (s) ipe_mock_gpu.live_slots--;
    free(s);
}
static struct fd_gpu *ipe_gpu_create(int w, int h, char *err, size_t elen) { (void)err; (void)elen; return ipe_mock_gpu_create(w, h); }
static void ipe_gpu_destroy(struct fd_gpu *g) { ipe_mock_gpu_destroy(g); }
static struct fd_gpu_egl_slot *ipe_egl_slot_create(struct fd_gpu *g, int sw, int sh, int aw, int ah, char *err, size_t elen)
{ (void)err; (void)elen; struct fd_gpu_egl_slot *s = ipe_mock_egl_slot_create(g, sw, sh, aw, ah); if (s) ipe_mock_gpu.live_slots++; return s; }
static int ipe_egl_slot_import(struct fd_gpu_egl_slot *s, int y, int uv, int yp, int uvp) { return ipe_mock_egl_slot_import(s, y, uv, yp, uvp); }
static int ipe_egl_slot_render(struct fd_gpu_egl_slot *s, int fx, int fy, unsigned char *dst) { return ipe_mock_egl_slot_render(s, fx, fy, dst); }
static void ipe_egl_slot_destroy(struct fd_gpu_egl_slot *s) { ipe_mock_egl_slot_destroy(s); }
#endif

#ifndef IPE_MOCK
static struct fd_gpu *ipe_gpu_create(int w, int h, char *err, size_t elen)
{ return fd_gpu_create(w, h, err, elen); }
static void ipe_gpu_destroy(struct fd_gpu *g) { fd_gpu_destroy(g); }
static struct fd_gpu_egl_slot *ipe_egl_slot_create(struct fd_gpu *g, int sw, int sh,
                                                    int aw, int ah, char *err, size_t elen)
{ return fd_gpu_egl_slot_create(g, sw, sh, aw, ah, err, elen); }
static int ipe_egl_slot_import(struct fd_gpu_egl_slot *s, int y, int uv, int yp, int uvp)
{ return fd_gpu_egl_slot_import(s, y, uv, yp, uvp); }
static int ipe_egl_slot_render(struct fd_gpu_egl_slot *s, int fx, int fy, unsigned char *dst)
{ return fd_gpu_egl_slot_render_format(s, fx, fy, dst); }
static void ipe_egl_slot_destroy(struct fd_gpu_egl_slot *s) { fd_gpu_egl_slot_destroy(s); }
#endif

#define IPE_AF_FINE_MAX 16

struct ipe_stream {
    const struct ipe_camera *cam;
    struct ipe_pkg *pkg;
    void *dev;
    struct fd_gpu *gpu;
    struct fd_gpu_egl_slot *egl[IPE_OUTPUT_SLOTS];
    int egl_ready[IPE_OUTPUT_SLOTS];
    int out_y_fd[IPE_OUTPUT_SLOTS], out_uv_fd[IPE_OUTPUT_SLOTS];
    int src_w, src_h, active_w, active_h;
    void *a3;
    int a3_ready;
    int sensor_fd, vfe_fd;
    int pingpong;
    int focus_active, focus_state, focus_wait;
    int focus_auto_pending, focus_notify, focus_coarse_step;
    int focus_min, focus_max, focus_pos, focus_best_pos, focus_prev_pos;
    int focus_fine_pos, focus_fine_end, focus_fine_best;
    int focus_coarse_samples, focus_coarse_drops;
    int focus_fine_count;
    int focus_fine_hist_pos[IPE_AF_FINE_MAX];
    double focus_fine_hist_fom[IPE_AF_FINE_MAX];
    double focus_best_fom, focus_fine_fom;
    float focus_req_x, focus_req_y;
    double caf_base_fom;
    int caf_drop_frames;
    uint64_t caf_last_focus_frame;
    uint64_t stream_frames;
};

struct ipe_provider {
    struct ipe_provider_cfg cfg;
    const struct ipe_camera *cams;
    int ncams;
    struct ipe_stream st;
    int active;
    int sock;
    int pingpong;
    int broker_slots;
    uint32_t slot_bytes;
    unsigned char *slots;
    int slots_fd;
    int slot_busy[IPE_BROKER_SLOTS];
    uint64_t seq;
    struct ipe_provider_stats stats;
    unsigned char *cpu_bgra; /* unused except GPU fallback in real backend */
};

static uint32_t rd32(const unsigned char *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void wr32(unsigned char *p, uint32_t v) { memcpy(p, &v, 4); }
static void wr64(unsigned char *p, uint64_t v) { memcpy(p, &v, 8); }
static float rdf32(const unsigned char *p) { float v; memcpy(&v, p, 4); return v; }
static void wrf32(unsigned char *p, float v) { memcpy(p, &v, 4); }

static int send_msg(int fd, const void *buf, size_t len, int pass_fd, int flags)
{
    if (fd < 0) return 0;
    struct iovec iov = { .iov_base = (void *)buf, .iov_len = len };
    struct msghdr msg; memset(&msg, 0, sizeof(msg));
    msg.msg_iov = &iov; msg.msg_iovlen = 1;
    char control[CMSG_SPACE(sizeof(int))];
    if (pass_fd >= 0) {
        memset(control, 0, sizeof(control));
        msg.msg_control = control; msg.msg_controllen = sizeof(control);
        struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
        c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(c), &pass_fd, sizeof(int));
    }
    for (;;) {
        ssize_t n = sendmsg(fd, &msg, MSG_NOSIGNAL | flags);
        if (n >= 0) return (int)n;
        if (errno == EINTR) continue;
        return -errno;
    }
}

static int send_opened(int fd, uint32_t w, uint32_t h, int lens, uint32_t slots,
                       uint32_t slot_bytes, int memfd)
{
    unsigned char m[18]; m[0] = 1;
    wr32(m + 1, w); wr32(m + 5, h); m[9] = lens ? 1 : 0;
    wr32(m + 10, slots); wr32(m + 14, slot_bytes);
    return send_msg(fd, m, sizeof(m), memfd, 0);
}
static void send_failed(int fd, uint32_t shot, const char *text)
{
    unsigned char m[1024]; size_t n = strlen(text ? text : "failed");
    if (n > sizeof(m) - 5) n = sizeof(m) - 5;
    m[0] = 5; wr32(m + 1, shot); memcpy(m + 5, text ? text : "failed", n);
    send_msg(fd, m, 5 + n, -1, 0);
}
static int send_frame(int fd, uint32_t slot, uint32_t w, uint32_t h, uint64_t seq)
{
    unsigned char m[21]; m[0] = 2; wr32(m + 1, slot); wr32(m + 5, w);
    wr32(m + 9, h); wr64(m + 13, seq);
    return send_msg(fd, m, sizeof(m), -1, MSG_DONTWAIT);
}
static void send_shot(int fd, uint32_t shot, int saved)
{
    unsigned char m[5]; m[0] = saved ? 4 : 3; wr32(m + 1, shot);
    send_msg(fd, m, sizeof(m), -1, 0);
}
static void send_focused(int fd, float x, float y, uint32_t pos)
{
    unsigned char m[13]; m[0] = 8; wrf32(m + 1, x); wrf32(m + 5, y);
    wr32(m + 9, pos); send_msg(fd, m, sizeof(m), -1, 0);
}
static int write_all(int fd, const void *buf, size_t len)
{
    const unsigned char *p = buf;
    while (len) {
        ssize_t n = write(fd, p, len);
        if (n < 0) { if (errno == EINTR) continue; return -1; }
        p += n; len -= (size_t)n;
    }
    return 0;
}

static int broker_slots(const struct ipe_provider *p);

static const struct ipe_camera default_cams[] = {
    { "sc820acs", "hwl_sc820_1664", "hwl_sc820_3264_jenc", 1632, 1224, 1, 0 },
    { "ov13b10", "hwl_ov13_1408", "hwl_ov13_4224_jenc", 1400, 1040, 0, 0 },
    { "ov02b10", "hwl_ov02_832", "hwl_ov02_1600_jenc", 800, 600, 0, 180 },
};

static const struct ipe_camera *find_cam(struct ipe_provider *p, const char *id)
{
    if (!id) return NULL;
    for (int i = 0; i < p->ncams; i++)
        if (!strcmp(p->cams[i].id, id)) return &p->cams[i];
    return NULL;
}

static void stream_cleanup(struct ipe_provider *p)
{
    struct ipe_stream *s = &p->st;
    if (p->active) {
        if (s->focus_active && p->cfg.a3 && p->cfg.a3->set_ae_hold)
            p->cfg.a3->set_ae_hold(0);
        s->focus_active = 0; s->focus_state = 0; s->focus_auto_pending = 0;
        if (s->dev && p->cfg.backend && p->cfg.backend->stop_preview)
            p->cfg.backend->stop_preview(s->dev);
        for (int i = 0; i < IPE_OUTPUT_SLOTS; i++) {
            if (s->egl[i]) { ipe_egl_slot_destroy(s->egl[i]); s->egl[i] = NULL; }
            s->egl_ready[i] = 0; s->out_y_fd[i] = s->out_uv_fd[i] = -1;
        }
        if (s->gpu) { ipe_gpu_destroy(s->gpu); s->gpu = NULL; p->stats.gpu_destroy++; }
        if (s->dev && p->cfg.backend && p->cfg.backend->close)
            p->cfg.backend->close(s->dev);
        s->dev = NULL;
        if (s->a3 && p->cfg.a3 && p->cfg.a3->deinit)
            p->cfg.a3->deinit(s->a3);
        free(s->a3); s->a3 = NULL; s->a3_ready = 0;
        if (s->pkg) { ipe_pkg_free(s->pkg); s->pkg = NULL; }
        if (p->slots_fd >= 0) { close(p->slots_fd); p->slots_fd = -1; }
        if (p->slots) { munmap(p->slots, (size_t)p->broker_slots * p->slot_bytes); p->slots = NULL; }
        for (int i = 0; i < IPE_BROKER_SLOTS; i++) p->slot_busy[i] = 0;
        p->active = 0;
        p->sock = -1;
        p->stats.close_count++;
    }
}

struct ipe_provider *ipe_provider_create(const struct ipe_provider_cfg *cfg,
                                         char *err, size_t elen)
{
    if (!cfg || !cfg->backend) { if (err) snprintf(err, elen, "missing backend"); return NULL; }
    struct ipe_provider *p = calloc(1, sizeof(*p));
    if (!p) return NULL;
    p->cfg = *cfg;
    p->cams = cfg->cameras ? cfg->cameras : default_cams;
    p->ncams = cfg->cameras ? cfg->ncams : 3;
    p->broker_slots = cfg->broker_slots > 0 && cfg->broker_slots <= IPE_BROKER_SLOTS
                          ? cfg->broker_slots : 4;
    p->st.sensor_fd = p->st.vfe_fd = -1;
    p->st.out_y_fd[0] = p->st.out_y_fd[1] = -1;
    p->st.out_uv_fd[0] = p->st.out_uv_fd[1] = -1;
    p->slots_fd = -1;
    (void)err; (void)elen;
    return p;
}

void ipe_provider_destroy(struct ipe_provider *p)
{
    if (!p) return;
    stream_cleanup(p);
    free(p->cpu_bgra);
    free(p);
}

static const char *pkg_subdir(const struct ipe_provider_cfg *c, int still)
{
    if (still && c->still_subdir) return c->still_subdir;
    if (!still && c->preview_subdir) return c->preview_subdir;
    return NULL;
}

static int open_stream(struct ipe_provider *p, const char *cam_id, int sock,
                       char *err, size_t elen)
{
    stream_cleanup(p);
    const struct ipe_camera *cam = find_cam(p, cam_id);
    if (!cam) { snprintf(err, elen, "unknown camera %s", cam_id ? cam_id : "(null)"); return -1; }
    char dir[1024];
    const char *sub = pkg_subdir(&p->cfg, 0);
    if (sub && *sub) snprintf(dir, sizeof(dir), "%s/%s/%s", p->cfg.pkg_root, sub, cam->preview_pkg);
    else snprintf(dir, sizeof(dir), "%s/%s", p->cfg.pkg_root, cam->preview_pkg);
    struct ipe_pkg *pkg = NULL;
    if (ipe_pkg_load(dir, &pkg, err, elen) != 0) return -1;
    if (pkg->width < cam->preview_w || pkg->height != cam->preview_h) {
        snprintf(err, elen, "preview package %dx%d incompatible with %s active %dx%d",
                 pkg->width, pkg->height, cam->id, cam->preview_w, cam->preview_h);
        ipe_pkg_free(pkg); return -1;
    }
    char stilldir[1024];
    const char *ssub = pkg_subdir(&p->cfg, 1);
    if (ssub && *ssub) snprintf(stilldir, sizeof(stilldir), "%s/%s/%s", p->cfg.pkg_root, ssub, cam->still_pkg);
    else if (ssub) snprintf(stilldir, sizeof(stilldir), "%s/%s", p->cfg.pkg_root, cam->still_pkg);
    else snprintf(stilldir, sizeof(stilldir), "%s/%s", p->cfg.pkg_root, cam->still_pkg);

    void *dev = NULL;
    if (p->cfg.backend->open(p->cfg.backend_ctx, cam, pkg, stilldir, &dev, err, elen) != 0) {
        ipe_pkg_free(pkg); return -1;
    }
    struct ipe_stream *s = &p->st;
    memset(s, 0, sizeof(*s));
    s->focus_prev_pos = -1;
    s->cam = cam; s->pkg = pkg; s->dev = dev;
    s->src_w = pkg->width; s->src_h = pkg->height;
    s->active_w = cam->preview_w; s->active_h = cam->preview_h;
    s->sensor_fd = s->vfe_fd = -1;
    s->out_y_fd[0] = s->out_y_fd[1] = -1;
    s->out_uv_fd[0] = s->out_uv_fd[1] = -1;
    p->active = 1;
    p->pingpong = 0;
    /* Initialize 3A and pre-program sensor/VFE controls before STREAMON so
     * cold-boot VBLANK/exposure/gain and IQ blocks latch cleanly before frame 0. */
    if (p->cfg.a3 && p->cfg.a3->state_size) {
        s->a3 = calloc(1, p->cfg.a3->state_size);
        if (s->a3 && p->cfg.a3->init) {
            if (p->cfg.backend->a3_fds)
                p->cfg.backend->a3_fds(s->dev, &s->sensor_fd, &s->vfe_fd);
            p->cfg.a3->init(s->a3, s->sensor_fd, s->vfe_fd);
            s->a3_ready = 1;
            if (p->cfg.a3->telemetry && p->cfg.backend->update_a3) {
                struct ipe_a3_telemetry tel;
                memset(&tel, 0, sizeof(tel));
                p->cfg.a3->telemetry(s->a3, &tel);
                p->cfg.backend->update_a3(s->dev, &tel);
            }
        }
    }
    if (p->cfg.backend->start_preview(s->dev, s->active_w, s->active_h, s->src_w,
                                      IPE_PREVIEW_RING_SLOTS, err, elen) != 0) {
        stream_cleanup(p); return -1;
    }
    if (p->cfg.enable_gpu) {
        char gerr[256] = "";
        s->gpu = ipe_gpu_create(s->active_w, s->active_h, gerr, sizeof(gerr));
        if (!s->gpu) {
            snprintf(err, elen, "GPU preview unavailable: %s", gerr[0] ? gerr : "unknown");
            stream_cleanup(p); return -1;
        }
        p->stats.gpu_create++;
        for (int i = 0; i < IPE_OUTPUT_SLOTS; i++) {
            s->egl[i] = ipe_egl_slot_create(s->gpu, s->src_w, s->src_h,
                                            s->active_w, s->active_h, gerr, sizeof(gerr));
            if (!s->egl[i]) {
                snprintf(err, elen, "EGL slot create failed: %s", gerr[0] ? gerr : "unknown");
                stream_cleanup(p); return -1;
            }
        }
    }
    p->slot_bytes = (uint32_t)(s->active_w * s->active_h * 4);
    p->slots_fd = (int)syscall(SYS_memfd_create, "y900-ipe-preview", MFD_CLOEXEC);
    if (p->slots_fd < 0 ||
        ftruncate(p->slots_fd, (off_t)broker_slots(p) * p->slot_bytes) != 0) {
        snprintf(err, elen, "preview memfd failed: %s", strerror(errno));
        stream_cleanup(p); return -1;
    }
    p->slots = mmap(NULL, (size_t)broker_slots(p) * p->slot_bytes,
                    PROT_READ | PROT_WRITE, MAP_SHARED, p->slots_fd, 0);
    if (p->slots == MAP_FAILED) {
        p->slots = NULL; snprintf(err, elen, "preview mmap failed"); stream_cleanup(p); return -1;
    }
    p->sock = sock;
    p->stats.open_count++;
    int flo = 0, fhi = 0;
    if (p->cfg.backend->focus_range)
        p->cfg.backend->focus_range(s->dev, &flo, &fhi);
    int lens = fhi > flo ? 1 : 0;
    s->focus_auto_pending = lens ? 1 : 0;
    s->stream_frames = 0;
    if (sock >= 0 && send_opened(sock, (uint32_t)s->active_w, (uint32_t)s->active_h,
                                 lens, (uint32_t)broker_slots(p), p->slot_bytes,
                                 p->slots_fd) < 0) {
        stream_cleanup(p); return -1;
    }
    return 0;
}

int ipe_provider_open(struct ipe_provider *p, const char *cam_id, int sock,
                      char *err, size_t elen)
{
    return open_stream(p, cam_id, sock, err, elen);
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

static double measure_focus_fom(struct ipe_provider *p,
                                const struct ipe_vfe_frame *f,
                                float vx, float vy)
{
    struct ipe_stream *s = &p->st;
    if (p->cfg.a3 && env_flag_default("Y900_IPE_HW_CAF", 1) &&
        s->vfe_fd >= 0 && p->cfg.a3->caf_fom_roi && caf_roi_in_grid(vx, vy)) {
        double caf = p->cfg.a3->caf_fom_roi(s->vfe_fd, vx, vy);
        if (caf > 0.0)
            return caf;
    }
    if (f && f->map && p->cfg.a3) {
        if (p->cfg.a3->sharpness_roi)
            return p->cfg.a3->sharpness_roi(f->map, s->active_w, s->active_h,
                                            f->pitch, vx, vy);
        if (p->cfg.a3->sharpness)
            return p->cfg.a3->sharpness(f->map, s->active_w, s->active_h,
                                        f->pitch);
    }
    return 0.0;
}

static void focus_finish(struct ipe_provider *p, int best_pos, int notify)
{
    struct ipe_stream *s = &p->st;
    if (best_pos >= 0)
        s->focus_prev_pos = best_pos;
    if (p->cfg.backend && p->cfg.backend->set_focus)
        p->cfg.backend->set_focus(s->dev, best_pos);
    if (p->cfg.a3 && p->cfg.a3->set_ae_hold)
        p->cfg.a3->set_ae_hold(0);
    if (notify && p->sock >= 0)
        send_focused(p->sock, s->focus_req_x, s->focus_req_y, (uint32_t)best_pos);
    s->focus_active = 0; s->focus_state = 0; s->focus_notify = 0;
    s->caf_base_fom = 0.0; s->caf_drop_frames = 0;
    s->caf_last_focus_frame = s->stream_frames;
    p->stats.focus_count++;
}

static int focus_start(struct ipe_provider *p, float x, float y, int notify, int sock)
{
    if (!p || !p->active || !p->st.dev) return -1;
    struct ipe_stream *s = &p->st;
    int lo = 0, hi = 0;
    if (p->cfg.backend->focus_range) p->cfg.backend->focus_range(s->dev, &lo, &hi);
    hi = clamp_af_max(lo, hi);
    if (hi <= lo) {
        s->focus_auto_pending = 0;
        if (notify && sock >= 0) send_focused(sock, x, y, 0);
        return 0;
    }
    if (x < 0.0f) x = 0.0f; else if (x > 1.0f) x = 1.0f;
    if (y < 0.0f) y = 0.0f; else if (y > 1.0f) y = 1.0f;
    int cstep = (hi - lo) / 15;
    if (cstep < 24) cstep = 24;
    if (cstep > 40) cstep = 40;
    s->focus_active = 1; s->focus_state = 1;
    s->focus_notify = notify ? 1 : 0;
    s->focus_auto_pending = 0;
    s->focus_req_x = x; s->focus_req_y = y;
    s->focus_min = lo; s->focus_max = hi;
    s->focus_coarse_step = cstep;
    s->focus_pos = lo; s->focus_best_pos = lo; s->focus_best_fom = -1.0;
    s->focus_fine_pos = lo; s->focus_fine_end = lo; s->focus_fine_best = lo;
    s->focus_fine_fom = -1.0;
    s->focus_coarse_samples = 0;
    s->focus_coarse_drops = 0;
    s->focus_fine_count = 0;
    s->focus_wait = 2;
    if (p->cfg.a3 && p->cfg.a3->set_ae_hold)
        p->cfg.a3->set_ae_hold(1);
    if (p->cfg.backend->set_focus) p->cfg.backend->set_focus(s->dev, s->focus_pos);
    return 0;
}

static int focus_tick(struct ipe_provider *p, const struct ipe_vfe_frame *f)
{
    struct ipe_stream *s = &p->st;
    if (!s->focus_active) return 0;
    if (s->focus_wait > 0) { s->focus_wait--; return 0; }
    int flipx = ((s->cam->rotate == 180) ? 1 : 0) ^ (s->cam->mirror ? 1 : 0);
    int flipy = (s->cam->rotate == 180) ? 1 : 0;
    float vx = flipx ? (1.0f - s->focus_req_x) : s->focus_req_x;
    float vy = flipy ? (1.0f - s->focus_req_y) : s->focus_req_y;
    double fom = measure_focus_fom(p, f, vx, vy);
    int cstep = s->focus_coarse_step > 0 ? s->focus_coarse_step : 32;
    if (s->focus_state == 1) {
        s->focus_coarse_samples++;
        if (fom > s->focus_best_fom) {
            s->focus_best_fom = fom;
            s->focus_best_pos = s->focus_pos;
            s->focus_coarse_drops = 0;
        } else if (s->focus_best_fom > 1e-3 && s->focus_coarse_samples >= 3 &&
                   fom < s->focus_best_fom * 0.88) {
            s->focus_coarse_drops++;
        } else {
            s->focus_coarse_drops = 0;
        }
        if (s->focus_coarse_drops >= 2 || s->focus_pos + cstep > s->focus_max) {
            int fstart = s->focus_best_pos - cstep;
            if (fstart < s->focus_min) fstart = s->focus_min;
            int fend = s->focus_best_pos + cstep;
            if (fend > s->focus_max) fend = s->focus_max;
            int jump = abs(fstart - s->focus_pos);
            s->focus_fine_pos = fstart;
            s->focus_fine_end = fend;
            s->focus_fine_best = fstart;
            s->focus_fine_fom = -1.0;
            s->focus_fine_count = 0;
            if (p->cfg.backend->set_focus) p->cfg.backend->set_focus(s->dev, s->focus_fine_pos);
            s->focus_wait = (jump > 80) ? 2 : 1;
            s->focus_state = 2;
        } else {
            int next = s->focus_pos + cstep;
            int jump = abs(next - s->focus_pos);
            s->focus_pos = next;
            if (p->cfg.backend->set_focus) p->cfg.backend->set_focus(s->dev, s->focus_pos);
            s->focus_wait = (jump > 80) ? 2 : 1;
        }
    } else if (s->focus_state == 2) {
        if (s->focus_fine_count < IPE_AF_FINE_MAX) {
            s->focus_fine_hist_pos[s->focus_fine_count] = s->focus_fine_pos;
            s->focus_fine_hist_fom[s->focus_fine_count] = fom;
            s->focus_fine_count++;
        }
        if (fom > s->focus_fine_fom) { s->focus_fine_fom = fom; s->focus_fine_best = s->focus_fine_pos; }
        if (s->focus_fine_pos + 8 <= s->focus_fine_end) {
            s->focus_fine_pos += 8;
            if (p->cfg.backend->set_focus) p->cfg.backend->set_focus(s->dev, s->focus_fine_pos);
            s->focus_wait = 1;
        } else {
            int final_pos = s->focus_fine_best;
            int best_idx = -1;
            double best_val = -1.0;
            for (int i = 0; i < s->focus_fine_count; i++) {
                if (s->focus_fine_hist_fom[i] > best_val) {
                    best_val = s->focus_fine_hist_fom[i];
                    best_idx = i;
                }
            }
            if (best_idx > 0 && best_idx + 1 < s->focus_fine_count) {
                final_pos = af_parabolic_peak(
                    s->focus_fine_hist_pos[best_idx - 1], s->focus_fine_hist_fom[best_idx - 1],
                    s->focus_fine_hist_pos[best_idx],     s->focus_fine_hist_fom[best_idx],
                    s->focus_fine_hist_pos[best_idx + 1], s->focus_fine_hist_fom[best_idx + 1],
                    s->focus_min, s->focus_max);
            }
            focus_finish(p, final_pos, s->focus_notify);
        }
    }
    return 0;
}

static void caf_monitor_tick(struct ipe_provider *p, const struct ipe_vfe_frame *f)
{
    struct ipe_stream *s = &p->st;
    if (!env_flag_default("Y900_IPE_CAF_MONITOR", 0))
        return;
    if (s->focus_active || s->focus_auto_pending || s->stream_frames <= 30)
        return;
    int lo = 0, hi = 0;
    if (p->cfg.backend && p->cfg.backend->focus_range)
        p->cfg.backend->focus_range(s->dev, &lo, &hi);
    hi = clamp_af_max(lo, hi);
    if (hi <= lo)
        return;
    uint64_t since = s->stream_frames >= s->caf_last_focus_frame
                         ? (s->stream_frames - s->caf_last_focus_frame) : 0;
    if (s->caf_base_fom <= 0.0 && since >= 2) {
        double fom = measure_focus_fom(p, f, 0.5f, 0.5f);
        if (fom > 1e-3)
            s->caf_base_fom = fom;
        return;
    }
    if (since < 45 || s->caf_base_fom <= 0.0)
        return;
    double fom = measure_focus_fom(p, f, 0.5f, 0.5f);
    if (fom < s->caf_base_fom * 0.70) {
        s->caf_drop_frames++;
        if (s->caf_drop_frames >= 5) {
            s->caf_drop_frames = 0;
            s->caf_base_fom = 0.0;
            focus_start(p, 0.5f, 0.5f, 0, p->sock);
        }
    } else {
        s->caf_drop_frames = 0;
        if (fom > s->caf_base_fom)
            s->caf_base_fom = fom;
    }
}

int ipe_provider_step(struct ipe_provider *p)
{
    if (!p || !p->active || !p->st.dev) return 0;
    struct ipe_stream *s = &p->st;
    if (p->cfg.backend->tick) p->cfg.backend->tick(s->dev);
    struct ipe_vfe_frame f;
    memset(&f, 0, sizeof(f));
    if (p->cfg.backend->dequeue(s->dev, &f, 50) != 0) return 0;
    if (f.slot >= 0 && f.slot < IPE_PREVIEW_RING_SLOTS) p->stats.vfe_slots[f.slot]++;
    if (s->a3_ready && p->cfg.a3 && p->cfg.a3->step) {
        p->cfg.a3->step(s->a3, s->sensor_fd, s->vfe_fd, 0);
        p->stats.a3_calls++;
        if (p->cfg.a3->telemetry && p->cfg.backend->update_a3) {
            struct ipe_a3_telemetry tel;
            memset(&tel, 0, sizeof(tel));
            p->cfg.a3->telemetry(s->a3, &tel);
            p->cfg.backend->update_a3(s->dev, &tel);
        }
    }
    s->stream_frames++;
    if (s->focus_auto_pending && !s->focus_active && s->stream_frames >= 12)
        focus_start(p, 0.5f, 0.5f, 0, p->sock);
    int was_focusing = s->focus_active;
    focus_tick(p, &f);
    if (!was_focusing && !s->focus_active)
        caf_monitor_tick(p, &f);
    int out_slot = p->pingpong & 1;
    p->pingpong ^= 1;
    int y_fd = -1, uv_fd = -1, src_w = s->src_w, src_h = s->src_h;
    int y_pitch = s->src_w, uv_pitch = s->src_w;
    char err[256] = "";
    int rc = p->cfg.backend->process_preview(s->dev, f.slot, out_slot,
                                             &y_fd, &uv_fd, &src_w, &src_h,
                                             &y_pitch, &uv_pitch, err, sizeof(err));
    if (rc != 0) {
        p->stats.frames_dropped++;
        p->cfg.backend->requeue(s->dev, f.slot);
        /* Fatal frame error (e.g. hardware/sync timeout): tear the stream
         * down cleanly so the backend releases dev_handle before freeing
         * pending syncs/buffers; never keep resubmitting the broken device. */
        ipe_provider_close_stream(p);
        return 1;
    }
    p->stats.out_slot_uses[out_slot]++;
    if (p->cfg.enable_gpu) {
        if (!s->egl_ready[out_slot] ||
            s->out_y_fd[out_slot] != y_fd || s->out_uv_fd[out_slot] != uv_fd) {
            if (s->egl_ready[out_slot]) {
                ipe_egl_slot_destroy(s->egl[out_slot]);
                s->egl[out_slot] = ipe_egl_slot_create(s->gpu, s->src_w, s->src_h,
                                                       s->active_w, s->active_h,
                                                       err, sizeof(err));
                s->egl_ready[out_slot] = 0;
            }
            if (s->egl[out_slot] &&
                ipe_egl_slot_import(s->egl[out_slot], y_fd, uv_fd,
                                    y_pitch > 0 ? y_pitch : src_w,
                                    uv_pitch > 0 ? uv_pitch : src_w) == 0) {
                s->egl_ready[out_slot] = 1;
                s->out_y_fd[out_slot] = y_fd; s->out_uv_fd[out_slot] = uv_fd;
                p->stats.gpu_import++;
            } else {
                if (p->cfg.backend->release_preview_out)
                    p->cfg.backend->release_preview_out(s->dev, out_slot);
                p->stats.frames_dropped++;
                p->cfg.backend->requeue(s->dev, f.slot);
                return 1;
            }
        }
    }
    int bslot = -1;
    for (int i = 0; i < broker_slots(p); i++) if (!p->slot_busy[i]) { bslot = i; break; }
    if (bslot < 0) {
        if (p->cfg.enable_gpu && p->cfg.backend->release_preview_out)
            p->cfg.backend->release_preview_out(s->dev, out_slot);
        p->stats.frames_dropped++;
        p->cfg.backend->requeue(s->dev, f.slot);
        return 1;
    }
    unsigned char *dst = p->slots + (size_t)bslot * p->slot_bytes;
    int flipx = ((s->cam->rotate == 180) ? 1 : 0) ^ (s->cam->mirror ? 1 : 0);
    int flipy = (s->cam->rotate == 180) ? 1 : 0;
    int render_ok = 1;
    if (p->cfg.enable_gpu && s->egl_ready[out_slot]) {
        if (ipe_egl_slot_render(s->egl[out_slot], flipx, flipy, dst) != 0)
            render_ok = 0;
        else
            p->stats.gpu_render++;
    }
    /* Output slot may only be handed back after GPU render (success or
     * failure), never before it. */
    if (p->cfg.backend->release_preview_out)
        p->cfg.backend->release_preview_out(s->dev, out_slot);
    if (!render_ok) {
        p->stats.frames_dropped++;
        p->cfg.backend->requeue(s->dev, f.slot);
        return 1;
    }
    p->stats.frames++;
    p->seq++;
    p->slot_busy[bslot] = 1;
    if (p->sock >= 0) {
        int sr = send_frame(p->sock, (uint32_t)bslot, (uint32_t)s->active_w,
                            (uint32_t)s->active_h, p->seq);
        if (sr < 0 || sr != 21) {
            p->slot_busy[bslot] = 0;
            p->stats.frames_dropped++;
        } else {
            p->stats.frames_sent++;
        }
    } else {
        p->slot_busy[bslot] = 0;
    }
    p->cfg.backend->requeue(s->dev, f.slot);
    return 1;
}

int ipe_provider_shoot(struct ipe_provider *p, uint32_t shot, int photo_fd, int sock)
{
    if (!p || !p->active || !p->st.dev) {
        if (photo_fd >= 0) close(photo_fd);
        send_failed(sock, shot, "stream not active");
        return -1;
    }
    if (photo_fd < 0) { send_failed(sock, shot, "Shoot carried no photo fd"); return -1; }
    if (p->st.focus_active) {
        int best;
        if (p->st.focus_state == 2 && p->st.focus_fine_fom >= 0.0)
            best = p->st.focus_fine_best;
        else if (p->st.focus_best_fom >= 0.0)
            best = p->st.focus_best_pos;
        else if (p->st.focus_prev_pos >= 0)
            best = p->st.focus_prev_pos;
        else
            best = p->st.focus_pos;
        focus_finish(p, best, p->st.focus_notify);
    }
    unsigned char *jpeg = NULL; size_t len = 0; char err[256] = "";
    int rc = p->cfg.backend->capture_still(p->st.dev, NULL, &jpeg, &len, err, sizeof(err));
    /* VFE preview ring was restarted inside capture_still; immediately restore
     * IFE980 3A/IQ registers so subsequent preview frames stay calibrated. */
    if (p->st.a3_ready && p->cfg.a3 && p->cfg.a3->reapply)
        p->cfg.a3->reapply(p->st.a3, p->st.sensor_fd, p->st.vfe_fd);
    if (rc != 0 || !jpeg || len == 0) {
        free(jpeg); close(photo_fd);
        send_failed(sock, shot, err[0] ? err : "still failed");
        return -1;
    }
    if (write_all(photo_fd, jpeg, len) != 0) {
        free(jpeg); close(photo_fd); send_failed(sock, shot, "write photo failed"); return -1;
    }
    free(jpeg); close(photo_fd);
    send_shot(sock, shot, 0); send_shot(sock, shot, 1);
    p->stats.still_count++;
    return 0;
}

int ipe_provider_focus(struct ipe_provider *p, float x, float y, int sock)
{
    return focus_start(p, x, y, 1, sock);
}

void ipe_provider_handle_release(struct ipe_provider *p, uint32_t slot)
{
    if (p && slot < (uint32_t)IPE_BROKER_SLOTS) p->slot_busy[slot] = 0;
}

void ipe_provider_close_stream(struct ipe_provider *p) { stream_cleanup(p); }

int ipe_provider_request(struct ipe_provider *p, const unsigned char *buf, int len,
                         int in_fd, int sock)
{
    if (!p || !buf || len < 1) { if (in_fd >= 0) close(in_fd); return -1; }
    int kind = buf[0];
    if (kind == 1) {
        char id[64]; int n = len - 1; if (n > 63) n = 63;
        memcpy(id, buf + 1, (size_t)n); id[n] = 0;
        if (in_fd >= 0) close(in_fd);
        char err[256] = "";
        if (open_stream(p, id, sock, err, sizeof(err)) != 0) {
            send_failed(sock, 0, err); p->stats.last_open_errno = errno;
            return -1;
        }
        return 0;
    }
    if (kind == 2) { if (in_fd >= 0) close(in_fd); stream_cleanup(p); return 0; }
    if (kind == 6) { if (len >= 5) ipe_provider_handle_release(p, rd32(buf + 1)); if (in_fd >= 0) close(in_fd); return 0; }
    if (kind == 5) {
        uint32_t shot = len >= 5 ? rd32(buf + 1) : 0;
        ipe_provider_shoot(p, shot, in_fd, sock);
        return 0;
    }
    if (kind == 3 && len >= 9) { ipe_provider_focus(p, rdf32(buf + 1), rdf32(buf + 5), sock); if (in_fd >= 0) close(in_fd); return 0; }
    if (kind == 7 && len >= 19 && p->active && p->cfg.backend->set_manual) {
        p->cfg.backend->set_manual(p->st.dev, buf[1] != 0, rdf32(buf + 2), rdf32(buf + 6), rdf32(buf + 10), rdf32(buf + 14));
    }
    if (in_fd >= 0) close(in_fd);
    return 0;
}

uint32_t ipe_provider_active_w(const struct ipe_provider *p) { return p->active ? (uint32_t)p->st.active_w : 0; }
uint32_t ipe_provider_active_h(const struct ipe_provider *p) { return p->active ? (uint32_t)p->st.active_h : 0; }
int ipe_provider_active(const struct ipe_provider *p) { return p && p->active; }
const struct ipe_provider_stats *ipe_provider_get_stats(const struct ipe_provider *p) { return &p->stats; }

static int broker_slots(const struct ipe_provider *p) { return p->broker_slots; }
