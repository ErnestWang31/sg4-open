/*
 * SG4 pure logic. No hardware access: this file also compiles on a PC.
 * See sg4_logic.h for the interface.
 */
#include "sg4_logic.h"

#include <string.h>

/* ---- CRC -------------------------------------------------------------------
 * ADS131M08 datasheet section 8.3.12 and Table 8-7:
 *   CCITT CRC, polynomial x^16 + x^12 + x^5 + 1 = 1 0001 0000 0010 0001b,
 *   seed FFFFh. Data goes in MSB first, as it is shifted on the SPI bus.
 * A small 16-entry table (one nibble per step) keeps it fast and compact. */
static const uint16_t crc_nibble_table[16] = {
    0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50A5, 0x60C6, 0x70E7,
    0x8108, 0x9129, 0xA14A, 0xB16B, 0xC18C, 0xD1AD, 0xE1CE, 0xF1EF
};

uint16_t sg4_crc16_update(uint16_t crc, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        uint8_t b = data[i];
        crc = (uint16_t)((crc << 4) ^ crc_nibble_table[((crc >> 12) ^ (b >> 4)) & 0x0F]);
        crc = (uint16_t)((crc << 4) ^ crc_nibble_table[((crc >> 12) ^ b) & 0x0F]);
    }
    return crc;
}

uint16_t sg4_crc16(const uint8_t *data, size_t len)
{
    return sg4_crc16_update(0xFFFFu, data, len);
}

/* ---- ADS131M08 frames ----------------------------------------------------- */

void ads_build_frame(uint8_t tx[ADS_FRAME_BYTES], uint16_t command, uint16_t data)
{
    memset(tx, 0, ADS_FRAME_BYTES);
    /* Word 0: command, 16 bits MSB aligned in a 24-bit word (8.5.1.8). */
    tx[0] = (uint8_t)(command >> 8);
    tx[1] = (uint8_t)(command & 0xFF);
    /* Word 1: register data for WREG, else zero (input CRC is off). */
    tx[3] = (uint8_t)(data >> 8);
    tx[4] = (uint8_t)(data & 0xFF);
}

int32_t ads_code_from_bytes(const uint8_t b[3])
{
    uint32_t u = ((uint32_t)b[0] << 16) | ((uint32_t)b[1] << 8) | b[2];
    /* 24-bit two's complement (section 8.5.1.9): extend the sign bit. */
    if (u & 0x800000u) {
        u |= 0xFF000000u;
    }
    return (int32_t)u;
}

bool ads_parse_frame(const uint8_t rx[ADS_FRAME_BYTES], ads_frame_t *out)
{
    out->response = (uint16_t)(((uint16_t)rx[0] << 8) | rx[1]);
    for (int c = 0; c < ADS_NUM_CHANNELS; c++) {
        out->ch[c] = ads_code_from_bytes(&rx[(1 + c) * ADS_WORD_BYTES]);
    }
    const uint8_t *crc_word = &rx[(ADS_FRAME_WORDS - 1) * ADS_WORD_BYTES];
    out->crc_received = (uint16_t)(((uint16_t)crc_word[0] << 8) | crc_word[1]);
    /* The output CRC covers every word before the CRC word, padding
     * included (section 8.3.12): nine words = 27 bytes. */
    out->crc_computed = sg4_crc16(rx, (ADS_FRAME_WORDS - 1) * ADS_WORD_BYTES);
    out->crc_ok = (out->crc_received == out->crc_computed);
    return out->crc_ok;
}

uint16_t ads_clock_value_mask(uint8_t osr_code, uint8_t ch_mask)
{
    /* CLOCK register, section 8.6.4:
     *   CH7..CH0 enable from ch_mask (1Fh = CH0..CH4, FFh = CH0..CH7),
     *   XTAL_DIS = 1 (clock comes from the RP2040 on CLKIN),
     *   EXTREF_EN = 0 (internal 1.2 V reference), bit 5 = 0,
     *   OSR[2:0] = osr_code, PWR = 10b high-resolution mode.
     * Example: OSR 4096 (code 101b), mask 1Fh gives 1F96h; mask FFh gives FF96h. */
    return (uint16_t)(ADS_CLOCK_CH_EN(ch_mask) | ADS_CLOCK_XTAL_DIS |
                      ADS_CLOCK_OSR(osr_code) | ADS_CLOCK_PWR_HR);
}

uint16_t ads_clock_value(uint8_t osr_code)
{
    return ads_clock_value_mask(osr_code, SG4_ADC_CH_EN_MASK);
}

uint16_t ads_gain1_value(const uint8_t gain_code[SG4_NUM_STRAIN])
{
    /* GAIN1 register, section 8.6.5: PGAGAIN0 at 2:0, PGAGAIN1 at 6:4,
     * PGAGAIN2 at 10:8, PGAGAIN3 at 14:12. Bits 3, 7, 11, 15 write 0.
     * Example: gain 32 (101b) on all four channels gives 5555h. */
    uint16_t v = 0;
    for (int c = 0; c < SG4_NUM_STRAIN; c++) {
        v |= (uint16_t)((gain_code[c] & 0x7u) << (4 * c));
    }
    return v;
}

uint16_t ads_gain2_value(void)
{
    /* GAIN2 register, section 8.6.6: PGAGAIN4 at 2:0 = 011b (gain 8) for the
     * excitation monitor. CH5..CH7 are disabled and stay at gain 1. = 0003h. */
    return (uint16_t)ADS_GAIN_CODE_8;
}

/* ---- Settings helpers ------------------------------------------------------ */

int sg4_osr_to_code(uint32_t osr)
{
    switch (osr) {
    case 512:   return ADS_OSR_CODE_512;
    case 1024:  return ADS_OSR_CODE_1024;
    case 2048:  return ADS_OSR_CODE_2048;
    case 4096:  return ADS_OSR_CODE_4096;
    case 8192:  return ADS_OSR_CODE_8192;
    case 16384: return ADS_OSR_CODE_16384;
    default:    return -1;   /* 128 and 256 (32 and 16 kSPS) are not offered */
    }
}

uint32_t sg4_osr_from_code(uint8_t code)
{
    /* Table 8-2: OSR = 128 x 2^code. */
    return 128u << (code & 0x7u);
}

int sg4_gain_to_code(uint32_t gain)
{
    /* Only gains 8 to 128 are offered for the strain channels. The bridge
     * common mode is about 1.25 V, and the gain >= 8 input path allows
     * inputs up to AVDD - 1.8 V (datasheet section 6.3). */
    switch (gain) {
    case 8:   return ADS_GAIN_CODE_8;
    case 16:  return ADS_GAIN_CODE_16;
    case 32:  return ADS_GAIN_CODE_32;
    case 64:  return ADS_GAIN_CODE_64;
    case 128: return ADS_GAIN_CODE_128;
    default:  return -1;
    }
}

uint32_t sg4_gain_from_code(uint8_t code)
{
    return 1u << (code & 0x7u);
}

uint32_t sg4_rate_millihertz(uint8_t osr_code)
{
    uint32_t osr = sg4_osr_from_code(osr_code);
    uint64_t num = (uint64_t)SG4_ADC_FMOD_HZ * 1000u + osr / 2u;
    return (uint32_t)(num / osr);
}

uint32_t sg4_exc_fault_samples(uint8_t osr_code)
{
    uint32_t osr = sg4_osr_from_code(osr_code);
    /* samples = rate x 0.1 s = fMOD x ms / (1000 x OSR), rounded up */
    uint64_t num = (uint64_t)SG4_ADC_FMOD_HZ * SG4_EXC_FAULT_MS;
    uint64_t den = (uint64_t)osr * 1000u;
    uint32_t n = (uint32_t)((num + den - 1u) / den);
    return n ? n : 1u;
}

int32_t sg4_exc_millivolt(int32_t ch4_code)
{
    /* Pin voltage = code x 1.2 V / (gain x 2^23)  (datasheet Equation 10).
     * Excitation = pin voltage x 21. In millivolts:
     *   mV = code x 1200 x 21 / (8 x 2^23) = code x 25200 / 2^26 */
    int64_t num = (int64_t)ch4_code * (ADS_VREF_MICROVOLT / 1000) * SG4_MON_DIVIDER;
    int64_t den = (int64_t)SG4_MON_GAIN << 23;
    return (int32_t)((num + (num >= 0 ? den / 2 : -den / 2)) / den);
}

/* ---- Excitation monitor ---------------------------------------------------- */

void sg4_excmon_reset(sg4_excmon_t *m)
{
    m->low_count = 0;
}

int32_t sg4_exc_fault_code(bool high_voltage)
{
    return high_voltage ? SG4_EXC_FAULT_CODE : SG4_EXC_FAULT_LOW_CODE;
}

bool sg4_excmon_step_thresh(sg4_excmon_t *m, int32_t ch4_code,
                            int32_t fault_code, uint32_t limit_samples)
{
    if (ch4_code < fault_code) {
        if (m->low_count < UINT32_MAX) {
            m->low_count++;
        }
    } else {
        m->low_count = 0;
    }
    return m->low_count >= limit_samples;
}

bool sg4_excmon_step(sg4_excmon_t *m, int32_t ch4_code, uint32_t limit_samples)
{
    return sg4_excmon_step_thresh(m, ch4_code, SG4_EXC_FAULT_CODE, limit_samples);
}

/* ---- USB packets ------------------------------------------------------------ */

uint16_t sg4_pack_gains(const uint8_t strain_gain_code[SG4_NUM_STRAIN])
{
    uint16_t g = 0;
    for (int c = 0; c < SG4_NUM_STRAIN; c++) {
        g |= (uint16_t)((strain_gain_code[c] & 0x7u) << (3 * c));
    }
    g |= (uint16_t)(ADS_GAIN_CODE_8 << (3 * SG4_MON_CH));
    return g;
}

static size_t finish_packet(uint8_t *out, uint8_t type, size_t len)
{
    out[0] = SG4_PKT_SYNC0;
    out[1] = SG4_PKT_SYNC1;
    out[2] = type;
    out[3] = (uint8_t)(len & 0xFF);
    out[4] = (uint8_t)(len >> 8);
    uint16_t crc = sg4_crc16(&out[2], 3 + len);
    out[SG4_PKT_HEADER + len] = (uint8_t)(crc & 0xFF);
    out[SG4_PKT_HEADER + len + 1] = (uint8_t)(crc >> 8);
    return len + SG4_PKT_OVERHEAD;
}

size_t sg4_encode_packet(uint8_t *out, size_t cap, uint8_t type,
                         const uint8_t *payload, size_t len)
{
    if (len > 0xFFFFu || cap < len + SG4_PKT_OVERHEAD) {
        return 0;
    }
    memcpy(&out[SG4_PKT_HEADER], payload, len);
    return finish_packet(out, type, len);
}

size_t sg4_encode_data(uint8_t *out, size_t cap, const sg4_data_header_t *h,
                       const int32_t samples[][SG4_NUM_CH], uint8_t nsamp)
{
    size_t len = SG4_DATA_HEADER + (size_t)nsamp * SG4_NUM_CH * 3u;
    if (nsamp == 0 || nsamp > SG4_DATA_MAX_SAMPLES || cap < len + SG4_PKT_OVERHEAD) {
        return 0;
    }
    uint8_t *p = &out[SG4_PKT_HEADER];
    p[0] = (uint8_t)(h->seq & 0xFF);
    p[1] = (uint8_t)((h->seq >> 8) & 0xFF);
    p[2] = (uint8_t)((h->seq >> 16) & 0xFF);
    p[3] = (uint8_t)((h->seq >> 24) & 0xFF);
    p[4] = h->flags;
    p[5] = (uint8_t)(h->gains & 0xFF);
    p[6] = (uint8_t)(h->gains >> 8);
    p[7] = h->osr_code;
    p[8] = nsamp;
    p[9] = SG4_NUM_CH;
    p += SG4_DATA_HEADER;
    for (uint8_t s = 0; s < nsamp; s++) {
        for (int c = 0; c < SG4_NUM_CH; c++) {
            uint32_t u = (uint32_t)samples[s][c];
            *p++ = (uint8_t)(u & 0xFF);
            *p++ = (uint8_t)((u >> 8) & 0xFF);
            *p++ = (uint8_t)((u >> 16) & 0xFF);
        }
    }
    return finish_packet(out, SG4_PKT_DATA, len);
}

size_t sg4_encode_text(uint8_t *out, size_t cap, const char *text)
{
    size_t len = strlen(text);
    if (len > SG4_TEXT_MAX) {
        len = SG4_TEXT_MAX;
    }
    return sg4_encode_packet(out, cap, SG4_PKT_TEXT, (const uint8_t *)text, len);
}

/* ---- Host commands ---------------------------------------------------------- */

static char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

/* Split a line into at most max_tok lower-case tokens. Returns the count,
 * or -1 if there are too many tokens or a token is too long. */
#define TOK_LEN 12
static int tokenize(const char *line, char tok[][TOK_LEN], int max_tok)
{
    int n = 0;
    const char *p = line;
    for (;;) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            p++;
        }
        if (*p == '\0') {
            return n;
        }
        if (n == max_tok) {
            return -1;
        }
        int len = 0;
        while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
            if (len == TOK_LEN - 1) {
                return -1;
            }
            tok[n][len++] = lower(*p++);
        }
        tok[n][len] = '\0';
        n++;
    }
}

static bool parse_uint(const char *s, uint32_t *out)
{
    if (*s == '\0') {
        return false;
    }
    uint32_t v = 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9' || v > 100000000u) {
            return false;
        }
        v = v * 10u + (uint32_t)(*s - '0');
    }
    *out = v;
    return true;
}

static bool parse_on_off(const char *s, uint32_t *out)
{
    if (strcmp(s, "on") == 0 || strcmp(s, "1") == 0) {
        *out = 1;
        return true;
    }
    if (strcmp(s, "off") == 0 || strcmp(s, "0") == 0) {
        *out = 0;
        return true;
    }
    return false;
}

static sg4_cmd_t invalid(const char *why)
{
    sg4_cmd_t c = { SG4_CMD_INVALID, 0, 0, why };
    return c;
}

static sg4_cmd_t simple(sg4_cmd_type_t t, int ntok)
{
    if (ntok != 1) {
        return invalid("no argument expected");
    }
    sg4_cmd_t c = { t, 0, 0, NULL };
    return c;
}

sg4_cmd_t sg4_parse_command(const char *line)
{
    char tok[3][TOK_LEN];
    int n = tokenize(line, tok, 3);
    sg4_cmd_t cmd = { SG4_CMD_NONE, 0, 0, NULL };

    if (n == 0) {
        return cmd;
    }
    if (n < 0) {
        return invalid("line too long");
    }
    const char *name = tok[0];

    if (strcmp(name, "ver") == 0)    return simple(SG4_CMD_VER, n);
    if (strcmp(name, "status") == 0 || strcmp(name, "?") == 0)
                                     return simple(SG4_CMD_STATUS, n);
    if (strcmp(name, "start") == 0)  return simple(SG4_CMD_START, n);
    if (strcmp(name, "stop") == 0)   return simple(SG4_CMD_STOP, n);
    if (strcmp(name, "clear") == 0)  return simple(SG4_CMD_CLEAR, n);
    if (strcmp(name, "boot") == 0)   return simple(SG4_CMD_BOOT, n);

    if (strcmp(name, "osr") == 0) {
        if (n != 2 || !parse_uint(tok[1], &cmd.value) || sg4_osr_to_code(cmd.value) < 0) {
            return invalid("use: osr 512|1024|2048|4096|8192|16384");
        }
        cmd.type = SG4_CMD_OSR;
        return cmd;
    }
    if (strcmp(name, "exc") == 0 || strcmp(name, "shunt") == 0) {
        if (n != 2 || !parse_on_off(tok[1], &cmd.value)) {
            return invalid("use: exc on|off, shunt on|off");
        }
        cmd.type = (name[0] == 'e') ? SG4_CMD_EXC : SG4_CMD_SHUNT;
        return cmd;
    }
    if (strcmp(name, "exc_sel") == 0) {
        if (n != 2 || !parse_on_off(tok[1], &cmd.value)) {
            return invalid("use: exc_sel 0|1");
        }
        cmd.type = SG4_CMD_EXC_SEL;
        return cmd;
    }
    if (strcmp(name, "aux") == 0) {
        if (n != 2 || !parse_on_off(tok[1], &cmd.value)) {
            return invalid("use: aux 0|1");
        }
        cmd.type = SG4_CMD_AUX;
        return cmd;
    }
    if (strcmp(name, "gain") == 0 || strcmp(name, "bridge") == 0) {
        uint32_t ch = 0;
        if (n != 3 || !parse_uint(tok[1], &ch) || ch < 1 || ch > SG4_NUM_STRAIN) {
            return invalid("channel must be 1 to 4");
        }
        cmd.channel = (uint8_t)ch;
        if (name[0] == 'g') {
            if (!parse_uint(tok[2], &cmd.value) || sg4_gain_to_code(cmd.value) < 0) {
                return invalid("use: gain <1-4> 8|16|32|64|128");
            }
            cmd.type = SG4_CMD_GAIN;
            return cmd;
        }
        if (strcmp(tok[2], "full") == 0)         cmd.value = SG4_BRIDGE_FULL;
        else if (strcmp(tok[2], "half") == 0)    cmd.value = SG4_BRIDGE_HALF;
        else if (strcmp(tok[2], "quarter") == 0) cmd.value = SG4_BRIDGE_QUARTER;
        else return invalid("use: bridge <1-4> full|half|quarter");
        cmd.type = SG4_CMD_BRIDGE;
        return cmd;
    }
    return invalid("unknown command");
}

bool sg4_bridge_needs_completion(uint32_t bridge)
{
    /* docs/firmware-interface.md, "Bridge configurations": quarter and half
     * bridge use the on-board 1 kohm + 1 kohm midpoint, HB_ENn high. */
    return bridge == SG4_BRIDGE_HALF || bridge == SG4_BRIDGE_QUARTER;
}

const char *sg4_bridge_name(uint32_t bridge)
{
    switch (bridge) {
    case SG4_BRIDGE_FULL:    return "full";
    case SG4_BRIDGE_HALF:    return "half";
    case SG4_BRIDGE_QUARTER: return "quarter";
    default:                 return "?";
    }
}
