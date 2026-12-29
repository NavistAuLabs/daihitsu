/*
 * Host unit & protocol simulation test suite for avr_lsusb.
 *
 * Build & run:
 *   clang -Wall -Wextra -Werror -I firmware/avr_lsusb \
 *         firmware/avr_lsusb/lsusb_proto.c firmware/avr_lsusb/test_lsusb.c \
 *         -o /tmp/test_lsusb && /tmp/test_lsusb
 */
#include "lsusb.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* ==========================================================================
 * Mock Application Callbacks & Descriptors
 * ========================================================================== */
static const uint8_t mock_dev_desc[18] = {
    18, 0x01, 0x10, 0x01, 0x00, 0x00, 0x00, 8,
    0xC0, 0x16, 0xDB, 0x27, 0x00, 0x01, 1, 2, 0, 1
};

/* Exact 16-byte descriptor to exercise ZLP when wLength > 16 */
static const uint8_t mock_cfg_desc_16[16] = {
    9, 0x02, 16, 0, 1, 1, 0, 0x80, 50,
    7, 0x05, 0x81, 0x03, 8, 0, 10
};

static const uint8_t mock_vendor_status[4] = { 0xDE, 0xAD, 0xBE, 0xEF };

#define REQ_TYPE   0x01
#define REQ_LED    0x02
#define REQ_STATUS 0x03

static uint8_t  out_capture[32];
static uint8_t  out_capture_len;
static uint8_t  out_chunks_seen;
static uint8_t  out_last_seen;
static uint8_t  last_vendor_req;

uint8_t lsusb_on_setup(const uint8_t setup[8], const uint8_t **reply, uint16_t *reply_len) {
    uint8_t bmRequestType = setup[0];
    uint8_t bRequest      = setup[1];
    uint8_t desc_type     = setup[3];

    if ((bmRequestType & 0x60U) == 0x00U && bRequest == 0x06U) {
        if (desc_type == 0x01U) {
            *reply     = mock_dev_desc;
            *reply_len = sizeof(mock_dev_desc);
            return LSUSB_SETUP_REPLY;
        }
        if (desc_type == 0x02U) {
            *reply     = mock_cfg_desc_16;
            *reply_len = sizeof(mock_cfg_desc_16);
            return LSUSB_SETUP_REPLY;
        }
        return LSUSB_SETUP_STALL;
    }

    if ((bmRequestType & 0x60U) == 0x40U) {
        /* Vendor requests */
        last_vendor_req = bRequest;
        if (bRequest == REQ_TYPE || bRequest == REQ_LED) {
            out_capture_len = 0;
            out_chunks_seen = 0;
            out_last_seen   = 0;
            return LSUSB_SETUP_DATA_OUT;
        }
        if (bRequest == REQ_STATUS) {
            *reply     = mock_vendor_status;
            *reply_len = sizeof(mock_vendor_status);
            return LSUSB_SETUP_REPLY;
        }
    }

    return LSUSB_SETUP_STALL;
}

void lsusb_on_out_data(const uint8_t *data, uint8_t len, uint8_t is_last) {
    assert(out_capture_len + len <= sizeof(out_capture));
    memcpy(&out_capture[out_capture_len], data, len);
    out_capture_len = (uint8_t)(out_capture_len + len);
    out_chunks_seen++;
    if (is_last) {
        out_last_seen = 1;
    }
}

/* ==========================================================================
 * Packet Builder Helpers
 * ========================================================================== */
static void build_token(uint8_t out[3], uint8_t pid, uint8_t addr, uint8_t ep) {
    uint16_t d11 = (uint16_t)(addr & 0x7FU) | ((uint16_t)(ep & 0x0FU) << 7);
    uint8_t  crc = lsusb_crc5(d11);
    out[0] = pid;
    out[1] = (uint8_t)(d11 & 0xFFU);
    out[2] = (uint8_t)(((d11 >> 8) & 0x07U) | (crc << 3));
}

static uint8_t build_data(uint8_t out[11], uint8_t pid, const uint8_t *payload, uint8_t len) {
    assert(len <= 8);
    out[0] = pid;
    if (len > 0) {
        memcpy(&out[1], payload, len);
    }
    uint16_t crc = lsusb_crc16(payload, len);
    out[1 + len] = (uint8_t)(crc & 0xFFU);
    out[2 + len] = (uint8_t)(crc >> 8);
    return (uint8_t)(len + 3U);
}

static void assert_valid_data_packet(const uint8_t *pkt, uint8_t len, uint8_t expected_pid) {
    assert(len >= 3 && len <= 11);
    assert(pkt[0] == expected_pid);
    uint8_t  payload_len = (uint8_t)(len - 3U);
    uint16_t rx_crc      = (uint16_t)pkt[len - 2U] | ((uint16_t)pkt[len - 1U] << 8);
    uint16_t calc_crc    = lsusb_crc16(&pkt[1], payload_len);
    assert(rx_crc == calc_crc);
}

/* ==========================================================================
 * Test 1: CRC5 & CRC16 against Official USB 1.1 Test Vectors
 * ========================================================================== */
static void test_crc_vectors(void) {
    /* USB 1.1 §8.3.5 / USB-IF CRC5 vectors (LSB-first wire order) */
    assert(lsusb_crc5(0x000) == 0x02); /* addr=0, ep=0 -> wire 0x00, 0x10 */
    assert(lsusb_crc5(0x53A) == 0x07); /* addr=0x3A, ep=0x0A (MSB-first 0x1C -> LSB-first 0x07) */
    assert(lsusb_crc5(0x715) == 0x1D); /* addr=0x15, ep=0x0E (MSB-first 0x17 -> LSB-first 0x1D) */
    assert(lsusb_crc5(0x02A) == 0x0A); /* addr=0x2A, ep=0x00 */
    assert(lsusb_crc5(0x15E) == 0x0E); /* addr=0x5E, ep=0x02 */

    /* Verify CRC5 residual (0x0C raw before final XOR) across all 2048 11-bit values */
    for (uint16_t d = 0; d < 2048; d++) {
        uint8_t c5 = lsusb_crc5(d);
        uint8_t rem = 0x1F;
        uint16_t full = (uint16_t)(d | ((uint16_t)c5 << 11));
        for (int i = 0; i < 16; i++) {
            uint8_t bit = (uint8_t)((rem ^ (uint8_t)full) & 1U);
            rem >>= 1;
            if (bit) {
                rem ^= 0x14U;
            }
            full >>= 1;
        }
        assert(rem == 0x06); /* USB 1.1 §8.3.5.1 exact residual (MSB-first 0x0C reflected -> 0x06) */
    }

    /* USB 1.1 CRC16 vectors */
    assert(lsusb_crc16(NULL, 0) == 0x0000); /* ZLP CRC16 is 0x0000 */

    const uint8_t get_dev_setup[8] = { 0x80, 0x06, 0x00, 0x01, 0x00, 0x00, 0x40, 0x00 };
    assert(lsusb_crc16(get_dev_setup, 8) == 0x94DD);

    /* Residual check: lsusb_crc16(payload + crc_lo + crc_hi) == 0x4FFE (0xB001 ^ 0xFFFF) */
    uint8_t pkt[10];
    memcpy(pkt, get_dev_setup, 8);
    uint16_t c16 = lsusb_crc16(get_dev_setup, 8);
    pkt[8] = (uint8_t)(c16 & 0xFFU);
    pkt[9] = (uint8_t)(c16 >> 8);
    assert(lsusb_crc16(pkt, 10) == 0x4FFE);

    const uint8_t sample2[4] = { 0x12, 0x34, 0x56, 0x78 };
    c16 = lsusb_crc16(sample2, 4);
    memcpy(pkt, sample2, 4);
    pkt[4] = (uint8_t)(c16 & 0xFFU);
    pkt[5] = (uint8_t)(c16 >> 8);
    assert(lsusb_crc16(pkt, 6) == 0x4FFE);

    printf("[PASS] test_crc_vectors (CRC5 all 2048 residuals + CRC16 USB 1.1 vectors)\n");
}

/* ==========================================================================
 * Test 2: Software NRZI + Bit-Stuffing / Unstuffing Round-Trip
 * ========================================================================== */
enum { LINE_SE0 = 0, LINE_J = 1, LINE_K = 2 };

static uint16_t nrzi_encode_packet(const uint8_t *bytes, uint8_t len, uint8_t *wire, uint16_t cap) {
    uint16_t pos = 0;
    uint8_t  state = LINE_J;
    uint8_t  ones = 0;

    /* SYNC: 00000001 LSB-first -> K J K J K J K K */
    const uint8_t sync_bits[8] = { 0, 0, 0, 0, 0, 0, 0, 1 };
    for (int i = 0; i < 8; i++) {
        if (sync_bits[i] == 0) {
            state = (state == LINE_J) ? LINE_K : LINE_J;
        }
        assert(pos < cap);
        wire[pos++] = state;
    }

    /* Payload bytes LSB-first with NRZI + bit-stuffing after 6 consecutive '1's */
    for (uint8_t i = 0; i < len; i++) {
        uint8_t b = bytes[i];
        for (int bit = 0; bit < 8; bit++) {
            uint8_t v = (uint8_t)((b >> bit) & 1U);
            if (v == 1U) {
                assert(pos < cap);
                wire[pos++] = state;
                if (++ones == 6U) {
                    state = (state == LINE_J) ? LINE_K : LINE_J;
                    assert(pos < cap);
                    wire[pos++] = state; /* Forced '0' stuff bit */
                    ones = 0;
                }
            } else {
                state = (state == LINE_J) ? LINE_K : LINE_J;
                assert(pos < cap);
                wire[pos++] = state;
                ones = 0;
            }
        }
    }

    /* EOP: SE0, SE0, J */
    assert(pos + 3 <= cap);
    wire[pos++] = LINE_SE0;
    wire[pos++] = LINE_SE0;
    wire[pos++] = LINE_J;
    return pos;
}

static int nrzi_decode_packet(const uint8_t *wire, uint16_t wire_len, uint8_t *out, uint8_t out_cap) {
    /* 1. Sync on K,K end-of-SYNC */
    uint16_t i = 0;
    uint8_t  prev = LINE_J;
    int      synced = 0;
    while (i < wire_len) {
        if (wire[i] == LINE_SE0) {
            return -1;
        }
        if (prev == LINE_K && wire[i] == LINE_K) {
            i++;
            synced = 1;
            break;
        }
        prev = wire[i++];
    }
    if (!synced) {
        return -1;
    }

    /* 2. Decode NRZI + unstuff until SE0 EOP */
    uint8_t cur_byte = 0;
    uint8_t bit_idx  = 0;
    uint8_t out_len  = 0;
    uint8_t ones     = 0;

    while (i < wire_len) {
        uint8_t s = wire[i++];
        if (s == LINE_SE0) {
            if (bit_idx != 0) {
                return -2; /* Framing error: EOP mid-byte */
            }
            return (int)out_len;
        }
        uint8_t bit = (s == prev) ? 1U : 0U;
        prev = s;

        if (ones == 6U) {
            if (bit != 0U) {
                return -3; /* Bit-stuff error: 7 consecutive '1's */
            }
            ones = 0;
            continue; /* Discard stuffed '0' */
        }

        if (bit == 1U) {
            cur_byte |= (uint8_t)(1U << bit_idx);
            ones++;
        } else {
            ones = 0;
        }

        if (++bit_idx == 8U) {
            if (out_len >= out_cap) {
                return -4;
            }
            out[out_len++] = cur_byte;
            cur_byte = 0;
            bit_idx  = 0;
        }
    }
    return -5; /* Missing EOP */
}

static void test_nrzi_bitstuff(void) {
    uint8_t wire[256];
    uint8_t decoded[16];

    /* Case A: 6+ consecutive 1s including at very end of packet (0xFF, 0xFF) */
    const uint8_t pkt_ones[4] = { LSUSB_PID_DATA0, 0xFF, 0x3F, 0xFC };
    uint16_t wlen = nrzi_encode_packet(pkt_ones, sizeof(pkt_ones), wire, sizeof(wire));
    /* Verify SYNC is K,J,K,J,K,J,K,K */
    assert(wire[0] == LINE_K && wire[1] == LINE_J && wire[6] == LINE_K && wire[7] == LINE_K);
    /* Verify EOP is SE0,SE0,J */
    assert(wire[wlen - 3] == LINE_SE0 && wire[wlen - 2] == LINE_SE0 && wire[wlen - 1] == LINE_J);
    /* Verify stuffed bits were actually inserted (> 8 SYNC + 32 data + 3 EOP = 43) */
    assert(wlen > 43);

    int dlen = nrzi_decode_packet(wire, wlen, decoded, sizeof(decoded));
    assert(dlen == (int)sizeof(pkt_ones));
    assert(memcmp(decoded, pkt_ones, sizeof(pkt_ones)) == 0);

    /* Case B: 6 consecutive 1s at the very last 6 bits before EOP */
    const uint8_t pkt_tail[2] = { LSUSB_PID_DATA1, 0xFC }; /* bits 2..7 are six '1's */
    wlen = nrzi_encode_packet(pkt_tail, sizeof(pkt_tail), wire, sizeof(wire));
    assert(wlen == 8 + 16 + 1 + 3); /* Exactly 1 stuffed bit before EOP */
    dlen = nrzi_decode_packet(wire, wlen, decoded, sizeof(decoded));
    assert(dlen == 2 && memcmp(decoded, pkt_tail, 2) == 0);

    /* Case C: Corrupt stuffed bit to create 7 consecutive '1's -> must fail with -3 */
    wire[8 + 16] = wire[8 + 15]; /* Remove transition on stuff bit */
    dlen = nrzi_decode_packet(wire, wlen, decoded, sizeof(decoded));
    assert(dlen == -3);

    printf("[PASS] test_nrzi_bitstuff (SYNC, EOP, 6+ ones, tail stuff, error detection)\n");
}

/* ==========================================================================
 * Test 3: Full USB Enumeration Sequence
 * ========================================================================== */
static void send_setup(uint8_t addr, const uint8_t setup[8]) {
    uint8_t tok[3], data[11], tx[16], tx_len;
    build_token(tok, LSUSB_PID_SETUP, addr, 0);
    assert(lsusb_handle_packet(tok, 3, tx, &tx_len) == 0);

    uint8_t dlen = build_data(data, LSUSB_PID_DATA0, setup, 8);
    assert(lsusb_handle_packet(data, dlen, tx, &tx_len) == 1);
    assert(tx_len == 1 && tx[0] == LSUSB_PID_ACK);
}

static void expect_in_data(uint8_t addr, uint8_t ep, uint8_t expected_pid,
                           uint8_t *payload_out, uint8_t *payload_len_out) {
    uint8_t tok[3], tx[16], tx_len;
    uint8_t ack = LSUSB_PID_ACK;

    build_token(tok, LSUSB_PID_IN, addr, ep);
    assert(lsusb_handle_packet(tok, 3, tx, &tx_len) == 1);
    assert_valid_data_packet(tx, tx_len, expected_pid);

    uint8_t plen = (uint8_t)(tx_len - 3U);
    if (payload_out && plen > 0) {
        memcpy(payload_out, &tx[1], plen);
    }
    if (payload_len_out) {
        *payload_len_out = plen;
    }

    assert(lsusb_handle_packet(&ack, 1, tx, &tx_len) == 0);
}

static void send_status_out(uint8_t addr) {
    uint8_t tok[3], data[11], tx[16], tx_len;
    build_token(tok, LSUSB_PID_OUT, addr, 0);
    assert(lsusb_handle_packet(tok, 3, tx, &tx_len) == 0);
    uint8_t dlen = build_data(data, LSUSB_PID_DATA1, NULL, 0);
    assert(lsusb_handle_packet(data, dlen, tx, &tx_len) == 1);
    assert(tx_len == 1 && tx[0] == LSUSB_PID_ACK);
}

static void test_enumeration(void) {
    uint8_t tok[3], tx[16], tx_len, buf[24], plen;

    lsusb_init();

    /* 1. GET_DESCRIPTOR(DEVICE) at addr 0 (18 bytes -> 8 + 8 + 2, DATA1/DATA0/DATA1) */
    const uint8_t get_dev[8] = { 0x80, 0x06, 0x00, 0x01, 0x00, 0x00, 18, 0x00 };
    send_setup(0, get_dev);
    expect_in_data(0, 0, LSUSB_PID_DATA1, &buf[0], &plen);
    assert(plen == 8);
    expect_in_data(0, 0, LSUSB_PID_DATA0, &buf[8], &plen);
    assert(plen == 8);
    expect_in_data(0, 0, LSUSB_PID_DATA1, &buf[16], &plen);
    assert(plen == 2);
    assert(memcmp(buf, mock_dev_desc, 18) == 0);
    send_status_out(0);

    /* 2. SET_ADDRESS(5): MUST NOT apply address until Status IN ACK completes! */
    const uint8_t set_addr[8] = { 0x00, 0x05, 5, 0x00, 0x00, 0x00, 0x00, 0x00 };
    send_setup(0, set_addr);

    /* Before Status IN completes: addr 5 MUST be ignored, addr 0 MUST respond */
    build_token(tok, LSUSB_PID_IN, 5, 0);
    assert(lsusb_handle_packet(tok, 3, tx, &tx_len) == 0);
    assert(lsusb_dev_addr == 0);

    /* Status IN at addr 0 -> DATA1 ZLP + ACK -> now addr 5 takes effect! */
    expect_in_data(0, 0, LSUSB_PID_DATA1, NULL, &plen);
    assert(plen == 0);
    assert(lsusb_dev_addr == 5);

    /* Old addr 0 must now be ignored */
    build_token(tok, LSUSB_PID_IN, 0, 0);
    assert(lsusb_handle_packet(tok, 3, tx, &tx_len) == 0);

    /* 3. GET_DESCRIPTOR(CONFIGURATION) at addr 5: 16 bytes with wLength=64 -> 8 + 8 + ZLP! */
    const uint8_t get_cfg[8] = { 0x80, 0x06, 0x00, 0x02, 0x00, 0x00, 64, 0x00 };
    send_setup(5, get_cfg);
    expect_in_data(5, 0, LSUSB_PID_DATA1, &buf[0], &plen);
    assert(plen == 8);
    expect_in_data(5, 0, LSUSB_PID_DATA0, &buf[8], &plen);
    assert(plen == 8);
    expect_in_data(5, 0, LSUSB_PID_DATA1, NULL, &plen);
    assert(plen == 0); /* Exact ZLP required by USB 1.1 */
    assert(memcmp(buf, mock_cfg_desc_16, 16) == 0);
    send_status_out(5);

    /* 4. GET_STATUS -> {0, 0} */
    const uint8_t get_status[8] = { 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 2, 0x00 };
    send_setup(5, get_status);
    expect_in_data(5, 0, LSUSB_PID_DATA1, buf, &plen);
    assert(plen == 2 && buf[0] == 0 && buf[1] == 0);
    send_status_out(5);

    /* 5. SET_CONFIGURATION(1) & GET_CONFIGURATION -> {1} */
    const uint8_t set_cfg[8] = { 0x00, 0x09, 1, 0x00, 0x00, 0x00, 0x00, 0x00 };
    send_setup(5, set_cfg);
    expect_in_data(5, 0, LSUSB_PID_DATA1, NULL, &plen);
    assert(plen == 0);

    const uint8_t get_cfg_val[8] = { 0x80, 0x08, 0x00, 0x00, 0x00, 0x00, 1, 0x00 };
    send_setup(5, get_cfg_val);
    expect_in_data(5, 0, LSUSB_PID_DATA1, buf, &plen);
    assert(plen == 1 && buf[0] == 1);
    send_status_out(5);

    /* 6. Unsupported descriptor -> STALL */
    const uint8_t bad_desc[8] = { 0x80, 0x06, 0x00, 0x99, 0x00, 0x00, 8, 0x00 };
    send_setup(5, bad_desc);
    build_token(tok, LSUSB_PID_IN, 5, 0);
    assert(lsusb_handle_packet(tok, 3, tx, &tx_len) == 1);
    assert(tx_len == 1 && tx[0] == LSUSB_PID_STALL);

    printf("[PASS] test_enumeration (GET_DESCRIPTOR multi-pkt + ZLP, SET_ADDRESS timing, SET_CFG, STALL)\n");
}

/* ==========================================================================
 * Test 4: Vendor OUT Multi-Packet (REQ_TYPE 12B, REQ_LED 6B) & Vendor IN
 * ========================================================================== */
static void test_vendor_requests(void) {
    uint8_t tok[3], data[11], tx[16], tx_len, plen, buf[8];

    /* Assumes device is enumerated at addr 5 from test_enumeration */
    assert(lsusb_dev_addr == 5);

    /* 1. REQ_TYPE: 12-byte Vendor OUT = 8 bytes (DATA1) + 4 bytes (DATA0) */
    const uint8_t setup_type[8] = { 0x40, REQ_TYPE, 0, 0, 0, 0, 12, 0 };
    const uint8_t payload_12[12] = {'h','e','l','l','o',' ','w','o','r','l','d','!'};
    send_setup(5, setup_type);

    build_token(tok, LSUSB_PID_OUT, 5, 0);
    assert(lsusb_handle_packet(tok, 3, tx, &tx_len) == 0);
    uint8_t dlen = build_data(data, LSUSB_PID_DATA1, &payload_12[0], 8);
    assert(lsusb_handle_packet(data, dlen, tx, &tx_len) == 1);
    assert(tx_len == 1 && tx[0] == LSUSB_PID_ACK);
    assert(out_chunks_seen == 1 && out_last_seen == 0);

    build_token(tok, LSUSB_PID_OUT, 5, 0);
    assert(lsusb_handle_packet(tok, 3, tx, &tx_len) == 0);
    dlen = build_data(data, LSUSB_PID_DATA0, &payload_12[8], 4);
    assert(lsusb_handle_packet(data, dlen, tx, &tx_len) == 1);
    assert(tx_len == 1 && tx[0] == LSUSB_PID_ACK);
    assert(out_chunks_seen == 2 && out_last_seen == 1);
    assert(out_capture_len == 12 && memcmp(out_capture, payload_12, 12) == 0);

    /* Status IN ZLP */
    expect_in_data(5, 0, LSUSB_PID_DATA1, NULL, &plen);
    assert(plen == 0);

    /* 2. REQ_LED: 6-byte Vendor OUT = 1 packet (DATA1) */
    const uint8_t setup_led[8] = { 0x40, REQ_LED, 0, 0, 0, 0, 6, 0 };
    const uint8_t led_rgb[6]   = { 0xFF, 0x00, 0x80, 0x10, 0x20, 0x30 };
    send_setup(5, setup_led);

    build_token(tok, LSUSB_PID_OUT, 5, 0);
    assert(lsusb_handle_packet(tok, 3, tx, &tx_len) == 0);
    dlen = build_data(data, LSUSB_PID_DATA1, led_rgb, 6);
    assert(lsusb_handle_packet(data, dlen, tx, &tx_len) == 1);
    assert(tx_len == 1 && tx[0] == LSUSB_PID_ACK);
    assert(out_chunks_seen == 1 && out_last_seen == 1);
    assert(out_capture_len == 6 && memcmp(out_capture, led_rgb, 6) == 0);

    expect_in_data(5, 0, LSUSB_PID_DATA1, NULL, &plen);
    assert(plen == 0);

    /* 3. REQ_STATUS: 4-byte Vendor IN */
    const uint8_t setup_status[8] = { 0xC0, REQ_STATUS, 0, 0, 0, 0, 4, 0 };
    send_setup(5, setup_status);
    expect_in_data(5, 0, LSUSB_PID_DATA1, buf, &plen);
    assert(plen == 4 && memcmp(buf, mock_vendor_status, 4) == 0);
    send_status_out(5);

    printf("[PASS] test_vendor_requests (REQ_TYPE 12B OUT, REQ_LED 6B OUT, REQ_STATUS 4B IN)\n");
}

/* ==========================================================================
 * Test 5: EP1 IN Interrupt Endpoint (NAK when empty, DATA0/DATA1 toggling)
 * ========================================================================== */
static void test_ep1_interrupt(void) {
    uint8_t tok[3], tx[16], tx_len, buf[8], plen;

    /* Empty -> NAK */
    assert(lsusb_ep1_ready() == 1);
    build_token(tok, LSUSB_PID_IN, 5, 1);
    assert(lsusb_handle_packet(tok, 3, tx, &tx_len) == 1);
    assert(tx_len == 1 && tx[0] == LSUSB_PID_NAK);

    /* Report 1 -> DATA0 */
    const uint8_t rpt1[8] = { 0x02, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00 }; /* Shift+A */
    lsusb_ep1_send(rpt1, 8);
    assert(lsusb_ep1_ready() == 0);

    /* Retry before ACK must resend DATA0 with same payload */
    build_token(tok, LSUSB_PID_IN, 5, 1);
    assert(lsusb_handle_packet(tok, 3, tx, &tx_len) == 1);
    assert_valid_data_packet(tx, tx_len, LSUSB_PID_DATA0);
    assert(memcmp(&tx[1], rpt1, 8) == 0);
    assert(lsusb_ep1_ready() == 0);

    /* Now fetch + ACK */
    expect_in_data(5, 1, LSUSB_PID_DATA0, buf, &plen);
    assert(plen == 8 && memcmp(buf, rpt1, 8) == 0);
    assert(lsusb_ep1_ready() == 1);

    /* Empty again -> NAK */
    build_token(tok, LSUSB_PID_IN, 5, 1);
    assert(lsusb_handle_packet(tok, 3, tx, &tx_len) == 1);
    assert(tx_len == 1 && tx[0] == LSUSB_PID_NAK);

    /* Report 2 -> DATA1 */
    const uint8_t rpt2[8] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }; /* Key up */
    lsusb_ep1_send(rpt2, 8);
    expect_in_data(5, 1, LSUSB_PID_DATA1, buf, &plen);
    assert(plen == 8 && memcmp(buf, rpt2, 8) == 0);
    assert(lsusb_ep1_ready() == 1);

    /* Report 3 -> DATA0 again */
    const uint8_t rpt3[8] = { 0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x00, 0x00 }; /* Enter */
    lsusb_ep1_send(rpt3, 8);
    expect_in_data(5, 1, LSUSB_PID_DATA0, buf, &plen);
    assert(plen == 8 && memcmp(buf, rpt3, 8) == 0);
    assert(lsusb_ep1_ready() == 1);

    printf("[PASS] test_ep1_interrupt (NAK when empty, retry safety, DATA0/DATA1 toggle)\n");
}

int main(void) {
    test_crc_vectors();
    test_nrzi_bitstuff();
    test_enumeration();
    test_vendor_requests();
    test_ep1_interrupt();
    printf("ALL avr_lsusb HOST TESTS PASSED!\n");
    return 0;
}
