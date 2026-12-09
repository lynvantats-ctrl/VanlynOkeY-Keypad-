/*
  VanlynOkeY Keypad by Jovanie and Eddielyn
  ESP32-C3 Super Mini - BLE HID Keyboard + Consumer Control
  5x5 matrix, number-first multi-tap (timeout 700ms)

  Walang external library: gumagamit lang ng built-in BLE ng ESP32 Arduino core.
  Rows (GPIO0-4) / Cols (GPIO5-9)
*/

#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLESecurity.h>
#include <BLEHIDDevice.h>
#include <HIDTypes.h>

#define DEVICE_NAME       "VanlynOkeY Keypad BT"
#define MULTITAP_TIMEOUT  700   // ms
#define DEBOUNCE          30    // ms
#define KEY_HOLD_MS       20    // ms (hawak ng bawat key)

// Kailangang nasa itaas ito (bago ang kahit anong function) para hindi mag-error ang
// auto-generated prototypes ng Arduino.
enum SpecialKey {
  BGV, MELODY,
  VOL_UP, VOL_DOWN,
  TEMP_UP, TEMP_DOWN,
  NEXT_SONG, STOP_DELETE,
  PLAY_PAUSE, RESERVE,
  LEFT_KEY, UP_KEY, SELECT_KEY,
  DOWN_KEY, RIGHT_KEY
};

// 5x5 matrix GPIO
const uint8_t ROWS[5] = {0, 1, 2, 3, 4};
const uint8_t COLS[5] = {5, 6, 7, 8, 9};

// ---------------- BLE HID ----------------
BLEHIDDevice *hid;
BLECharacteristic *keyboardInput;
BLECharacteristic *consumerInput;
volatile bool connected = false;

struct KeyboardReport {
  uint8_t modifier;
  uint8_t reserved;
  uint8_t keys[6];
};

KeyboardReport report = {};
const KeyboardReport emptyReport = {};
uint16_t consumerReport = 0;

// HID Report Descriptor: Keyboard (ID 1) + Consumer Control (ID 2)
static const uint8_t reportMap[] = {
  0x05, 0x01, 0x09, 0x06, 0xA1, 0x01,
  0x85, 0x01,
  0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7,
  0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
  0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
  0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65,
  0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,
  0xC0,

  0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01,
  0x85, 0x02,
  0x15, 0x00, 0x26, 0xFF, 0x03,
  0x19, 0x00, 0x2A, 0xFF, 0x03,
  0x75, 0x10, 0x95, 0x01, 0x81, 0x00,
  0xC0
};

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *server) override {
    connected = true;
    Serial.println("BT connected");
  }

  void onDisconnect(BLEServer *server) override {
    connected = false;
    Serial.println("BT disconnected");
    server->getAdvertising()->start();   // mag-advertise ulit
  }
};

// ---------------- Send helpers ----------------
void sendKey(uint8_t key, bool shift = false) {
  if (!connected) return;

  report = {};
  report.modifier = shift ? 0x02 : 0x00;
  report.keys[0] = key;

  keyboardInput->setValue((uint8_t *)&report, sizeof(report));
  keyboardInput->notify();
  delay(KEY_HOLD_MS);

  keyboardInput->setValue((uint8_t *)&emptyReport, sizeof(emptyReport));
  keyboardInput->notify();
  delay(10);
}

void sendCharacter(char ch) {
  uint8_t key = 0;
  bool shift = false;

  if (ch >= 'a' && ch <= 'z')      key = 0x04 + ch - 'a';
  else if (ch >= 'A' && ch <= 'Z') { key = 0x04 + ch - 'A'; shift = true; }
  else if (ch >= '1' && ch <= '9') key = 0x1E + ch - '1';
  else if (ch == '0')              key = 0x27;
  else if (ch == ' ')              key = 0x2C;

  if (key) sendKey(key, shift);
}

void sendConsumer(uint16_t usage) {
  if (!connected) return;

  consumerReport = usage;
  consumerInput->setValue((uint8_t *)&consumerReport, 2);
  consumerInput->notify();
  delay(30);

  consumerReport = 0;
  consumerInput->setValue((uint8_t *)&consumerReport, 2);
  consumerInput->notify();
  delay(10);
}

// ---------------- Special buttons ----------------
// Stop -> Delete (multi-tap): 1st = Media Stop, 2nd (sa loob ng 700ms) = Backspace
uint8_t  stopState = 0;
uint32_t lastStopTap = 0;

void stopDelete() {
  uint32_t now = millis();
  if (stopState == 1 && (now - lastStopTap) <= MULTITAP_TIMEOUT) {
    sendKey(0x2A);              // Delete (Backspace)
    stopState = 0;
  } else {
    sendConsumer(0x00B7);       // Media Stop
    stopState = 1;
  }
  lastStopTap = millis();
}

void specialAction(SpecialKey key) {
  if (key != STOP_DELETE) stopState = 0;

  switch (key) {
    case BGV:         sendKey(0x3A); break;          // F1
    case MELODY:      sendKey(0x3B); break;          // F2

    case VOL_UP:      sendConsumer(0x00E9); break;
    case VOL_DOWN:    sendConsumer(0x00EA); break;

    case TEMP_UP:     sendKey(0x3F); break;          // F6
    case TEMP_DOWN:   sendKey(0x3E); break;          // F5

    case NEXT_SONG:   sendConsumer(0x00B5); break;
    case STOP_DELETE: stopDelete(); break;
    case PLAY_PAUSE:  sendConsumer(0x00CD); break;

    case RESERVE:     sendKey(0x45); break;          // F12

    case LEFT_KEY:    sendKey(0x50); break;
    case UP_KEY:      sendKey(0x52); break;
    case SELECT_KEY:  sendKey(0x28); break;          // Enter
    case DOWN_KEY:    sendKey(0x51); break;
    case RIGHT_KEY:   sendKey(0x4F); break;
  }
}

// ---------------- Keymap ----------------
struct KeyDefinition {
  const char *letters;
  int special;
};

#define TEXT_KEY(x) {x, -1}
#define SPEC_KEY(x) {"", x}

const KeyDefinition keymap[5][5] = {
  { SPEC_KEY(BGV),       TEXT_KEY("1ABC"),     TEXT_KEY("2DEF"),  TEXT_KEY("3GHI"),     SPEC_KEY(MELODY)    },
  { SPEC_KEY(VOL_UP),    TEXT_KEY("4JKL"),     TEXT_KEY("5MNO"),  TEXT_KEY("6PQR"),     SPEC_KEY(TEMP_UP)   },
  { SPEC_KEY(VOL_DOWN),  TEXT_KEY("7STU"),     TEXT_KEY("8VWX"),  TEXT_KEY("9YZ"),      SPEC_KEY(TEMP_DOWN) },
  { SPEC_KEY(NEXT_SONG), SPEC_KEY(STOP_DELETE), TEXT_KEY("0 "),   SPEC_KEY(PLAY_PAUSE), SPEC_KEY(RESERVE)   },
  { SPEC_KEY(LEFT_KEY),  SPEC_KEY(UP_KEY),     SPEC_KEY(SELECT_KEY), SPEC_KEY(DOWN_KEY), SPEC_KEY(RIGHT_KEY) }
};

// ---------------- Multi-tap ----------------
// Ang napiling letra ay ipapadala pagkatapos ng 700ms na walang pindot
// (o kapag ibang button ang pinindot).
char pendingGroup[8] = "";
uint8_t pendingIndex = 0;
uint32_t lastTap = 0;

void flushMultiTap() {
  if (pendingGroup[0]) {
    sendCharacter(pendingGroup[pendingIndex]);
  }
  pendingGroup[0] = '\0';
  pendingIndex = 0;
}

void multiTap(const char *group) {
  stopState = 0;
  uint32_t now = millis();

  if (pendingGroup[0] &&
      strcmp(pendingGroup, group) == 0 &&
      (now - lastTap) <= MULTITAP_TIMEOUT) {

    pendingIndex++;
    if (pendingIndex >= strlen(pendingGroup)) pendingIndex = 0;
    lastTap = now;
    return;
  }

  flushMultiTap();

  strncpy(pendingGroup, group, sizeof(pendingGroup) - 1);
  pendingGroup[sizeof(pendingGroup) - 1] = '\0';
  pendingIndex = 0;
  lastTap = now;
}

// ---------------- Matrix scanning ----------------
// Binabasa sa dalawang direksyon (row->col at col->row) para gumana kahit
// may diode (alin man ang direksyon) o wala. Ang hindi active na pin ay
// high-impedance para walang short kapag sabay ang pindot.
bool stableState[5][5] = {};
bool lastRaw[5][5] = {};
uint32_t changeTime[5][5] = {};

void readMatrix(bool raw[5][5]) {
  for (int r = 0; r < 5; r++)
    for (int c = 0; c < 5; c++) raw[r][c] = false;

  // Direksyon 1: drive ROW
  for (int c = 0; c < 5; c++) pinMode(COLS[c], INPUT_PULLUP);
  for (int r = 0; r < 5; r++) {
    for (int i = 0; i < 5; i++) pinMode(ROWS[i], INPUT);
    pinMode(ROWS[r], OUTPUT);
    digitalWrite(ROWS[r], LOW);
    delayMicroseconds(60);
    for (int c = 0; c < 5; c++)
      if (digitalRead(COLS[c]) == LOW) raw[r][c] = true;
  }
  for (int i = 0; i < 5; i++) pinMode(ROWS[i], INPUT);

  // Direksyon 2: drive COL
  for (int r = 0; r < 5; r++) pinMode(ROWS[r], INPUT_PULLUP);
  for (int c = 0; c < 5; c++) {
    for (int i = 0; i < 5; i++) pinMode(COLS[i], INPUT);
    pinMode(COLS[c], OUTPUT);
    digitalWrite(COLS[c], LOW);
    delayMicroseconds(60);
    for (int r = 0; r < 5; r++)
      if (digitalRead(ROWS[r]) == LOW) raw[r][c] = true;
  }

  // Ibalik sa idle
  for (int i = 0; i < 5; i++) pinMode(COLS[i], INPUT_PULLUP);
  for (int i = 0; i < 5; i++) pinMode(ROWS[i], INPUT);
}

void scanMatrix() {
  static bool raw[5][5];
  readMatrix(raw);
  uint32_t now = millis();

  for (int r = 0; r < 5; r++) {
    for (int c = 0; c < 5; c++) {
      bool pressed = raw[r][c];

      if (pressed != lastRaw[r][c]) {
        lastRaw[r][c] = pressed;
        changeTime[r][c] = now;
      }

      if ((now - changeTime[r][c]) >= DEBOUNCE && stableState[r][c] != pressed) {
        stableState[r][c] = pressed;

        if (pressed) {
          Serial.printf("PRESS R%dC%d (GPIO%d x GPIO%d)\n", r + 1, c + 1, ROWS[r], COLS[c]);
          if (!connected) continue;

          const KeyDefinition &k = keymap[r][c];
          if (k.special >= 0) {
            flushMultiTap();
            specialAction((SpecialKey)k.special);
          } else {
            multiTap(k.letters);
          }
        }
      }
    }
  }
}

// ---------------- Arduino ----------------
void setup() {
  Serial.begin(115200);

  for (int i = 0; i < 5; i++) {
    pinMode(ROWS[i], INPUT);
    pinMode(COLS[i], INPUT_PULLUP);
  }

  BLEDevice::init(DEVICE_NAME);

  // Bonding/pairing (kailangan ng maraming phone/TV para tanggapin ang HID keyboard)
  BLESecurity *security = new BLESecurity();
  security->setAuthenticationMode(ESP_LE_AUTH_BOND);
  security->setCapability(ESP_IO_CAP_NONE);
  security->setInitEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);

  BLEServer *server = BLEDevice::createServer();
  server->setCallbacks(new ServerCallbacks());

  hid = new BLEHIDDevice(server);

  keyboardInput = hid->inputReport(1);
  consumerInput = hid->inputReport(2);

  hid->manufacturer()->setValue("VanlynOkeY");
  hid->pnp(0x02, 0x303A, 0x1001, 0x0100);
  hid->hidInfo(0x00, 0x01);
  hid->reportMap((uint8_t *)reportMap, sizeof(reportMap));
  hid->startServices();
  hid->setBatteryLevel(100);

  BLEAdvertising *advertising = server->getAdvertising();
  advertising->setAppearance(0x03C1);                       // HID Keyboard
  advertising->addServiceUUID(hid->hidService()->getUUID());
  advertising->setScanResponse(true);                       // buong pangalan sa scan response
  advertising->start();

  Serial.println("VanlynOkeY Keypad BT Ready!");
}

void loop() {
  scanMatrix();

  if (pendingGroup[0] && (millis() - lastTap) > MULTITAP_TIMEOUT) {
    flushMultiTap();
  }

  delay(2);
}
