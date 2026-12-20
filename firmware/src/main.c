/*
 * SG4 firmware: 4-channel USB strain gauge interface, RP2040 + ADS131M08.
 *
 * Contract: docs/firmware-interface.md (pin map, clock plan, required
 * behavior, wire protocol).
 *
 * Main loop:
 *   - run the USB stack,
 *   - read command lines from the host and execute them,
 *   - take converter frames from the ring buffer, check the CRC, and send
 *     them to the host while streaming,
 *   - watch for faults, drive the LED.
 * The converter is read in interrupts (adc_hw.c). Capture runs all the time,
 * also when not streaming, so the excitation monitor always works.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "pico/bootrom.h"
#include "pico/stdlib.h"
#include "tusb.h"

#include "adc_hw.h"
#include "sg4_logic.h"
#include "sg4_pins.h"

/* The board header must give the 131 MHz clock plan. */
#if SYS_CLK_HZ != SG4_SYS_CLK_HZ
#error "System clock must be 131 MHz. Build with PICO_BOARD=sg4."
#endif

#define ADC_SILENT_MS       200u    /* no DRDY for this long = converter fault */
#define FRAMES_PER_PASS     64u     /* frames handled per main loop pass       */
#define LINE_MAX            64u

static const uint8_t hb_pins[SG4_NUM_STRAIN] = {
    PIN_HB_EN1, PIN_HB_EN2, PIN_HB_EN3, PIN_HB_EN4
};

/* ---- State ------------------------------------------------------------------ */

static struct {
    /* settings */
    uint8_t  osr_code;
    uint8_t  gain_code[SG4_NUM_STRAIN];
    uint8_t  bridge[SG4_NUM_STRAIN];
    bool     streaming;
    bool     exc_on;
    bool     exc_sel;           /* 0 = 1.204 V low-power, 1 = 2.528 V normal  */
    bool     aux_en;            /* 0 = CH0..CH4, 1 = CH0..CH7 enabled         */
    int32_t  last_aux[3];       /* latest settled CH5..CH7 raw 24-bit codes   */
    bool     shunt_on;
    /* converter */
    uint16_t adc_id;
    const char *adc_state;      /* "ok" or the reason of the fault            */
    bool     adc_fault;
    bool     exc_fault;
    /* counters */
    uint32_t crc_errors;        /* frames with a wrong CRC (dropped)          */
    uint32_t adc_resets;        /* unexpected converter resets                */
    uint32_t text_dropped;      /* text packets that did not fit into USB     */
    uint32_t data_dropped;      /* sample sets that did not fit into USB      */
    /* stream */
    uint32_t discard;           /* unsettled frames to skip                   */
    bool     restart_flag;      /* next data packet carries SG4_FLAG_RESTART  */
    /* measured sample rate */
    uint32_t meas_edge0, meas_t0, meas_missed0;
    uint32_t meas_mhz;
    /* watchdog */
    uint32_t wd_edges;
    absolute_time_t wd_deadline;
    /* USB link */
    bool     was_mounted, was_dtr;
} st;

/* Data packet under construction. */
static int32_t  blk[SG4_DATA_MAX_SAMPLES][SG4_NUM_CH];
static uint8_t  blk_n;
static uint32_t blk_seq;
static uint8_t  blk_flags;

static uint8_t  pkt[SG4_DATA_MAX_PACKET > (SG4_TEXT_MAX + SG4_PKT_OVERHEAD)
                    ? SG4_DATA_MAX_PACKET : (SG4_TEXT_MAX + SG4_PKT_OVERHEAD)];

/* ---- USB output ---------------------------------------------------------------- */

/* Send a text packet. Waits up to 20 ms for room in the USB buffer. */
static void send_text(const char *fmt, ...)
{
    char text[SG4_TEXT_MAX + 1];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);

    size_t len = sg4_encode_text(pkt, sizeof pkt, text);
    absolute_time_t deadline = make_timeout_time_ms(20);
    while (tud_cdc_write_available() < len) {
        if (!tud_mounted() || time_reached(deadline)) {
            st.text_dropped++;
            return;
        }
        tud_task();
    }
    tud_cdc_write(pkt, (uint32_t)len);
    tud_cdc_write_flush();
}

static uint8_t current_flags(void)
{
    uint8_t f = 0;
    if (st.exc_on)    f |= SG4_FLAG_EXC_ON;
    if (st.shunt_on)  f |= SG4_FLAG_SHUNT_ON;
    if (st.exc_fault) f |= SG4_FLAG_EXC_FAULT;
    if (st.adc_fault) f |= SG4_FLAG_ADC_FAULT;
    return f;
}

/* Send the data packet under construction. process_samples makes sure that
 * the USB buffer has room before it takes frames from the ring. */
static void flush_block(void)
{
    if (blk_n == 0) {
        return;
    }
    sg4_data_header_t h = {
        .seq = blk_seq,
        .flags = blk_flags,
        .gains = sg4_pack_gains(st.gain_code),
        .osr_code = st.osr_code,
    };
    size_t len = sg4_encode_data(pkt, sizeof pkt, &h, blk, blk_n);
    if (len != 0 && tud_cdc_write_available() >= len) {
        tud_cdc_write(pkt, (uint32_t)len);
    } else {
        /* Only possible on "stop" or a settings change with a full buffer. */
        st.data_dropped += blk_n;
    }
    blk_n = 0;
}

/* ---- Outputs -------------------------------------------------------------------- */

static void set_shunt(bool on)
{
    st.shunt_on = on;
    gpio_put(PIN_SHUNT_EN, on);
}

static void set_excitation(bool on)
{
    st.exc_on = on;
    adc_hw_excitation(on);      /* drives EXC_EN and arms the monitor */
}

static void set_bridge(uint8_t ch_index, uint8_t bridge)
{
    st.bridge[ch_index] = bridge;
    gpio_put(hb_pins[ch_index], sg4_bridge_needs_completion(bridge));
}

/* Host went away, or a fault: bridge power off, shunt off, stop streaming. */
static void safe_state(void)
{
    set_excitation(false);
    set_shunt(false);
    st.streaming = false;
    blk_n = 0;
}

/* ---- Converter bring-up ------------------------------------------------------------ */

static void restart_measured_rate(void)
{
    adc_hw_counters_t c;
    adc_hw_get_counters(&c);
    st.meas_edge0 = c.edges;
    st.meas_t0 = c.last_edge_us;
    st.meas_missed0 = c.missed;
}

static void start_capture(void)
{
    adc_hw_capture_start(st.osr_code);
    st.discard = ADS_SETTLE_SAMPLES;    /* filter settling, Table 8-3 */
    st.restart_flag = true;
    adc_hw_counters_t c;
    adc_hw_get_counters(&c);
    st.wd_edges = c.edges;
    st.wd_deadline = make_timeout_time_ms(ADC_SILENT_MS);
    restart_measured_rate();
}

/* Write the SG4 configuration and read every register back. */
static bool write_configuration(void)
{
    bool ok = true;
    /* MODE = 0110h: 24-bit words, CCITT CRC, reset flag cleared (8.6.3). */
    ok = ok && adc_hw_write_verify(ADS_REG_MODE, ADS_MODE_SG4);
    /* CLOCK: CH0..CH4 (or CH0..CH7 when aux_en), XTAL off, OSR, HR (8.6.4). */
    uint8_t ch_mask = st.aux_en ? SG4_ADC_CH_EN_ALL_MASK : SG4_ADC_CH_EN_MASK;
    ok = ok && adc_hw_write_verify(ADS_REG_CLOCK, ads_clock_value_mask(st.osr_code, ch_mask));
    /* GAIN1: CH0..CH3 PGA gains (8.6.5). */
    ok = ok && adc_hw_write_verify(ADS_REG_GAIN1, ads_gain1_value(st.gain_code));
    /* GAIN2: CH4 gain 8 for the excitation monitor (8.6.6). */
    ok = ok && adc_hw_write_verify(ADS_REG_GAIN2, ads_gain2_value());
    /* CFG and THRSHLD_LSB stay at their reset values: global chop off and
     * DC block filter off (8.6.7, 8.6.9). Check that they really are. */
    ok = ok && adc_hw_read_register(ADS_REG_CFG) == ADS_CFG_RESET_VALUE;
    ok = ok && adc_hw_read_register(ADS_REG_THRSHLD_LSB) == ADS_THRSHLD_LSB_RESET_VALUE;
    return ok;
}

/* Reset the converter, check it, configure it and start capture. */
static bool adc_bring_up(void)
{
    if (clock_get_hz(clk_sys) != SG4_SYS_CLK_HZ) {
        /* Wrong clock: the converter clock would be out of specification. */
        st.adc_state = "clock";
        st.adc_fault = true;
        safe_state();
        return false;
    }
    adc_hw_result_t r = adc_hw_reset_and_identify(&st.adc_id);
    adc_hw_flush();
    if (r == ADC_HW_NO_DRDY) {
        st.adc_state = "no_drdy";
    } else if (r == ADC_HW_BAD_ID) {
        st.adc_state = "bad_id";
    } else if (!write_configuration()) {
        st.adc_state = "verify";
    } else {
        st.adc_state = "ok";
        st.adc_fault = false;
        start_capture();
        return true;
    }
    st.adc_fault = true;
    safe_state();
    return false;
}

/* Apply a new OSR or gain: stop capture, write, verify, start again. */
static bool apply_configuration(void)
{
    if (st.adc_fault) {
        return false;
    }
    flush_block();
    adc_hw_capture_stop();
    /* Frames still in the ring were taken with the old settings. Drop them.
     * The next data packet carries SG4_FLAG_RESTART to explain the gap. */
    adc_hw_flush();
    if (!write_configuration()) {
        st.adc_state = "verify";
        st.adc_fault = true;
        safe_state();
        return false;
    }
    start_capture();
    return true;
}

static void adc_fault(const char *reason)
{
    st.adc_state = reason;
    st.adc_fault = true;
    safe_state();
    send_text("ev adc_fault %s", reason);
}

/* ---- Status -------------------------------------------------------------------------- */

static void update_measured_rate(void)
{
    adc_hw_counters_t c;
    adc_hw_get_counters(&c);
    uint32_t n = c.edges - st.meas_edge0;
    uint32_t dt = c.last_edge_us - st.meas_t0;
    if (c.missed != st.meas_missed0) {
        restart_measured_rate();        /* a gap would spoil the result */
        return;
    }
    if (n >= 200u && dt > 0u) {
        /* rate in mHz = edges x 1e9 / microseconds */
        st.meas_mhz = (uint32_t)(((uint64_t)n * 1000000000u + dt / 2u) / dt);
    }
    if (dt > 10000000u) {
        restart_measured_rate();        /* use a fresh 10 s window */
    }
}

static void send_status(void)
{
    adc_hw_counters_t c;
    update_measured_rate();
    adc_hw_get_counters(&c);
    const char *fault = st.exc_fault ? "exc_short" : (st.adc_fault ? "adc" : "none");
    char aux_buf[64] = "";
    if (st.aux_en) {
        snprintf(aux_buf, sizeof aux_buf, " aux5=%ld aux6=%ld aux7=%ld",
                 (long)st.last_aux[0], (long)st.last_aux[1], (long)st.last_aux[2]);
    }
    send_text("st fw=%s adc=%s id=0x%04x run=%d exc=%d exc_sel=%d aux=%d shunt=%d fault=%s "
              "osr=%lu fmod=%lu rate_mhz=%lu meas_mhz=%lu "
              "gain=%lu,%lu,%lu,%lu bridge=%s,%s,%s,%s exc_mv=%ld "
              "seq=%lu crc=%lu missed=%lu overrun=%lu usbdrop=%lu resets=%lu txdrop=%lu%s",
              SG4_FW_VERSION, st.adc_state, st.adc_id,
              st.streaming, st.exc_on, st.exc_sel, st.aux_en, st.shunt_on, fault,
              (unsigned long)sg4_osr_from_code(st.osr_code),
              (unsigned long)SG4_ADC_FMOD_HZ,
              (unsigned long)sg4_rate_millihertz(st.osr_code),
              (unsigned long)st.meas_mhz,
              (unsigned long)sg4_gain_from_code(st.gain_code[0]),
              (unsigned long)sg4_gain_from_code(st.gain_code[1]),
              (unsigned long)sg4_gain_from_code(st.gain_code[2]),
              (unsigned long)sg4_gain_from_code(st.gain_code[3]),
              sg4_bridge_name(st.bridge[0]), sg4_bridge_name(st.bridge[1]),
              sg4_bridge_name(st.bridge[2]), sg4_bridge_name(st.bridge[3]),
              (long)sg4_exc_millivolt(adc_hw_monitor_code()),
              (unsigned long)c.seq, (unsigned long)st.crc_errors,
              (unsigned long)c.missed, (unsigned long)c.overrun,
              (unsigned long)st.data_dropped, (unsigned long)st.adc_resets, (unsigned long)st.text_dropped,
              aux_buf);
}

/* ---- Commands -------------------------------------------------------------------------- */

static void reboot_to_bootloader(void)
{
    safe_state();
    adc_hw_capture_stop();
    send_text("ok boot");
    /* Give the reply time to leave. */
    absolute_time_t deadline = make_timeout_time_ms(100);
    while (!time_reached(deadline)) {
        tud_task();
    }
    /* ROM function: restart as the RPI-RP2 USB drive. No activity LED,
     * both boot interfaces enabled. */
    reset_usb_boot(0, 0);
}

static void execute(const char *line)
{
    sg4_cmd_t cmd = sg4_parse_command(line);

    switch (cmd.type) {
    case SG4_CMD_NONE:
        break;
    case SG4_CMD_INVALID:
        send_text("err %s", cmd.error);
        break;
    case SG4_CMD_VER:
        send_text("ver sg4 fw=%s proto=1", SG4_FW_VERSION);
        break;
    case SG4_CMD_STATUS:
        send_status();
        break;
    case SG4_CMD_START:
        if (st.adc_fault) {
            send_text("err converter fault: %s", st.adc_state);
            break;
        }
        st.streaming = true;
        st.restart_flag = true;
        send_text("ok start");
        break;
    case SG4_CMD_STOP:
        flush_block();
        st.streaming = false;
        send_text("ok stop");
        break;
    case SG4_CMD_OSR: {
        uint8_t old = st.osr_code;
        st.osr_code = (uint8_t)sg4_osr_to_code(cmd.value);
        if (apply_configuration()) {
            send_text("ok osr %lu", (unsigned long)cmd.value);
        } else {
            st.osr_code = old;
            send_text("err converter fault: %s", st.adc_state);
        }
        break;
    }
    case SG4_CMD_GAIN: {
        uint8_t i = (uint8_t)(cmd.channel - 1u);
        uint8_t old = st.gain_code[i];
        st.gain_code[i] = (uint8_t)sg4_gain_to_code(cmd.value);
        if (apply_configuration()) {
            send_text("ok gain %u %lu", cmd.channel, (unsigned long)cmd.value);
        } else {
            st.gain_code[i] = old;
            send_text("err converter fault: %s", st.adc_state);
        }
        break;
    }
    case SG4_CMD_BRIDGE:
        set_bridge((uint8_t)(cmd.channel - 1u), (uint8_t)cmd.value);
        send_text("ok bridge %u %s", cmd.channel, sg4_bridge_name(cmd.value));
        break;
    case SG4_CMD_EXC:
        if (cmd.value && st.adc_fault) {
            /* No monitor without the converter: keep the excitation off. */
            send_text("err converter fault: %s", st.adc_state);
            break;
        }
        if (cmd.value) {
            st.exc_fault = false;       /* a new try clears the old fault */
        }
        set_excitation(cmd.value != 0);
        send_text("ok exc %s", cmd.value ? "on" : "off");
        break;
    case SG4_CMD_EXC_SEL:
        st.exc_sel = (cmd.value != 0);
        adc_hw_set_exc_sel(st.exc_sel);
        send_text("ok exc_sel %d", st.exc_sel ? 1 : 0);
        break;
    case SG4_CMD_AUX: {
        bool old = st.aux_en;
        st.aux_en = (cmd.value != 0);
        if (apply_configuration()) {
            send_text("ok aux %d", st.aux_en ? 1 : 0);
        } else {
            st.aux_en = old;
            send_text("err converter fault: %s", st.adc_state);
        }
        break;
    }
    case SG4_CMD_SHUNT:
        set_shunt(cmd.value != 0);
        send_text("ok shunt %s", cmd.value ? "on" : "off");
        break;
    case SG4_CMD_CLEAR:
        st.crc_errors = 0;
        st.adc_resets = 0;
        st.text_dropped = 0;
        st.data_dropped = 0;
        st.exc_fault = false;
        adc_hw_clear_error_counters();
        if (st.adc_fault) {
            adc_bring_up();             /* try the converter again */
        }
        restart_measured_rate();
        send_text(st.adc_fault ? "err converter fault: %s" : "ok clear", st.adc_state);
        break;
    case SG4_CMD_BOOT:
        reboot_to_bootloader();
        break;
    }
}

static void read_commands(void)
{
    static char line[LINE_MAX];
    static size_t len;
    static bool too_long;

    while (tud_cdc_available()) {
        char ch;
        if (tud_cdc_read(&ch, 1) != 1) {
            break;
        }
        if (ch == '\n' || ch == '\r') {
            line[len] = '\0';
            if (too_long) {
                send_text("err line too long");
            } else {
                execute(line);
            }
            len = 0;
            too_long = false;
        } else if (len < LINE_MAX - 1u) {
            line[len++] = ch;
        } else {
            too_long = true;
        }
    }
}

/* ---- Samples ------------------------------------------------------------------------------ */

static void handle_frame(const adc_raw_t *raw)
{
    ads_frame_t f;

    if (!ads_parse_frame(raw->raw, &f)) {
        /* Wrong CRC: do not trust the data. The host sees a gap in seq. */
        st.crc_errors++;
        return;
    }
    /* The response word to the NULL command is the STATUS register
     * (section 8.6.2). The RESET bit was cleared in MODE, so a set bit
     * means the converter has reset itself and lost its settings. */
    if (f.response & ADS_STATUS_RESET) {
        st.adc_resets++;
        bool was_streaming = st.streaming;
        bool was_exc = st.exc_on;
        if (adc_bring_up()) {
            st.streaming = was_streaming;
            if (was_exc) {
                set_excitation(true);
            }
            send_text("ev adc_reset recovered");
        } else {
            send_text("ev adc_fault %s", st.adc_state);
        }
        return;
    }
    if (st.discard) {
        st.discard--;                   /* filter not settled yet */
        return;
    }
    if (st.aux_en) {
        st.last_aux[0] = f.ch[5];
        st.last_aux[1] = f.ch[6];
        st.last_aux[2] = f.ch[7];
    }
    if (!st.streaming) {
        return;
    }

    uint8_t flags = current_flags();
    if (blk_n != 0 &&
        (blk_n == SG4_DATA_MAX_SAMPLES || raw->seq != blk_seq + blk_n ||
         flags != (blk_flags & (uint8_t)~SG4_FLAG_RESTART))) {
        flush_block();
    }
    if (blk_n == 0) {
        blk_seq = raw->seq;
        blk_flags = flags;
        if (st.restart_flag) {
            blk_flags |= SG4_FLAG_RESTART;
            st.restart_flag = false;
        }
    }
    for (int c = 0; c < SG4_NUM_CH; c++) {
        blk[blk_n][c] = f.ch[c];
    }
    blk_n++;
}

static void process_samples(void)
{
    adc_raw_t raw;

    for (uint32_t n = 0; n < FRAMES_PER_PASS; n++) {
        /* Back-pressure: while streaming, only take a frame out of the ring
         * when a full data packet fits into the USB buffer. If the host is
         * too slow the ring fills up, and the interrupt counts every
         * dropped sample set in "overrun". Nothing is lost silently. */
        if (st.streaming && tud_cdc_write_available() < SG4_DATA_MAX_PACKET) {
            break;
        }
        if (!adc_hw_pop(&raw)) {
            break;
        }
        handle_frame(&raw);
    }
    /* Ring empty or pass done: send what we have, so slow rates are live. */
    if (blk_n != 0 && tud_cdc_write_available() >= SG4_DATA_MAX_PACKET) {
        flush_block();
    }
    tud_cdc_write_flush();
}

/* ---- Fault watch ----------------------------------------------------------------------------- */

static void watch_faults(void)
{
    /* Excitation monitor tripped inside the interrupt (EXC_EN is already low). */
    if (adc_hw_take_excitation_trip()) {
        st.exc_on = false;
        st.exc_fault = true;
        set_shunt(false);
        send_text("ev exc_fault short");
    }

    if (st.adc_fault) {
        return;
    }

    /* A sample set was missed: empty the converter FIFO (8.5.1.9.1). */
    if (adc_hw_take_resync_request()) {
        adc_hw_capture_start(st.osr_code);
        st.discard = ADS_SETTLE_SAMPLES;    /* the filter starts again */
    }

    /* The converter must give DRDY edges all the time. */
    adc_hw_counters_t c;
    adc_hw_get_counters(&c);
    if (c.edges != st.wd_edges) {
        st.wd_edges = c.edges;
        st.wd_deadline = make_timeout_time_ms(ADC_SILENT_MS);
    } else if (time_reached(st.wd_deadline)) {
        adc_fault("silent");
    }
}

/* Excitation must be off when no host is there (required behavior 2). */
static void watch_usb_link(void)
{
    bool mounted = tud_mounted();
    bool dtr = tud_cdc_connected();
    if ((st.was_mounted && !mounted) || (st.was_dtr && !dtr)) {
        safe_state();
    }
    st.was_mounted = mounted;
    st.was_dtr = dtr;
}

/* LED: slow blink = idle, solid = streaming, fast blink = fault. */
static void update_led(void)
{
    uint32_t ms = to_ms_since_boot(get_absolute_time());
    bool on;
    if (st.adc_fault || st.exc_fault) {
        on = (ms % 200u) < 100u;        /* 5 Hz */
    } else if (st.streaming) {
        on = true;
    } else {
        on = (ms % 1000u) < 500u;       /* 1 Hz */
    }
    gpio_put(PIN_LED, on);
}

/* ---- Start-up ---------------------------------------------------------------------------------- */

static void init_output(uint pin)
{
    gpio_init(pin);
    gpio_put(pin, 0);
    gpio_set_dir(pin, GPIO_OUT);
}

int main(void)
{
    /* The SDK start-up code has set the clocks from boards/sg4.h:
     * PLL VCO 1572 MHz, post dividers 6 and 2, clk_sys = 131 MHz. */

    /* Safe outputs first: excitation off, shunt off, full-bridge inputs. */
    init_output(PIN_EXC_EN);
    init_output(PIN_EXC_SEL);
    gpio_put(PIN_EXC_SEL, 0);           /* safe default 1.204 V (matches R63 pulldown) */
    gpio_init(PIN_SD_CS);
    gpio_put(PIN_SD_CS, 1);             /* MicroSD deselected before output enable */
    gpio_set_dir(PIN_SD_CS, GPIO_OUT);
    gpio_init(PIN_SD_MISO);
    gpio_set_dir(PIN_SD_MISO, GPIO_IN);
    gpio_pull_up(PIN_SD_MISO);          /* keep SPI1 RX high while idle       */
    gpio_init(PIN_SD_CD);
    gpio_set_dir(PIN_SD_CD, GPIO_IN);
    gpio_pull_up(PIN_SD_CD);            /* active low on card insert          */
    init_output(PIN_SHUNT_EN);
    init_output(PIN_LED);
    for (int i = 0; i < SG4_NUM_STRAIN; i++) {
        init_output(hb_pins[i]);
    }

    st.exc_sel = false;
    st.aux_en = false;
    adc_hw_set_exc_sel(st.exc_sel);
    st.osr_code = (uint8_t)sg4_osr_to_code(SG4_DEFAULT_OSR);
    for (int i = 0; i < SG4_NUM_STRAIN; i++) {
        st.gain_code[i] = (uint8_t)sg4_gain_to_code(SG4_DEFAULT_GAIN);
        st.bridge[i] = SG4_BRIDGE_FULL;
    }
    st.adc_state = "init";

    tusb_init();
    adc_hw_setup();

    adc_bring_up();

    for (;;) {
        tud_task();
        watch_usb_link();
        read_commands();
        process_samples();
        watch_faults();
        update_led();
    }
}
