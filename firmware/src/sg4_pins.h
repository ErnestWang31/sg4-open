/* SG4 Rev E pin map. Source: docs/firmware-interface.md, "RP2040 pin map". */
#ifndef SG4_PINS_H
#define SG4_PINS_H

/* Rev E expansion, Qwiic I2C0, MicroSD SPI1, and selectable excitation */
#define PIN_EXP_0      0   /* io : trigger/sync/encoder header (UART0 TX/PWM0 A/PIO) */
#define PIN_EXP_1      1   /* io : trigger/sync/encoder header (UART0 RX/PWM0 B/PIO) */
#define PIN_EXP_2      2   /* io : trigger/sync/encoder header (I2C1 SDA/PWM1 A/PIO) */
#define PIN_EXP_3      3   /* io : trigger/sync/encoder header (I2C1 SCL/PWM1 B/PIO) */
#define PIN_QWIIC_SDA  4   /* io : I2C0 SDA, Qwiic header                            */
#define PIN_QWIIC_SCL  5   /* io : I2C0 SCL, Qwiic header                            */
#define PIN_EXP_6      6   /* io : trigger/sync/encoder header (I2C1 SDA/PWM3 A/PIO) */
#define PIN_EXP_7      7   /* io : trigger/sync/encoder header (I2C1 SCL/PWM3 B/PIO) */
#define PIN_EXP_8      8   /* io : trigger/sync/encoder header (UART1 TX/PWM4 A/PIO) */
#define PIN_EXP_9      9   /* io : trigger/sync/encoder header (UART1 RX/PWM4 B/PIO) */
#define PIN_SD_SCK     10  /* out: SPI1 SCK, MicroSD slot                            */
#define PIN_SD_MOSI    11  /* out: SPI1 TX, MicroSD slot                             */
#define PIN_SD_MISO    12  /* in : SPI1 RX, MicroSD slot                             */
#define PIN_SD_CS      13  /* out: MicroSD chip select, active low, plain GPIO       */
#define PIN_SD_CD      14  /* in : MicroSD card detect, active low on insert         */
#define PIN_EXC_SEL    15  /* out: excitation voltage, 0 = 1.204 V, 1 = 2.528 V      */

/* Converter, excitation, shunt, status LED, and bridge completion (Rev D+) */
#define PIN_ADC_DOUT   16  /* in : SPI0 RX, converter data out                       */
#define PIN_ADC_CS     17  /* out: chip select, active low, plain GPIO               */
#define PIN_ADC_SCLK   18  /* out: SPI0 SCK, SPI mode 1                              */
#define PIN_ADC_DIN    19  /* out: SPI0 TX, converter data in                        */
#define PIN_ADC_DRDY   20  /* in : data ready, active low                            */
#define PIN_ADC_CLK    21  /* out: master clock, clock output GPOUT0                 */
#define PIN_ADC_RST    22  /* out: SYNC/RESET, active low                            */
#define PIN_EXC_EN     23  /* out: high = bridge excitation on                       */
#define PIN_SHUNT_EN   24  /* out: high = 100 kohm shunt S+ to EX-, all ch           */
#define PIN_LED        25  /* out: status LED, active high                           */
#define PIN_HB_EN1     26  /* out: high = CH1 S- to half-bridge midpoint             */
#define PIN_HB_EN2     27
#define PIN_HB_EN3     28
#define PIN_HB_EN4     29

#endif
