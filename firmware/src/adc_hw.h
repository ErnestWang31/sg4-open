/*
 * ADS131M08 hardware driver for SG4: clock output, reset, SPI0, DMA and the
 * DRDY interrupt. RP2040 only.
 */
#ifndef ADC_HW_H
#define ADC_HW_H

#include <stdbool.h>
#include <stdint.h>

#include "ads131m08.h"

/* One raw converter frame with its sequence number. */
typedef struct {
    uint32_t seq;
    uint8_t  raw[ADS_FRAME_BYTES];
    uint8_t  pad[2];
} adc_raw_t;

typedef enum {
    ADC_HW_OK = 0,
    ADC_HW_NO_DRDY,     /* DRDY never toggled after reset: no clock or no chip */
    ADC_HW_BAD_ID,      /* ID register is not 28xxh                            */
    ADC_HW_VERIFY       /* a register did not read back as written             */
} adc_hw_result_t;

typedef struct {
    uint32_t edges;         /* DRDY falling edges seen                         */
    uint32_t last_edge_us;  /* time of the last edge, microseconds             */
    uint32_t seq;           /* next sequence number                            */
    uint32_t missed;        /* sample sets the converter made but we never read */
    uint32_t overrun;       /* sample sets dropped because the ring was full   */
} adc_hw_counters_t;

/* Set up the pins, SPI0, DMA and interrupts. Call once. */
void adc_hw_setup(void);

/* Start the clock on GPIO21, reset the converter, check DRDY and the ID.
 * Capture is stopped afterwards. */
adc_hw_result_t adc_hw_reset_and_identify(uint16_t *id_out);

/* Register access. Only call while capture is stopped. */
uint16_t adc_hw_read_register(uint8_t addr);
bool     adc_hw_write_verify(uint8_t addr, uint16_t value);

/* Start or stop reading one frame per DRDY falling edge. */
void adc_hw_capture_start(uint8_t osr_code);
void adc_hw_capture_stop(void);
/* Empty the ring buffer (capture must be stopped). */
void adc_hw_flush(void);
/* Take the oldest frame out of the ring buffer. False if it is empty. */
bool adc_hw_pop(adc_raw_t *out);
/* True once after a sample set was missed. The caller then restarts capture
 * to empty the converter FIFO (datasheet section 8.5.1.9.1). */
bool adc_hw_take_resync_request(void);

void adc_hw_get_counters(adc_hw_counters_t *out);
void adc_hw_clear_error_counters(void);

/* Excitation monitor. It runs inside the interrupt so that the protection
 * does not depend on the main loop or on USB. */
void    adc_hw_excitation(bool on);      /* drives EXC_EN, arms the monitor  */
void    adc_hw_set_exc_sel(bool high_voltage); /* drives EXC_SEL & threshold */
bool    adc_hw_take_excitation_trip(void); /* true once after a fault trip   */
int32_t adc_hw_monitor_code(void);       /* latest CH4 code                  */

#endif
