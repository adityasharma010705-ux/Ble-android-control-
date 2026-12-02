#include <Arduino.h>
#include <Wire.h>
#include "USB.h"
#include "USBHIDGamepad.h"
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEHIDDevice.h>
#include <BLESecurity.h>

// ESP32-S3 N16R8 controller. See README for the pin map.
// USB HID and BLE HID are advertised at the same time.
static constexpr uint8_t I2C_SDA = 8, I2C_SCL = 9, PCF_ADDR = 0x20;
static constexpr uint8_t PIN_LX = 1, PIN_LY = 2, PIN_RX = 4, PIN_RY = 5;
static constexpr uint8_t PIN_L3 = 14, PIN_R3 = 15;
static constexpr uint8_t PIN_START = 6, PIN_SELECT = 7;
static constexpr uint8_t PIN_L1 = 10, PIN_L2 = 11, PIN_R1 = 12, PIN_R2 = 13;

enum ButtonBit : uint8_t {
  BTN_A=0, BTN_B, BTN_X, BTN_Y, BTN_START, BTN_SELECT,
  BTN_L1, BTN_L2, BTN_R1, BTN_R2, BTN_L3, BTN_R3
};

USBHIDGamepad UsbPad;
BLEHIDDevice* BleHid = nullptr;
BLECharacteristic* BleInput = nullptr;
bool bleConnected = false;
uint8_t pcfState = 0xFF;
uint32_t lastReport = 0;

struct __attribute__((packed)) BleGamepadReport {
  uint8_t reportId;
  uint16_t buttons;
  uint8_t hat;
  int8_t x, y, rx, ry;
};

static const uint8_t reportMap[] = {
  0x05,0x01, 0x09,0x05, 0xA1,0x01, 0x85,0x01,
  0x05,0x09, 0x19,0x01, 0x29,0x10, 0x15,0x00, 0x25,0x01,
  0x75,0x01, 0x95,0x10, 0x81,0x02,
  0x05,0x01, 0x09,0x39, 0x15,0x00, 0x25,0x07,
  0x35,0x00, 0x46,0x3B,0x01, 0x65,0x14, 0x75,0x04,
  0x95,0x01, 0x81,0x42, 0x75,0x04, 0x95,0x01, 0x81,0x03,
  0x09,0x30, 0x09,0x31, 0x09,0x33, 0x09,0x34,
  0x16,0x00,0x80, 0x26,0xFF,0x7F, 0x75,0x10, 0x95,0x04, 0x81,0x02,
  0xC0
};

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer*) override { bleConnected = true; }
  void onDisconnect(BLEServer*) override {
    bleConnected = false;
    BLEDevice::startAdvertising();
  }
};

static bool readPcf() {
  Wire.beginTransmission(PCF_ADDR);
  Wire.write(0xFF); // release all quasi-bidirectional pins
  if (Wire.endTransmission() != 0) return false;
  if (Wire.requestFrom((int)PCF_ADDR, 1) != 1) return false;
  pcfState = Wire.read();
  return true;
}

static bool pressed(uint8_t pin) { return digitalRead(pin) == LOW; }
static int8_t axisValue(uint8_t pin, bool invert) {
  int raw = analogRead(pin);
  int value = map(raw, 0, 4095, -127, 127);
  if (abs(value) < 12) value = 0;
  value = constrain(value, -127, 127);
  return (int8_t)(invert ? -value : value);
}

static uint8_t makeHat() {
  bool up=!(pcfState & (1<<0)), down=!(pcfState & (1<<1));
  bool left=!(pcfState & (1<<2)), right=!(pcfState & (1<<3));
  if (up && right && !down && !left) return HAT_UP_RIGHT;
  if (down && right && !up && !left) return HAT_DOWN_RIGHT;
  if (down && left && !up && !right) return HAT_DOWN_LEFT;
  if (up && left && !down && !right) return HAT_UP_LEFT;
  if (up && !down) return HAT_UP;
  if (down && !up) return HAT_DOWN;
  if (left && !right) return HAT_LEFT;
  if (right && !left) return HAT_RIGHT;
  return HAT_CENTER;
}

static uint32_t makeButtons() {
  uint32_t b = 0;
  // USB button indexes are 0-based.
  if (!(pcfState & (1<<4))) b |= 1UL << BTN_A;
  if (!(pcfState & (1<<5))) b |= 1UL << BTN_B;
  if (!(pcfState & (1<<6))) b |= 1UL << BTN_X;
  if (!(pcfState & (1<<7))) b |= 1UL << BTN_Y;
  if (pressed(PIN_START))  b |= 1UL << BTN_START;
  if (pressed(PIN_SELECT)) b |= 1UL << BTN_SELECT;
  if (pressed(PIN_L1)) b |= 1UL << BTN_L1;
  if (pressed(PIN_L2)) b |= 1UL << BTN_L2;
  if (pressed(PIN_R1)) b |= 1UL << BTN_R1;
  if (pressed(PIN_R2)) b |= 1UL << BTN_R2;
  if (pressed(PIN_L3)) b |= 1UL << BTN_L3;
  if (pressed(PIN_R3)) b |= 1UL << BTN_R3;
  return b;
}

static void startBle() {
  BLEDevice::init("ESP32-S3 Gamepad");
  BLEServer* server = BLEDevice::createServer();
  server->setCallbacks(new ServerCallbacks());
  BleHid = new BLEHIDDevice(server);
  BleInput = BleHid->inputReport(1);
  BleHid->manufacturer()->setValue("DIY ESP32");
  BleHid->pnp(0x02, 0x303A, 0x1001, 0x0100);
  BleHid->hidInfo(0x00, 0x01);
  BleHid->reportMap((uint8_t*)reportMap, sizeof(reportMap));
  BleHid->startServices();
  BLEAdvertising* advertising = server->getAdvertising();
  advertising->setAppearance(0x03C4);
  advertising->addServiceUUID(BleHid->hidService()->getUUID());
  advertising->setScanResponse(true);
  advertising->start();
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  pinMode(PIN_L3, INPUT_PULLUP); pinMode(PIN_R3, INPUT_PULLUP);
  pinMode(PIN_START, INPUT_PULLUP); pinMode(PIN_SELECT, INPUT_PULLUP);
  pinMode(PIN_L1, INPUT_PULLUP); pinMode(PIN_L2, INPUT_PULLUP);
  pinMode(PIN_R1, INPUT_PULLUP); pinMode(PIN_R2, INPUT_PULLUP);
  Wire.begin(I2C_SDA, I2C_SCL);
  readPcf();

  UsbPad.begin();
  USB.begin();
  startBle();
  Serial.println("ESP32-S3 USB + BLE HID gamepad ready");
}

void loop() {
  if (millis() - lastReport < 8) return; // 125 Hz
  lastReport = millis();
  readPcf();

  int8_t x=axisValue(PIN_LX, false);
  int8_t y=axisValue(PIN_LY, true);
  int8_t rx=axisValue(PIN_RX, false);
  int8_t ry=axisValue(PIN_RY, true);
  uint8_t hat=makeHat();
  uint32_t buttons=makeButtons();

  UsbPad.send(x, y, rx, ry, 0, 0, hat, buttons);

  if (bleConnected && BleInput) {
    BleGamepadReport report;
    report.reportId=1;
    report.buttons=(uint16_t)(buttons & 0xFFFF);
    report.hat=(hat == HAT_CENTER) ? 8 : (uint8_t)(hat-1);
    report.x=x; report.y=y; report.rx=rx; report.ry=ry;
    BleInput->setValue((uint8_t*)&report, sizeof(report));
    BleInput->notify();
  }
}
