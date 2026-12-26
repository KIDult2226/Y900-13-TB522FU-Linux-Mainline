/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TF241 Temporal Noise Reduction (TNR) dual-buffer ping-pong loopback helper
 * for Y900 SM8750 IPE680 (Apollo980).
 *
 * Byte offsets and enums verified directly against CAMERA_ICP.elf DWARF
 * (_IpeFrameProcessData, _IpeIQSettings, _TfPassParameters, _ProgramType)
 * and Track B STRIPING_TF241_REPORT.md.
 */
#ifndef Y900_IPE_TF241_H
#define Y900_IPE_TF241_H

#include <stddef.h>
#include <stdint.h>
#include "ipe_pkg.h"
#include "iq_patch.h"

#ifdef __cplusplus
extern "C" {
#endif

/* fw.bin (_IpeFrameProcessData, 69592 B) verified offsets */
#define IPE_FW_TF_CDMARR_OFF_BASE    0x03cu /* TfFull=0x3c, Dc4=0x40, Dc16=0x44, Dc64=0x48 */
#define IPE_FW_FRAMESET0_OFF         0x0bcu
#define IPE_FW_IO_SLOT_STRIDE        36u
#define IPE_IO_SLOT_IN_FULL          0u
#define IPE_IO_SLOT_IN_DS4           1u
#define IPE_IO_SLOT_IN_DS16          2u
#define IPE_IO_SLOT_IN_DS64          3u
#define IPE_IO_SLOT_IN_REF_FULL      4u   /* fw+0x14c (Y), +0x150 (UV) */
#define IPE_IO_SLOT_IN_REF_DS4       5u   /* fw+0x170 */
#define IPE_IO_SLOT_IN_REF_DS16      6u   /* fw+0x194 */
#define IPE_IO_SLOT_IN_REF_DS64      7u   /* fw+0x1b8 */
#define IPE_IO_SLOT_OUT_DISPLAY      8u   /* fw+0x1dc (Y), +0x1e0 (UV) */
#define IPE_IO_SLOT_OUT_REF_FULL     10u  /* fw+0x224 (Y), +0x228 (UV) */
#define IPE_IO_SLOT_OUT_REF_DS4      11u  /* fw+0x248 */
#define IPE_IO_SLOT_OUT_REF_DS16     12u  /* fw+0x26c */
#define IPE_IO_SLOT_OUT_REF_DS64     13u  /* fw+0x290 */

#define IPE_FW_SLOT_OFF(slot)        (IPE_FW_FRAMESET0_OFF + (uint32_t)(slot) * IPE_FW_IO_SLOT_STRIDE)

/* cfg.bin (fw_ipe_config, 14252 B) verified layout */
#define IPE_CFG_IMAGE_DESC_SIZE      112u
#define IPE_CFG_NUM_EXTRA_OFF        0x200cu
#define IPE_CFG_MIN_SIZE             14252u

/* iq.bin (_IpeIQSettings, 7084 B per pass) DWARF-verified offsets */
#define IPE_IQ_PASS_SIZE             7084u
#define IPE_IQ_TF_PARAMS_OFF         0x05c0u
#define IPE_IQ_TF_PASS_STRIDE        0x01c4u
#define IPE_IQ_TF_OFF_EN             0x00u
#define IPE_IQ_TF_OFF_INVALID_MCTFP  0x04u
#define IPE_IQ_TF_OFF_BLEND_MODE     0x68u
#define IPE_TF_BLEND_REGULAR         0u
#define IPE_TF_BLEND_CUR_PASSTHRU    1u

/* cdmarr.bin _ProgramType DWARF-verified enum values */
#define IPE_PTYPE_TF_LUT             0x25u  /* IPE_TF_LUT_PROGRAM (37) */
#define IPE_PTYPE_TF_REG             0x43u  /* IPE_TF_PROGRAM (67) */
#define IPE_PTYPE_SKIP               0xffu  /* PROGRAM_TYPE_SKIP (255) */

#define IPE_TF241_MAX_LEVELS         4u
#define IPE_TF241_RING_BUFS          2u
#define IPE_TF241_MAX_PATCHES        10u    /* 2*(FULL Y+UV + DS4 + DS16 + DS64) */

struct ipe_tf241_patch {
    uint32_t fw_off;     /* byte offset inside B_FW */
    uint32_t src_handle; /* cam_mem_mgr buffer handle */
    uint32_t src_off;    /* byte offset inside ref buffer (0 or pkg->plane_off) */
};

struct ipe_tf241_state {
    int      enabled;
    int      force_mode;
    uint32_t n_levels;   /* 3 for preview/ov02 (FULL+DS4+DS16), 4 for full-res still */
    uint64_t frame_idx;  /* 0 = first frame / reset (invalidMctfpImage=1) */
    uint32_t ref_handles[IPE_TF241_RING_BUFS][IPE_TF241_MAX_LEVELS];
    size_t   ref_sizes[IPE_TF241_MAX_LEVELS];
};

/* Parse Y900_IPE_TF241 env value: "0"/unset -> 0, "1" -> 1 (safe auto),
 * "2"/"force" -> 2 (experimental force-probe on single-input HWL). */
int ipe_tf241_parse_mode(const char *env_val);

/* Check whether pkg->cfg has dual-input TF241 reference ports configured
 * (images[4..4+L-1] IN_REF and images[10..10+L-1] OUT_REF).
 * Returns 1 if capable (and writes level count to *out_levels), 0 otherwise. */
int ipe_tf241_pkg_capable(const struct ipe_pkg *pkg, uint32_t *out_levels);

/* Compute exact per-level reference buffer byte sizes dynamically from pkg
 * (never hardcodes sensor preview/still widths). Returns active level count (1..4). */
uint32_t ipe_tf241_calc_level_sizes(const struct ipe_pkg *pkg,
                                    size_t sizes[IPE_TF241_MAX_LEVELS]);

/* Copy images[0..n_levels-1] into images[4..4+n_levels-1] and
 * images[10..10+n_levels-1] inside cfg_buf (used in force_mode before ACQUIRE_DEV). */
int ipe_tf241_patch_cfg_ports(uint8_t *cfg_buf, size_t cfg_len, uint32_t n_levels);

/* Ping-pong state management. */
void ipe_tf241_reset(struct ipe_tf241_state *st);
void ipe_tf241_advance(struct ipe_tf241_state *st);
void ipe_tf241_frame_indices(const struct ipe_tf241_state *st,
                             int *in_idx, int *out_idx, int *is_first);

/* Patch B_FW slots 4..7 & 10..13 (plus emit cam_patch_desc list), B_IQ
 * tfParameters (EN, invalidMctfpImage, blendingMode), B_CDMARR TfFull..TfDc64
 * ptypes (0x43/0x25 vs 0xff), and B_STREAMS TF241 blend weights for current frame. */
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
                            size_t *out_npatches);

#ifdef __cplusplus
}
#endif
#endif /* Y900_IPE_TF241_H */
