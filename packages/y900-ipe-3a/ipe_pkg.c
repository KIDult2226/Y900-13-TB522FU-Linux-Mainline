/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipe_pkg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

static const char *const names[B_COUNT] = {
    "fw","iq","strp","cdm","cdmarr","streams","dmi","clk","in","out",
    "outuv","scratch","int0","int1","int2","pkt"
};
int ipe_buf_id(const char *s)
{
    for (int i = 0; i < B_COUNT; i++)
        if (!strcmp(s, names[i])) return i;
    return -1;
}
const char *ipe_buf_name(int id)
{
    return id >= 0 && id < B_COUNT ? names[id] : "?";
}

static long plan_num(const char *json, const char *key, long def)
{
    char pat[128];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return def;
    p = strchr(p + strlen(pat), ':');
    if (!p) return def;
    return strtol(p + 1, NULL, 10);
}

static int load_one(const char *dir, const char *name, uint8_t **buf,
                    size_t *len, size_t cap, char *err, size_t elen)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(err, elen, "missing %s", path);
        return -1;
    }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    long n = ftell(f);
    if (n < 0 || (cap && (size_t)n > cap)) {
        snprintf(err, elen, "bad size %ld for %s (cap %zu)", n, name, cap);
        fclose(f); return -1;
    }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return -1; }
    uint8_t *m = malloc((size_t)n + 1);
    if (!m) { fclose(f); return -1; }
    size_t got = fread(m, 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n) { free(m); return -1; }
    m[n] = 0;
    *buf = m; *len = (size_t)n;
    return 0;
}

int ipe_pkg_load(const char *dir, struct ipe_pkg **out, char *err, size_t elen)
{
    *out = NULL;
    if (!dir || !*dir) { snprintf(err, elen, "empty package dir"); return -1; }
    struct ipe_pkg *p = calloc(1, sizeof(*p));
    if (!p) return -1;
    snprintf(p->dir, sizeof(p->dir), "%s", dir);
    uint8_t *plan = NULL; size_t plan_len = 0;
    if (load_one(dir, "plan.json", &plan, &plan_len, 1u << 20, err, elen)) {
        free(p); return -1;
    }
    char *json = (char *)plan;
    p->width = (int)plan_num(json, "width", 0);
    p->height = (int)plan_num(json, "height", 0);
    p->plane_off = (int)plan_num(json, "plane_off", p->width * p->height);
    p->strp_size = (size_t)plan_num(json, "strp_size", 0);
    p->iq_size = (size_t)plan_num(json, "iq_size", 0);
    p->cdm_size = (size_t)plan_num(json, "cdm_size", 1u << 20);
    p->cdmarr_size = (size_t)plan_num(json, "cdmarr_size", 0);
    p->streams_size = (size_t)plan_num(json, "streams_size", 0);
    p->dmi_size = (size_t)plan_num(json, "dmi_size", 0);
    const char *ins = strstr(json, "\"int_sizes\"");
    if (ins) {
        const char *ob = strchr(ins, '{');
        const char *cb = ob ? strchr(ob, '}') : NULL;
        if (ob && cb && cb > ob && (size_t)(cb - ob) < 512) {
            char blk[512];
            size_t n = (size_t)(cb - ob);
            memcpy(blk, ob, n); blk[n] = 0;
            p->int_sizes[0] = (size_t)plan_num(blk, "int0", 0);
            p->int_sizes[1] = (size_t)plan_num(blk, "int1", 0);
            p->int_sizes[2] = (size_t)plan_num(blk, "int2", 0);
        }
    }
    free(plan);
    if (p->width < 16 || p->height < 16 || (p->width & 1) || (p->height & 1)) {
        snprintf(err, elen, "bad plan dims %dx%d", p->width, p->height);
        goto bad;
    }
    p->img_size = (size_t)p->width * (size_t)p->height * 3 / 2;
    if (p->strp_size == 0 || p->iq_size == 0 || p->cdmarr_size == 0 ||
        p->streams_size == 0 || p->dmi_size == 0) {
        snprintf(err, elen, "plan missing sizes");
        goto bad;
    }
    if (load_one(dir, "cfg.bin", &p->cfg, &p->cfg_size, 0, err, elen) ||
        load_one(dir, "fw.bin", &p->fw, &p->fw_len, 0, err, elen) ||
        load_one(dir, "iq.bin", &p->iq, &p->iq_len, p->iq_size, err, elen) ||
        load_one(dir, "strp.bin", &p->strp, &p->strp_len, p->strp_size, err, elen) ||
        load_one(dir, "cdmarr.bin", &p->cdmarr, &p->cdmarr_len, p->cdmarr_size, err, elen) ||
        load_one(dir, "streams.bin", &p->streams, &p->streams_len, p->streams_size, err, elen) ||
        load_one(dir, "dmi.bin", &p->dmi, &p->dmi_len, p->dmi_size, err, elen) ||
        load_one(dir, "clk.bin", &p->clk, &p->clk_len, 1u << 20, err, elen))
        goto bad;
    /* Load raw patches.txt for iq_patch indexing and parse into compact table. */
    uint8_t *praw = NULL; size_t praw_len = 0;
    if (load_one(dir, "patches.txt", &praw, &praw_len, 1u << 20, err, elen))
        goto bad;
    p->patches_raw = (char *)praw;
    p->patches_raw_len = praw_len;
    int cap = 256;
    p->patches = calloc((size_t)cap, sizeof(*p->patches));
    if (!p->patches) goto bad;
    const char *cur = p->patches_raw;
    const char *end = p->patches_raw + p->patches_raw_len;
    while (cur < end) {
        const char *nl = memchr(cur, '\n', (size_t)(end - cur));
        size_t l = nl ? (size_t)(nl - cur) : (size_t)(end - cur);
        if (l > 0 && l < 127) {
            char line[128], dn[32], sn[32];
            unsigned doff = 0, soff = 0;
            memcpy(line, cur, l);
            line[l] = '\0';
            if (sscanf(line, "%31s %31s %u %u", dn, sn, &doff, &soff) == 4) {
                int di = ipe_buf_id(dn), si = ipe_buf_id(sn);
                if (di < 0 || si < 0) {
                    snprintf(err, elen, "bad patch names %s %s", dn, sn);
                    goto bad;
                }
                if (p->npatches == cap) {
                    cap *= 2;
                    struct ipe_patch *np = realloc(p->patches, (size_t)cap * sizeof(*np));
                    if (!np) goto bad;
                    p->patches = np;
                }
                p->patches[p->npatches++] = (struct ipe_patch){
                    .dst = (uint8_t)di, .src = (uint8_t)si,
                    .dst_off = doff, .src_off = soff
                };
            }
        }
        if (!nl) break;
        cur = nl + 1;
    }
    if (p->npatches == 0) { snprintf(err, elen, "no patches"); goto bad; }
    *out = p;
    return 0;
bad:
    ipe_pkg_free(p);
    return -1;
}

void ipe_pkg_free(struct ipe_pkg *p)
{
    if (!p) return;
    free(p->patches); free(p->patches_raw); free(p->cfg); free(p->fw); free(p->iq); free(p->strp);
    free(p->cdmarr); free(p->streams); free(p->dmi); free(p->clk);
    free(p);
}
