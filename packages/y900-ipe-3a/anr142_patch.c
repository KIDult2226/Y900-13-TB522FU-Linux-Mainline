/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "anr142_patch.h"
#include "y900_anr142_tuning.h"
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Verified 12-block OP3 CDM layout inside each Anr* descriptor[0] stream. */
#define ANR_BLOCK_COUNT 12

struct anr_block_spec {
    uint32_t reg_addr;
    uint32_t count;
};

static const struct anr_block_spec k_anr_blocks[ANR_BLOCK_COUNT] = {
    { 0x04870u,   1u }, /* [0] dcBlend1Cmd.bypass */
    { 0x04880u,  32u }, /* [1] rnfCmd */
    { 0x04900u,   1u }, /* [2] dcusCmd.bypass */
    { 0x04940u,  12u }, /* [3] filter2Cmd */
    { 0x04970u,  22u }, /* [4] dcBlend2Cmd */
    { 0x049d0u,  14u }, /* [5] cylpfPreLensGainCmd */
    { 0x04a28u,  45u }, /* [6] cylpfLensGainCmd */
    { 0x04adcu, 125u }, /* [7] cylpfPostLensGainCmd */
    { 0x04cf0u,  75u }, /* [8] cnrCmd */
    { 0x05300u,   8u }, /* [9] stripe/LNR 0 */
    { 0x05328u,   8u }, /* [10] stripe/LNR 1 */
    { 0x05350u,   8u }, /* [11] stripe/LNR 2 */
};

/* Offsets within block [4] (0x04970, dcBlend2Cmd). */
#define OFF_YBLEND1_WORD 6u  /* 0x04988..0x04998: 5 words (yBlend1/3/5/7/9X*) */

/* Offsets within block [6] (0x04a28, cylpfLensGainCmd). */
#define OFF_LG_Y_Y_WORD  0u  /* 0x04a28..0x04a48: 9 words (17x u11) */
#define OFF_LG_Y_C_WORD  9u  /* 0x04a4c..0x04a6c: 9 words (17x u11) */
#define OFF_LG_C_Y_WORD 18u  /* 0x04a70..0x04a90: 9 words (17x u11) */
#define OFF_LG_C_C_WORD 27u  /* 0x04a94..0x04ab4: 9 words (17x u11) */
#define OFF_LG_BL_WORD  36u  /* 0x04ab8..0x04ad8: 9 words (preserved untouched) */

/* Offsets within block [7] (0x04adc, cylpfPostLensGainCmd). */
#define OFF_Y_YYTB_WORD  3u  /* 0x04ae8..0x04afc: 6 words (17x u10, 3/u32) */
#define OFF_Y_UYTB_WORD 14u  /* 0x04b14..0x04b24: 5 words (17x u8, 4/u32) */
#define OFF_Y_VYTB_WORD 23u  /* 0x04b38..0x04b48: 5 words (17x u8, 4/u32) */
#define OFF_C_YYTB_WORD 35u  /* 0x04b68..0x04b7c: 6 words (17x u10, 3/u32) */
#define OFF_C_UYTB_WORD 46u  /* 0x04b94..0x04ba4: 5 words (17x u8, 4/u32) */
#define OFF_C_VYTB_WORD 55u  /* 0x04bb8..0x04bc8: 5 words (17x u8, 4/u32) */

/* Ratio-scale bounds for {y,c}Filter{YY,UY,VY}TB relative to anchor gain 4.0x. */
#define ANR_TB_ANCHOR_GAIN 4.0f
#define ANR_TB_SCALE_MIN   0.30f
#define ANR_TB_SCALE_MAX   4.00f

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

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static uint32_t clamp_u32(long v, uint32_t lo, uint32_t hi)
{
    if (v < (long)lo) return lo;
    if (v > (long)hi) return hi;
    return (uint32_t)v;
}

static int anr_env_flag(const char *name, int def)
{
    const char *v = getenv(name);
    if (!v || !*v) return def;
    if (!strcmp(v, "0") || !strcmp(v, "off") || !strcmp(v, "false") ||
        !strcmp(v, "OFF") || !strcmp(v, "FALSE"))
        return 0;
    return 1;
}

int ipe_anr142_enabled(void)
{
    if (!anr_env_flag("Y900_IPE_DYN_IQ", 1))
        return 0;
    return anr_env_flag("Y900_IPE_DYN_ANR142", 0);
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

/* Locate and strictly verify the 12 OP3 payload offsets for an ANR level.
 * Returns 0 on success, -ENOENT if level absent, -EPROTO if layout mismatches. */
static int locate_level_blocks(const struct ipe_iq_index *idx,
                               const uint8_t *streams,
                               uint32_t lvl,
                               uint32_t val_offs[ANR_BLOCK_COUNT])
{
    if (lvl >= IPE_IQ_LEVEL_COUNT || !idx->anr142_en_off[lvl])
        return -ENOENT;
    uint32_t en_off = idx->anr142_en_off[lvl];
    if (en_off < 8u)
        return -EPROTO;

    uint32_t cur = en_off - 8u;
    for (uint32_t i = 0; i < ANR_BLOCK_COUNT; i++) {
        if ((size_t)cur + 8u + (size_t)k_anr_blocks[i].count * 4u > idx->streams_len)
            return -ERANGE;
        uint32_t w0 = rd32(streams + cur);
        uint32_t addr = rd32(streams + cur + 4u);
        if ((w0 >> 24) != 3u ||
            (w0 & 0xffffu) != k_anr_blocks[i].count ||
            addr != k_anr_blocks[i].reg_addr)
            return -EPROTO;
        val_offs[i] = cur + 8u;
        cur += 8u + k_anr_blocks[i].count * 4u;
    }
    if (idx->anr142_guard_off[lvl] && val_offs[2] != idx->anr142_guard_off[lvl])
        return -EPROTO;
    return 0;
}

static int level_is_all_zero(const uint8_t *streams,
                             const uint32_t val_offs[ANR_BLOCK_COUNT])
{
    for (uint32_t i = 0; i < ANR_BLOCK_COUNT; i++) {
        uint32_t cnt = k_anr_blocks[i].count;
        for (uint32_t k = 0; k < cnt; k++) {
            if (rd32(streams + val_offs[i] + k * 4u) != 0u)
                return 0;
        }
    }
    return 1;
}

static const struct y900_anr142_profile *find_profile(const char *sensor_id,
                                                      int is_still)
{
    int want_still = is_still ? 1 : 0;
    if (!sensor_id || !*sensor_id)
        return NULL;
    for (uint32_t i = 0; i < Y900_ANR142_PROFILE_COUNT; i++) {
        if (!strcmp(y900_anr142_profiles[i].sensor_id, sensor_id) &&
            y900_anr142_profiles[i].is_still == want_still)
            return &y900_anr142_profiles[i];
    }
    /* Fallback to still profile for same sensor if mode not found. */
    for (uint32_t i = 0; i < Y900_ANR142_PROFILE_COUNT; i++) {
        if (!strcmp(y900_anr142_profiles[i].sensor_id, sensor_id))
            return &y900_anr142_profiles[i];
    }
    return NULL;
}

static void interp_pass(const struct y900_anr142_profile *prof,
                        uint32_t pass_idx,
                        float gain_x,
                        struct y900_anr142_pass_tuning *out)
{
    float g = (isfinite(gain_x) && gain_x >= 1.0f) ? gain_x : 1.0f;
    uint32_t n = prof->tier_count;
    const struct y900_anr142_tier *t0 = &prof->tiers[0];
    const struct y900_anr142_tier *t1 = t0;
    float alpha = 0.0f;

    if (n > 1u) {
        if (g <= prof->tiers[0].gain_mid) {
            t0 = t1 = &prof->tiers[0];
            alpha = 0.0f;
        } else if (g >= prof->tiers[n - 1u].gain_mid) {
            t0 = t1 = &prof->tiers[n - 1u];
            alpha = 0.0f;
        } else {
            for (uint32_t i = 0; i + 1u < n; i++) {
                float m0 = prof->tiers[i].gain_mid;
                float m1 = prof->tiers[i + 1u].gain_mid;
                if (g >= m0 && g <= m1) {
                    t0 = &prof->tiers[i];
                    t1 = &prof->tiers[i + 1u];
                    float lg0 = log2f(m0);
                    float lg1 = log2f(m1);
                    alpha = (lg1 > lg0) ? clampf((log2f(g) - lg0) / (lg1 - lg0), 0.0f, 1.0f) : 0.0f;
                    break;
                }
            }
        }
    }

    const struct y900_anr142_pass_tuning *p0 = &t0->pass[pass_idx];
    const struct y900_anr142_pass_tuning *p1 = &t1->pass[pass_idx];
    float w0 = 1.0f - alpha;
    float w1 = alpha;

    for (int i = 0; i < Y900_ANR142_BLEND_LEN; i++) {
        float v = w0 * (float)p0->y_blend[i] + w1 * (float)p1->y_blend[i];
        out->y_blend[i] = (uint8_t)clamp_u32(lroundf(v), 0u, 128u);
    }
    for (int i = 0; i < Y900_ANR142_LG_LUT_LEN; i++) {
        out->lg_y_y[i] = (uint16_t)clamp_u32(lroundf(w0 * (float)p0->lg_y_y[i] + w1 * (float)p1->lg_y_y[i]), 0u, 2047u);
        out->lg_y_c[i] = (uint16_t)clamp_u32(lroundf(w0 * (float)p0->lg_y_c[i] + w1 * (float)p1->lg_y_c[i]), 0u, 2047u);
        out->lg_c_y[i] = (uint16_t)clamp_u32(lroundf(w0 * (float)p0->lg_c_y[i] + w1 * (float)p1->lg_c_y[i]), 0u, 2047u);
        out->lg_c_c[i] = (uint16_t)clamp_u32(lroundf(w0 * (float)p0->lg_c_c[i] + w1 * (float)p1->lg_c_c[i]), 0u, 2047u);
    }
    for (int i = 0; i < 3; i++) {
        out->y_thr[i] = w0 * p0->y_thr[i] + w1 * p1->y_thr[i];
        out->c_thr[i] = w0 * p0->c_thr[i] + w1 * p1->c_thr[i];
    }
}

/* Pack 17x u11 into 9 u32s at bits [10:0] and [26:16] (matches 0x405be0). */
static int write_lg_u11_17(const struct ipe_iq_index *idx, uint8_t *streams,
                           uint32_t base_off, const uint16_t lut[Y900_ANR142_LG_LUT_LEN])
{
    for (uint32_t j = 0; j < 8u; j++) {
        uint32_t a = (uint32_t)(lut[j * 2u] & 0x7ffu);
        uint32_t b = (uint32_t)(lut[j * 2u + 1u] & 0x7ffu);
        int rc = safe_wr32(idx, streams, base_off + j * 4u, a | (b << 16));
        if (rc) return rc;
    }
    return safe_wr32(idx, streams, base_off + 32u, (uint32_t)(lut[16] & 0x7ffu));
}

/* Ratio-scale 17x u10 packed 3/u32 at bits [9:0],[19:10],[29:20] (matches 0x42506c). */
static int scale_tb_u10_17(const struct ipe_iq_index *idx, uint8_t *streams,
                           const uint8_t *orig_streams, uint32_t base_off, float ratio)
{
    for (uint32_t j = 0; j < 6u; j++) {
        uint32_t ow = rd32(orig_streams + base_off + j * 4u);
        uint32_t nw = 0u;
        uint32_t n_lanes = (j == 5u) ? 2u : 3u;
        for (uint32_t l = 0; l < n_lanes; l++) {
            uint32_t ov = (ow >> (l * 10u)) & 0x3ffu;
            uint32_t nv = ov ? clamp_u32(lroundf((float)ov * ratio), 1u, 1023u) : 0u;
            nw |= (nv << (l * 10u));
        }
        int rc = safe_wr32(idx, streams, base_off + j * 4u, nw);
        if (rc) return rc;
    }
    return 0;
}

/* Ratio-scale 17x u8 packed 4/u32 at bits [7:0],[15:8],[23:16],[31:24] (matches 0x424d40). */
static int scale_tb_u8_17(const struct ipe_iq_index *idx, uint8_t *streams,
                          const uint8_t *orig_streams, uint32_t base_off, float ratio)
{
    for (uint32_t j = 0; j < 5u; j++) {
        uint32_t ow = rd32(orig_streams + base_off + j * 4u);
        uint32_t nw = 0u;
        uint32_t n_lanes = (j == 4u) ? 1u : 4u;
        for (uint32_t l = 0; l < n_lanes; l++) {
            uint32_t ov = (ow >> (l * 8u)) & 0xffu;
            uint32_t nv = ov ? clamp_u32(lroundf((float)ov * ratio), 1u, 255u) : 0u;
            nw |= (nv << (l * 8u));
        }
        int rc = safe_wr32(idx, streams, base_off + j * 4u, nw);
        if (rc) return rc;
    }
    return 0;
}

static float thr_ratio(float cur, float ref)
{
    if (ref < 1.0f)
        return 1.0f;
    return clampf(cur / ref, ANR_TB_SCALE_MIN, ANR_TB_SCALE_MAX);
}

int ipe_anr142_apply(const struct ipe_iq_index *idx,
                     uint8_t *streams, const uint8_t *orig_streams,
                     uint8_t *dmi, const uint8_t *orig_dmi,
                     const char *sensor_id, float gain_x, int is_still,
                     int *dmi_mutated)
{
    (void)dmi;
    (void)orig_dmi;
    if (dmi_mutated)
        *dmi_mutated = 0;
    if (!idx || !idx->valid_flags || !streams || !orig_streams)
        return -EINVAL;

    const struct y900_anr142_profile *prof = find_profile(sensor_id, is_still);
    if (!prof)
        return -ENOENT;

    /* Detect single-pass HWL (no active AnrDc4). */
    int is_single_pass = (!idx->anr142_en_off[IPE_IQ_DC4] || !idx->anr142_guard_off[IPE_IQ_DC4]);

    for (uint32_t lvl = 0; lvl < Y900_ANR142_ACTIVE_PASSES; lvl++) {
        uint32_t voff[ANR_BLOCK_COUNT];
        int rc = locate_level_blocks(idx, orig_streams, lvl, voff);
        if (rc == -ENOENT)
            continue;
        if (rc)
            return rc;
        if (level_is_all_zero(orig_streams, voff))
            continue;

        /* Skip if cylpfPreLensGainCmd.bypass == 1 (module disabled). */
        uint32_t cylpf_bypass = rd32(orig_streams + voff[5]) & 0x1u;

        /* Enforce 0x04870 / 0x04900 bypass guards strictly:
         *  - Single-pass AnrFull MUST keep 0x04900=1 (trace20/trace21 guard).
         *  - Multi-pass levels preserve orig 0x04870/0x04900 verbatim so
         *    Full/Dc4 keep active pyramid blend (0/0) and coarsest Dc16
         *    keeps bypass (1/1). */
        uint32_t orig_4870 = rd32(orig_streams + voff[0]);
        uint32_t orig_4900 = rd32(orig_streams + voff[2]);
        uint32_t want_4900 = (lvl == IPE_IQ_FULL && is_single_pass) ? 1u : orig_4900;
        if (orig_4900 & 0x1u)
            want_4900 = orig_4900;
        rc = safe_wr32(idx, streams, voff[0], orig_4870);
        if (rc) return rc;
        rc = safe_wr32(idx, streams, voff[2], want_4900);
        if (rc) return rc;

        struct y900_anr142_pass_tuning cur, ref;
        interp_pass(prof, lvl, gain_x, &cur);
        interp_pass(prof, lvl, ANR_TB_ANCHOR_GAIN, &ref);

        /* dcBlend2Cmd.yBlend{1,3,5,7,9}X* (0x04988..0x04998): only when
         * dcBlend2 luma is active (0x04970 bit0 == 0). Matches 0x4034c0. */
        if ((rd32(orig_streams + voff[4]) & 0x1u) == 0u) {
            for (uint32_t i = 0; i < Y900_ANR142_BLEND_LEN; i++) {
                uint32_t bv = (uint32_t)cur.y_blend[i];
                if (bv > 128u) bv = 128u;
                rc = safe_wr32(idx, streams, voff[4] + (OFF_YBLEND1_WORD + i) * 4u,
                               bv * 0x01010101u);
                if (rc) return rc;
            }
        }

        if (cylpf_bypass == 0u) {
            /* cylpfLensGainCmd LUTs (0x04a28..0x04ab4); lgLUTBlend untouched. */
            if ((rc = write_lg_u11_17(idx, streams, voff[6] + OFF_LG_Y_Y_WORD * 4u, cur.lg_y_y)) ||
                (rc = write_lg_u11_17(idx, streams, voff[6] + OFF_LG_Y_C_WORD * 4u, cur.lg_y_c)) ||
                (rc = write_lg_u11_17(idx, streams, voff[6] + OFF_LG_C_Y_WORD * 4u, cur.lg_c_y)) ||
                (rc = write_lg_u11_17(idx, streams, voff[6] + OFF_LG_C_C_WORD * 4u, cur.lg_c_c)))
                return rc;

            /* cylpfPostLensGainCmd {y,c}Filter{YY,UY,VY}TB ratio-scaled from orig. */
            if ((rc = scale_tb_u10_17(idx, streams, orig_streams, voff[7] + OFF_Y_YYTB_WORD * 4u, thr_ratio(cur.y_thr[0], ref.y_thr[0]))) ||
                (rc = scale_tb_u8_17 (idx, streams, orig_streams, voff[7] + OFF_Y_UYTB_WORD * 4u, thr_ratio(cur.y_thr[1], ref.y_thr[1]))) ||
                (rc = scale_tb_u8_17 (idx, streams, orig_streams, voff[7] + OFF_Y_VYTB_WORD * 4u, thr_ratio(cur.y_thr[2], ref.y_thr[2]))) ||
                (rc = scale_tb_u10_17(idx, streams, orig_streams, voff[7] + OFF_C_YYTB_WORD * 4u, thr_ratio(cur.c_thr[0], ref.c_thr[0]))) ||
                (rc = scale_tb_u8_17 (idx, streams, orig_streams, voff[7] + OFF_C_UYTB_WORD * 4u, thr_ratio(cur.c_thr[1], ref.c_thr[1]))) ||
                (rc = scale_tb_u8_17 (idx, streams, orig_streams, voff[7] + OFF_C_VYTB_WORD * 4u, thr_ratio(cur.c_thr[2], ref.c_thr[2]))))
                return rc;
        }
    }

    return 0;
}

int ipe_anr142_verify(const struct ipe_iq_index *idx,
                      const uint8_t *streams, const uint8_t *orig_streams)
{
    if (!idx || !idx->valid_flags || !streams || !orig_streams)
        return -EINVAL;

    int is_single_pass = (!idx->anr142_en_off[IPE_IQ_DC4] || !idx->anr142_guard_off[IPE_IQ_DC4]);

    for (uint32_t lvl = 0; lvl < IPE_IQ_LEVEL_COUNT; lvl++) {
        uint32_t voff[ANR_BLOCK_COUNT];
        int rc = locate_level_blocks(idx, orig_streams, lvl, voff);
        if (rc == -ENOENT)
            continue;
        if (rc)
            return rc;

        /* Verify all 12 OP3 headers unchanged. */
        uint32_t voff_cur[ANR_BLOCK_COUNT];
        rc = locate_level_blocks(idx, streams, lvl, voff_cur);
        if (rc)
            return rc;
        for (uint32_t i = 0; i < ANR_BLOCK_COUNT; i++) {
            if (voff_cur[i] != voff[i])
                return -EPROTO;
        }

        /* AnrDc64 (and any all-zero disabled level) must remain byte-identical. */
        if (lvl == IPE_IQ_DC64 || level_is_all_zero(orig_streams, voff)) {
            for (uint32_t i = 0; i < ANR_BLOCK_COUNT; i++) {
                size_t bytes = (size_t)k_anr_blocks[i].count * 4u;
                if (memcmp(streams + voff[i], orig_streams + voff[i], bytes) != 0)
                    return -EFAULT;
            }
            continue;
        }

        /* Verify 0x04870 / 0x04900 bypass guards. */
        uint32_t orig_4870 = rd32(orig_streams + voff[0]);
        uint32_t orig_4900 = rd32(orig_streams + voff[2]);
        uint32_t cur_4870  = rd32(streams + voff[0]);
        uint32_t cur_4900  = rd32(streams + voff[2]);
        if (cur_4870 != orig_4870)
            return -EPERM;
        if ((lvl == IPE_IQ_FULL && is_single_pass) || (orig_4900 & 0x1u)) {
            if ((cur_4900 & 0x1u) != 1u)
                return -EPERM;
        } else if (cur_4900 != orig_4900) {
            return -EPERM;
        }

        /* Verify dcBlend2 bypass flags & yBlend replication bounds. */
        if (rd32(streams + voff[4]) != rd32(orig_streams + voff[4]) ||
            rd32(streams + voff[4] + 4u) != rd32(orig_streams + voff[4] + 4u))
            return -EPERM;
        for (uint32_t i = 0; i < Y900_ANR142_BLEND_LEN; i++) {
            uint32_t w = rd32(streams + voff[4] + (OFF_YBLEND1_WORD + i) * 4u);
            uint32_t b = w & 0xffu;
            if (b > 128u || w != b * 0x01010101u)
                return -EDOM;
        }

        /* Verify lgLUTBlend (0x04ab8..0x04ad8) preserved untouched. */
        if (memcmp(streams + voff[6] + OFF_LG_BL_WORD * 4u,
                   orig_streams + voff[6] + OFF_LG_BL_WORD * 4u, 36u) != 0)
            return -EFAULT;

        /* Verify lg* 17x u11 packing (unused bits zero). */
        const uint32_t lg_bases[4] = {
            OFF_LG_Y_Y_WORD, OFF_LG_Y_C_WORD, OFF_LG_C_Y_WORD, OFF_LG_C_C_WORD
        };
        for (uint32_t g = 0; g < 4u; g++) {
            for (uint32_t j = 0; j < 8u; j++) {
                uint32_t w = rd32(streams + voff[6] + (lg_bases[g] + j) * 4u);
                if (w & ~0x07ff07ffu)
                    return -EDOM;
            }
            uint32_t w8 = rd32(streams + voff[6] + (lg_bases[g] + 8u) * 4u);
            if (w8 & ~0x000007ffu)
                return -EDOM;
        }

        /* Verify {y,c}FilterYYTB unused top bits zero (17x u10, 3/u32). */
        const uint32_t yy_bases[2] = { OFF_Y_YYTB_WORD, OFF_C_YYTB_WORD };
        for (uint32_t g = 0; g < 2u; g++) {
            for (uint32_t j = 0; j < 5u; j++) {
                uint32_t w = rd32(streams + voff[7] + (yy_bases[g] + j) * 4u);
                if (w & 0xc0000000u)
                    return -EDOM;
            }
            uint32_t w5 = rd32(streams + voff[7] + (yy_bases[g] + 5u) * 4u);
            if (w5 & 0xfff00000u)
                return -EDOM;
        }

        /* Verify {y,c}Filter{U,V}YTB last word unused top bits zero. */
        const uint32_t uv_bases[4] = {
            OFF_Y_UYTB_WORD, OFF_Y_VYTB_WORD, OFF_C_UYTB_WORD, OFF_C_VYTB_WORD
        };
        for (uint32_t g = 0; g < 4u; g++) {
            uint32_t w4 = rd32(streams + voff[7] + (uv_bases[g] + 4u) * 4u);
            if (w4 & 0xffffff00u)
                return -EDOM;
        }

        /* Verify rnfCmd, filter2Cmd, cylpfPreLensGainCmd, cnrCmd, stripe/LNR untouched. */
        const uint32_t untouched[6] = { 1u, 3u, 5u, 8u, 9u, 10u };
        for (uint32_t u = 0; u < 6u; u++) {
            uint32_t bi = untouched[u];
            if (memcmp(streams + voff[bi], orig_streams + voff[bi],
                       (size_t)k_anr_blocks[bi].count * 4u) != 0)
                return -EFAULT;
        }
        if (memcmp(streams + voff[11], orig_streams + voff[11],
                   (size_t)k_anr_blocks[11].count * 4u) != 0)
            return -EFAULT;
    }
    return 0;
}
