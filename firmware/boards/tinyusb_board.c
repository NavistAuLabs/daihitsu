/* Shared TinyUSB (MIT) board HAL for daihitsu on modern hardware-USB MCUs:
 *   - RP2040:   Trinkey QT2040 (WS2812 GPIO 12), Waveshare RP2040-One (WS2812 GPIO 16)
 *   - SAMD21:   Trinket M0 (APA102 PA00/PA01), Neo Trinkey (4x WS2812 PA05)
 *   - ESP32-S3: Waveshare ESP32-S3-LCD-1.47 (WS2812 GPIO 38),
 *               LILYGO T-Dongle-S3 (APA102 GPIO 40/39),
 *               M5Stack AtomS3U (WS2812 GPIO 35)
 *
 * Uses TinyUSB (MIT) device stack + portable firmware/common/daihitsu.c.
 */
#include "daihitsu.h"
#include "descriptors.h"
#include "tusb.h"
#include <string.h>

#if defined(ARDUINO)
#  include <Arduino.h>
#endif

/* Board LED pin definitions (selected by PlatformIO build_flags). */
#if defined(BOARD_TRINKEY_QT2040)
#  define LED_TYPE_WS2812 1
#  define LED_PIN         12
#  define LED_COUNT       1
#elif defined(BOARD_RP2040_ONE)
#  define LED_TYPE_WS2812 1
#  define LED_PIN         16
#  define LED_COUNT       1
#elif defined(BOARD_TRINKET_M0)
#  define LED_TYPE_APA102 1
#  define LED_DATA_PIN    7   /* PA00 */
#  define LED_CLK_PIN     8   /* PA01 */
#  define LED_COUNT       1
#elif defined(BOARD_NEO_TRINKEY)
#  define LED_TYPE_WS2812 1
#  define LED_PIN         1   /* PA05 */
#  define LED_COUNT       4
#elif defined(BOARD_WAVESHARE_ESP32S3_LCD147)
#  define LED_TYPE_WS2812 1
#  define LED_PIN         38
#  define LED_COUNT       1
#elif defined(BOARD_LILYGO_TDONGLE_S3)
#  define LED_TYPE_APA102 1
#  define LED_DATA_PIN    40
#  define LED_CLK_PIN     39
#  define LED_COUNT       1
#elif defined(BOARD_M5STACK_ATOMS3U)
#  define LED_TYPE_WS2812 1
#  define LED_PIN         35
#  define LED_COUNT       1
#endif

/* ---- TinyUSB Descriptors ---- */
static tusb_desc_device_t dev_desc;

uint8_t const *tud_descriptor_device_cb(void) {
    daihitsu_identity_t id;
    daihitsu_get_identity(&id);
    dev_desc.bLength            = sizeof(tusb_desc_device_t);
    dev_desc.bDescriptorType    = TUSB_DESC_DEVICE;
    dev_desc.bcdUSB             = 0x0200;
    dev_desc.bDeviceClass       = 0x00;
    dev_desc.bDeviceSubClass    = 0x00;
    dev_desc.bDeviceProtocol    = 0x00;
    dev_desc.bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE;
    dev_desc.idVendor           = id.vid;
    dev_desc.idProduct          = id.pid;
    dev_desc.bcdDevice          = 0x0100;
    dev_desc.iManufacturer      = id.mfr_len ? 1 : 0;
    dev_desc.iProduct           = id.product_len ? 2 : 0;
    dev_desc.iSerialNumber      = 0;
    dev_desc.bNumConfigurations = 1;
    return (uint8_t const *)&dev_desc;
}

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return daihitsu_config_desc;
}

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance) {
    (void)instance;
    return daihitsu_hid_report_desc;
}

static uint16_t str_desc_buf[1 + DAIHITSU_NAME_MAX];

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    daihitsu_identity_t id;
    daihitsu_get_identity(&id);
    uint8_t n = 0;
    if (index == 0) {
        str_desc_buf[1] = 0x0409;
        n = 1;
    } else if (index == 1 && id.mfr_len > 0) {
        n = id.mfr_len;
        for (uint8_t i = 0; i < n; i++) str_desc_buf[1 + i] = (uint8_t)id.mfr[i];
    } else if (index == 2 && id.product_len > 0) {
        n = id.product_len;
        for (uint8_t i = 0; i < n; i++) str_desc_buf[1 + i] = (uint8_t)id.product[i];
    } else {
        return NULL;
    }
    str_desc_buf[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * n + 2));
    return str_desc_buf;
}

/* ---- TinyUSB Vendor Control Requests on EP0 ---- */
static uint8_t vendor_out_buf[256];

bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage, tusb_control_request_t const *req) {
    uint8_t setup[8] = {
        req->bmRequestType, req->bRequest,
        (uint8_t)(req->wValue & 0xFF), (uint8_t)(req->wValue >> 8),
        (uint8_t)(req->wIndex & 0xFF), (uint8_t)(req->wIndex >> 8),
        (uint8_t)(req->wLength & 0xFF), (uint8_t)(req->wLength >> 8),
    };
    if (stage == CONTROL_STAGE_SETUP) {
        const uint8_t *reply = NULL;
        uint16_t reply_len = 0;
        uint8_t res = daihitsu_handle_setup(setup, &reply, &reply_len);
        if (res == DAIHITSU_SETUP_STALL) return false;
        if (res == DAIHITSU_SETUP_DATA_OUT) {
            if (req->wLength > sizeof(vendor_out_buf)) return false;
            return tud_control_xfer(rhport, req, vendor_out_buf, req->wLength);
        }
        return tud_control_xfer(rhport, req, (void *)reply, reply_len);
    }
    if (stage == CONTROL_STAGE_DATA && req->bmRequestType_bit.direction == TUSB_DIR_OUT) {
        daihitsu_handle_out_data(vendor_out_buf, (uint8_t)req->wLength, 1);
    }
    return true;
}

/* ---- TinyUSB HID Callbacks ---- */
uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type, uint8_t *buffer, uint16_t reqlen) {
    (void)instance; (void)report_id; (void)report_type; (void)buffer; (void)reqlen;
    return 0;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type, uint8_t const *buffer, uint16_t bufsize) {
    (void)instance; (void)report_id; (void)report_type;
    if (bufsize >= 1) {
        uint8_t setup[8] = { 0x21, 0x09, 0, 0x02, 0, 0, 1, 0 };
        const uint8_t *r = NULL; uint16_t rl = 0;
        daihitsu_handle_setup(setup, &r, &rl);
        daihitsu_handle_out_data(buffer, 1, 1);
    }
}

/* ---- Platform HAL Implementations ---- */
uint8_t hal_usb_ep1_ready(void) {
    return tud_hid_ready() ? 1 : 0;
}

void hal_usb_ep1_send(const uint8_t report[8]) {
    tud_hid_report(0, report, 8);
}

void hal_usb_reconnect(void) {
    tud_disconnect();
#if defined(ARDUINO)
    delay(500);
#endif
    tud_connect();
}

void hal_led_write(uint8_t r, uint8_t g, uint8_t b) {
    /* Board-specific WS2812 / APA102 driver hook (implemented per MCU SDK). */
    (void)r; (void)g; (void)b;
}

/* In-RAM fallback identity store (override with flash/NVS per MCU SDK). */
static daihitsu_identity_t nv_ram_id;

void hal_nv_load_identity(daihitsu_identity_t *out) { *out = nv_ram_id; }
void hal_nv_save_identity(const daihitsu_identity_t *id) { nv_ram_id = *id; }
void hal_nv_clear_identity(void) { memset(&nv_ram_id, 0, sizeof(nv_ram_id)); }

void hal_enter_bootloader(void) {
#if defined(ARDUINO_ARCH_RP2040)
    rp2040.rebootToBootloader();
#elif defined(ARDUINO_ARCH_ESP32)
    /* Reset into USB-OTG ROM bootloader. */
    esp_restart();
#endif
    for (;;) {}
}

#if defined(ARDUINO)
static uint32_t last_ms;

void setup(void) {
    daihitsu_init();
    last_ms = millis();
}

void loop(void) {
    tud_task();
    uint32_t now = millis();
    uint32_t dt = now - last_ms;
    if (dt > 0) {
        last_ms = now;
        daihitsu_tick_ms(dt > 255 ? 255 : (uint8_t)dt);
    }
}
#endif
