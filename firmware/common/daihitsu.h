/* Portable daihitsu firmware core (shared across ATtiny85, RP2040, SAMD21, ESP32-S3). */
#ifndef DAIHITSU_H
#define DAIHITSU_H

#include <stdint.h>
#include <stddef.h>

#define DAIHITSU_FW_VERSION 2
#define DAIHITSU_NAME_MAX   24
#ifndef DAIHITSU_QUEUE_CAP
#  ifdef __AVR__
#    define DAIHITSU_QUEUE_CAP 32 /* 31 usable slots; leaves ~140 bytes SRAM for stack on ATtiny85 */
#  else
#    define DAIHITSU_QUEUE_CAP 64
#  endif
#endif

/* Default fallback identity when NV storage is blank (matches docs/protocol.md). */
#ifndef DAIHITSU_DEFAULT_VID
#define DAIHITSU_DEFAULT_VID 0x1209 /* pid.codes / generic placeholder; override per board */
#endif
#ifndef DAIHITSU_DEFAULT_PID
#define DAIHITSU_DEFAULT_PID 0x0001
#endif

/* Vendor control requests on EP0 (docs/protocol.md). */
enum {
    DAIHITSU_REQ_TYPE       = 1,
    DAIHITSU_REQ_STATUS     = 2,
    DAIHITSU_REQ_ABORT      = 3,
    DAIHITSU_REQ_LED        = 4,
    DAIHITSU_REQ_BOOTLOADER = 5,
    DAIHITSU_REQ_IDENTITY   = 6,
};

/* LED animation modes (docs/protocol.md). */
enum {
    DAIHITSU_LED_OFF     = 0,
    DAIHITSU_LED_SOLID   = 1,
    DAIHITSU_LED_BLINK   = 2,
    DAIHITSU_LED_BREATHE = 3,
    DAIHITSU_LED_FADE    = 4,
    DAIHITSU_LED_IDLE    = 5,
};

/* Setup request result codes returned by daihitsu_handle_setup(). */
enum {
    DAIHITSU_SETUP_STALL    = 0,
    DAIHITSU_SETUP_REPLY    = 1,
    DAIHITSU_SETUP_DATA_OUT = 2,
};

/* Stored identity blob (in EEPROM / flash). */
typedef struct {
    uint8_t valid;
    uint16_t vid;
    uint16_t pid;
    uint8_t product_len;
    char product[DAIHITSU_NAME_MAX];
    uint8_t mfr_len;
    char mfr[DAIHITSU_NAME_MAX];
} daihitsu_identity_t;

/* ---- Platform HAL hooks (implemented by each board/USB backend) ---- */
uint8_t hal_usb_ep1_ready(void);
void    hal_usb_ep1_send(const uint8_t report[8]);
void    hal_usb_reconnect(void);
void    hal_led_write(uint8_t r, uint8_t g, uint8_t b);
void    hal_nv_load_identity(daihitsu_identity_t *out);
void    hal_nv_save_identity(const daihitsu_identity_t *id);
void    hal_nv_clear_identity(void);
void    hal_enter_bootloader(void);

/* ---- Core API ---- */
void    daihitsu_init(void);
void    daihitsu_tick_ms(uint8_t elapsed_ms);
uint8_t daihitsu_handle_setup(const uint8_t setup[8], const uint8_t **reply, uint16_t *reply_len);
void    daihitsu_handle_out_data(const uint8_t *data, uint8_t len, uint8_t is_last);
void    daihitsu_get_identity(daihitsu_identity_t *out);

/* Standard 63-byte HID boot keyboard report descriptor. */
extern const uint8_t daihitsu_hid_report_desc[63];

#endif /* DAIHITSU_H */
