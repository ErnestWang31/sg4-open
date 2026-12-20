/*
 * Board header for SG4, the 4-channel USB strain gauge interface.
 * RP2040 + ADS131M08. Pin map: docs/firmware-interface.md (frozen).
 *
 * Select it with  -DPICO_BOARD=sg4 -DPICO_BOARD_HEADER_DIRS=<this folder>
 * (the CMakeLists.txt of this project does that already).
 */
// pico_cmake_set PICO_PLATFORM=rp2040

#ifndef _BOARDS_SG4_H
#define _BOARDS_SG4_H

// For board detection
#define SG4_BOARD 1

// --- Crystal ---------------------------------------------------------------
// 12 MHz ABM8-272-T3, the same crystal as the Raspberry Pi Pico, so the
// SDK default XOSC start-up delay is kept.
#ifndef XOSC_HZ
#define XOSC_HZ 12000000u
#endif

// --- System clock: 131 MHz ---------------------------------------------------
// docs/firmware-interface.md "Converter clock":
//   12 MHz / REFDIV 1 * FBDIV 131 = VCO 1572 MHz, / 6 / 2 = 131 MHz.
// VCO range allowed by the RP2040 is 750 to 1600 MHz (RP2040 datasheet,
// section 2.18.2 "Calculating PLL parameters").
// 131 MHz / 16 = 8.1875 MHz is the ADS131M08 master clock on GPIO21.
#define SYS_CLK_HZ            131000000u
#define PLL_SYS_VCO_FREQ_HZ   1572000000u
#define PLL_SYS_POSTDIV1      6
#define PLL_SYS_POSTDIV2      2

// --- Flash -------------------------------------------------------------------
// GD25Q16ESIGR, 16 Mbit = 2 MB. It uses the same second stage boot loader
// as the W25Q080 on the Pico.
#define PICO_BOOT_STAGE2_CHOOSE_W25Q080 1
#ifndef PICO_FLASH_SPI_CLKDIV
#define PICO_FLASH_SPI_CLKDIV 2
#endif
#ifndef PICO_FLASH_SIZE_BYTES
#define PICO_FLASH_SIZE_BYTES (2 * 1024 * 1024)
#endif

// All RP2040 silicon sold today is B2. No B0 workarounds needed.
#ifndef PICO_RP2040_B0_SUPPORTED
#define PICO_RP2040_B0_SUPPORTED 0
#endif

// No default UART, I2C or LED pins on purpose: the firmware names every
// pin itself in src/sg4_pins.h.

#endif
