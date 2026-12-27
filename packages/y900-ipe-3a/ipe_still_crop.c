/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "ipe_still_crop.h"
#include <string.h>

int ipe_crop_transform_nv12(const uint8_t *src_y, const uint8_t *src_uv,
                            int src_w, int src_h,
                            int active_w, int active_h,
                            int dst_w, int rotate, int mirror,
                            uint8_t *dst_y, uint8_t *dst_uv)
{
    if (!src_y || !src_uv || !dst_y || !dst_uv) return -1;
    if (src_w <= 0 || src_h <= 0 || active_w <= 0 || active_h <= 0 || dst_w <= 0) return -1;
    if (active_w > src_w || dst_w < active_w || active_h != src_h) return -1;
    if ((active_w & 1) || (active_h & 1) || (dst_w & 1)) return -1;
    if (rotate != 0 && rotate != 180) return -1;

    int flipx = ((rotate == 180) ? 1 : 0) ^ (mirror ? 1 : 0);
    int flipy = (rotate == 180) ? 1 : 0;
    int uv_h = active_h / 2;
    int pairs = active_w / 2;

    for (int dy = 0; dy < active_h; dy++) {
        int sy = flipy ? (active_h - 1 - dy) : dy;
        const uint8_t *srow = src_y + (size_t)sy * (size_t)src_w;
        uint8_t *drow = dst_y + (size_t)dy * (size_t)dst_w;
        if (!flipx) {
            memcpy(drow, srow, (size_t)active_w);
        } else {
            for (int x = 0; x < active_w; x++)
                drow[x] = srow[active_w - 1 - x];
        }
        if (dst_w > active_w) {
            uint8_t edge = drow[active_w - 1];
            memset(drow + active_w, edge, (size_t)(dst_w - active_w));
        }
    }
    for (int dy = 0; dy < uv_h; dy++) {
        int sy = flipy ? (uv_h - 1 - dy) : dy;
        const uint8_t *srow = src_uv + (size_t)sy * (size_t)src_w;
        uint8_t *drow = dst_uv + (size_t)dy * (size_t)dst_w;
        if (!flipx) {
            memcpy(drow, srow, (size_t)active_w);
        } else {
            for (int p = 0; p < pairs; p++) {
                int sp = pairs - 1 - p;
                drow[2 * p] = srow[2 * sp];
                drow[2 * p + 1] = srow[2 * sp + 1];
            }
        }
        if (dst_w > active_w) {
            uint8_t u_edge = drow[active_w - 2];
            uint8_t v_edge = drow[active_w - 1];
            for (int x = active_w; x < dst_w; x += 2) {
                drow[x] = u_edge;
                drow[x + 1] = v_edge;
            }
        }
    }
    return 0;
}

int ipe_crop_nv12_active(const uint8_t *src_y, const uint8_t *src_uv,
                         int src_w, int src_h,
                         int active_w, int active_h,
                         uint8_t *dst_y, uint8_t *dst_uv)
{
    return ipe_crop_transform_nv12(src_y, src_uv, src_w, src_h,
                                   active_w, active_h, active_w,
                                   0, 0, dst_y, dst_uv);
}
