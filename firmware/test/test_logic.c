/*
 * Host unit tests for the SG4 pure logic (src/sg4_logic.c).
 * Build and run:  sh run_tests.sh
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sg4_logic.h"

static int checks, failures;

#define CHECK(cond) do { \
        checks++; \
        if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)
#define CHECK_EQ(a, b) do { \
        long long a_ = (long long)(a), b_ = (long long)(b); \
        checks++; \
        if (a_ != b_) { failures++; printf("FAIL %s:%d: %s = %lld (0x%llx), expected %lld (0x%llx)\n", \
            __FILE__, __LINE__, #a, a_, (unsigned long long)a_, b_, (unsigned long long)b_); } \
    } while (0)

/* Reference CRC written straight from the datasheet definition (section
 * 8.3.12, Table 8-7): polynomial x^16 + x^12 + x^5 + 1, binary
 * 0001 0000 0010 0001, seed FFFFh, one bit at a time, MSB first. */
static uint16_t crc_reference(const uint8_t *d, size_t n)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < n; i++) {
        for (int bit = 7; bit >= 0; bit--) {
            int in = (d[i] >> bit) & 1;
            int top = (crc >> 15) & 1;
            crc = (uint16_t)(crc << 1);
            if (in ^ top) {
                crc ^= 0x1021;      /* x^12 + x^5 + 1 (x^16 is the shifted-out bit) */
            }
        }
    }
    return crc;
}

static void put_word(uint8_t *frame, int word, uint32_t value24)
{
    frame[word * 3 + 0] = (uint8_t)(value24 >> 16);
    frame[word * 3 + 1] = (uint8_t)(value24 >> 8);
    frame[word * 3 + 2] = (uint8_t)value24;
}

/* Make a converter output frame the way the ADS131M08 does. */
static void make_adc_frame(uint8_t *frame, uint16_t status, const int32_t ch[8])
{
    put_word(frame, 0, (uint32_t)status << 8);
    for (int c = 0; c < 8; c++) {
        put_word(frame, 1 + c, (uint32_t)ch[c] & 0xFFFFFF);
    }
    put_word(frame, 9, (uint32_t)crc_reference(frame, 27) << 8);
}

static void test_crc(void)
{
    /* Worked example: the standard check value of this CRC (CCITT polynomial
     * 1021h, seed FFFFh, no reflection, no final XOR; known as
     * CRC-16/CCITT-FALSE) for the ASCII text "123456789" is 29B1h. */
    CHECK_EQ(sg4_crc16((const uint8_t *)"123456789", 9), 0x29B1);
    CHECK_EQ(sg4_crc16(NULL, 0), 0xFFFF);                 /* seed */
    uint8_t zero = 0;
    CHECK_EQ(sg4_crc16(&zero, 1), 0xE1F0);                /* hand-checked by the bitwise reference below */
    CHECK_EQ(crc_reference(&zero, 1), 0xE1F0);

    /* Table-driven code against the bitwise datasheet definition. */
    srand(12345);
    for (int t = 0; t < 2000; t++) {
        uint8_t buf[64];
        size_t n = (size_t)(rand() % 64);
        for (size_t i = 0; i < n; i++) buf[i] = (uint8_t)rand();
        CHECK_EQ(sg4_crc16(buf, n), crc_reference(buf, n));
    }
    /* Incremental update gives the same result. */
    const uint8_t *m = (const uint8_t *)"123456789";
    CHECK_EQ(sg4_crc16_update(sg4_crc16(m, 4), m + 4, 5), 0x29B1);
    /* A message followed by its own CRC (MSB first) leaves a zero remainder. */
    uint8_t msg[11];
    memcpy(msg, m, 9);
    msg[9] = 0x29; msg[10] = 0xB1;
    CHECK_EQ(sg4_crc16(msg, 11), 0);
}

static void test_command_words(void)
{
    /* Table 8-11: RREG = 101a aaaa annn nnnn, WREG = 011a aaaa annn nnnn,
     * WREG response = 010a aaaa ammm mmmm. */
    CHECK_EQ(ADS_CMD_RREG(ADS_REG_ID), 0xA000);
    CHECK_EQ(ADS_CMD_RREG(ADS_REG_MODE), 0xA100);     /* 101 000010 0000000 */
    CHECK_EQ(ADS_CMD_RREG(ADS_REG_CLOCK), 0xA180);
    CHECK_EQ(ADS_CMD_WREG(ADS_REG_MODE), 0x6100);
    CHECK_EQ(ADS_CMD_WREG(ADS_REG_CLOCK), 0x6180);
    CHECK_EQ(ADS_CMD_WREG(ADS_REG_GAIN1), 0x6200);
    CHECK_EQ(ADS_CMD_WREG(ADS_REG_GAIN2), 0x6280);
    CHECK_EQ(ADS_RSP_WREG(ADS_REG_GAIN1), 0x4200);
    CHECK_EQ(ADS_CMD_RREG(0x3F), 0xBF80);
    CHECK_EQ(ADS_FRAME_BYTES, 30);

    uint8_t tx[ADS_FRAME_BYTES];
    memset(tx, 0xEE, sizeof tx);
    ads_build_frame(tx, ADS_CMD_WREG(ADS_REG_CLOCK), 0x1F96);
    CHECK_EQ(tx[0], 0x61); CHECK_EQ(tx[1], 0x80); CHECK_EQ(tx[2], 0x00);
    CHECK_EQ(tx[3], 0x1F); CHECK_EQ(tx[4], 0x96); CHECK_EQ(tx[5], 0x00);
    for (int i = 6; i < ADS_FRAME_BYTES; i++) CHECK_EQ(tx[i], 0);
}

static void test_register_values(void)
{
    /* CLOCK (8.6.4): CH4..CH0 enable = 1Fh in the high byte; low byte =
     * XTAL_DIS (80h) | OSR << 2 | PWR 10b. */
    CHECK_EQ(ads_clock_value(ADS_OSR_CODE_4096), 0x1F96);
    CHECK_EQ(ads_clock_value(ADS_OSR_CODE_512), 0x1F8A);
    CHECK_EQ(ads_clock_value(ADS_OSR_CODE_1024), 0x1F8E);
    CHECK_EQ(ads_clock_value(ADS_OSR_CODE_16384), 0x1F9E);
    /* Rev E: ads_clock_value_mask supports enabling CH5..CH7 (0xFFu). */
    CHECK_EQ(ads_clock_value_mask(ADS_OSR_CODE_4096, SG4_ADC_CH_EN_MASK), 0x1F96);
    CHECK_EQ(ads_clock_value_mask(ADS_OSR_CODE_4096, SG4_ADC_CH_EN_ALL_MASK), 0xFF96);
    CHECK_EQ(ads_clock_value_mask(ADS_OSR_CODE_512, SG4_ADC_CH_EN_ALL_MASK), 0xFF8A);
    CHECK_EQ(ads_clock_value_mask(ADS_OSR_CODE_16384, SG4_ADC_CH_EN_ALL_MASK), 0xFF9E);
    /* reserved bit 5 and EXTREF_EN bit 6 are always written 0 */
    for (uint8_t c = 0; c < 8; c++) {
        CHECK_EQ(ads_clock_value(c) & 0x0060, 0);
        CHECK_EQ(ads_clock_value_mask(c, SG4_ADC_CH_EN_ALL_MASK) & 0x0060, 0);
    }

    uint8_t g32[4] = { 5, 5, 5, 5 };
    CHECK_EQ(ads_gain1_value(g32), 0x5555);
    uint8_t gmix[4] = { 3, 4, 6, 7 };                  /* 8, 16, 64, 128 */
    CHECK_EQ(ads_gain1_value(gmix), 0x7643);
    CHECK_EQ(ads_gain1_value(gmix) & 0x8888, 0);       /* reserved bits 0 */
    CHECK_EQ(ads_gain2_value(), 0x0003);
    /* MODE (8.6.3): only WLENGTH = 01b and TIMEOUT = 1 are set. */
    CHECK_EQ(ADS_MODE_SG4, 0x0110);
    CHECK_EQ(ADS_MODE_SG4, ADS_MODE_RESET_VALUE & ~ADS_STATUS_RESET);
}

static void test_settings(void)
{
    CHECK_EQ(sg4_osr_to_code(512), 2);   CHECK_EQ(sg4_osr_to_code(1024), 3);
    CHECK_EQ(sg4_osr_to_code(2048), 4);  CHECK_EQ(sg4_osr_to_code(4096), 5);
    CHECK_EQ(sg4_osr_to_code(8192), 6);  CHECK_EQ(sg4_osr_to_code(16384), 7);
    CHECK_EQ(sg4_osr_to_code(128), -1);  CHECK_EQ(sg4_osr_to_code(256), -1);
    CHECK_EQ(sg4_osr_to_code(1000), -1); CHECK_EQ(sg4_osr_to_code(0), -1);
    for (uint32_t osr = 512; osr <= 16384; osr *= 2)
        CHECK_EQ(sg4_osr_from_code((uint8_t)sg4_osr_to_code(osr)), osr);

    CHECK_EQ(sg4_gain_to_code(8), 3);    CHECK_EQ(sg4_gain_to_code(16), 4);
    CHECK_EQ(sg4_gain_to_code(32), 5);   CHECK_EQ(sg4_gain_to_code(64), 6);
    CHECK_EQ(sg4_gain_to_code(128), 7);
    CHECK_EQ(sg4_gain_to_code(1), -1);   CHECK_EQ(sg4_gain_to_code(4), -1);
    CHECK_EQ(sg4_gain_to_code(33), -1);
    for (uint32_t g = 8; g <= 128; g *= 2)
        CHECK_EQ(sg4_gain_from_code((uint8_t)sg4_gain_to_code(g)), g);

    /* Clock plan: 131 MHz / 16 = 8.1875 MHz, fMOD = 4.09375 MHz. */
    CHECK_EQ(SG4_ADC_CLKIN_HZ, 8187500);
    CHECK_EQ(SG4_ADC_FMOD_HZ, 4093750);
    CHECK(SG4_ADC_CLKIN_HZ <= 8200000);                /* fCLKIN max for gain > 2 */
    CHECK_EQ(sg4_rate_millihertz(ADS_OSR_CODE_4096), 999451);    /* 999.4507 Hz */
    CHECK_EQ(sg4_rate_millihertz(ADS_OSR_CODE_512), 7995605);    /* 7995.605 Hz */
    CHECK_EQ(sg4_rate_millihertz(ADS_OSR_CODE_16384), 249863);   /* 249.863 Hz  */

    /* 100 ms of samples, rounded up. */
    CHECK_EQ(sg4_exc_fault_samples(ADS_OSR_CODE_512), 800);
    CHECK_EQ(sg4_exc_fault_samples(ADS_OSR_CODE_4096), 100);
    CHECK_EQ(sg4_exc_fault_samples(ADS_OSR_CODE_16384), 25);
}

static void test_excitation(void)
{
    /* code = V_exc / 21 x gain / 1.2 V x 2^23 */
    double code_2v0 = 2.0 / 21.0 * 8.0 / 1.2 * 8388608.0;
    CHECK(fabs(code_2v0 - SG4_EXC_FAULT_CODE) < 1.0);
    int32_t code_2v5 = (int32_t)lround(2.5 / 21.0 * 8.0 / 1.2 * 8388608.0);
    CHECK_EQ(sg4_exc_millivolt(code_2v5), 2500);
    CHECK_EQ(sg4_exc_millivolt(SG4_EXC_FAULT_CODE), 2000);
    CHECK_EQ(sg4_exc_millivolt(0), 0);
    CHECK_EQ(sg4_exc_millivolt(-code_2v5), -2500);
    /* 2.5 V must fit into the monitor range (gain 8: 150 mV full scale). */
    CHECK(code_2v5 < ADS_CODE_MAX);

    sg4_excmon_t m;
    sg4_excmon_reset(&m);
    /* healthy: never trips */
    for (int i = 0; i < 1000; i++) CHECK(!sg4_excmon_step(&m, code_2v5, 100));
    /* 99 low samples, then one good one: no trip, counter starts again */
    for (int i = 0; i < 99; i++) CHECK(!sg4_excmon_step(&m, 0, 100));
    CHECK(!sg4_excmon_step(&m, code_2v5, 100));
    for (int i = 0; i < 99; i++) CHECK(!sg4_excmon_step(&m, SG4_EXC_FAULT_CODE - 1, 100));
    /* the 100th low sample in a row trips */
    CHECK(sg4_excmon_step(&m, SG4_EXC_FAULT_CODE - 1, 100));
    /* exactly at the limit counts as good */
    sg4_excmon_reset(&m);
    CHECK(!sg4_excmon_step(&m, SG4_EXC_FAULT_CODE, 1));
    CHECK(sg4_excmon_step(&m, SG4_EXC_FAULT_CODE - 1, 1));

    /* Rev E low-power excitation (EXC_SEL = 0, 1.204 V nominal, 0.95 V limit) */
    double code_0v95 = 0.95 / 21.0 * 8.0 / 1.2 * 8388608.0;
    CHECK(fabs(code_0v95 - SG4_EXC_FAULT_LOW_CODE) < 1.0);
    CHECK_EQ(sg4_exc_millivolt(SG4_EXC_FAULT_LOW_CODE), 950);
    CHECK_EQ(sg4_exc_fault_code(true), SG4_EXC_FAULT_CODE);
    CHECK_EQ(sg4_exc_fault_code(false), SG4_EXC_FAULT_LOW_CODE);
    int32_t code_1v204 = (int32_t)lround(1.204 / 21.0 * 8.0 / 1.2 * 8388608.0);
    CHECK_EQ(sg4_exc_millivolt(code_1v204), 1204);
    sg4_excmon_reset(&m);
    for (int i = 0; i < 1000; i++) {
        CHECK(!sg4_excmon_step_thresh(&m, code_1v204, SG4_EXC_FAULT_LOW_CODE, 100));
    }
    for (int i = 0; i < 99; i++) {
        CHECK(!sg4_excmon_step_thresh(&m, SG4_EXC_FAULT_LOW_CODE - 1, SG4_EXC_FAULT_LOW_CODE, 100));
    }
    CHECK(sg4_excmon_step_thresh(&m, SG4_EXC_FAULT_LOW_CODE - 1, SG4_EXC_FAULT_LOW_CODE, 100));
    sg4_excmon_reset(&m);
    CHECK(!sg4_excmon_step_thresh(&m, SG4_EXC_FAULT_LOW_CODE, SG4_EXC_FAULT_LOW_CODE, 1));
    CHECK(sg4_excmon_step_thresh(&m, SG4_EXC_FAULT_LOW_CODE - 1, SG4_EXC_FAULT_LOW_CODE, 1));
}

static void test_frame_parse(void)
{
    uint8_t frame[ADS_FRAME_BYTES];
    const int32_t ch[8] = { 0, 1, -1, 0x7FFFFF, -0x800000, 0x123456, -0x123456, 42 };
    make_adc_frame(frame, 0x051F, ch);

    ads_frame_t f;
    CHECK(ads_parse_frame(frame, &f));
    CHECK(f.crc_ok);
    CHECK_EQ(f.response, 0x051F);
    for (int c = 0; c < 8; c++) CHECK_EQ(f.ch[c], ch[c]);
    CHECK_EQ(f.crc_received, f.crc_computed);

    /* Table 8-10: 7FFFFFh = +FS, 800000h = -FS, FFFFFFh = -1 LSB. */
    const uint8_t pos[3] = { 0x7F, 0xFF, 0xFF }, neg[3] = { 0x80, 0x00, 0x00 };
    const uint8_t m1[3] = { 0xFF, 0xFF, 0xFF }, one[3] = { 0x00, 0x00, 0x01 };
    CHECK_EQ(ads_code_from_bytes(pos), 8388607);
    CHECK_EQ(ads_code_from_bytes(neg), -8388608);
    CHECK_EQ(ads_code_from_bytes(m1), -1);
    CHECK_EQ(ads_code_from_bytes(one), 1);

    /* Any single bit error in the 27 data bytes or the CRC must be caught. */
    for (int bit = 0; bit < 29 * 8; bit++) {
        uint8_t bad[ADS_FRAME_BYTES];
        memcpy(bad, frame, sizeof bad);
        bad[bit / 8] ^= (uint8_t)(1u << (bit % 8));
        CHECK(!ads_parse_frame(bad, &f));
    }
    /* A dead bus (all zeros or all ones) must not pass. */
    memset(frame, 0x00, sizeof frame);
    CHECK(!ads_parse_frame(frame, &f));
    memset(frame, 0xFF, sizeof frame);
    CHECK(!ads_parse_frame(frame, &f));
}

static void test_packets(void)
{
    uint8_t out[600];
    /* text packet */
    size_t n = sg4_encode_text(out, sizeof out, "ok start");
    CHECK_EQ(n, 8 + SG4_PKT_OVERHEAD);
    CHECK_EQ(out[0], 0xA5); CHECK_EQ(out[1], 0x5A); CHECK_EQ(out[2], SG4_PKT_TEXT);
    CHECK_EQ(out[3], 8); CHECK_EQ(out[4], 0);
    CHECK(memcmp(&out[5], "ok start", 8) == 0);
    uint16_t crc = crc_reference(&out[2], 3 + 8);
    CHECK_EQ(out[13], crc & 0xFF); CHECK_EQ(out[14], crc >> 8);
    /* too small a buffer */
    CHECK_EQ(sg4_encode_text(out, 10, "ok start"), 0);
    /* long text is cut */
    char longtext[1000];
    memset(longtext, 'x', sizeof longtext - 1);
    longtext[sizeof longtext - 1] = 0;
    CHECK_EQ(sg4_encode_text(out, sizeof out, longtext), SG4_TEXT_MAX + SG4_PKT_OVERHEAD);

    /* data packet */
    const uint8_t gcodes[4] = { 5, 3, 7, 4 };
    CHECK_EQ(sg4_pack_gains(gcodes), (5) | (3 << 3) | (7 << 6) | (4 << 9) | (3 << 12));
    sg4_data_header_t h = { .seq = 0x89ABCDEF, .flags = 0x13,
                            .gains = sg4_pack_gains(gcodes), .osr_code = 5 };
    const int32_t s[2][SG4_NUM_CH] = {
        { 1, -1, 8388607, -8388608, 6657625 },
        { 0x010203, -0x010203, 0, 100, -100 },
    };
    n = sg4_encode_data(out, sizeof out, &h, s, 2);
    CHECK_EQ(n, SG4_PKT_OVERHEAD + SG4_DATA_HEADER + 2 * 5 * 3);
    CHECK_EQ(out[2], SG4_PKT_DATA);
    CHECK_EQ(out[3] | (out[4] << 8), SG4_DATA_HEADER + 30);
    const uint8_t *p = &out[5];
    CHECK_EQ(p[0], 0xEF); CHECK_EQ(p[1], 0xCD); CHECK_EQ(p[2], 0xAB); CHECK_EQ(p[3], 0x89);
    CHECK_EQ(p[4], 0x13);
    CHECK_EQ(p[5] | (p[6] << 8), h.gains);
    CHECK_EQ(p[7], 5); CHECK_EQ(p[8], 2); CHECK_EQ(p[9], 5);
    CHECK_EQ(p[10], 0x01); CHECK_EQ(p[11], 0x00); CHECK_EQ(p[12], 0x00);       /* 1 */
    CHECK_EQ(p[13], 0xFF); CHECK_EQ(p[14], 0xFF); CHECK_EQ(p[15], 0xFF);       /* -1 */
    CHECK_EQ(p[16], 0xFF); CHECK_EQ(p[17], 0xFF); CHECK_EQ(p[18], 0x7F);       /* +FS */
    CHECK_EQ(p[19], 0x00); CHECK_EQ(p[20], 0x00); CHECK_EQ(p[21], 0x80);       /* -FS */
    CHECK_EQ(p[25], 0x03); CHECK_EQ(p[26], 0x02); CHECK_EQ(p[27], 0x01);       /* 0x010203 */
    crc = crc_reference(&out[2], 3 + SG4_DATA_HEADER + 30);
    CHECK_EQ(out[n - 2], crc & 0xFF); CHECK_EQ(out[n - 1], crc >> 8);

    /* limits */
    static int32_t big[SG4_DATA_MAX_SAMPLES + 1][SG4_NUM_CH];
    CHECK_EQ(sg4_encode_data(out, sizeof out, &h, big, 0), 0);
    CHECK_EQ(sg4_encode_data(out, sizeof out, &h, big, SG4_DATA_MAX_SAMPLES + 1), 0);
    CHECK_EQ(sg4_encode_data(out, sizeof out, &h, big, SG4_DATA_MAX_SAMPLES), SG4_DATA_MAX_PACKET);
    CHECK_EQ(SG4_DATA_MAX_PACKET, 257);
    CHECK_EQ(sg4_encode_data(out, SG4_DATA_MAX_PACKET - 1, &h, big, SG4_DATA_MAX_SAMPLES), 0);
}

static void test_commands(void)
{
    sg4_cmd_t c;
    c = sg4_parse_command("");            CHECK_EQ(c.type, SG4_CMD_NONE);
    c = sg4_parse_command("   \r\n");     CHECK_EQ(c.type, SG4_CMD_NONE);
    c = sg4_parse_command("ver");         CHECK_EQ(c.type, SG4_CMD_VER);
    c = sg4_parse_command("status");      CHECK_EQ(c.type, SG4_CMD_STATUS);
    c = sg4_parse_command("?");           CHECK_EQ(c.type, SG4_CMD_STATUS);
    c = sg4_parse_command("START");       CHECK_EQ(c.type, SG4_CMD_START);
    c = sg4_parse_command(" stop ");      CHECK_EQ(c.type, SG4_CMD_STOP);
    c = sg4_parse_command("clear");       CHECK_EQ(c.type, SG4_CMD_CLEAR);
    c = sg4_parse_command("boot");        CHECK_EQ(c.type, SG4_CMD_BOOT);
    c = sg4_parse_command("boot now");    CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("bootx");       CHECK_EQ(c.type, SG4_CMD_INVALID);
    CHECK(c.error != NULL);

    c = sg4_parse_command("osr 4096");    CHECK_EQ(c.type, SG4_CMD_OSR); CHECK_EQ(c.value, 4096);
    c = sg4_parse_command("osr 512");     CHECK_EQ(c.type, SG4_CMD_OSR); CHECK_EQ(c.value, 512);
    c = sg4_parse_command("osr 16384");   CHECK_EQ(c.type, SG4_CMD_OSR); CHECK_EQ(c.value, 16384);
    c = sg4_parse_command("osr 256");     CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("osr");         CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("osr abc");     CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("osr 4096 1");  CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("osr -4096");   CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("osr 99999999999999"); CHECK_EQ(c.type, SG4_CMD_INVALID);

    c = sg4_parse_command("gain 1 32");
    CHECK_EQ(c.type, SG4_CMD_GAIN); CHECK_EQ(c.channel, 1); CHECK_EQ(c.value, 32);
    c = sg4_parse_command("Gain 4 128");
    CHECK_EQ(c.type, SG4_CMD_GAIN); CHECK_EQ(c.channel, 4); CHECK_EQ(c.value, 128);
    c = sg4_parse_command("gain 0 32");   CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("gain 5 32");   CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("gain 1 4");    CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("gain 1 1");    CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("gain 1");      CHECK_EQ(c.type, SG4_CMD_INVALID);

    c = sg4_parse_command("bridge 2 quarter");
    CHECK_EQ(c.type, SG4_CMD_BRIDGE); CHECK_EQ(c.channel, 2); CHECK_EQ(c.value, SG4_BRIDGE_QUARTER);
    c = sg4_parse_command("bridge 3 HALF");
    CHECK_EQ(c.type, SG4_CMD_BRIDGE); CHECK_EQ(c.value, SG4_BRIDGE_HALF);
    c = sg4_parse_command("bridge 4 full");
    CHECK_EQ(c.type, SG4_CMD_BRIDGE); CHECK_EQ(c.value, SG4_BRIDGE_FULL);
    c = sg4_parse_command("bridge 4 triple"); CHECK_EQ(c.type, SG4_CMD_INVALID);
    /* docs/firmware-interface.md "Bridge configurations": HB_EN high for
     * quarter and half, low for full. */
    CHECK(sg4_bridge_needs_completion(SG4_BRIDGE_QUARTER));
    CHECK(sg4_bridge_needs_completion(SG4_BRIDGE_HALF));
    CHECK(!sg4_bridge_needs_completion(SG4_BRIDGE_FULL));

    c = sg4_parse_command("exc on");      CHECK_EQ(c.type, SG4_CMD_EXC); CHECK_EQ(c.value, 1);
    c = sg4_parse_command("exc off");     CHECK_EQ(c.type, SG4_CMD_EXC); CHECK_EQ(c.value, 0);
    c = sg4_parse_command("exc 1");       CHECK_EQ(c.type, SG4_CMD_EXC); CHECK_EQ(c.value, 1);
    c = sg4_parse_command("exc maybe");   CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("exc_sel 0");   CHECK_EQ(c.type, SG4_CMD_EXC_SEL); CHECK_EQ(c.value, 0);
    c = sg4_parse_command("exc_sel 1");   CHECK_EQ(c.type, SG4_CMD_EXC_SEL); CHECK_EQ(c.value, 1);
    c = sg4_parse_command("EXC_SEL on");  CHECK_EQ(c.type, SG4_CMD_EXC_SEL); CHECK_EQ(c.value, 1);
    c = sg4_parse_command("exc_sel off"); CHECK_EQ(c.type, SG4_CMD_EXC_SEL); CHECK_EQ(c.value, 0);
    c = sg4_parse_command("exc_sel 2");   CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("exc_sel");     CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("aux 0");       CHECK_EQ(c.type, SG4_CMD_AUX); CHECK_EQ(c.value, 0);
    c = sg4_parse_command("aux 1");       CHECK_EQ(c.type, SG4_CMD_AUX); CHECK_EQ(c.value, 1);
    c = sg4_parse_command("aux on");      CHECK_EQ(c.type, SG4_CMD_AUX); CHECK_EQ(c.value, 1);
    c = sg4_parse_command("aux off");     CHECK_EQ(c.type, SG4_CMD_AUX); CHECK_EQ(c.value, 0);
    c = sg4_parse_command("aux 2");       CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("shunt on");    CHECK_EQ(c.type, SG4_CMD_SHUNT); CHECK_EQ(c.value, 1);
    c = sg4_parse_command("shunt off");   CHECK_EQ(c.type, SG4_CMD_SHUNT); CHECK_EQ(c.value, 0);
    c = sg4_parse_command("shunt");       CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("averyveryverylongword"); CHECK_EQ(c.type, SG4_CMD_INVALID);
    c = sg4_parse_command("a b c d");     CHECK_EQ(c.type, SG4_CMD_INVALID);
}

int main(void)
{
    test_crc();
    test_command_words();
    test_register_values();
    test_settings();
    test_excitation();
    test_frame_parse();
    test_packets();
    test_commands();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
