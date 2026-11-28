// M5Stack ATOM Lite (ESP32-PICO-D4) を BLE キーボードとして振る舞わせ、
// iOS の VoiceOver をキーボードコマンド（Control + Option + キー）で操作するファームウェア。
//
// 主な用途:
// 点字ディスプレイ（vo-braille）をつないでいること自体で VoiceOver の挙動が変わっていないか
// （観測者効果）を、点字ディスプレイなしの条件で裏取りするときに使う。
//
// 動作確認環境: iOS 26.7.1 / esp32:esp32 3.3.7 / NimBLE-Arduino 2.5.0 / HijelHID_BLEKeyboard 0.5.0

#include <HijelHID_BLEKeyboard.h>

static const uint8_t LED_PIN = 27;

HijelHID_BLEKeyboard keyboard("VO Keys", "VO Dongle", 100);

struct NamedKey {
  const char* name;
  uint8_t code;
};

static const NamedKey KEYS[] = {
  {"right", KEY_RIGHT}, {"left", KEY_LEFT}, {"up", KEY_UP}, {"down", KEY_DOWN},
  {"space", KEY_SPACE}, {"esc", KEY_ESCAPE}, {"return", KEY_RETURN}, {"tab", KEY_TAB},
  {"minus", KEY_MINUS}, {"home", KEY_HOME}, {"end", KEY_END},
};

static bool modifierFor(const String& token, uint8_t& mods) {
  if (token == "vo") { mods |= KEY_MOD_LCTRL | KEY_MOD_LALT; return true; }
  if (token == "ctrl") { mods |= KEY_MOD_LCTRL; return true; }
  if (token == "alt" || token == "opt") { mods |= KEY_MOD_LALT; return true; }
  if (token == "shift") { mods |= KEY_MOD_LSHIFT; return true; }
  if (token == "cmd") { mods |= KEY_MOD_LGUI; return true; }
  return false;
}

static bool keyFor(const String& token, uint8_t& code) {
  for (const NamedKey& key : KEYS) {
    if (token == key.name) { code = key.code; return true; }
  }
  if (token.length() == 1) {
    char c = token[0];
    if (c >= 'a' && c <= 'z') { code = KEY_A + (c - 'a'); return true; }
    if (c >= '1' && c <= '9') { code = KEY_1 + (c - '1'); return true; }
    if (c == '0') { code = KEY_0; return true; }
  }
  return false;
}

static bool parseCombo(String combo, uint8_t& mods, uint8_t* codes, size_t& count, size_t capacity) {
  mods = 0;
  count = 0;
  combo += '+';
  int start = 0;
  for (int i = 0; i < combo.length(); i++) {
    if (combo[i] != '+') continue;
    String token = combo.substring(start, i);
    start = i + 1;
    if (token.length() == 0) return false;
    if (modifierFor(token, mods)) continue;
    uint8_t code;
    if (!keyFor(token, code) || count == capacity) return false;
    codes[count++] = code;
  }
  return true;
}

static void updateLed() {
  if (keyboard.isPaired()) {
    rgbLedWrite(LED_PIN, 0, 24, 0);  // ペアリング済みなら緑
  } else {
    rgbLedWrite(LED_PIN, 0, 0, 24);  // 待ち受け中は青
  }
}

// 重要: 修飾キーと通常キーを 1 つの HID レポートで同時に押して離すと、iOS の VoiceOver は反応しない。
// 人間が物理キーボードを押すのと同じ順序（修飾キーを 1 つずつ押す → 通常キーを押す → 通常キーを離す → 修飾キーを離す）で送る。
static void pressAndRelease(uint8_t mods, const uint8_t* codes, size_t count) {
  static const struct { uint8_t bit; uint8_t code; } MODIFIERS[] = {
    {KEY_MOD_LCTRL, KEY_LCTRL}, {KEY_MOD_LALT, KEY_LALT},
    {KEY_MOD_LSHIFT, KEY_LSHIFT}, {KEY_MOD_LGUI, KEY_LGUI},
  };
  for (const auto& modifier : MODIFIERS) {
    if (!(mods & modifier.bit)) continue;
    keyboard.press(modifier.code);
    delay(30);
  }
  for (size_t i = 0; i < count; i++) {
    keyboard.press(codes[i]);
    delay(30);
  }
  delay(80);
  for (size_t i = 0; i < count; i++) {
    keyboard.release(codes[i]);
    delay(30);
  }
  keyboard.releaseAll();
  delay(30);
}

static void handle(String line) {
  line.trim();
  line.toLowerCase();
  if (line.length() == 0) return;

  int space = line.indexOf(' ');
  String command = space < 0 ? line : line.substring(0, space);
  String argument = space < 0 ? "" : line.substring(space + 1);
  argument.trim();

  if (command == "status") {
    Serial.printf("ok connected=%d paired=%d bonded=%d\n",
                  keyboard.isConnected(), keyboard.isPaired(), keyboard.isBonded());
    return;
  }
  if (command == "clear-bonds") {
    keyboard.clearBonds();
    Serial.println("ok");
    return;
  }
  if (command != "key" && command != "chord") {
    Serial.println("err unknown command");
    return;
  }
  if (!keyboard.isPaired()) {
    Serial.println("err not paired");
    return;
  }

  uint8_t mods;
  uint8_t codes[6];
  size_t count;
  if (!parseCombo(argument, mods, codes, count, 6) || count == 0) {
    Serial.println("err bad keys");
    return;
  }
  if (command == "key" && count != 1) {
    Serial.println("err key takes one non-modifier key");
    return;
  }
  pressAndRelease(mods, codes, count);
  Serial.println("ok");
}

void setup() {
  Serial.begin(115200);
  updateLed();
  keyboard.begin();
  Serial.println("ready");
}

void loop() {
  static String buffer;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      handle(buffer);
      buffer = "";
    } else if (buffer.length() < 64) {
      buffer += c;
    }
  }

  static uint32_t lastLed = 0;
  if (millis() - lastLed > 500) {
    lastLed = millis();
    updateLed();
  }
  delay(2);
}
