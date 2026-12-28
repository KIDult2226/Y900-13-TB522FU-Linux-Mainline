/*
 * y900_dap_bridge.c - LADSPA stereo bridge to the vendor Dolby DAP2 helper.
 *
 * The Y900/TB522FU stock Android audio effect is a Bionic ARM64 library
 * (libswdapaidl.so).  It cannot be loaded into PipeWire's glibc process, so
 * this LADSPA plugin spawns a small Bionic helper and exchanges fixed
 * 512-frame stereo float blocks over a full-duplex Unix socket.
 *
 * Audio ports are F32P 48 kHz stereo. The plugin keeps a small frame FIFO so
 * the helper can be called synchronously from PipeWire's filter-chain process
 * without blocking graph startup.
 *
 * The plugin also connects a small PipeWire client to the main daemon and
 * watches the effective channelVolumes of the physical HiFi speaker sink.
 * That linear volume is converted to Q4 dB exactly like stock
 * libdlbvolaidl/libdlbpreg (max stereo channel, 20*log10(v)*16, clamped
 * [-2080, 0], tiny-volume floor -130 dB) and forwarded to the helper, which
 * calls Dap2Process::setParam('preg') -> dap_cpdp_pregain_set.  The filter
 * chain's own nodes are left at unity; only the hardware sink owns the
 * external attenuation, so the volume management is not applied twice.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <pipewire/pipewire.h>
#include <pipewire/context.h>
#include <pipewire/core.h>
#include <pipewire/keys.h>
#include <pipewire/loop.h>
#include <pipewire/node.h>
#include <pipewire/properties.h>
#include <pipewire/proxy.h>
#include <pipewire/thread-loop.h>
#include <spa/param/props.h>
#include <spa/pod/iter.h>
#include <spa/utils/dict.h>
#include <spa/utils/hook.h>
#include <spa/utils/type.h>

typedef float LADSPA_Data;
typedef void *LADSPA_Handle;
typedef int LADSPA_PortDescriptor;
typedef int LADSPA_Properties;
typedef struct LADSPA_PortRangeHint {
    int HintDescriptor;
    LADSPA_Data LowerBound;
    LADSPA_Data UpperBound;
} LADSPA_PortRangeHint;
typedef struct LADSPA_Descriptor {
    unsigned long UniqueID;
    const char *Label;
    LADSPA_Properties Properties;
    const char *Name;
    const char *Maker;
    const char *Copyright;
    unsigned long PortCount;
    const LADSPA_PortDescriptor *PortDescriptors;
    const char **PortNames;
    const LADSPA_PortRangeHint *PortRangeHints;
    void *ImplementationData;
    void *(*instantiate)(const struct LADSPA_Descriptor *, unsigned long);
    void (*connect_port)(void *, unsigned long, LADSPA_Data *);
    void (*activate)(void *);
    void (*run)(void *, unsigned long);
    void (*run_adding)(void *, unsigned long);
    void (*set_run_adding_gain)(void *, LADSPA_Data);
    void (*deactivate)(void *);
    void (*cleanup)(void *);
} LADSPA_Descriptor;

#define LADSPA_PORT_INPUT 0x1
#define LADSPA_PORT_OUTPUT 0x2
#define LADSPA_PORT_CONTROL 0x4
#define LADSPA_PORT_AUDIO 0x8

#define BLOCK_FRAMES 512UL
#define CHANNELS 2UL
#define SAMPLE_RATE 48000UL
#define OUT_RING_FRAMES 16384UL
#define PATH_CAP 1024UL
#define MSG_NOSIGNAL_FLAG 0x4000 /* Linux MSG_NOSIGNAL */
#define PREGAIN_CODE 0x67657270 /* 'preg' little-endian Dap2Process param id */
#define PREGAIN_MIN -2080
#define PREGAIN_MAX 0
/* 0x34a9c652 in libdlbpreg: -130 dB linear amplitude threshold. */
#define VOLUME_TINY 3.1623000040781335e-7f

struct dap_bridge {
    LADSPA_Data *port[4];
    int sock_fd;
    int ctl_fd;
    pid_t child;
    int started;
    int failed;
    float pending[BLOCK_FRAMES * CHANNELS];
    unsigned long pending_frames;
    float out_ring[OUT_RING_FRAMES * CHANNELS];
    unsigned long out_rd;
    unsigned long out_wr;
    unsigned long out_count;
    unsigned long rate;
    char helper[PATH_CAP];
    char params[PATH_CAP];
    char libdir[PATH_CAP];
    char ld_env[PATH_CAP + 64];
    char pidfile[PATH_CAP];
    char vol_node[PATH_CAP];
    int pregain_q4;
    int vol_logged;
    struct pw_thread_loop *pw_loop;
    struct pw_context *pw_context;
    struct pw_core *pw_core;
    struct pw_registry *pw_registry;
    struct pw_node *pw_node;
    struct spa_hook core_listener;
    struct spa_hook registry_listener;
    struct spa_hook node_listener;
    int monitor_started;
};

static const char *k_names[4] = {"Input L", "Input R", "Output L", "Output R"};
static const LADSPA_PortDescriptor k_ports[4] = {
    LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
    LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
    LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO,
    LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO,
};
static const LADSPA_PortRangeHint k_hints[4] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}};

static void log_msg(const char *s)
{
    (void)!write(2, "y900-dap-bridge: ", 17);
    (void)!write(2, s, strlen(s));
    (void)!write(2, "\n", 1);
}

static void log_pregain(int q4)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "PipeWire sink volume -> pregain_q4=%d", q4);
    log_msg(buf);
}

static int copy_env_path(char *dst, size_t cap, const char *env, const char *fallback)
{
    const char *v = getenv(env);
    if (!v || !*v)
        v = fallback;
    size_t n = strlen(v);
    if (n >= cap)
        return -1;
    memcpy(dst, v, n + 1);
    return 0;
}

static void send_pregain(struct dap_bridge *p)
{
    if (p->ctl_fd < 0)
        return;
    int v = __atomic_load_n(&p->pregain_q4, __ATOMIC_RELAXED);
    (void)send(p->ctl_fd, &v, sizeof(v), MSG_NOSIGNAL_FLAG);
}

static void apply_volume_linear(struct dap_bridge *p, float volume)
{
    int q4;
    if (!(volume > 0.0f) || volume <= VOLUME_TINY) {
        q4 = PREGAIN_MIN;
    } else if (volume >= 1.0f) {
        q4 = PREGAIN_MAX;
    } else {
        double db = 20.0 * log10((double)volume);
        q4 = (int)(db * 16.0); /* fcvtzs #4 (truncate toward zero) */
        if (q4 < PREGAIN_MIN)
            q4 = PREGAIN_MIN;
        if (q4 > PREGAIN_MAX)
            q4 = PREGAIN_MAX;
    }
    int old = __atomic_exchange_n(&p->pregain_q4, q4, __ATOMIC_RELAXED);
    if (old != q4 || !p->vol_logged) {
        send_pregain(p);
        if (!p->vol_logged) {
            p->vol_logged = 1;
            log_pregain(q4);
        }
    }
}

static void on_node_param(void *data, int seq, uint32_t id, uint32_t index,
                          uint32_t next, const struct spa_pod *param)
{
    struct dap_bridge *p = (struct dap_bridge *)data;
    (void)seq;
    (void)index;
    (void)next;
    if (id != SPA_PARAM_Props || !param)
        return;
    const struct spa_pod_prop *prop =
        spa_pod_find_prop(param, NULL, SPA_PROP_channelVolumes);
    if (!prop)
        return;
    uint32_t n = 0, val_size = 0, val_type = 0;
    const void *vals = spa_pod_get_array_full(&prop->value, &n, &val_size, &val_type);
    if (!vals || val_type != SPA_TYPE_Float || val_size != sizeof(float) || n == 0)
        return;
    const float *vols = (const float *)vals;
    float maxv = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        if (vols[i] > maxv)
            maxv = vols[i];
    }
    apply_volume_linear(p, maxv);
}

static const struct pw_node_events node_events = {
    .version = PW_VERSION_NODE_EVENTS,
    .param = on_node_param,
};

static void on_registry_global(void *data, uint32_t id, uint32_t permissions,
                               const char *type, uint32_t version,
                               const struct spa_dict *props)
{
    struct dap_bridge *p = (struct dap_bridge *)data;
    (void)permissions;
    (void)version;
    if (!type || strcmp(type, PW_TYPE_INTERFACE_Node) != 0 || !props || p->pw_node)
        return;
    const char *name = spa_dict_lookup(props, PW_KEY_NODE_NAME);
    if (!name)
        return;
    if (strcmp(name, p->vol_node) != 0 &&
        !strstr(name, "HiFi__Speaker__sink"))
        return;
    p->pw_node = (struct pw_node *)pw_registry_bind(p->pw_registry, id,
                                                    PW_TYPE_INTERFACE_Node,
                                                    PW_VERSION_NODE, 0);
    if (!p->pw_node) {
        log_msg("volume node bind failed");
        return;
    }
    pw_node_add_listener(p->pw_node, &p->node_listener, &node_events, p);
    uint32_t pid = SPA_PARAM_Props;
    pw_node_subscribe_params(p->pw_node, &pid, 1);
    pw_node_enum_params(p->pw_node, 0, SPA_PARAM_Props, 0, UINT32_MAX, NULL);
    log_msg("physical speaker sink volume monitor subscribed");
}

static void on_registry_global_remove(void *data, uint32_t id)
{
    (void)data;
    (void)id;
}

static const struct pw_registry_events registry_events = {
    .version = PW_VERSION_REGISTRY_EVENTS,
    .global = on_registry_global,
    .global_remove = on_registry_global_remove,
};

static void on_core_error(void *data, uint32_t id, int seq, int res,
                          const char *message)
{
    (void)data;
    (void)id;
    (void)seq;
    (void)res;
    log_msg(message ? message : "PipeWire core error");
}

static const struct pw_core_events core_events = {
    .version = PW_VERSION_CORE_EVENTS,
    .error = on_core_error,
};

static void stop_monitor(struct dap_bridge *p)
{
    if (!p->pw_loop)
        return;
    if (p->monitor_started)
        pw_thread_loop_stop(p->pw_loop);
    pw_thread_loop_lock(p->pw_loop);
    if (p->pw_node) {
        spa_hook_remove(&p->node_listener);
        pw_proxy_destroy((struct pw_proxy *)p->pw_node);
        p->pw_node = NULL;
    }
    if (p->pw_registry) {
        spa_hook_remove(&p->registry_listener);
        pw_proxy_destroy((struct pw_proxy *)p->pw_registry);
        p->pw_registry = NULL;
    }
    if (p->pw_core) {
        spa_hook_remove(&p->core_listener);
        pw_core_disconnect(p->pw_core);
        p->pw_core = NULL;
    }
    pw_thread_loop_unlock(p->pw_loop);
    if (p->pw_context) {
        pw_context_destroy(p->pw_context);
        p->pw_context = NULL;
    }
    pw_thread_loop_destroy(p->pw_loop);
    p->pw_loop = NULL;
    p->monitor_started = 0;
}

static void start_monitor(struct dap_bridge *p)
{
    int argc = 0;
    char **argv = NULL;
    pw_init(&argc, &argv);
    p->pw_loop = pw_thread_loop_new("y900-dap-vol", NULL);
    if (!p->pw_loop) {
        log_msg("volume monitor thread loop failed");
        return;
    }
    p->pw_context = pw_context_new(pw_thread_loop_get_loop(p->pw_loop), NULL, 0);
    if (!p->pw_context) {
        log_msg("volume monitor context failed");
        stop_monitor(p);
        return;
    }
    pw_thread_loop_lock(p->pw_loop);
    p->pw_core = pw_context_connect(p->pw_context, NULL, 0);
    if (!p->pw_core) {
        pw_thread_loop_unlock(p->pw_loop);
        log_msg("volume monitor connect failed");
        stop_monitor(p);
        return;
    }
    pw_core_add_listener(p->pw_core, &p->core_listener, &core_events, p);
    p->pw_registry = pw_core_get_registry(p->pw_core, PW_VERSION_REGISTRY, 0);
    pw_registry_add_listener(p->pw_registry, &p->registry_listener,
                             &registry_events, p);
    pw_thread_loop_unlock(p->pw_loop);
    if (pw_thread_loop_start(p->pw_loop) < 0) {
        log_msg("volume monitor start failed");
        stop_monitor(p);
        return;
    }
    p->monitor_started = 1;
}

static int send_full(int fd, const void *buf, size_t len)
{
    const char *p = (const char *)buf;
    while (len) {
        ssize_t r = send(fd, p, len, MSG_NOSIGNAL_FLAG);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (r == 0)
            return -1;
        p += (size_t)r;
        len -= (size_t)r;
    }
    return 0;
}

static int recv_full(int fd, void *buf, size_t len)
{
    char *p = (char *)buf;
    while (len) {
        ssize_t r = recv(fd, p, len, 0);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (r == 0)
            return -1;
        p += (size_t)r;
        len -= (size_t)r;
    }
    return 0;
}

static int exchange_block(struct dap_bridge *p, const float *in, float *out)
{
    if (send_full(p->sock_fd, in, BLOCK_FRAMES * CHANNELS * sizeof(float)) < 0)
        return -1;
    return recv_full(p->sock_fd, out, BLOCK_FRAMES * CHANNELS * sizeof(float));
}

static void close_helper(struct dap_bridge *p)
{
    if (p->ctl_fd >= 0) {
        close(p->ctl_fd);
        p->ctl_fd = -1;
    }
    if (p->sock_fd >= 0) {
        shutdown(p->sock_fd, SHUT_RDWR);
        close(p->sock_fd);
        p->sock_fd = -1;
    }
    if (p->child > 0) {
        int status = 0;
        pid_t r = waitpid(p->child, &status, WNOHANG);
        if (r == 0) {
            kill(p->child, SIGTERM);
            for (int i = 0; i < 100; i++) {
                r = waitpid(p->child, &status, WNOHANG);
                if (r != 0)
                    break;
                usleep(1000);
            }
            if (r == 0) {
                kill(p->child, SIGKILL);
                (void)waitpid(p->child, &status, 0);
            }
        }
        p->child = -1;
    }
}

static int start_helper(struct dap_bridge *p)
{
    int sv[2] = {-1, -1};
    int ctl[2] = {-1, -1};
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0) {
        log_msg("socketpair failed");
        return -1;
    }
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, ctl) < 0) {
        log_msg("control socketpair failed");
        close(sv[0]);
        close(sv[1]);
        return -1;
    }
    pid_t child = fork();
    if (child < 0) {
        log_msg("fork failed");
        close(sv[0]);
        close(sv[1]);
        close(ctl[0]);
        close(ctl[1]);
        return -1;
    }
    if (child == 0) {
        /* Child: fd 0/1 = audio socket, fd 3 = pregain control socket. */
        if (dup2(sv[0], STDIN_FILENO) < 0 ||
            dup2(sv[0], STDOUT_FILENO) < 0 ||
            dup2(ctl[0], 3) < 0)
            _exit(127);
        for (int fd = 4; fd < 1024; fd++)
            close(fd);
        char *argv[7];
        argv[0] = p->helper;
        argv[1] = p->params;
        argv[2] = (char *)"1";
        argv[3] = (char *)"1";
        argv[4] = (char *)"0";
        argv[5] = p->pidfile;
        argv[6] = NULL;
        char *envp[3];
        envp[0] = p->ld_env;
        envp[1] = (char *)"PATH=/usr/bin:/bin";
        envp[2] = NULL;
        execve(p->helper, argv, envp);
        _exit(127);
    }
    close(sv[0]);
    close(ctl[0]);
    p->sock_fd = sv[1];
    p->ctl_fd = ctl[1];
    p->child = child;
    p->started = 1;
    p->failed = 0;
    /* Push the current hardware-sink volume before the first audio block. */
    send_pregain(p);

    /* Warm up: this forces Bionic loader and Dap2Process::init before the
     * first audio callback. Discard the warmed-up silence block. */
    float zeros[BLOCK_FRAMES * CHANNELS];
    float tmp[BLOCK_FRAMES * CHANNELS];
    memset(zeros, 0, sizeof(zeros));
    if (exchange_block(p, zeros, tmp) < 0) {
        log_msg("helper warmup failed");
        p->failed = 1;
        close_helper(p);
        return -1;
    }
    return 0;
}

static LADSPA_Handle instantiate(const LADSPA_Descriptor *desc, unsigned long rate)
{
    (void)desc;
    if (rate != SAMPLE_RATE)
        return NULL;
    struct dap_bridge *p = (struct dap_bridge *)calloc(1, sizeof(*p));
    if (!p)
        return NULL;
    p->sock_fd = -1;
    p->ctl_fd = -1;
    p->child = -1;
    p->rate = rate;
    if (copy_env_path(p->helper, sizeof(p->helper), "Y900_DOLBY_HELPER",
                      "/usr/lib/y900-dolby/bin/y900-dap-helper") < 0 ||
        copy_env_path(p->params, sizeof(p->params), "Y900_DOLBY_PARAMS",
                      "/usr/share/y900-dolby/profiles/music-landscape.params") < 0 ||
        copy_env_path(p->libdir, sizeof(p->libdir), "Y900_DOLBY_LIBDIR",
                      "/usr/lib/y900-dolby/lib64") < 0 ||
        copy_env_path(p->vol_node, sizeof(p->vol_node), "Y900_DOLBY_VOLUME_NODE",
                      "alsa_output.platform-sound.HiFi__Speaker__sink") < 0) {
        free(p);
        return NULL;
    }
    int n = snprintf(p->ld_env, sizeof(p->ld_env), "LD_LIBRARY_PATH=%s", p->libdir);
    if (n < 0 || (size_t)n >= sizeof(p->ld_env)) {
        free(p);
        return NULL;
    }
    const char *xdg = getenv("XDG_RUNTIME_DIR");
    n = snprintf(p->pidfile, sizeof(p->pidfile), "%s/y900-dolby-helper.pid",
                 (xdg && *xdg) ? xdg : "/tmp");
    if (n < 0 || (size_t)n >= sizeof(p->pidfile)) {
        free(p);
        return NULL;
    }
    p->pregain_q4 = 0;
    start_monitor(p);
    return p;
}

static void connect_port(LADSPA_Handle h, unsigned long port, LADSPA_Data *data)
{
    struct dap_bridge *p = (struct dap_bridge *)h;
    if (port < 4)
        p->port[port] = data;
}

static void reset_queues(struct dap_bridge *p)
{
    p->pending_frames = 0;
    p->out_rd = 0;
    p->out_wr = 0;
    p->out_count = 0;
}

static void activate(LADSPA_Handle h)
{
    struct dap_bridge *p = (struct dap_bridge *)h;
    reset_queues(p);
    if (!p->started)
        (void)start_helper(p);
}

static void append_out(struct dap_bridge *p, const float *block)
{
    if (p->out_count + BLOCK_FRAMES > OUT_RING_FRAMES) {
        log_msg("output ring overflow; dropping block");
        p->out_rd = p->out_wr;
        p->out_count = 0;
    }
    for (unsigned long i = 0; i < BLOCK_FRAMES; i++) {
        p->out_ring[p->out_wr * CHANNELS] = block[i * CHANNELS];
        p->out_ring[p->out_wr * CHANNELS + 1] = block[i * CHANNELS + 1];
        p->out_wr = (p->out_wr + 1) % OUT_RING_FRAMES;
    }
    p->out_count += BLOCK_FRAMES;
}

static void run(LADSPA_Handle h, unsigned long count)
{
    struct dap_bridge *p = (struct dap_bridge *)h;
    LADSPA_Data *in_l = p->port[0], *in_r = p->port[1];
    LADSPA_Data *out_l = p->port[2], *out_r = p->port[3];
    if (!in_l || !in_r || !out_l || !out_r)
        return;
    if (!p->started && !p->failed)
        (void)start_helper(p);

    for (unsigned long j = 0; j < count; j++) {
        float xl = in_l[j], xr = in_r[j];
        if (p->failed) {
            out_l[j] = xl;
            out_r[j] = xr;
            continue;
        }
        p->pending[p->pending_frames * CHANNELS] = xl;
        p->pending[p->pending_frames * CHANNELS + 1] = xr;
        p->pending_frames++;
        if (p->pending_frames == BLOCK_FRAMES) {
            float block[BLOCK_FRAMES * CHANNELS];
            if (exchange_block(p, p->pending, block) < 0) {
                log_msg("helper communication failed; switching to passthrough");
                p->failed = 1;
                out_l[j] = xl;
                out_r[j] = xr;
                continue;
            }
            p->pending_frames = 0;
            append_out(p, block);
        }
        if (p->out_count > 0) {
            out_l[j] = p->out_ring[p->out_rd * CHANNELS];
            out_r[j] = p->out_ring[p->out_rd * CHANNELS + 1];
            p->out_rd = (p->out_rd + 1) % OUT_RING_FRAMES;
            p->out_count--;
        } else {
            out_l[j] = 0.0f;
            out_r[j] = 0.0f;
        }
    }
}

static void cleanup(LADSPA_Handle h)
{
    struct dap_bridge *p = (struct dap_bridge *)h;
    if (!p)
        return;
    close_helper(p);
    stop_monitor(p);
    free(p);
}

const LADSPA_Descriptor *ladspa_descriptor(unsigned long index)
{
    static const LADSPA_Descriptor desc = {
        .UniqueID = 0x59393001,
        .Label = "y900_dap_bridge",
        .Properties = 0,
        .Name = "Y900 Dolby DAP bridge (48 kHz)",
        .Maker = "TB522FU",
        .Copyright = "GPL-2.0-only",
        .PortCount = 4,
        .PortDescriptors = k_ports,
        .PortNames = k_names,
        .PortRangeHints = k_hints,
        .instantiate = instantiate,
        .connect_port = connect_port,
        .activate = activate,
        .run = run,
        .cleanup = cleanup,
    };
    return index == 0 ? &desc : NULL;
}
