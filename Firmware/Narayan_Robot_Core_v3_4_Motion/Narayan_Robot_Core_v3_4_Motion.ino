/*
  ==========================================
       NARAYAN AI ROBOT CORE v3.4
       URMK LINK  (USB + WiFi + Bluetooth)
  ==========================================

  Lanjutan dari v3.2 (Permanent Local Memory).
  Semua fitur v3.2 tetap ada. Tambahan v3.3:

  1. Protokol "@URMK" agar aplikasi URMK Desktop bisa membaca robot.
  2. Tiga jalur komunikasi:
       - USB Serial   : semua perintah (termasuk konfigurasi)
       - WiFi TCP     : port 7788 (baca + verifikasi identitas + ekspresi)
       - Bluetooth SPP: nama "NARAYAN-XXXX" (baca + verifikasi + ekspresi)
     Plus penemuan otomatis lewat UDP port 7789 (broadcast "URMK?").
  3. Link Key 16 byte unik per robot (dibuat acak saat boot pertama,
     disimpan di NVS). Dipakai untuk bukti identitas HMAC-SHA256.
  4. Perintah yang MENGUBAH konfigurasi hanya diterima lewat USB.
  5. setkey <password>: Link Key dari password buatan sendiri (PBKDF2), tanpa perlu hex.

  Board  : ESP32 DevKit V1 (30 pin, ESP32 klasik - harus ada Bluetooth Classic)
  OLED   : SSD1306 128x64 I2C 0x3C, SDA=21, SCL=22
  Library: Adafruit GFX, Adafruit SSD1306 (WiFi, BluetoothSerial, Preferences
           sudah bawaan core ESP32)

  TAMBAHAN v3.4 - GERAK (semua fitur v3.3 tetap ada, termasuk setkey):
  - Roda digerakkan lewat driver motor (L298N/TB6612, MOTOR_MODE 0; L9110S/DRV8833, MODE 1).
    4 relay = INDIKATOR lampu: relay1 MAJU, relay2 MUNDUR, relay3 KIRI (kedip), relay4 KANAN
    (kedip), mengikuti arah gerak. Perintah sama untuk USB / WiFi / Bluetooth.
  - move <fwd|back|left|right> [speed 1-100] [ms 50-3000]   stop
    motion (status)    lamptest (USB: kliknya tiap relay, untuk cek wiring lampu)
    drive on|off (USB saja: izin gerak lewat WiFi/Bluetooth)
  - Gerak lewat WiFi/Bluetooth BAWAAN TERKUNCI. Aktifkan sekali lewat USB: drive on
  - Daya: motor (lewat driver) dan lampu/relay WAJIB punya catu daya sendiri, bukan dari
    pin ESP32; GND semua sambungkan bersama.

  PENTING - ukuran program:
  WiFi + Bluetooth Classic bersamaan membuat sketch > 1.3 MB.
  Arduino IDE: Tools -> Partition Scheme -> "Huge APP (3MB No OTA/1MB SPIFFS)".
  Kalau tidak butuh salah satunya, ubah ENABLE_WIFI / ENABLE_BLUETOOTH ke 0.

  KEAMANAN (jujur):
  - Link Key bukan pengganti secure element. Siapa pun yang punya akses USB
    ke robot dapat membaca Link Key (perintah "pairkey").
  - Jalur WiFi/Bluetooth tidak terenkripsi. Identitas dibuktikan lewat HMAC
    dengan nonce acak (anti-replay), tetapi data info robot terlihat jelas.
  - Firmware ini BUKAN safety controller. Gerak dibatasi waktu dan berhenti otomatis,
    tetapi tetap pasang pemutus daya fisik dan jangan biarkan robot tanpa pengawasan.
*/

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>
#include "mbedtls/md.h"
#include "esp_system.h"

// ---------- PILIHAN FITUR ----------
#define ENABLE_WIFI       1
#define ENABLE_BLUETOOTH  1

#if ENABLE_WIFI
  #include <WiFi.h>
  #include <WiFiUdp.h>
#endif

#if ENABLE_BLUETOOTH
  #include "BluetoothSerial.h"
  #if !defined(CONFIG_BT_ENABLED) || !defined(CONFIG_BLUEDROID_ENABLED)
    #error "Bluetooth belum aktif untuk board ini. Pakai ESP32 klasik atau set ENABLE_BLUETOOTH 0."
  #endif
#endif

// ---------- DISPLAY ----------
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define OLED_ADDRESS 0x3C
#define OLED_SDA 21
#define OLED_SCL 22

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// ---------- IDENTITAS & MEMORI ----------
const char* DEFAULT_ROBOT_NAME = "NARAYAN";
const char* FIRMWARE = "CORE v3.4";
const char* PREF_NAMESPACE = "narayan";
const char* DEFAULT_PROFILE = "standard";
const int   URMK_PROTO = 1;

String robotName = DEFAULT_ROBOT_NAME;
String robotId = "";
String deviceProfile = DEFAULT_PROFILE;
String linkKeyHex = "";          // 32 karakter hex (16 byte), tidak pernah dikirim lewat nirkabel
uint8_t linkKey[16];
bool savedAutoIdle = true;
Preferences robotPrefs;

// ---------- JALUR KOMUNIKASI ----------
enum Channel { CH_USB, CH_BT, CH_WIFI };

const unsigned int LINE_MAX_LEN = 160;
const uint16_t TCP_PORT = 7788;
const uint16_t UDP_PORT = 7789;

Print* out = &Serial;            // tujuan balasan perintah yang sedang diproses
Channel currentChannel = CH_USB;

String usbBuffer = "";

#if ENABLE_BLUETOOTH
BluetoothSerial SerialBT;
String btBuffer = "";
String btName = "";
bool btReady = false;
#endif

#if ENABLE_WIFI
WiFiServer tcpServer(TCP_PORT);
WiFiClient tcpClient;
WiFiUDP udp;
String tcpBuffer = "";
String wifiSsid = "";
String wifiPass = "";
bool wifiConfigured = false;
bool serversStarted = false;
unsigned long lastWifiTry = 0;
#endif

// ---------- EKSPRESI ----------
enum Expression { NORMAL, HAPPY, SAD, ANGRY, CURIOUS, SLEEPY, THINKING };
const char* EXPRESSION_NAMES[] = {"normal", "happy", "sad", "angry", "curious", "sleepy", "think"};

Expression currentExpression = NORMAL;

bool autoIdle = true;
bool blinking = false;

int gazeX = 0;
int gazeY = 0;

unsigned long lastFrame = 0;
unsigned long lastBlink = 0;
unsigned long blinkStart = 0;
unsigned long lastIdle = 0;
unsigned long moodStart = 0;
unsigned long lastGaze = 0;
unsigned long lastAuth = 0;

unsigned long nextBlink = 3000;
int thinkFrame = 0;

// ==========================================
// UTILITAS
// ==========================================

String jsonEscape(const String& s) {
  String o = "";
  for (unsigned int i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if ((uint8_t)c >= 32 && (uint8_t)c < 127) { o += c; }
  }
  return o;
}

String bytesToHex(const uint8_t* data, size_t len) {
  const char* hexChars = "0123456789abcdef";
  String s = "";
  for (size_t i = 0; i < len; i++) {
    s += hexChars[data[i] >> 4];
    s += hexChars[data[i] & 0x0F];
  }
  return s;
}

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool hexToBytes(const String& hex, uint8_t* outBuf, size_t len) {
  if (hex.length() != len * 2) return false;
  for (size_t i = 0; i < len; i++) {
    int hi = hexVal(hex[i * 2]);
    int lo = hexVal(hex[i * 2 + 1]);
    if (hi < 0 || lo < 0) return false;
    outBuf[i] = (uint8_t)((hi << 4) | lo);
  }
  return true;
}

bool isHexString(const String& s) {
  if (s.length() == 0) return false;
  for (unsigned int i = 0; i < s.length(); i++) {
    if (hexVal(s[i]) < 0) return false;
  }
  return true;
}

bool hmacSha256(const uint8_t* key, size_t keyLen,
                const uint8_t* msg, size_t msgLen, uint8_t result[32]) {
  const mbedtls_md_info_t* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if (info == NULL) return false;
  return mbedtls_md_hmac(info, key, keyLen, msg, msgLen, result) == 0;
}

const char* channelName(Channel ch) {
  switch (ch) {
    case CH_USB: return "usb";
    case CH_BT:  return "bluetooth";
    default:     return "wifi";
  }
}

// ==========================================
// IDENTITAS & MEMORI NVS
// ==========================================

void buildRobotId() {
  uint64_t chipId = ESP.getEfuseMac();
  char idBuffer[20];
  snprintf(idBuffer, sizeof(idBuffer), "NR-%04X%08X",
           (uint16_t)(chipId >> 32), (uint32_t)chipId);
  robotId = String(idBuffer);
}

void generateLinkKey() {
  for (int i = 0; i < 16; i++) {
    linkKey[i] = (uint8_t)(esp_random() & 0xFF);
  }
  linkKeyHex = bytesToHex(linkKey, 16);
  robotPrefs.putString("link_key", linkKeyHex);
}

// Turunkan Link Key 16 byte dari password: PBKDF2-HMAC-SHA256(password,
// salt = "URMK-LINK1|<robot_id>", 10000 iterasi, 16 byte). Aplikasi URMK memakai rumus yang sama.
bool deriveKeyFromPassphrase(const String& pass, uint8_t result[16]) {
  const unsigned int ITERATIONS = 10000;
  String saltStr = "URMK-LINK1|";
  saltStr += robotId;

  uint8_t salt[48];
  size_t saltLen = saltStr.length();
  if (saltLen > sizeof(salt) - 4) return false;
  memcpy(salt, saltStr.c_str(), saltLen);
  salt[saltLen] = 0; salt[saltLen + 1] = 0; salt[saltLen + 2] = 0; salt[saltLen + 3] = 1;  // INT(1)

  const uint8_t* pw = (const uint8_t*)pass.c_str();
  size_t pwLen = pass.length();

  uint8_t u[32], t[32];
  if (!hmacSha256(pw, pwLen, salt, saltLen + 4, u)) return false;
  memcpy(t, u, 32);
  for (unsigned int i = 1; i < ITERATIONS; i++) {
    if (!hmacSha256(pw, pwLen, u, 32, u)) return false;
    for (int j = 0; j < 32; j++) t[j] ^= u[j];
    if (i % 1000 == 0) yield();
  }
  memcpy(result, t, 16);
  return true;
}

bool setLinkKeyFromPassphrase(const String& pass) {
  if (pass.length() < 8 || pass.length() > 48) return false;
  for (unsigned int i = 0; i < pass.length(); i++) {
    if ((uint8_t)pass[i] < 32 || (uint8_t)pass[i] > 126) return false;
  }
  uint8_t derived[16];
  if (!deriveKeyFromPassphrase(pass, derived)) return false;
  memcpy(linkKey, derived, 16);
  linkKeyHex = bytesToHex(linkKey, 16);
  robotPrefs.putString("link_key", linkKeyHex);
  return true;
}

void loadLinkKey() {
  linkKeyHex = robotPrefs.getString("link_key", "");
  if (!hexToBytes(linkKeyHex, linkKey, 16)) {
    generateLinkKey();   // boot pertama atau data rusak
  }
}

void loadRobotIdentity() {
  robotPrefs.begin(PREF_NAMESPACE, false);

  robotName = robotPrefs.getString("robot_name", DEFAULT_ROBOT_NAME);
  robotName.trim();
  if (robotName.length() == 0) {
    robotName = DEFAULT_ROBOT_NAME;
    robotPrefs.putString("robot_name", robotName);
  }

  buildRobotId();

  String storedId = robotPrefs.getString("device_id", "");
  if (storedId != robotId) {
    robotPrefs.putString("device_id", robotId);
  }

  deviceProfile = robotPrefs.getString("profile", DEFAULT_PROFILE);
  if (deviceProfile.length() == 0) {
    deviceProfile = DEFAULT_PROFILE;
    robotPrefs.putString("profile", deviceProfile);
  }

  savedAutoIdle = robotPrefs.getBool("auto_idle", true);
  autoIdle = savedAutoIdle;

  loadLinkKey();

#if ENABLE_WIFI
  wifiSsid = robotPrefs.getString("wifi_ssid", "");
  wifiPass = robotPrefs.getString("wifi_pass", "");
  wifiConfigured = wifiSsid.length() > 0;
#endif
}

bool saveDeviceProfile(String newProfile) {
  newProfile.trim();
  newProfile.toLowerCase();
  if (newProfile.length() == 0 || newProfile.length() > 16) return false;
  for (unsigned int i = 0; i < newProfile.length(); i++) {
    char c = newProfile[i];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
  }
  if (robotPrefs.putString("profile", newProfile) == 0) return false;
  deviceProfile = newProfile;
  return true;
}

bool saveAutoIdleSetting(bool enabled) {
  if (robotPrefs.putBool("auto_idle", enabled) == 0) return false;
  savedAutoIdle = enabled;
  autoIdle = enabled;
  if (enabled) {
    currentExpression = NORMAL;
    gazeX = 0;
    gazeY = 0;
    lastIdle = millis();
    moodStart = millis();
  }
  return true;
}

bool saveRobotName(String newName) {
  newName.trim();
  if (newName.length() == 0 || newName.length() > 16) return false;
  for (unsigned int i = 0; i < newName.length(); i++) {
    if ((uint8_t)newName[i] < 32 || (uint8_t)newName[i] > 126) return false;
  }
  if (robotPrefs.putString("robot_name", newName) == 0) return false;
  robotName = newName;
  return true;
}

void printMemoryStatus() {
  out->println();
  out->println("===== PERMANENT LOCAL MEMORY =====");
  out->print("NVS NAMESPACE : "); out->println(PREF_NAMESPACE);
  out->print("DEVICE NAME   : "); out->println(robotName);
  out->print("DEVICE ID     : "); out->println(robotId);
  out->print("FIRMWARE      : "); out->println(FIRMWARE);
  out->print("PROFILE       : "); out->println(deviceProfile);
  out->print("AUTO IDLE CFG : "); out->println(savedAutoIdle ? "ON" : "OFF");
  out->println("LINK KEY      : TERSIMPAN (lihat: pairkey, hanya USB)");
  out->println("STORAGE       : ESP32 NVS / Preferences");
  out->println("==================================");
}

void printRobotIdentity() {
  out->println();
  out->println("===== DEVICE IDENTITY =====");
  out->print("ROBOT NAME : "); out->println(robotName);
  out->print("ROBOT ID   : "); out->println(robotId);
  out->print("FIRMWARE   : "); out->println(FIRMWARE);
  out->println("===========================");
}

// ==========================================
// PROTOKOL @URMK
// ==========================================

String buildInfoJson() {
  String j = "{\"ok\":true,\"proto\":";
  j += String(URMK_PROTO);
  j += ",\"device\":\"narayan-esp32\",\"robot_id\":\"";
  j += robotId;
  j += "\",\"name\":\"";
  j += jsonEscape(robotName);
  j += "\",\"fw\":\"";
  j += FIRMWARE;
  j += "\",\"profile\":\"";
  j += jsonEscape(deviceProfile);
  j += "\",\"auto_idle\":";
  j += savedAutoIdle ? "true" : "false";
  j += ",\"expression\":\"";
  j += EXPRESSION_NAMES[currentExpression];
  j += "\",\"uptime_s\":";
  j += String((unsigned long)(millis() / 1000UL));
  j += ",\"heap\":";
  j += String((unsigned long)ESP.getFreeHeap());
  j += ",\"channel\":\"";
  j += channelName(currentChannel);
  j += "\"";

#if ENABLE_WIFI
  j += ",\"wifi\":{\"enabled\":true,\"configured\":";
  j += wifiConfigured ? "true" : "false";
  j += ",\"connected\":";
  j += (WiFi.status() == WL_CONNECTED) ? "true" : "false";
  if (WiFi.status() == WL_CONNECTED) {
    j += ",\"ip\":\"";
    j += WiFi.localIP().toString();
    j += "\",\"rssi\":";
    j += String(WiFi.RSSI());
    j += ",\"tcp_port\":";
    j += String(TCP_PORT);
  }
  j += "}";
#else
  j += ",\"wifi\":{\"enabled\":false}";
#endif

#if ENABLE_BLUETOOTH
  j += ",\"bt\":{\"enabled\":true,\"name\":\"";
  j += btName;
  j += "\"}";
#else
  j += ",\"bt\":{\"enabled\":false}";
#endif

  j += "}";
  return j;
}

void sendUrmk(const String& json) {
  out->print("@URMK ");
  out->println(json);
}

void urmkError(const char* code) {
  String j = "{\"ok\":false,\"err\":\"";
  j += code;
  j += "\"}";
  sendUrmk(j);
}

// urmk.auth <nonce_hex>  ->  HMAC-SHA256(link_key, "URMK1|<robot_id>|<nonce_hex>")
void urmkAuth(String nonce) {
  nonce.trim();
  nonce.toLowerCase();

  if (nonce.length() < 16 || nonce.length() > 64 || !isHexString(nonce)) {
    urmkError("bad_nonce");
    return;
  }

  // Batasi laju agar jalur nirkabel tidak dipakai menebak/membanjiri.
  if (millis() - lastAuth < 150) {
    urmkError("too_fast");
    return;
  }
  lastAuth = millis();

  String msg = "URMK1|";
  msg += robotId;
  msg += "|";
  msg += nonce;

  uint8_t digest[32];
  if (!hmacSha256(linkKey, 16, (const uint8_t*)msg.c_str(), msg.length(), digest)) {
    urmkError("crypto_fail");
    return;
  }

  String j = "{\"ok\":true,\"robot_id\":\"";
  j += robotId;
  j += "\",\"nonce\":\"";
  j += nonce;
  j += "\",\"proof\":\"";
  j += bytesToHex(digest, 32);
  j += "\"}";
  sendUrmk(j);
}

// ==========================================
// WIFI
// ==========================================

#if ENABLE_WIFI

void startWifiConnect() {
  if (!wifiConfigured) return;
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
  lastWifiTry = millis();
}

void startNetworkServers() {
  tcpServer.begin();
  udp.begin(UDP_PORT);
  serversStarted = true;
}

void updateWifi() {
  if (!wifiConfigured) return;

  if (WiFi.status() == WL_CONNECTED) {
    if (!serversStarted) startNetworkServers();
  } else if (millis() - lastWifiTry > 15000UL) {
    WiFi.disconnect();
    startWifiConnect();
  }
}

void printWifiStatus() {
  out->println("===== WIFI =====");
  out->print("CONFIGURED : "); out->println(wifiConfigured ? "YES" : "NO");
  if (wifiConfigured) {
    out->print("SSID       : "); out->println(wifiSsid);   // password tidak pernah dicetak
  }
  out->print("STATUS     : ");
  out->println(WiFi.status() == WL_CONNECTED ? "CONNECTED" : "NOT CONNECTED");
  if (WiFi.status() == WL_CONNECTED) {
    out->print("IP         : "); out->println(WiFi.localIP());
    out->print("RSSI       : "); out->println(WiFi.RSSI());
    out->print("TCP PORT   : "); out->println(TCP_PORT);
    out->print("UDP PORT   : "); out->println(UDP_PORT);
  }
  out->println("================");
}

// Format: setwifi <ssid>|<password>   (password boleh kosong untuk jaringan terbuka)
bool saveWifiCredentials(String arg) {
  int sep = arg.indexOf('|');
  if (sep < 1) return false;
  String ssid = arg.substring(0, sep);
  String pass = arg.substring(sep + 1);
  ssid.trim();
  if (ssid.length() == 0 || ssid.length() > 32 || pass.length() > 63) return false;
  if (pass.length() > 0 && pass.length() < 8) return false;

  if (robotPrefs.putString("wifi_ssid", ssid) == 0) return false;
  robotPrefs.putString("wifi_pass", pass);
  wifiSsid = ssid;
  wifiPass = pass;
  wifiConfigured = true;
  startWifiConnect();
  return true;
}

void clearWifiCredentials() {
  robotPrefs.remove("wifi_ssid");
  robotPrefs.remove("wifi_pass");
  wifiSsid = "";
  wifiPass = "";
  wifiConfigured = false;
  WiFi.disconnect(true);
}

void handleUdpDiscovery() {
  if (!serversStarted) return;
  int size = udp.parsePacket();
  if (size <= 0) return;

  char buf[32];
  int n = udp.read(buf, sizeof(buf) - 1);
  if (n < 0) n = 0;
  buf[n] = 0;

  if (strncmp(buf, "URMK?", 5) == 0) {
    String j = buildInfoJson();
    udp.beginPacket(udp.remoteIP(), udp.remotePort());
    udp.print("@URMK ");
    udp.print(j);
    udp.endPacket();
  }
}

#endif  // ENABLE_WIFI

// ==========================================
// TAMPILAN OLED
// ==========================================

void showBootScreen() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  display.setTextSize(robotName.length() > 8 ? 1 : 2);
  int16_t x1, y1;
  uint16_t textW, textH;
  display.getTextBounds(robotName.c_str(), 0, 0, &x1, &y1, &textW, &textH);
  int titleX = (SCREEN_WIDTH - textW) / 2;
  if (titleX < 0) titleX = 0;
  display.setCursor(titleX, 5);
  display.print(robotName);

  display.setTextSize(1);
  display.setCursor(15, 27);
  display.print("ARTIFICIAL INTELLIGENCE");

  display.drawLine(12, 39, 116, 39, SSD1306_WHITE);

  display.setCursor(36, 44);
  display.print(FIRMWARE);

  display.setCursor(25, 55);
  display.print("SYSTEM READY");

  display.display();
}

void drawNormalEye(int x, int y, bool closed) {
  if (closed) {
    display.drawLine(x, y + 12, x + 35, y + 12, SSD1306_WHITE);
    return;
  }
  display.fillRoundRect(x, y, 35, 32, 11, SSD1306_WHITE);
  display.fillCircle(x + 17 + gazeX, y + 16 + gazeY, 6, SSD1306_BLACK);
}

void drawHappyEyes() {
  display.drawLine(20, 37, 37, 19, SSD1306_WHITE);
  display.drawLine(37, 19, 55, 37, SSD1306_WHITE);
  display.drawLine(73, 37, 91, 19, SSD1306_WHITE);
  display.drawLine(91, 19, 108, 37, SSD1306_WHITE);
}

void drawSadEyes() {
  display.fillRoundRect(19, 22, 36, 23, 9, SSD1306_WHITE);
  display.fillRoundRect(73, 22, 36, 23, 9, SSD1306_WHITE);
  display.fillCircle(37 + gazeX, 34, 5, SSD1306_BLACK);
  display.fillCircle(91 + gazeX, 34, 5, SSD1306_BLACK);
  display.drawLine(19, 12, 53, 22, SSD1306_WHITE);
  display.drawLine(75, 22, 109, 12, SSD1306_WHITE);
}

void drawAngryEyes() {
  display.fillRoundRect(19, 23, 36, 25, 7, SSD1306_WHITE);
  display.fillRoundRect(73, 23, 36, 25, 7, SSD1306_WHITE);
  display.drawLine(18, 12, 55, 26, SSD1306_WHITE);
  display.drawLine(73, 26, 110, 12, SSD1306_WHITE);
  display.fillCircle(37 + gazeX, 34, 5, SSD1306_BLACK);
  display.fillCircle(91 + gazeX, 34, 5, SSD1306_BLACK);
}

void drawCuriousEyes() {
  display.fillCircle(37, 29, 18, SSD1306_WHITE);
  display.fillCircle(91, 29, 18, SSD1306_WHITE);
  display.fillCircle(37 + gazeX, 29 + gazeY, 7, SSD1306_BLACK);
  display.fillCircle(91 + gazeX, 29 + gazeY, 7, SSD1306_BLACK);
}

void drawSleepyEyes() {
  display.fillRoundRect(19, 25, 36, 18, 8, SSD1306_WHITE);
  display.fillRoundRect(73, 25, 36, 18, 8, SSD1306_WHITE);
  display.fillRect(19, 25, 36, 10, SSD1306_BLACK);
  display.fillRect(73, 25, 36, 10, SSD1306_BLACK);
  display.drawLine(19, 35, 55, 35, SSD1306_WHITE);
  display.drawLine(73, 35, 109, 35, SSD1306_WHITE);
}

void drawThinkingEyes() {
  display.fillRoundRect(19, 20, 36, 32, 9, SSD1306_WHITE);
  display.fillRoundRect(73, 20, 36, 32, 9, SSD1306_WHITE);
  display.fillCircle(43, 26, 6, SSD1306_BLACK);
  display.fillCircle(97, 26, 6, SSD1306_BLACK);
}

void drawMouth() {
  switch (currentExpression) {
    case HAPPY:
      display.drawLine(50, 52, 59, 59, SSD1306_WHITE);
      display.drawLine(59, 59, 69, 59, SSD1306_WHITE);
      display.drawLine(69, 59, 78, 52, SSD1306_WHITE);
      break;
    case SAD:
      display.drawLine(50, 57, 64, 49, SSD1306_WHITE);
      display.drawLine(64, 49, 78, 57, SSD1306_WHITE);
      break;
    case ANGRY:
      display.drawLine(52, 53, 76, 53, SSD1306_WHITE);
      break;
    case CURIOUS:
      display.drawCircle(64, 54, 5, SSD1306_WHITE);
      break;
    case SLEEPY:
      display.drawLine(57, 54, 71, 54, SSD1306_WHITE);
      break;
    case THINKING:
      display.drawCircle(64, 54, 3, SSD1306_WHITE);
      break;
    default:
      display.drawLine(54, 54, 74, 54, SSD1306_WHITE);
      break;
  }
}

void drawFace() {
  display.clearDisplay();

  bool closed = blinking;
  if (currentExpression == SLEEPY) {
    closed = closed || ((millis() / 900) % 3 == 0);
  }

  switch (currentExpression) {
    case NORMAL:
      drawNormalEye(19, 18, closed);
      drawNormalEye(73, 18, closed);
      break;
    case HAPPY:
      if (closed) {
        drawNormalEye(19, 18, true);
        drawNormalEye(73, 18, true);
      } else {
        drawHappyEyes();
      }
      break;
    case SAD:      drawSadEyes();      break;
    case ANGRY:    drawAngryEyes();    break;
    case CURIOUS:  drawCuriousEyes();  break;
    case SLEEPY:   drawSleepyEyes();   break;
    case THINKING: drawThinkingEyes(); break;
  }

  drawMouth();

  if (currentExpression == THINKING) {
    int position = (thinkFrame / 4) % 3;
    for (int i = 0; i < 3; i++) {
      int y = 8 - (i == position ? 4 : 0);
      display.fillCircle(50 + i * 14, y + 4, 2, SSD1306_WHITE);
    }
    thinkFrame++;
  }

  display.display();
}

// ==========================================
// GERAK v3.4: RODA lewat DRIVER MOTOR (L298N dkk) + 4 RELAY INDIKATOR (lampu)
// ==========================================
// Aman secara bawaan:
//  - Motor mati saat boot. Gerak roda selalu BERBATAS WAKTU (maks MOVE_MAX_MS):
//    bila perintah tidak diperbarui atau jalur putus, roda berhenti sendiri.
//  - "stop" selalu diterima dari jalur mana pun, tanpa izin.
//  - Lewat WiFi/Bluetooth, gerak hanya jalan bila diizinkan lewat USB: "drive on"
//    (tersimpan di NVS, bawaan OFF). Lewat USB selalu boleh.
//  - Percepatan roda dihaluskan (ramp) agar arus tidak melonjak dan ESP32 tidak brownout.
// Relay hanya INDIKATOR: mengikuti arah gerak (MAJU / MUNDUR / KIRI / KANAN), tidak
// menggerakkan apa pun. KIRI dan KANAN berkedip seperti lampu sein.
// >>> MOTION BEGIN

bool requireUsb();   // didefinisikan di bagian PERINTAH

// ---- KONFIGURASI: SESUAIKAN DENGAN WIRING ANDA ----
#ifndef MOTOR_MODE
#define MOTOR_MODE 0                  // 0 = L298N / TB6612 : IN1,IN2 (arah) + EN (PWM)
#endif                                // 1 = L9110S / DRV8833 : 2 pin PWM per motor (EN tidak dipakai)
#ifndef RELAY_ACTIVE_LOW
#define RELAY_ACTIVE_LOW 1            // modul relay umumnya aktif-LOW (pin LOW = relay ON). Ubah ke 0 bila aktif-HIGH
#endif
#ifndef INDICATOR_BLINK_MS
#define INDICATOR_BLINK_MS 350        // kedip lampu KIRI/KANAN (ms nyala = ms mati). 0 = menyala terus
#endif

const uint8_t PIN_L_A = 25, PIN_L_B = 26, PIN_L_EN = 27;   // motor kiri  : IN1, IN2, ENA
const uint8_t PIN_R_A = 32, PIN_R_B = 33, PIN_R_EN = 13;   // motor kanan : IN3, IN4, ENB
const int MOTOR_DIR_L = 1;            // ubah ke -1 bila roda kiri berputar terbalik
const int MOTOR_DIR_R = 1;            // ubah ke -1 bila roda kanan berputar terbalik
const int MOTOR_TRIM_L = 100;         // persen; kurangi salah satu bila robot melenceng
const int MOTOR_TRIM_R = 100;
const int MOTOR_MIN_PWM = 80;         // PWM terendah (0-255) agar motor mulai berputar
const int MOTOR_RAMP_PER_S = 400;     // persen per detik (400 = 0 ke 100 dalam 0,25 detik)

const int MOVE_DEFAULT_SPEED = 60;    // persen
const long MOVE_DEFAULT_MS = 800;
const long MOVE_MAX_MS = 3000;        // batas keamanan tiap perintah gerak

// Modul relay indikator: IN1..IN4 -> relay1 MAJU, relay2 MUNDUR, relay3 KIRI, relay4 KANAN
const uint8_t LAMP_PIN[4] = {18, 19, 23, 4};
const char* LAMP_NAME[4] = {"MAJU", "MUNDUR", "KIRI", "KANAN"};

// ---- Channel LEDC untuk motor (0-3) ----
const uint8_t MOTOR_CH_EN[2] = {0, 1};
const uint8_t MOTOR_CH_A[2]  = {0, 2};
const uint8_t MOTOR_CH_B[2]  = {1, 3};

#if ESP_ARDUINO_VERSION_MAJOR >= 3
void pwmAttach(uint8_t pin, uint8_t ch, uint32_t freq, uint8_t bits) { (void)ch; ledcAttach(pin, freq, bits); }
void pwmWrite(uint8_t pin, uint8_t ch, uint32_t duty) { (void)ch; ledcWrite(pin, duty); }
#else
void pwmAttach(uint8_t pin, uint8_t ch, uint32_t freq, uint8_t bits) { ledcSetup(ch, freq, bits); ledcAttachPin(pin, ch); }
void pwmWrite(uint8_t pin, uint8_t ch, uint32_t duty) { (void)pin; ledcWrite(ch, duty); }
#endif

// ---- Status ----
int motorTarget[2] = {0, 0};          // arah/kecepatan -100..100 (0 = kiri, 1 = kanan)
int motorNow[2] = {0, 0};
bool moving = false;
unsigned long moveStart = 0;
unsigned long moveUntil = 0;
Channel moveSource = CH_USB;
bool wirelessMotion = false;          // izin gerak lewat WiFi/Bluetooth (disimpan di NVS)
unsigned long lastMotionTick = 0;
uint8_t lampMask = 0;                 // bit i = lampu/relay (i+1) menyala

// ---------- RELAY INDIKATOR ----------
void lampSet(uint8_t mask) {
  lampMask = mask;
  for (int i = 0; i < 4; i++) {
    int on = (mask >> i) & 1;
    digitalWrite(LAMP_PIN[i], (on ^ (RELAY_ACTIVE_LOW ? 1 : 0)) ? HIGH : LOW);
  }
}

uint8_t lampWanted(unsigned long now) {
  if (!moving) return 0;
  int l = motorTarget[0], r = motorTarget[1];
  uint8_t m = 0;
  if (l > 0 && r > 0) m = 1;            // MAJU
  else if (l < 0 && r < 0) m = 2;       // MUNDUR
  else if (l < 0 && r > 0) m = 4;       // KIRI
  else if (l > 0 && r < 0) m = 8;       // KANAN
  if ((m & 12) && INDICATOR_BLINK_MS > 0 && (((now - moveStart) / INDICATOR_BLINK_MS) & 1)) m = 0;  // fase mati sein
  return m;
}

// ---------- DRIVER MOTOR (PWM) ----------
// side 0 = kiri, 1 = kanan; pct -100..100
void applyMotor(int side, int pct) {
  if (pct > 100) pct = 100;
  if (pct < -100) pct = -100;
  int trim = (side == 0) ? MOTOR_TRIM_L : MOTOR_TRIM_R;
  int dir = (side == 0) ? MOTOR_DIR_L : MOTOR_DIR_R;
  int mag = abs(pct) * trim / 100;
  bool fwd = (pct * dir) >= 0;
  uint32_t duty = 0;
  if (mag > 0) duty = MOTOR_MIN_PWM + (uint32_t)(255 - MOTOR_MIN_PWM) * (mag - 1) / 99;
  uint8_t a = (side == 0) ? PIN_L_A : PIN_R_A;
  uint8_t b = (side == 0) ? PIN_L_B : PIN_R_B;
#if MOTOR_MODE == 0
  uint8_t en = (side == 0) ? PIN_L_EN : PIN_R_EN;
  if (mag == 0) {
    digitalWrite(a, LOW);
    digitalWrite(b, LOW);
    pwmWrite(en, MOTOR_CH_EN[side], 0);
  } else {
    digitalWrite(a, fwd ? HIGH : LOW);
    digitalWrite(b, fwd ? LOW : HIGH);
    pwmWrite(en, MOTOR_CH_EN[side], duty);
  }
#else
  pwmWrite(a, MOTOR_CH_A[side], (mag > 0 && fwd) ? duty : 0);
  pwmWrite(b, MOTOR_CH_B[side], (mag > 0 && !fwd) ? duty : 0);
#endif
}

void stopMotors() {
  moving = false;
  motorTarget[0] = motorTarget[1] = 0;
  motorNow[0] = motorNow[1] = 0;
  applyMotor(0, 0);
  applyMotor(1, 0);
  lampSet(0);
}

// Panggil PALING AWAL di setup(): semua keluaran aman (mati) sebelum hal lain.
void motionBegin() {
  for (int i = 0; i < 4; i++) {
    digitalWrite(LAMP_PIN[i], RELAY_ACTIVE_LOW ? HIGH : LOW);   // set level MATI dulu, baru jadikan output
    pinMode(LAMP_PIN[i], OUTPUT);
  }
#if MOTOR_MODE == 0
  pinMode(PIN_L_A, OUTPUT); digitalWrite(PIN_L_A, LOW);
  pinMode(PIN_L_B, OUTPUT); digitalWrite(PIN_L_B, LOW);
  pinMode(PIN_R_A, OUTPUT); digitalWrite(PIN_R_A, LOW);
  pinMode(PIN_R_B, OUTPUT); digitalWrite(PIN_R_B, LOW);
  pwmAttach(PIN_L_EN, MOTOR_CH_EN[0], 1000, 8);
  pwmAttach(PIN_R_EN, MOTOR_CH_EN[1], 1000, 8);
#else
  pwmAttach(PIN_L_A, MOTOR_CH_A[0], 1000, 8);
  pwmAttach(PIN_L_B, MOTOR_CH_B[0], 1000, 8);
  pwmAttach(PIN_R_A, MOTOR_CH_A[1], 1000, 8);
  pwmAttach(PIN_R_B, MOTOR_CH_B[1], 1000, 8);
#endif
  stopMotors();
  lastMotionTick = millis();
}

// Panggil setelah loadRobotIdentity() (NVS sudah terbuka).
void motionLoadPrefs() {
  wirelessMotion = robotPrefs.getBool("drive", false);
}

void updateMotion() {
  unsigned long now = millis();
  unsigned long dt = now - lastMotionTick;
  if (dt < 15) return;
  lastMotionTick = now;
  if (dt > 100) dt = 100;

  if (moving) {
    bool linkLost = false;
#if ENABLE_WIFI
    if (moveSource == CH_WIFI && !(tcpClient && tcpClient.connected())) linkLost = true;
#endif
#if ENABLE_BLUETOOTH
    if (moveSource == CH_BT && !SerialBT.hasClient()) linkLost = true;
#endif
    if (linkLost || (long)(now - moveUntil) >= 0) stopMotors();
  }

  int rampStep = (int)((MOTOR_RAMP_PER_S * dt) / 1000UL);
  if (rampStep < 1) rampStep = 1;
  for (int s = 0; s < 2; s++) {
    if (motorNow[s] != motorTarget[s]) {
      if (motorNow[s] < motorTarget[s]) {
        motorNow[s] += rampStep;
        if (motorNow[s] > motorTarget[s]) motorNow[s] = motorTarget[s];
      } else {
        motorNow[s] -= rampStep;
        if (motorNow[s] < motorTarget[s]) motorNow[s] = motorTarget[s];
      }
      applyMotor(s, motorNow[s]);
    }
  }

  uint8_t want = lampWanted(now);
  if (want != lampMask) lampSet(want);
}

// ---- Pengurai perintah ----
String tokenAt(const String& s, int index) {
  int pos = 0, n = s.length(), cur = 0;
  while (pos < n) {
    while (pos < n && s[pos] == ' ') pos++;
    if (pos >= n) break;
    int start = pos;
    while (pos < n && s[pos] != ' ') pos++;
    if (cur == index) return s.substring(start, pos);
    cur++;
  }
  return String("");
}

bool parseIntStrict(const String& s, long& v) {
  int n = s.length();
  if (n == 0 || n > 6) return false;
  int i = 0;
  bool neg = false;
  if (s[0] == '-') {
    neg = true;
    i = 1;
    if (n == 1) return false;
  }
  long r = 0;
  for (; i < n; i++) {
    char c = s[i];
    if (c < '0' || c > '9') return false;
    r = r * 10 + (c - '0');
  }
  v = neg ? -r : r;
  return true;
}

bool motionAllowed() {
  if (currentChannel == CH_USB || wirelessMotion) return true;
  out->println("DENIED: WIRELESS MOTION OFF (aktifkan lewat USB: drive on)");
  return false;
}

void printMotionStatus() {
  out->print("MOTION  : WIRELESS ");
  out->println(wirelessMotion ? "ON (USB selalu boleh)" : "OFF (USB: drive on)");
  String m = "MOTORS  : ";
  if (moving) {
    m += "MOVING L=";
    m += String(motorNow[0]);
    m += " R=";
    m += String(motorNow[1]);
  } else {
    m += "IDLE";
  }
  out->println(m);
  String lp = "LAMPS   :";
  for (int i = 0; i < 4; i++) {
    lp += " ";
    lp += LAMP_NAME[i];
    lp += ((lampMask >> i) & 1) ? "=ON" : "=off";
  }
  out->println(lp);
  out->print("DRIVER  : PWM MODE ");
  out->println(MOTOR_MODE);
}

// Mengembalikan true bila perintah ini milik modul gerak (sudah diproses).
bool handleMotionCommand(const String& lc) {
  String t0 = tokenAt(lc, 0);

  if (t0 == "stop") {
    stopMotors();
    out->println("STOPPED");
    return true;
  }
  if (t0 == "motion") {
    printMotionStatus();
    return true;
  }
  if (t0 == "drive") {
    String t1 = tokenAt(lc, 1);
    if (t1 == "on" || t1 == "off") {
      if (!requireUsb()) return true;
      bool on = (t1 == "on");
      if (robotPrefs.putBool("drive", on) == 0) {
        out->println("ERROR: FAILED TO SAVE DRIVE SETTING");
        return true;
      }
      wirelessMotion = on;
      if (!on) stopMotors();
      out->println(on ? "WIRELESS MOTION: ON" : "WIRELESS MOTION: OFF");
    } else {
      out->println(wirelessMotion ? "WIRELESS MOTION: ON" : "WIRELESS MOTION: OFF");
      out->println("USAGE (USB): drive on | drive off");
    }
    return true;
  }
  if (t0 == "lamptest" || t0 == "relaytest") {
    if (!requireUsb()) return true;
    stopMotors();
    out->println("LAMP TEST: tiap relay menyala 0,4 detik berurutan.");
    for (int i = 0; i < 4; i++) {
      String m = "RELAY ";
      m += String(i + 1);
      m += " (";
      m += LAMP_NAME[i];
      m += ")";
      out->println(m);
      lampSet((uint8_t)(1 << i));
      delay(400);
      lampSet(0);
      delay(300);
    }
    out->println("LAMP TEST SELESAI");
    return true;
  }

  if (t0 == "move") {
    if (!motionAllowed()) return true;
    String d = tokenAt(lc, 1);
    int l = 0, r = 0;
    if (d == "fwd" || d == "forward" || d == "maju") { l = 1; r = 1; }
    else if (d == "back" || d == "backward" || d == "mundur") { l = -1; r = -1; }
    else if (d == "left" || d == "kiri") { l = -1; r = 1; }
    else if (d == "right" || d == "kanan") { l = 1; r = -1; }
    else {
      out->println("USAGE: move <fwd|back|left|right> [speed 1-100] [ms 50-3000]");
      return true;
    }
    long speed = MOVE_DEFAULT_SPEED, ms = MOVE_DEFAULT_MS, v = 0;
    String t2 = tokenAt(lc, 2);
    String t3 = tokenAt(lc, 3);
    if (t2.length() > 0) {
      if (!parseIntStrict(t2, v) || v < 1 || v > 100) { out->println("INVALID SPEED (1-100)"); return true; }
      speed = v;
    }
    if (t3.length() > 0) {
      if (!parseIntStrict(t3, v) || v < 50) { out->println("INVALID MS (minimal 50)"); return true; }
      ms = (v > MOVE_MAX_MS) ? MOVE_MAX_MS : v;
    }
    motorTarget[0] = (int)(l * speed);
    motorTarget[1] = (int)(r * speed);
    moving = true;
    moveSource = currentChannel;
    moveStart = millis();
    moveUntil = moveStart + (unsigned long)ms;
    lampSet(lampWanted(moveStart));   // lampu langsung menyala bersamaan dengan perintah
    String m = "MOVE ";
    m += d;
    m += " ";
    m += String((int)speed);
    m += " ";
    m += String((int)ms);
    out->println(m);
    return true;
  }

  return false;
}
// <<< MOTION END

// ==========================================
// PERINTAH
// ==========================================

void printHelp() {
  out->println("FACE: normal, happy, sad, angry");
  out->println("FACE: curious, sleepy, think");
  out->println("GAZE: lookleft, lookright, center, idle");
  out->println("INFO: identity, memory, wifi, motion");
  out->println("MOVE: move <fwd|back|left|right> [speed] [ms] , stop");
  out->println("URMK: urmk.hello | urmk.info | urmk.auth <nonce_hex>");
  if (currentChannel == CH_USB) {
    out->println("RENAME: setname <new name>");
    out->println("CONFIG: setprofile <name>");
    out->println("CONFIG: setidle on | setidle off");
    out->println("WIFI  : setwifi <ssid>|<password> , clearwifi");
    out->println("LINK  : pairkey , setkey <password 8-48> , resetkey");
    out->println("DRIVE : drive on | drive off  (izin gerak WiFi/Bluetooth) , lamptest");
  } else {
    out->println("(perintah konfigurasi hanya lewat USB)");
  }
  out->println("HELP: help");
}

// Perintah yang mengubah konfigurasi / membuka rahasia: hanya USB.
bool requireUsb() {
  if (currentChannel == CH_USB) return true;
  out->println("DENIED: USB ONLY");
  return false;
}

void handleCommand(String command, Channel ch, Print* replyTo) {
  currentChannel = ch;
  out = replyTo;

  command.trim();
  if (command.length() == 0) return;
  String lowerCommand = command;
  lowerCommand.toLowerCase();

  // ----- Protokol URMK -----
  if (lowerCommand == "urmk.hello" || lowerCommand == "urmk.info") {
    sendUrmk(buildInfoJson());
    return;
  }
  if (lowerCommand.startsWith("urmk.auth ")) {
    urmkAuth(command.substring(10));
    return;
  }
  if (lowerCommand.startsWith("urmk.")) {
    urmkError("unknown_cmd");
    return;
  }

  // ----- Gerak: roda + lampu indikator (v3.4) -----
  if (handleMotionCommand(lowerCommand)) return;

  // ----- Ekspresi (boleh dari semua jalur) -----
  if (lowerCommand == "normal") {
    currentExpression = NORMAL; autoIdle = false;
  } else if (lowerCommand == "happy") {
    currentExpression = HAPPY; autoIdle = false;
  } else if (lowerCommand == "sad") {
    currentExpression = SAD; autoIdle = false;
  } else if (lowerCommand == "angry") {
    currentExpression = ANGRY; autoIdle = false;
  } else if (lowerCommand == "curious") {
    currentExpression = CURIOUS; autoIdle = false;
  } else if (lowerCommand == "sleepy") {
    currentExpression = SLEEPY; autoIdle = false;
  } else if (lowerCommand == "think") {
    currentExpression = THINKING; autoIdle = false;
  } else if (lowerCommand == "lookleft") {
    currentExpression = NORMAL; gazeX = -8; gazeY = 0; autoIdle = false;
  } else if (lowerCommand == "lookright") {
    currentExpression = NORMAL; gazeX = 8; gazeY = 0; autoIdle = false;
  } else if (lowerCommand == "center") {
    gazeX = 0; gazeY = 0;
  } else if (lowerCommand == "idle") {
    autoIdle = true;
    currentExpression = NORMAL;
    gazeX = 0; gazeY = 0;
    lastIdle = millis();
    moodStart = millis();

  // ----- Informasi (baca saja) -----
  } else if (lowerCommand == "identity" || lowerCommand == "whoami") {
    printRobotIdentity();
    return;
  } else if (lowerCommand == "memory") {
    printMemoryStatus();
    return;
  } else if (lowerCommand == "wifi") {
#if ENABLE_WIFI
    printWifiStatus();
#else
    out->println("WIFI DISABLED IN FIRMWARE");
#endif
    return;
  } else if (lowerCommand == "help") {
    printHelp();
    return;

  // ----- Konfigurasi (USB saja) -----
  } else if (lowerCommand.startsWith("setprofile ")) {
    if (!requireUsb()) return;
    if (saveDeviceProfile(command.substring(11))) {
      out->println("PROFILE SAVED TO NVS");
      printMemoryStatus();
    } else {
      out->println("INVALID PROFILE. USE 1-16: a-z, 0-9, _ OR -");
    }
    return;
  } else if (lowerCommand == "setidle on") {
    if (!requireUsb()) return;
    out->println(saveAutoIdleSetting(true) ? "AUTO IDLE SETTING SAVED: ON"
                                           : "ERROR: FAILED TO SAVE AUTO IDLE SETTING");
    return;
  } else if (lowerCommand == "setidle off") {
    if (!requireUsb()) return;
    out->println(saveAutoIdleSetting(false) ? "AUTO IDLE SETTING SAVED: OFF"
                                            : "ERROR: FAILED TO SAVE AUTO IDLE SETTING");
    return;
  } else if (lowerCommand.startsWith("setname ")) {
    if (!requireUsb()) return;
    if (saveRobotName(command.substring(8))) {
      out->println("NAME SAVED");
      printRobotIdentity();
    } else {
      out->println("INVALID NAME. USE 1-16 PRINTABLE CHARACTERS.");
    }
    return;
  } else if (lowerCommand.startsWith("setwifi ")) {
    if (!requireUsb()) return;
#if ENABLE_WIFI
    if (saveWifiCredentials(command.substring(8))) {
      out->println("WIFI SAVED. CONNECTING... (cek dengan: wifi)");
    } else {
      out->println("INVALID. FORMAT: setwifi <ssid>|<password>  (password kosong atau 8-63 karakter)");
    }
#else
    out->println("WIFI DISABLED IN FIRMWARE");
#endif
    return;
  } else if (lowerCommand == "clearwifi") {
    if (!requireUsb()) return;
#if ENABLE_WIFI
    clearWifiCredentials();
    out->println("WIFI CREDENTIALS CLEARED");
#else
    out->println("WIFI DISABLED IN FIRMWARE");
#endif
    return;
  } else if (lowerCommand == "pairkey") {
    if (!requireUsb()) return;
    out->println("ROBOT ID : " + robotId);
    out->println("LINK KEY : " + linkKeyHex);
    out->println("Masukkan kedua nilai ini pada tombol PAIRING di aplikasi URMK. Jangan dibagikan.");
    return;
  } else if (lowerCommand.startsWith("setkey ")) {
    if (!requireUsb()) return;
    out->println("MENURUNKAN KEY... (sekitar 1 detik)");
    if (setLinkKeyFromPassphrase(command.substring(7))) {
      out->println("LINK KEY SET FROM PASSPHRASE");
    } else {
      out->println("INVALID PASSPHRASE. USE 8-48 PRINTABLE CHARACTERS.");
    }
    return;
  } else if (lowerCommand == "resetkey") {
    if (!requireUsb()) return;
    generateLinkKey();
    out->println("LINK KEY BARU DIBUAT. Lakukan pairing ulang di aplikasi URMK.");
    return;
  } else {
    out->println("UNKNOWN COMMAND");
    return;
  }

  out->print("EXPRESSION: ");
  out->println(lowerCommand);
}

// ==========================================
// PEMBACA BARIS PER JALUR
// ==========================================

void feedLine(String& buffer, char c, Channel ch, Print* replyTo) {
  if (c == '\n' || c == '\r') {
    if (buffer.length() > 0) {
      String line = buffer;
      buffer = "";
      handleCommand(line, ch, replyTo);
    }
  } else if (buffer.length() < LINE_MAX_LEN) {
    buffer += c;
  }
}

void processSerial() {
  while (Serial.available()) {
    feedLine(usbBuffer, (char)Serial.read(), CH_USB, &Serial);
  }

#if ENABLE_BLUETOOTH
  while (SerialBT.available()) {
    feedLine(btBuffer, (char)SerialBT.read(), CH_BT, &SerialBT);
  }
#endif

#if ENABLE_WIFI
  if (serversStarted) {
    if (!tcpClient || !tcpClient.connected()) {
      WiFiClient incoming = tcpServer.available();
      if (incoming) {
        tcpClient.stop();
        tcpClient = incoming;
        tcpBuffer = "";
      }
    }
    if (tcpClient && tcpClient.connected()) {
      while (tcpClient.available()) {
        feedLine(tcpBuffer, (char)tcpClient.read(), CH_WIFI, &tcpClient);
      }
    }
  }
  handleUdpDiscovery();
#endif
}

// ==========================================
// ANIMASI
// ==========================================

void updateAnimation() {
  unsigned long now = millis();

  if (!blinking && now - lastBlink >= nextBlink) {
    blinking = true;
    blinkStart = now;
  }

  if (blinking && now - blinkStart >= 150) {
    blinking = false;
    lastBlink = now;
    nextBlink = random(2200, 5000);
  }

  if (autoIdle && now - lastGaze >= 1800) {
    lastGaze = now;
    gazeX = random(-3, 4);
    gazeY = random(-1, 2);
  }

  if (autoIdle && now - lastIdle >= 7000) {
    lastIdle = now;
    moodStart = now;
    int mood = random(0, 4);
    switch (mood) {
      case 0: currentExpression = NORMAL;  break;
      case 1: currentExpression = HAPPY;   break;
      case 2: currentExpression = CURIOUS; break;
      case 3: currentExpression = SLEEPY;  break;
    }
  }

  if (autoIdle && currentExpression != NORMAL && now - moodStart >= 3500) {
    currentExpression = NORMAL;
  }
}

// ==========================================
// SETUP & LOOP
// ==========================================

void setup() {
  motionBegin();   // v3.4: semua keluaran motor aman (mati) sebelum hal lain
  Serial.begin(115200);
  Serial.setTimeout(30);
  randomSeed(micros());

  loadRobotIdentity();
  motionLoadPrefs();

#if ENABLE_BLUETOOTH
  btName = "NARAYAN-" + robotId.substring(robotId.length() - 4);
  btReady = SerialBT.begin(btName);
#endif

#if ENABLE_WIFI
  startWifiConnect();
#endif

  Wire.begin(OLED_SDA, OLED_SCL);

  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
    Serial.println("OLED ERROR");
    while (true) {
      delay(1000);
    }
  }

  display.clearDisplay();
  display.display();

  out = &Serial;
  currentChannel = CH_USB;

  Serial.println();
  Serial.println("==========================");
  Serial.println(" NARAYAN AI ROBOT CORE v3.4");
  Serial.println(" URMK LINK: USB / WIFI / BT");
  Serial.println("==========================");
  printRobotIdentity();
  printMemoryStatus();
#if ENABLE_BLUETOOTH
  Serial.print("BLUETOOTH : "); Serial.println(btReady ? btName : String("GAGAL START"));
#endif

  showBootScreen();
  delay(2500);

  currentExpression = NORMAL;
  autoIdle = savedAutoIdle;

  lastBlink = millis();
  lastIdle = millis();
  lastGaze = millis();
  moodStart = millis();

  Serial.println("SYSTEM READY");
  Serial.println("FACE ENGINE ACTIVE");
  Serial.println("MOTION ENGINE READY (MOTOR DRIVER + 4 RELAY INDIKATOR)");
  Serial.println("URMK LINK READY");
  Serial.println("TYPE HELP FOR COMMANDS");
}

void loop() {
  processSerial();
  updateMotion();

#if ENABLE_WIFI
  updateWifi();
#endif

  updateAnimation();

  if (millis() - lastFrame >= 80) {
    lastFrame = millis();
    drawFace();
  }
}
