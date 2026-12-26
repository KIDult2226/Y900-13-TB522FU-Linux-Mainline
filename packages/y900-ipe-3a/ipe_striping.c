/* SPDX-License-Identifier: GPL-2.0-or-later */
#define _GNU_SOURCE
#include "ipe_striping.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t even_ceil_div4(uint32_t v)
{
    uint32_t q = (v + 3u) / 4u;
    if (q & 1u)
        q += 1u;
    return q;
}

uint32_t ipe_striping_calc_extra_passes(uint32_t width, uint32_t height)
{
    uint32_t pw = width, ph = height, extra = 0;
    for (uint32_t e = 0; e < 3u; e++) {
        uint32_t dw = (e == 0u) ? (pw / 4u) : even_ceil_div4(pw);
        uint32_t dh = (e == 0u) ? (ph / 4u) : even_ceil_div4(ph);
        if (dw & 1u) dw += 1u;
        if (dh & 1u) dh += 1u;
        if (dw < Y900_IPE_ICA_MIN_W || dh < Y900_IPE_ICA_MIN_H)
            break;
        extra++;
        pw = dw;
        ph = dh;
    }
    return extra;
}

int ipe_striping_validate_hdr(const uint8_t *strp, size_t len,
                              uint32_t *out_passes, uint16_t *out_nsu,
                              uint16_t *out_nsm, uint32_t *out_tot)
{
    if (!strp || len < 68u)
        return -EINVAL;
    uint16_t nsu = rd16(strp + 56u);
    uint16_t nsm = rd16(strp + 58u);
    uint32_t tot = rd32(strp + 60u);
    uint32_t passes = rd32(strp + 64u);
    if (nsu == 0u || nsm == 0u || nsu > nsm || tot < 68u || tot > len ||
        passes == 0u || passes > 4u)
        return -EPROTO;
    if (out_passes) *out_passes = passes;
    if (out_nsu) *out_nsu = nsu;
    if (out_nsm) *out_nsm = nsm;
    if (out_tot) *out_tot = tot;
    return 0;
}

static int write_file_all(const char *path, const uint8_t *data, size_t len)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0)
        return -errno;
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            int e = -errno;
            close(fd);
            return e;
        }
        off += (size_t)n;
    }
    close(fd);
    return 0;
}

static pthread_mutex_t g_striping_mu = PTHREAD_MUTEX_INITIALIZER;

int ipe_striping_maybe_exec_helper(const struct ipe_pkg *pkg,
                                   const uint8_t *cfg_override,
                                   size_t cfg_override_len,
                                   const char *helper_path,
                                   uint8_t **out_buf, size_t *out_len)
{
    if (out_buf) *out_buf = NULL;
    if (out_len) *out_len = 0;
    if (!helper_path || !*helper_path)
        return 1; /* static HWL strp.bin mode */
    if (!pkg || !out_buf || !out_len)
        return -EINVAL;
    if (access(helper_path, X_OK) != 0)
        return -ENOENT;

    const uint8_t *cfg_ptr = cfg_override ? cfg_override : pkg->cfg;
    size_t cfg_len = cfg_override ? cfg_override_len : pkg->cfg_size;
    if (!cfg_ptr || cfg_len < 14252u || !pkg->iq || pkg->iq_len < 7084u)
        return -EINVAL;

    char tmpdir[] = "/tmp/y900-ipe-sl-XXXXXX";
    if (!mkdtemp(tmpdir))
        return -errno;

    char cfg_p[256], iq_p[256], out_p[256];
    snprintf(cfg_p, sizeof(cfg_p), "%s/cfg.bin", tmpdir);
    snprintf(iq_p, sizeof(iq_p), "%s/iq.bin", tmpdir);
    snprintf(out_p, sizeof(out_p), "%s/strp.bin", tmpdir);

    int rc = write_file_all(cfg_p, cfg_ptr, cfg_len);
    if (!rc) rc = write_file_all(iq_p, pkg->iq, pkg->iq_len);
    if (!rc) {
        char titan_s[32], hw_s[16], passes_s[16];
        uint32_t iq_passes = (uint32_t)(pkg->iq_len / 7084u);
        if (iq_passes == 0u) iq_passes = 1u;
        snprintf(titan_s, sizeof(titan_s), "%u", Y900_IPE_SL_TITAN_VERSION);
        snprintf(hw_s, sizeof(hw_s), "%u", Y900_IPE_SL_HW_VERSION);
        snprintf(passes_s, sizeof(passes_s), "%u", iq_passes);

        pthread_mutex_lock(&g_striping_mu);
        pid_t pid = fork();
        if (pid == 0) {
            char *argv[] = {
                (char *)helper_path,
                "--cfg-in", cfg_p,
                "--iq-in", iq_p,
                "--iq-passes", passes_s,
                "--iq-as-ica",
                "--titan", titan_s,
                "--hw-ver", hw_s,
                "--max-cores", "0",
                "--out", out_p,
                NULL
            };
            execv(helper_path, argv);
            _exit(127);
        }
        if (pid < 0) {
            rc = -errno;
        } else {
            int st = 0;
            while (waitpid(pid, &st, 0) < 0 && errno == EINTR) ;
            if (!WIFEXITED(st) || WEXITSTATUS(st) != 0)
                rc = -EIO;
        }
        pthread_mutex_unlock(&g_striping_mu);
    }

    if (!rc) {
        int fd = open(out_p, O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            rc = -errno;
        } else {
            struct stat sb;
            if (fstat(fd, &sb) != 0 || sb.st_size < 68 || (size_t)sb.st_size > pkg->strp_size) {
                rc = -ERANGE;
            } else {
                uint8_t *buf = malloc((size_t)sb.st_size);
                if (!buf) {
                    rc = -ENOMEM;
                } else {
                    size_t got = 0;
                    while (got < (size_t)sb.st_size) {
                        ssize_t n = read(fd, buf + got, (size_t)sb.st_size - got);
                        if (n <= 0) {
                            if (n < 0 && errno == EINTR) continue;
                            rc = -EIO;
                            break;
                        }
                        got += (size_t)n;
                    }
                    if (!rc)
                        rc = ipe_striping_validate_hdr(buf, (size_t)sb.st_size, NULL, NULL, NULL, NULL);
                    if (rc) {
                        free(buf);
                    } else {
                        *out_buf = buf;
                        *out_len = (size_t)sb.st_size;
                    }
                }
            }
            close(fd);
        }
    }

    unlink(cfg_p);
    unlink(iq_p);
    unlink(out_p);
    rmdir(tmpdir);
    return rc;
}
