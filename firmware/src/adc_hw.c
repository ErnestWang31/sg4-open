/*
 * ADS131M08 hardware driver for SG4.
 *
 * Data path while capturing:
 *   DRDY falling edge -> GPIO interrupt: pull CS low, start two DMA channels
 *                        (30 bytes out, 30 bytes in). A few microseconds.
 *   last byte received -> DMA interrupt: CS high, publish the frame in the
 *                        ring buffer, run the excitation monitor.
 * The CRC check and all USB work happen later in the main loop.
 *
 * Datasheet references are to TI SBAS950B (ADS131M08).
 */
#include "adc_hw.h"

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/spi.h"
#include "hardware/sync.h"
#include "hardware/timer.h"
#include "pico/time.h"

#include "sg4_logic.h"
#include "sg4_pins.h"

#define ADC_SPI             spi0
/* SCLK = clk_sys / 16 = 8.1875 MHz: an integer divide of the same clock that
 * makes CLKIN, so SCLK is synchronous with the modulator clock (section
 * 8.3.5). Period 122 ns; the minimum is 40 ns (section 6.6, tc(SC)).
 * One 240-bit frame takes 29.3 us; the shortest sample period is 125 us. */
#define ADC_SPI_BAUD        (SG4_SYS_CLK_HZ / 16u)

/* Ring buffer: 1024 frames = 128 ms at 8 kSPS. Power of two. */
#define RING_SIZE           1024u
#define RING_MASK           (RING_SIZE - 1u)

/* Interrupt priority above the default (0x80) so that the USB interrupt
 * cannot delay a sample read. Lower number = higher priority. */
#define ADC_IRQ_PRIORITY    0x40

/* Byte offset of the CH4 (monitor) word in a frame: word 0 is the response. */
#define MON_OFFSET          ((1 + SG4_MON_CH) * ADS_WORD_BYTES)

static adc_raw_t ring[RING_SIZE];
static volatile uint32_t ring_head;      /* written by the DMA interrupt */
static volatile uint32_t ring_tail;      /* written by the main loop     */
static adc_raw_t scratch;                /* target when the ring is full */

static uint8_t tx_null[ADS_FRAME_BYTES]; /* NULL command frame: all zero */
static uint dma_tx, dma_rx;

static volatile bool     busy;           /* a frame transfer is running  */
static volatile bool     store_frame;    /* current frame goes to the ring */
static adc_raw_t *volatile target;       /* where the current frame goes */
static volatile bool     capturing;
static volatile bool     resync_request;
static volatile bool     first_edge;     /* no gap check on the first edge */

static volatile uint32_t seq_next;
static volatile uint32_t cnt_edges, cnt_missed, cnt_overrun;
static volatile uint32_t last_edge_us;
static uint32_t period_q8;               /* sample period in 1/256 us    */

static volatile bool     mon_armed, mon_tripped;
static volatile int32_t  mon_code;
static volatile int32_t  mon_thresh = SG4_EXC_FAULT_LOW_CODE;
static uint32_t          mon_limit;      /* samples below limit to trip  */
static sg4_excmon_t      mon_state;

static inline void cs_low(void)  { gpio_put(PIN_ADC_CS, 0); }
static inline void cs_high(void) { gpio_put(PIN_ADC_CS, 1); }

/* ---- Interrupt handlers ---------------------------------------------------- */

/* DRDY falling edge: a new sample set is ready (section 8.5.1.5). */
static void __not_in_flash_func(drdy_irq_handler)(void)
{
    if (!(gpio_get_irq_event_mask(PIN_ADC_DRDY) & GPIO_IRQ_EDGE_FALL)) {
        return;
    }
    gpio_acknowledge_irq(PIN_ADC_DRDY, GPIO_IRQ_EDGE_FALL);

    uint32_t now = time_us_32();
    uint32_t dt = now - last_edge_us;
    last_edge_us = now;
    cnt_edges++;

    /* More than 1.5 periods since the last edge: edges were lost. Count the
     * sample sets we did not get, and keep the sequence number in step with
     * time. */
    uint32_t dt_q8 = (dt > 0x00FFFFFFu) ? 0xFFFFFF00u : (dt << 8);
    uint32_t lost = 0;
    if (first_edge) {
        /* First edge after a (re)start: the filter restart makes this
         * interval longer than one period. The pause itself was already
         * added to the sequence number in adc_hw_capture_start. */
        first_edge = false;
    } else {
        while (dt_q8 > period_q8 + period_q8 / 2u && lost < 4096u) {
            dt_q8 -= period_q8;
            lost++;
        }
    }
    if (lost) {
        cnt_missed += lost;
        seq_next += lost;
        resync_request = true;
    }

    uint32_t seq = seq_next++;

    if (busy) {
        /* The previous frame is still on the bus. This sample set is lost. */
        cnt_missed++;
        resync_request = true;
        return;
    }

    uint32_t head = ring_head;
    if (((head + 1u) & RING_MASK) == ring_tail) {
        /* Ring full: the main loop or USB is too slow. Still read the frame,
         * so that DRDY keeps its normal behavior, but drop it and count it. */
        cnt_overrun++;
        store_frame = false;
        target = &scratch;
    } else {
        store_frame = true;
        target = &ring[head];
    }
    target->seq = seq;
    busy = true;

    /* CS low, then clock out one full ten-word frame (section 8.5.1.7).
     * td(CSSC) >= 16 ns is met: the first SCLK edge comes at least half an
     * SCLK period (61 ns) after the first byte is written. */
    cs_low();
    dma_channel_set_read_addr(dma_tx, tx_null, false);
    dma_channel_set_trans_count(dma_tx, ADS_FRAME_BYTES, false);
    dma_channel_set_write_addr(dma_rx, target->raw, false);
    dma_channel_set_trans_count(dma_rx, ADS_FRAME_BYTES, false);
    dma_start_channel_mask((1u << dma_tx) | (1u << dma_rx));
}

/* All 30 bytes are received: end of frame. */
static void __not_in_flash_func(dma_irq_handler)(void)
{
    if (!dma_channel_get_irq0_status(dma_rx)) {
        return;
    }
    dma_channel_acknowledge_irq0(dma_rx);
    /* td(SCCS) >= 10 ns is met by the interrupt latency. */
    cs_high();

    adc_raw_t *t = target;
    int32_t code = ads_code_from_bytes(&t->raw[MON_OFFSET]);
    mon_code = code;
    if (mon_armed && sg4_excmon_step_thresh(&mon_state, code, mon_thresh, mon_limit)) {
        /* Excitation below active fault threshold (0.95 V / 2.0 V) for 100 ms: short circuit. Switch off. */
        gpio_put(PIN_EXC_EN, 0);
        mon_armed = false;
        mon_tripped = true;
    }

    if (store_frame) {
        ring_head = (ring_head + 1u) & RING_MASK;
    }
    busy = false;
}

/* ---- Blocking transfers (capture stopped) ---------------------------------- */

static void transfer_frame(const uint8_t *tx, uint8_t *rx)
{
    cs_low();
    spi_write_read_blocking(ADC_SPI, tx, rx, ADS_FRAME_BYTES);
    cs_high();
    /* tw(CSH) >= 15 ns between frames: the function call overhead is far
     * longer, the delay only makes it obvious. */
    busy_wait_us_32(2);
}

/* Send one command frame. Returns the response word of THIS frame, which
 * answers the command of the frame before (section 8.5.1.7). */
static uint16_t command_frame(uint16_t command, uint16_t data)
{
    uint8_t tx[ADS_FRAME_BYTES], rx[ADS_FRAME_BYTES];
    ads_build_frame(tx, command, data);
    transfer_frame(tx, rx);
    return (uint16_t)(((uint16_t)rx[0] << 8) | rx[1]);
}

uint16_t adc_hw_read_register(uint8_t addr)
{
    /* RREG of one register: the value is the response word of the next
     * frame (section 8.5.1.10.7.1). */
    (void)command_frame(ADS_CMD_RREG(addr), 0);
    return command_frame(ADS_CMD_NULL, 0);
}

bool adc_hw_write_verify(uint8_t addr, uint16_t value)
{
    /* Frame 1: WREG with one data word (section 8.5.1.10.8).
     * Frame 2: RREG. Its response word is the WREG acknowledgment
     *          010a aaaa a000 0000 (one register written).
     * Frame 3: NULL. Its response word is the register content. */
    (void)command_frame(ADS_CMD_WREG(addr), value);
    uint16_t ack = command_frame(ADS_CMD_RREG(addr), 0);
    uint16_t readback = command_frame(ADS_CMD_NULL, 0);
    return ack == ADS_RSP_WREG(addr) && readback == value;
}

/* ---- Setup ------------------------------------------------------------------ */

void adc_hw_setup(void)
{
    /* SYNC/RESET: low now (the pad pull-down already held it low). */
    gpio_init(PIN_ADC_RST);
    gpio_put(PIN_ADC_RST, 0);
    gpio_set_dir(PIN_ADC_RST, GPIO_OUT);

    gpio_init(PIN_ADC_CS);
    gpio_put(PIN_ADC_CS, 1);
    gpio_set_dir(PIN_ADC_CS, GPIO_OUT);

    gpio_init(PIN_ADC_DRDY);
    gpio_set_dir(PIN_ADC_DRDY, GPIO_IN);
    gpio_disable_pulls(PIN_ADC_DRDY);       /* push-pull output (DRDY_HiZ = 0) */

    /* SPI0, mode 1: CPOL = 0, CPHA = 1 (section 8.5.1). The PL022 sends
     * 4 to 16 bits per frame, so each 24-bit word is sent as three bytes
     * while CS (a plain GPIO) stays low for the whole frame. */
    spi_init(ADC_SPI, ADC_SPI_BAUD);
    spi_set_format(ADC_SPI, 8, SPI_CPOL_0, SPI_CPHA_1, SPI_MSB_FIRST);
    gpio_set_function(PIN_ADC_SCLK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_ADC_DIN, GPIO_FUNC_SPI);
    gpio_set_function(PIN_ADC_DOUT, GPIO_FUNC_SPI);
    gpio_pull_down(PIN_ADC_DOUT);           /* DOUT is Hi-Z while CS is high */

    /* DMA: one channel feeds the SPI transmitter, one drains the receiver. */
    dma_tx = (uint)dma_claim_unused_channel(true);
    dma_rx = (uint)dma_claim_unused_channel(true);

    dma_channel_config c = dma_channel_get_default_config(dma_tx);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_8);
    channel_config_set_read_increment(&c, true);
    channel_config_set_write_increment(&c, false);
    channel_config_set_dreq(&c, spi_get_dreq(ADC_SPI, true));
    dma_channel_configure(dma_tx, &c, &spi_get_hw(ADC_SPI)->dr, tx_null,
                          ADS_FRAME_BYTES, false);

    c = dma_channel_get_default_config(dma_rx);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_8);
    channel_config_set_read_increment(&c, false);
    channel_config_set_write_increment(&c, true);
    channel_config_set_dreq(&c, spi_get_dreq(ADC_SPI, false));
    dma_channel_configure(dma_rx, &c, scratch.raw, &spi_get_hw(ADC_SPI)->dr,
                          ADS_FRAME_BYTES, false);

    dma_channel_set_irq0_enabled(dma_rx, true);
    irq_set_exclusive_handler(DMA_IRQ_0, dma_irq_handler);
    irq_set_priority(DMA_IRQ_0, ADC_IRQ_PRIORITY);
    irq_set_enabled(DMA_IRQ_0, true);

    gpio_add_raw_irq_handler(PIN_ADC_DRDY, drdy_irq_handler);
    irq_set_priority(IO_IRQ_BANK0, ADC_IRQ_PRIORITY);
    irq_set_enabled(IO_IRQ_BANK0, true);
}

adc_hw_result_t adc_hw_reset_and_identify(uint16_t *id_out)
{
    adc_hw_capture_stop();

    /* Reset pin low, then start the master clock: clk_sys / 16 = 8.1875 MHz
     * on GPIO21 (GPOUT0). An even integer divide gives 50 % duty cycle. */
    gpio_put(PIN_ADC_RST, 0);
    clock_gpio_init(PIN_ADC_CLK, CLOCKS_CLK_GPOUT0_CTRL_AUXSRC_VALUE_CLK_SYS,
                    SG4_ADC_CLK_DIV);

    /* tw(RSL): SYNC/RESET must be low for at least 2048 tCLKIN = 250 us
     * WITH the clock running (section 6.6). tPOR is 250 us (section 6.7).
     * 5 ms covers both with a wide margin. */
    sleep_ms(5);
    gpio_put(PIN_ADC_RST, 1);
    /* tREGACQ: wait at least 5 us after SYNC/RESET goes high before the
     * first command (sections 6.7 and 8.4.1.2). */
    sleep_ms(1);

    /* After reset the converter runs at OSR 1024 (4 kSPS) and DRDY falls
     * every 250 us. No falling edge within 20 ms means no clock or no chip. */
    gpio_acknowledge_irq(PIN_ADC_DRDY, GPIO_IRQ_EDGE_FALL);
    absolute_time_t deadline = make_timeout_time_ms(20);
    bool seen = false;
    bool was_high = gpio_get(PIN_ADC_DRDY);
    while (!time_reached(deadline)) {
        bool level = gpio_get(PIN_ADC_DRDY);
        if (was_high && !level) {
            seen = true;
            break;
        }
        was_high = level;
        /* Reading a frame releases DRDY (DRDY_FMT = 0, section 8.5.1.5). */
        if (!level) {
            (void)command_frame(ADS_CMD_NULL, 0);
        }
    }
    if (!seen) {
        *id_out = 0;
        return ADC_HW_NO_DRDY;
    }

    /* ID register (section 8.6.1): 28xxh for the 8-channel device. */
    uint16_t id = adc_hw_read_register(ADS_REG_ID);
    *id_out = id;
    if ((id & ADS_ID_MASK) != ADS_ID_EXPECTED) {
        return ADC_HW_BAD_ID;
    }
    return ADC_HW_OK;
}

/* ---- Capture ---------------------------------------------------------------- */

void adc_hw_capture_start(uint8_t osr_code)
{
    adc_hw_capture_stop();

    uint32_t osr = sg4_osr_from_code(osr_code);
    /* period in 1/256 us = OSR x 256e6 / fMOD */
    period_q8 = (uint32_t)(((uint64_t)osr * 256000000u) / SG4_ADC_FMOD_HZ);
    mon_limit = sg4_exc_fault_samples(osr_code);

    /* The converter kept running while we were not reading, so its
     * two-deep data FIFO is full and DRDY would not behave as usual.
     * Section 8.5.1.9.1 gives two cures. Both are used:
     *
     * 1. Strobe SYNC/RESET to restart the conversions and clear the FIFOs
     *    (Figure 8-20). The pulse must be longer than one CLKIN period
     *    (122 ns) and shorter than tw(RSL) = 2048 CLKIN periods (250 us),
     *    or it would reset the device (section 8.5.2, tw(SYL) in section
     *    6.6). 10 us = 82 CLKIN periods. Interrupts are off so that nothing
     *    can stretch the pulse. */
    uint32_t save = save_and_disable_interrupts();
    gpio_put(PIN_ADC_RST, 0);
    busy_wait_us_32(10);
    gpio_put(PIN_ADC_RST, 1);
    restore_interrupts(save);

    /* 2. Read two frames in quick succession (Figure 8-21). This takes
     *    about 65 us, less than the shortest sample period (125 us), so it
     *    is over before the first new sample set is ready. */
    uint8_t rx[ADS_FRAME_BYTES];
    transfer_frame(tx_null, rx);
    transfer_frame(tx_null, rx);

    /* Keep the sequence number in step with time over the pause. */
    uint32_t now = time_us_32();
    if (cnt_edges != 0 && period_q8 != 0) {
        uint32_t dt = now - last_edge_us;
        if (dt > 0x00FFFFFFu) {
            dt = 0x00FFFFFFu;
        }
        seq_next += (dt << 8) / period_q8;
    }
    last_edge_us = now;

    resync_request = false;
    busy = false;
    first_edge = true;
    gpio_acknowledge_irq(PIN_ADC_DRDY, GPIO_IRQ_EDGE_FALL);
    capturing = true;
    gpio_set_irq_enabled(PIN_ADC_DRDY, GPIO_IRQ_EDGE_FALL, true);
}

void adc_hw_capture_stop(void)
{
    gpio_set_irq_enabled(PIN_ADC_DRDY, GPIO_IRQ_EDGE_FALL, false);
    capturing = false;
    /* Let a running frame finish (29 us). */
    absolute_time_t deadline = make_timeout_time_ms(2);
    while (busy && !time_reached(deadline)) {
        tight_loop_contents();
    }
    if (busy) {
        /* Should never happen. Put the bus back into a known state. */
        dma_channel_abort(dma_tx);
        dma_channel_abort(dma_rx);
        dma_channel_acknowledge_irq0(dma_rx);
        cs_high();
        busy = false;
    }
}

void adc_hw_flush(void)
{
    ring_tail = ring_head;
}

bool adc_hw_pop(adc_raw_t *out)
{
    uint32_t tail = ring_tail;
    if (tail == ring_head) {
        return false;
    }
    *out = ring[tail];
    ring_tail = (tail + 1u) & RING_MASK;
    return true;
}

bool adc_hw_take_resync_request(void)
{
    if (!resync_request) {
        return false;
    }
    resync_request = false;
    return true;
}

void adc_hw_get_counters(adc_hw_counters_t *out)
{
    uint32_t save = save_and_disable_interrupts();
    out->edges = cnt_edges;
    out->last_edge_us = last_edge_us;
    out->seq = seq_next;
    out->missed = cnt_missed;
    out->overrun = cnt_overrun;
    restore_interrupts(save);
}

void adc_hw_clear_error_counters(void)
{
    uint32_t save = save_and_disable_interrupts();
    cnt_missed = 0;
    cnt_overrun = 0;
    restore_interrupts(save);
}

/* ---- Excitation -------------------------------------------------------------- */

void adc_hw_set_exc_sel(bool high_voltage)
{
    uint32_t save = save_and_disable_interrupts();
    gpio_put(PIN_EXC_SEL, high_voltage);
    mon_thresh = sg4_exc_fault_code(high_voltage);
    sg4_excmon_reset(&mon_state);
    restore_interrupts(save);
}

void adc_hw_excitation(bool on)
{
    uint32_t save = save_and_disable_interrupts();
    if (on) {
        sg4_excmon_reset(&mon_state);
        mon_tripped = false;
        gpio_put(PIN_EXC_EN, 1);
        mon_armed = true;
    } else {
        mon_armed = false;
        gpio_put(PIN_EXC_EN, 0);
    }
    restore_interrupts(save);
}

bool adc_hw_take_excitation_trip(void)
{
    if (!mon_tripped) {
        return false;
    }
    mon_tripped = false;
    return true;
}

int32_t adc_hw_monitor_code(void)
{
    return mon_code;
}
