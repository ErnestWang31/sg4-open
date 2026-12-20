/* TinyUSB configuration for SG4: one USB CDC serial port, full speed. */
#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

/* CFG_TUSB_MCU and CFG_TUSB_OS are set by the pico-sdk build. */
#define CFG_TUSB_RHPORT0_MODE       (OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED)

#define CFG_TUD_ENABLED             1
#define CFG_TUD_ENDPOINT0_SIZE      64

#define CFG_TUD_CDC                 1
#define CFG_TUD_MSC                 0
#define CFG_TUD_HID                 0
#define CFG_TUD_MIDI                0
#define CFG_TUD_VENDOR              0

#define CFG_TUD_CDC_RX_BUFSIZE      256
/* Room for several full data packets (257 bytes each). */
#define CFG_TUD_CDC_TX_BUFSIZE      2048
#define CFG_TUD_CDC_EP_BUFSIZE      64

#endif
