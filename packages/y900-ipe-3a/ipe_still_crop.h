/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef IPE_STILL_CROP_H
#define IPE_STILL_CROP_H

#include <stdint.h>

/* Copy, optionally rotate 180 / horizontally mirror, and edge-pad the active
 * rectangle from a padded NV12 IPE output into NV12 buffers with dst_w stride
 * (Y: dst_w*active_h, UV: dst_w*active_h/2).  Source rows use src_w bytes of
 * stride for both Y and interleaved UV.  Horizontal mirror reverses 2-byte
 * (U, V) pairs without swapping U and V. */
int ipe_crop_transform_nv12(const uint8_t *src_y, const uint8_t *src_uv,
                            int src_w, int src_h,
                            int active_w, int active_h,
                            int dst_w, int rotate, int mirror,
                            uint8_t *dst_y, uint8_t *dst_uv);

/* Copy the active rectangle from a padded NV12 IPE output into tightly packed
 * NV12 buffers (Y: active_w*active_h, UV: active_w*active_h/2). */
int ipe_crop_nv12_active(const uint8_t *src_y, const uint8_t *src_uv,
                         int src_w, int src_h,
                         int active_w, int active_h,
                         uint8_t *dst_y, uint8_t *dst_uv);

#endif
