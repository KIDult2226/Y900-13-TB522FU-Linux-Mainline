/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef IPE_STILL_CROP_H
#define IPE_STILL_CROP_H

#include <stdint.h>

/* Copy the active rectangle from a padded NV12 IPE output into tightly packed
 * NV12 buffers (Y: active_w*active_h, UV: active_w*active_h/2).  Source rows
 * use src_w bytes of stride for both Y and interleaved UV. */
int ipe_crop_nv12_active(const uint8_t *src_y, const uint8_t *src_uv,
                         int src_w, int src_h,
                         int active_w, int active_h,
                         uint8_t *dst_y, uint8_t *dst_uv);

#endif
