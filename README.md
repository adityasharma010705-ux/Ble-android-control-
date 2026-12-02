# ESP32-S3 USB + BLE Gamepad

Firmware target: ESP32-S3 N16R8 (16 MB flash, 8 MB Octal PSRAM).

## Pin map used by this firmware

| Function | ESP32-S3 GPIO |
|---|---:|
| PCF8574T SDA / SCL | 8 / 9 |
| Left stick X / Y / click | 1 / 2 / 14 |
| Right stick X / Y / click | 4 / 5 / 15 |
| Start / Select | 6 / 7 |
| L1 / L2 / R1 / R2 | 10 / 11 / 12 / 13 |

PCF8574T (A0=A1=A2 to GND; address 0x20):
- P0 Up, P1 Down, P2 Left, P3 Right
- P4 A, P5 B, P6 X, P7 Y

All buttons are wired between their input and GND. Direct GPIO buttons use INPUT_PULLUP.
Power the PCF8574T and joystick modules from 3.3 V; share ground. Do not apply 5 V to ESP32 GPIO or analog outputs.

## Build

Push to `main` or run **Actions → Build ESP32-S3 Controller Firmware → Run workflow**.
Download the `esp32-s3-controller-firmware` artifact from the successful run.

## Important

- USB HID and BLE HID are enabled together. This is not exclusive automatic mode switching; a host may see both transports.
- USB gamepad uses the ESP32-S3 native USB device peripheral. Select USB-OTG (TinyUSB) device mode and disable USB CDC On Boot if required by the board package.
- BLE is Bluetooth Low Energy HID (not Bluetooth Classic).
- Verify GPIO labels and the PCF8574T I2C address on the exact development board before connecting power. Some ESP32-S3 boards use different exposed pins.
- This is an initial build target. Test USB and BLE reports with the actual board and revise pin assignments if needed.
