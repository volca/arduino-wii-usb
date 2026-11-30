// Pro Micro(32U4): SDA = D2, SCL = D3
// Wii Classic Controller -> Keyboard（默认 WASD 方向）
// 键位保存在 EEPROM，可通过串口修改，命令见 help
#include <Keyboard.h>
#include <Wire.h>
#include <EEPROM.h>

#define ADDRESS 0x52

#define NUNCHUCK 1
#define CLASSIC_CONTROLLER 2
#define CLASSIC_CONTROLLER_PRO 3

// 调试开关：打印手柄原始帧和按键掩码，定位完改回 0
#define DEBUG_SERIAL 0

// ==================== 可配置键位 ====================
// 注意：这里的名字不要用 KEY_xxx，Keyboard.h 里已经占用了（KEY_UP 是上箭头）
#define MAP_SIZE 16

enum {
  MAP_UP, MAP_DOWN, MAP_LEFT, MAP_RIGHT,
  MAP_A, MAP_B, MAP_X, MAP_Y,
  MAP_L, MAP_R, MAP_ZL, MAP_ZR,
  MAP_START, MAP_SELECT, MAP_HOME, MAP_SPARE
};

const char *const ACTION_NAMES[MAP_SIZE] = {
  "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "X", "Y",
  "L", "R", "ZL", "ZR", "START", "SELECT", "HOME", "SPARE"
};

// 默认：WASD 方向，jkui 面键，qe 肩键，12 扳机，空格 / ESC / h
const uint8_t DEFAULT_MAP[MAP_SIZE] = {
  'w', 's', 'a', 'd',
  'j', 'k', 'u', 'i',
  'q', 'e', '1', '2',
  ' ', KEY_ESC, 'h', 0
};

uint8_t keymap[MAP_SIZE];

// EEPROM 布局：魔数(2) + 版本(1) + 键表(16)
#define EE_MAGIC0     0
#define EE_MAGIC1     1
#define EE_VERSION    2
#define EE_MAP        3
#define EE_MAGIC0_V   0x4B
#define EE_MAGIC1_V   0x4D
#define EE_VERSION_V  1
// ====================================================

// 特殊键名字表（普通字符直接写字符本身）
struct KeyName {
  const char *name;
  uint8_t code;
};

const KeyName SPECIAL_KEYS[] = {
  { "SPACE", ' ' },
  { "ESC", KEY_ESC },
  { "ENTER", KEY_RETURN },
  { "TAB", KEY_TAB },
  { "BACKSPACE", KEY_BACKSPACE },
  { "DELETE", KEY_DELETE },
  { "INSERT", KEY_INSERT },
  { "HOME", KEY_HOME },
  { "END", KEY_END },
  { "PAGEUP", KEY_PAGE_UP },
  { "PAGEDOWN", KEY_PAGE_DOWN },
  { "UPARROW", KEY_UP_ARROW },
  { "DOWNARROW", KEY_DOWN_ARROW },
  { "LEFTARROW", KEY_LEFT_ARROW },
  { "RIGHTARROW", KEY_RIGHT_ARROW },
  { "SHIFT", KEY_LEFT_SHIFT },
  { "CTRL", KEY_LEFT_CTRL },
  { "ALT", KEY_LEFT_ALT },
  { "GUI", KEY_LEFT_GUI },
  { "CAPSLOCK", KEY_CAPS_LOCK }
};

#define SPECIAL_KEY_COUNT (sizeof(SPECIAL_KEYS) / sizeof(SPECIAL_KEYS[0]))

uint8_t type;
uint8_t data[6];

const uint8_t ident_nunchuck[] = { 0x00, 0x00, 0xA4, 0x20, 0x00, 0x00 };
const uint8_t ident_classic_controller[] = { 0x00, 0x00, 0xA4, 0x20, 0x01, 0x01 };
const uint8_t ident_classic_controller_pro[] = { 0x01, 0x00, 0xA4, 0x20, 0xA4, 0x20 };

// 上一次的按键状态，用于边沿检测
uint8_t lastBtnState = 0;
uint8_t lastStart = 0, lastSelect = 0, lastHome = 0;
uint8_t lastC = 0, lastZ = 0;

char cmdBuf[48];
uint8_t cmdLen = 0;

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

// ==================== 键位存储 ====================

void saveKeymap() {
  EEPROM.update(EE_MAGIC0, EE_MAGIC0_V);
  EEPROM.update(EE_MAGIC1, EE_MAGIC1_V);
  EEPROM.update(EE_VERSION, EE_VERSION_V);
  for (uint8_t i = 0; i < MAP_SIZE; i++) {
    EEPROM.update(EE_MAP + i, keymap[i]);
  }
}

void loadKeymap() {
  if (EEPROM.read(EE_MAGIC0) != EE_MAGIC0_V ||
      EEPROM.read(EE_MAGIC1) != EE_MAGIC1_V ||
      EEPROM.read(EE_VERSION) != EE_VERSION_V) {
    memcpy(keymap, DEFAULT_MAP, MAP_SIZE);
    saveKeymap();
    return;
  }
  for (uint8_t i = 0; i < MAP_SIZE; i++) {
    keymap[i] = EEPROM.read(EE_MAP + i);
  }
}

// 改键位后先把按住的键全部松开，避免旧键卡住
void applyKeymap() {
  Keyboard.releaseAll();
  lastBtnState = 0;
  lastStart = lastSelect = lastHome = 0;
  lastC = lastZ = 0;
}

// ==================== 串口命令 ====================

bool equalsIgnoreCase(const char *a, const char *b) {
  if (!a || !b) return false;
  while (*a && *b) {
    char ca = *a, cb = *b;
    if (ca >= 'a' && ca <= 'z') ca -= 'a' - 'A';
    if (cb >= 'a' && cb <= 'z') cb -= 'a' - 'A';
    if (ca != cb) return false;
    a++;
    b++;
  }
  return *a == 0 && *b == 0;
}

char *nextToken(char **p) {
  while (**p == ' ') (*p)++;
  if (**p == 0) return NULL;
  char *start = *p;
  while (**p && **p != ' ') (*p)++;
  if (**p) {
    **p = 0;
    (*p)++;
  }
  return start;
}

bool parseKey(const char *s, uint8_t *out) {
  if (s[0] != 0 && s[1] == 0) { // 单个字符直接当键值
    *out = (uint8_t)s[0];
    return true;
  }
  for (uint8_t i = 0; i < SPECIAL_KEY_COUNT; i++) {
    if (equalsIgnoreCase(s, SPECIAL_KEYS[i].name)) {
      *out = SPECIAL_KEYS[i].code;
      return true;
    }
  }
  return false;
}

void printKey(uint8_t code) {
  if (code >= 32 && code < 127) {
    Serial.print('\'');
    Serial.write(code);
    Serial.print('\'');
    return;
  }
  for (uint8_t i = 0; i < SPECIAL_KEY_COUNT; i++) {
    if (SPECIAL_KEYS[i].code == code) {
      Serial.print(SPECIAL_KEYS[i].name);
      return;
    }
  }
  Serial.print(F("0x"));
  if (code < 0x10) Serial.print('0');
  Serial.print(code, HEX);
}

void showMap() {
  for (uint8_t i = 0; i < MAP_SIZE; i++) {
    Serial.print(i);
    Serial.print(' ');
    Serial.print(ACTION_NAMES[i]);
    Serial.print(F(" = "));
    printKey(keymap[i]);
    Serial.println();
  }
}

void showHelp() {
  Serial.println(F("show                     list keymap"));
  Serial.println(F("set <idx|action> <key>   e.g. set UP LEFTARROW / set 4 j"));
  Serial.println(F("reset                    restore defaults"));
  Serial.println(F("tap <key>                5 taps, checks the HID layer alone"));
  Serial.println(F("key: one char, or SPACE ESC ENTER TAB BACKSPACE DELETE INSERT"));
  Serial.println(F("     HOME END PAGEUP PAGEDOWN UPARROW DOWNARROW LEFTARROW"));
  Serial.println(F("     RIGHTARROW SHIFT CTRL ALT GUI CAPSLOCK"));
}

void handleCommand(char *cmd) {
  char *p = cmd;
  char *verb = nextToken(&p);
  if (!verb) return;

  if (equalsIgnoreCase(verb, "show")) {
    showMap();
    return;
  }

  if (equalsIgnoreCase(verb, "help")) {
    showHelp();
    return;
  }

  if (equalsIgnoreCase(verb, "reset")) {
    memcpy(keymap, DEFAULT_MAP, MAP_SIZE);
    saveKeymap();
    applyKeymap();
    Serial.println(F("OK reset"));
    return;
  }

  if (equalsIgnoreCase(verb, "set")) {
    char *a = nextToken(&p);
    char *k = nextToken(&p);
    if (!a || !k) {
      Serial.println(F("ERR usage: set <idx|action> <key>"));
      return;
    }

    uint8_t idx = MAP_SIZE;
    if (a[0] >= '0' && a[0] <= '9') {
      uint16_t v = 0;
      for (char *q = a; *q; q++) {
        if (*q < '0' || *q > '9') { v = MAP_SIZE; break; }
        v = v * 10 + (*q - '0');
        if (v >= MAP_SIZE) break;
      }
      idx = (uint8_t)v;
    } else {
      for (uint8_t i = 0; i < MAP_SIZE; i++) {
        if (equalsIgnoreCase(a, ACTION_NAMES[i])) { idx = i; break; }
      }
    }
    if (idx >= MAP_SIZE) {
      Serial.println(F("ERR bad index"));
      return;
    }

    uint8_t code;
    if (!parseKey(k, &code)) {
      Serial.println(F("ERR bad key"));
      return;
    }

    keymap[idx] = code;
    saveKeymap();
    applyKeymap();

    Serial.print(F("OK "));
    Serial.print(ACTION_NAMES[idx]);
    Serial.print(F(" = "));
    printKey(code);
    Serial.println();
    return;
  }

  if (equalsIgnoreCase(verb, "tap")) {
    char *k = nextToken(&p);
    uint8_t code;
    if (!k || !parseKey(k, &code)) {
      Serial.println(F("ERR bad key"));
      return;
    }
    Serial.println(F("5 taps, switch focus to a text editor now"));
    for (uint8_t n = 0; n < 5; n++) {
      Keyboard.press(code);
      delay(40);
      Keyboard.release(code);
      delay(560);
    }
    Serial.println(F("done"));
    return;
  }

  Serial.println(F("ERR unknown command, try help"));
}

void pollSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      cmdBuf[cmdLen] = 0;
      if (cmdLen > 0) handleCommand(cmdBuf);
      cmdLen = 0;
    } else if (cmdLen < sizeof(cmdBuf) - 1) {
      cmdBuf[cmdLen++] = c;
    }
  }
}

// ==================== 手柄处理 ====================

// 根据按键状态按下或释放键盘按键
void setKey(uint8_t current, uint8_t last, uint8_t key) {
  uint8_t curBit = current & 0x01;
  uint8_t lastBit = last & 0x01;
  if (curBit && !lastBit) {
    Keyboard.press(key);
  } else if (!curBit && lastBit) {
    Keyboard.release(key);
  }
}

void processClassicController() {
  uint8_t LX = data[0] & 0x3f; // 6bit 0~63
  uint8_t LY = data[1] & 0x3f;
  uint8_t RX = ((data[0] & 0xc0) >> 3) + ((data[1] & 0xc0) >> 5) + ((data[2] & 0x80) >> 7); // 5bit 0~31
  uint8_t RY = data[2] & 0x1f;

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

  // ========== 方向 -> 可配置键（左摇杆 + 十字键，两者任一生效）==========
  // 死区设置，中心约 31~32
  const uint8_t DEADZONE = 8;

  // 注意：手柄原始 Y 值向上推时变大，所以大值才是"上"
  bool dirUp    = (LY > 31 + DEADZONE) || BDU;
  bool dirDown  = (LY < 31 - DEADZONE) || BDD;
  bool dirLeft  = (LX < 31 - DEADZONE) || BDL;
  bool dirRight = (LX > 31 + DEADZONE) || BDR;

  // 统一在最后按下/释放，避免摇杆和十字键互相覆盖
  if (dirUp)    Keyboard.press(keymap[MAP_UP]);       else Keyboard.release(keymap[MAP_UP]);
  if (dirDown)  Keyboard.press(keymap[MAP_DOWN]);     else Keyboard.release(keymap[MAP_DOWN]);
  if (dirLeft)  Keyboard.press(keymap[MAP_LEFT]);     else Keyboard.release(keymap[MAP_LEFT]);
  if (dirRight) Keyboard.press(keymap[MAP_RIGHT]);    else Keyboard.release(keymap[MAP_RIGHT]);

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

#if DEBUG_SERIAL
  // 只在原始帧变化时打印，便于看按键按下/松开是否有来回
  static uint8_t dbgPrev[6] = { 0, 0, 0, 0, 0, 0 };
  if (memcmp(dbgPrev, data, 6) != 0) {
    memcpy(dbgPrev, data, 6);
    if (Serial && Serial.availableForWrite() >= 40) {
      for (uint8_t i = 0; i < 6; i++) {
        if (data[i] < 0x10) Serial.print('0');
        Serial.print(data[i], HEX);
        Serial.print(' ');
      }
      Serial.print(F("btn="));
      Serial.println(btnNow, HEX);
    }
  }
#endif

  // 注意：这里必须把对应的位移到最低位，setKey 内部按 bit0 判断
  setKey(BA,  (lastBtnState >> 0) & 1, keymap[MAP_A]);
  setKey(BB,  (lastBtnState >> 1) & 1, keymap[MAP_B]);
  setKey(BX,  (lastBtnState >> 2) & 1, keymap[MAP_X]);
  setKey(BY,  (lastBtnState >> 3) & 1, keymap[MAP_Y]);
  setKey(BLT, (lastBtnState >> 4) & 1, keymap[MAP_L]);
  setKey(BRT, (lastBtnState >> 5) & 1, keymap[MAP_R]);
  setKey(BZL, (lastBtnState >> 6) & 1, keymap[MAP_ZL]);
  setKey(BZR, (lastBtnState >> 7) & 1, keymap[MAP_ZR]);

  // Start / Select / Home 单独处理
  if (Bstart && !lastStart) Keyboard.press(keymap[MAP_START]);
  if (!Bstart && lastStart) Keyboard.release(keymap[MAP_START]);
  lastStart = Bstart;

  if (Bselect && !lastSelect) Keyboard.press(keymap[MAP_SELECT]);
  if (!Bselect && lastSelect) Keyboard.release(keymap[MAP_SELECT]);
  lastSelect = Bselect;

  if (BH && !lastHome) Keyboard.press(keymap[MAP_HOME]);
  if (!BH && lastHome) Keyboard.release(keymap[MAP_HOME]);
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
    Keyboard.press(keymap[MAP_UP]); Keyboard.release(keymap[MAP_DOWN]);
  } else if (SY > 127 + DEADZONE) {
    Keyboard.press(keymap[MAP_DOWN]); Keyboard.release(keymap[MAP_UP]);
  } else {
    Keyboard.release(keymap[MAP_UP]); Keyboard.release(keymap[MAP_DOWN]);
  }

  if (SX < 127 - DEADZONE) {
    Keyboard.press(keymap[MAP_LEFT]); Keyboard.release(keymap[MAP_RIGHT]);
  } else if (SX > 127 + DEADZONE) {
    Keyboard.press(keymap[MAP_RIGHT]); Keyboard.release(keymap[MAP_LEFT]);
  } else {
    Keyboard.release(keymap[MAP_LEFT]); Keyboard.release(keymap[MAP_RIGHT]);
  }

  if (BC && !lastC) Keyboard.press(keymap[MAP_A]);
  if (!BC && lastC) Keyboard.release(keymap[MAP_A]);
  lastC = BC;

  if (BZ && !lastZ) Keyboard.press(keymap[MAP_B]);
  if (!BZ && lastZ) Keyboard.release(keymap[MAP_B]);
  lastZ = BZ;
}

void setup() {
  Wire.begin();
  Wire.setClock(400000);
  loadKeymap();
  type = initExtension();
  Keyboard.begin();
  Serial.begin(115200);
  if (Serial) Serial.println(F("wii-kbd ready, type help"));
  delay(1000); // 等 USB 枚举完成
}

void loop() {
  pollSerial();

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
