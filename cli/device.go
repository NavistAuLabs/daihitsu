package main

import (
	"errors"
	"fmt"
	"time"

	"github.com/google/gousb"
)

// Vendor requests; see docs/protocol.md.
const (
	reqType   = 1
	reqStatus = 2
	reqAbort  = 3
	reqLED    = 4
	reqBoot   = 5
	reqIdent  = 6

	rtVendorOut = 0x40 // host-to-device, vendor, device
	rtVendorIn  = 0xc0
)

type status struct {
	Version, Free, Queued, HostLEDs uint8
}

type device struct {
	ctx *gousb.Context
	dev *gousb.Device
}

// open finds the dongle. Its USB ID can be anything (see identity), so it is
// found by behaviour: a Low-Speed (ATtiny85) or Full-Speed (RP2040/SAMD21/ESP32-S3)
// HID boot keyboard device that answers the status request.
// Real keyboards and mice ignore or stall the unknown vendor request.
func isHIDKeyboard(d *gousb.DeviceDesc) bool {
	if d.Speed != gousb.SpeedLow && d.Speed != gousb.SpeedFull {
		return false
	}
	for _, cfg := range d.Configs {
		for _, intf := range cfg.Interfaces {
			for _, alt := range intf.AltSettings {
				if alt.Class == gousb.ClassHID && alt.SubClass == 1 && alt.Protocol == 1 {
					return true
				}
			}
		}
	}
	return d.Speed == gousb.SpeedLow
}

func open() (*device, error) {
	ctx := gousb.NewContext()
	devs, err := ctx.OpenDevices(isHIDKeyboard)
	if err != nil && len(devs) == 0 {
		ctx.Close()
		return nil, fmt.Errorf("usb: %w", err)
	}
	var found *gousb.Device
	for _, d := range devs {
		if found == nil {
			d.ControlTimeout = 200 * time.Millisecond
			buf := make([]byte, 4)
			if n, err := d.Control(rtVendorIn, reqStatus, 0, 0, buf); err == nil && n == 4 && buf[0] != 0 {
				d.ControlTimeout = 5 * time.Second
				found = d
				continue
			}
		}
		d.Close()
	}
	if found == nil {
		ctx.Close()
		return nil, errors.New("daihitsu dongle not found")
	}
	return &device{ctx, found}, nil
}

func (d *device) close() { d.dev.Close(); d.ctx.Close() }

func (d *device) status() (status, error) {
	buf := make([]byte, 4)
	n, err := d.dev.Control(rtVendorIn, reqStatus, 0, 0, buf)
	if err != nil {
		return status{}, err
	}
	if n != 4 {
		return status{}, fmt.Errorf("short status reply: %d bytes", n)
	}
	return status{buf[0], buf[1], buf[2], buf[3]}, nil
}

func (d *device) queue(events []byte) error {
	_, err := d.dev.Control(rtVendorOut, reqType, 0, 0, events)
	return err
}

func (d *device) abort() error {
	_, err := d.dev.Control(rtVendorOut, reqAbort, 0, 0, nil)
	return err
}

func (d *device) bootloader() error {
	_, err := d.dev.Control(rtVendorOut, reqBoot, 0, 0, nil)
	return err
}

// setIdentity stores a USB ID and names; the dongle then reconnects as that device.
// A nil payload restores the firmware defaults.
func (d *device) setIdentity(payload []byte) error {
	_, err := d.dev.Control(rtVendorOut, reqIdent, 0, 0, payload)
	return err
}

func (d *device) identity() (vid, pid gousb.ID, manufacturer, product string) {
	desc := d.dev.Desc
	manufacturer, _ = d.dev.Manufacturer()
	product, _ = d.dev.Product()
	return desc.Vendor, desc.Product, manufacturer, product
}

func (d *device) led(mode, r, g, b uint8, periodMs uint16) error {
	_, err := d.dev.Control(rtVendorOut, reqLED, 0, 0, []byte{mode, r, g, b, byte(periodMs), byte(periodMs >> 8)})
	return err
}
