// M5Stack ATOM Lite (ESP32-PICO-D4) を BLE HID Braille (USB-IF Usage Page 0x41) の
// 40 マス点字ディスプレイとして振る舞わせるファームウェア。
//
// 役割:
// - iOS の VoiceOver から送られてくる現在の読み上げ要素の点字（Output Report）を USB シリアルへ出力する。
// - Mac 側から USB シリアルで受け取った指示で、点字ディスプレイのボタン入力（Input Report）を送る。
//
// 動作確認環境: iOS 26.7.1 / esp32:esp32 3.3.7 / NimBLE-Arduino 2.5.0

#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <esp_mac.h>

static const uint8_t LED_PIN = 27;
static const uint8_t REPORT_ID = 1;
static const uint8_t CELLS = 40;
static const size_t INPUT_BYTES = 4 + CELLS / 8;

// USB-IF HUTRR78（Braille Display Usage Page 0x41）の見本ディスクリプタをベースに、
// iOS の BLE HID ドライバに点字ディスプレイとして認識させるための修正を加えたもの:
// 1. Report ID (1) を付与（BLE HID では特性ごとに Report Reference で識別するため必須）
// 2. 8 点セルの Usage を 0x03 に修正（HUTRR78 の見本コードは 0x02 と誤記しているが、仕様表では 0x02 は Braille Row、0x03 が 8 Dot Braille Cell）
// 3. セルの Output を Const (0x91, 0x03) ではなく Data (0x91, 0x02) に変更
// 4. セル数とルーティングキー数を一般的な点字ディスプレイと同じ 40 マスに設定
static const uint8_t REPORT_MAP[] = {
  0x05, 0x41,              // Usage Page (Braille)
  0x09, 0x01,              // Usage (Braille Display)
  0xA1, 0x01,              // Collection (Application)
  0x85, REPORT_ID,         //   Report ID
  0x1A, 0x01, 0x02,        //   Usage Minimum (Braille Keyboard Dot 1)
  0x2A, 0x08, 0x02,        //   Usage Maximum (Braille Keyboard Dot 8)
  0x75, 0x01, 0x95, 0x08,  //   Report Size (1), Report Count (8)
  0x15, 0x00, 0x25, 0x01,  //   Logical Minimum (0), Logical Maximum (1)
  0x81, 0x02,              //   Input (Data, Var, Abs)
  0x0A, 0x0A, 0x02,        //   Usage (Braille Keyboard Left Space)
  0x0A, 0x0B, 0x02,        //   Usage (Braille Keyboard Right Space)
  0x0A, 0x10, 0x02,        //   Usage (Braille Joystick Center)
  0x0A, 0x11, 0x02,        //   Usage (Braille Joystick Up)
  0x0A, 0x12, 0x02,        //   Usage (Braille Joystick Down)
  0x0A, 0x13, 0x02,        //   Usage (Braille Joystick Left)
  0x0A, 0x14, 0x02,        //   Usage (Braille Joystick Right)
  0x95, 0x07,              //   Report Count (7)
  0x81, 0x02,              //   Input (Data, Var, Abs)
  0x95, 0x01, 0x81, 0x03,  //   1 bit pad
  0x0A, 0x0D, 0x02,        //   Usage (Braille Left Controls)
  0xA1, 0x02,              //   Collection (Logical)
  0x05, 0x09,              //     Usage Page (Button)
  0x19, 0x01, 0x29, 0x03,  //     Usage Minimum (1), Usage Maximum (3)
  0x95, 0x03, 0x81, 0x02,  //     Report Count (3), Input (Data, Var, Abs)
  0xC0,                    //   End Collection
  0x05, 0x41,              //   Usage Page (Braille)
  0x0A, 0x0E, 0x02,        //   Usage (Braille Right Controls)
  0xA1, 0x02,              //   Collection (Logical)
  0x05, 0x09,              //     Usage Page (Button)
  0x19, 0x01, 0x29, 0x03,  //     Usage Minimum (1), Usage Maximum (3)
  0x95, 0x03, 0x81, 0x02,  //     Report Count (3), Input (Data, Var, Abs)
  0xC0,                    //   End Collection
  0x75, 0x02, 0x95, 0x01, 0x81, 0x03,  // 2 bit pad
  0x05, 0x41,              //   Usage Page (Braille)
  0x0A, 0x0C, 0x02,        //   Usage (Braille Face Controls)
  0xA1, 0x02,              //   Collection (Logical)
  0x05, 0x09,              //     Usage Page (Button)
  0x19, 0x01, 0x29, 0x04,  //     Usage Minimum (1), Usage Maximum (4)
  0x75, 0x01, 0x95, 0x04,  //     Report Size (1), Report Count (4)
  0x81, 0x02,              //     Input (Data, Var, Abs)
  0x75, 0x04, 0x95, 0x01, 0x81, 0x03,  // 4 bit pad
  0xC0,                    //   End Collection
  0x05, 0x41,              //   Usage Page (Braille)
  0x09, 0x02,              //   Usage (Braille Row)
  0xA1, 0x02,              //   Collection (Logical)
  0x09, 0x03,              //     Usage (8 Dot Braille Cell)
  0x15, 0x00, 0x26, 0xFF, 0x00,  // Logical Minimum (0), Logical Maximum (255)
  0x75, 0x08, 0x95, CELLS, //     Report Size (8), Report Count (CELLS)
  0x91, 0x02,              //     Output (Data, Var, Abs)
  0x09, 0xFA,              //     Usage (Router Set 1)
  0xA1, 0x02,              //     Collection (Logical)
  0x0A, 0x00, 0x01,        //       Usage (Router Key)
  0x15, 0x00, 0x25, 0x01,  //       Logical Minimum (0), Logical Maximum (1)
  0x75, 0x01, 0x95, CELLS, //       Report Size (1), Report Count (CELLS)
  0x81, 0x02,              //       Input (Data, Var, Abs)
  0xC0,                    //     End Collection
  0xC0,                    //   End Collection
  0xC0,                    // End Collection
};

static NimBLEHIDDevice* hid;
static NimBLECharacteristic* input;
static volatile bool connected = false;

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* server, NimBLEConnInfo& info) override {
    connected = true;
    Serial.printf("event connected %s\n", info.getAddress().toString().c_str());
  }
  void onDisconnect(NimBLEServer* server, NimBLEConnInfo& info, int reason) override {
    connected = false;
    Serial.printf("event disconnected reason=%d\n", reason);
    NimBLEDevice::startAdvertising();
  }
  void onAuthenticationComplete(NimBLEConnInfo& info) override {
    Serial.printf("event auth encrypted=%d bonded=%d\n", info.isEncrypted(), info.isBonded());
  }
  void onMTUChange(uint16_t mtu, NimBLEConnInfo& info) override {
    Serial.printf("event mtu %u\n", mtu);
  }
};

// VoiceOver から届く点字（41 バイト = 先頭 Report ID + 40 マス）。
// 1 バイトが 1 マスで、ビット 0〜7 が点 1〜8（ISO/TR 11548-1、Unicode 点字と同じ並び）。
// 16 進文字列と Unicode 点字（U+2800 + 値）の両方をシリアルへ出力する。
class CellCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* characteristic, NimBLEConnInfo& info) override {
    std::string value = characteristic->getValue();
    Serial.print("cells ");
    for (uint8_t byte : value) Serial.printf("%02x", byte);
    Serial.print(" ");
    for (uint8_t byte : value) {
      uint16_t code = 0x2800 + byte;
      Serial.write(0xE0 | (code >> 12));
      Serial.write(0x80 | ((code >> 6) & 0x3F));
      Serial.write(0x80 | (code & 0x3F));
    }
    Serial.println();
  }
};

static bool buttonBit(const String& name, size_t& byteIndex, uint8_t& bit) {
  if (name.startsWith("dot") && name.length() == 4 && name[3] >= '1' && name[3] <= '8') {
    byteIndex = 0; bit = name[3] - '1'; return true;
  }
  static const char* SECOND[] = {"lspace", "rspace", "jcenter", "jup", "jdown", "jleft", "jright"};
  for (uint8_t i = 0; i < 7; i++) {
    if (name == SECOND[i]) { byteIndex = 1; bit = i; return true; }
  }
  if (name.startsWith("left") && name.length() == 5 && name[4] >= '1' && name[4] <= '3') {
    byteIndex = 2; bit = name[4] - '1'; return true;
  }
  if (name.startsWith("right") && name.length() == 6 && name[5] >= '1' && name[5] <= '3') {
    byteIndex = 2; bit = 3 + (name[5] - '1'); return true;
  }
  if (name.startsWith("face") && name.length() == 5 && name[4] >= '1' && name[4] <= '4') {
    byteIndex = 3; bit = name[4] - '1'; return true;
  }
  if (name.startsWith("router")) {
    int cell = name.substring(6).toInt();
    if (cell >= 1 && cell <= CELLS) {
      byteIndex = 4 + (cell - 1) / 8; bit = (cell - 1) % 8; return true;
    }
  }
  return false;
}

static void handle(String line) {
  line.trim();
  line.toLowerCase();
  if (line.length() == 0) return;
  if (line == "status") {
    Serial.printf("ok connected=%d\n", connected);
    return;
  }
  if (line == "clear-bonds") {
    NimBLEDevice::deleteAllBonds();
    Serial.println("ok");
    return;
  }
  if (!line.startsWith("press ")) {
    Serial.println("err unknown command");
    return;
  }
  if (!connected) {
    Serial.println("err not connected");
    return;
  }
  uint8_t report[INPUT_BYTES] = {0};
  String combo = line.substring(6) + "+";
  int start = 0;
  for (int i = 0; i < combo.length(); i++) {
    if (combo[i] != '+') continue;
    size_t byteIndex;
    uint8_t bit;
    if (!buttonBit(combo.substring(start, i), byteIndex, bit)) {
      Serial.println("err bad button");
      return;
    }
    report[byteIndex] |= 1 << bit;
    start = i + 1;
  }
  input->setValue(report, sizeof(report));
  input->notify();
  delay(80);
  memset(report, 0, sizeof(report));
  input->setValue(report, sizeof(report));
  input->notify();
  delay(30);
  Serial.println("ok");
}

void setup() {
  Serial.begin(115200);
  rgbLedWrite(LED_PIN, 0, 0, 24);  // 待ち受け中は青

  // 同じ ATOM Lite に vo-keyboard を書き換えて使う場合でも iPhone 側から別機器に見えるよう、
  // ローカル管理アドレスのビットを立てて MAC アドレスを分ける。
  uint8_t mac[6];
  esp_efuse_mac_get_default(mac);
  mac[0] |= 0x02;
  esp_base_mac_addr_set(mac);

  NimBLEDevice::init("VO Braille");
  NimBLEDevice::setSecurityAuth(BLE_SM_PAIR_AUTHREQ_BOND | BLE_SM_PAIR_AUTHREQ_SC);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  NimBLEDevice::setSecurityInitKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
  NimBLEDevice::setSecurityRespKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);

  NimBLEServer* server = NimBLEDevice::createServer();
  server->setCallbacks(new ServerCallbacks());

  hid = new NimBLEHIDDevice(server);
  hid->setManufacturer("VO Dongle");
  hid->setPnp(0x02, 0x02E5, 0x0002, 0x0100);
  hid->setHidInfo(0x00, 0x01);
  hid->setReportMap((uint8_t*)REPORT_MAP, sizeof(REPORT_MAP));
  input = hid->getInputReport(REPORT_ID);
  hid->getOutputReport(REPORT_ID)->setCallbacks(new CellCallbacks());
  hid->setBatteryLevel(100);
  server->start();

  NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
  advertising->setAppearance(0x03C0);  // Generic HID
  advertising->addServiceUUID(hid->getHidService()->getUUID());
  advertising->enableScanResponse(true);
  NimBLEAdvertisementData scanResponse;
  scanResponse.setName("VO Braille");
  advertising->setScanResponseData(scanResponse);
  NimBLEDevice::startAdvertising();

  Serial.printf("ready %s\n", NimBLEDevice::getAddress().toString().c_str());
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
  static bool shown = false;
  if (shown != connected) {
    shown = connected;
    if (connected) {
      rgbLedWrite(LED_PIN, 0, 24, 0);  // 接続中は緑
    } else {
      rgbLedWrite(LED_PIN, 0, 0, 24);  // 待ち受け中は青
    }
  }
  delay(2);
}
