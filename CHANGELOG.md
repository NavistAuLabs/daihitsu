# Changelog

All notable changes to `daihitsu` will be documented in this file.

## [0.1.0] - Unreleased

### Added
- Clean-room ATtiny85 low-speed USB 1.1 stack (`firmware/avr_lsusb/`) with host-side protocol unit tests and zero GPL / V-USB dependencies.
- Multi-board TinyUSB architecture supporting 10 boards across ATtiny85, RP2040, SAMD21, and ESP32-S3 (`firmware/platformio.ini`).
- `hitsu` Go CLI (`type`, `led`, `status`, `abort`, `identity`, `bootloader`) with libusb probing, typing cadence/jitter, and environment-variable input (`HITSU_TYPE`).
- Default USB VID/PID set to `1209:0001` (`pid.codes` test ID).
- Hammerspoon integration (`hammerspoon/hitsu.lua`).
