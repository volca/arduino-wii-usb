// Pro Micro(32U4): SDA = D2, SCL = D3
// Wii Classic Controller -> Keyboard (WASD 方向键)
#include <Keyboard.h>
#include <Wire.h>

#define ADDRESS 0x52

#define NUNCHUCK 1
#define CLASSIC_CONTROLLER 2
#define CLASSIC_CONTROLLER_PRO 3

// ==================== 按键映射配置 ====================
// 方向键（左摇杆）
#define KEY_UP      'w'
#define KEY_DOWN    's'
#define KEY_LEFT    'a'
#define KEY_RIGHT   'd'

// 右摇杆方向（可选，用方向键或别的键）
#define KEY_RUP     KEY_UP_ALT
#define KEY_RDOWN   KEY_DOWN_ALT
#define KEY_RLEFT   KEY_LEFT_ALT
#define KEY_RRIGHT  KEY_RIGHT_ALT

// 功能键
#define KEY_A       'j'   // A 按钮
#define KEY_B       'k'   // B 按钮
#define KEY_X       'u'   // X 按钮
#define KEY_Y       'i'   // Y 按钮
#define KEY_L       'q'   // L 肩键
#define KEY_R       'e'   // R 肩键
#define KEY_ZL      '1'   // ZL
#define KEY_ZR      '2'   // ZR
#define KEY_START   ' '   // Start = 空格
#define KEY_SELECT  KEY_ESC // Select = ESC
#define KEY_HOME    'h'   // Home

// ====================================================

uint8_t type;
uint8_t data[6];
uint8_t oldData[6];

const uint8_t ident_nunchuck[] = { 0x00, 0x00, 0xA4, 0x20, 0x00, 0x00 };
const uint8_t ident_classic_controller[] = { 0x00, 0x00, 0xA4, 0x20, 0x01, 0x01 };
const uint8_t ident_classic_controller_pro[] = { 0x01, 0x00, 0xA4, 0x20, 0xA4, 0x20 };

// 记录上一次的按键状态，用于边沿检测
uint8_t lastBtnState = 0;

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

// 根据按键状态按下或释放键盘按键
void setKey(uint8_t current, uint8_t last, char key) {
  uint8_t curBit = current & 0x01;
  uint8_t lastBit = last & 0x01;
  if (curBit && !lastBit) {
    Keyboard.press(key);
  } else if (!curBit && lastBit) {
    Keyboard.release(key);
  }
}

void processClassicController() {
  uint8_t LX = (data[0] & 0x3f); // 6bit 0~63
  uint8_t LY = (data[1] & 0x3f);
  uint8_t RX = ((data[0] & 0xc0) >> 3) + ((data[1] & 0xc0) >> 5) + ((data[2] & 0x80) >> 7); // 5bit 0~31
  uint8_t RY = (data[2] & 0x1f);

  // 按键（注意取反，Wii 数据是低有效）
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

  // ========== 方向 -> WASD（左摇杆 + 十字键，两者任一生效）==========
  // 死区设置，中心约 31~32
  const uint8_t DEADZONE = 8;

  // 注意：手柄原始 Y 值向上推时变大，所以大值才是"上"
  bool dirUp    = (LY > 31 + DEADZONE) || BDU;
  bool dirDown  = (LY < 31 - DEADZONE) || BDD;
  bool dirLeft  = (LX < 31 - DEADZONE) || BDL;
  bool dirRight = (LX > 31 + DEADZONE) || BDR;

  // 统一在最后按下/释放，避免摇杆和十字键互相覆盖
  if (dirUp)    Keyboard.press(KEY_UP);    else Keyboard.release(KEY_UP);
  if (dirDown)  Keyboard.press(KEY_DOWN);  else Keyboard.release(KEY_DOWN);
  if (dirLeft)  Keyboard.press(KEY_LEFT);  else Keyboard.release(KEY_LEFT);
  if (dirRight) Keyboard.press(KEY_RIGHT); else Keyboard.release(KEY_RIGHT);

  // ========== 其他按键 ==========
  uint8_t btnNow = 0;
  btnNow |= (BA << 0);
  btnNow |= (BB << 1);
  btnNow |= (BX << 2);
  btnNow |= (BY << 3);
  btnNow |= (BLT << 4);
  btnNow |= (BRT << 5);
  btnNow |= (BZL << 6);
  btnNow |= (BZR << 7);

  setKey(BA,  lastBtnState & (1 << 0), KEY_A);
  setKey(BB,  lastBtnState & (1 << 1), KEY_B);
  setKey(BX,  lastBtnState & (1 << 2), KEY_X);
  setKey(BY,  lastBtnState & (1 << 3), KEY_Y);
  setKey(BLT, lastBtnState & (1 << 4), KEY_L);
  setKey(BRT, lastBtnState & (1 << 5), KEY_R);
  setKey(BZL, lastBtnState & (1 << 6), KEY_ZL);
  setKey(BZR, lastBtnState & (1 << 7), KEY_ZR);

  // Start / Select / Home 单独处理
  static uint8_t lastStart = 0, lastSelect = 0, lastHome = 0;
  if (Bstart && !lastStart) Keyboard.press(KEY_START);
  if (!Bstart && lastStart) Keyboard.release(KEY_START);
  lastStart = Bstart;

  if (Bselect && !lastSelect) Keyboard.press(KEY_SELECT);
  if (!Bselect && lastSelect) Keyboard.release(KEY_SELECT);
  lastSelect = Bselect;

  if (BH && !lastHome) Keyboard.press(KEY_HOME);
  if (!BH && lastHome) Keyboard.release(KEY_HOME);
  lastHome = BH;

  lastBtnState = btnNow;
}

void processNunchuck() {
  uint8_t SX = data[0];
  uint8_t SY = data[1];
  uint8_t BC = (~data[5] >> 1 & 1);
  uint8_t BZ = (~data[5] & 1);

  const uint8_t DEADZONE = 20;

  if (SY < 127 - DEADZONE) {
    Keyboard.press(KEY_UP); Keyboard.release(KEY_DOWN);
  } else if (SY > 127 + DEADZONE) {
    Keyboard.press(KEY_DOWN); Keyboard.release(KEY_UP);
  } else {
    Keyboard.release(KEY_UP); Keyboard.release(KEY_DOWN);
  }

  if (SX < 127 - DEADZONE) {
    Keyboard.press(KEY_LEFT); Keyboard.release(KEY_RIGHT);
  } else if (SX > 127 + DEADZONE) {
    Keyboard.press(KEY_RIGHT); Keyboard.release(KEY_LEFT);
  } else {
    Keyboard.release(KEY_LEFT); Keyboard.release(KEY_RIGHT);
  }

  static uint8_t lastC = 0, lastZ = 0;
  if (BC && !lastC) Keyboard.press(KEY_A);
  if (!BC && lastC) Keyboard.release(KEY_A);
  lastC = BC;

  if (BZ && !lastZ) Keyboard.press(KEY_B);
  if (!BZ && lastZ) Keyboard.release(KEY_B);
  lastZ = BZ;
}

void setup() {
  Wire.begin();
  Wire.setClock(400000);
  type = initExtension();
  Keyboard.begin();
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

  if (type == CLASSIC_CONTROLLER || type == CLASSIC_CONTROLLER_PRO) {
    processClassicController();
  } else if (type == NUNCHUCK) {
    processNunchuck();
  }

  delay(10); // 控制刷新率约 100Hz
}
