#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <Preferences.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SH110X.h>
#include <Adafruit_PN532.h>
#include <RF24.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>
#include <TinyGPSPlus.h>
#include <IRremote.hpp>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <WebServer.h>
#include <NimBLEDevice.h>
#include "USB.h"
#include "USBHIDKeyboard.h"

// ==========================================
// 1. HARDCODED WIFI CREDENTIALS & PRE-TYPED MESSAGES
// ==========================================
const char* HOME_WIFI_SSID = "YOUR_WIFI_SSID";
const char* HOME_WIFI_PASS = "YOUR_WIFI_PASS";
const uint16_t LAN_UDP_PORT = 4210;

const char* pagerPresets[] = {
  "Ping from CyberDeck!",
  "On my way back home",
  "Come check my desk",
  "Send Live GPS Fix",
  "@jay comon man we need to go test.101"
};
const int PAGER_COUNT = sizeof(pagerPresets) / sizeof(pagerPresets[0]);

// ==========================================
// 2. PIN DEFINITIONS (ESP32-S3 N16R8 - Exact Physical Wiring)
// ==========================================
#define I2C_SDA       8
#define I2C_SCL       9

#define SPI_MOSI      11
#define SPI_SCK       12
#define SPI_MISO      13

#define HAPTIC_PIN    14

#define NRF_CE        1
#define NRF_CSN       2

#define CC1101_CSN    21
#define CC1101_GDO0   38

#define SD_CS         6
#define SD_SCK        39
#define SD_MOSI       40
#define SD_MISO       41

#define IR_RX_PIN     7
#define IR_TX_PIN     16

#define GPS_TX_PIN    17
#define GPS_RX_PIN    18

#define JOY_X_PIN     4
#define JOY_Y_PIN     5
#define JOY_SW_PIN    15

#define BTN_UP        101
#define BTN_DOWN      102
#define BTN_LEFT      103
#define BTN_RIGHT     104
#define BTN_CENTER    105

#define RGB_PIN       48

const int COMBO_LEN = 4;
const int SYSTEM_COMBO[COMBO_LEN] = { BTN_UP, BTN_RIGHT, BTN_UP, BTN_LEFT };

// ==========================================
// NON-BLOCKING COIN HAPTIC ENGINE & CYBERPET XP
// ==========================================
enum HapticPat : uint8_t {
  HAP_TICK = 0,
  HAP_OK,
  HAP_LVLUP
};

struct HapticEngine {
  int pin = HAPTIC_PIN;
  bool active = false;
  bool motorOn = false;
  uint32_t untilMs = 0;
  uint8_t step = 0;
  uint8_t steps = 0;
  uint16_t onDur[4] = {0};
  uint16_t offDur[4] = {0};

  void begin(int p = HAPTIC_PIN) {
    pin = p;
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
    active = false;
    motorOn = false;
  }

  void play(HapticPat pat) {
    step = 0;
    motorOn = true;
    active = true;
    if (pat == HAP_TICK) {
      steps = 1;
      onDur[0] = 15; offDur[0] = 0;
    } else if (pat == HAP_OK) {
      steps = 2;
      onDur[0] = 22; offDur[0] = 35;
      onDur[1] = 32; offDur[1] = 0;
    } else {
      steps = 3;
      onDur[0] = 25; offDur[0] = 25;
      onDur[1] = 35; offDur[1] = 25;
      onDur[2] = 75; offDur[2] = 0;
    }
    digitalWrite(pin, HIGH);
    untilMs = millis() + onDur[0];
  }

  void update(uint32_t now = millis()) {
    if (!active || (int32_t)(now - untilMs) < 0) return;
    if (motorOn) {
      digitalWrite(pin, LOW);
      motorOn = false;
      if (offDur[step] > 0) {
        untilMs = now + offDur[step];
        return;
      }
    }
    step++;
    if (step >= steps) {
      active = false;
      digitalWrite(pin, LOW);
      return;
    }
    motorOn = true;
    digitalWrite(pin, HIGH);
    untilMs = now + onDur[step];
  }
} haptics;

struct CyberPetXP {
  uint16_t level = 1;
  uint32_t xp = 0;
  uint32_t need = 100;
  Preferences prefs;

  void begin() {
    prefs.begin("pet_xp", false);
    level = max<uint16_t>(1, prefs.getUShort("lvl", 1));
    xp = prefs.getUInt("xp", 0);
    need = 100UL + (uint32_t)(level - 1) * 50UL;
  }

  void addXP(uint16_t pts) {
    xp += pts;
    bool leveledUp = false;
    while (xp >= need) {
      xp -= need;
      level++;
      need = 100UL + (uint32_t)(level - 1) * 50UL;
      leveledUp = true;
    }
    prefs.putUShort("lvl", level);
    prefs.putUInt("xp", xp);
    haptics.play(leveledUp ? HAP_LVLUP : HAP_OK);
  }
} petXP;

// ==========================================
// 3. HARDWARE OBJECTS & CUSTOM 16x16 ICONS
// ==========================================
Adafruit_SH1106G display(128, 64, &Wire, -1);
Adafruit_PN532 nfc(-1, -1, &Wire);
RF24 radio(NRF_CE, NRF_CSN);
SPIClass sdSPI(HSPI);
TinyGPSPlus gps;
HardwareSerial GPS_Serial(2);
USBHIDKeyboard Keyboard;
WiFiUDP lanUdp;
WebServer lanServer(80);

const unsigned char icon_rfid[] PROGMEM = {
  0x00,0x00, 0x3F,0xFC, 0x40,0x02, 0x5F,0xFA, 0x50,0x0A, 0x57,0xEA, 0x54,0x2A, 0x55,0xAA,
  0x55,0xAA, 0x54,0x2A, 0x57,0xEA, 0x50,0x0A, 0x5F,0xFA, 0x40,0x02, 0x3F,0xFC, 0x00,0x00
};

const unsigned char icon_clone[] PROGMEM = {
  0x0F,0xC0, 0x10,0x20, 0x13,0x20, 0x10,0x20, 0x1F,0xFC, 0x02,0x04, 0x02,0x64, 0x02,0x04,
  0x02,0x04, 0x03,0xFC, 0x00,0x00, 0x04,0x20, 0x0E,0x70, 0x04,0x20, 0x00,0x00, 0x00,0x00
};

const unsigned char icon_24g[] PROGMEM = {
  0x07,0xE0, 0x18,0x18, 0x20,0x04, 0x47,0xE2, 0x48,0x12, 0x91,0x89, 0x92,0x49, 0x95,0xA9,
  0x95,0xA9, 0x92,0x49, 0x91,0x89, 0x48,0x12, 0x47,0xE2, 0x20,0x04, 0x18,0x18, 0x07,0xE0
};

const unsigned char icon_subghz[] PROGMEM = {
  0x01,0x80, 0x01,0x80, 0x09,0x90, 0x11,0x88, 0x25,0xA4, 0x29,0x94, 0x21,0x84, 0x11,0x88,
  0x09,0x90, 0x01,0x80, 0x01,0x80, 0x03,0xC0, 0x03,0xC0, 0x07,0xE0, 0x0F,0xF0, 0x00,0x00
};

const unsigned char icon_key[] PROGMEM = {
  0x00,0x00, 0x03,0xC0, 0x04,0x20, 0x08,0x10, 0x08,0x10, 0x04,0x20, 0x03,0xC0, 0x01,0x80,
  0x01,0x80, 0x01,0xE0, 0x01,0x80, 0x01,0xE0, 0x01,0x80, 0x01,0x80, 0x00,0x00, 0x00,0x00
};

const unsigned char icon_gps[] PROGMEM = {
  0x03,0xC0, 0x0C,0x30, 0x10,0x08, 0x23,0xC4, 0x24,0x24, 0x24,0x24, 0x23,0xC4, 0x10,0x08,
  0x10,0x08, 0x08,0x10, 0x08,0x10, 0x04,0x20, 0x02,0x40, 0x01,0x80, 0x00,0x00, 0x00,0x00
};

const unsigned char icon_wifi[] PROGMEM = {
  0x00,0x00, 0x0F,0xF0, 0x30,0x0C, 0x40,0x02, 0x07,0xE0, 0x18,0x18, 0x03,0xC0, 0x04,0x20,
  0x00,0x00, 0x01,0x80, 0x01,0x80, 0x00,0x00, 0x00,0x00, 0x00,0x00, 0x00,0x00, 0x00,0x00
};

const unsigned char icon_ble[] PROGMEM = {
  0x01,0x80, 0x01,0xC0, 0x09,0xA0, 0x05,0x90, 0x03,0xA0, 0x01,0xC0, 0x01,0xC0, 0x03,0xA0,
  0x05,0x90, 0x09,0xA0, 0x01,0xC0, 0x01,0x80, 0x00,0x00, 0x00,0x00, 0x00,0x00, 0x00,0x00
};

const unsigned char icon_ir[] PROGMEM = {
  0x00,0x00, 0x07,0xE0, 0x08,0x10, 0x13,0xC8, 0x14,0x28, 0x01,0x80, 0x00,0x00, 0x03,0xC0,
  0x07,0xE0, 0x07,0xE0, 0x07,0xE0, 0x03,0xC0, 0x01,0x80, 0x01,0x80, 0x01,0x80, 0x00,0x00
};

const unsigned char icon_sys[] PROGMEM = {
  0x01,0x80, 0x19,0x98, 0x3D,0xBC, 0x1F,0xF8, 0x38,0x1C, 0x70,0x0E, 0xE0,0x07, 0x70,0x0E,
  0x38,0x1C, 0x1F,0xF8, 0x3D,0xBC, 0x19,0x98, 0x01,0x80, 0x00,0x00, 0x00,0x00, 0x00,0x00
};

const unsigned char icon_snake[] PROGMEM = {
  0x00,0x00, 0x07,0xF0, 0x08,0x08, 0x0B,0x08, 0x08,0x08, 0x07,0xF0, 0x00,0x10, 0x07,0xF0,
  0x08,0x00, 0x07,0xE0, 0x00,0x10, 0x03,0xE0, 0x00,0x00, 0x00,0x40, 0x00,0xE0, 0x00,0x40
};

const unsigned char icon_pager[] PROGMEM = {
  0x00,0x00, 0x3F,0xFC, 0x40,0x02, 0x4F,0xF2, 0x48,0x12, 0x4F,0xF2, 0x40,0x02, 0x46,0x62,
  0x46,0x62, 0x40,0x02, 0x3F,0xFC, 0x00,0x00, 0x00,0x00, 0x00,0x00, 0x00,0x00, 0x00,0x00
};

const unsigned char* appIcons[] = {
  icon_rfid, icon_clone, icon_24g, icon_subghz, icon_key,   icon_gps,
  icon_wifi, icon_ble,   icon_ir,  icon_ir,     icon_sys,   icon_snake,
  icon_pager
};

const char* menuTitles[] = {
  "NFC SCANNER", "NFC EMULATOR", "2.4G ANALYZER", "SUB-GHZ OOK",
  "HID KEY VAULT", "GPS TRACKER", "WIFI SCANNER", "BLE RADAR",
  "IR CAPTURE", "IR BLASTER", "SYS & TORCH", "SNAKE GAME", "LAN PAGER"
};

const char* shortLabels[] = {
  "NFC", "EMUL", "2.4G", "SUB-G", "VAULT", "GPS",
  "WIFI", "BLE", "IR RX", "IR TX", "SYS", "SNAKE", "PAGER"
};

enum AppState {
  STATE_LOCK, STATE_MENU, STATE_RFID_SCAN, STATE_RFID_CLONE, STATE_NRF_ANALYZER,
  STATE_SUBGHZ_433, STATE_HID_VAULT, STATE_GPS_TRACKER, STATE_WIFI_SCAN,
  STATE_BLE_RADAR, STATE_IR_CAPTURE, STATE_IR_BLAST, STATE_SYS_INFO,
  STATE_SNAKE, STATE_LAN_PAGER
};

AppState currentState = STATE_LOCK;
const int MENU_COUNT = 13;
int menuIndex = 0;

// --- Shared NFC Data ---
uint8_t savedUID[10];
uint8_t savedUIDSize = 0;
String savedUIDStr = "None";
String nfcEmulStatus = "Ready";
String nfcDumpStatus = "Tap to scan & dump";

// --- 2.4 GHz Analyzer ---
const int NUM_CHANNELS = 126;
uint8_t channelHits[NUM_CHANNELS];

// --- Sub-GHz State ---
const float subGhzFreqs[] = { 0.00f, 315.00f, 433.92f, 868.35f, 915.00f };
const int SUBGHZ_BAND_COUNT = 5;
int subGhzBandIdx = 2;
int subGhzRssi = -110;
int subGhzPeak = -110;

#define MAX_OOK_PULSES 512
#define MAX_SD_FILES   12
uint16_t ookDurations[MAX_OOK_PULSES];
uint8_t  ookLevels[MAX_OOK_PULSES];
int      ookPulseCount = 0;
float    ookCapturedFreq = 433.92f;
String   subGhzStatus = "Idle";

String subFiles[MAX_SD_FILES];
int    subFileCount = 0;
int    subFileIdx = 0;
bool   browsingSubDir = false;

// --- HID & BadUSB State ---
const char* hidLabels[] = {"Card 1 Pass", "Card 2 Pass", "WiFi Key", "SD BadUSB >", "Lock Deck", "< Back"};
const char* hidPayloads[] = {"YOUR_PASS_1", "YOUR_PASS_1", "YOUR_WIFI_KEY"};
const int HID_COUNT = 6;
int hidOption = 0;

String badUsbFiles[MAX_SD_FILES];
int    badUsbFileCount = 0;
int    badUsbFileIdx = 0;
bool   browsingBadUsbDir = false;

const char* AUTH_UID_1 = "00 00 00 00";
const char* AUTH_UID_2 = "11 11 11 11";

// --- Wi-Fi & BLE State ---
int wifiNetCount = 0;
int wifiSelected = 0;
bool wifiNeedScan = true;

int bleDevCount = 0;
int bleSelected = 0;
bool bleNeedScan = true;
NimBLEScanResults bleResults;

// --- IR State ---
struct SavedIR {
  bool valid;
  decode_type_t protocol;
  uint16_t address;
  uint16_t command;
  uint32_t rawData;
  char label[12];
};

struct UniversalIR {
  const char* name;
  decode_type_t protocol;
  uint16_t address;
  uint16_t command;
};

const UniversalIR univIrList[] = {
  {"Samsung Pwr", SAMSUNG, 0x0707, 0x02},
  {"LG Power",    NEC,     0x0004, 0x08},
  {"Sony Power",  SONY,    0x0001, 0x15},
  {"NEC TV Pwr1", NEC,     0x0000, 0x0C},
  {"NEC TV Pwr2", NEC,     0x0000, 0x45}
};
const int UNIV_IR_COUNT = sizeof(univIrList) / sizeof(univIrList[0]);

#define MAX_IR_SLOTS 8
SavedIR irVault[MAX_IR_SLOTS];
int irSlotCount = 0;
int irSelected = 0;
int univIrSelected = 0;
bool irBlastUniversalMode = false;
SavedIR lastCapturedIR = {false};

// --- LAN Pager State ---
int pagerSelected = 0;
bool pagerOnline = false;
String lastSentPagerMsg = "Waiting for message...";
String pagerFeedHtml = "";

// --- Snake Game Data ---
const int GRID_W = 32;
const int GRID_H = 12;
int snakeX[120], snakeY[120];
int snakeLen = 4, snakeDir = 1, foodX = 20, foodY = 6, snakeScore = 0;
bool snakeGameOver = false;
unsigned long lastSnakeStep = 0;

// --- Hardware Online Flags ---
bool pn532Online = false, nrfOnline = false, cc1101Online = false, sdOnline = false, torchOn = false;
unsigned long lastBtnTime = 0;
const unsigned long DEBOUNCE_MS = 160;

// --- Lock Screen State ---
int lockCenterX = 2048, lockCenterY = 2048;
int lockEntered[COMBO_LEN];
char lockChars[COMBO_LEN];
int lockStep = 0;
bool lockDenied = false;
unsigned long lockDenyTimer = 0;
bool lockWaitingCenter = false;
unsigned long lockWaitStart = 0;

// ==========================================
// HELPER FUNCTIONS
// ==========================================
void selectSharedSpiDevice(int activeCsPin) {
  digitalWrite(NRF_CSN, HIGH);
  digitalWrite(CC1101_CSN, HIGH);
  if (activeCsPin >= 0) digitalWrite(activeCsPin, LOW);
}

String stripSlashPrefix(String name) {
  int slash = name.lastIndexOf('/');
  return (slash >= 0) ? name.substring(slash + 1) : name;
}

bool readPn532UidString(String &outUid) {
  if (!pn532Online) return false;
  uint8_t uid[7] = {0};
  uint8_t uidLen = 0;
  if (!nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uidLen, 75)) return false;

  savedUIDSize = (uidLen > 10) ? 10 : uidLen;
  outUid = "";
  for (uint8_t i = 0; i < savedUIDSize; i++) {
    savedUID[i] = uid[i];
    if (uid[i] < 0x10) outUid += "0";
    outUid += String(uid[i], HEX);
    if (i < savedUIDSize - 1) outUid += " ";
  }
  outUid.toUpperCase();
  return true;
}

// --- Full NTAG & MIFARE Classic Dump to /nfc/<UID>.nfc ---
void dumpPn532ToSD(String uidStr) {
  if (!sdOnline || !pn532Online) {
    nfcDumpStatus = "No SD or PN532";
    return;
  }
  if (!SD.exists("/nfc")) SD.mkdir("/nfc");

  String cleanName = uidStr;
  cleanName.replace(" ", "_");
  String path = "/nfc/" + cleanName + ".nfc";

  File f = SD.open(path, FILE_WRITE);
  if (!f) {
    nfcDumpStatus = "SD write fail";
    return;
  }

  f.printf("UID: %s\n", uidStr.c_str());

  // 1. Try NTAG / MIFARE Ultralight (4-byte pages)
  uint8_t pageData[4] = {0};
  if (nfc.mifareultralight_ReadPage(0, pageData)) {
    f.println("Type: NTAG/UL");
    int dumpedPages = 0;
    for (uint8_t p = 0; p < 135; p++) {
      uint8_t buf[4] = {0};
      if (!nfc.mifareultralight_ReadPage(p, buf)) break;
      f.printf("P%03d: %02X %02X %02X %02X\n", p, buf[0], buf[1], buf[2], buf[3]);
      dumpedPages++;
    }
    f.printf("TotalPages: %d\n", dumpedPages);
    f.close();
    nfcDumpStatus = "Dumped " + String(dumpedPages) + "p NTAG";
    return;
  }

  // 2. Otherwise try MIFARE Classic 1K (64 blocks, default Key A)
  uint8_t keyA[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
  f.println("Type: MIFARE_1K");
  int dumpedBlocks = 0;

  for (uint8_t blk = 0; blk < 64; blk++) {
    if (blk % 4 == 0) {
      if (!nfc.mifareclassic_AuthenticateBlock(savedUID, savedUIDSize, blk, 0, keyA)) {
        f.printf("Sec%02d: AUTH_FAIL\n", blk / 4);
        blk += 3;
        continue;
      }
    }
    uint8_t data[16] = {0};
    if (nfc.mifareclassic_ReadDataBlock(blk, data)) {
      f.printf("B%02d: ", blk);
      for (int i = 0; i < 16; i++) {
        f.printf("%02X%s", data[i], (i < 15) ? " " : "");
      }
      f.println();
      dumpedBlocks++;
    }
  }
  f.printf("TotalBlocks: %d\n", dumpedBlocks);
  f.close();
  nfcDumpStatus = "Dumped " + String(dumpedBlocks) + "b MIFARE";
}

void saveIrVaultToSD() {
  if (!sdOnline) return;
  SD.remove("/ir_vault.csv");
  File f = SD.open("/ir_vault.csv", FILE_WRITE);
  if (!f) return;
  for (int i = 0; i < irSlotCount; i++) {
    if (irVault[i].valid) {
      f.printf("%d,%u,%u,%lu,%s\n",
               (int)irVault[i].protocol, irVault[i].address, irVault[i].command,
               (unsigned long)irVault[i].rawData, irVault[i].label);
    }
  }
  f.close();
}

void loadIrVaultFromSD() {
  if (!sdOnline || !SD.exists("/ir_vault.csv")) return;
  File f = SD.open("/ir_vault.csv", FILE_READ);
  if (!f) return;
  irSlotCount = 0;
  while (f.available() && irSlotCount < MAX_IR_SLOTS) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() == 0) continue;

    int p1 = line.indexOf(',');
    int p2 = line.indexOf(',', p1 + 1);
    int p3 = line.indexOf(',', p2 + 1);
    int p4 = line.indexOf(',', p3 + 1);
    if (p1 < 0 || p2 < 0 || p3 < 0 || p4 < 0) continue;

    SavedIR item;
    item.valid    = true;
    item.protocol = (decode_type_t)line.substring(0, p1).toInt();
    item.address  = (uint16_t)line.substring(p1 + 1, p2).toInt();
    item.command  = (uint16_t)line.substring(p2 + 1, p3).toInt();
    item.rawData  = (uint32_t)strtoul(line.substring(p3 + 1, p4).c_str(), nullptr, 10);
    line.substring(p4 + 1).toCharArray(item.label, sizeof(item.label));
    irVault[irSlotCount++] = item;
  }
  f.close();
}

void scanBadUsbFolder() {
  badUsbFileCount = 0;
  badUsbFileIdx = 0;
  if (!sdOnline) return;
  if (!SD.exists("/badusb")) SD.mkdir("/badusb");

  File dir = SD.open("/badusb");
  if (!dir) return;
  while (File entry = dir.openNextFile()) {
    if (!entry.isDirectory()) {
      String fname = stripSlashPrefix(String(entry.name()));
      if (fname.endsWith(".txt") && badUsbFileCount < MAX_SD_FILES) {
        badUsbFiles[badUsbFileCount++] = fname;
      }
    }
    entry.close();
  }
  dir.close();
}

void runBadUsbFile(String path) {
  if (!sdOnline || !SD.exists(path)) {
    Keyboard.print("Missing SD script");
    Keyboard.write(KEY_RETURN);
    return;
  }
  File f = SD.open(path, FILE_READ);
  if (!f) return;

  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() == 0 || line.startsWith("#") || line.startsWith("REM ")) continue;

    if (line.startsWith("STRING ")) Keyboard.print(line.substring(7));
    else if (line.startsWith("DELAY ")) delay(constrain(line.substring(6).toInt(), 1, 10000));
    else if (line == "ENTER") Keyboard.write(KEY_RETURN);
    else if (line == "TAB") Keyboard.write(KEY_TAB);
    else if (line == "ESC") Keyboard.write(KEY_ESC);
    else if (line == "GUI r" || line == "WINDOWS r") {
      Keyboard.press(KEY_LEFT_GUI);
      Keyboard.press('r');
      delay(80);
      Keyboard.releaseAll();
    }
    delay(25);
  }
  f.close();
  petXP.addXP(15);
}

void scanSubGhzFolder() {
  subFileCount = 0;
  subFileIdx = 0;
  if (!sdOnline) return;
  if (!SD.exists("/subghz")) SD.mkdir("/subghz");

  File dir = SD.open("/subghz");
  if (!dir) return;
  while (File entry = dir.openNextFile()) {
    if (!entry.isDirectory()) {
      String fname = stripSlashPrefix(String(entry.name()));
      if (fname.endsWith(".sub") && subFileCount < MAX_SD_FILES) {
        subFiles[subFileCount++] = fname;
      }
    }
    entry.close();
  }
  dir.close();
}

void saveSubCaptureNumbered() {
  if (!sdOnline || ookPulseCount <= 12) return;
  if (!SD.exists("/subghz")) SD.mkdir("/subghz");

  int num = 1;
  String path;
  do {
    path = "/subghz/cap_" + String(num++) + ".sub";
  } while (SD.exists(path) && num < 99);

  File f = SD.open(path, FILE_WRITE);
  if (f) {
    f.printf("Freq: %.2f\nPulses: %d\n", ookCapturedFreq, ookPulseCount);
    for (int i = 0; i < ookPulseCount; i++) {
      f.printf("%c%u ", ookLevels[i] ? '+' : '-', ookDurations[i]);
    }
    f.println();
    f.close();
    subGhzStatus = "cap_" + String(num - 1) + ".sub";
  }
}

bool loadSubCaptureFile(String path) {
  if (!sdOnline || !SD.exists(path)) return false;
  File f = SD.open(path, FILE_READ);
  if (!f) return false;

  String fLine = f.readStringUntil('\n');
  f.readStringUntil('\n');
  if (fLine.startsWith("Freq: ")) ookCapturedFreq = fLine.substring(6).toFloat();

  ookPulseCount = 0;
  while (f.available() && ookPulseCount < MAX_OOK_PULSES) {
    String token = f.readStringUntil(' ');
    token.trim();
    if (token.length() < 2) continue;
    ookLevels[ookPulseCount] = (token.charAt(0) == '+') ? 1 : 0;
    ookDurations[ookPulseCount] = (uint16_t)token.substring(1).toInt();
    ookPulseCount++;
  }
  f.close();
  return (ookPulseCount > 12);
}

void captureRawSubGhz() {
  if (!cc1101Online || subGhzFreqs[subGhzBandIdx] == 0.00f) return;

  selectSharedSpiDevice(CC1101_CSN);
  ELECHOUSE_cc1101.setCCMode(0);
  ELECHOUSE_cc1101.setModulation(2);
  ELECHOUSE_cc1101.setMHZ(subGhzFreqs[subGhzBandIdx]);
  ELECHOUSE_cc1101.SetRx();
  selectSharedSpiDevice(-1);

  pinMode(CC1101_GDO0, INPUT);
  ookPulseCount = 0;
  ookCapturedFreq = subGhzFreqs[subGhzBandIdx];

  unsigned long startWait = millis();
  uint8_t prevState = digitalRead(CC1101_GDO0);
  unsigned long lastEdge = micros();

  while (millis() - startWait < 2200 && ookPulseCount < MAX_OOK_PULSES) {
    uint8_t curState = digitalRead(CC1101_GDO0);
    if (curState != prevState) {
      unsigned long nowUs = micros();
      unsigned long dt = nowUs - lastEdge;
      lastEdge = nowUs;
      prevState = curState;
      if (dt >= 80 && dt <= 60000) {
        ookLevels[ookPulseCount] = curState ? 0 : 1;
        ookDurations[ookPulseCount] = (uint16_t)dt;
        ookPulseCount++;
      }
    }
  }

  selectSharedSpiDevice(CC1101_CSN);
  ELECHOUSE_cc1101.setCCMode(1);
  ELECHOUSE_cc1101.SetRx();
  selectSharedSpiDevice(-1);

  if (ookPulseCount > 12) {
    subGhzStatus = "Cap:" + String(ookPulseCount) + "p";
    saveSubCaptureNumbered();
    petXP.addXP(15);
  } else {
    ookPulseCount = 0;
    subGhzStatus = "No signal";
    haptics.play(HAP_TICK);
  }
}

void replayRawSubGhz() {
  if (!cc1101Online || ookPulseCount <= 12) return;

  selectSharedSpiDevice(CC1101_CSN);
  ELECHOUSE_cc1101.setCCMode(0);
  ELECHOUSE_cc1101.setModulation(2);
  ELECHOUSE_cc1101.setMHZ(ookCapturedFreq);
  ELECHOUSE_cc1101.SetTx();
  selectSharedSpiDevice(-1);

  pinMode(CC1101_GDO0, OUTPUT);
  for (int rep = 0; rep < 3; rep++) {
    for (int i = 0; i < ookPulseCount; i++) {
      digitalWrite(CC1101_GDO0, ookLevels[i] ? HIGH : LOW);
      delayMicroseconds(ookDurations[i]);
    }
    digitalWrite(CC1101_GDO0, LOW);
    delay(8);
  }
  pinMode(CC1101_GDO0, INPUT);

  selectSharedSpiDevice(CC1101_CSN);
  ELECHOUSE_cc1101.setCCMode(1);

  if (subGhzFreqs[subGhzBandIdx] == 0.00f) ELECHOUSE_cc1101.setSidle();
  else {
    ELECHOUSE_cc1101.setMHZ(subGhzFreqs[subGhzBandIdx]);
    ELECHOUSE_cc1101.SetRx();
  }
  selectSharedSpiDevice(-1);
  subGhzStatus = "Sent " + String(ookPulseCount) + "p";
  petXP.addXP(15);
}

int readButton() {
  if (millis() - lastBtnTime < DEBOUNCE_MS) return 0;
  int xVal = analogRead(JOY_X_PIN);
  int yVal = analogRead(JOY_Y_PIN);

  if (digitalRead(JOY_SW_PIN) == LOW) { lastBtnTime = millis(); haptics.play(HAP_TICK); return BTN_CENTER; }
  if (xVal < 900)  { lastBtnTime = millis(); haptics.play(HAP_TICK); return BTN_LEFT; }
  if (xVal > 3200) { lastBtnTime = millis(); haptics.play(HAP_TICK); return BTN_RIGHT; }
  if (yVal < 900)  { lastBtnTime = millis(); haptics.play(HAP_TICK); return BTN_UP; }
  if (yVal > 3200) { lastBtnTime = millis(); haptics.play(HAP_TICK); return BTN_DOWN; }
  return 0;
}

void enterLockScreen() {
  lockCenterX = analogRead(JOY_X_PIN);
  lockCenterY = analogRead(JOY_Y_PIN);
  lockStep = 0;
  lockDenied = false;
  lockWaitingCenter = false;
  currentState = STATE_LOCK;
}

void resetSnake() {
  snakeLen = 4; snakeDir = 1; snakeScore = 0; snakeGameOver = false;
  for (int i = 0; i < snakeLen; i++) { snakeX[i] = 10 - i; snakeY[i] = 6; }
  foodX = random(1, GRID_W - 1);
  foodY = random(1, GRID_H - 1);
}

void drawStatusBar(const char* title) {
  display.fillRoundRect(0, 0, 128, 12, 2, SH110X_WHITE);
  display.setTextColor(SH110X_BLACK);
  display.setTextSize(1);
  display.setCursor(4, 2);
  display.print(title);

  display.setCursor(76, 2);
  display.print("L");
  display.print(petXP.level);

  display.setCursor(96, 2);
  display.print(pn532Online  ? "P" : ".");
  display.print(nrfOnline    ? "N" : ".");
  display.print(cc1101Online ? "C" : ".");
  display.print(sdOnline     ? "S" : ".");
  display.setTextColor(SH110X_WHITE);
}

void playBootAnimation() {
  for (int p = 0; p <= 100; p += 20) {
    display.clearDisplay();
    display.drawRoundRect(2, 2, 124, 60, 5, SH110X_WHITE);
    display.drawBitmap(56, 10, icon_24g, 16, 16, SH110X_WHITE);
    display.setTextSize(1);
    display.setTextColor(SH110X_WHITE);
    display.setCursor(31, 30);
    display.print("CYBER OS v2");
    display.drawRoundRect(18, 44, 92, 8, 3, SH110X_WHITE);
    display.fillRoundRect(20, 46, map(p, 0, 100, 2, 88), 4, 2, SH110X_WHITE);
    display.display();
    delay(70);
  }
}

// ==========================================
// SCREEN HANDLERS
// ==========================================
void handleLockScreen() {
  int dx = analogRead(JOY_X_PIN) - lockCenterX;
  int dy = analogRead(JOY_Y_PIN) - lockCenterY;
  const int THRESH = 1100;

  if (lockWaitingCenter) {
    if ((abs(dx) <= THRESH / 2 && abs(dy) <= THRESH / 2) || (millis() - lockWaitStart >= 800)) {
      lockWaitingCenter = false;
    }
  } else {
    int input = 0;
    char label = '-';
    if (abs(dy) > abs(dx) && abs(dy) > THRESH) {
      if (dy < 0) { input = BTN_UP; label = 'U'; }
      else        { input = BTN_DOWN; label = 'D'; }
    } else if (abs(dx) > abs(dy) && abs(dx) > THRESH) {
      if (dx < 0) { input = BTN_LEFT; label = 'L'; }
      else        { input = BTN_RIGHT; label = 'R'; }
    }

    if (input != 0) {
      lockEntered[lockStep] = input;
      lockChars[lockStep] = label;
      lockStep++;
      lockDenied = false;
      lockWaitingCenter = true;
      lockWaitStart = millis();
      haptics.play(HAP_TICK);

      if (lockStep == COMBO_LEN) {
        bool match = true;
        for (int i = 0; i < COMBO_LEN; i++) {
          if (lockEntered[i] != SYSTEM_COMBO[i]) { match = false; break; }
        }
        if (match) {
          lockWaitingCenter = false;
          neopixelWrite(RGB_PIN, 0, 45, 0);
          haptics.play(HAP_OK);
          display.clearDisplay();
          drawStatusBar("SYSTEM UNLOCKED");
          display.fillRoundRect(12, 22, 104, 24, 4, SH110X_WHITE);
          display.setTextColor(SH110X_BLACK);
          display.setCursor(22, 30);
          display.print("ACCESS GRANTED");
          display.display();
          delay(500);
          neopixelWrite(RGB_PIN, 0, 0, 0);
          currentState = STATE_MENU;
          return;
        } else {
          neopixelWrite(RGB_PIN, 50, 0, 0);
          haptics.play(HAP_OK);
          lockDenied = true;
          lockDenyTimer = millis();
          lockStep = 0;
          delay(200);
          neopixelWrite(RGB_PIN, 0, 0, 0);
        }
      }
    }
  }

  if (digitalRead(JOY_SW_PIN) == LOW) {
    lockStep = 0; lockDenied = false; lockWaitingCenter = false;
    haptics.play(HAP_TICK);
    delay(150);
  }

  display.clearDisplay();
  drawStatusBar("SYSTEM LOCKED");
  display.setTextSize(2);
  for (int i = 0; i < COMBO_LEN; i++) {
    int boxX = 16 + (i * 26);
    int boxY = 18;
    if (i == lockStep) {
      display.fillRoundRect(boxX, boxY, 18, 22, 3, SH110X_WHITE);
      display.setTextColor(SH110X_BLACK);
    } else {
      display.drawRoundRect(boxX, boxY, 18, 22, 3, SH110X_WHITE);
      display.setTextColor(SH110X_WHITE);
    }
    display.setCursor(boxX + 4, boxY + 4);
    display.print(i < lockStep ? lockChars[i] : '-');
  }
  display.setTextSize(1);
  display.setTextColor(SH110X_WHITE);
  display.setCursor(6, 52);
  if (lockDenied && millis() - lockDenyTimer < 1500) display.print(" >> ACCESS DENIED <<");
  else display.print("Flick Combo  [OK]Clr");
  display.display();
}

void renderMenu() {
  display.clearDisplay();
  drawStatusBar(menuTitles[menuIndex]);
  int startIdx = (menuIndex / 6) * 6;

  for (int i = 0; i < 6; i++) {
    int idx = startIdx + i;
    if (idx >= MENU_COUNT) break;
    int x = 2 + ((i % 3) * 42);
    int y = 14 + ((i / 3) * 25);

    if (idx == menuIndex) {
      display.fillRoundRect(x, y, 40, 23, 3, SH110X_WHITE);
      display.drawBitmap(x + 12, y + 1, appIcons[idx], 16, 16, SH110X_BLACK);
      display.setTextColor(SH110X_BLACK);
      display.setCursor(x + (40 - strlen(shortLabels[idx]) * 6) / 2, y + 15);
      display.print(shortLabels[idx]);
    } else {
      display.drawRoundRect(x, y, 40, 23, 3, SH110X_WHITE);
      display.drawBitmap(x + 12, y + 3, appIcons[idx], 16, 16, SH110X_WHITE);
    }
  }
  display.display();
}

void handleRfidScan(int btn) {
  if (btn == BTN_LEFT) { currentState = STATE_MENU; return; }

  String uidStr = "";
  if (readPn532UidString(uidStr)) {
    savedUIDStr = uidStr;
    if (sdOnline) {
      File f = SD.open("/rfid_log.txt", FILE_APPEND);
      if (f) { f.println(savedUIDStr); f.close(); }
      dumpPn532ToSD(savedUIDStr);
    } else {
      nfcDumpStatus = "UID saved (No SD)";
    }
    neopixelWrite(RGB_PIN, 0, 40, 0);
    petXP.addXP(15);
    delay(80);
    neopixelWrite(RGB_PIN, 0, 0, 0);
  }

  display.clearDisplay();
  drawStatusBar("NFC SCANNER");
  display.drawRoundRect(2, 15, 124, 37, 4, SH110X_WHITE);
  if (!pn532Online) {
    display.setCursor(8, 22); display.print("PN532 offline (0x24)");
    display.setCursor(8, 34); display.print("Check SDA=8 SCL=9");
  } else {
    display.setCursor(8, 19); display.print("UID: " + savedUIDStr);
    display.drawFastHLine(6, 30, 116, SH110X_WHITE);
    display.setCursor(8, 36); display.print(nfcDumpStatus);
  }
  display.setCursor(4, 55); display.print("[<] Back");
  display.display();
}

void handleRfidClone(int btn) {
  if (btn == BTN_LEFT) {
    nfcEmulStatus = "Ready";
    if (pn532Online) nfc.SAMConfig();
    currentState = STATE_MENU;
    return;
  }

  if (btn == BTN_CENTER && pn532Online) {
    display.clearDisplay();
    drawStatusBar("NFC EMULATOR");
    display.drawRoundRect(2, 15, 124, 37, 4, SH110X_WHITE);
    display.setCursor(8, 23); display.print("Emulating target...");
    display.setCursor(8, 35); display.print("Hold near phone/reader");
    display.display();

    if (nfc.AsTarget()) {
      nfcEmulStatus = "Polled by reader!";
      neopixelWrite(RGB_PIN, 0, 45, 0);
      petXP.addXP(20);
      delay(150);
      neopixelWrite(RGB_PIN, 0, 0, 0);
    } else {
      nfcEmulStatus = "No reader polled";
    }
    nfc.SAMConfig();
  }

  display.clearDisplay();
  drawStatusBar("NFC EMULATOR");
  display.drawRoundRect(2, 15, 124, 37, 4, SH110X_WHITE);
  if (!pn532Online) {
    display.setCursor(8, 26); display.print("PN532 offline (0x24)");
  } else {
    display.setCursor(8, 19); display.print("Last: " + savedUIDStr);
    display.drawFastHLine(6, 29, 116, SH110X_WHITE);
    display.setCursor(8, 35); display.print(nfcEmulStatus);
  }
  display.setCursor(4, 55); display.print("[<] Back  [OK] Emul");
  display.display();
}

void handleNrfAnalyzer(int btn) {
  if (btn == BTN_LEFT) { selectSharedSpiDevice(-1); currentState = STATE_MENU; return; }
  if (btn == BTN_CENTER) memset(channelHits, 0, sizeof(channelHits));

  display.clearDisplay();
  drawStatusBar("2.4G RX SCAN");
  if (!nrfOnline) {
    display.drawRoundRect(2, 16, 124, 35, 4, SH110X_WHITE);
    display.setCursor(8, 23); display.print("NRF24 offline!");
    display.setCursor(8, 35); display.print("Check CE=1 CSN=2");
    display.setCursor(4, 55); display.print("[<] Back");
    display.display();
    return;
  }

  selectSharedSpiDevice(NRF_CSN);
  for (int i = 0; i < NUM_CHANNELS; i++) if (channelHits[i] > 0) channelHits[i]--;
  for (int sweep = 0; sweep < 3; sweep++) {
    for (int ch = 0; ch < NUM_CHANNELS; ch++) {
      radio.setChannel(ch);
      radio.startListening();
      delayMicroseconds(260);
      if (radio.testRPD() && channelHits[ch] < 36) channelHits[ch] += 10;
      radio.stopListening();
    }
  }
  selectSharedSpiDevice(-1);

  for (int ch = 0; ch < NUM_CHANNELS; ch++) {
    if (channelHits[ch] > 0) display.drawFastVLine(ch + 1, 51 - channelHits[ch], channelHits[ch], SH110X_WHITE);
  }
  display.drawFastHLine(0, 52, 128, SH110X_WHITE);
  display.setCursor(4, 55); display.print("[<] Back  [OK] Clear");
  display.display();
}

void handleSubGhz(int btn) {
  if (browsingSubDir) {
    if (btn == BTN_LEFT) { browsingSubDir = false; return; }
    if (subFileCount > 0) {
      if (btn == BTN_UP)   subFileIdx = (subFileIdx - 1 + subFileCount) % subFileCount;
      if (btn == BTN_DOWN) subFileIdx = (subFileIdx + 1) % subFileCount;
      if (btn == BTN_CENTER || btn == BTN_RIGHT) {
        if (loadSubCaptureFile("/subghz/" + subFiles[subFileIdx])) {
          subGhzStatus = subFiles[subFileIdx];
          browsingSubDir = false;
          replayRawSubGhz();
          neopixelWrite(RGB_PIN, 45, 25, 0);
          delay(120);
          neopixelWrite(RGB_PIN, 0, 0, 0);
        }
        return;
      }
    }

    display.clearDisplay();
    char hdr[20];
    snprintf(hdr, sizeof(hdr), "SUB FILES (%d)", subFileCount);
    drawStatusBar(hdr);

    if (subFileCount == 0) {
      display.drawRoundRect(2, 16, 124, 35, 4, SH110X_WHITE);
      display.setCursor(10, 29); display.print("No .sub files on SD");
    } else {
      int startIdx = (subFileIdx / 3) * 3;
      for (int i = 0; i < 3 && (startIdx + i) < subFileCount; i++) {
        int idx = startIdx + i;
        int y = 15 + (i * 12);
        if (idx == subFileIdx) {
          display.fillRoundRect(2, y - 1, 124, 11, 2, SH110X_WHITE);
          display.setTextColor(SH110X_BLACK);
        } else display.setTextColor(SH110X_WHITE);
        display.setCursor(6, y + 1);
        display.print(subFiles[idx]);
      }
      display.setTextColor(SH110X_WHITE);
    }
    display.setCursor(4, 55); display.print("[<] Back  [OK] Replay");
    display.display();
    return;
  }

  if (btn == BTN_LEFT) { selectSharedSpiDevice(-1); currentState = STATE_MENU; return; }

  if (btn == BTN_UP || btn == BTN_DOWN) {
    subGhzBandIdx = (btn == BTN_UP)
      ? (subGhzBandIdx - 1 + SUBGHZ_BAND_COUNT) % SUBGHZ_BAND_COUNT
      : (subGhzBandIdx + 1) % SUBGHZ_BAND_COUNT;
    subGhzRssi = -110; subGhzPeak = -110;
    if (cc1101Online) {
      selectSharedSpiDevice(CC1101_CSN);
      if (subGhzFreqs[subGhzBandIdx] == 0.00f) ELECHOUSE_cc1101.setSidle();
      else { ELECHOUSE_cc1101.setMHZ(subGhzFreqs[subGhzBandIdx]); ELECHOUSE_cc1101.SetRx(); }
      selectSharedSpiDevice(-1);
    }
  }

  if (btn == BTN_CENTER && cc1101Online && subGhzFreqs[subGhzBandIdx] > 0.00f) {
    display.clearDisplay();
    drawStatusBar("OOK CAPTURING");
    display.drawRoundRect(4, 20, 120, 26, 4, SH110X_WHITE);
    display.setCursor(10, 29); display.print("Press remote now...");
    display.display();
    captureRawSubGhz();
    neopixelWrite(RGB_PIN, ookPulseCount > 12 ? 0 : 40, ookPulseCount > 12 ? 40 : 0, 0);
    delay(120);
    neopixelWrite(RGB_PIN, 0, 0, 0);
  }

  if (btn == BTN_RIGHT && cc1101Online) {
    if (sdOnline) {
      scanSubGhzFolder();
      if (subFileCount > 0) { browsingSubDir = true; return; }
    }
    if (ookPulseCount > 12) {
      replayRawSubGhz();
      neopixelWrite(RGB_PIN, 45, 25, 0);
      delay(120);
      neopixelWrite(RGB_PIN, 0, 0, 0);
    }
  }

  bool bandOff = (subGhzFreqs[subGhzBandIdx] == 0.00f);
  display.clearDisplay();
  if (bandOff) drawStatusBar("SUB-GHZ OFF");
  else {
    char barTitle[18];
    snprintf(barTitle, sizeof(barTitle), "%.2f MHz", subGhzFreqs[subGhzBandIdx]);
    drawStatusBar(barTitle);
  }

  if (!cc1101Online) {
    display.drawRoundRect(2, 16, 124, 35, 4, SH110X_WHITE);
    display.setCursor(8, 23); display.print("CC1101 offline!");
    display.setCursor(8, 35); display.print("Check CSN=21 GDO0=38");
    display.setCursor(4, 55); display.print("[<] Back");
    display.display();
    return;
  }

  if (bandOff) {
    display.drawRoundRect(2, 15, 124, 37, 4, SH110X_WHITE);
    display.setCursor(8, 22); display.print("Radio: IDLE / OFF");
    display.setCursor(8, 34); display.print("U/D to select band");
    display.setCursor(2, 55); display.print("[<]Bk [U/D]Band [>]SD");
    display.display();
    return;
  }

  selectSharedSpiDevice(CC1101_CSN);
  ELECHOUSE_cc1101.SetRx();
  subGhzRssi = ELECHOUSE_cc1101.getRssi();
  selectSharedSpiDevice(-1);
  if (subGhzRssi > subGhzPeak) subGhzPeak = subGhzRssi;

  int barWidth = constrain(map(subGhzRssi, -110, -20, 2, 116), 2, 116);
  display.drawRoundRect(2, 15, 124, 37, 4, SH110X_WHITE);
  display.setCursor(8, 19); display.printf("%ddBm %s", subGhzRssi, subGhzStatus.c_str());
  display.setCursor(8, 29); display.printf("Peak:%ddBm Buf:%d", subGhzPeak, ookPulseCount);
  display.drawRoundRect(6, 40, 116, 8, 2, SH110X_WHITE);
  display.fillRoundRect(6, 40, barWidth, 8, 2, SH110X_WHITE);
  display.setCursor(2, 55); display.print("[<]Bk [OK]Cap [>]Files");
  display.display();
}

void handleHidVault(int btn) {
  if (browsingBadUsbDir) {
    if (btn == BTN_LEFT) { browsingBadUsbDir = false; return; }
    if (badUsbFileCount > 0) {
      if (btn == BTN_UP)   badUsbFileIdx = (badUsbFileIdx - 1 + badUsbFileCount) % badUsbFileCount;
      if (btn == BTN_DOWN) badUsbFileIdx = (badUsbFileIdx + 1) % badUsbFileCount;
      if (btn == BTN_CENTER || btn == BTN_RIGHT) {
        display.clearDisplay();
        drawStatusBar("BADUSB RUN");
        display.fillRoundRect(8, 24, 112, 20, 4, SH110X_WHITE);
        display.setTextColor(SH110X_BLACK);
        display.setCursor(12, 30);
        display.print(badUsbFiles[badUsbFileIdx]);
        display.display();
        neopixelWrite(RGB_PIN, 0, 45, 45);
        runBadUsbFile("/badusb/" + badUsbFiles[badUsbFileIdx]);
        delay(300);
        neopixelWrite(RGB_PIN, 0, 0, 0);
        return;
      }
    }

    display.clearDisplay();
    char hdr[20];
    snprintf(hdr, sizeof(hdr), "BADUSB (%d)", badUsbFileCount);
    drawStatusBar(hdr);

    if (badUsbFileCount == 0) {
      display.drawRoundRect(2, 16, 124, 35, 4, SH110X_WHITE);
      display.setCursor(8, 23); display.print("Put .txt scripts in");
      display.setCursor(8, 35); display.print("/badusb/ on MicroSD");
    } else {
      int startIdx = (badUsbFileIdx / 3) * 3;
      for (int i = 0; i < 3 && (startIdx + i) < badUsbFileCount; i++) {
        int idx = startIdx + i;
        int y = 15 + (i * 12);
        if (idx == badUsbFileIdx) {
          display.fillRoundRect(2, y - 1, 124, 11, 2, SH110X_WHITE);
          display.setTextColor(SH110X_BLACK);
        } else display.setTextColor(SH110X_WHITE);
        display.setCursor(6, y + 1);
        display.print(badUsbFiles[idx]);
      }
      display.setTextColor(SH110X_WHITE);
    }
    display.setCursor(4, 55); display.print("[<] Back  [OK] Run");
    display.display();
    return;
  }

  if (btn == BTN_LEFT) { hidOption = 0; currentState = STATE_MENU; return; }
  if (btn == BTN_UP)   hidOption = (hidOption - 1 + HID_COUNT) % HID_COUNT;
  if (btn == BTN_DOWN) hidOption = (hidOption + 1) % HID_COUNT;

  bool triggered = false;
  int targetSlot = hidOption;

  if (btn == BTN_CENTER || btn == BTN_RIGHT) {
    if (hidOption == HID_COUNT - 1) { hidOption = 0; currentState = STATE_MENU; return; }
    if (hidOption == 4) { hidOption = 0; enterLockScreen(); return; }
    if (hidOption == 3) { scanBadUsbFolder(); browsingBadUsbDir = true; return; }
    triggered = true;
  }

  String scanned = "";
  if (readPn532UidString(scanned)) {
    if (scanned == AUTH_UID_1) { targetSlot = 0; triggered = true; neopixelWrite(RGB_PIN, 0, 45, 0); }
    else if (scanned == AUTH_UID_2) { targetSlot = 1; triggered = true; neopixelWrite(RGB_PIN, 0, 45, 45); }
    else {
      display.clearDisplay();
      drawStatusBar("HID KEY VAULT");
      display.drawRoundRect(6, 22, 116, 24, 4, SH110X_WHITE);
      display.setCursor(14, 30); display.print("DENIED: Unknown ID");
      display.display();
      neopixelWrite(RGB_PIN, 50, 0, 0);
      haptics.play(HAP_OK);
      delay(600);
      neopixelWrite(RGB_PIN, 0, 0, 0);
      return;
    }
  }

  display.clearDisplay();
  drawStatusBar("HID KEY VAULT");
  if (triggered && targetSlot < 3) {
    display.fillRoundRect(8, 24, 112, 20, 4, SH110X_WHITE);
    display.setTextColor(SH110X_BLACK);
    display.setCursor(14, 30); display.print("TYPING "); display.print(hidLabels[targetSlot]);
    display.display();
    Keyboard.print(hidPayloads[targetSlot]);
    delay(50);
    Keyboard.write(KEY_RETURN);
    petXP.addXP(10);
    delay(350);
    neopixelWrite(RGB_PIN, 0, 0, 0);
    return;
  }

  int startIdx = (hidOption / 4) * 4;
  for (int i = 0; i < 4 && (startIdx + i) < HID_COUNT; i++) {
    int idx = startIdx + i;
    int y = 15 + (i * 12);
    if (idx == hidOption) {
      display.fillRoundRect(4, y - 1, 120, 11, 3, SH110X_WHITE);
      display.setTextColor(SH110X_BLACK);
    } else display.setTextColor(SH110X_WHITE);
    display.setCursor(10, y + 1);
    display.print(hidLabels[idx]);
  }
  display.display();
}

void handleGpsTracker(int btn) {
  if (btn == BTN_LEFT) { currentState = STATE_MENU; return; }
  while (GPS_Serial.available() > 0) gps.encode(GPS_Serial.read());

  if (btn == BTN_CENTER && gps.location.isValid() && sdOnline) {
    File f = SD.open("/gps_log.csv", FILE_APPEND);
    if (f) {
      f.printf("%.6f,%.6f,%.1f\n", gps.location.lat(), gps.location.lng(), gps.speed.kmph());
      f.close();
      neopixelWrite(RGB_PIN, 0, 40, 0);
      petXP.addXP(15);
      delay(80);
      neopixelWrite(RGB_PIN, 0, 0, 0);
    }
  }

  display.clearDisplay();
  drawStatusBar("GPS TRACKER");
  display.drawRoundRect(2, 15, 124, 37, 4, SH110X_WHITE);
  display.setCursor(8, 19);
  display.printf("Sats:%d   Fix:%s", gps.satellites.value(), gps.location.isValid() ? "LOCK" : "WAIT");
  if (gps.location.isValid()) {
    display.setCursor(8, 29); display.printf("Lat: %.5f", gps.location.lat());
    display.setCursor(8, 39); display.printf("Lng: %.5f  %.0fkm/h", gps.location.lng(), gps.speed.kmph());
  } else {
    display.setCursor(8, 30); display.print("Acquiring sky fix...");
    display.setCursor(8, 40); display.printf("RX Bytes: %lu", gps.charsProcessed());
  }
  display.setCursor(4, 55); display.print(sdOnline ? "[<] Back  [OK] Log" : "[<] Back");
  display.display();
}

void handleWifiScan(int btn) {
  if (btn == BTN_LEFT) { WiFi.scanDelete(); WiFi.mode(WIFI_OFF); wifiNeedScan = true; currentState = STATE_MENU; return; }
  if (btn == BTN_CENTER) wifiNeedScan = true;

  if (wifiNeedScan) {
    display.clearDisplay();
    drawStatusBar("WIFI SCANNER");
    display.drawRoundRect(8, 22, 112, 22, 4, SH110X_WHITE);
    display.setCursor(16, 29); display.print("Scanning Wi-Fi...");
    display.display();
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(true);
    delay(60);
    WiFi.scanDelete();
    wifiNetCount = WiFi.scanNetworks();
    wifiSelected = 0;
    wifiNeedScan = false;
    petXP.addXP(10);
  }

  if (wifiNetCount > 0) {
    if (btn == BTN_UP)   wifiSelected = (wifiSelected - 1 + wifiNetCount) % wifiNetCount;
    if (btn == BTN_DOWN) wifiSelected = (wifiSelected + 1) % wifiNetCount;
  }

  display.clearDisplay();
  char buf[20];
  snprintf(buf, sizeof(buf), "WIFI (%d)", wifiNetCount);
  drawStatusBar(buf);

  if (wifiNetCount <= 0) {
    display.drawRoundRect(2, 16, 124, 35, 4, SH110X_WHITE);
    display.setCursor(12, 29); display.print("No networks found");
  } else {
    int startIdx = (wifiSelected / 3) * 3;
    for (int i = 0; i < 3 && (startIdx + i) < wifiNetCount; i++) {
      int idx = startIdx + i;
      int y = 15 + (i * 12);
      if (idx == wifiSelected) {
        display.fillRoundRect(2, y - 1, 124, 11, 2, SH110X_WHITE);
        display.setTextColor(SH110X_BLACK);
      } else display.setTextColor(SH110X_WHITE);
      String name = WiFi.SSID(idx);
      if (name.length() == 0) name = "<Hidden>";
      if (name.length() > 11) name = name.substring(0, 11);
      display.setCursor(5, y + 1); display.print(name);
      display.setCursor(84, y + 1); display.printf("%ddB", WiFi.RSSI(idx));
    }
    display.setTextColor(SH110X_WHITE);
  }
  display.setCursor(4, 55); display.print("[<] Back  [OK] Scan");
  display.display();
}

void handleBleRadar(int btn) {
  if (btn == BTN_LEFT) { NimBLEDevice::deinit(true); bleNeedScan = true; currentState = STATE_MENU; return; }
  if (btn == BTN_CENTER) bleNeedScan = true;

  if (bleNeedScan) {
    display.clearDisplay();
    drawStatusBar("BLE RADAR");
    display.drawRoundRect(8, 22, 112, 22, 4, SH110X_WHITE);
    display.setCursor(14, 29); display.print("Scanning BLE (3s)");
    display.display();
    NimBLEDevice::init("");
    NimBLEScan* pScan = NimBLEDevice::getScan();
    pScan->setActiveScan(true);
    pScan->clearResults();
    pScan->start(3000, false);
    bleResults = pScan->getResults();
    bleDevCount = bleResults.getCount();
    bleSelected = 0;
    bleNeedScan = false;
    petXP.addXP(10);
  }

  if (bleDevCount > 0) {
    if (btn == BTN_UP)   bleSelected = (bleSelected - 1 + bleDevCount) % bleDevCount;
    if (btn == BTN_DOWN) bleSelected = (bleSelected + 1) % bleDevCount;
  }

  display.clearDisplay();
  char buf[20];
  snprintf(buf, sizeof(buf), "BLE RADAR (%d)", bleDevCount);
  drawStatusBar(buf);

  if (bleDevCount <= 0) {
    display.drawRoundRect(2, 16, 124, 35, 4, SH110X_WHITE);
    display.setCursor(16, 29); display.print("No BLE devices");
  } else {
    int startIdx = (bleSelected / 3) * 3;
    for (int i = 0; i < 3 && (startIdx + i) < bleDevCount; i++) {
      int idx = startIdx + i;
      const NimBLEAdvertisedDevice* dev = bleResults.getDevice(idx);
      int y = 15 + (i * 12);
      if (idx == bleSelected) {
        display.fillRoundRect(2, y - 1, 124, 11, 2, SH110X_WHITE);
        display.setTextColor(SH110X_BLACK);
      } else display.setTextColor(SH110X_WHITE);
      String label = dev->haveName() ? String(dev->getName().c_str())
                                     : String(dev->getAddress().toString().c_str());
      if (label.length() > 11) label = label.substring(0, 11);
      display.setCursor(5, y + 1); display.print(label);
      display.setCursor(84, y + 1); display.printf("%ddB", dev->getRSSI());
    }
    display.setTextColor(SH110X_WHITE);
  }
  display.setCursor(4, 55); display.print("[<] Back  [OK] Scan");
  display.display();
}

void handleIrCapture(int btn) {
  if (btn == BTN_LEFT) { currentState = STATE_MENU; return; }

  if (IrReceiver.decode()) {
    if (IrReceiver.decodedIRData.protocol != UNKNOWN &&
        !(IrReceiver.decodedIRData.flags & IRDATA_FLAGS_IS_REPEAT)) {
      lastCapturedIR.valid    = true;
      lastCapturedIR.protocol = IrReceiver.decodedIRData.protocol;
      lastCapturedIR.address  = IrReceiver.decodedIRData.address;
      lastCapturedIR.command  = IrReceiver.decodedIRData.command;
      lastCapturedIR.rawData  = IrReceiver.decodedIRData.decodedRawData;
      snprintf(lastCapturedIR.label, sizeof(lastCapturedIR.label), "%s#%d",
               getProtocolString(lastCapturedIR.protocol), irSlotCount + 1);
      neopixelWrite(RGB_PIN, 0, 35, 35);
      haptics.play(HAP_OK);
      delay(60);
      neopixelWrite(RGB_PIN, 0, 0, 0);
    }
    IrReceiver.resume();
  }

  if (btn == BTN_CENTER && lastCapturedIR.valid) {
    int idx = (irSlotCount < MAX_IR_SLOTS) ? irSlotCount++ : (MAX_IR_SLOTS - 1);
    irVault[idx] = lastCapturedIR;
    saveIrVaultToSD();
    neopixelWrite(RGB_PIN, 0, 45, 0);
    petXP.addXP(15);
    delay(120);
    neopixelWrite(RGB_PIN, 0, 0, 0);
  }

  display.clearDisplay();
  drawStatusBar("IR CAPTURE [7]");
  display.drawRoundRect(2, 15, 124, 37, 4, SH110X_WHITE);
  if (!lastCapturedIR.valid) {
    display.setCursor(8, 23); display.print("Point remote &");
    display.setCursor(8, 35); display.print("press any button...");
  } else {
    display.setCursor(8, 19); display.printf("Proto: %s", getProtocolString(lastCapturedIR.protocol));
    display.setCursor(8, 29); display.printf("Addr:0x%X Cmd:0x%X", lastCapturedIR.address, lastCapturedIR.command);
    display.setCursor(8, 39); display.printf("Slots: %d/%d %s", irSlotCount, MAX_IR_SLOTS, sdOnline ? "[SD]" : "");
  }
  display.setCursor(4, 55); display.print("[<] Back  [OK] Save");
  display.display();
}

void handleIrBlast(int btn) {
  if (btn == BTN_LEFT) { currentState = STATE_MENU; return; }
  if (btn == BTN_RIGHT) irBlastUniversalMode = !irBlastUniversalMode;

  if (irBlastUniversalMode) {
    if (btn == BTN_UP)   univIrSelected = (univIrSelected - 1 + UNIV_IR_COUNT) % UNIV_IR_COUNT;
    if (btn == BTN_DOWN) univIrSelected = (univIrSelected + 1) % UNIV_IR_COUNT;
    if (btn == BTN_CENTER) {
      const UniversalIR &u = univIrList[univIrSelected];
      IrSender.write(u.protocol, u.address, u.command, 3);
      neopixelWrite(RGB_PIN, 45, 25, 0);
      petXP.addXP(10);
      delay(150);
      neopixelWrite(RGB_PIN, 0, 0, 0);
    }

    display.clearDisplay();
    drawStatusBar("IR UNIV TV [16]");
    int startIdx = (univIrSelected / 3) * 3;
    for (int i = 0; i < 3 && (startIdx + i) < UNIV_IR_COUNT; i++) {
      int idx = startIdx + i;
      int y = 15 + (i * 12);
      if (idx == univIrSelected) {
        display.fillRoundRect(2, y - 1, 124, 11, 2, SH110X_WHITE);
        display.setTextColor(SH110X_BLACK);
      } else display.setTextColor(SH110X_WHITE);
      display.setCursor(6, y + 1);
      display.printf("%s 0x%X", univIrList[idx].name, univIrList[idx].command);
    }
    display.setTextColor(SH110X_WHITE);
    display.setCursor(2, 55); display.print("[<]Bk [OK]Tx [>]Vault");
    display.display();
    return;
  }

  if (irSlotCount > 0) {
    if (btn == BTN_UP)   irSelected = (irSelected - 1 + irSlotCount) % irSlotCount;
    if (btn == BTN_DOWN) irSelected = (irSelected + 1) % irSlotCount;
    if (btn == BTN_CENTER) {
      SavedIR &sig = irVault[irSelected];
      IrSender.write(sig.protocol, sig.address, sig.command, 2);
      neopixelWrite(RGB_PIN, 45, 25, 0);
      petXP.addXP(10);
      delay(150);
      neopixelWrite(RGB_PIN, 0, 0, 0);
    }
  }

  display.clearDisplay();
  drawStatusBar("IR VAULT [16]");
  if (irSlotCount == 0) {
    display.drawRoundRect(2, 16, 124, 35, 4, SH110X_WHITE);
    display.setCursor(10, 23); display.print("No saved IR codes");
    display.setCursor(10, 35); display.print("Press [>] for Univ TV");
  } else {
    int startIdx = (irSelected / 3) * 3;
    for (int i = 0; i < 3 && (startIdx + i) < irSlotCount; i++) {
      int idx = startIdx + i;
      int y = 15 + (i * 12);
      if (idx == irSelected) {
        display.fillRoundRect(2, y - 1, 124, 11, 2, SH110X_WHITE);
        display.setTextColor(SH110X_BLACK);
      } else display.setTextColor(SH110X_WHITE);
      display.setCursor(6, y + 1);
      display.printf("%s  0x%X", irVault[idx].label, irVault[idx].command);
    }
    display.setTextColor(SH110X_WHITE);
  }
  display.setCursor(2, 55); display.print("[<]Bk [OK]Tx [>]Univ");
  display.display();
}

void handleSysInfo(int btn) {
  if (btn == BTN_LEFT) { torchOn = false; neopixelWrite(RGB_PIN, 0, 0, 0); currentState = STATE_MENU; return; }
  if (btn == BTN_CENTER) {
    torchOn = !torchOn;
    neopixelWrite(RGB_PIN, torchOn ? 120 : 0, torchOn ? 120 : 0, torchOn ? 120 : 0);
  }

  display.clearDisplay();
  drawStatusBar("SYS & TORCH");
  display.drawRoundRect(2, 15, 124, 37, 4, SH110X_WHITE);
  display.setCursor(8, 19); display.printf("CPU:   %d MHz", getCpuFrequencyMhz());
  display.setCursor(8, 29); display.printf("PSRAM: %d KB free", ESP.getFreePsram() / 1024);
  display.setCursor(8, 39); display.printf("XP:%lu/%lu", (unsigned long)petXP.xp, (unsigned long)petXP.need);
  display.setCursor(4, 55); display.print("[<] Back  [OK] Torch");
  display.display();
}

void handleSnakeGame(int btn) {
  if (snakeGameOver) {
    if (btn == BTN_LEFT) { currentState = STATE_MENU; return; }
    if (btn == BTN_CENTER) resetSnake();
    display.clearDisplay();
    drawStatusBar("GAME OVER");
    display.drawRoundRect(6, 16, 116, 34, 4, SH110X_WHITE);
    display.setCursor(24, 22); display.printf("Final Score: %d", snakeScore);
    display.setCursor(16, 35); display.print("[OK] Retry  [<] Exit");
    display.display();
    return;
  }

  if (btn == BTN_CENTER) { currentState = STATE_MENU; return; }
  if (btn == BTN_UP    && snakeDir != 2) snakeDir = 0;
  if (btn == BTN_RIGHT && snakeDir != 3) snakeDir = 1;
  if (btn == BTN_DOWN  && snakeDir != 0) snakeDir = 2;
  if (btn == BTN_LEFT  && snakeDir != 1) snakeDir = 3;

  if (millis() - lastSnakeStep > 135) {
    lastSnakeStep = millis();
    for (int i = snakeLen - 1; i > 0; i--) { snakeX[i] = snakeX[i - 1]; snakeY[i] = snakeY[i - 1]; }
    if (snakeDir == 0) snakeY[0]--;
    if (snakeDir == 1) snakeX[0]++;
    if (snakeDir == 2) snakeY[0]++;
    if (snakeDir == 3) snakeX[0]--;

    if (snakeX[0] < 0) snakeX[0] = GRID_W - 1;
    if (snakeX[0] >= GRID_W) snakeX[0] = 0;
    if (snakeY[0] < 0) snakeY[0] = GRID_H - 1;
    if (snakeY[0] >= GRID_H) snakeY[0] = 0;

    for (int i = 1; i < snakeLen; i++) {
      if (snakeX[0] == snakeX[i] && snakeY[0] == snakeY[i]) {
        snakeGameOver = true;
        neopixelWrite(RGB_PIN, 45, 0, 0);
        haptics.play(HAP_OK);
        delay(80);
        neopixelWrite(RGB_PIN, 0, 0, 0);
      }
    }

    if (snakeX[0] == foodX && snakeY[0] == foodY) {
      snakeScore += 10;
      if (snakeLen < 115) snakeLen++;
      foodX = random(1, GRID_W - 1);
      foodY = random(1, GRID_H - 1);
      neopixelWrite(RGB_PIN, 0, 35, 0);
      petXP.addXP(10);
      delay(30);
      neopixelWrite(RGB_PIN, 0, 0, 0);
    }
  }

  display.clearDisplay();
  char titleBuf[20];
  snprintf(titleBuf, sizeof(titleBuf), "SNAKE  SC:%d", snakeScore);
  drawStatusBar(titleBuf);
  display.drawRoundRect(foodX * 4, 14 + foodY * 4, 4, 4, 1, SH110X_WHITE);
  for (int i = 0; i < snakeLen; i++) {
    display.fillRoundRect(snakeX[i] * 4, 14 + snakeY[i] * 4, 4, 4, 1, SH110X_WHITE);
  }
  display.display();
}

void handleWebRoot() {
  String html = "<!DOCTYPE html><html><head><meta charset='utf-8'>"
                "<meta name='viewport' content='width=device-width,initial-scale=1'>"
                "<meta http-equiv='refresh' content='2'>"
                "<title>CyberOS v2 LAN Pager</title>"
                "<style>body{background:#090d0a;color:#00ff66;font-family:monospace;padding:16px;}"
                ".box{border:1px solid #00ff66;padding:12px;border-radius:6px;margin-top:10px;}</style>"
                "</head><body><h2>// CYBER_OS v2 LAN PAGER</h2>"
                "<div>IP: " + WiFi.localIP().toString() + " | UDP Broadcast Port: " + String(LAN_UDP_PORT) + "</div>"
                "<div class='box'><h3>LATEST BROADCAST:</h3><p style='font-size:1.3em;'>" + lastSentPagerMsg + "</p></div>"
                "<div class='box'><h4>HISTORY:</h4>" + pagerFeedHtml + "</div></body></html>";
  lanServer.send(200, "text/html", html);
}

void initLanPager() {
  if (WiFi.status() == WL_CONNECTED) { pagerOnline = true; return; }
  display.clearDisplay();
  drawStatusBar("LAN PAGER");
  display.drawRoundRect(6, 22, 116, 24, 4, SH110X_WHITE);
  display.setCursor(12, 30); display.print("Joining Wi-Fi...");
  display.display();

  WiFi.mode(WIFI_STA);
  WiFi.begin(HOME_WIFI_SSID, HOME_WIFI_PASS);
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 8000) {
    haptics.update(millis());
    delay(150);
  }

  if (WiFi.status() == WL_CONNECTED) {
    pagerOnline = true;
    lanUdp.begin(LAN_UDP_PORT);
    lanServer.on("/", handleWebRoot);
    lanServer.begin();
    neopixelWrite(RGB_PIN, 0, 40, 0);
    haptics.play(HAP_OK);
    delay(100);
    neopixelWrite(RGB_PIN, 0, 0, 0);
  } else {
    pagerOnline = false;
    neopixelWrite(RGB_PIN, 50, 0, 0);
    haptics.play(HAP_OK);
    delay(150);
    neopixelWrite(RGB_PIN, 0, 0, 0);
  }
}

void broadcastLanMessage(String msg) {
  if (!pagerOnline || WiFi.status() != WL_CONNECTED) return;
  IPAddress ip = WiFi.localIP();
  IPAddress mask = WiFi.subnetMask();
  IPAddress bcast((ip[0] & mask[0]) | (~mask[0]), (ip[1] & mask[1]) | (~mask[1]),
                  (ip[2] & mask[2]) | (~mask[2]), (ip[3] & mask[3]) | (~mask[3]));
  String packet = "[CyberOS v2] " + msg + "\n";

  lanUdp.beginPacket(bcast, LAN_UDP_PORT); lanUdp.print(packet); lanUdp.endPacket();
  lanUdp.beginPacket(IPAddress(255, 255, 255, 255), LAN_UDP_PORT); lanUdp.print(packet); lanUdp.endPacket();
  lastSentPagerMsg = msg;
  pagerFeedHtml = "<div>&gt; " + msg + "</div>" + pagerFeedHtml;
  petXP.addXP(10);
}

void handleLanPager(int btn) {
  if (btn == BTN_LEFT) {
    lanServer.stop(); lanUdp.stop(); WiFi.disconnect(true); WiFi.mode(WIFI_OFF);
    pagerOnline = false; currentState = STATE_MENU; return;
  }
  if (pagerOnline) lanServer.handleClient();
  if (btn == BTN_UP)   pagerSelected = (pagerSelected - 1 + PAGER_COUNT) % PAGER_COUNT;
  if (btn == BTN_DOWN) pagerSelected = (pagerSelected + 1) % PAGER_COUNT;

  if (btn == BTN_CENTER) {
    if (!pagerOnline) initLanPager();
    else {
      String payload = String(pagerPresets[pagerSelected]);
      if (pagerSelected == 3) {
        while (GPS_Serial.available() > 0) gps.encode(GPS_Serial.read());
        payload = gps.location.isValid()
          ? "GPS: https://maps.google.com/?q=" + String(gps.location.lat(), 6) + "," + String(gps.location.lng(), 6)
          : "GPS: Waiting for satellite fix";
      }
      broadcastLanMessage(payload);
      neopixelWrite(RGB_PIN, 0, 45, 45);
      delay(150);
      neopixelWrite(RGB_PIN, 0, 0, 0);
    }
  }

  display.clearDisplay();
  if (!pagerOnline) {
    drawStatusBar("LAN PAGER [OFF]");
    display.drawRoundRect(2, 15, 124, 37, 4, SH110X_WHITE);
    display.setCursor(8, 21); display.print("Target: All LAN Hosts");
    display.setCursor(8, 33); display.print("Press [OK] to Connect");
    display.setCursor(4, 55); display.print("[<] Back  [OK] Join");
  } else {
    char header[22];
    snprintf(header, sizeof(header), "IP:%s", WiFi.localIP().toString().c_str());
    drawStatusBar(header);
    int startIdx = (pagerSelected / 3) * 3;
    for (int i = 0; i < 3 && (startIdx + i) < PAGER_COUNT; i++) {
      int idx = startIdx + i;
      int y = 15 + (i * 12);
      if (idx == pagerSelected) {
        display.fillRoundRect(2, y - 1, 124, 11, 2, SH110X_WHITE);
        display.setTextColor(SH110X_BLACK);
      } else display.setTextColor(SH110X_WHITE);
      display.setCursor(5, y + 1);
      display.print(pagerPresets[idx]);
    }
    display.setTextColor(SH110X_WHITE);
    display.setCursor(4, 55); display.print("[<] Exit  [OK] Blast");
  }
  display.display();
}

// ==========================================
// 4. SETUP & MAIN LOOP
// ==========================================
void setup() {
  Serial.begin(115200);
  randomSeed(analogRead(0));
  pinMode(JOY_SW_PIN, INPUT_PULLUP);
  analogReadResolution(12);

  haptics.begin(HAPTIC_PIN);
  petXP.begin();

  pinMode(NRF_CSN, OUTPUT);    digitalWrite(NRF_CSN, HIGH);
  pinMode(CC1101_CSN, OUTPUT); digitalWrite(CC1101_CSN, HIGH);
  pinMode(SD_CS, OUTPUT);      digitalWrite(SD_CS, HIGH);

  Wire.begin(I2C_SDA, I2C_SCL);
  display.begin(0x3C, true);

  nfc.begin();
  if (nfc.getFirmwareVersion()) {
    pn532Online = true;
    nfc.SAMConfig();
  }

  playBootAnimation();

  SPI.begin(SPI_SCK, SPI_MISO, SPI_MOSI, NRF_CSN);
  memset(channelHits, 0, sizeof(channelHits));
  selectSharedSpiDevice(NRF_CSN);
  nrfOnline = radio.begin();
  if (nrfOnline) {
    radio.setAutoAck(false);
    radio.disableCRC();
    radio.setDataRate(RF24_2MBPS);
  }
  selectSharedSpiDevice(-1);

  ELECHOUSE_cc1101.setSpiPin(SPI_SCK, SPI_MISO, SPI_MOSI, CC1101_CSN);
  ELECHOUSE_cc1101.setGDO0(CC1101_GDO0);
  selectSharedSpiDevice(CC1101_CSN);
  if (ELECHOUSE_cc1101.getCC1101()) {
    cc1101Online = true;
    ELECHOUSE_cc1101.Init();
    ELECHOUSE_cc1101.setMHZ(subGhzFreqs[subGhzBandIdx]);
    ELECHOUSE_cc1101.SetRx();
  }
  selectSharedSpiDevice(-1);

  sdSPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  sdOnline = SD.begin(SD_CS, sdSPI, 4000000);
  if (sdOnline) loadIrVaultFromSD();

  GPS_Serial.begin(9600, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
  IrReceiver.begin(IR_RX_PIN, DISABLE_LED_FEEDBACK);
  IrSender.begin(IR_TX_PIN);
  Keyboard.begin();
  USB.begin();
  WiFi.mode(WIFI_OFF);
  enterLockScreen();
}

void loop() {
  uint32_t now = millis();
  haptics.update(now);

  if (currentState == STATE_LOCK) { handleLockScreen(); return; }
  int btn = readButton();

  switch (currentState) {
    case STATE_MENU:
      if (btn == BTN_LEFT)  menuIndex = (menuIndex - 1 + MENU_COUNT) % MENU_COUNT;
      if (btn == BTN_RIGHT) menuIndex = (menuIndex + 1) % MENU_COUNT;
      if (btn == BTN_UP)    menuIndex = (menuIndex - 3 + MENU_COUNT) % MENU_COUNT;
      if (btn == BTN_DOWN)  menuIndex = (menuIndex + 3) % MENU_COUNT;
      if (btn == BTN_CENTER) {
        if (menuIndex == 0)  currentState = STATE_RFID_SCAN;
        if (menuIndex == 1)  currentState = STATE_RFID_CLONE;
        if (menuIndex == 2)  currentState = STATE_NRF_ANALYZER;
        if (menuIndex == 3)  currentState = STATE_SUBGHZ_433;
        if (menuIndex == 4)  { browsingBadUsbDir = false; currentState = STATE_HID_VAULT; }
        if (menuIndex == 5)  currentState = STATE_GPS_TRACKER;
        if (menuIndex == 6)  { wifiNeedScan = true; currentState = STATE_WIFI_SCAN; }
        if (menuIndex == 7)  { bleNeedScan  = true; currentState = STATE_BLE_RADAR; }
        if (menuIndex == 8)  currentState = STATE_IR_CAPTURE;
        if (menuIndex == 9)  currentState = STATE_IR_BLAST;
        if (menuIndex == 10) currentState = STATE_SYS_INFO;
        if (menuIndex == 11) { resetSnake(); currentState = STATE_SNAKE; }
        if (menuIndex == 12) { pagerOnline = false; currentState = STATE_LAN_PAGER; }
      }
      renderMenu();
      break;
    case STATE_RFID_SCAN:    handleRfidScan(btn);    break;
    case STATE_RFID_CLONE:   handleRfidClone(btn);   break;
    case STATE_NRF_ANALYZER: handleNrfAnalyzer(btn); break;
    case STATE_SUBGHZ_433:   handleSubGhz(btn);      break;
    case STATE_HID_VAULT:    handleHidVault(btn);    break;
    case STATE_GPS_TRACKER:  handleGpsTracker(btn);  break;
    case STATE_WIFI_SCAN:    handleWifiScan(btn);    break;
    case STATE_BLE_RADAR:    handleBleRadar(btn);    break;
    case STATE_IR_CAPTURE:   handleIrCapture(btn);   break;
    case STATE_IR_BLAST:     handleIrBlast(btn);     break;
    case STATE_SYS_INFO:     handleSysInfo(btn);     break;
    case STATE_SNAKE:        handleSnakeGame(btn);   break;
    case STATE_LAN_PAGER:    handleLanPager(btn);    break;
    default: break;
  }
}