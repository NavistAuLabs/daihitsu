/* ATtiny85 board HAL for daihitsu (PicoDuino, Digispark, Original Trinket).
 * Uses the clean-room avr_lsusb stack (ZERO V-USB / GPL code).
 */
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/wdt.h>
#include <avr/eeprom.h>
#include <util/delay.h>

#include "daihitsu.h"
#include "lsusb.h"

/* Board LED configurations:
 *   BOARD_PICODUINO : RGB common-anode active-low (R=PB2 Timer1 soft-PWM, G=PB1 OC0B, B=PB0 OC0A)
 *   BOARD_DIGISPARK : Single LED on PB1 (Model A) or PB0 (Model B via LED_SINGLE_PIN=PB0)
 *   BOARD_TRINKET   : Single LED on PB1 (active-high)
 */
#if defined(BOARD_PICODUINO)
#  ifndef LED_ACTIVE_LOW
#    define LED_ACTIVE_LOW 1
#  endif
#  define PIN_R PB2
#  define PIN_G PB1
#  define PIN_B PB0
#  define HAS_RGB_LED 1
#else
#  ifndef LED_SINGLE_PIN
#    define LED_SINGLE_PIN PB1
#  endif
#  ifndef LED_ACTIVE_LOW
#    define LED_ACTIVE_LOW 0
#  endif
#  define HAS_RGB_LED 0
#endif

static void led_pin_off(uint8_t pin) {
    if (LED_ACTIVE_LOW) PORTB |= _BV(pin); else PORTB &= ~_BV(pin);
}

#if HAS_RGB_LED
/* Single-instruction naked Timer1 ISRs for red soft-PWM so USB PCINT jitter stays minimal. */
#  if LED_ACTIVE_LOW
ISR(TIMER1_OVF_vect, ISR_NAKED)   { asm volatile("cbi %0, 2\n reti" :: "I"(_SFR_IO_ADDR(PORTB))); }
ISR(TIMER1_COMPA_vect, ISR_NAKED) { asm volatile("sbi %0, 2\n reti" :: "I"(_SFR_IO_ADDR(PORTB))); }
#  else
ISR(TIMER1_OVF_vect, ISR_NAKED)   { asm volatile("sbi %0, 2\n reti" :: "I"(_SFR_IO_ADDR(PORTB))); }
ISR(TIMER1_COMPA_vect, ISR_NAKED) { asm volatile("cbi %0, 2\n reti" :: "I"(_SFR_IO_ADDR(PORTB))); }
#  endif
#endif

static void board_led_init(void) {
#if HAS_RGB_LED
    DDRB |= _BV(PIN_R) | _BV(PIN_G) | _BV(PIN_B);
    led_pin_off(PIN_R); led_pin_off(PIN_G); led_pin_off(PIN_B);
    TCCR1 = _BV(CS12) | _BV(CS11) | _BV(CS10); /* clk/64 */
#else
    DDRB |= _BV(LED_SINGLE_PIN);
    led_pin_off(LED_SINGLE_PIN);
#endif
    /* Timer0 fast PWM: 16.5 MHz / 64 / 256 = 1007 Hz (TOV0 doubles as 1 ms tick). */
    TCCR0A = _BV(WGM01) | _BV(WGM00);
    TCCR0B = _BV(CS01) | _BV(CS00);
}

void hal_led_write(uint8_t r, uint8_t g, uint8_t b) {
    uint8_t com = LED_ACTIVE_LOW ? 3 : 2;
#if HAS_RGB_LED
    if (b) { OCR0A = b; TCCR0A |= (uint8_t)(com << COM0A0); }
    else   { TCCR0A &= (uint8_t)~(3 << COM0A0); led_pin_off(PIN_B); }
    if (g) { OCR0B = g; TCCR0A |= (uint8_t)(com << COM0B0); }
    else   { TCCR0A &= (uint8_t)~(3 << COM0B0); led_pin_off(PIN_G); }
    if (r == 255) {
        TIMSK &= (uint8_t)~(_BV(TOIE1) | _BV(OCIE1A));
        PORTB = LED_ACTIVE_LOW ? (PORTB & (uint8_t)~_BV(PIN_R)) : (PORTB | _BV(PIN_R));
    } else if (r) {
        OCR1A = r;
        TIMSK |= _BV(TOIE1) | _BV(OCIE1A);
    } else {
        TIMSK &= (uint8_t)~(_BV(TOIE1) | _BV(OCIE1A));
        led_pin_off(PIN_R);
    }
#else
    /* Map RGB brightness to single monochrome LED on PB1 (OC0B) or PB0 (OC0A). */
    uint8_t v = r;
    if (g > v) v = g;
    if (b > v) v = b;
#  if LED_SINGLE_PIN == PB0
    if (v) { OCR0A = v; TCCR0A |= (uint8_t)(com << COM0A0); }
    else   { TCCR0A &= (uint8_t)~(3 << COM0A0); led_pin_off(PB0); }
#  else
    if (v) { OCR0B = v; TCCR0A |= (uint8_t)(com << COM0B0); }
    else   { TCCR0A &= (uint8_t)~(3 << COM0B0); led_pin_off(PB1); }
#  endif
#endif
}

/* ---- EEPROM Identity Storage ---- */
#define EE_MAGIC        0x4b
#define EE_PRODUCT      5
#define EE_MANUFACTURER (6 + DAIHITSU_NAME_MAX)

void hal_nv_load_identity(daihitsu_identity_t *out) {
    if (eeprom_read_byte(0) != EE_MAGIC) {
        out->valid = 0;
        return;
    }
    out->valid = 1;
    out->vid = (uint16_t)eeprom_read_byte((uint8_t *)1) | ((uint16_t)eeprom_read_byte((uint8_t *)2) << 8);
    out->pid = (uint16_t)eeprom_read_byte((uint8_t *)3) | ((uint16_t)eeprom_read_byte((uint8_t *)4) << 8);
    uint8_t n = eeprom_read_byte((uint8_t *)EE_PRODUCT);
    if (n > DAIHITSU_NAME_MAX) n = 0;
    out->product_len = n;
    for (uint8_t i = 0; i < n; i++) out->product[i] = (char)eeprom_read_byte((uint8_t *)(EE_PRODUCT + 1 + i));
    uint8_t m = eeprom_read_byte((uint8_t *)EE_MANUFACTURER);
    if (m > DAIHITSU_NAME_MAX) m = 0;
    out->mfr_len = m;
    for (uint8_t i = 0; i < m; i++) out->mfr[i] = (char)eeprom_read_byte((uint8_t *)(EE_MANUFACTURER + 1 + i));
}

void hal_nv_save_identity(const daihitsu_identity_t *id) {
    uint8_t hdr[4] = {
        (uint8_t)(id->vid & 0xFF), (uint8_t)(id->vid >> 8),
        (uint8_t)(id->pid & 0xFF), (uint8_t)(id->pid >> 8),
    };
    eeprom_update_block(hdr, (void *)1, 4);
    eeprom_update_byte((uint8_t *)EE_PRODUCT, id->product_len);
    eeprom_update_block(id->product, (void *)(EE_PRODUCT + 1), id->product_len);
    eeprom_update_byte((uint8_t *)EE_MANUFACTURER, id->mfr_len);
    eeprom_update_block(id->mfr, (void *)(EE_MANUFACTURER + 1), id->mfr_len);
    eeprom_update_byte(0, EE_MAGIC);
}

void hal_nv_clear_identity(void) {
    eeprom_update_byte(0, 0xFF);
}

/* ---- USB & Bootloader HAL ---- */
uint8_t hal_usb_ep1_ready(void) {
    return lsusb_ep1_ready();
}

void hal_usb_ep1_send(const uint8_t report[8]) {
    lsusb_ep1_send(report, 8);
}

void hal_usb_reconnect(void) {
    lsusb_disconnect();
    for (uint8_t i = 0; i < 250; i++) {
        wdt_reset();
        _delay_ms(2);
    }
    lsusb_connect();
}

void hal_enter_bootloader(void) {
    cli();
    wdt_enable(WDTO_15MS);
    for (;;) {}
}

/* ---- Clean-room avr_lsusb callbacks ---- */
uint8_t lsusb_on_setup(const uint8_t setup[8], const uint8_t **reply, uint16_t *reply_len) {
    return daihitsu_handle_setup(setup, reply, reply_len);
}

void lsusb_on_out_data(const uint8_t *data, uint8_t len, uint8_t is_last) {
    daihitsu_handle_out_data(data, len, is_last);
}

int main(void) {
    MCUSR = 0;
    wdt_enable(WDTO_1S);
    board_led_init();
    daihitsu_init();
    lsusb_init();
    hal_usb_reconnect();
    sei();

    uint16_t boot_ms = 0;
    for (;;) {
        lsusb_poll();
        uint8_t ms = 0;
        if (TIFR & _BV(TOV0)) {
            TIFR = _BV(TOV0);
            ms = 1;
            if (lsusb_dev_addr) {
                boot_ms = 0;
            } else if (boot_ms < 15000) {
                boot_ms++;
            }
        }
        /* Safety net for ENTRY_WATCHDOG micronucleus: if USB fails to enumerate within 15 s,
         * stop feeding WDT so the board resets cleanly back into the bootloader for reflashing. */
        if (lsusb_dev_addr || boot_ms < 15000) {
            wdt_reset();
        }
        daihitsu_tick_ms(ms);
    }
}
