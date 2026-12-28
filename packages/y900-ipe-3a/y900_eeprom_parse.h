/*
 * Standalone C99 EEPROM/OTP parser for Lenovo Y900 (TB522FU / SM8750) cameras:
 *   - txd_ov13b10_main     (ext 0x50, 0x1840 B + optional 0x10 B OTP SN @ 0x1840)
 *   - ofilm_sc820acs_front (ext 0x50, 0x0e7f B)
 *   - qtech_ov02b10        (on-chip OTP 0x3c page 0x06, 0x20 B)
 *
 * Zero external dependencies. Strict C99.
 * Never print real serial numbers or private module identifiers.
 */
#ifndef Y900_EEPROM_PARSE_H
#define Y900_EEPROM_PARSE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define Y900_EEP_LSC_W 17
#define Y900_EEP_LSC_H 13
#define Y900_EEP_LSC_CH 4
#define Y900_EEP_LSC_NODES (Y900_EEP_LSC_W * Y900_EEP_LSC_H)
#define Y900_EEP_LSC_BYTES (Y900_EEP_LSC_NODES * Y900_EEP_LSC_CH * 2)

#define Y900_OV13B10_EXT_SIZE 0x1840u
#define Y900_OV13B10_OTP_SN_OFFSET 0x1840u
#define Y900_OV13B10_OTP_SN_LEN 0x10u
#define Y900_OV13B10_PDAF_DCC_OFFSET 0x145eu
#define Y900_OV13B10_PDAF_DCC_LEN (0x183eu - 0x145eu + 1u)

#define Y900_SC820ACS_EXT_SIZE 0x0e7fu

#define Y900_OV02B10_I2C_ADDR_7BIT 0x3cu
#define Y900_OV02B10_PAGE_REG 0xfdu
#define Y900_OV02B10_OTP_PAGE 0x06u
#define Y900_OV02B10_OTP_START_REG 0x00u
#define Y900_OV02B10_OTP_SIZE 0x20u
#define Y900_OV02B10_RESTORE_PAGE 0x00u
#define Y900_OV02B10_AWB_FLAG_OFF 0x10u
#define Y900_OV02B10_AWB_FLAG_G1 0x40u
#define Y900_OV02B10_AWB_FLAG_G2 0x10u

enum y900_eep_sensor {
    Y900_EEP_SENSOR_OV13B10 = 0,
    Y900_EEP_SENSOR_SC820ACS = 1,
    Y900_EEP_SENSOR_OV02B10 = 2
};

enum y900_eep_endian {
    Y900_EEP_ENDIAN_BE = 0,
    Y900_EEP_ENDIAN_LE = 1
};

enum y900_eep_csum_mode {
    /* (sum(buf[start..end]) % 255) + 1 == buf[csum_addr] (matches ov02b10.so) */
    Y900_EEP_CSUM_MOD255_PLUS1 = 0,
    /* (sum(buf[start..end]) % 256) == buf[csum_addr] */
    Y900_EEP_CSUM_MOD256 = 1,
    /* Skip checksum check (flag & bounds checks still enforced) */
    Y900_EEP_CSUM_SKIP = 2
};

enum y900_eep_err {
    Y900_EEP_OK = 0,
    Y900_EEP_ERR_NULL = -1,
    Y900_EEP_ERR_BAD_SENSOR = -2,
    Y900_EEP_ERR_TRUNCATED = -3,
    Y900_EEP_ERR_BAD_FLAG = -4,
    Y900_EEP_ERR_BAD_CHECKSUM = -5,
    Y900_EEP_ERR_BAD_DATA = -6
};

struct y900_eep_opts {
    enum y900_eep_endian endian;     /* Applies to ov13b10/sc820acs u16 fields */
    enum y900_eep_csum_mode csum;    /* Applies to ov13b10/sc820acs sections */
    uint8_t valid_flag;              /* Expected flag byte for ov13b10/sc820acs (default 0x01) */
    uint16_t wb_q_scale;             /* Denominator for ov13b10/sc820acs WB u16 (0 -> keep raw) */
};

struct y900_eep_mi {
    uint8_t present;
    uint8_t flag;
    uint8_t module_id;
    uint8_t lens_id;
    uint8_t year;
    uint8_t month;
    uint8_t day;
    uint8_t pn[3];
    uint8_t has_sn;
    uint8_t sn[16];
};

struct y900_eep_awb {
    uint8_t present;
    uint8_t group; /* 1 or 2 for ov02b10; 0 otherwise */
    uint8_t has_golden;
    uint16_t r_over_g_raw;
    uint16_t b_over_g_raw;
    uint16_t gr_over_gb_raw;
    uint16_t golden_r_over_g_raw;
    uint16_t golden_b_over_g_raw;
    uint16_t golden_gr_over_gb_raw;
    float r_over_g;
    float b_over_g;
    float gr_over_gb;
    float golden_r_over_g;
    float golden_b_over_g;
    float golden_gr_over_gb;
    /* Note: vendor com.qti.eeprom.qtech_ov02b10.so stores bOverG/rOverG here. */
    float vendor_gr_over_gb_quirk;
};

struct y900_eep_af {
    uint8_t present;
    uint16_t inf_dac;
    uint16_t macro_dac;
};

struct y900_eep_lsc {
    uint8_t present;
    uint16_t mesh[Y900_EEP_LSC_CH][Y900_EEP_LSC_NODES];
};

struct y900_eep_pdaf {
    uint8_t present;
    uint8_t dcc_valid;
    uint16_t hdr_words[4];
    uint16_t gain_map_w;
    uint16_t gain_map_h;
    uint8_t dcc_slice[Y900_OV13B10_PDAF_DCC_LEN];
    size_t dcc_len;
};

struct y900_eep_parsed {
    enum y900_eep_sensor sensor;
    uint8_t total_checksum_ok;
    struct y900_eep_mi mi;
    struct y900_eep_awb awb;
    struct y900_eep_af af;
    struct y900_eep_lsc lsc;
    struct y900_eep_pdaf pdaf;
};

struct y900_ov02b10_i2c_op {
    uint8_t is_read;
    uint8_t reg;
    uint8_t val_or_len;
};

/* Exact verified ov02b10 OTP read sequence (matches sensormodule memMap + ov02b10.c). */
extern const struct y900_ov02b10_i2c_op y900_ov02b10_otp_seq[3];

void y900_eep_default_opts(struct y900_eep_opts *opts);

uint8_t y900_eep_checksum_mod255_plus1(const uint8_t *buf, size_t start, size_t end_incl);
uint8_t y900_eep_checksum_mod256(const uint8_t *buf, size_t start, size_t end_incl);

/* Parse raw EEPROM/OTP image. Passing opts == NULL uses defaults (BE, mod255+1, flag=0x01). */
int y900_eep_parse(
    enum y900_eep_sensor sensor,
    const uint8_t *buf,
    size_t len,
    const struct y900_eep_opts *opts,
    struct y900_eep_parsed *out
);

#ifdef __cplusplus
}
#endif

#endif /* Y900_EEPROM_PARSE_H */
