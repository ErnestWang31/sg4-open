/*
 * SG4 pure logic: no hardware access. This file compiles for the RP2040 and
 * on a PC (see test/). It holds
 *   - the CRC used by the ADS131M08 and by the USB packets,
 *   - ADS131M08 frame building and parsing,
 *   - register value helpers,
 *   - the USB packet encoder,
 *   - the host command parser,
 *   - the excitation fault monitor.
 */
#ifndef SG4_LOGIC_H
#define SG4_LOGIC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ads131m08.h"

#define SG4_FW_VERSION "1.1.0"

/* ---- Clock plan (docs/firmware-interface.md, "Converter clock") ---------- */
#define SG4_SYS_CLK_HZ      131000000u
#define SG4_ADC_CLK_DIV     16u
#define SG4_ADC_CLKIN_HZ    (SG4_SYS_CLK_HZ / SG4_ADC_CLK_DIV)      /* 8187500 */
/* fMOD = fCLKIN / 2 (datasheet section 8.3.6). Output rate = fMOD / OSR. */
#define SG4_ADC_FMOD_HZ     (SG4_ADC_CLKIN_HZ / 2u)                 /* 4093750 */

/* ---- Channels ------------------------------------------------------------ */
#define SG4_NUM_STRAIN      4      /* strain channels, converter CH0..CH3    */
#define SG4_MON_CH          4      /* converter CH4 = excitation monitor     */
#define SG4_NUM_CH          5      /* channels sent to the host: CH0..CH4    */
#define SG4_ADC_CH_EN_MASK      0x1Fu  /* CH0..CH4 on, CH5..CH7 off              */
#define SG4_ADC_CH_EN_ALL_MASK  0xFFu  /* CH0..CH7 all on (Rev E aux channels)   */

#define SG4_DEFAULT_OSR         4096u
#define SG4_DEFAULT_GAIN        32u
#define SG4_MON_GAIN            8u
/* Monitor divider: AIN4P = EX+ x 100/2100, so EX+ = CH4 voltage x 21. */
#define SG4_MON_DIVIDER         21

/* ---- Excitation fault ------------------------------------------------------
 * Required behavior 2: switch off if the monitor reads below 2.0 V for 100 ms.
 * 2.0 V / 21 = 95.238 mV at the pin. With gain 8, FSR = 150 mV:
 * code = 95.238 mV / 150 mV x 2^23 = 5326100. */
#define SG4_EXC_FAULT_MICROVOLT     2000000
#define SG4_EXC_FAULT_CODE          5326100
/* Rev E low-power excitation (EXC_SEL = 0, 1.204 V): fault below 0.95 V.
 * 0.95 V / 21 = 45.238 mV at the pin. With gain 8, FSR = 150 mV:
 * code = 45.238 mV / 150 mV x 2^23 = 2529898. */
#define SG4_EXC_FAULT_LOW_MICROVOLT 950000
#define SG4_EXC_FAULT_LOW_CODE      2529898
#define SG4_EXC_FAULT_MS            100u

/* ---- CRC -------------------------------------------------------------------
 * CCITT CRC, polynomial x^16 + x^12 + x^5 + 1 (1021h), seed FFFFh, MSB first
 * (datasheet section 8.3.12, Table 8-7). The same CRC protects USB packets. */
uint16_t sg4_crc16(const uint8_t *data, size_t len);
uint16_t sg4_crc16_update(uint16_t crc, const uint8_t *data, size_t len);

/* ---- ADS131M08 frames ----------------------------------------------------- */
typedef struct {
    uint16_t response;                 /* first word: STATUS or register data */
    int32_t  ch[ADS_NUM_CHANNELS];     /* sign-extended 24-bit codes          */
    uint16_t crc_received;
    uint16_t crc_computed;
    bool     crc_ok;
} ads_frame_t;

/* Build a ten-word DIN frame: command, one data word, zeros. */
void ads_build_frame(uint8_t tx[ADS_FRAME_BYTES], uint16_t command, uint16_t data);
/* Parse a ten-word DOUT frame. Returns crc_ok. */
bool ads_parse_frame(const uint8_t rx[ADS_FRAME_BYTES], ads_frame_t *out);
/* Sign-extend three big-endian bytes. */
int32_t ads_code_from_bytes(const uint8_t b[3]);

/* Register values for the SG4 configuration. */
uint16_t ads_clock_value_mask(uint8_t osr_code, uint8_t ch_mask);
uint16_t ads_clock_value(uint8_t osr_code);
uint16_t ads_gain1_value(const uint8_t gain_code[SG4_NUM_STRAIN]);
uint16_t ads_gain2_value(void);

/* ---- Settings helpers ------------------------------------------------------ */
/* OSR 512, 1024, 2048, 4096, 8192, 16384 -> OSR[2:0] code. -1 if not offered. */
int      sg4_osr_to_code(uint32_t osr);
uint32_t sg4_osr_from_code(uint8_t code);
/* Gain 8, 16, 32, 64, 128 -> PGAGAIN code. -1 if not offered. */
int      sg4_gain_to_code(uint32_t gain);
uint32_t sg4_gain_from_code(uint8_t code);
/* Sample rate in millihertz (rounded) for an OSR code. */
uint32_t sg4_rate_millihertz(uint8_t osr_code);
/* Number of samples in SG4_EXC_FAULT_MS at this OSR (rounded up, at least 1). */
uint32_t sg4_exc_fault_samples(uint8_t osr_code);
/* Monitor code -> excitation voltage in millivolts. */
int32_t  sg4_exc_millivolt(int32_t ch4_code);

/* ---- Excitation monitor ---------------------------------------------------- */
typedef struct { uint32_t low_count; } sg4_excmon_t;
void sg4_excmon_reset(sg4_excmon_t *m);
/* Fault threshold code for EXC_SEL state: true = 2.528 V (2.0 V limit),
 * false = 1.204 V (0.95 V limit). */
int32_t sg4_exc_fault_code(bool high_voltage);
/* Feed one monitor sample with an explicit fault threshold code. */
bool sg4_excmon_step_thresh(sg4_excmon_t *m, int32_t ch4_code,
                            int32_t fault_code, uint32_t limit_samples);
/* Feed one monitor sample while excitation is on (2.0 V threshold).
 * Returns true when the voltage has been low for limit_samples in a row. */
bool sg4_excmon_step(sg4_excmon_t *m, int32_t ch4_code, uint32_t limit_samples);

/* ---- USB packets (device to host) -------------------------------------------
 * All multi-byte fields are little-endian.
 *   0     0xA5
 *   1     0x5A
 *   2     type (SG4_PKT_DATA or SG4_PKT_TEXT)
 *   3..4  payload length N
 *   5..   payload
 *   5+N.. CRC-16 (sg4_crc16) over bytes 2 .. 4+N, low byte first
 */
#define SG4_PKT_SYNC0       0xA5u
#define SG4_PKT_SYNC1       0x5Au
#define SG4_PKT_DATA        0x01u
#define SG4_PKT_TEXT        0x02u
#define SG4_PKT_HEADER      5u
#define SG4_PKT_OVERHEAD    7u       /* header + CRC */

/* Data payload:
 *   0..3  seq      sequence number of the first sample set in this packet
 *   4     flags    SG4_FLAG_*
 *   5..6  gains    3-bit PGAGAIN code per channel, CH0 at bits 2:0 ... CH4 at 14:12
 *   7     osr_code OSR[2:0] code. Rate = 4093750 Hz / OSR
 *   8     nsamp    number of sample sets (1..SG4_DATA_MAX_SAMPLES)
 *   9     nch      channels per sample set (5)
 *   10..  nsamp x nch signed 24-bit codes, low byte first, CH0 first
 */
#define SG4_DATA_HEADER         10u
#define SG4_DATA_MAX_SAMPLES    16u
#define SG4_DATA_MAX_PACKET     (SG4_PKT_OVERHEAD + SG4_DATA_HEADER + \
                                 SG4_DATA_MAX_SAMPLES * SG4_NUM_CH * 3u)   /* 257 */
#define SG4_TEXT_MAX            400u

#define SG4_FLAG_EXC_ON     0x01u   /* excitation is on                       */
#define SG4_FLAG_SHUNT_ON   0x02u   /* shunt resistors are connected          */
#define SG4_FLAG_EXC_FAULT  0x04u   /* excitation was switched off by a fault */
#define SG4_FLAG_ADC_FAULT  0x08u   /* converter fault                        */
#define SG4_FLAG_RESTART    0x10u   /* first packet after start or after a
                                       settings change: a gap in seq before
                                       this packet is intended, not a loss    */

typedef struct {
    uint32_t seq;
    uint8_t  flags;
    uint16_t gains;
    uint8_t  osr_code;
} sg4_data_header_t;

/* Pack gain codes of CH0..CH4 into the 'gains' field. */
uint16_t sg4_pack_gains(const uint8_t strain_gain_code[SG4_NUM_STRAIN]);

/* Encode one packet. Returns the packet length, or 0 if it does not fit. */
size_t sg4_encode_packet(uint8_t *out, size_t cap, uint8_t type,
                         const uint8_t *payload, size_t len);
/* Encode a data packet from nsamp sample sets of SG4_NUM_CH codes each. */
size_t sg4_encode_data(uint8_t *out, size_t cap, const sg4_data_header_t *h,
                       const int32_t samples[][SG4_NUM_CH], uint8_t nsamp);
/* Encode a text packet from a C string (cut at SG4_TEXT_MAX). */
size_t sg4_encode_text(uint8_t *out, size_t cap, const char *text);

/* ---- Host commands (host to device) ------------------------------------------
 * One ASCII line per command, ended by LF or CR. Not case sensitive.
 * See docs/firmware-interface.md, "Wire protocol". */
typedef enum {
    SG4_CMD_NONE = 0,     /* empty line */
    SG4_CMD_VER,
    SG4_CMD_STATUS,
    SG4_CMD_START,
    SG4_CMD_STOP,
    SG4_CMD_OSR,          /* value = OSR                                   */
    SG4_CMD_GAIN,         /* channel = 1..4, value = gain                  */
    SG4_CMD_BRIDGE,       /* channel = 1..4, value = SG4_BRIDGE_*          */
    SG4_CMD_EXC,          /* value = 0 or 1                                */
    SG4_CMD_EXC_SEL,      /* value = 0 (1.204 V) or 1 (2.528 V)            */
    SG4_CMD_AUX,          /* value = 0 (CH0..4) or 1 (CH0..7)              */
    SG4_CMD_SHUNT,        /* value = 0 or 1                                */
    SG4_CMD_CLEAR,
    SG4_CMD_BOOT,
    SG4_CMD_INVALID
} sg4_cmd_type_t;

#define SG4_BRIDGE_FULL     0u   /* HB_EN low: S- comes from the terminal   */
#define SG4_BRIDGE_HALF     1u   /* HB_EN high: S- = on-board midpoint      */
#define SG4_BRIDGE_QUARTER  2u   /* HB_EN high                              */

typedef struct {
    sg4_cmd_type_t type;
    uint8_t  channel;     /* 1..4 when used */
    uint32_t value;
    const char *error;    /* reason when type == SG4_CMD_INVALID */
} sg4_cmd_t;

/* Parse one command line (no line ending needed). */
sg4_cmd_t sg4_parse_command(const char *line);
/* True if this bridge type needs the on-board half bridge (HB_ENn high). */
bool sg4_bridge_needs_completion(uint32_t bridge);
const char *sg4_bridge_name(uint32_t bridge);

#endif /* SG4_LOGIC_H */
