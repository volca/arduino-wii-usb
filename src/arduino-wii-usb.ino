// Pro Micro(32U4): SDA = D2, SCL = D3
// Wii Classic Controller -> USB HID 游戏手柄
// 报告：32 按键 + 6 轴（左右摇杆 4 轴、左右扳机 2 轴）+ 1 个十字键 hat
#include <HID-Project.h>
#include <Wire.h>

#define ADDRESS 0x52

#define NUNCHUCK 1
#define CLASSIC_CONTROLLER 2
#define CLASSIC_CONTROLLER_PRO 3

// 调试开关：通过串口打印原始 6 字节（打开 pio device monitor 才输出）
// 解析核对完记得改回 0
#define DEBUG_SERIAL 0

// ==================== 按键编号（Gamepad.press 的 b 从 1 开始） ====================
#define BTN_A       1
#define BTN_B       2
#define BTN_X       3
#define BTN_Y       4
#define BTN_L       5
#define BTN_R       6
#define BTN_ZL      7
#define BTN_ZR      8
// 下面这几个按 SDL / Web Gamepad "standard" 布局的下标排，避免游戏读错位
#define BTN_MINUS   9   // Select (-) -> index 8
#define BTN_PLUS   10   // Start (+)  -> index 9
#define BTN_HOME   11   // Home       -> index 10
#define BTN_DUP    13   // index 12
#define BTN_DDOWN  14   // index 13
#define BTN_DLEFT  15   // index 14
#define BTN_DRIGHT 16   // index 15
// ================================================================================

uint8_t type;
uint8_t data[6];

const uint8_t ident_nunchuck[] = { 0x00, 0x00, 0xA4, 0x20, 0x00, 0x00 };
const uint8_t ident_classic_controller[] = { 0x00, 0x00, 0xA4, 0x20, 0x01, 0x01 };
const uint8_t ident_classic_controller_pro[] = { 0x01, 0x00, 0xA4, 0x20, 0xA4, 0x20 };

// 原始值 0..maxVal（中心 maxVal/2）-> 有符号 16bit 轴值
// 手柄原始 Y 值向上推时变大，而 HID 的 Y 轴向上是负值，所以 Y 轴要 invert
int16_t axis16(uint8_t v, uint8_t maxVal, bool invert) {
  int16_t d = (int16_t)v * 2 - maxVal;          // 距中心的偏差，范围 -maxVal..maxVal
  if ((int32_t)abs(d) * 10 < (int32_t)maxVal) { // 死区约占半量程的 10%
    return 0;
  }
  int16_t s = (int32_t)d * 32760L / maxVal;
  return invert ? -s : s;
}

// 扳机 5bit(0..31) -> int8(-128..127)，完全松开是 -128
int8_t trigger8(uint8_t v) {
  return (int8_t)((int16_t)v * 255 / 31 - 128);
}

// 十字键四个方向组合 -> hat 值
uint8_t hatValue(bool up, bool down, bool left, bool right) {
  int8_t x = (right ? 1 : 0) - (left ? 1 : 0);
  int8_t y = (down ? 1 : 0) - (up ? 1 : 0);
  if (x == 0 && y == 0) return GAMEPAD_DPAD_CENTERED;
  if (y < 0) return (x > 0) ? GAMEPAD_DPAD_UP_RIGHT : (x < 0 ? GAMEPAD_DPAD_UP_LEFT : GAMEPAD_DPAD_UP);
  if (y > 0) return (x > 0) ? GAMEPAD_DPAD_DOWN_RIGHT : (x < 0 ? GAMEPAD_DPAD_DOWN_LEFT : GAMEPAD_DPAD_DOWN);
  return (x > 0) ? GAMEPAD_DPAD_RIGHT : GAMEPAD_DPAD_LEFT;
}

void sendByte(uint8_t data, uint8_t location) {
  Wire.beginTransmission(ADDRESS);
  Wire.write(location);
  Wire.write(data);
  Wire.endTransmission();
}

void sendByte(uint8_t data) {
  Wire.beginTransmission(ADDRESS);
  Wire.write(data);
  Wire.endTransmission();
}

uint8_t initExtension() {
  uint8_t buf[6];
  uint8_t devType = CLASSIC_CONTROLLER;
  sendByte(0x55, 0xF0);
  delayMicroseconds(100);
  sendByte(0x00, 0xFB);
  delayMicroseconds(100);
  sendByte(0xFA);
  delayMicroseconds(300);
  Wire.requestFrom(ADDRESS, 6);
  uint8_t i = 0;
  while (Wire.available() && i < 6) buf[i++] = Wire.read();
  if (memcmp(buf, ident_nunchuck, 6) == 0) devType = NUNCHUCK;
  if (memcmp(buf, ident_classic_controller, 6) == 0) devType = CLASSIC_CONTROLLER;
  if (memcmp(buf, ident_classic_controller_pro, 6) == 0) devType = CLASSIC_CONTROLLER_PRO;
  return devType;
}

void processClassicController() {
  uint8_t LX = data[0] & 0x3f;                                                              // 6bit 0~63
  uint8_t LY = data[1] & 0x3f;                                                              // 6bit
  uint8_t RX = ((data[0] & 0xc0) >> 3) + ((data[1] & 0xc0) >> 5) + ((data[2] & 0x80) >> 7); // 5bit 0~31
  uint8_t RY = data[2] & 0x1f;                                                              // 5bit
  uint8_t LT = ((data[2] & 0x60) >> 2) + ((data[3] & 0xe0) >> 5);                           // 5bit 模拟扳机
  uint8_t RT = data[3] & 0x1f;                                                              // 5bit

  // 按键（Wii 数据低有效）
  uint8_t BDU = ~data[5] & 1;
  uint8_t BDD = ~data[4] >> 6 & 1;
  uint8_t BDL = ~data[5] >> 1 & 1;
  uint8_t BDR = ~data[4] >> 7 & 1;
  uint8_t Bselect = ~data[4] >> 4 & 1;
  uint8_t BH = ~data[4] >> 3 & 1;
  uint8_t Bstart = ~data[4] >> 2 & 1;
  uint8_t BA = ~data[5] >> 4 & 1;
  uint8_t BB = ~data[5] >> 6 & 1;
  uint8_t BX = ~data[5] >> 3 & 1;
  uint8_t BY = ~data[5] >> 5 & 1;
  uint8_t BLT = ~data[4] >> 5 & 1;
  uint8_t BRT = ~data[4] >> 1 & 1;
  uint8_t BZL = ~data[5] >> 7 & 1;
  uint8_t BZR = ~data[5] >> 2 & 1;

  // 摇杆：左摇杆 X/Y，右摇杆 Rx/Ry
  Gamepad.xAxis(axis16(LX, 63, false));
  Gamepad.yAxis(axis16(LY, 63, true));
  Gamepad.rxAxis(axis16(RX, 31, false));
  Gamepad.ryAxis(axis16(RY, 31, true));

  // 扳机：L -> Z，R -> Rz
  Gamepad.zAxis(trigger8(LT));
  Gamepad.rzAxis(trigger8(RT));

  // 十字键 -> hat
  Gamepad.dPad1(hatValue(BDU, BDD, BDL, BDR));

  uint32_t buttons = 0;
  if (BA)      buttons |= 1UL << (BTN_A - 1);
  if (BB)      buttons |= 1UL << (BTN_B - 1);
  if (BX)      buttons |= 1UL << (BTN_X - 1);
  if (BY)      buttons |= 1UL << (BTN_Y - 1);
  if (BLT)     buttons |= 1UL << (BTN_L - 1);
  if (BRT)     buttons |= 1UL << (BTN_R - 1);
  if (BZL)     buttons |= 1UL << (BTN_ZL - 1);
  if (BZR)     buttons |= 1UL << (BTN_ZR - 1);
  if (Bstart)  buttons |= 1UL << (BTN_PLUS - 1);
  if (Bselect) buttons |= 1UL << (BTN_MINUS - 1);
  if (BH)      buttons |= 1UL << (BTN_HOME - 1);
  if (BDU)     buttons |= 1UL << (BTN_DUP - 1);
  if (BDD)     buttons |= 1UL << (BTN_DDOWN - 1);
  if (BDL)     buttons |= 1UL << (BTN_DLEFT - 1);
  if (BDR)     buttons |= 1UL << (BTN_DRIGHT - 1);
  Gamepad.buttons(buttons);

  Gamepad.write();
}

void processNunchuck() {
  uint8_t SX = data[0];
  uint8_t SY = data[1];
  uint8_t BC = (~data[5] >> 1 & 1);
  uint8_t BZ = (~data[5] & 1);

  Gamepad.xAxis(axis16(SX, 255, false));
  Gamepad.yAxis(axis16(SY, 255, true));

  // Nunchuck 没有右摇杆和模拟扳机
  Gamepad.rxAxis(0);
  Gamepad.ryAxis(0);
  Gamepad.zAxis(-128);
  Gamepad.rzAxis(-128);
  Gamepad.dPad1(GAMEPAD_DPAD_CENTERED);

  uint32_t buttons = 0;
  if (BC) buttons |= 1UL << (BTN_A - 1); // C -> 按键 1
  if (BZ) buttons |= 1UL << (BTN_B - 1); // Z -> 按键 2
  Gamepad.buttons(buttons);

  Gamepad.write();
}

void setup() {
  Wire.begin();
  Wire.setClock(400000);
  type = initExtension();
#if DEBUG_SERIAL
  Serial.begin(115200);
#endif
  Gamepad.begin();
  delay(1000); // 等 USB 枚举完成
}

void loop() {
  sendByte(0x00);
  delayMicroseconds(250);
  Wire.requestFrom(ADDRESS, 6);
  uint8_t readCnt = 0;
  while (Wire.available() && readCnt < 6) {
    data[readCnt++] = Wire.read();
  }

  if (readCnt != 6) {
    delay(15);
    type = initExtension();
    return;
  }

#if DEBUG_SERIAL
  // 只在数据变化且串口有人读的时候打印，避免 USB 发送阻塞
  static uint8_t lastFrame[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
  if (Serial && Serial.availableForWrite() >= 60 && memcmp(lastFrame, data, 6) != 0) {
    memcpy(lastFrame, data, 6);
    Serial.print(F("type="));
    Serial.print(type);
    for (uint8_t i = 0; i < 6; i++) {
      Serial.print(' ');
      if (data[i] < 0x10) Serial.print('0');
      Serial.print(data[i], HEX);
    }
    Serial.println();
  }
#endif

  if (type == CLASSIC_CONTROLLER || type == CLASSIC_CONTROLLER_PRO) {
    processClassicController();
  } else if (type == NUNCHUCK) {
    processNunchuck();
  }

  delay(10); // 控制刷新率约 100Hz
}
