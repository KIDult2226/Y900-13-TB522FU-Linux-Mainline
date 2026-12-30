/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Dynamic in-place CDM/IQ/DMI register patcher for Y900 SM8750 IPE680 (Apollo980).
 *
 * Designed to operate directly on persistent mmap'd B_STREAMS and B_DMI buffers
 * owned by ife980-ipe-hw.c prior to CAM_MEM_CLEAN_CACHE + CAM_CONFIG_DEV.
 * Zero dynamic allocation; never touches CDM command headers or OP1 DMI IOVA slots.
 */
#ifndef Y900_IPE_IQ_PATCH_H
#define Y900_IPE_IQ_PATCH_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IPE_IQ_MAX_PROTECTED 256
#define IPE_IQ_MAX_REG_HDRS  256
#define IPE_IQ_MAX_DMI_REFS   64

enum ipe_iq_level {
    IPE_IQ_FULL = 0,
    IPE_IQ_DC4  = 1,
    IPE_IQ_DC16 = 2,
    IPE_IQ_DC64 = 3,
    IPE_IQ_LEVEL_COUNT = 4
};

struct ipe_iq_reg_hdr {
    uint32_t cmd_off;
    uint32_t w0;
    uint32_t w1;
};

struct ipe_iq_index {
    size_t streams_len;
    size_t dmi_len;

    /* Protected OP1 DMI relocation slots (streams byte offsets = cmd_off + 4). */
    size_t n_protected;
    uint32_t protected_offs[IPE_IQ_MAX_PROTECTED];

    /* Snapshot of CDM command headers for framing verification. */
    size_t n_reg_hdrs;
    struct ipe_iq_reg_hdr reg_hdrs[IPE_IQ_MAX_REG_HDRS];

    /* Byte offsets inside streams.bin for register value payloads. */
    uint32_t cc141_en_off;
    uint32_t cc141_mat_off;       /* 10 u32s: 0x15768..0x1578c */
    uint32_t ce121_g0_off;        /* 0x11674 */
    uint32_t ce121_g1_off;        /* 0x1167c */
    uint32_t hnr111_lut_off;      /* 4 u32s: 0x10268..0x10274 */
    uint32_t asf352_gain_off;     /* 0x11c74 */
    uint32_t asf352_tp_off;       /* 0x11d80 */
    uint32_t anr142_en_off[IPE_IQ_LEVEL_COUNT];    /* 0x4870 */
    uint32_t anr142_guard_off[IPE_IQ_LEVEL_COUNT]; /* 0x4900 */
    uint32_t tf241_ctrl0_off[IPE_IQ_LEVEL_COUNT];  /* 0x5868 */
    uint32_t tf241_luma_off[IPE_IQ_LEVEL_COUNT];   /* 8 u32s: 0x5934..0x5950 */
    uint32_t tf241_chroma_off[IPE_IQ_LEVEL_COUNT]; /* 10 u32s: 0x59b8..0x59dc */

    /* Byte offsets inside dmi.bin. */
    uint32_t gamma152_dmi_off[3]; /* sel 1,2,3: 1024 B each */
    uint32_t ltm203_sel6_off;     /* 64 B */
    uint32_t ltm203_sel7_off;     /* 64 B */
    uint32_t tf241_dmi_off[IPE_IQ_LEVEL_COUNT][8];
    uint32_t tf241_dmi_len[IPE_IQ_LEVEL_COUNT][8];
    uint8_t  valid_flags;
};

/* Live 3A state snapshot fed from ipe_3a.c -> ipe_provider.c -> ife980-ipe-hw.c. */
struct ipe_iq_3a_state {
    const char *sensor_id; /* "sc820acs", "ov13b10", "ov02b10", or NULL */
    float gain_x;          /* linear sensor gain (>= 1.0) */
    float exp_ms;          /* exposure duration in milliseconds */
    float y_mean;          /* AE BG weighted luma mean (~2200 target) */
    float sat_frac;        /* saturated pixel fraction [0..1] */
    float ct;              /* estimated CCT in Kelvin */
    float wb_r;            /* AWB red gain */
    float wb_b;            /* AWB blue gain */
    float lift;            /* IFE980 GLUT160 shadow lift */
    float contrast;        /* IFE980 GLUT160 S-curve contrast */
    int   calib_active;    /* 1 when IFE980 CC131 + GLUT160 are active */
    int   is_still;        /* 1 for full-resolution still capture, 0 for preview */
    int   is_single_pass;  /* 1 if HWL has 0 extra passes (forces AnrFull 0x4900=1) */
};

/* Computed per-frame IPE680 dynamic IQ target parameters. */
struct ipe_iq_dyn_params {
    int   neutralize_cc141;   /* 1: CC141 -> identity (eliminates CC131 x CC141 double-CCM) */
    int   linearize_gamma152; /* 1: Gamma152 -> linear 1:1 (eliminates GLUT160 x Gamma152 double-gamma) */
    float ce121_u;            /* CE121 U gain (1.0 = neutral 0x80) */
    float ce121_v;            /* CE121 V gain (1.0 = neutral 0x80) */
    float hnr_scale;          /* HNR111 strength multiplier vs frozen HWL */
    float hnr_floor;          /* HNR111 additive shadow floor for low LUT entries */
    float asf_scale;          /* ASF352 sharpen gain multiplier vs frozen HWL */
    float ltm_scale;          /* LTM203 sel6/7 curve multiplier vs frozen HWL */
    int   anr_full_patch;     /* 1: explicitly patch AnrFull (always preserves 0x4900=1 guard) */
    int   anr_full_enable;    /* value for AnrFull 0x4870 when anr_full_patch == 1 */
};

/* Parse fw.bin, cdmarr.bin, streams.bin, dmi.bin, and patches.txt into idx.
 * Returns 0 on success, negative errno-style value on failure. */
int ipe_iq_index_init(struct ipe_iq_index *idx,
                      const uint8_t *fw, size_t fw_len,
                      const uint8_t *cdmarr, size_t cdmarr_len,
                      const uint8_t *streams, size_t streams_len,
                      size_t dmi_len,
                      const char *patches_txt, size_t patches_txt_len);

/* Live patchers (return 0 on success, <0 if offset missing or protected). */
int ipe_iq_patch_cc141_wb_ccm(const struct ipe_iq_index *idx, uint8_t *streams,
                              const float ccm_rgb[3][3], const float wb_rgb[3],
                              int enable, const uint32_t offsets[4]);
int ipe_iq_patch_cc141_identity(const struct ipe_iq_index *idx, uint8_t *streams);
int ipe_iq_patch_ce121_gain(const struct ipe_iq_index *idx, uint8_t *streams,
                            float u1, float v1, float u2, float v2);
int ipe_iq_patch_hnr111_strength(const struct ipe_iq_index *idx, uint8_t *streams,
                                 const uint8_t *orig_streams, float scale);
int ipe_iq_patch_hnr111_strength_floor(const struct ipe_iq_index *idx, uint8_t *streams,
                                       const uint8_t *orig_streams, float scale,
                                       float floor_add);
int ipe_iq_patch_asf352_gain(const struct ipe_iq_index *idx, uint8_t *streams,
                             const uint8_t *orig_streams, float gain_scale,
                             int set_tp, uint32_t tp_val);
int ipe_iq_patch_anr142_enable(const struct ipe_iq_index *idx, uint8_t *streams,
                               enum ipe_iq_level lvl, int enable);
int ipe_iq_patch_tf241_blend(const struct ipe_iq_index *idx, uint8_t *streams,
                             enum ipe_iq_level lvl,
                             uint8_t luma_w, uint8_t chroma_w,
                             uint32_t ctrl0_mask, uint32_t ctrl0_val);
int ipe_iq_patch_gamma152(const struct ipe_iq_index *idx, uint8_t *dmi,
                          float gamma_exp, float shadow_lift, float contrast);
int ipe_iq_patch_gamma152_linear(const struct ipe_iq_index *idx, uint8_t *dmi);
int ipe_iq_patch_ltm203_curve(const struct ipe_iq_index *idx, uint8_t *dmi,
                              const uint8_t *orig_dmi, float scale);

/* Env toggle Y900_IPE_LINEAR_GAMMA152 (default 0, 1 opts in, 0/off/false disables).
 * Returns 0 whenever Y900_IPE_DYN_IQ=0 (Mode0).  Board #147: frozen HWL already
 * re-encodes sRGB in Gamma152, so 1:1 Gamma152 emits raw linear (ref/255)^2.2. */
int linear_gamma152_enabled(void);

/* Compute smooth, bounded dynamic IPE680 IQ parameters from live 3A telemetry. */
void ipe_iq_compute_params(const struct ipe_iq_3a_state *a3,
                           struct ipe_iq_dyn_params *out);

/* Apply dynamic IQ parameter set in-place to streams + dmi buffers.
 * Sets *dmi_mutated = 1 whenever B_DMI bytes were written (caller must clean cache). */
int ipe_iq_apply_dynamic(const struct ipe_iq_index *idx,
                         uint8_t *streams, const uint8_t *orig_streams,
                         uint8_t *dmi, const uint8_t *orig_dmi,
                         const struct ipe_iq_dyn_params *p,
                         int *dmi_mutated);

/* Verify CDM header framing, protected OP1 DMI slots, and Gamma152 continuity. */
int ipe_iq_verify_framing(const struct ipe_iq_index *idx,
                          const uint8_t *streams, const uint8_t *orig_streams,
                          const uint8_t *dmi);

#ifdef __cplusplus
}
#endif
#endif /* Y900_IPE_IQ_PATCH_H */
