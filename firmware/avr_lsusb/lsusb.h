/*
 * avr_lsusb — Clean-room ATtiny85 USB 1.1 Low-Speed (1.5 Mbps @ 16.5 MHz) stack
 *
 * Public API, pin configuration macros, USB 1.1 PIDs, and host-testable hooks.
 */
#ifndef LSUSB_H
#define LSUSB_H

#ifndef __ASSEMBLER__
#include <stdint.h>
#endif

/* --------------------------------------------------------------------------
 * Pin & Port Configuration (ATtiny85 PORTB defaults, overridable via -D)
 * -------------------------------------------------------------------------- */
#ifndef LSUSB_PORT
#define LSUSB_PORT PORTB
#endif
#ifndef LSUSB_DDR
#define LSUSB_DDR DDRB
#endif
#ifndef LSUSB_PIN
#define LSUSB_PIN PINB
#endif
#ifndef LSUSB_DMINUS_BIT
#define LSUSB_DMINUS_BIT 3
#endif
#ifndef LSUSB_DPLUS_BIT
#define LSUSB_DPLUS_BIT 4
#endif

#define LSUSB_MASK    ((1 << LSUSB_DMINUS_BIT) | (1 << LSUSB_DPLUS_BIT))
#define LSUSB_J_STATE (1 << LSUSB_DMINUS_BIT)
#define LSUSB_K_STATE (1 << LSUSB_DPLUS_BIT)

/* --------------------------------------------------------------------------
 * USB 1.1 Packet Identifiers (PIDs, including 4-bit complement in high nibble)
 * -------------------------------------------------------------------------- */
#define LSUSB_PID_OUT   0xE1
#define LSUSB_PID_IN    0x69
#define LSUSB_PID_SETUP 0x2D

#define LSUSB_PID_DATA0 0xC3
#define LSUSB_PID_DATA1 0x4B

#define LSUSB_PID_ACK   0xD2
#define LSUSB_PID_NAK   0x5A
#define LSUSB_PID_STALL 0x1E

/* Internal TX length sentinel for STALL on EP0 */
#define LSUSB_TX_STALL  0xFF

/* Buffer sizes */
#define LSUSB_RX_BUF_SIZE 12
#define LSUSB_TX_BUF_SIZE 11

/* --------------------------------------------------------------------------
 * Public C API (matches clean-room-lsusb.md §4.3)
 * -------------------------------------------------------------------------- */
#define LSUSB_SETUP_STALL    0
#define LSUSB_SETUP_REPLY    1
#define LSUSB_SETUP_DATA_OUT 2

#ifndef __ASSEMBLER__

#ifdef __cplusplus
extern "C" {
#endif

void    lsusb_init(void);
void    lsusb_poll(void);
void    lsusb_disconnect(void);
void    lsusb_connect(void);
uint8_t lsusb_ep1_ready(void);
void    lsusb_ep1_send(const uint8_t *data, uint8_t len); /* len <= 8 */

/* Application callbacks (implemented by firmware / host test harness) */
uint8_t lsusb_on_setup(const uint8_t setup[8], const uint8_t **reply, uint16_t *reply_len);
void    lsusb_on_out_data(const uint8_t *data, uint8_t len, uint8_t is_last);

/* --------------------------------------------------------------------------
 * Shared ISR / Protocol Engine State (defined in lsusb_proto.c)
 * -------------------------------------------------------------------------- */
extern uint8_t          lsusb_rx_buf[LSUSB_RX_BUF_SIZE];
extern volatile uint8_t lsusb_rx_len;

extern uint8_t          lsusb_rx_msg[LSUSB_RX_BUF_SIZE];
extern volatile uint8_t lsusb_rx_msg_len;
extern volatile uint8_t lsusb_rx_msg_token;
extern volatile uint8_t lsusb_rx_pending;

extern volatile uint8_t lsusb_active_token;
extern volatile uint8_t lsusb_active_ep;

extern volatile uint8_t lsusb_dev_addr;
extern volatile uint8_t lsusb_pending_addr;

extern uint8_t          lsusb_ep0_tx_buf[LSUSB_TX_BUF_SIZE];
extern volatile uint8_t lsusb_ep0_tx_len;
extern volatile uint8_t lsusb_ep0_tx_acked;

extern uint8_t          lsusb_ep1_tx_buf[LSUSB_TX_BUF_SIZE];
extern volatile uint8_t lsusb_ep1_tx_len;
extern volatile uint8_t lsusb_ep1_tx_acked;

#ifdef __AVR__
/* Physical layer assembly routines (lsusb_phy.S) */
void lsusb_tx_packet(const uint8_t *buf, uint8_t len);
void lsusb_calibrate_osccal(void);
#endif

/* --------------------------------------------------------------------------
 * Internal / Host-Testable Hooks
 * -------------------------------------------------------------------------- */
uint8_t  lsusb_crc5(uint16_t data11);
uint16_t lsusb_crc16(const uint8_t *data, uint8_t len);
void     lsusb_reset_state(void);

#ifndef __AVR__
/*
 * Simulate reception of one complete USB packet (PID + payload + CRC)
 * from the host. Validates CRC5/CRC16, runs the ISR turnaround logic,
 * and invokes lsusb_poll().
 *
 * Returns 1 if the device responded with a packet in tx_out (with *tx_len
 * bytes), or 0 if the device remained silent (e.g. token for another address,
 * CRC error, or host ACK).
 */
uint8_t lsusb_handle_packet(const uint8_t *rx, uint8_t rx_len,
                            uint8_t *tx_out, uint8_t *tx_len);
#endif

#ifdef __cplusplus
}
#endif

#endif /* !__ASSEMBLER__ */
#endif /* LSUSB_H */
