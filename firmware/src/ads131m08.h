/*
 * ADS131M08 register map, commands and timing.
 * Every value below is taken from the TI datasheet SBAS950B (February 2021).
 * The section or table is named beside each value.
 * This header has no hardware dependency. It also compiles on the host.
 */
#ifndef ADS131M08_H
#define ADS131M08_H

#include <stdint.h>

/* ---- SPI frame (section 8.5.1.7, 8.5.1.8) ---------------------------------
 * Word size after reset is 24 bits (MODE.WLENGTH = 01b).
 * A normal frame has ten words:
 *   DOUT: response, CH0 ... CH7 data, CRC
 *   DIN : command, (CRC or zero), eight words of zero
 * Commands, responses, register data and the CRC are 16 bits, MSB aligned,
 * so the third byte of those words is zero padding. */
#define ADS_WORD_BYTES        3
#define ADS_NUM_CHANNELS      8
#define ADS_FRAME_WORDS       10
#define ADS_FRAME_BYTES       (ADS_FRAME_WORDS * ADS_WORD_BYTES)   /* 30 */

/* ---- Commands (Table 8-11) ----------------------------------------------- */
#define ADS_CMD_NULL          0x0000u   /* response: STATUS register        */
#define ADS_CMD_RESET         0x0011u   /* response: FF28h                  */
#define ADS_CMD_STANDBY       0x0022u
#define ADS_CMD_WAKEUP        0x0033u
/* RREG: 101a aaaa annn nnnn. n = number of registers minus one.
 * With n = 0 the response word of the NEXT frame is the register value
 * (section 8.5.1.10.7.1). */
#define ADS_CMD_RREG(addr)    ((uint16_t)(0xA000u | (((addr) & 0x3Fu) << 7)))
/* WREG: 011a aaaa annn nnnn, register data in the following word(s).
 * Response in the next frame: 010a aaaa ammm mmmm, m = registers written
 * minus one (section 8.5.1.10.8). */
#define ADS_CMD_WREG(addr)    ((uint16_t)(0x6000u | (((addr) & 0x3Fu) << 7)))
#define ADS_RSP_WREG(addr)    ((uint16_t)(0x4000u | (((addr) & 0x3Fu) << 7)))

/* ---- Register addresses (Table 8-12) ------------------------------------- */
#define ADS_REG_ID            0x00u
#define ADS_REG_STATUS        0x01u
#define ADS_REG_MODE          0x02u
#define ADS_REG_CLOCK         0x03u
#define ADS_REG_GAIN1         0x04u
#define ADS_REG_GAIN2         0x05u
#define ADS_REG_CFG           0x06u
#define ADS_REG_THRSHLD_MSB   0x07u
#define ADS_REG_THRSHLD_LSB   0x08u

/* ---- ID register (section 8.6.1): reset = 28xxh ---------------------------
 * Bits 15:12 always read 0010b. Bits 11:8 = channel count = 1000b.
 * Bits 7:0 are reserved and can change. */
#define ADS_ID_MASK           0xFF00u
#define ADS_ID_EXPECTED       0x2800u

/* ---- STATUS register (section 8.6.2): reset = 0500h ----------------------- */
#define ADS_STATUS_LOCK       0x8000u
#define ADS_STATUS_F_RESYNC   0x4000u
#define ADS_STATUS_REG_MAP    0x2000u
#define ADS_STATUS_CRC_ERR    0x1000u
#define ADS_STATUS_CRC_TYPE   0x0800u
#define ADS_STATUS_RESET      0x0400u   /* 1 = a reset happened             */
#define ADS_STATUS_WLEN_MASK  0x0300u
#define ADS_STATUS_WLEN_24    0x0100u
#define ADS_STATUS_DRDY_MASK  0x00FFu

/* ---- MODE register (section 8.6.3): reset = 0510h -------------------------
 * 13 REG_CRC_EN, 12 RX_CRC_EN, 11 CRC_TYPE (0 = CCITT), 10 RESET,
 * 9:8 WLENGTH (01b = 24 bit), 4 TIMEOUT, 3:2 DRDY_SEL, 1 DRDY_HiZ, 0 DRDY_FMT.
 *
 * Value used by SG4 = 0110h:
 *   RESET   = 0  clears the reset flag, so a later reset shows in STATUS
 *   WLENGTH = 01 24-bit words
 *   TIMEOUT = 1  SPI timeout on (default)
 *   CRC_TYPE = 0 CCITT, input CRC off, register map CRC off
 *   DRDY_SEL = 00, DRDY_HiZ = 0 push-pull,
 *   DRDY_FMT = 0 DRDY stays low until the data is read              */
#define ADS_MODE_RESET_VALUE  0x0510u
#define ADS_MODE_SG4          0x0110u

/* ---- CLOCK register (section 8.6.4): reset = FF0Eh ------------------------
 * 15:8 CH7_EN..CH0_EN, 7 XTAL_DIS, 6 EXTREF_EN, 5 reserved (write 0),
 * 4:2 OSR[2:0], 1:0 PWR (10b = high resolution). */
#define ADS_CLOCK_CH_EN(mask) ((uint16_t)(((mask) & 0xFFu) << 8))
#define ADS_CLOCK_XTAL_DIS    0x0080u   /* 1 = crystal oscillator off; SG4
                                           feeds a clock into CLKIN (8.3.5) */
#define ADS_CLOCK_OSR(code)   ((uint16_t)(((code) & 0x7u) << 2))
#define ADS_CLOCK_PWR_HR      0x0002u   /* high-resolution mode             */

/* OSR[2:0] codes (Table 8-17 with Table 8-2 and Table 8-3).
 * NOTE: Table 8-17 prints "111b = 16256". Table 8-2, Table 8-3, Table 8-5
 * and the noise tables all say 16384 (sinc3 at 1024 followed by sinc1 at 16).
 * SG4 uses 16384 and also reports the measured rate so this can be checked
 * on real hardware. */
#define ADS_OSR_CODE_128      0u
#define ADS_OSR_CODE_256      1u
#define ADS_OSR_CODE_512      2u
#define ADS_OSR_CODE_1024     3u   /* reset default */
#define ADS_OSR_CODE_2048     4u
#define ADS_OSR_CODE_4096     5u
#define ADS_OSR_CODE_8192     6u
#define ADS_OSR_CODE_16384    7u

/* ---- GAIN1 (04h) and GAIN2 (05h) registers (sections 8.6.5, 8.6.6) --------
 * Three bits per channel at bit 0, 4, 8, 12. GAIN1 holds CH0..CH3,
 * GAIN2 holds CH4..CH7. Code n means gain 2^n: 000b = 1 ... 111b = 128. */
#define ADS_GAIN_CODE_1       0u
#define ADS_GAIN_CODE_8       3u
#define ADS_GAIN_CODE_16      4u
#define ADS_GAIN_CODE_32      5u
#define ADS_GAIN_CODE_64      6u
#define ADS_GAIN_CODE_128     7u

/* ---- CFG register (section 8.6.7): reset = 0600h. Global chop off,
 * current detect off. SG4 leaves it at the reset value. */
#define ADS_CFG_RESET_VALUE   0x0600u

/* ---- THRSHLD_LSB (section 8.6.9): reset = 0000h. DCBLOCK[3:0] = 0 keeps the
 * DC block filter off. Strain is a DC quantity, so it must stay off. */
#define ADS_THRSHLD_LSB_RESET_VALUE 0x0000u

/* ---- Conversion data (section 8.5.1.9, Equation 10) -----------------------
 * 24-bit two's complement. 1 LSB = (2.4 V / gain) / 2^24 = FSR / 2^23,
 * FSR = 1.2 V / gain with the internal reference (Equation 3). */
#define ADS_VREF_MICROVOLT    1200000
#define ADS_CODE_MAX          0x7FFFFF
#define ADS_CODE_MIN          (-0x800000)

/* ---- Timing (section 6.6 and 6.7) ----------------------------------------
 * tw(RSL)  SYNC/RESET low for a reset: min 2048 tCLKIN
 * tREGACQ  register default acquisition time after reset: 5 us
 * tPOR     power-on reset time: 250 us (typ)
 * tc(SC)   SCLK period: min 40 ns at DVDD 2.7 V to 3.6 V
 * td(CSSC) CS falling to first SCLK rising: min 16 ns
 * td(SCCS) last SCLK falling to CS rising: min 10 ns
 * tw(CSH)  CS high: min 15 ns                                            */
#define ADS_T_RSL_CLKIN_PERIODS   2048u
/* tw(SYL)  SYNC/RESET low for a resynchronization: 1 to 2047 tCLKIN       */
#define ADS_T_REGACQ_US           5u
#define ADS_T_POR_US              250u

/* Filter settling after a gain or OSR change (Table 8-3): at most
 * 33368 tCLKIN at OSR 16384, which is 1.02 sample periods. For OSR up to
 * 1024 the sinc3 filter needs three conversions (section 8.4.2). */
#define ADS_SETTLE_SAMPLES        4u

#endif /* ADS131M08_H */
