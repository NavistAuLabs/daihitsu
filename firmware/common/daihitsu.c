/* Portable daihitsu application core: protocol, typing queue, HID keyboard, LEDs. */
#include "daihitsu.h"
#include "descriptors.h"
#include <string.h>

#define IDLE_FLOOR 3
#define IDLE_PEAK  28

const uint8_t daihitsu_hid_report_desc[63] DAIHITSU_PROGMEM = {
    0x05, 0x01, 0x09, 0x06, 0xa1, 0x01,             /* Generic Desktop, Keyboard, Application */
    0x05, 0x07, 0x19, 0xe0, 0x29, 0xe7, 0x15, 0x00, /* Modifiers: 8 bits */
    0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,             /* Reserved byte */
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, /* LED output: 5 bits */
    0x29, 0x05, 0x91, 0x02,
    0x95, 0x01, 0x75, 0x03, 0x91, 0x01,             /* LED padding */
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, /* 6 key slots */
    0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,
    0xc0,
};

/* ---- LED animation engine ---- */
static struct {
    uint8_t mode, r, g, b;
    uint16_t period, t;
    uint8_t r0, g0, b0;
} led;
static uint8_t cur_r, cur_g, cur_b;

static uint8_t lerp8(uint8_t a, uint8_t b, uint16_t t, uint16_t n) {
    return (uint8_t)(a + (int16_t)(((int32_t)((int16_t)b - a) * t) / n));
}

static void led_set_idle(void) {
    led.mode = DAIHITSU_LED_IDLE;
    led.period = 5000;
    led.t = 0;
}

static void led_tick(void) {
    uint8_t r = led.r, g = led.g, b = led.b;
    uint16_t p = led.period ? led.period : 1;
    switch (led.mode) {
    case DAIHITSU_LED_OFF:
        r = g = b = 0;
        break;
    case DAIHITSU_LED_SOLID:
        break;
    case DAIHITSU_LED_BLINK:
        if (led.t >= p / 2) r = g = b = 0;
        break;
    case DAIHITSU_LED_BREATHE: {
        uint16_t half = p / 2 ? p / 2 : 1;
        uint16_t x = led.t < half ? led.t : p - led.t;
        r = lerp8(0, led.r, x, half);
        g = lerp8(0, led.g, x, half);
        b = lerp8(0, led.b, x, half);
        break;
    }
    case DAIHITSU_LED_IDLE: {
        uint16_t half = p / 2 ? p / 2 : 1;
        uint32_t x = ((uint32_t)(led.t < half ? led.t : p - led.t) << 8) / half;
        r = g = 0;
        b = (uint8_t)(IDLE_FLOOR + (((uint32_t)(IDLE_PEAK - IDLE_FLOOR) * x * x) >> 16));
        break;
    }
    case DAIHITSU_LED_FADE:
        if (led.t < p) {
            r = lerp8(led.r0, led.r, led.t, p);
            g = lerp8(led.g0, led.g, led.t, p);
            b = lerp8(led.b0, led.b, led.t, p);
        }
        break;
    default:
        break;
    }
    if (led.mode == DAIHITSU_LED_FADE) {
        if (led.t < p) led.t++;
    } else if (++led.t >= p) {
        led.t = 0;
    }
    if (r != cur_r || g != cur_g || b != cur_b) {
        cur_r = r; cur_g = g; cur_b = b;
        hal_led_write(r, g, b);
    }
}

/* ---- Keyboard queue & HID state ---- */
static uint8_t report[8];
static uint8_t idle_rate, protocol = 1, host_leds;

static uint8_t queue[DAIHITSU_QUEUE_CAP][4];
static volatile uint8_t q_head, q_tail;
static uint8_t q_count(void) { return (uint8_t)((q_tail - q_head + DAIHITSU_QUEUE_CAP) % DAIHITSU_QUEUE_CAP); }
static uint8_t q_free(void)  { return (uint8_t)(DAIHITSU_QUEUE_CAP - 1 - q_count()); }

static enum { K_IDLE, K_HOLD, K_GAP } k_state;
static uint8_t k_timer;
static uint8_t release_pending;

static enum { W_NONE, W_TYPE, W_LED, W_SETREPORT, W_IDENTITY } w_target;
static uint8_t w_buf[4 + 2 * (1 + DAIHITSU_NAME_MAX)];
static uint8_t w_pos, w_len;
static uint8_t status_buf[4];

static enum { ACT_NONE, ACT_BOOTLOADER, ACT_IDENTITY, ACT_RESET_IDENTITY } pending_action;
static uint8_t action_delay;

static uint8_t desc_buf[64];

void daihitsu_get_identity(daihitsu_identity_t *out) {
    memset(out, 0, sizeof(*out));
    hal_nv_load_identity(out);
    if (!out->valid) {
        out->vid = DAIHITSU_DEFAULT_VID;
        out->pid = DAIHITSU_DEFAULT_PID;
        memcpy(out->product, "USB Keyboard", 12);
        out->product_len = 12;
        out->mfr_len = 0;
    }
}

static uint8_t build_string_desc(uint8_t index) {
    daihitsu_identity_t id;
    daihitsu_get_identity(&id);
    uint8_t n = 0;
    if (index == 0) {
        desc_buf[2] = 0x09; desc_buf[3] = 0x04; n = 1;
    } else if (index == 1) {
        n = id.mfr_len > DAIHITSU_NAME_MAX ? DAIHITSU_NAME_MAX : id.mfr_len;
        for (uint8_t i = 0; i < n; i++) {
            desc_buf[2 + 2 * i] = (uint8_t)id.mfr[i];
            desc_buf[3 + 2 * i] = 0;
        }
    } else if (index == 2) {
        n = id.product_len > DAIHITSU_NAME_MAX ? DAIHITSU_NAME_MAX : id.product_len;
        for (uint8_t i = 0; i < n; i++) {
            desc_buf[2 + 2 * i] = (uint8_t)id.product[i];
            desc_buf[3 + 2 * i] = 0;
        }
    }
    if (index && !n) return 0;
    desc_buf[0] = (uint8_t)(2 + 2 * n);
    desc_buf[1] = USB_DESC_STRING;
    return desc_buf[0];
}

static void save_identity_from_wbuf(void) {
    daihitsu_identity_t id;
    memset(&id, 0, sizeof(id));
    id.valid = 1;
    id.vid = (uint16_t)w_buf[0] | ((uint16_t)w_buf[1] << 8);
    id.pid = (uint16_t)w_buf[2] | ((uint16_t)w_buf[3] << 8);
    uint8_t n = w_buf[4] > DAIHITSU_NAME_MAX ? DAIHITSU_NAME_MAX : w_buf[4];
    id.product_len = n;
    memcpy(id.product, w_buf + 5, n);
    uint8_t mpos = (uint8_t)(5 + n);
    uint8_t m = mpos < w_len ? w_buf[mpos] : 0;
    if (m > DAIHITSU_NAME_MAX) m = DAIHITSU_NAME_MAX;
    id.mfr_len = m;
    if (m > 0 && (uint16_t)(mpos + 1 + m) <= w_len) {
        memcpy(id.mfr, w_buf + mpos + 1, m);
    } else {
        id.mfr_len = 0;
    }
    hal_nv_save_identity(&id);
}

static void abort_typing(void) {
    q_head = q_tail;
    k_state = K_IDLE;
    release_pending = 1;
}

void daihitsu_init(void) {
    memset(report, 0, sizeof(report));
    q_head = q_tail = 0;
    k_state = K_IDLE;
    k_timer = 0;
    release_pending = 0;
    pending_action = ACT_NONE;
    w_target = W_NONE;
    led_set_idle();
}

uint8_t daihitsu_handle_setup(const uint8_t setup[8], const uint8_t **reply, uint16_t *reply_len) {
    uint8_t bm = setup[0];
    uint8_t breq = setup[1];
    uint8_t wval_lo = setup[2];
    uint8_t wval_hi = setup[3];
    uint16_t wlen = (uint16_t)setup[6] | ((uint16_t)setup[7] << 8);
    uint8_t req_type = bm & 0x60;

    *reply = NULL;
    *reply_len = 0;

    /* Standard GET_DESCRIPTOR (0x06) */
    if (req_type == 0x00 && breq == 0x06) {
        if (wval_hi == USB_DESC_DEVICE) {
            daihitsu_identity_t id;
            daihitsu_get_identity(&id);
            const uint8_t d[18] = {
                18, USB_DESC_DEVICE, 0x10, 0x01, 0, 0, 0, 8,
                (uint8_t)(id.vid & 0xFF), (uint8_t)(id.vid >> 8),
                (uint8_t)(id.pid & 0xFF), (uint8_t)(id.pid >> 8),
                0x00, 0x01,
                id.mfr_len ? 1 : 0,
                id.product_len ? 2 : 0,
                0, 1,
            };
            memcpy(desc_buf, d, 18);
            *reply = desc_buf;
            *reply_len = 18;
            return DAIHITSU_SETUP_REPLY;
        }
        if (wval_hi == USB_DESC_CONFIGURATION) {
#ifdef __AVR__
            memcpy_P(desc_buf, daihitsu_config_desc, sizeof(daihitsu_config_desc));
            *reply = desc_buf;
#else
            *reply = daihitsu_config_desc;
#endif
            *reply_len = sizeof(daihitsu_config_desc);
            return DAIHITSU_SETUP_REPLY;
        }
        if (wval_hi == USB_DESC_STRING) {
            uint8_t n = build_string_desc(wval_lo);
            if (!n) return DAIHITSU_SETUP_STALL;
            *reply = desc_buf;
            *reply_len = n;
            return DAIHITSU_SETUP_REPLY;
        }
        if (wval_hi == USB_DESC_HID) {
#ifdef __AVR__
            memcpy_P(desc_buf, &daihitsu_config_desc[18], 9);
            *reply = desc_buf;
#else
            *reply = &daihitsu_config_desc[18];
#endif
            *reply_len = 9;
            return DAIHITSU_SETUP_REPLY;
        }
        if (wval_hi == USB_DESC_HID_REPORT) {
#ifdef __AVR__
            memcpy_P(desc_buf, daihitsu_hid_report_desc, sizeof(daihitsu_hid_report_desc));
            *reply = desc_buf;
#else
            *reply = daihitsu_hid_report_desc;
#endif
            *reply_len = sizeof(daihitsu_hid_report_desc);
            return DAIHITSU_SETUP_REPLY;
        }
        return DAIHITSU_SETUP_STALL;
    }

    /* Vendor requests */
    if (req_type == 0x40) {
        switch (breq) {
        case DAIHITSU_REQ_TYPE:
            w_target = (wlen % 4 || wlen / 4 > q_free()) ? W_NONE : W_TYPE;
            w_pos = 0; w_len = (uint8_t)(wlen > 255 ? 255 : wlen);
            return DAIHITSU_SETUP_DATA_OUT;
        case DAIHITSU_REQ_STATUS:
            status_buf[0] = DAIHITSU_FW_VERSION;
            status_buf[1] = q_free();
            status_buf[2] = (uint8_t)(q_count() + (k_state != K_IDLE ? 1 : 0));
            status_buf[3] = host_leds;
            *reply = status_buf;
            *reply_len = 4;
            return DAIHITSU_SETUP_REPLY;
        case DAIHITSU_REQ_ABORT:
            abort_typing();
            return DAIHITSU_SETUP_REPLY;
        case DAIHITSU_REQ_LED:
            w_target = (wlen == 6) ? W_LED : W_NONE;
            w_pos = 0; w_len = (uint8_t)(wlen > 255 ? 255 : wlen);
            return DAIHITSU_SETUP_DATA_OUT;
        case DAIHITSU_REQ_BOOTLOADER:
            pending_action = ACT_BOOTLOADER;
            action_delay = 50;
            return DAIHITSU_SETUP_REPLY;
        case DAIHITSU_REQ_IDENTITY:
            if (wlen == 0) {
                pending_action = ACT_RESET_IDENTITY;
                action_delay = 50;
                return DAIHITSU_SETUP_REPLY;
            }
            w_target = (wlen >= 5 && wlen <= sizeof(w_buf)) ? W_IDENTITY : W_NONE;
            w_pos = 0; w_len = (uint8_t)(wlen > 255 ? 255 : wlen);
            return DAIHITSU_SETUP_DATA_OUT;
        default:
            return DAIHITSU_SETUP_STALL;
        }
    }

    /* HID Class requests */
    if (req_type == 0x20) {
        switch (breq) {
        case 0x01: /* GET_REPORT */
            *reply = report;
            *reply_len = sizeof(report);
            return DAIHITSU_SETUP_REPLY;
        case 0x09: /* SET_REPORT */
            w_target = W_SETREPORT; w_pos = 0; w_len = 1;
            return (wlen == 1) ? DAIHITSU_SETUP_DATA_OUT : DAIHITSU_SETUP_REPLY;
        case 0x02: /* GET_IDLE */
            *reply = &idle_rate;
            *reply_len = 1;
            return DAIHITSU_SETUP_REPLY;
        case 0x0A: /* SET_IDLE */
            idle_rate = wval_hi;
            return DAIHITSU_SETUP_REPLY;
        case 0x03: /* GET_PROTOCOL */
            *reply = &protocol;
            *reply_len = 1;
            return DAIHITSU_SETUP_REPLY;
        case 0x0B: /* SET_PROTOCOL */
            protocol = wval_lo;
            return DAIHITSU_SETUP_REPLY;
        default:
            return DAIHITSU_SETUP_STALL;
        }
    }

    return DAIHITSU_SETUP_STALL;
}

void daihitsu_handle_out_data(const uint8_t *data, uint8_t len, uint8_t is_last) {
    for (uint8_t i = 0; i < len && w_pos < w_len; i++, w_pos++) {
        switch (w_target) {
        case W_TYPE:
            queue[q_tail][w_pos & 3] = data[i];
            if ((w_pos & 3) == 3) q_tail = (uint8_t)((q_tail + 1) % DAIHITSU_QUEUE_CAP);
            break;
        case W_LED:
        case W_IDENTITY:
            w_buf[w_pos] = data[i];
            break;
        case W_SETREPORT:
            host_leds = data[i];
            break;
        default:
            break;
        }
    }
    if (!is_last && w_pos < w_len) return;
    if (w_target == W_LED) {
        led.r0 = cur_r; led.g0 = cur_g; led.b0 = cur_b;
        led.mode = w_buf[0]; led.r = w_buf[1]; led.g = w_buf[2]; led.b = w_buf[3];
        led.period = (uint16_t)w_buf[4] | ((uint16_t)w_buf[5] << 8);
        if (led.mode == DAIHITSU_LED_IDLE) led_set_idle();
        led.t = 0;
    } else if (w_target == W_IDENTITY) {
        pending_action = ACT_IDENTITY;
        action_delay = 50;
    }
    w_target = W_NONE;
}

void daihitsu_tick_ms(uint8_t elapsed_ms) {
    for (uint8_t i = 0; i < elapsed_ms; i++) {
        led_tick();
    }

    if (k_timer > elapsed_ms) k_timer -= elapsed_ms; else k_timer = 0;

    if (release_pending) {
        if (hal_usb_ep1_ready()) {
            memset(report, 0, sizeof(report));
            hal_usb_ep1_send(report);
            release_pending = 0;
        }
    } else {
        switch (k_state) {
        case K_IDLE:
            if (q_head != q_tail && hal_usb_ep1_ready()) {
                report[0] = queue[q_head][0];
                report[2] = queue[q_head][1];
                hal_usb_ep1_send(report);
                k_timer = queue[q_head][2];
                k_state = K_HOLD;
            }
            break;
        case K_HOLD:
            if (!k_timer && hal_usb_ep1_ready()) {
                memset(report, 0, sizeof(report));
                hal_usb_ep1_send(report);
                k_timer = queue[q_head][3];
                k_state = K_GAP;
            }
            break;
        case K_GAP:
            if (!k_timer) {
                q_head = (uint8_t)((q_head + 1) % DAIHITSU_QUEUE_CAP);
                k_state = K_IDLE;
            }
            break;
        }
    }

    if (pending_action) {
        if (action_delay > elapsed_ms) {
            action_delay -= elapsed_ms;
        } else {
            switch (pending_action) {
            case ACT_BOOTLOADER:
                hal_enter_bootloader();
                break;
            case ACT_IDENTITY:
                save_identity_from_wbuf();
                break;
            case ACT_RESET_IDENTITY:
                hal_nv_clear_identity();
                break;
            default:
                break;
            }
            pending_action = ACT_NONE;
            hal_usb_reconnect();
        }
    }
}
