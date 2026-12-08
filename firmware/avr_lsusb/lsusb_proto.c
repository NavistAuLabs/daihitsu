/*
 * avr_lsusb — Pure portable C99 USB 1.1 Low-Speed protocol engine
 *
 * Compiles cleanly with both avr-gcc (-mmcu=attiny85) and host clang/gcc.
 */
#include "lsusb.h"
#include <stddef.h>

#ifdef __AVR__
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/wdt.h>
#endif

/* --------------------------------------------------------------------------
 * Shared ISR / Protocol State (kept compact for ATtiny85 <= 120B SRAM)
 * -------------------------------------------------------------------------- */
uint8_t          lsusb_rx_buf[LSUSB_RX_BUF_SIZE];
volatile uint8_t lsusb_rx_len;

uint8_t          lsusb_rx_msg[LSUSB_RX_BUF_SIZE];
volatile uint8_t lsusb_rx_msg_len;
volatile uint8_t lsusb_rx_msg_token;
volatile uint8_t lsusb_rx_pending;

volatile uint8_t lsusb_active_token;
volatile uint8_t lsusb_active_ep;

volatile uint8_t lsusb_dev_addr;
volatile uint8_t lsusb_pending_addr; /* bit 7 = pending flag, bits 6:0 = new addr */

uint8_t          lsusb_ep0_tx_buf[LSUSB_TX_BUF_SIZE];
volatile uint8_t lsusb_ep0_tx_len;
volatile uint8_t lsusb_ep0_tx_acked;

uint8_t          lsusb_ep1_tx_buf[LSUSB_TX_BUF_SIZE];
volatile uint8_t lsusb_ep1_tx_len;
volatile uint8_t lsusb_ep1_tx_acked;

/* --------------------------------------------------------------------------
 * Internal EP0 / EP1 State Machine Variables
 * -------------------------------------------------------------------------- */
enum {
    EP0_IDLE       = 0,
    EP0_DATA_IN    = 1,
    EP0_STATUS_OUT = 2,
    EP0_DATA_OUT   = 3,
    EP0_STATUS_IN  = 4
};

static uint8_t        ep0_state;
static uint8_t        ep0_toggle;
static const uint8_t *ep0_in_ptr;
static uint16_t       ep0_in_rem;
static uint8_t        ep0_in_zlp;
static uint16_t       ep0_out_rem;

static uint8_t        ep1_toggle;
static uint8_t        dev_config;
static uint8_t        std_reply[2];

/* --------------------------------------------------------------------------
 * USB 1.1 §8.3 CRC5 and CRC16
 * -------------------------------------------------------------------------- */
uint8_t lsusb_crc5(uint16_t data11) {
    uint8_t crc = 0x1F;
    for (uint8_t i = 0; i < 11; i++) {
        uint8_t bit = (uint8_t)((crc ^ (uint8_t)data11) & 1U);
        crc >>= 1;
        if (bit) {
            crc ^= 0x14U; /* Reflected polynomial x^5 + x^2 + 1 */
        }
        data11 >>= 1;
    }
    return (uint8_t)(crc ^ 0x1FU);
}

uint16_t lsusb_crc16(const uint8_t *data, uint8_t len) {
    uint16_t crc = 0xFFFFU;
    for (uint8_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; b++) {
            if (crc & 1U) {
                crc = (uint16_t)((crc >> 1) ^ 0xA001U); /* Reflected x^16+x^15+x^2+1 */
            } else {
                crc >>= 1;
            }
        }
    }
    return (uint16_t)(crc ^ 0xFFFFU);
}

/* --------------------------------------------------------------------------
 * Helpers: Stage TX Data Packet with PID + CRC16
 * -------------------------------------------------------------------------- */
static void stage_tx_packet(uint8_t *dst, volatile uint8_t *dst_len,
                            uint8_t pid, const uint8_t *data, uint8_t len) {
    dst[0] = pid;
    for (uint8_t i = 0; i < len; i++) {
        dst[1 + i] = data[i];
    }
    uint16_t crc = lsusb_crc16(data, len);
    dst[1 + len] = (uint8_t)(crc & 0xFFU);
    dst[2 + len] = (uint8_t)(crc >> 8);
    /* Single-byte store publishes the packet atomically to the AVR ISR */
    *dst_len = (uint8_t)(len + 3U);
}

static void ep0_stage_zlp(uint8_t pid) {
    lsusb_ep0_tx_buf[0] = pid;
    lsusb_ep0_tx_buf[1] = 0x00;
    lsusb_ep0_tx_buf[2] = 0x00;
    lsusb_ep0_tx_len    = 3;
}

static void ep0_stage_next_in_chunk(void) {
    uint8_t chunk = (ep0_in_rem > 8U) ? 8U : (uint8_t)ep0_in_rem;
    stage_tx_packet(lsusb_ep0_tx_buf, &lsusb_ep0_tx_len,
                    ep0_toggle, ep0_in_ptr, chunk);
    ep0_in_ptr += chunk;
    ep0_in_rem -= chunk;
    ep0_toggle ^= (LSUSB_PID_DATA0 ^ LSUSB_PID_DATA1);
}

/* --------------------------------------------------------------------------
 * State Reset (Init & USB Bus Reset)
 * -------------------------------------------------------------------------- */
void lsusb_reset_state(void) {
    lsusb_rx_len       = 0;
    lsusb_rx_msg_len   = 0;
    lsusb_rx_msg_token = 0;
    lsusb_rx_pending   = 0;
    lsusb_active_token = 0;
    lsusb_active_ep    = 0;
    lsusb_dev_addr     = 0;
    lsusb_pending_addr = 0;

    lsusb_ep0_tx_len   = 0;
    lsusb_ep0_tx_acked = 0;
    lsusb_ep1_tx_len   = 0;
    lsusb_ep1_tx_acked = 0;

    ep0_state   = EP0_IDLE;
    ep0_toggle  = LSUSB_PID_DATA1;
    ep0_in_ptr  = NULL;
    ep0_in_rem  = 0;
    ep0_in_zlp  = 0;
    ep0_out_rem = 0;

    ep1_toggle  = LSUSB_PID_DATA0;
    dev_config  = 0;
}

/* --------------------------------------------------------------------------
 * EP0 SETUP & OUT Processing
 * -------------------------------------------------------------------------- */
static void handle_setup(const uint8_t setup[8]) {
    uint8_t  bmRequestType = setup[0];
    uint8_t  bRequest      = setup[1];
    uint16_t wLength       = (uint16_t)setup[6] | ((uint16_t)setup[7] << 8);

    const uint8_t *reply     = NULL;
    uint16_t       reply_len = 0;
    uint8_t        action    = LSUSB_SETUP_STALL;

    /* Reset any in-flight EP0 transfer */
    lsusb_ep0_tx_len   = 0;
    lsusb_ep0_tx_acked = 0;
    lsusb_pending_addr = 0;
    ep0_in_zlp         = 0;
    ep0_in_rem         = 0;
    ep0_out_rem        = 0;

    if ((bmRequestType & 0x60U) == 0x00U) {
        /* Standard USB 1.1 Chapter 9 requests */
        switch (bRequest) {
        case 0x00: /* GET_STATUS */
            std_reply[0] = 0;
            std_reply[1] = 0;
            reply        = std_reply;
            reply_len    = 2;
            action       = LSUSB_SETUP_REPLY;
            break;

        case 0x01: /* CLEAR_FEATURE */
        case 0x03: /* SET_FEATURE */
            action = LSUSB_SETUP_REPLY;
            break;

        case 0x05: /* SET_ADDRESS — applied ONLY after Status IN ACK */
            lsusb_pending_addr = (uint8_t)(0x80U | (setup[2] & 0x7FU));
            action             = LSUSB_SETUP_REPLY;
            break;

        case 0x06: /* GET_DESCRIPTOR — delegate to app */
            action = lsusb_on_setup(setup, &reply, &reply_len);
            break;

        case 0x08: /* GET_CONFIGURATION */
            std_reply[0] = dev_config;
            reply        = std_reply;
            reply_len    = 1;
            action       = LSUSB_SETUP_REPLY;
            break;

        case 0x09: /* SET_CONFIGURATION */
            dev_config         = setup[2];
            ep1_toggle         = LSUSB_PID_DATA0;
            lsusb_ep1_tx_len   = 0;
            lsusb_ep1_tx_acked = 0;
            action             = LSUSB_SETUP_REPLY;
            break;

        default:
            action = lsusb_on_setup(setup, &reply, &reply_len);
            break;
        }
    } else {
        /* Class (HID) & Vendor requests */
        action = lsusb_on_setup(setup, &reply, &reply_len);
    }

    if (action == LSUSB_SETUP_STALL) {
        ep0_state        = EP0_IDLE;
        lsusb_ep0_tx_len = LSUSB_TX_STALL;
    } else if (action == LSUSB_SETUP_REPLY) {
        if ((bmRequestType & 0x80U) != 0U && wLength > 0U) {
            /* Control Read: DATA IN stage followed by STATUS OUT */
            if (reply_len > wLength) {
                reply_len = wLength;
            }
            ep0_in_ptr = reply;
            ep0_in_rem = reply_len;
            ep0_in_zlp = (reply_len > 0U && reply_len < wLength &&
                          (reply_len & 7U) == 0U) ? 1U : 0U;
            ep0_toggle = LSUSB_PID_DATA1;
            ep0_state  = EP0_DATA_IN;
            if (ep0_in_rem > 0U) {
                ep0_stage_next_in_chunk();
            } else {
                ep0_stage_zlp(LSUSB_PID_DATA1);
            }
        } else {
            /* No-Data Control: STATUS IN ZLP (DATA1) */
            ep0_state = EP0_STATUS_IN;
            ep0_stage_zlp(LSUSB_PID_DATA1);
        }
    } else if (action == LSUSB_SETUP_DATA_OUT) {
        if (wLength == 0U) {
            ep0_state = EP0_STATUS_IN;
            ep0_stage_zlp(LSUSB_PID_DATA1);
        } else {
            ep0_out_rem      = wLength;
            ep0_toggle       = LSUSB_PID_DATA1;
            ep0_state        = EP0_DATA_OUT;
            lsusb_ep0_tx_len = 0;
        }
    } else {
        ep0_state        = EP0_IDLE;
        lsusb_ep0_tx_len = LSUSB_TX_STALL;
    }
}

static void handle_ep0_out(uint8_t pid, const uint8_t *payload, uint8_t payload_len) {
    if (ep0_state == EP0_STATUS_OUT || ep0_state == EP0_DATA_IN) {
        /* Status OUT (or early host termination of IN stage) completes transfer */
        ep0_state        = EP0_IDLE;
        lsusb_ep0_tx_len = 0;
        return;
    }

    if (ep0_state != EP0_DATA_OUT) {
        return;
    }

    /* Drop duplicate retransmitted packet if toggle does not match */
    if (pid != ep0_toggle) {
        return;
    }
    ep0_toggle ^= (LSUSB_PID_DATA0 ^ LSUSB_PID_DATA1);

    uint8_t chunk = (payload_len > ep0_out_rem) ? (uint8_t)ep0_out_rem : payload_len;
    ep0_out_rem -= chunk;

    uint8_t is_last = (ep0_out_rem == 0U || payload_len < 8U) ? 1U : 0U;
    lsusb_on_out_data(payload, chunk, is_last);

    if (is_last) {
        ep0_state = EP0_STATUS_IN;
        ep0_stage_zlp(LSUSB_PID_DATA1);
    }
}

/* --------------------------------------------------------------------------
 * Public API Implementation
 * -------------------------------------------------------------------------- */
void lsusb_init(void) {
    lsusb_reset_state();
#ifdef __AVR__
    /* High-Z inputs; external 1.5k pull-up on D- holds Low-Speed J idle */
    LSUSB_DDR  &= (uint8_t)~LSUSB_MASK;
    LSUSB_PORT &= (uint8_t)~LSUSB_MASK;
    /* Enable pin-change interrupt on D+ (only fires on J->K packet start,
     * never on Keep-Alive SE0 or Bus Reset where D+ stays 0). */
    PCMSK |= (uint8_t)(1U << LSUSB_DPLUS_BIT);
    GIFR   = (uint8_t)(1U << PCIF);
    GIMSK |= (uint8_t)(1U << PCIE);
#endif
}

void lsusb_disconnect(void) {
#ifdef __AVR__
    GIMSK      &= (uint8_t)~(1U << PCIE);
    LSUSB_PORT &= (uint8_t)~LSUSB_MASK;
    LSUSB_DDR  |= (uint8_t)LSUSB_MASK; /* Drive SE0 */
#endif
    lsusb_reset_state();
}

void lsusb_connect(void) {
    lsusb_reset_state();
#ifdef __AVR__
    LSUSB_DDR  &= (uint8_t)~LSUSB_MASK;
    LSUSB_PORT &= (uint8_t)~LSUSB_MASK;
    GIFR        = (uint8_t)(1U << PCIF);
    GIMSK      |= (uint8_t)(1U << PCIE);
#endif
}

uint8_t lsusb_ep1_ready(void) {
    if (lsusb_ep1_tx_acked) {
        lsusb_ep1_tx_acked = 0;
        ep1_toggle ^= (LSUSB_PID_DATA0 ^ LSUSB_PID_DATA1);
    }
    return (lsusb_ep1_tx_len == 0U) ? 1U : 0U;
}

void lsusb_ep1_send(const uint8_t *data, uint8_t len) {
    if (!lsusb_ep1_ready()) {
        return;
    }
    if (len > 8U) {
        len = 8U;
    }
    stage_tx_packet(lsusb_ep1_tx_buf, &lsusb_ep1_tx_len, ep1_toggle, data, len);
}

void lsusb_poll(void) {
#ifdef __AVR__
    /* Detect sustained SE0 (> 2.5 us -> USB bus reset; ignore 1.33 us keep-alive) */
    if ((LSUSB_PIN & LSUSB_MASK) == 0U) {
        uint8_t se0_cnt = 0;
        while ((LSUSB_PIN & LSUSB_MASK) == 0U) {
            if (++se0_cnt >= 64U) {
                /* Confirmed bus reset: wait for SE0 release while feeding WDT */
                uint8_t sreg = SREG;
                cli();
                while ((LSUSB_PIN & LSUSB_MASK) == 0U) {
                    wdt_reset();
                }
                lsusb_reset_state();
                lsusb_calibrate_osccal();
                GIFR = (uint8_t)(1U << PCIF);
                SREG = sreg;
                return;
            }
        }
    }
#endif

    /* 1. Process EP1 IN ACK (flip data toggle) */
    if (lsusb_ep1_tx_acked) {
        lsusb_ep1_tx_acked = 0;
        ep1_toggle ^= (LSUSB_PID_DATA0 ^ LSUSB_PID_DATA1);
    }

    /* 2. Process EP0 IN ACK (stage next chunk / ZLP / apply SET_ADDRESS) */
    if (lsusb_ep0_tx_acked) {
        lsusb_ep0_tx_acked = 0;
        if (ep0_state == EP0_STATUS_IN) {
            if (lsusb_pending_addr & 0x80U) {
                lsusb_dev_addr     = (uint8_t)(lsusb_pending_addr & 0x7FU);
                lsusb_pending_addr = 0;
            }
            ep0_state = EP0_IDLE;
        } else if (ep0_state == EP0_DATA_IN) {
            if (ep0_in_rem > 0U) {
                ep0_stage_next_in_chunk();
            } else if (ep0_in_zlp) {
                ep0_in_zlp = 0;
                ep0_stage_zlp(ep0_toggle);
                ep0_toggle ^= (LSUSB_PID_DATA0 ^ LSUSB_PID_DATA1);
            } else {
                ep0_state = EP0_STATUS_OUT;
            }
        }
    }

    /* 3. Process received SETUP / OUT data message handed off by ISR.
     *    Do NOT disable interrupts while copying (a 50-cycle cli() can delay PCINT0
     *    past SYNC). Fast-path 0-byte Status OUT immediately, and copy SETUP/OUT
     *    before clearing lsusb_rx_pending. */
    if (lsusb_rx_pending) {
        uint8_t len   = lsusb_rx_msg_len;
        uint8_t token = lsusb_rx_msg_token;
        uint8_t pid   = lsusb_rx_msg[0];
        if (token == LSUSB_PID_OUT && len == 3U &&
            lsusb_rx_msg[1] == 0U && lsusb_rx_msg[2] == 0U) {
            lsusb_rx_pending = 0;
            handle_ep0_out(pid, NULL, 0U);
        } else {
            uint8_t msg[LSUSB_RX_BUF_SIZE];
            if (len > LSUSB_RX_BUF_SIZE) {
                len = LSUSB_RX_BUF_SIZE;
            }
            for (uint8_t i = 0; i < len; i++) {
                msg[i] = lsusb_rx_msg[i];
            }
            lsusb_rx_pending = 0;
            if (len >= 3U) {
                uint8_t  payload_len = (uint8_t)(len - 3U);
                uint16_t rx_crc      = (uint16_t)msg[len - 2U] |
                                       ((uint16_t)msg[len - 1U] << 8);
                uint16_t calc_crc    = lsusb_crc16(&msg[1], payload_len);

                if (rx_crc == calc_crc) {
                    if (token == LSUSB_PID_SETUP && pid == LSUSB_PID_DATA0 &&
                        payload_len == 8U) {
                        handle_setup(&msg[1]);
                    } else if (token == LSUSB_PID_OUT &&
                               (pid == LSUSB_PID_DATA0 || pid == LSUSB_PID_DATA1)) {
                        handle_ep0_out(pid, &msg[1], payload_len);
                    }
                }
            }
        }
    }
}

/* --------------------------------------------------------------------------
 * Host-Only Packet Simulation Entry Point (mirrors AVR ISR + lsusb_poll)
 * -------------------------------------------------------------------------- */
#ifndef __AVR__
static void copy_bytes(uint8_t *dst, const uint8_t *src, uint8_t n) {
    for (uint8_t i = 0; i < n; i++) {
        dst[i] = src[i];
    }
}

uint8_t lsusb_handle_packet(const uint8_t *rx, uint8_t rx_len,
                            uint8_t *tx_out, uint8_t *tx_len) {
    *tx_len = 0;
    if (rx == NULL || rx_len == 0U || rx_len > LSUSB_RX_BUF_SIZE) {
        return 0;
    }

    uint8_t pid = rx[0];
    uint8_t responded = 0;

    if (pid == LSUSB_PID_SETUP || pid == LSUSB_PID_OUT || pid == LSUSB_PID_IN) {
        if (rx_len != 3U) {
            return 0;
        }
        uint16_t data11 = (uint16_t)rx[1] | ((uint16_t)(rx[2] & 0x07U) << 8);
        uint8_t  rx_crc = (uint8_t)(rx[2] >> 3);
        if (lsusb_crc5(data11) != rx_crc) {
            return 0;
        }
        uint8_t addr = (uint8_t)(data11 & 0x7FU);
        uint8_t ep   = (uint8_t)((data11 >> 7) & 0x0FU);
        if (addr != lsusb_dev_addr) {
            lsusb_active_token = 0;
            return 0;
        }
        lsusb_active_token = pid;
        lsusb_active_ep    = ep;

        if (pid == LSUSB_PID_IN) {
            if (ep == 0U) {
                if (lsusb_ep0_tx_len == 0U) {
                    tx_out[0] = LSUSB_PID_NAK;
                    *tx_len   = 1;
                } else if (lsusb_ep0_tx_len == LSUSB_TX_STALL) {
                    tx_out[0] = LSUSB_PID_STALL;
                    *tx_len   = 1;
                } else {
                    copy_bytes(tx_out, lsusb_ep0_tx_buf, lsusb_ep0_tx_len);
                    *tx_len = lsusb_ep0_tx_len;
                }
                responded = 1;
            } else if (ep == 1U) {
                if (lsusb_ep1_tx_len == 0U) {
                    tx_out[0] = LSUSB_PID_NAK;
                    *tx_len   = 1;
                } else {
                    copy_bytes(tx_out, lsusb_ep1_tx_buf, lsusb_ep1_tx_len);
                    *tx_len = lsusb_ep1_tx_len;
                }
                responded = 1;
            } else {
                tx_out[0] = LSUSB_PID_STALL;
                *tx_len   = 1;
                responded = 1;
            }
        }
    } else if (pid == LSUSB_PID_DATA0 || pid == LSUSB_PID_DATA1) {
        if (lsusb_active_token != LSUSB_PID_SETUP &&
            lsusb_active_token != LSUSB_PID_OUT) {
            return 0;
        }
        if (rx_len < 3U) {
            return 0;
        }
        uint8_t  payload_len = (uint8_t)(rx_len - 3U);
        uint16_t rx_crc      = (uint16_t)rx[rx_len - 2U] |
                               ((uint16_t)rx[rx_len - 1U] << 8);
        if (lsusb_crc16(&rx[1], payload_len) != rx_crc) {
            /* Bad CRC16: silently ignore per USB 1.1 */
            lsusb_active_token = 0;
            return 0;
        }
        if (lsusb_active_token == LSUSB_PID_OUT && lsusb_rx_pending) {
            tx_out[0] = LSUSB_PID_NAK;
            *tx_len   = 1;
            responded = 1;
        } else {
            if (lsusb_active_token == LSUSB_PID_SETUP) {
                lsusb_ep0_tx_len   = 0;
                lsusb_pending_addr = 0;
            }
            copy_bytes(lsusb_rx_msg, rx, rx_len);
            lsusb_rx_msg_len   = rx_len;
            lsusb_rx_msg_token = lsusb_active_token;
            lsusb_rx_pending   = 1;
            lsusb_active_token = 0;

            tx_out[0] = LSUSB_PID_ACK;
            *tx_len   = 1;
            responded = 1;
        }
    } else if (pid == LSUSB_PID_ACK) {
        if (lsusb_active_token == LSUSB_PID_IN) {
            if (lsusb_active_ep == 0U) {
                lsusb_ep0_tx_len   = 0;
                lsusb_ep0_tx_acked = 1;
                if (lsusb_pending_addr & 0x80U) {
                    lsusb_dev_addr     = (uint8_t)(lsusb_pending_addr & 0x7FU);
                    lsusb_pending_addr = 0;
                }
            } else if (lsusb_active_ep == 1U) {
                lsusb_ep1_tx_len   = 0;
                lsusb_ep1_tx_acked = 1;
            }
            lsusb_active_token = 0;
        }
    }

    lsusb_poll();
    return responded;
}
#endif
