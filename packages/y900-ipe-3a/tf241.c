/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "tf241.h"
#include <errno.h>
#include <math.h>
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

int ipe_tf241_parse_mode(const char *env_val)
{
    if (!env_val || !*env_val || !strcmp(env_val, "0") || !strcmp(env_val, "off") ||
        !strcmp(env_val, "false"))
        return 0;
    if (!strcmp(env_val, "2") || !strcmp(env_val, "force"))
        return 2;
    if (!strcmp(env_val, "1") || !strcmp(env_val, "on") || !strcmp(env_val, "auto") ||
        !strcmp(env_val, "true"))
        return 1;
    return atoi(env_val) > 1 ? 2 : (atoi(env_val) == 1 ? 1 : 0);
}

uint32_t ipe_tf241_calc_level_sizes(const struct ipe_pkg *pkg,
                                    size_t sizes[IPE_TF241_MAX_LEVELS])
{
    if (sizes)
        memset(sizes, 0, sizeof(size_t) * IPE_TF241_MAX_LEVELS);
    if (!pkg || pkg->width < 16 || pkg->height < 16)
        return 0;
    size_t full_sz = pkg->img_size;
    if (full_sz == 0)
        full_sz = (size_t)pkg->width * (size_t)pkg->height * 3u / 2u;
    if (sizes)
        sizes[0] = full_sz;
    uint32_t n = 1;
    for (uint32_t i = 0; i < 3u; i++) {
        if (pkg->int_sizes[i] == 0)
            break;
        if (sizes)
            sizes[1u + i] = pkg->int_sizes[i];
        n = 2u + i;
    }
    return n;
}

int ipe_tf241_pkg_capable(const struct ipe_pkg *pkg, uint32_t *out_levels)
{
    if (out_levels)
        *out_levels = 0;
    if (!pkg || !pkg->cfg || pkg->cfg_size < IPE_CFG_MIN_SIZE)
        return 0;

    /* Inspect images[4] (IN_REF_FULL) and images[10] (OUT_REF_FULL). */
    const uint8_t *in_ref0 = pkg->cfg + (size_t)IPE_IO_SLOT_IN_REF_FULL * IPE_CFG_IMAGE_DESC_SIZE;
    const uint8_t *out_ref0 = pkg->cfg + (size_t)IPE_IO_SLOT_OUT_REF_FULL * IPE_CFG_IMAGE_DESC_SIZE;
    uint32_t ifmt = rd32(in_ref0 + 0u), iw = rd32(in_ref0 + 4u), ih = rd32(in_ref0 + 8u);
    uint32_t ofmt = rd32(out_ref0 + 0u), ow = rd32(out_ref0 + 4u), oh = rd32(out_ref0 + 8u);
    if (!ifmt || !ofmt || iw != (uint32_t)pkg->width || ih != (uint32_t)pkg->height ||
        ow != (uint32_t)pkg->width || oh != (uint32_t)pkg->height)
        return 0;

    uint32_t lvls = 1;
    for (uint32_t l = 1; l < IPE_TF241_MAX_LEVELS; l++) {
        if (pkg->int_sizes[l - 1u] == 0)
            break;
        const uint8_t *ir = pkg->cfg + (size_t)(IPE_IO_SLOT_IN_REF_FULL + l) * IPE_CFG_IMAGE_DESC_SIZE;
        const uint8_t *or_ = pkg->cfg + (size_t)(IPE_IO_SLOT_OUT_REF_FULL + l) * IPE_CFG_IMAGE_DESC_SIZE;
        if (rd32(ir + 0u) == 0 || rd32(ir + 4u) == 0 || rd32(ir + 8u) == 0 ||
            rd32(or_ + 0u) == 0 || rd32(or_ + 4u) == 0 || rd32(or_ + 8u) == 0)
            break;
        lvls = l + 1u;
    }
    if (out_levels)
        *out_levels = lvls;
    return 1;
}

int ipe_tf241_patch_cfg_ports(uint8_t *cfg_buf, size_t cfg_len, uint32_t n_levels)
{
    if (!cfg_buf || cfg_len < IPE_CFG_MIN_SIZE || n_levels == 0 || n_levels > IPE_TF241_MAX_LEVELS)
        return -EINVAL;
    for (uint32_t l = 0; l < n_levels; l++) {
        const uint8_t *src = cfg_buf + (size_t)(IPE_IO_SLOT_IN_FULL + l) * IPE_CFG_IMAGE_DESC_SIZE;
        uint8_t *dst_in = cfg_buf + (size_t)(IPE_IO_SLOT_IN_REF_FULL + l) * IPE_CFG_IMAGE_DESC_SIZE;
        uint8_t *dst_out = cfg_buf + (size_t)(IPE_IO_SLOT_OUT_REF_FULL + l) * IPE_CFG_IMAGE_DESC_SIZE;
        memcpy(dst_in, src, IPE_CFG_IMAGE_DESC_SIZE);
        memcpy(dst_out, src, IPE_CFG_IMAGE_DESC_SIZE);
    }
    return 0;
}

void ipe_tf241_reset(struct ipe_tf241_state *st)
{
    if (st)
        st->frame_idx = 0;
}

void ipe_tf241_advance(struct ipe_tf241_state *st)
{
    if (st && st->enabled)
        st->frame_idx++;
}

void ipe_tf241_frame_indices(const struct ipe_tf241_state *st,
                             int *in_idx, int *out_idx, int *is_first)
{
    uint64_t idx = st ? st->frame_idx : 0u;
    int out_i = (int)(idx & 1u);
    int in_i = out_i ^ 1;
    if (in_idx) *in_idx = in_i;
    if (out_idx) *out_idx = out_i;
    if (is_first) *is_first = (idx == 0u) ? 1 : 0;
}

static uint8_t tf_blend_weight(float gain_x, uint32_t lvl, int is_chroma)
{
    float g = (isfinite(gain_x) && gain_x >= 1.0f) ? gain_x : 1.0f;
    if (g > 32.0f) g = 32.0f;
    float logg = log2f(g);
    /* Base 0x88 (136) at 1x rising smoothly toward 0xd0 (208) at 16x;
     * coarser pyramid levels (DC4/DC16) tolerate slightly stronger temporal blend,
     * staying within Qualcomm's observed [0x80..0xe1] register range. */
    float base = (is_chroma ? 140.0f : 136.0f) + 18.0f * logg + (lvl > 0 ? 12.0f : 0.0f);
    if (base < 128.0f) base = 128.0f;
    if (base > 224.0f) base = 224.0f;
    return (uint8_t)lroundf(base);
}

int ipe_tf241_prepare_frame(const struct ipe_tf241_state *st,
                            const struct ipe_pkg *pkg,
                            const struct ipe_iq_index *iq_idx,
                            float gain_x,
                            uint8_t *fw, size_t fw_len,
                            uint8_t *iq, size_t iq_len,
                            uint8_t *cdmarr, size_t cdmarr_len,
                            uint8_t *streams,
                            struct ipe_tf241_patch *out_patches,
                            size_t max_patches,
                            size_t *out_npatches)
{
    if (out_npatches)
        *out_npatches = 0;
    if (!st || !st->enabled || !pkg || !fw || !iq || !cdmarr || !out_patches || !out_npatches)
        return -EINVAL;
    if (st->n_levels == 0 || st->n_levels > IPE_TF241_MAX_LEVELS)
        return -EINVAL;
    if (fw_len < IPE_FW_SLOT_OFF(IPE_IO_SLOT_OUT_REF_DS64 + 1u) ||
        iq_len < IPE_IQ_TF_PARAMS_OFF + IPE_TF241_MAX_LEVELS * IPE_IQ_TF_PASS_STRIDE)
        return -ERANGE;

    int in_idx = 0, out_idx = 0, is_first = 1;
    ipe_tf241_frame_indices(st, &in_idx, &out_idx, &is_first);

    /* Validate all required ring handles exist (even on Frame 0 to prevent SMMU faults). */
    for (uint32_t l = 0; l < st->n_levels; l++) {
        if (!st->ref_handles[in_idx][l] || !st->ref_handles[out_idx][l])
            return -EINVAL;
    }

    /* 1. Patch B_IQ _IpeIQSettings.tfParameters.parameters[0..3] (+0x5c0, stride 0x1c4). */
    for (uint32_t l = 0; l < IPE_TF241_MAX_LEVELS; l++) {
        uint32_t off = IPE_IQ_TF_PARAMS_OFF + l * IPE_IQ_TF_PASS_STRIDE;
        if (l < st->n_levels) {
            wr32(iq + off + IPE_IQ_TF_OFF_EN, 1u);
            wr32(iq + off + IPE_IQ_TF_OFF_INVALID_MCTFP, is_first ? 1u : 0u);
            wr32(iq + off + IPE_IQ_TF_OFF_BLEND_MODE,
                 is_first ? IPE_TF_BLEND_CUR_PASSTHRU : IPE_TF_BLEND_REGULAR);
        } else {
            wr32(iq + off + IPE_IQ_TF_OFF_EN, 0u);
            wr32(iq + off + IPE_IQ_TF_OFF_INVALID_MCTFP, 1u);
            wr32(iq + off + IPE_IQ_TF_OFF_BLEND_MODE, IPE_TF_BLEND_CUR_PASSTHRU);
        }
    }

    /* 2. Patch B_CDMARR TfFull..TfDc64 descriptor ptypes via fw+0x3c..0x48 pointers. */
    for (uint32_t l = 0; l < IPE_TF241_MAX_LEVELS; l++) {
        uint32_t arr_off = rd32(fw + IPE_FW_TF_CDMARR_OFF_BASE + l * 4u);
        if (!arr_off)
            continue;
        if ((size_t)arr_off + 8u > cdmarr_len)
            return -ERANGE;
        uint32_t num = rd32(cdmarr + arr_off + 4u);
        if ((size_t)arr_off + 8u + (size_t)num * 24u > cdmarr_len)
            return -ERANGE;
        for (uint32_t j = 0; j < num; j++) {
            uint32_t ptype_off = arr_off + 8u + j * 24u + 8u;
            uint32_t ptype = IPE_PTYPE_SKIP;
            if (l < st->n_levels)
                ptype = (j == 0u) ? IPE_PTYPE_TF_REG : IPE_PTYPE_TF_LUT;
            wr32(cdmarr + ptype_off, ptype);
        }
    }

    /* 3. Patch B_STREAMS TF241 blend weights when iq_idx & streams are available. */
    if (iq_idx && iq_idx->valid_flags && streams) {
        for (uint32_t l = 0; l < st->n_levels; l++) {
            uint8_t lw = is_first ? 0x80u : tf_blend_weight(gain_x, l, 0);
            uint8_t cw = is_first ? 0x80u : tf_blend_weight(gain_x, l, 1);
            int rc = ipe_iq_patch_tf241_blend(iq_idx, streams, (enum ipe_iq_level)l,
                                              lw, cw, 0u, 0u);
            if (rc)
                return rc;
        }
    }

    /* 4. Zero B_FW IN_REF (slots 4..7) and OUT_REF (slots 10..13) and emit
     *    exact cam_patch_desc IOVA relocation entries for CAM_CONFIG_DEV. */
    memset(fw + IPE_FW_SLOT_OFF(IPE_IO_SLOT_IN_REF_FULL), 0,
           IPE_TF241_MAX_LEVELS * IPE_FW_IO_SLOT_STRIDE);
    memset(fw + IPE_FW_SLOT_OFF(IPE_IO_SLOT_OUT_REF_FULL), 0,
           IPE_TF241_MAX_LEVELS * IPE_FW_IO_SLOT_STRIDE);

    uint32_t plane_off = pkg->plane_off > 0 ? (uint32_t)pkg->plane_off
                                            : (uint32_t)(pkg->width * pkg->height);
    size_t np = 0;
    size_t need = 2u * (st->n_levels + 1u); /* +1 for UV plane on FULL_REF */
    if (need > max_patches)
        return -ENOSPC;

    /* IN_REF: slot[4] (Y + UV), slot[5..7] (PD10) */
    out_patches[np++] = (struct ipe_tf241_patch){
        .fw_off = IPE_FW_SLOT_OFF(IPE_IO_SLOT_IN_REF_FULL) + 0u,
        .src_handle = st->ref_handles[in_idx][0],
        .src_off = 0u,
    };
    out_patches[np++] = (struct ipe_tf241_patch){
        .fw_off = IPE_FW_SLOT_OFF(IPE_IO_SLOT_IN_REF_FULL) + 4u,
        .src_handle = st->ref_handles[in_idx][0],
        .src_off = plane_off,
    };
    for (uint32_t l = 1; l < st->n_levels; l++) {
        out_patches[np++] = (struct ipe_tf241_patch){
            .fw_off = IPE_FW_SLOT_OFF(IPE_IO_SLOT_IN_REF_FULL + l) + 0u,
            .src_handle = st->ref_handles[in_idx][l],
            .src_off = 0u,
        };
    }

    /* OUT_REF: slot[10] (Y + UV), slot[11..13] (PD10) */
    out_patches[np++] = (struct ipe_tf241_patch){
        .fw_off = IPE_FW_SLOT_OFF(IPE_IO_SLOT_OUT_REF_FULL) + 0u,
        .src_handle = st->ref_handles[out_idx][0],
        .src_off = 0u,
    };
    out_patches[np++] = (struct ipe_tf241_patch){
        .fw_off = IPE_FW_SLOT_OFF(IPE_IO_SLOT_OUT_REF_FULL) + 4u,
        .src_handle = st->ref_handles[out_idx][0],
        .src_off = plane_off,
    };
    for (uint32_t l = 1; l < st->n_levels; l++) {
        out_patches[np++] = (struct ipe_tf241_patch){
            .fw_off = IPE_FW_SLOT_OFF(IPE_IO_SLOT_OUT_REF_FULL + l) + 0u,
            .src_handle = st->ref_handles[out_idx][l],
            .src_off = 0u,
        };
    }

    *out_npatches = np;
    return 0;
}
