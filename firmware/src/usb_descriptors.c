/*
 * USB descriptors for SG4: a single CDC ACM serial port, so that Chrome or
 * Edge can open it with the Web Serial API and no driver is needed.
 *
 * VID and PID are the pico-sdk defaults for an RP2040 CDC device
 * (pico-sdk src/rp2_common/pico_stdio_usb/stdio_usb_descriptors.c):
 *   USBD_VID 0x2E8A (Raspberry Pi), USBD_PID 0x000A (Pico SDK CDC, RP2040).
 */
#include <string.h>

#include "pico/unique_id.h"
#include "tusb.h"

#define USBD_VID            0x2E8A
#define USBD_PID            0x000A

enum { ITF_NUM_CDC = 0, ITF_NUM_CDC_DATA, ITF_NUM_TOTAL };
enum { STR_LANG = 0, STR_MANUFACTURER, STR_PRODUCT, STR_SERIAL, STR_CDC, STR_COUNT };

#define EP_CDC_NOTIF        0x81
#define EP_CDC_OUT          0x02
#define EP_CDC_IN           0x82

static const tusb_desc_device_t device_descriptor = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200,
    /* Interface association descriptor is used: class is "miscellaneous". */
    .bDeviceClass       = TUSB_CLASS_MISC,
    .bDeviceSubClass    = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol    = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = USBD_VID,
    .idProduct          = USBD_PID,
    .bcdDevice          = 0x0110,
    .iManufacturer      = STR_MANUFACTURER,
    .iProduct           = STR_PRODUCT,
    .iSerialNumber      = STR_SERIAL,
    .bNumConfigurations = 1
};

const uint8_t *tud_descriptor_device_cb(void)
{
    return (const uint8_t *)&device_descriptor;
}

#define CONFIG_TOTAL_LEN    (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN)

static const uint8_t configuration_descriptor[] = {
    /* Bus powered, 400 mA maximum (includes microSD + Qwiic allowance). */
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN, 0x00, 400),
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC, STR_CDC, EP_CDC_NOTIF, 8,
                       EP_CDC_OUT, EP_CDC_IN, 64),
};

const uint8_t *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return configuration_descriptor;
}

static const char *const string_table[STR_COUNT] = {
    [STR_MANUFACTURER] = "SG4",
    [STR_PRODUCT]      = "SG4 Strain Gauge Interface",
    [STR_CDC]          = "SG4 data port",
};

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;
    static uint16_t desc[1 + 32];
    char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    const char *str;
    uint8_t len;

    if (index == STR_LANG) {
        desc[1] = 0x0409;               /* English (United States) */
        len = 1;
    } else {
        if (index == STR_SERIAL) {
            /* Unique ID of the flash chip, as hex text. */
            pico_get_unique_board_id_string(serial, sizeof serial);
            str = serial;
        } else if (index < STR_COUNT && string_table[index] != NULL) {
            str = string_table[index];
        } else {
            return NULL;
        }
        len = (uint8_t)strlen(str);
        if (len > 32) {
            len = 32;
        }
        for (uint8_t i = 0; i < len; i++) {
            desc[1 + i] = (uint16_t)str[i];
        }
    }
    /* First word: length in bytes (including this header) and type. */
    desc[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * len + 2));
    return desc;
}
