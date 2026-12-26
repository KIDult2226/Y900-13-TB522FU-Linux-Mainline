/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipe_still_crop.h"
#include <string.h>

int ipe_crop_nv12_active(const uint8_t *src_y, const uint8_t *src_uv,
                         int src_w, int src_h,
                         int active_w, int active_h,
                         uint8_t *dst_y, uint8_t *dst_uv)
{
    if (!src_y || !src_uv || !dst_y || !dst_uv) return -1;
    if (src_w <= 0 || src_h <= 0 || active_w <= 0 || active_h <= 0) return -1;
    if (active_w > src_w || active_h != src_h) return -1;
    if ((active_w & 1) || (active_h & 1)) return -1;

    for (int y = 0; y < active_h; y++)
        memcpy(dst_y + (size_t)y * (size_t)active_w,
               src_y + (size_t)y * (size_t)src_w, (size_t)active_w);
    for (int y = 0; y < active_h / 2; y++)
        memcpy(dst_uv + (size_t)y * (size_t)active_w,
               src_uv + (size_t)y * (size_t)src_w, (size_t)active_w);
    return 0;
}
