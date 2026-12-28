#include "y900_eeprom_parse.h"

#include <string.h>

const struct y900_ov02b10_i2c_op y900_ov02b10_otp_seq[3] = {
    { 0u, Y900_OV02B10_PAGE_REG, Y900_OV02B10_OTP_PAGE },
    { 1u, Y900_OV02B10_OTP_START_REG, Y900_OV02B10_OTP_SIZE },
    { 0u, Y900_OV02B10_PAGE_REG, Y900_OV02B10_RESTORE_PAGE },
};

static uint16_t read_u16(const uint8_t *buf, size_t off, enum y900_eep_endian endian)
{
    if (endian == Y900_EEP_ENDIAN_LE) {
        return (uint16_t)((uint16_t)buf[off] | ((uint16_t)buf[off + 1u] << 8));
    }
    return (uint16_t)(((uint16_t)buf[off] << 8) | (uint16_t)buf[off + 1u]);
}

void y900_eep_default_opts(struct y900_eep_opts *opts)
{
    if (!opts) {
        return;
    }
    opts->endian = Y900_EEP_ENDIAN_BE;
    opts->csum = Y900_EEP_CSUM_MOD255_PLUS1;
    opts->valid_flag = 0x01u;
    opts->wb_q_scale = 1024u;
}

uint8_t y900_eep_checksum_mod255_plus1(const uint8_t *buf, size_t start, size_t end_incl)
{
    uint32_t sum = 0u;
    size_t i;

    for (i = start; i <= end_incl; ++i) {
        sum += (uint32_t)buf[i];
    }
    return (uint8_t)((sum % 255u) + 1u);
}

uint8_t y900_eep_checksum_mod256(const uint8_t *buf, size_t start, size_t end_incl)
{
    uint32_t sum = 0u;
    size_t i;

    for (i = start; i <= end_incl; ++i) {
        sum += (uint32_t)buf[i];
    }
    return (uint8_t)(sum & 0xffu);
}

static int verify_csum(
    const uint8_t *buf,
    size_t len,
    size_t start,
    size_t end_incl,
    size_t csum_addr,
    enum y900_eep_csum_mode mode
)
{
    uint8_t calc;

    if (end_incl >= len || csum_addr >= len || start > end_incl) {
        return Y900_EEP_ERR_TRUNCATED;
    }
    if (mode == Y900_EEP_CSUM_SKIP) {
        return Y900_EEP_OK;
    }
    if (mode == Y900_EEP_CSUM_MOD256) {
        calc = y900_eep_checksum_mod256(buf, start, end_incl);
    } else {
        calc = y900_eep_checksum_mod255_plus1(buf, start, end_incl);
    }
    return (calc == buf[csum_addr]) ? Y900_EEP_OK : Y900_EEP_ERR_BAD_CHECKSUM;
}

static int verify_flag(const uint8_t *buf, size_t len, size_t off, uint8_t expected)
{
    if (off >= len) {
        return Y900_EEP_ERR_TRUNCATED;
    }
    return (buf[off] == expected) ? Y900_EEP_OK : Y900_EEP_ERR_BAD_FLAG;
}

static void parse_lsc_mesh(
    const uint8_t *buf,
    size_t base_off,
    enum y900_eep_endian endian,
    struct y900_eep_lsc *lsc
)
{
    size_t ch;
    size_t node;

    for (node = 0; node < Y900_EEP_LSC_NODES; ++node) {
        for (ch = 0; ch < Y900_EEP_LSC_CH; ++ch) {
            lsc->mesh[ch][node] = read_u16(buf, base_off + node * 8u + ch * 2u, endian);
        }
    }
    lsc->present = 1u;
}

static int parse_ov13b10(
    const uint8_t *buf,
    size_t len,
    const struct y900_eep_opts *opts,
    struct y900_eep_parsed *out
)
{
    int rc;
    float q;

    if (len < Y900_OV13B10_EXT_SIZE) {
        return Y900_EEP_ERR_TRUNCATED;
    }

    /* Total checksum covers 0x0000..0x183e, stored at 0x183f. */
    rc = verify_csum(buf, len, 0x0000u, 0x183eu, 0x183fu, opts->csum);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    out->total_checksum_ok = 1u;

    /* MI: flag 0x00, data 0x01..0x1d, checksum 0x1e. */
    rc = verify_flag(buf, len, 0x00u, opts->valid_flag);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    rc = verify_csum(buf, len, 0x01u, 0x1du, 0x1eu, opts->csum);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    out->mi.present = 1u;
    out->mi.flag = buf[0x00u];
    out->mi.year = buf[0x11u];
    out->mi.month = buf[0x12u];
    out->mi.day = buf[0x13u];
    out->mi.module_id = buf[0x18u];
    out->mi.lens_id = buf[0x1au];
    if (len >= Y900_OV13B10_OTP_SN_OFFSET + Y900_OV13B10_OTP_SN_LEN) {
        memcpy(out->mi.sn, buf + Y900_OV13B10_OTP_SN_OFFSET, Y900_OV13B10_OTP_SN_LEN);
        out->mi.has_sn = 1u;
    }

    /* AWB: flag 0x1f, data 0x20..0x3b, checksum 0x3c. */
    rc = verify_flag(buf, len, 0x1fu, opts->valid_flag);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    rc = verify_csum(buf, len, 0x20u, 0x3bu, 0x3cu, opts->csum);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    out->awb.present = 1u;
    out->awb.r_over_g_raw = read_u16(buf, 0x20u, opts->endian);
    out->awb.b_over_g_raw = read_u16(buf, 0x22u, opts->endian);
    out->awb.gr_over_gb_raw = read_u16(buf, 0x24u, opts->endian);
    out->awb.golden_r_over_g_raw = read_u16(buf, 0x26u, opts->endian);
    out->awb.golden_b_over_g_raw = read_u16(buf, 0x28u, opts->endian);
    out->awb.golden_gr_over_gb_raw = read_u16(buf, 0x2au, opts->endian);
    if (out->awb.golden_r_over_g_raw > 0u && out->awb.golden_r_over_g_raw < 0xffffu &&
        out->awb.golden_b_over_g_raw > 0u && out->awb.golden_b_over_g_raw < 0xffffu) {
        out->awb.has_golden = 1u;
    }
    if (opts->wb_q_scale > 0u) {
        q = (float)opts->wb_q_scale;
        out->awb.r_over_g = (float)out->awb.r_over_g_raw / q;
        out->awb.b_over_g = (float)out->awb.b_over_g_raw / q;
        out->awb.gr_over_gb = (float)out->awb.gr_over_gb_raw / q;
        if (out->awb.has_golden) {
            out->awb.golden_r_over_g = (float)out->awb.golden_r_over_g_raw / q;
            out->awb.golden_b_over_g = (float)out->awb.golden_b_over_g_raw / q;
            if (out->awb.golden_gr_over_gb_raw > 0u &&
                out->awb.golden_gr_over_gb_raw < 0xffffu) {
                out->awb.golden_gr_over_gb = (float)out->awb.golden_gr_over_gb_raw / q;
            }
        }
    }

    /* AF: flag 0x3d, data 0x3e..0x45, checksum 0x46 (0x3e=inf, 0x40=macro). */
    rc = verify_flag(buf, len, 0x3du, opts->valid_flag);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    rc = verify_csum(buf, len, 0x3eu, 0x45u, 0x46u, opts->csum);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    out->af.present = 1u;
    out->af.inf_dac = read_u16(buf, 0x3eu, opts->endian);
    out->af.macro_dac = read_u16(buf, 0x40u, opts->endian);

    /* LSC: flag 0x795, data 0x796..0xe7d (1768 B = 17x13x4 u16), checksum 0xe7e. */
    rc = verify_flag(buf, len, 0x795u, opts->valid_flag);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    rc = verify_csum(buf, len, 0x796u, 0xe7du, 0xe7eu, opts->csum);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    parse_lsc_mesh(buf, 0x796u, opts->endian, &out->lsc);

    /* PDAF: flag 0xe7f, data 0xe80..0x145b, checksum 0x145c. */
    rc = verify_flag(buf, len, 0xe7fu, opts->valid_flag);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    rc = verify_csum(buf, len, 0xe80u, 0x145bu, 0x145cu, opts->csum);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    out->pdaf.present = 1u;
    out->pdaf.hdr_words[0] = read_u16(buf, 0x145eu, opts->endian);
    out->pdaf.hdr_words[1] = read_u16(buf, 0x1460u, opts->endian);
    out->pdaf.hdr_words[2] = read_u16(buf, 0x1462u, opts->endian);
    out->pdaf.hdr_words[3] = read_u16(buf, 0x1464u, opts->endian);
    out->pdaf.gain_map_w = 17u;
    out->pdaf.gain_map_h = 13u;
    memcpy(out->pdaf.dcc_slice, buf + Y900_OV13B10_PDAF_DCC_OFFSET,
           Y900_OV13B10_PDAF_DCC_LEN);
    out->pdaf.dcc_len = Y900_OV13B10_PDAF_DCC_LEN;
    out->pdaf.dcc_valid = 1u;

    return Y900_EEP_OK;
}

static int parse_sc820acs(
    const uint8_t *buf,
    size_t len,
    const struct y900_eep_opts *opts,
    struct y900_eep_parsed *out
)
{
    int rc;
    float q;

    if (len < Y900_SC820ACS_EXT_SIZE) {
        return Y900_EEP_ERR_TRUNCATED;
    }

    /* MI: flag 0x00, data 0x01..0x1d, checksum 0x1e. */
    rc = verify_flag(buf, len, 0x00u, opts->valid_flag);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    rc = verify_csum(buf, len, 0x01u, 0x1du, 0x1eu, opts->csum);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    out->mi.present = 1u;
    out->mi.flag = buf[0x00u];
    out->mi.module_id = buf[0x01u];
    memcpy(out->mi.pn, buf + 0x02u, 3u);
    out->mi.lens_id = buf[0x16u];
    out->mi.year = buf[0x19u];
    out->mi.month = buf[0x1au];

    /* AWB: flag 0x1f, data 0x20..0x3b, checksum 0x3c. */
    rc = verify_flag(buf, len, 0x1fu, opts->valid_flag);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    rc = verify_csum(buf, len, 0x20u, 0x3bu, 0x3cu, opts->csum);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    out->awb.present = 1u;
    out->awb.r_over_g_raw = read_u16(buf, 0x20u, opts->endian);
    out->awb.b_over_g_raw = read_u16(buf, 0x22u, opts->endian);
    out->awb.gr_over_gb_raw = read_u16(buf, 0x24u, opts->endian);
    out->awb.golden_r_over_g_raw = read_u16(buf, 0x26u, opts->endian);
    out->awb.golden_b_over_g_raw = read_u16(buf, 0x28u, opts->endian);
    out->awb.golden_gr_over_gb_raw = read_u16(buf, 0x2au, opts->endian);
    if (out->awb.golden_r_over_g_raw > 0u && out->awb.golden_r_over_g_raw < 0xffffu &&
        out->awb.golden_b_over_g_raw > 0u && out->awb.golden_b_over_g_raw < 0xffffu) {
        out->awb.has_golden = 1u;
    }
    if (opts->wb_q_scale > 0u) {
        q = (float)opts->wb_q_scale;
        out->awb.r_over_g = (float)out->awb.r_over_g_raw / q;
        out->awb.b_over_g = (float)out->awb.b_over_g_raw / q;
        out->awb.gr_over_gb = (float)out->awb.gr_over_gb_raw / q;
        if (out->awb.has_golden) {
            out->awb.golden_r_over_g = (float)out->awb.golden_r_over_g_raw / q;
            out->awb.golden_b_over_g = (float)out->awb.golden_b_over_g_raw / q;
            if (out->awb.golden_gr_over_gb_raw > 0u &&
                out->awb.golden_gr_over_gb_raw < 0xffffu) {
                out->awb.golden_gr_over_gb = (float)out->awb.golden_gr_over_gb_raw / q;
            }
        }
    }

    /* LSC: flag 0x795, data 0x796..0xe7d (1768 B = 17x13x4 u16), checksum 0xe7e. */
    rc = verify_flag(buf, len, 0x795u, opts->valid_flag);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    rc = verify_csum(buf, len, 0x796u, 0xe7du, 0xe7eu, opts->csum);
    if (rc != Y900_EEP_OK) {
        return rc;
    }
    parse_lsc_mesh(buf, 0x796u, opts->endian, &out->lsc);

    return Y900_EEP_OK;
}

static int parse_ov02b10(
    const uint8_t *buf,
    size_t len,
    struct y900_eep_parsed *out
)
{
    uint8_t flag;
    size_t csum_start;
    size_t csum_end;
    size_t csum_addr;
    size_t data_off;
    uint8_t calc;
    const uint8_t *p;

    if (len < Y900_OV02B10_OTP_SIZE) {
        return Y900_EEP_ERR_TRUNCATED;
    }

    /*
     * Exact layout verified from com.qti.eeprom.qtech_ov02b10.so (0x6080..0x61f4):
     *   flag = buf[0x10]
     *     0x40 (Group 1): csum range [0x10..0x16], csum byte 0x17, data at 0x11
     *     0x10 (Group 2): csum range [0x18..0x1d], csum byte 0x1e, data at 0x18
     *   Checksum formula: (sum % 255) + 1 == buf[csum_addr]
     */
    flag = buf[Y900_OV02B10_AWB_FLAG_OFF];
    if (flag == Y900_OV02B10_AWB_FLAG_G1) {
        csum_start = 0x10u;
        csum_end = 0x16u;
        csum_addr = 0x17u;
        data_off = 0x11u;
        out->awb.group = 1u;
    } else if (flag == Y900_OV02B10_AWB_FLAG_G2 ||
               ((flag & 0x0fu) == 0x00u &&
                (flag & 0xc0u) == 0xc0u &&
                (flag & 0x30u) == Y900_OV02B10_AWB_FLAG_G2)) {
        csum_start = 0x18u;
        csum_end = 0x1du;
        csum_addr = 0x1eu;
        data_off = 0x18u;
        out->awb.group = 2u;
    } else {
        return Y900_EEP_ERR_BAD_FLAG;
    }

    calc = y900_eep_checksum_mod255_plus1(buf, csum_start, csum_end);
    if (calc != buf[csum_addr]) {
        return Y900_EEP_ERR_BAD_CHECKSUM;
    }

    p = buf + data_off;
    out->awb.golden_r_over_g_raw = (uint16_t)((uint16_t)p[0] | (((uint16_t)(p[1] >> 4)) << 8));
    out->awb.golden_b_over_g_raw = (uint16_t)((uint16_t)p[2] | (((uint16_t)(p[1] & 0x0fu)) << 8));
    out->awb.r_over_g_raw = (uint16_t)((uint16_t)p[3] | (((uint16_t)(p[4] >> 4)) << 8));
    out->awb.b_over_g_raw = (uint16_t)((uint16_t)p[5] | (((uint16_t)(p[4] & 0x0fu)) << 8));

    if (out->awb.r_over_g_raw == 0u || out->awb.b_over_g_raw == 0u) {
        return Y900_EEP_ERR_BAD_DATA;
    }

    out->awb.present = 1u;
    out->awb.has_golden = 1u;
    out->awb.golden_r_over_g = (float)out->awb.golden_r_over_g_raw / 4096.0f;
    out->awb.golden_b_over_g = (float)out->awb.golden_b_over_g_raw / 4096.0f;
    out->awb.r_over_g = (float)out->awb.r_over_g_raw / 4096.0f;
    out->awb.b_over_g = (float)out->awb.b_over_g_raw / 4096.0f;
    out->awb.gr_over_gb = 1.0f;
    /* Match vendor 0x61e4: fdiv s4, s2, s3 (bOverG / rOverG). */
    out->awb.vendor_gr_over_gb_quirk = out->awb.b_over_g / out->awb.r_over_g;

    out->mi.flag = flag;
    return Y900_EEP_OK;
}

int y900_eep_parse(
    enum y900_eep_sensor sensor,
    const uint8_t *buf,
    size_t len,
    const struct y900_eep_opts *opts,
    struct y900_eep_parsed *out
)
{
    struct y900_eep_opts def_opts;
    const struct y900_eep_opts *use_opts;

    if (!buf || !out) {
        return Y900_EEP_ERR_NULL;
    }
    memset(out, 0, sizeof(*out));
    out->sensor = sensor;

    if (opts) {
        use_opts = opts;
    } else {
        y900_eep_default_opts(&def_opts);
        use_opts = &def_opts;
    }

    switch (sensor) {
    case Y900_EEP_SENSOR_OV13B10:
        return parse_ov13b10(buf, len, use_opts, out);
    case Y900_EEP_SENSOR_SC820ACS:
        return parse_sc820acs(buf, len, use_opts, out);
    case Y900_EEP_SENSOR_OV02B10:
        return parse_ov02b10(buf, len, out);
    default:
        return Y900_EEP_ERR_BAD_SENSOR;
    }
}
