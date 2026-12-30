/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "iq_patch.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int iq_env_flag(const char *name, int def)
{
    const char *v = getenv(name);
    if (!v || !*v) return def;
    if (!strcmp(v, "0") || !strcmp(v, "off") || !strcmp(v, "false") ||
        !strcmp(v, "OFF") || !strcmp(v, "FALSE"))
        return 0;
    return 1;
}

int linear_gamma152_enabled(void)
{
    /* Default 0 (#147): frozen IPE680 HWL already de-gammas VFE sRGB and
     * re-encodes sRGB in Gamma152.  Explicit Mode0 also forces Gamma152 off. */
    if (!iq_env_flag("Y900_IPE_DYN_IQ", 1))
        return 0;
    return iq_env_flag("Y900_IPE_LINEAR_GAMMA152", 0);
}

static uint32_t enc_s12_q7(float v)
{
    long q = lroundf(clampf(v * 128.0f, -2048.0f, 2047.0f));
    return (uint32_t)(q & 0xfffL);
}

static int is_protected(const struct ipe_iq_index *idx, uint32_t off)
{
    for (size_t i = 0; i < idx->n_protected; i++) {
        uint32_t p = idx->protected_offs[i];
        if (off < p + 4u && off + 4u > p)
            return 1;
    }
    return 0;
}

static int safe_wr32(const struct ipe_iq_index *idx, uint8_t *streams,
                     uint32_t off, uint32_t val)
{
    if (!idx || !streams || (size_t)off + 4u > idx->streams_len)
        return -ERANGE;
    if (is_protected(idx, off))
        return -EPERM;
    wr32(streams + off, val);
    return 0;
}

struct pmap_entry { uint32_t dst_off, src_off; };

static int find_src_off(const struct pmap_entry *arr, size_t n,
                        uint32_t dst_off, uint32_t *out)
{
    for (size_t i = 0; i < n; i++) {
        if (arr[i].dst_off == dst_off) {
            *out = arr[i].src_off;
            return 0;
        }
    }
    return -ENOENT;
}

static void record_reg(struct ipe_iq_index *idx, uint32_t arr_slot,
                       uint32_t reg_addr, uint32_t val_off)
{
    /* arr_slot matches fw.bin 0x24 + slot*4:
     * 0=PreLTM, 1=PostLTM, 2..5=Anr{Full,Dc4,Dc16,Dc64},
     * 6..9=Tf{Full,Dc4,Dc16,Dc64}, 18..21=LtmMp{Full,Dc4,Dc16,Dc64}. */
    if (arr_slot == 0) {
        if (reg_addr == 0x10268u) idx->hnr111_lut_off = val_off;
    } else if (arr_slot == 1) {
        if (reg_addr == 0x15760u) idx->cc141_en_off = val_off;
        else if (reg_addr == 0x15768u) idx->cc141_mat_off = val_off;
        else if (reg_addr == 0x11674u) idx->ce121_g0_off = val_off;
        else if (reg_addr == 0x1167cu) idx->ce121_g1_off = val_off;
        else if (reg_addr == 0x11c74u) idx->asf352_gain_off = val_off;
        else if (reg_addr == 0x11d80u) idx->asf352_tp_off = val_off;
    } else if (arr_slot >= 2u && arr_slot <= 5u) {
        uint32_t lvl = arr_slot - 2u;
        if (reg_addr == 0x04870u) idx->anr142_en_off[lvl] = val_off;
        else if (reg_addr == 0x04900u) idx->anr142_guard_off[lvl] = val_off;
    } else if (arr_slot >= 6u && arr_slot <= 9u) {
        uint32_t lvl = arr_slot - 6u;
        if (reg_addr == 0x05868u) idx->tf241_ctrl0_off[lvl] = val_off;
        else if (reg_addr == 0x05934u) idx->tf241_luma_off[lvl] = val_off;
        else if (reg_addr == 0x059b8u) idx->tf241_chroma_off[lvl] = val_off;
    }
}

static void record_dmi(struct ipe_iq_index *idx, uint32_t arr_slot,
                       uint32_t w2, uint32_t doff, uint32_t sz)
{
    uint32_t base = w2 & 0xffffffu;
    uint32_t sel = (w2 >> 24) & 0xffu;
    if (arr_slot == 1 && base == 0x14e08u && sel >= 1u && sel <= 3u) {
        idx->gamma152_dmi_off[sel - 1u] = doff;
    } else if ((arr_slot == 0 || arr_slot == 18) && base == 0x15508u) {
        if (sel == 6u) idx->ltm203_sel6_off = doff;
        else if (sel == 7u) idx->ltm203_sel7_off = doff;
    } else if (arr_slot >= 6u && arr_slot <= 9u && base == 0x05808u &&
               sel >= 1u && sel <= 8u) {
        uint32_t lvl = arr_slot - 6u;
        idx->tf241_dmi_off[lvl][sel - 1u] = doff;
        idx->tf241_dmi_len[lvl][sel - 1u] = sz;
    }
}

int ipe_iq_index_init(struct ipe_iq_index *idx,
                      const uint8_t *fw, size_t fw_len,
                      const uint8_t *cdmarr, size_t cdmarr_len,
                      const uint8_t *streams, size_t streams_len,
                      size_t dmi_len,
                      const char *patches_txt, size_t patches_txt_len)
{
    if (!idx || !fw || !cdmarr || !streams || !patches_txt || fw_len < 0x104)
        return -EINVAL;
    memset(idx, 0, sizeof(*idx));
    idx->streams_len = streams_len;
    idx->dmi_len = dmi_len;

    struct pmap_entry cmap[128], smap[IPE_IQ_MAX_PROTECTED];
    size_t n_cmap = 0, n_smap = 0;

    /* Parse patches.txt line by line without modifying input buffer. */
    const char *p = patches_txt;
    const char *end = patches_txt + patches_txt_len;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t l = nl ? (size_t)(nl - p) : (size_t)(end - p);
        if (l > 0 && l < 127) {
            char line[128], dst[32], src[32];
            unsigned doff = 0, soff = 0;
            memcpy(line, p, l);
            line[l] = '\0';
            if (sscanf(line, "%31s %31s %u %u", dst, src, &doff, &soff) == 4) {
                if (!strcmp(dst, "cdmarr") && !strcmp(src, "streams") && n_cmap < 128) {
                    cmap[n_cmap++] = (struct pmap_entry){ doff, soff };
                } else if (!strcmp(dst, "streams") && !strcmp(src, "dmi")) {
                    if (n_smap >= IPE_IQ_MAX_PROTECTED)
                        return -E2BIG;
                    smap[n_smap++] = (struct pmap_entry){ doff, soff };
                    idx->protected_offs[idx->n_protected++] = doff;
                }
            }
        }
        if (!nl) break;
        p = nl + 1;
    }

    /* Validate all protected stream offsets correspond to OP1 cmd+4. */
    for (size_t i = 0; i < idx->n_protected; i++) {
        uint32_t po = idx->protected_offs[i];
        if (po < 4u || (size_t)po + 8u > streams_len)
            return -EPROTO;
        if ((rd32(streams + po - 4u) >> 24) != 1u)
            return -EPROTO;
    }

    /* Walk main CDM arrays (slots 0..32). */
    for (uint32_t slot = 0; slot < 33u; slot++) {
        uint32_t arr_off = rd32(fw + 0x24u + slot * 4u);
        if (!arr_off)
            continue;
        if ((size_t)arr_off + 8u > cdmarr_len)
            return -ERANGE;
        uint32_t num = rd32(cdmarr + arr_off + 4u);
        for (uint32_t j = 0; j < num; j++) {
            uint32_t po = arr_off + 8u + j * 24u;
            if ((size_t)po + 24u > cdmarr_len)
                return -ERANGE;
            uint32_t r4 = rd32(cdmarr + po + 4u);
            uint32_t slen = (r4 >> 12) + 1u;
            uint32_t soff = 0;
            if (find_src_off(cmap, n_cmap, po, &soff) != 0)
                return -ENOENT;
            if ((size_t)soff + slen > streams_len)
                return -ERANGE;
            uint32_t cur = soff;
            while (cur < soff + slen) {
                uint32_t w0 = rd32(streams + cur);
                uint32_t op = w0 >> 24;
                if (op == 3u) {
                    uint32_t cnt = w0 & 0xffffu;
                    uint32_t addr = rd32(streams + cur + 4u);
                    if ((size_t)cur + 8u + (size_t)cnt * 4u > (size_t)soff + slen)
                        return -EPROTO;
                    if (idx->n_reg_hdrs < IPE_IQ_MAX_REG_HDRS) {
                        int dup = 0;
                        for (size_t h = 0; h < idx->n_reg_hdrs; h++) {
                            if (idx->reg_hdrs[h].cmd_off == cur) { dup = 1; break; }
                        }
                        if (!dup) {
                            idx->reg_hdrs[idx->n_reg_hdrs++] = (struct ipe_iq_reg_hdr){
                                .cmd_off = cur, .w0 = w0, .w1 = addr
                            };
                        }
                    }
                    for (uint32_t k = 0; k < cnt; k++)
                        record_reg(idx, slot, addr + k * 4u, cur + 8u + k * 4u);
                    cur += 8u + cnt * 4u;
                } else if (op == 2u) {
                    uint32_t cnt = w0 & 0xffffu;
                    if ((size_t)cur + 4u + (size_t)cnt * 8u > (size_t)soff + slen)
                        return -EPROTO;
                    for (uint32_t k = 0; k < cnt; k++) {
                        uint32_t addr = rd32(streams + cur + 4u + k * 8u);
                        record_reg(idx, slot, addr, cur + 8u + k * 8u);
                    }
                    cur += 4u + cnt * 8u;
                } else if (op == 1u) {
                    if ((size_t)cur + 12u > (size_t)soff + slen)
                        return -EPROTO;
                    uint32_t sz = (w0 & 0xffffu) + 1u;
                    uint32_t w2 = rd32(streams + cur + 8u);
                    uint32_t doff = 0;
                    if (find_src_off(smap, n_smap, cur + 4u, &doff) != 0)
                        return -ENOENT;
                    if ((size_t)doff + sz > dmi_len)
                        return -ERANGE;
                    record_dmi(idx, slot, w2, doff, sz);
                    cur += 12u;
                } else {
                    return -EPROTO;
                }
            }
            if (cur != soff + slen)
                return -EPROTO;
        }
    }

    if (!idx->cc141_en_off || !idx->cc141_mat_off || !idx->gamma152_dmi_off[0] ||
        !idx->asf352_gain_off || !idx->anr142_en_off[0] || !idx->tf241_luma_off[0])
        return -ENOENT;

    idx->valid_flags = 1;
    return 0;
}

int ipe_iq_patch_cc141_wb_ccm(const struct ipe_iq_index *idx, uint8_t *streams,
                              const float ccm_rgb[3][3], const float wb_rgb[3],
                              int enable, const uint32_t offsets[4])
{
    if (!idx || !idx->valid_flags || !ccm_rgb)
        return -EINVAL;
    float wb[3] = { wb_rgb ? wb_rgb[0] : 1.0f, wb_rgb ? wb_rgb[1] : 1.0f, wb_rgb ? wb_rgb[2] : 1.0f };
    float m[3][3];
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            m[r][c] = ccm_rgb[r][c] * wb[c];

    int rc = safe_wr32(idx, streams, idx->cc141_en_off, enable ? 1u : 0u);
    if (rc) return rc;

    const int order[3] = { 1, 2, 0 }; /* G, B, R input columns */
    for (int ci = 0; ci < 3; ci++) {
        int ch = order[ci];
        uint32_t cg = enc_s12_q7(m[1][ch]);
        uint32_t cb = enc_s12_q7(m[2][ch]);
        uint32_t cr = enc_s12_q7(m[0][ch]);
        rc = safe_wr32(idx, streams, idx->cc141_mat_off + (uint32_t)(ci * 8), cg | (cb << 16));
        if (rc) return rc;
        rc = safe_wr32(idx, streams, idx->cc141_mat_off + (uint32_t)(ci * 8 + 4), cr);
        if (rc) return rc;
    }
    for (int i = 0; i < 4; i++) {
        uint32_t ov = offsets ? offsets[i] : 0u;
        rc = safe_wr32(idx, streams, idx->cc141_mat_off + (uint32_t)(24 + i * 4), ov);
        if (rc) return rc;
    }
    return 0;
}

int ipe_iq_patch_cc141_identity(const struct ipe_iq_index *idx, uint8_t *streams)
{
    static const float ident[3][3] = {
        { 1.0f, 0.0f, 0.0f },
        { 0.0f, 1.0f, 0.0f },
        { 0.0f, 0.0f, 1.0f },
    };
    static const float wb[3] = { 1.0f, 1.0f, 1.0f };
    static const uint32_t offs[4] = { 0u, 0u, 0u, 0u };
    return ipe_iq_patch_cc141_wb_ccm(idx, streams, ident, wb, 1, offs);
}

int ipe_iq_patch_ce121_gain(const struct ipe_iq_index *idx, uint8_t *streams,
                            float u1, float v1, float u2, float v2)
{
    if (!idx || !idx->valid_flags || !idx->ce121_g0_off || !idx->ce121_g1_off)
        return -EINVAL;
    uint32_t qu1 = (uint32_t)lroundf(clampf(u1 * 128.0f, 0.0f, 1023.0f));
    uint32_t qv1 = (uint32_t)lroundf(clampf(v1 * 128.0f, 0.0f, 1023.0f));
    uint32_t qu2 = (uint32_t)lroundf(clampf(u2 * 128.0f, 0.0f, 1023.0f));
    uint32_t qv2 = (uint32_t)lroundf(clampf(v2 * 128.0f, 0.0f, 1023.0f));
    int rc = safe_wr32(idx, streams, idx->ce121_g0_off, qu1 | (qv1 << 16));
    if (rc) return rc;
    return safe_wr32(idx, streams, idx->ce121_g1_off, qu2 | (qv2 << 16));
}

static uint32_t hnr111_scale_byte(uint32_t orig_byte, float scale, float floor_add)
{
    float b = (float)(orig_byte & 0xffu);
    float v = b * scale + floor_add * (1.0f - b / 128.0f);
    return (uint32_t)lroundf(clampf(v, 0.0f, 128.0f));
}

int ipe_iq_patch_hnr111_strength_floor(const struct ipe_iq_index *idx, uint8_t *streams,
                                       const uint8_t *orig_streams, float scale,
                                       float floor_add)
{
    if (!idx || !idx->valid_flags || !orig_streams || !idx->hnr111_lut_off)
        return -EINVAL;
    float f_add = clampf(floor_add, 0.0f, 64.0f);
    /* HNR111 0x10268..0x10288 packs a 33-entry Q7 noise-strength LUT capped at
     * 0x80 (128 = 1.0). Scale words 0..7 plus byte 0 of word 8 (preserving
     * word 8 bits [31:8]) so there is no step discontinuity at byte 15->16.
     * floor_add lifts zero/low shadow entries smoothly while keeping 128 fixed
     * (at scale >= 1.0) and preserving monotonicity. */
    for (uint32_t i = 0; i < 8u; i++) {
        uint32_t off = idx->hnr111_lut_off + i * 4u;
        uint32_t orig = rd32(orig_streams + off);
        uint32_t out = 0;
        for (uint32_t sh = 0; sh < 32u; sh += 8u) {
            uint32_t nb = hnr111_scale_byte((orig >> sh) & 0xffu, scale, f_add);
            out |= (nb << sh);
        }
        int rc = safe_wr32(idx, streams, off, out);
        if (rc) return rc;
    }
    {
        uint32_t off8 = idx->hnr111_lut_off + 8u * 4u;
        uint32_t orig8 = rd32(orig_streams + off8);
        uint32_t nb0 = hnr111_scale_byte(orig8 & 0xffu, scale, f_add);
        return safe_wr32(idx, streams, off8, (orig8 & 0xffffff00u) | nb0);
    }
}

int ipe_iq_patch_hnr111_strength(const struct ipe_iq_index *idx, uint8_t *streams,
                                 const uint8_t *orig_streams, float scale)
{
    return ipe_iq_patch_hnr111_strength_floor(idx, streams, orig_streams, scale, 0.0f);
}

int ipe_iq_patch_asf352_gain(const struct ipe_iq_index *idx, uint8_t *streams,
                             const uint8_t *orig_streams, float gain_scale,
                             int set_tp, uint32_t tp_val)
{
    if (!idx || !idx->valid_flags || !orig_streams || !idx->asf352_gain_off)
        return -EINVAL;
    uint32_t orig = rd32(orig_streams + idx->asf352_gain_off);
    uint32_t lo = orig & 0xffu;
    uint32_t hi = (orig >> 8) & 0xffffffu;
    uint32_t nhi = (uint32_t)lroundf(clampf((float)hi * gain_scale, 0.0f, 16777215.0f));
    int rc = safe_wr32(idx, streams, idx->asf352_gain_off, (nhi << 8) | lo);
    if (rc) return rc;
    if (set_tp && idx->asf352_tp_off)
        rc = safe_wr32(idx, streams, idx->asf352_tp_off, tp_val);
    return rc;
}

int ipe_iq_patch_anr142_enable(const struct ipe_iq_index *idx, uint8_t *streams,
                               enum ipe_iq_level lvl, int enable)
{
    if (!idx || !idx->valid_flags || (unsigned)lvl >= IPE_IQ_LEVEL_COUNT)
        return -EINVAL;
    uint32_t eoff = idx->anr142_en_off[lvl];
    uint32_t goff = idx->anr142_guard_off[lvl];
    if (!eoff || !goff)
        return -ENOENT;
    int rc = safe_wr32(idx, streams, eoff, enable ? 1u : 0u);
    if (rc) return rc;
    /* Guard trace20/trace21 AnrFull 0x4900=0 failure in 1p mode. */
    if (lvl == IPE_IQ_FULL)
        rc = safe_wr32(idx, streams, goff, 1u);
    return rc;
}

int ipe_iq_patch_tf241_blend(const struct ipe_iq_index *idx, uint8_t *streams,
                             enum ipe_iq_level lvl,
                             uint8_t luma_w, uint8_t chroma_w,
                             uint32_t ctrl0_mask, uint32_t ctrl0_val)
{
    if (!idx || !idx->valid_flags || (unsigned)lvl >= IPE_IQ_LEVEL_COUNT)
        return -EINVAL;
    uint32_t lw = (uint32_t)luma_w * 0x01010101u;
    uint32_t cw = (uint32_t)chroma_w * 0x01010101u;
    uint32_t loff = idx->tf241_luma_off[lvl];
    uint32_t coff = idx->tf241_chroma_off[lvl];
    if (!loff || !coff)
        return -ENOENT;
    for (uint32_t i = 0; i < 8u; i++) {
        int rc = safe_wr32(idx, streams, loff + i * 4u, lw);
        if (rc) return rc;
    }
    for (uint32_t i = 0; i < 9u; i++) {
        int rc = safe_wr32(idx, streams, coff + i * 4u, cw);
        if (rc) return rc;
    }
    int rc = safe_wr32(idx, streams, coff + 36u, cw & 0xffffu);
    if (rc) return rc;
    if (ctrl0_mask && idx->tf241_ctrl0_off[lvl]) {
        uint32_t cur = rd32(streams + idx->tf241_ctrl0_off[lvl]);
        rc = safe_wr32(idx, streams, idx->tf241_ctrl0_off[lvl],
                       (cur & ~ctrl0_mask) | (ctrl0_val & ctrl0_mask));
        if (rc) return rc;
    }
    return 0;
}

int ipe_iq_patch_gamma152(const struct ipe_iq_index *idx, uint8_t *dmi,
                          float gamma_exp, float shadow_lift, float contrast)
{
    if (!idx || !idx->valid_flags || !dmi)
        return -EINVAL;
    uint32_t pts[257];
    for (int i = 0; i < 257; i++) {
        float x = (float)i / 256.0f;
        float xh = (shadow_lift != 0.0f)
            ? clampf((x * (1.0f + shadow_lift)) / fmaxf(1e-6f, 1.0f + shadow_lift * x), 0.0f, 1.0f)
            : x;
        float y = xh > 0.0f ? powf(xh, gamma_exp) : 0.0f;
        if (contrast > 0.0f) {
            float s = y * y * (3.0f - 2.0f * y);
            y = y * (1.0f - contrast) + s * contrast;
        }
        uint32_t q = (uint32_t)lroundf(clampf(y * 1023.0f, 0.0f, 1023.0f));
        if (i > 0 && q < pts[i - 1])
            q = pts[i - 1];
        pts[i] = q;
    }
    for (int ch = 0; ch < 3; ch++) {
        uint32_t doff = idx->gamma152_dmi_off[ch];
        if ((size_t)doff + 1024u > idx->dmi_len)
            return -ERANGE;
        for (int i = 0; i < 256; i++) {
            uint32_t base = pts[i] & 0x3ffu;
            uint32_t delta = (pts[i + 1] - pts[i]) & 0x3ffu;
            wr32(dmi + doff + (size_t)i * 4u, base | (delta << 10));
        }
    }
    return 0;
}

int ipe_iq_patch_gamma152_linear(const struct ipe_iq_index *idx, uint8_t *dmi)
{
    if (!idx || !idx->valid_flags || !dmi)
        return -EINVAL;
    /* Exact Q10 identity on knots pts[i] = 4*i (0..1024 scale, i=0..256).
     * base[0]=0, base[128]=512, base[255]=1020 and delta=4 everywhere:
     * base[i] + delta[i] == base[i+1] for all i=0..254, and a 10-bit input
     * v = 4*seg + frac maps to base[seg] + delta*frac/4 = v with zero rounding
     * jitter (full-scale endpoint of last segment = 1024 = Q10 unity). */
    for (int ch = 0; ch < 3; ch++) {
        uint32_t doff = idx->gamma152_dmi_off[ch];
        if ((size_t)doff + 1024u > idx->dmi_len)
            return -ERANGE;
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t base = (4u * i) & 0x3ffu;
            uint32_t delta = 4u;
            wr32(dmi + doff + (size_t)i * 4u, base | (delta << 10));
        }
    }
    return 0;
}

int ipe_iq_patch_ltm203_curve(const struct ipe_iq_index *idx, uint8_t *dmi,
                              const uint8_t *orig_dmi, float scale)
{
    if (!idx || !idx->valid_flags || !dmi || !orig_dmi)
        return -EINVAL;
    uint32_t offs[2] = { idx->ltm203_sel6_off, idx->ltm203_sel7_off };
    for (int k = 0; k < 2; k++) {
        if ((size_t)offs[k] + 64u > idx->dmi_len)
            return -ERANGE;
        for (int i = 0; i < 32; i++) {
            uint16_t v = rd16(orig_dmi + offs[k] + (size_t)i * 2u);
            uint16_t nv = (uint16_t)lroundf(clampf((float)v * scale, 0.0f, 65535.0f));
            wr16(dmi + offs[k] + (size_t)i * 2u, nv);
        }
    }
    return 0;
}

void ipe_iq_compute_params(const struct ipe_iq_3a_state *a3,
                           struct ipe_iq_dyn_params *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    float gain_x = (a3 && isfinite(a3->gain_x) && a3->gain_x >= 1.0f) ? a3->gain_x : 1.0f;
    gain_x = clampf(gain_x, 1.0f, 32.0f);
    float logg = log2f(gain_x); /* 0 at 1x, 1 at 2x, 2 at 4x, 3 at 8x, 4 at 16x */
    float y_mean = (a3 && isfinite(a3->y_mean) && a3->y_mean > 0.0f) ? a3->y_mean : 2200.0f;
    int calib = a3 ? a3->calib_active : 1;
    int is_still = a3 ? a3->is_still : 0;
    int is_sc820 = (a3 && a3->sensor_id && !strcmp(a3->sensor_id, "sc820acs"));
    int is_ov13 = (a3 && a3->sensor_id && !strcmp(a3->sensor_id, "ov13b10"));
    int is_ov02 = (a3 && a3->sensor_id && !strcmp(a3->sensor_id, "ov02b10"));

    /* 0.3.6-2: single-layer gamma decoupling is opt-in (default 0).  Board #147
     * proved frozen IPE680 HWL already de-gammas VFE sRGB and re-encodes sRGB in
     * Gamma152, so a 1:1 Gamma152 emits raw linear ~(ref/255)^2.2.  Explicit
     * Y900_IPE_LINEAR_GAMMA152=1 (Mode1 + calib_active=1 only) keeps the 1:1 LUT,
     * AE g_y_target=3075.0 and the single-gamma brightness guard below.  LTM203
     * sel6/7 stay untouched (packed bitfields). */
    out->neutralize_cc141 = calib ? 1 : 0;
    out->linearize_gamma152 = calib ? linear_gamma152_enabled() : 0;

    /* Per-sensor CE121 chroma gain curves: normalized to 1.00 (neutral 0x80)
     * at <=4x gain, rolling off above 4x to suppress high-ISO color noise. */
    float ce;
    if (is_sc820)
        ce = (logg > 2.0f) ? clampf(1.0f - 0.16f * (logg - 2.0f), 0.68f, 1.0f) : 1.0f;
    else if (is_ov13)
        ce = (logg > 2.0f) ? clampf(1.0f - 0.14f * (logg - 2.0f), 0.72f, 1.0f) : 1.0f;
    else
        ce = (logg > 2.0f) ? clampf(1.0f - 0.13f * (logg - 2.0f), 0.74f, 1.0f) : 1.0f;
    float ce_u = ce, ce_v = ce;
    const char *ce_trim_env = getenv("Y900_IPE_CE_TRIM");
    if (ce_trim_env && *ce_trim_env) {
        float tu = 1.0f, tv = 1.0f;
        if (sscanf(ce_trim_env, "%f,%f", &tu, &tv) == 2 &&
            isfinite(tu) && isfinite(tv)) {
            ce_u = clampf(ce_u * clampf(tu, 0.7f, 1.3f), 0.50f, 1.30f);
            ce_v = clampf(ce_v * clampf(tv, 0.7f, 1.3f), 0.50f, 1.30f);
        }
    }
    out->ce121_u = ce_u;
    out->ce121_v = ce_v;

    /* Per-sensor HNR111: ov13b10 lighter at low ISO for crisp detail; sc820acs
     * stronger above 4x gain. Shadow floor lifts zero/low entries above 2.5x. */
    float hnr_base = is_ov13 ? 0.80f : 0.85f;
    float hnr = clampf(hnr_base + 0.12f * logg, 0.75f, 1.35f);
    if (is_sc820 && gain_x > 4.0f)
        hnr += 0.08f;
    if (is_still && gain_x <= 2.0f)
        hnr *= 0.90f;
    out->hnr_scale = clampf(hnr, 0.70f, 1.40f);
    float hnr_floor = 0.0f;
    if (gain_x > 2.5f) {
        hnr_floor = clampf((logg - 1.32f) * 15.0f, 0.0f, 44.0f);
        if (is_sc820 && gain_x > 4.0f)
            hnr_floor = clampf(hnr_floor + 8.0f, 0.0f, 52.0f);
    }
    out->hnr_floor = hnr_floor;

    /* Per-sensor ASF352 sharpening curves: taper cleanly toward high ISO so
     * noise is not amplified. */
    float asf_base, asf_min, asf_slope;
    if (is_sc820) {
        asf_base = is_still ? 1.18f : 1.10f;
        asf_min  = is_still ? 0.35f : 0.30f;
        asf_slope = 0.24f;
    } else if (is_ov13) {
        asf_base = is_still ? 1.22f : 1.12f;
        asf_min  = is_still ? 0.35f : 0.30f;
        asf_slope = 0.24f;
    } else {
        asf_base = is_still ? 1.18f : 1.10f;
        asf_min  = is_still ? 0.38f : 0.32f;
        asf_slope = 0.22f;
    }
    float asf = clampf(asf_base - asf_slope * logg, asf_min, 1.25f);
    if ((is_sc820 || is_ov02) && y_mean < 400.0f)
        asf *= 0.95f;
    out->asf_scale = clampf(asf, 0.25f, 1.25f);

    /* LTM203 sel6/7 are packed bitfields, not scalar uint16 curves; keep the
     * original vendor bytes untouched by default. */
    out->ltm_scale = 0.0f;

    /* Multi-pass HWLs keep Qualcomm's tuned ANR142 pass pyramid untouched;
     * single-pass HWLs MUST enforce AnrFull 0x4900=1 (trace20/trace21 guard). */
    if (a3 && a3->is_single_pass) {
        out->anr_full_patch = 1;
        out->anr_full_enable = 0;
    }
}

int ipe_iq_apply_dynamic(const struct ipe_iq_index *idx,
                         uint8_t *streams, const uint8_t *orig_streams,
                         uint8_t *dmi, const uint8_t *orig_dmi,
                         const struct ipe_iq_dyn_params *p,
                         int *dmi_mutated)
{
    if (dmi_mutated)
        *dmi_mutated = 0;
    if (!idx || !idx->valid_flags || !streams || !orig_streams || !dmi || !orig_dmi || !p)
        return -EINVAL;

    int rc = 0;
    if (p->neutralize_cc141) {
        rc = ipe_iq_patch_cc141_identity(idx, streams);
        if (rc) return rc;
    }
    if (p->ce121_u > 0.0f && p->ce121_v > 0.0f && idx->ce121_g0_off && idx->ce121_g1_off) {
        rc = ipe_iq_patch_ce121_gain(idx, streams, p->ce121_u, p->ce121_v,
                                     p->ce121_u, p->ce121_v);
        if (rc) return rc;
    }
    if (p->hnr_scale > 0.0f && idx->hnr111_lut_off) {
        rc = ipe_iq_patch_hnr111_strength_floor(idx, streams, orig_streams,
                                                p->hnr_scale, p->hnr_floor);
        if (rc) return rc;
    }
    if (p->asf_scale > 0.0f && idx->asf352_gain_off) {
        rc = ipe_iq_patch_asf352_gain(idx, streams, orig_streams, p->asf_scale, 0, 0);
        if (rc) return rc;
    }
    if (p->anr_full_patch) {
        /* Always preserves AnrFull 0x4900=1 guard inside ipe_iq_patch_anr142_enable. */
        rc = ipe_iq_patch_anr142_enable(idx, streams, IPE_IQ_FULL, p->anr_full_enable);
        if (rc) return rc;
    }
    if (p->linearize_gamma152) {
        rc = ipe_iq_patch_gamma152_linear(idx, dmi);
        if (rc) return rc;
        if (dmi_mutated) *dmi_mutated = 1;
    }
    if (p->ltm_scale > 0.0f && idx->ltm203_sel6_off && idx->ltm203_sel7_off) {
        rc = ipe_iq_patch_ltm203_curve(idx, dmi, orig_dmi, p->ltm_scale);
        if (rc) return rc;
        if (dmi_mutated) *dmi_mutated = 1;
    }
    return 0;
}

int ipe_iq_verify_framing(const struct ipe_iq_index *idx,
                          const uint8_t *streams, const uint8_t *orig_streams,
                          const uint8_t *dmi)
{
    if (!idx || !idx->valid_flags || !streams || !orig_streams || !dmi)
        return -EINVAL;
    for (size_t i = 0; i < idx->n_protected; i++) {
        uint32_t po = idx->protected_offs[i];
        if (memcmp(streams + po - 4u, orig_streams + po - 4u, 12u) != 0)
            return -EFAULT;
    }
    for (size_t i = 0; i < idx->n_reg_hdrs; i++) {
        uint32_t off = idx->reg_hdrs[i].cmd_off;
        if (rd32(streams + off) != idx->reg_hdrs[i].w0 ||
            rd32(streams + off + 4u) != idx->reg_hdrs[i].w1)
            return -EPROTO;
    }
    for (int ch = 0; ch < 3; ch++) {
        uint32_t doff = idx->gamma152_dmi_off[ch];
        for (int i = 0; i < 255; i++) {
            uint32_t a = rd32(dmi + doff + (size_t)i * 4u);
            uint32_t b = rd32(dmi + doff + (size_t)(i + 1) * 4u);
            if ((a & 0x3ffu) + ((a >> 10) & 0x3ffu) != (b & 0x3ffu))
                return -EDOM;
        }
    }
    return 0;
}
