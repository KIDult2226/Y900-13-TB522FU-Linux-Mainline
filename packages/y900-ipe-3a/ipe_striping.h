/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Dynamic striping readiness hook for Y900 SM8750 IPE680 (Titan 980).
 *
 * Qualcomm's libipebpsstriping.so is an Android 35 Bionic ELF (BIND_NOW,
 * requiring __cfi_slowpath@LIBC_OMR1, __android_log_print@LIBLOG, Bionic
 * pthread/FILE ABI) and CANNOT be dlopen()'d directly from an Arch Linux ARM64
 * glibc process.
 *
 * By default, y900-ipe-3a uses the static pre-generated strp.bin from each
 * tuned HWL package (zero Bionic dependency, 100% reproducible glibc build).
 * When Y900_IPE_STRIPING_HELPER points to an isolated external bionic helper
 * executable (e.g. a linker64-wrapped DT_NEEDED-patched libipebpsstriping.so
 * runner), ipe_striping_maybe_exec_helper() invokes it out-of-process under a
 * serialization lock (guarding the unlocked global write at 0x409f4 in
 * libipebpsstriping.so) with verified Titan 980 parameters (titan=0x90800,
 * hw=1) and validates the returned strp.bin header before accepting it.
 */
#ifndef Y900_IPE_STRIPING_H
#define Y900_IPE_STRIPING_H

#include <stddef.h>
#include <stdint.h>
#include "ipe_pkg.h"

#ifdef __cplusplus
extern "C" {
#endif

#define Y900_IPE_SL_TITAN_VERSION 0x00090800u /* NOT 0xa0800! Verified payload64=0 */
#define Y900_IPE_SL_HW_VERSION    1u
#define Y900_IPE_ICA_MIN_W        30u
#define Y900_IPE_ICA_MIN_H        26u

struct y900_ipe_sl_spec {
    uint32_t width, height, stride_y, stride_uv;
    uint32_t format;           /* 20 = LINEAR_NV12 */
    uint32_t ubwc_version;     /* 0 = linear */
    uint32_t roi_l, roi_t, roi_w, roi_h;
    uint32_t num_extra_passes; /* computed via ipe_striping_calc_extra_passes() */
    uint32_t max_cores;        /* 0 = library default */
    uint32_t enable_tf_ref;    /* 1 = dual-input TF241 ref ports enabled */
    uint32_t titan_version;    /* Y900_IPE_SL_TITAN_VERSION (0x90800) */
    uint32_t hw_version;       /* Y900_IPE_SL_HW_VERSION (1) */
};

/* Compute exact Titan 980 pyramid extra-pass count (0..3), stopping whenever
 * a downscaled DS4/DS16/DS64 level falls below 30x26 (camxipenode.cpp:11887). */
uint32_t ipe_striping_calc_extra_passes(uint32_t width, uint32_t height);

/* Validate a strp.bin header (bytes 0..67). Returns 0 if valid, <0 otherwise. */
int ipe_striping_validate_hdr(const uint8_t *strp, size_t len,
                              uint32_t *out_passes, uint16_t *out_nsu,
                              uint16_t *out_nsm, uint32_t *out_tot);

/* Optionally invoke an external bionic striping helper if helper_path is set
 * and executable.
 * Returns:
 *   1  if helper_path is NULL/empty (caller uses static pkg->strp)
 *   0  on success (validated strp output written to *out_buf / *out_len)
 *  <0  on helper error (caller should log and fall back to static pkg->strp)
 */
int ipe_striping_maybe_exec_helper(const struct ipe_pkg *pkg,
                                   const uint8_t *cfg_override,
                                   size_t cfg_override_len,
                                   const char *helper_path,
                                   uint8_t **out_buf, size_t *out_len);

#ifdef __cplusplus
}
#endif
#endif /* Y900_IPE_STRIPING_H */
