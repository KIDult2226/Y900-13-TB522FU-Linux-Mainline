/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Dynamic stock-Chromatix ANR142 register patcher for Y900 SM8750 IPE680 (Apollo980).
 *
 * Operates in-place on persistent mmap'd B_STREAMS prior to
 * CAM_MEM_CLEAN_CACHE + CAM_CONFIG_DEV. Zero dynamic allocation; requires no
 * changes to struct ipe_iq_index, iq.bin, cdmarr.bin, or fw.bin.
 *
 * Verified hardware invariants (libcamxhwlipedriver.so Apollo980):
 *  - 0x04870 is dcBlend1Cmd.bypass (0=active blend, 1=bypassed).
 *  - 0x04900 is dcusCmd.bypass     (0=active upsample, 1=bypassed).
 *  - All 6 frozen Y900 HWLs are multi-pass and ALREADY have AnrFull, AnrDc4,
 *    and AnrDc16 enabled in iq.bin (0x4e0/0x518/0x550=1), cdmarr.bin
 *    (ptypes 0x42/0x24), and streams.bin (0x49d0=0). AnrDc64 is disabled
 *    (iq.bin 0x588=0, ptypes 0xff, all zeros) and is never modified.
 *  - Single-pass HWLs (no AnrDc4) force AnrFull 0x04900=1 (trace20/trace21).
 *  - Multi-pass HWLs preserve orig 0x04870/0x04900 verbatim: Full/Dc4 keep
 *    0/0 (active pyramid blend/upsample); coarsest active AnrDc16 keeps 1/1.
 *  - ANR142 DMI (0x04808 sel 1..6 = AI Mod0..2 Cat/Conf) is all zeros on all
 *    6 HWLs and is never mutated (*dmi_mutated = 0).
 */
#ifndef Y900_IPE_ANR142_PATCH_H
#define Y900_IPE_ANR142_PATCH_H

#include "iq_patch.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Env toggle Y900_IPE_DYN_ANR142 (default 0: opt-in for board A/B smoke test).
 * Returns 0 whenever Y900_IPE_DYN_IQ=0 (Mode0). */
int ipe_anr142_enabled(void);

/* Apply stock Chromatix anr142_ipe_v2 gain-interpolated tuning in-place to
 * AnrFull/AnrDc4/AnrDc16 inside streams, using orig_streams as the immutable
 * baseline for ratio-scaled yFilter/cFilter TB curves and bypass guards.
 *
 * Does not touch protected OP1 DMI IOVA slots, CDM command headers, AnrDc64,
 * or dmi (*dmi_mutated is always set to 0).
 * Returns 0 on success, negative errno-style value on failure. */
int ipe_anr142_apply(const struct ipe_iq_index *idx,
                     uint8_t *streams, const uint8_t *orig_streams,
                     uint8_t *dmi, const uint8_t *orig_dmi,
                     const char *sensor_id, float gain_x, int is_still,
                     int *dmi_mutated);

/* Verify ANR142 CDM headers, 0x04870/0x04900 bypass guards, AnrDc64 untouched,
 * lgLUTBlend untouched, and register bitfield bounds across all 4 levels.
 * Returns 0 on success, negative errno-style value on failure. */
int ipe_anr142_verify(const struct ipe_iq_index *idx,
                      const uint8_t *streams, const uint8_t *orig_streams);

#ifdef __cplusplus
}
#endif
#endif /* Y900_IPE_ANR142_PATCH_H */
