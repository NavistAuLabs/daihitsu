/* Standard USB HID boot keyboard descriptors (portable across AVR & TinyUSB). */
#ifndef DAIHITSU_DESCRIPTORS_H
#define DAIHITSU_DESCRIPTORS_H

#include <stdint.h>

#define USB_DESC_DEVICE        0x01
#define USB_DESC_CONFIGURATION 0x02
#define USB_DESC_STRING        0x03
#define USB_DESC_INTERFACE     0x04
#define USB_DESC_ENDPOINT      0x05
#define USB_DESC_HID           0x21
#define USB_DESC_HID_REPORT    0x22

#ifdef __AVR__
#  include <avr/pgmspace.h>
#  define DAIHITSU_PROGMEM PROGMEM
#else
#  define DAIHITSU_PROGMEM
#endif

/* 9 + 9 + 9 + 7 = 34 bytes: one HID boot keyboard interface, one EP1 IN (8 bytes, 10 ms). */
static const uint8_t daihitsu_config_desc[34] DAIHITSU_PROGMEM = {
    /* Configuration descriptor */
    9, USB_DESC_CONFIGURATION, 34, 0,
    1,    /* bNumInterfaces */
    1,    /* bConfigurationValue */
    0,    /* iConfiguration */
    0x80, /* bmAttributes: bus powered */
    50,   /* bMaxPower: 100 mA */

    /* Interface 0: HID Boot Keyboard */
    9, USB_DESC_INTERFACE, 0, 0,
    1,    /* bNumEndpoints */
    0x03, /* bInterfaceClass: HID */
    0x01, /* bInterfaceSubClass: Boot */
    0x01, /* bInterfaceProtocol: Keyboard */
    0,    /* iInterface */

    /* HID descriptor */
    9, USB_DESC_HID, 0x11, 0x01, /* bcdHID 1.11 */
    0x00,                        /* bCountryCode */
    1,                           /* bNumDescriptors */
    USB_DESC_HID_REPORT, 63, 0,  /* wDescriptorLength = 63 */

    /* Endpoint 1 IN (Interrupt, 8 bytes, 10 ms) */
    7, USB_DESC_ENDPOINT, 0x81,
    0x03, /* bmAttributes: Interrupt */
    8, 0, /* wMaxPacketSize = 8 */
    10,   /* bInterval = 10 ms */
};

#endif /* DAIHITSU_DESCRIPTORS_H */
