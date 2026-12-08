# Contributing to daihitsu

Contributions are welcome — bug fixes, new keyboard layouts, additional TinyUSB board targets, and documentation improvements.

## Before you submit

1. **Contributor License Agreement:** By opening a pull request, you agree to the terms in [CLA.md](CLA.md), which allows Navist to distribute contributions under both the [PolyForm Noncommercial License 1.0.0](LICENSE) and commercial/hardware licences.
2. **Clean-room rule:** Do **not** submit GPL/V-USB code, vendor-copyrighted datasheets, or third-party USB VID/PID pairs belonging to other manufacturers. All firmware code must be original or use MIT/BSD/Apache-2.0 dependencies (such as TinyUSB).
3. **Verify locally:**
   ```sh
   # Host CLI tests
   cd cli && go test ./...

   # Clean-room ATtiny85 USB stack host unit tests
   cc -Wall -Wextra -Werror -Ifirmware/avr_lsusb \
      firmware/avr_lsusb/lsusb_proto.c firmware/avr_lsusb/test_lsusb.c \
      -o /tmp/test_lsusb && /tmp/test_lsusb
   ```

## Code of Conduct

All participants are expected to follow [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md). Report conduct issues to **foss+conduct@navist.com.au**.
