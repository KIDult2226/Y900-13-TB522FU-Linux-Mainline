/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef Y900_IPE_PKG_H
#define Y900_IPE_PKG_H
#include <stdint.h>
#include <stddef.h>

struct ipe_patch { uint8_t dst, src; uint32_t dst_off, src_off; };
enum ipe_buf_id { B_FW, B_IQ, B_STRP, B_CDM, B_CDMARR, B_STREAMS, B_DMI,
                  B_CLK, B_IN, B_OUT, B_OUTUV, B_SCRATCH, B_INT0, B_INT1,
                  B_INT2, B_PKT, B_COUNT };

struct ipe_pkg {
    int width, height, plane_off;
    size_t strp_size, iq_size, cdm_size, cdmarr_size, streams_size, dmi_size;
    size_t clk_size, cfg_size, img_size;
    size_t int_sizes[3];
    int npatches;
    struct ipe_patch *patches;
    uint8_t *cfg, *fw, *iq, *strp, *cdmarr, *streams, *dmi, *clk;
    size_t fw_len, iq_len, strp_len, cdmarr_len, streams_len, dmi_len, clk_len;
    char *patches_raw;
    size_t patches_raw_len;
    char dir[512];
};

/* Loads all files and dynamic sizes from a HWL package directory. */
int ipe_pkg_load(const char *dir, struct ipe_pkg **out, char *err, size_t elen);
void ipe_pkg_free(struct ipe_pkg *p);
int ipe_buf_id(const char *name);
const char *ipe_buf_name(int id);
#endif
