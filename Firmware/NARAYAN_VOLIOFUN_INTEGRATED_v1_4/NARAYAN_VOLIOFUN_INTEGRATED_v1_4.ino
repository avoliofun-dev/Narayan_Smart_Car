
/*
  ==========================================
       NARAYAN AI ROBOT CORE v3.3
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

  Tambahan menu (PS4 > OPTIONS):
  - IDENTITAS ROBOT menjadi menu tersendiri (2 halaman, ganti dengan UP/DOWN).
  - Halaman 2 membaca status WiFi + aplikasi URMK secara realtime dari
    koneksi ESP32 / socket TCP yang benar-benar aktif.

  Board  : ESP32 DevKit V1 (30 pin, ESP32 klasik - harus ada Bluetooth Classic)
  OLED   : SSD1306 128x64 I2C 0x3C, SDA=21, SCL=22
  Library: Adafruit GFX, Adafruit SSD1306 (WiFi, BluetoothSerial, Preferences
           sudah bawaan core ESP32)

  PENTING - ukuran program:
  WiFi + Bluetooth Classic bersamaan membuat sketch > 1.3 MB.
  Arduino IDE: Tools -> Partition Scheme -> "Huge APP (3MB No OTA/1MB SPIFFS)".
  Kalau tidak butuh salah satunya, ubah ENABLE_WIFI / ENABLE_BLUETOOTH ke 0.

  KEAMANAN (jujur):
  - Link Key bukan pengganti secure element. Siapa pun yang punya akses USB
    ke robot dapat membaca Link Key (perintah "pairkey").
  - Jalur WiFi/Bluetooth tidak terenkripsi. Identitas dibuktikan lewat HMAC
    dengan nonce acak (anti-replay), tetapi data info robot terlihat jelas.
  - Firmware ini TIDAK menggerakkan aktuator dan bukan safety controller.
*/

#include <Bluepad32.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>
#include "mbedtls/md.h"
#include "esp_system.h"

// ---------- PILIHAN FITUR ----------
#define ENABLE_WIFI       1
#define ENABLE_BLUETOOTH  0

#if ENABLE_WIFI
  #include <WiFi.h>
  #include <WiFiUdp.h>
  #include <lwip/sockets.h>
  #include <errno.h>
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
bool oledReady = false;

// ---------- IDENTITAS & MEMORI ----------
const char* DEFAULT_ROBOT_NAME = "NARAYAN";
const char* DEVELOPER_NAME = "VOLIOFUN";
const char* FIRMWARE = "CORE v3.3";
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
// ---------- INTEGRATED ROBOT OPERATING MODE ----------
enum RobotOperatingMode { ROBOT_AI_MODE, ROBOT_MANUAL_MODE, ROBOT_AUTO_MODE };
RobotOperatingMode robotOperatingMode = ROBOT_AI_MODE; // default wajib AI
bool driveEmergency = false;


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
  j += "\",\"developer\":\"VOLIOFUN\",\"robot_mode\":\"";
  j += robotOperatingMode == ROBOT_AI_MODE ? "AI" : (robotOperatingMode == ROBOT_MANUAL_MODE ? "MANUAL" : "AUTO");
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
  // WiFi putus -> koneksi aplikasi URMK otomatis dianggap putus juga.
  if (WiFi.status() != WL_CONNECTED && tcpClient.fd() >= 0) {
    tcpClient.stop();
    tcpBuffer = "";
  }

  if (!wifiConfigured) return;

  if (WiFi.status() == WL_CONNECTED) {
    if (!serversStarted) startNetworkServers();
  } else if (millis() - lastWifiTry > 15000UL) {
    WiFi.disconnect();
    startWifiConnect();
  }
}

// ----- Status LIVE (dibaca langsung dari ESP32, bukan dari konfigurasi) -----

bool wifiIsConnected() { return WiFi.status() == WL_CONNECTED; }

bool urmkServersRunning() { return serversStarted; }

String liveSsid() { return WiFi.SSID(); }                 // SSID yang sedang terhubung
String liveIp()   { return WiFi.localIP().toString(); }
int    liveRssi() { return WiFi.RSSI(); }

const char* wifiStateText() {
  if (!wifiConfigured)  return "NOT SET";
  if (wifiIsConnected()) return "CONNECTED";
  return "DISCONNECTED";
}

// Cek socket aplikasi secara langsung. Lebih andal daripada WiFiClient::connected()
// yang di beberapa versi core ESP32 tidak mendeteksi sisi lawan yang menutup koneksi.
bool tcpClientAlive() {
  int fd = tcpClient.fd();
  if (fd < 0) return false;
  uint8_t b;
  int r = recv(fd, &b, 1, MSG_PEEK | MSG_DONTWAIT);
  if (r > 0)  return true;                            // ada data masuk
  if (r == 0) return false;                           // aplikasi menutup koneksi
  return (errno == EWOULDBLOCK || errno == EAGAIN);   // tidak ada data = masih hidup
}

// Aplikasi URMK dianggap CONNECTED hanya bila WiFi tersambung DAN ada socket TCP aktif.
bool urmkAppConnected() {
  return serversStarted && wifiIsConnected() && tcpClientAlive();
}

// Keepalive: aplikasi yang mati mendadak / jaringan putus terdeteksi dalam ~11 detik.
void enableTcpKeepAlive(WiFiClient& c) {
  int fd = c.fd();
  if (fd < 0) return;
  int on = 1, idle = 5, intvl = 2, cnt = 3;
  setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));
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
    out->print("SSID LIVE  : "); out->println(liveSsid());
  }
  out->print("APP URMK   : "); out->println(urmkAppConnected() ? "CONNECTED" : "DISCONNECTED");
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
  tcpClient.stop();
  tcpBuffer = "";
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

#else  // !ENABLE_WIFI

bool wifiIsConnected()      { return false; }
bool urmkServersRunning()   { return false; }
bool urmkAppConnected()     { return false; }
String liveSsid()           { return "-"; }
String liveIp()             { return "-"; }
int    liveRssi()           { return 0; }
const char* wifiStateText() { return "DISABLED"; }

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
// PERINTAH
// ==========================================

void printHelp() {
  out->println("FACE: normal, happy, sad, angry");
  out->println("FACE: curious, sleepy, think");
  out->println("GAZE: lookleft, lookright, center, idle");
  out->println("INFO: identity, memory, wifi");
  out->println("URMK: urmk.hello | urmk.info | urmk.auth <nonce_hex>");
  if (currentChannel == CH_USB) {
    out->println("RENAME: setname <new name>");
    out->println("CONFIG: setprofile <name>");
    out->println("CONFIG: setidle on | setidle off");
    out->println("WIFI  : setwifi <ssid>|<password> , clearwifi");
    out->println("LINK  : pairkey , resetkey");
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
    // 1) Baca data aplikasi dulu, 2) baru cek apakah aplikasi masih ada.
    if (tcpClient.fd() >= 0) {
      while (tcpClient.available()) {
        feedLine(tcpBuffer, (char)tcpClient.read(), CH_WIFI, &tcpClient);
      }
      if (!tcpClientAlive()) {          // aplikasi putus -> bebaskan socket
        tcpClient.stop();
        tcpBuffer = "";
      }
    }
    // 3) Slot kosong -> terima aplikasi baru
    if (tcpClient.fd() < 0) {
      WiFiClient incoming = tcpServer.available();
      if (incoming) {
        tcpClient = incoming;
        tcpClient.setNoDelay(true);
        enableTcpKeepAlive(tcpClient);
        tcpBuffer = "";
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

void setupNarayanCore() {
  Serial.begin(115200);
  Serial.setTimeout(30);
  randomSeed(micros());

  loadRobotIdentity();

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

  oledReady = true;
  display.clearDisplay();
  display.display();

  out = &Serial;
  currentChannel = CH_USB;

  Serial.println();
  Serial.println("==========================");
  Serial.println(" NARAYAN AI ROBOT CORE v3.3");
  Serial.println(" URMK LINK: USB / WIFI / BT");
  Serial.println("==========================");
  printRobotIdentity();
  printMemoryStatus();
#if ENABLE_BLUETOOTH
  Serial.print("BLUETOOTH : "); Serial.println(btReady ? btName : String("GAGAL START"));
#endif

  showBootScreen();
  // Non-blocking integrated boot: do not delay controller and safety startup.

  currentExpression = NORMAL;
  autoIdle = savedAutoIdle;

  lastBlink = millis();
  lastIdle = millis();
  lastGaze = millis();
  moodStart = millis();

  Serial.println("SYSTEM READY");
  Serial.println("FACE ENGINE ACTIVE");
  Serial.println("URMK LINK READY");
  Serial.println("TYPE HELP FOR COMMANDS");
}

void loopNarayanCore() {
  processSerial();

#if ENABLE_WIFI
  updateWifi();
#endif

  updateAnimation();

  if (millis() - lastFrame >= 80) {
    lastFrame = millis();
    drawFace();
  }
}


// ================= VOLIO DRIVE SUBSYSTEM =================
// ==========================================
// TUNING (sesuaikan di lapangan)
// ==========================================
#define DEADZONE          100     // zona mati stik untuk manual
#define OVERRIDE_AXIS     350     // stik > ini saat auto = ambil alih
#define ANALOG_MIN_PWM    85      // PWM minimum agar motor mulai bergerak
#define ANALOG_MAX_PWM    255     // PWM maksimum analog
#define ANALOG_STEER_GAIN 0.85f   // sensitivitas belok analog kiri
#define STEER_WITH_MOTOR  true    // true = belok menggunakan motor

// Kalibrasi arah motor:
// Jika motor berputar terbalik terhadap perintah maju, ubah flag motor tersebut ke true.
#define LEFT_MOTOR_INVERT  false
#define RIGHT_MOTOR_INVERT false

#define MENU_MASK   MISC_BUTTON_HOME   // tombol Options. Kalau tidak bereaksi,
#define SHARE_MASK  MISC_BUTTON_BACK   // lihat log "MISC: 0x...." di Serial lalu ganti

#define UTURN_MS          900     // durasi putar balik navigasi lama (kalibrasi!)
#define TURN_MS           350     // durasi belok koreksi saat auto

// Putar balik tombol L1/R1: PWM diterapkan pada pin input L298N.
// ENA/ENB boleh tetap dijumper ke 5V; jangan pasang jumper PWM tambahan.
#define SPIN180_MS        1500    // durasi awal putaran 180 derajat (kalibrasi lapangan)
#define SPIN180_PWM       115     // 0..255; lebih kecil = putaran lebih pelan
#define MOTOR_PWM_FREQ    1000
#define MOTOR_PWM_BITS    8
#define PWM_CH_IN1        0
#define PWM_CH_IN2        1
#define PWM_CH_IN3        2
#define PWM_CH_IN4        3
#define ARRIVE_RSSI       -45     // RSSI >= ini dianggap sampai (dBm)
#define NAV_TICK_MS       600     // interval evaluasi arah saat auto
#define WORSE_DB          2       // turun >= ini dianggap menjauh
#define LOST_MS           4000    // stasiun dianggap hilang bila tak terlihat
#define TRANSIT_WAIT_MS   5000    // berhenti di titik transit
#define ARRIVE_END_MS     2500    // berhenti di titik akhir
#define SCAN_INTERVAL_MS  1800
#define SCAN_CHANNEL      1       // harus sama dengan channel softAP stasiun
#define RSSI_ALPHA        0.4f    // penghalusan RSSI (0..1)

// ==========================================
// OLED (shared with NARAYAN AI CORE)
// ==========================================

// ==========================================
// PIN
// ==========================================
#define IN1 25
#define IN2 26
#define IN3 27
#define IN4 14

#define RELAY_FL 16
#define RELAY_FR 17
#define RELAY_RL 18         
#define RELAY_RR 19
#define RELAY_ON  LOW
#define RELAY_OFF HIGH

// ==========================================
// DAFTAR STASIUN (SSID harus sama dengan sketch stasiun)
// index 0 = TERMINAL utama, sisanya tujuan/transit
// ==========================================
struct Station {
  const char* ssid;
  const char* name;
  float rssi;
  unsigned long lastSeen;
  bool seen;
};

Station stations[] = {
  {"VOLIO-TERMINAL", "TERMINAL", -100, 0, false},
  {"VOLIO-TUJUAN-1", "TUJUAN 1",  -100, 0, false},
  {"VOLIO-TUJUAN-2", "TUJUAN 2",  -100, 0, false},
  {"VOLIO-TUJUAN-3", "TUJUAN 3",  -100, 0, false},
};
const int NUM_STATIONS = sizeof(stations) / sizeof(stations[0]);

bool stationVisible(int i) {
  return stations[i].seen && (millis() - stations[i].lastSeen < LOST_MS);
}

// ==========================================
// TOMBOL (bitmask) + edge detect
// ==========================================
#define B_X        (1 << 0)
#define B_CIRCLE   (1 << 1)
#define B_SQUARE   (1 << 2)
#define B_TRIANGLE (1 << 3)
#define B_L1       (1 << 4)
#define B_R1       (1 << 5)
#define B_L2       (1 << 6)
#define B_UP       (1 << 7)
#define B_DOWN     (1 << 8)
#define B_MENU     (1 << 9)
#define B_SHARE    (1 << 10)
#define B_R2       (1 << 11)

uint32_t prevButtons = 0;
uint16_t lastMisc = 0;

// ==========================================
// STATE
// ==========================================
ControllerPtr myControllers[BP32_MAX_GAMEPADS];
char controllerName[32] = "NONE";

unsigned long lastDisplay = 0;
unsigned long lastSerial = 0;

enum Mode { MODE_MANUAL, MODE_AUTO };
Mode mode = MODE_MANUAL;

enum Nav { NAV_IDLE, NAV_FORWARD, NAV_TURN, NAV_ARRIVED, NAV_LOST };
Nav navState = NAV_IDLE;

enum MenuState { MENU_CLOSED, MENU_MAIN, MENU_DEST, MENU_VERSION, MENU_STATUS, MENU_CONTROLS, MENU_IDENTITY };
MenuState menuState = MENU_CLOSED;
int menuCursor = 0;
uint8_t controlsPage = 0;
const uint8_t IDENTITY_PAGES = 2;
uint8_t identityPage = 0;

bool showSignal = false;
bool tourMode = false;  // true saat menjalankan rute keliling

// rute
int route[8];
int routeLen = 0;
int routeIdx = 0;

// navigasi
unsigned long navTick = 0;
unsigned long turnEnd = 0;
unsigned long arriveAt = 0;
float navLastRssi = -100;
int worseCount = 0;

// putar balik
bool uturning = false;
unsigned long uturnEnd = 0;

// Aksi putar balik manual dari tombol L1/R1
bool spin180Active = false;
int8_t spin180Direction = 0; // -1 = kiri, +1 = kanan
unsigned long spin180End = 0;

// indikator
bool hazard = false, senL = false, senR = false;
bool fFwd = false, fBack = false, fLeft = false, fRight = false;
bool blinkAll = false;
bool relayFL = false, relayFR = false, relayRL = false, relayRR = false;
const char* carDirection = "STOP";

// pesan singkat di OLED
char msg[22] = "";
unsigned long msgUntil = 0;

void setMsg(const char* s) {
  strlcpy(msg, s, sizeof(msg));
  msgUntil = millis() + 2500;
}

// ==========================================
// MOTOR  (l,r : -1 mundur, 0 stop, 1 maju)
// ==========================================
void writeMotorInput(int pin, int channel, uint8_t duty) {
  // Arduino-ESP32 2.x: PWM pada pin input L298N.
  ledcWrite(channel, duty);
}

void setMotorLeft(int direction, uint8_t duty = 255) {
  if (LEFT_MOTOR_INVERT) direction = -direction;

  if (direction > 0) {
    writeMotorInput(IN2, PWM_CH_IN2, 0);
    writeMotorInput(IN1, PWM_CH_IN1, duty);
  } else if (direction < 0) {
    writeMotorInput(IN1, PWM_CH_IN1, 0);
    writeMotorInput(IN2, PWM_CH_IN2, duty);
  } else {
    writeMotorInput(IN1, PWM_CH_IN1, 0);
    writeMotorInput(IN2, PWM_CH_IN2, 0);
  }
}

void setMotorRight(int direction, uint8_t duty = 255) {
  if (RIGHT_MOTOR_INVERT) direction = -direction;

  if (direction > 0) {
    writeMotorInput(IN4, PWM_CH_IN4, 0);
    writeMotorInput(IN3, PWM_CH_IN3, duty);
  } else if (direction < 0) {
    writeMotorInput(IN3, PWM_CH_IN3, 0);
    writeMotorInput(IN4, PWM_CH_IN4, duty);
  } else {
    writeMotorInput(IN3, PWM_CH_IN3, 0);
    writeMotorInput(IN4, PWM_CH_IN4, 0);
  }
}

void drive(int l, int r) {
  setMotorLeft(l, 255);
  setMotorRight(r, 255);
}

// Perintah motor bertanda: negatif=mundur, positif=maju,
// besar nilai menentukan kecepatan PWM.
void setMotorLeftCommand(int command) {
  command = constrain(command, -255, 255);
  setMotorLeft((command > 0) - (command < 0), (uint8_t)abs(command));
}

void setMotorRightCommand(int command) {
  command = constrain(command, -255, 255);
  setMotorRight((command > 0) - (command < 0), (uint8_t)abs(command));
}

void driveMix(int leftCommand, int rightCommand) {
  setMotorLeftCommand(leftCommand);
  setMotorRightCommand(rightCommand);
}

void driveSlowPivot(int direction, uint8_t duty) {
  // Pivot kanan: roda kiri maju, roda kanan mundur.
  // Pivot kiri : roda kiri mundur, roda kanan maju.
  if (direction > 0) {
    setMotorLeft(1, duty);
    setMotorRight(-1, duty);
  } else {
    setMotorLeft(-1, duty);
    setMotorRight(1, duty);
  }
}

void motorStop() { drive(0, 0); }

// Pivot helpers: left pivot = motor kiri mundur, motor kanan maju.
// Right pivot = motor kiri maju, motor kanan mundur.
void pivotLeft()  { drive(-1, 1); }
void pivotRight() { drive(1, -1); }

// ==========================================
// RELAY
// ==========================================
void setRelay(bool fl, bool fr, bool rl, bool rr) {
  relayFL = fl; relayFR = fr; relayRL = rl; relayRR = rr;
  digitalWrite(RELAY_FL, fl ? RELAY_ON : RELAY_OFF);
  digitalWrite(RELAY_FR, fr ? RELAY_ON : RELAY_OFF);
  digitalWrite(RELAY_RL, rl ? RELAY_ON : RELAY_OFF);
  digitalWrite(RELAY_RR, rr ? RELAY_ON : RELAY_OFF);
}

void allRelayON()  { setRelay(true, true, true, true); }
void allRelayOFF() { setRelay(false, false, false, false); }

void updateRelays() {
  bool blink = ((millis() / 400) % 2) == 0;
  bool fl = false, fr = false, rl = false, rr = false;

  if (fFwd)   { fl = true; fr = true; }
  if (fBack)  { rl = true; rr = true; }
  if (fLeft)  { fl = true; rl = true; }
  if (fRight) { fr = true; rr = true; }

  if (hazard || blinkAll) {
    fl = fr = rl = rr = blink;
  } else if (spin180Active) {
    // Saat putar balik, relay sisi yang dituju berkedip bersama.
    if (spin180Direction < 0) { fl = blink; rl = blink; }
    else                      { fr = blink; rr = blink; }
  } else {
    if (senL) { fl = blink; rl = blink; }
    if (senR) { fr = blink; rr = blink; }
  }
  setRelay(fl, fr, rl, rr);
}

void computeDirection() {
  if (fFwd && fLeft)        carDirection = "FORWARD LEFT";
  else if (fFwd && fRight)  carDirection = "FORWARD RIGHT";
  else if (fBack && fLeft)  carDirection = "BACK LEFT";
  else if (fBack && fRight) carDirection = "BACK RIGHT";
  else if (fFwd)            carDirection = "FORWARD";
  else if (fBack)           carDirection = "BACKWARD";
  else if (fLeft)           carDirection = "LEFT";
  else if (fRight)          carDirection = "RIGHT";
  else                      carDirection = "STOP";
}

void clearFlags() {
  fFwd = fBack = fLeft = fRight = false;
  blinkAll = false;
}

// ==========================================
// SCAN STASIUN (WiFi async, 1 channel saja)
// ==========================================
bool scanRunning = false;
unsigned long lastScanStart = 0;

void scanLoop() {
  if (!scanRunning) {
    if (millis() - lastScanStart >= SCAN_INTERVAL_MS) {
      WiFi.scanNetworks(true, false, false, 100, SCAN_CHANNEL);
      scanRunning = true;
      lastScanStart = millis();
    }
    return;
  }

  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;

  scanRunning = false;

  if (n > 0) {
    for (int i = 0; i < n; i++) {
      String s = WiFi.SSID(i);
      for (int k = 0; k < NUM_STATIONS; k++) {
        if (s == stations[k].ssid) {
          float raw = (float)WiFi.RSSI(i);
          if (stationVisible(k)) {
            stations[k].rssi += RSSI_ALPHA * (raw - stations[k].rssi);
          } else {
            stations[k].rssi = raw;
          }
          stations[k].seen = true;
          stations[k].lastSeen = millis();
        }
      }
    }
  }
  WiFi.scanDelete();
}

// ==========================================
// NAVIGASI OTOMATIS
// ==========================================
int currentTarget() {
  if (routeLen <= 0) return -1;
  return route[routeIdx];
}

void resetNavTimers() {
  int t = currentTarget();
  navTick = millis();
  worseCount = 0;
  navLastRssi = (t >= 0) ? stations[t].rssi : -100;
}

void beginAuto() {
  mode = MODE_AUTO;
  navState = NAV_FORWARD;
  resetNavTimers();
}

void startRoute(int idx) {
  tourMode = false;
  route[0] = idx;
  routeLen = 1;
  routeIdx = 0;
  beginAuto();
}

void startTour() {
  tourMode = true;
  // Tujuan 1..N lalu kembali ke terminal
  routeLen = 0;
  for (int i = 1; i < NUM_STATIONS && routeLen < 7; i++) route[routeLen++] = i;
  route[routeLen++] = 0;
  routeIdx = 0;
  beginAuto();
}

void cancelAuto() {
  tourMode = false;
  mode = MODE_MANUAL;
  navState = NAV_IDLE;
  routeLen = 0;
  routeIdx = 0;
}

void navResume() {
  if (mode == MODE_AUTO && navState != NAV_IDLE && navState != NAV_ARRIVED) {
    navState = NAV_FORWARD;
    resetNavTimers();
  }
}

void navUpdate() {
  int t = currentTarget();
  if (t < 0) { cancelAuto(); return; }
  unsigned long now = millis();

  switch (navState) {

    case NAV_FORWARD: {
      if (!stationVisible(t)) {
        navState = NAV_LOST;
        motorStop();
        break;
      }

      if (stations[t].rssi >= ARRIVE_RSSI) {
        motorStop();
        navState = NAV_ARRIVED;
        arriveAt = now;
        char b[22];
        snprintf(b, sizeof(b), "SAMPAI:%s", stations[t].name);
        setMsg(b);
        break;
      }

      drive(1, 1);
      fFwd = true;

      if (now - navTick >= NAV_TICK_MS) {
        navTick = now;
        float cur = stations[t].rssi;
        if (cur < navLastRssi - WORSE_DB) worseCount++;
        else worseCount = 0;
        navLastRssi = cur;

        if (worseCount >= 2) {   // sinyal terus melemah -> salah arah
          worseCount = 0;
          navState = NAV_TURN;
          turnEnd = now + TURN_MS;
        }
      }
      break;
    }

    case NAV_TURN:
      pivotRight();               // pivot kanan
      fRight = true;
      if (now >= turnEnd) {
        motorStop();
        navState = NAV_FORWARD;
        resetNavTimers();
      }
      break;

    case NAV_ARRIVED: {
      motorStop();
      blinkAll = true;
      bool more = (routeIdx + 1 < routeLen);
      unsigned long waitMs = more ? TRANSIT_WAIT_MS : ARRIVE_END_MS;
      if (now - arriveAt >= waitMs) {
        if (more) {
          routeIdx++;
          navState = NAV_FORWARD;
          resetNavTimers();
        } else {
          cancelAuto();
          setMsg("RUTE SELESAI");
        }
      }
      break;
    }

    case NAV_LOST:
      motorStop();
      blinkAll = true;
      if (stationVisible(t)) {
        navState = NAV_FORWARD;
        resetNavTimers();
      }
      break;

    default:
      break;
  }
}

// ==========================================
// MANUAL
// ==========================================
void manualDrive(int x, int y, bool forwardHeld, bool reverseHeld) {
  // Stik kiri: Y untuk maju/mundur, X untuk arah/belok.
  // Trigger R2/L2 tetap dipertahankan sebagai kontrol alternatif.
  int throttle = 0;
  int steer = 0;

  if (forwardHeld && !reverseHeld) {
    throttle = 255;
  } else if (reverseHeld && !forwardHeld) {
    throttle = -255;
  } else if (!forwardHeld && !reverseHeld) {
    if (abs(y) > DEADZONE) {
      // Pada Bluepad32, axisY negatif saat stik didorong ke atas.
      int rawThrottle = -y;
      int magnitude = map(abs(rawThrottle), DEADZONE, 512, ANALOG_MIN_PWM, ANALOG_MAX_PWM);
      magnitude = constrain(magnitude, ANALOG_MIN_PWM, ANALOG_MAX_PWM);
      throttle = (rawThrottle > 0) ? magnitude : -magnitude;
    }
  }

  if (abs(x) > DEADZONE) {
    int rawSteer = (x > 0) ? (x - DEADZONE) : (x + DEADZONE);
    steer = (int)(rawSteer * ANALOG_STEER_GAIN);
  }

  // Saat maju/mundur, analog X membedakan kecepatan roda kiri/kanan.
  // Saat throttle netral, analog X tetap bisa memutar robot di tempat.
  int leftCommand  = constrain(throttle + steer, -255, 255);
  int rightCommand = constrain(throttle - steer, -255, 255);

  fFwd = throttle > 0;
  fBack = throttle < 0;
  fLeft = (x < -DEADZONE);
  fRight = (x > DEADZONE);

  if (forwardHeld && reverseHeld) {
    fFwd = fBack = fLeft = fRight = false;
    motorStop();
    return;
  }

  driveMix(leftCommand, rightCommand);
}

// ==========================================
// PUTAR BALIK
// ==========================================
void startUturn() {
  uturning = true;
  uturnEnd = millis() + UTURN_MS;
  setMsg("PUTAR BALIK");
}

void startSpin180(int direction) {
  // Hanya dipanggil pada MANUAL MODE; aksi lama dibatalkan lebih dulu.
  cancelAuto();
  uturning = false;
  spin180Direction = (direction < 0) ? -1 : 1;
  spin180Active = true;
  spin180End = millis() + SPIN180_MS;
  senL = senR = false;
  fFwd = fBack = false;
  fLeft = (spin180Direction < 0);
  fRight = (spin180Direction > 0);
  setMsg(spin180Direction < 0 ? "PUTAR KIRI 180" : "PUTAR KANAN 180");
}

void stopSpin180() {
  spin180Active = false;
  spin180Direction = 0;
  motorStop();
}

// ==========================================
// MENU
// ==========================================
const char* mainItems[] = {"AI MODE", "MANUAL MODE", "NAVIGATION", "ROBOT STATUS", "IDENTITAS ROBOT", "FUNGSI TOMBOL", "VERSI PROGRAM"};
enum MainItem { MI_AI, MI_MANUAL, MI_NAV, MI_STATUS, MI_IDENTITY, MI_CONTROLS, MI_VERSION };
const int MAIN_COUNT = 7;
const char* PROGRAM_VERSION = "NARAYAN + VOLIO v1.3";

int menuCount() {
  return (menuState == MENU_MAIN) ? MAIN_COUNT : NUM_STATIONS + 1;
}

void closeMenu() {
  menuState = MENU_CLOSED;
  navResume();
}

void emergencyStop() {
  cancelAuto();
  uturning = false;
  stopSpin180();
  menuState = MENU_CLOSED;
  motorStop();
  driveEmergency = true;
  setMsg("STOP DARURAT");
}

void menuHandle(uint32_t pressed) {
  if (pressed & B_SQUARE) {
    if (menuState == MENU_DEST) { menuState = MENU_MAIN; menuCursor = 2; }
    else closeMenu();
    return;
  }
  int count = menuCount();
  if (pressed & B_UP) menuCursor = (menuCursor + count - 1) % count;
  if (pressed & B_DOWN) menuCursor = (menuCursor + 1) % count;
  if (!(pressed & B_X)) return;

  if (menuState == MENU_MAIN) {
    switch (menuCursor) {
      case 0: // AI MODE
        motorStop(); cancelAuto(); uturning = false;
        robotOperatingMode = ROBOT_AI_MODE; driveEmergency = false;
        currentExpression = HAPPY; moodStart = millis(); setMsg("AI MODE AKTIF"); closeMenu(); break;
      case 1: // MANUAL MODE
        motorStop(); cancelAuto(); uturning = false;
        robotOperatingMode = ROBOT_MANUAL_MODE; driveEmergency = false;
        currentExpression = CURIOUS; moodStart = millis();
        setMsg("MANUAL MODE"); closeMenu(); break;
      case 2: // NAVIGATION: pilih tujuan atau rute keliling
        menuState = MENU_DEST; menuCursor = 0; break;
      case MI_STATUS:
        menuState = MENU_STATUS; menuCursor = 0; break;
      case MI_IDENTITY:
        menuState = MENU_IDENTITY; menuCursor = 0; identityPage = 0; break;
      case MI_CONTROLS:
        menuState = MENU_CONTROLS; menuCursor = 0; controlsPage = 0; break;
      case MI_VERSION:
        menuState = MENU_VERSION; menuCursor = 0; break;
    }
  } else if (menuState == MENU_DEST) {
    if (menuCursor < NUM_STATIONS) startRoute(menuCursor);
    else startTour();
    robotOperatingMode = ROBOT_AUTO_MODE; driveEmergency = false;
    currentExpression = tourMode ? CURIOUS : THINKING; moodStart = millis();
    uturning = false; setMsg(tourMode ? "MODE KELILING" : "AUTO NAV AKTIF"); closeMenu();
  }
}

// ==========================================
// BACA TOMBOL
// ==========================================
uint32_t readButtons(ControllerPtr c) {
  uint32_t b = 0;
  if (c->a()) b |= B_X;
  if (c->b()) b |= B_CIRCLE;
  if (c->x()) b |= B_SQUARE;
  if (c->y()) b |= B_TRIANGLE;
  if (c->l1()) b |= B_L1;
  if (c->r1()) b |= B_R1;
  if (c->l2() || c->brake() > 700) b |= B_L2;
  if (c->r2() || c->throttle() > 700) b |= B_R2;

  uint8_t d = c->dpad();
  if (d & DPAD_UP)   b |= B_UP;
  if (d & DPAD_DOWN) b |= B_DOWN;

  uint16_t m = c->miscButtons();
  if (m && m != lastMisc) Serial.printf("MISC: 0x%04X\n", m);   // bantu cek mapping
  lastMisc = m;
  if (m & MENU_MASK)  b |= B_MENU;
  if (m & SHARE_MASK) b |= B_SHARE;
  return b;
}

// ==========================================
// CONTROLLER CALLBACKS
// ==========================================
void onConnectedController(ControllerPtr ctl) {
  for (int i = 0; i < BP32_MAX_GAMEPADS; i++) {
    if (myControllers[i] == nullptr) {
      myControllers[i] = ctl;

      ControllerProperties properties = ctl->getProperties();
      snprintf(controllerName, sizeof(controllerName), "%s", ctl->getModelName().c_str());

      Serial.println("======================");
      Serial.println("PS4 CONNECTED!");
      Serial.println(controllerName);
      Serial.printf("VID:%04X PID:%04X\n", properties.vendor_id, properties.product_id);

      motorStop();
      allRelayOFF();
      prevButtons = 0;
      break;
    }
  }
}

void onDisconnectedController(ControllerPtr ctl) {
  for (int i = 0; i < BP32_MAX_GAMEPADS; i++) {
    if (myControllers[i] == ctl) {
      myControllers[i] = nullptr;
      strcpy(controllerName, "NONE");
      Serial.println("PS4 DISCONNECTED!");

      // Failsafe: motor berhenti, semua relay ON, batal otomatis
      motorStop();
      cancelAuto();
      robotOperatingMode = ROBOT_AI_MODE;
      driveEmergency = false;
      uturning = false;
      stopSpin180();
      menuState = MENU_CLOSED;
      hazard = senL = senR = false;
      allRelayON();
      carDirection = "DISCONNECTED";
      break;
    }
  }
}

ControllerPtr getController() {
  for (int i = 0; i < BP32_MAX_GAMEPADS; i++) {
    ControllerPtr ctl = myControllers[i];
    if (ctl != nullptr && ctl->isConnected() && ctl->isGamepad()) return ctl;
  }
  return nullptr;
}

// ==========================================
// PROSES UTAMA (controller terhubung)
// ==========================================
void processController(ControllerPtr ctl) {
  unsigned long now = millis();

  uint32_t cur = readButtons(ctl);
  uint32_t pressed = cur & ~prevButtons;
  prevButtons = cur;

  int x = ctl->axisX();
  int y = ctl->axisY();

  clearFlags();

  // --- tombol global ---
  if (pressed & B_CIRCLE) { emergencyStop(); driveEmergency = true; }
  if (pressed & B_SHARE) {
    if (robotOperatingMode == ROBOT_AI_MODE && menuState == MENU_CLOSED) {
      // Shortcut AI: langsung buka daftar tujuan / rute keliling.
      menuState = MENU_DEST;
      menuCursor = 0;
      showSignal = false;
    }
  }
  if ((pressed & B_TRIANGLE) && robotOperatingMode != ROBOT_AI_MODE) {
    uturning = false; startRoute(0); robotOperatingMode = ROBOT_AUTO_MODE;
    currentExpression = THINKING; moodStart = millis();
    setMsg("KEMBALI TERMINAL");
  }

  if (pressed & B_MENU) {
    if (menuState == MENU_CLOSED) { menuState = MENU_MAIN; menuCursor = 0; }
    else closeMenu();
    pressed &= ~(B_X | B_SQUARE | B_UP | B_DOWN);   // jangan dobel proses
  }

  // AI MODE: PS4 hanya membuka menu / emergency stop. Tidak pernah menggerakkan motor.
  if (robotOperatingMode == ROBOT_AI_MODE && menuState == MENU_CLOSED) {
    motorStop(); computeDirection(); updateRelays(); return;
  }

  // --- menu terbuka: mobil berhenti ---
  if (menuState == MENU_IDENTITY) {
    if (pressed & (B_X | B_SQUARE)) { menuState = MENU_MAIN; menuCursor = MI_IDENTITY; }
    if (pressed & B_UP)   identityPage = (identityPage + IDENTITY_PAGES - 1) % IDENTITY_PAGES;
    if (pressed & B_DOWN) identityPage = (identityPage + 1) % IDENTITY_PAGES;
    motorStop();
    computeDirection();
    updateRelays();
    return;
  }

  if (menuState == MENU_CONTROLS) {
    if (pressed & (B_X | B_SQUARE)) { menuState = MENU_MAIN; menuCursor = MI_CONTROLS; }
    if (pressed & (B_UP | B_DOWN)) controlsPage = 1 - controlsPage;
    motorStop();
    computeDirection();
    updateRelays();
    return;
  }

  if (menuState == MENU_VERSION || menuState == MENU_STATUS) {
    if (pressed & (B_X | B_SQUARE)) {
      menuCursor = (menuState == MENU_STATUS) ? MI_STATUS : MI_VERSION;
      menuState = MENU_MAIN;
    }
    motorStop();
    computeDirection();
    updateRelays();
    return;
  }

  if (menuState != MENU_CLOSED) {
    menuHandle(pressed);
    motorStop();
    computeDirection();
    updateRelays();
    return;
  }

  // --- L1/R1: putar balik otomatis 180 derajat ---
  // L1 = pivot kiri pelan + relay kiri depan/belakang.
  // R1 = pivot kanan pelan + relay kanan depan/belakang.
  if (robotOperatingMode == ROBOT_MANUAL_MODE && !driveEmergency) {
    if (pressed & B_L1) startSpin180(-1);
    else if (pressed & B_R1) startSpin180(1);
  }

  // --- ambil alih manual ---
  bool stickActive = (abs(x) > OVERRIDE_AXIS) || (abs(y) > OVERRIDE_AXIS);
  if (stickActive && (mode == MODE_AUTO || uturning || spin180Active)) {
    cancelAuto();
    uturning = false;
    stopSpin180();
    robotOperatingMode = ROBOT_MANUAL_MODE;
    currentExpression = CURIOUS;
    moodStart = millis();
    setMsg("MANUAL (STIK)");
  }

  // Emergency latch: stop remains until explicit mode selection from menu.
  if (driveEmergency) { stopSpin180(); motorStop(); computeDirection(); updateRelays(); return; }

  // --- pilih sumber gerak ---
  if (spin180Active) {
    if (now >= spin180End) {
      stopSpin180();
      setMsg("PUTAR BALIK SELESAI");
    } else {
      driveSlowPivot(spin180Direction, SPIN180_PWM);
      fFwd = fBack = false;
      fLeft = (spin180Direction < 0);
      fRight = (spin180Direction > 0);
    }
  } else if (uturning) {
    if (now >= uturnEnd) {
      uturning = false;
      motorStop();
      navResume();
    } else {
      pivotRight();           // putar di tempat (arah kanan)
      fRight = true;
    }
  } else if (robotOperatingMode == ROBOT_AUTO_MODE && mode == MODE_AUTO) {
    navUpdate();
  } else if (robotOperatingMode == ROBOT_MANUAL_MODE) {
    manualDrive(x, y, (cur & B_R2) != 0, (cur & B_L2) != 0);
  } else {
    motorStop();
  }

  computeDirection();
  updateRelays();
}

// ==========================================
// OLED
// ==========================================
void drawMenu() {
  display.setCursor(0, 0);
  display.println(menuState == MENU_MAIN ? "NARAYAN SYSTEM  X=OK" : "NAVIGATION X=OK []=BACK");
  display.drawLine(0, 9, 128, 9, SSD1306_WHITE);

  int count = menuCount();
  int first = menuCursor - 2;
  if (first > count - 5) first = count - 5;
  if (first < 0) first = 0;

  for (int row = 0; row < 5; row++) {
    int i = first + row;
    if (i >= count) break;

    char line[24];
    char cur = (i == menuCursor) ? '>' : ' ';

    if (menuState == MENU_MAIN) {
      bool active = (i == 0 && robotOperatingMode == ROBOT_AI_MODE) || (i == 1 && robotOperatingMode == ROBOT_MANUAL_MODE) || (i == 2 && robotOperatingMode == ROBOT_AUTO_MODE);
      snprintf(line, sizeof(line), "%c %s%s", cur, mainItems[i], active ? " *" : "");
    } else if (menuState == MENU_DEST && i < NUM_STATIONS) {
      char sig[8];
      if (stationVisible(i)) snprintf(sig, sizeof(sig), "%ddB", (int)stations[i].rssi);
      else strcpy(sig, "---");
      snprintf(line, sizeof(line), "%c %-9s %s", cur, stations[i].name, sig);
    } else if (menuState == MENU_DEST) {
      snprintf(line, sizeof(line), "%c RUTE KELILING", cur);
    } else {
      snprintf(line, sizeof(line), "%c VERSI PROGRAM", cur);
    }
    display.setCursor(0, 12 + row * 10);
    display.println(line);
  }
}

void drawSignal() {
  display.setCursor(0, 0);
  display.println("SINYAL STASIUN");
  display.drawLine(0, 9, 128, 9, SSD1306_WHITE);
  for (int i = 0; i < NUM_STATIONS && i < 5; i++) {
    char line[24], sig[10];
    if (stationVisible(i)) snprintf(sig, sizeof(sig), "%d dB", (int)stations[i].rssi);
    else strcpy(sig, "--");
    snprintf(line, sizeof(line), "%-9s %s", stations[i].name, sig);
    display.setCursor(0, 13 + i * 10);
    display.println(line);
  }
}

const char* navText() {
  switch (navState) {
    case NAV_FORWARD: return "MENUJU";
    case NAV_TURN:    return "KOREKSI ARAH";
    case NAV_ARRIVED: return "SAMPAI";
    case NAV_LOST:    return "CARI SINYAL";
    default:          return "-";
  }
}

void drawMain(ControllerPtr ctl) {
  char line[28];

  snprintf(line, sizeof(line), "NARAYAN | %s", robotOperatingMode == ROBOT_AUTO_MODE ? "AUTO" : "MANUAL");
  display.setCursor(0, 0);
  display.println(line);
  display.drawLine(0, 9, 128, 9, SSD1306_WHITE);

  display.setCursor(0, 12);
  display.println("PS4: CONNECTED");

  if (mode == MODE_AUTO && currentTarget() >= 0) {
    int t = currentTarget();
    snprintf(line, sizeof(line), "KE:%s (%d/%d)", stations[t].name, routeIdx + 1, routeLen);
    display.setCursor(0, 23);
    display.println(line);

    if (stationVisible(t)) snprintf(line, sizeof(line), "%s %ddB", navText(), (int)stations[t].rssi);
    else snprintf(line, sizeof(line), "%s --", navText());
    display.setCursor(0, 34);
    display.println(line);
  } else {
    snprintf(line, sizeof(line), "ARAH: %s", uturning ? "PUTAR BALIK" : carDirection);
    display.setCursor(0, 23);
    display.println(line);

    snprintf(line, sizeof(line), "X:%d Y:%d", ctl->axisX(), ctl->axisY());
    display.setCursor(0, 34);
    display.println(line);
  }

  snprintf(line, sizeof(line), "FL:%d FR:%d RL:%d RR:%d", relayFL, relayFR, relayRL, relayRR);
  display.setCursor(0, 45);
  display.println(line);

  display.setCursor(0, 56);
  if (msg[0] && millis() < msgUntil) display.println(msg);
  else display.println("OPT=MENU SHARE=NAV (AI)");
}

// ----- Halaman IDENTITAS ROBOT -----

// Bar judul terbalik (teks hitam di latar putih), tinggi 8 px.
void drawHeaderBar(int y, const char* text) {
  display.fillRect(0, y, SCREEN_WIDTH, 8, SSD1306_WHITE);
  display.setTextColor(SSD1306_BLACK);
  display.setCursor(1, y);
  display.print(text);
  display.setTextColor(SSD1306_WHITE);
}

// Indikator halaman (kotak terisi = halaman aktif) di ujung kanan bar judul.
void drawPageDots(int y, uint8_t page, uint8_t total) {
  int x = SCREEN_WIDTH - 1 - (total * 6 - 2);
  for (uint8_t i = 0; i < total; i++) {
    if (i == page) display.fillRect(x, y + 2, 4, 4, SSD1306_BLACK);
    else           display.drawRect(x, y + 2, 4, 4, SSD1306_BLACK);
    x += 6;
  }
}

// "Label: nilai" dalam satu baris (maks 21 karakter). Nilai yang terlalu
// panjang (mis. SSID 32 karakter) digeser pelan agar terbaca penuh.
void drawLabelValue(int y, const char* label, const String& value) {
  const int MAX_CHARS = 21;
  int avail = MAX_CHARS - (int)strlen(label);
  display.setCursor(0, y);
  display.print(label);
  if ((int)value.length() <= avail) {
    display.print(value);
    return;
  }
  String loopText = value + "   " + value;
  int off = (millis() / 350) % (value.length() + 3);
  display.print(loopText.substring(off, off + avail));
}

const char* rssiQuality(int rssi) {
  if (rssi >= -60) return "STRONG";
  if (rssi >= -75) return "FAIR";
  return "WEAK";
}

void drawIdentity() {
  display.setTextWrap(false);

  if (identityPage == 0) {
    drawHeaderBar(0, "VOLIOFUN ROBOTICS");
    drawPageDots(0, 0, IDENTITY_PAGES);
    drawLabelValue(8,  "Name: ",     robotName);
    drawLabelValue(16, "ID: ",       robotId);
    drawLabelValue(24, "Device: ",   "ESP32 DevKit");
    drawLabelValue(32, "Core: ",     "NARAYAN AI Core");
    drawLabelValue(40, "Drive: ",    "VOLIO Drive");
    drawLabelValue(48, "Firmware: ", FIRMWARE);
    drawLabelValue(56, "Profile: ",  deviceProfile);
  } else {
    // Semua nilai dibaca ulang setiap frame OLED -> realtime.
    bool wifiOn = wifiIsConnected();
    char buf[24];

    snprintf(buf, sizeof(buf), "WIFI (%s)", wifiStateText());
    drawHeaderBar(0, buf);
    drawPageDots(0, 1, IDENTITY_PAGES);

    drawLabelValue(8,  "SSID: ", wifiOn ? liveSsid() : String("-"));
    drawLabelValue(16, "IP: ",   wifiOn ? liveIp()   : String("-"));
    if (wifiOn) {
      int r = liveRssi();
      snprintf(buf, sizeof(buf), "%ddBm %s", r, rssiQuality(r));
    } else {
      strcpy(buf, "-");
    }
    drawLabelValue(24, "Signal: ", buf);

    drawHeaderBar(32, "URMK APPLICATION");

    bool srv = urmkServersRunning();
    snprintf(buf, sizeof(buf), "Port %u", (unsigned)TCP_PORT);
    drawLabelValue(40, "TCP Server: ", srv ? String(buf) : String("OFF"));
    drawLabelValue(48, "App: ", urmkAppConnected() ? "CONNECTED" : "DISCONNECTED");
    snprintf(buf, sizeof(buf), "UDP %u", (unsigned)UDP_PORT);
    drawLabelValue(56, "Discovery: ", srv ? String(buf) : String("OFF"));
  }

  display.setTextWrap(true);
}

void drawDriveDashboard() {
  if (!oledReady) return;

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  ControllerPtr ctl = getController();

  if (ctl == nullptr) {
    display.setCursor(0, 0);
    display.println("VOLIO RC CAR SYSTEM");
    display.drawLine(0, 10, 128, 10, SSD1306_WHITE);
    display.setCursor(0, 17);
    display.println("PS4: DISCONNECTED");
    display.setCursor(0, 29);
    display.println("MOTOR: STOP");
    display.setCursor(0, 42);
    display.println("ALL RELAYS: ON");
    display.setCursor(0, 54);
    display.println("WAITING PS4...");
  } else if (menuState == MENU_VERSION) {
    display.setCursor(0, 0);
    display.println("VERSI PROGRAM");
    display.drawLine(0, 10, 128, 10, SSD1306_WHITE);
    display.setCursor(0, 20);
    display.println(PROGRAM_VERSION);
    display.setCursor(0, 36);
    display.println("VOLIOFUN / NARAYAN");
    display.setCursor(0, 52);
    display.println("X / [] UNTUK KEMBALI");
  } else if (menuState == MENU_STATUS) {
    ControllerPtr statusCtl = getController();
    display.setCursor(0, 0); display.println("ROBOT STATUS");
    display.drawLine(0, 10, 128, 10, SSD1306_WHITE);
    display.setCursor(0, 14);
    display.printf("MODE: %s", robotOperatingMode == ROBOT_AI_MODE ? "AI" : (robotOperatingMode == ROBOT_AUTO_MODE ? "AUTO" : "MANUAL"));
    display.setCursor(0, 25); display.printf("PS4: %s", statusCtl ? "CONNECTED" : "OFFLINE");
    display.setCursor(0, 36); display.printf("MOTOR: %s", carDirection);
    display.setCursor(0, 47); display.printf("NAV: %s", navText());
    display.setCursor(0, 57); display.println("X / [] KEMBALI");
  } else if (menuState == MENU_CONTROLS) {
    display.setCursor(0, 0); display.println(controlsPage == 0 ? "TOMBOL PS4 - 1/2" : "TOMBOL PS4 - 2/2");
    display.drawLine(0, 10, 128, 10, SSD1306_WHITE);
    if (controlsPage == 0) {
      display.setCursor(0, 13); display.println("STIK Y: MAJU/MUNDUR");
      display.setCursor(0, 23); display.println("STIK X: BELOK / PIVOT");
      display.setCursor(0, 33); display.println("R2 / L2: MAJU / MUNDUR");
      display.setCursor(0, 43); display.println("L1: PUTAR BALIK KIRI");
      display.setCursor(0, 53); display.println("R1: PUTAR BALIK KANAN");
    } else {
      display.setCursor(0, 13); display.println("TRIANGLE: KE TERMINAL");
      display.setCursor(0, 23); display.println("CIRCLE: STOP DARURAT");
      display.setCursor(0, 33); display.println("OPTIONS: BUKA MENU");
      display.setCursor(0, 43); display.println("SHARE: DAFTAR NAV (AI)");
      display.setCursor(0, 53); display.println("X: PILIH | []: KEMBALI");
    }
  } else if (menuState == MENU_IDENTITY) {
    drawIdentity();
  } else if (menuState != MENU_CLOSED) {
    drawMenu();
  } else if (showSignal) {
    drawSignal();
  } else {
    drawMain(ctl);
  }

  display.display();
}

void printStatus() {
  Serial.printf("ROBOT:%s DRIVE:%s DIR:%s NAV:%s | FL:%d FR:%d RL:%d RR:%d",
                robotOperatingMode == ROBOT_AI_MODE ? "AI" : (robotOperatingMode == ROBOT_AUTO_MODE ? "AUTO" : "MANUAL"),
                mode == MODE_AUTO ? "AUTO" : "MANUAL", carDirection, navText(),
                relayFL, relayFR, relayRL, relayRR);
  for (int i = 0; i < NUM_STATIONS; i++) {
    if (stationVisible(i)) Serial.printf(" | %s:%d", stations[i].name, (int)stations[i].rssi);
  }
  Serial.println();
}

// ==========================================
// SETUP
// ==========================================
void setupVolioDrive() {

  Serial.println();
  Serial.println("VOLIO RC CAR - NAVIGASI");
  Serial.println("========================");
  Serial.printf("Motor inversion - LEFT:%s RIGHT:%s\n",
                LEFT_MOTOR_INVERT ? "ON" : "OFF",
                RIGHT_MOTOR_INVERT ? "ON" : "OFF");

  pinMode(IN1, OUTPUT); pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT); pinMode(IN4, OUTPUT);

  // PWM 8-bit pada empat input L298N agar putar balik bisa diperlambat.
  ledcSetup(PWM_CH_IN1, MOTOR_PWM_FREQ, MOTOR_PWM_BITS);
  ledcSetup(PWM_CH_IN2, MOTOR_PWM_FREQ, MOTOR_PWM_BITS);
  ledcSetup(PWM_CH_IN3, MOTOR_PWM_FREQ, MOTOR_PWM_BITS);
  ledcSetup(PWM_CH_IN4, MOTOR_PWM_FREQ, MOTOR_PWM_BITS);
  ledcAttachPin(IN1, PWM_CH_IN1);
  ledcAttachPin(IN2, PWM_CH_IN2);
  ledcAttachPin(IN3, PWM_CH_IN3);
  ledcAttachPin(IN4, PWM_CH_IN4);

  pinMode(RELAY_FL, OUTPUT); pinMode(RELAY_FR, OUTPUT);
  pinMode(RELAY_RL, OUTPUT); pinMode(RELAY_RR, OUTPUT);

  motorStop();
  allRelayON();   // belum ada stik = semua relay ON

  Serial.printf("Bluepad32: %s\n", BP32.firmwareVersion());
  BP32.setup(&onConnectedController, &onDisconnectedController);

  Serial.println("BLUETOOTH READY");
  Serial.println("WAITING PS4...");

}

// ==========================================
// LOOP
// ==========================================
void loopVolioDrive() { /* dijalankan oleh loop() terintegrasi */ }

// ================================================================
// NARAYAN + VOLIO INTEGRATED ENTRY POINT
// ================================================================
void setup() {
  setupNarayanCore();       // identity, NVS, URMK WiFi, shared OLED, face engine
  setupVolioDrive();        // motor pins, relays, Bluepad32
  robotOperatingMode = ROBOT_AI_MODE;
  motorStop();
  allRelayON();
  Serial.println("VOLIOFUN / NARAYAN INTEGRATED READY");
  Serial.println("DEFAULT MODE: NARAYAN AI (PS4 does not take motor control)");
}

void loop() {
  processSerial();
#if ENABLE_WIFI
  updateWifi();
#endif
  updateAnimation();
  BP32.update();

  ControllerPtr ctl = getController();
  if (ctl != nullptr) {
    processController(ctl);
  } else {
    motorStop();
    allRelayON();
    carDirection = "DISCONNECTED";
    if (robotOperatingMode != ROBOT_AI_MODE) {
      cancelAuto();
      uturning = false;
      robotOperatingMode = ROBOT_AI_MODE;
      menuState = MENU_CLOSED;
    }
  }

  if (robotOperatingMode == ROBOT_AUTO_MODE) scanLoop();

  if (millis() - lastDisplay >= 100) {
    // Wajah NARAYAN adalah tampilan utama di SEMUA mode operasional.
    // Hanya menu/submenu yang boleh menggantikan wajah.
    if (menuState == MENU_CLOSED) {
      drawFace();
    } else {
      drawDriveDashboard();
    }
    lastDisplay = millis();
  }

  if (millis() - lastSerial >= 500) {
    printStatus();
    lastSerial = millis();
  }
}
