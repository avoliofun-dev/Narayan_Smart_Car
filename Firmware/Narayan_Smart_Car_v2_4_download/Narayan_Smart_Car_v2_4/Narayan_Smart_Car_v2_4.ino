 /*
  Narayan Smart Car v2.4: Animated Boot + Menu UX
  PS4 DualShock 4 via Bluepad32; desktop app via Wi-Fi URMK TCP/UDP dan USB Serial.
  Library: Bluepad32 board package, Adafruit GFX/SSD1306, DFRobot_GNSS.
  Board: ESP32 klasik WROOM-32; motor driver L298N.
  ==========================================
     NARAYAN SMART CAR v2.4 PS4 CORE
     ESP32 + L298N + Bluepad32
  ==========================================

    v1.2: + IMU MPU6050 (bus I2C yang sama dengan OLED, alamat 0x68) dan kalibrasi
        gyro. Perintah USB: imu | imucal | imuclear. Offset gyro disimpan di NVS
        sehingga tidak perlu kalibrasi ulang tiap boot. Kalibrasi non-blocking
        (servo/PS4/OLED tetap jalan; servo ditahan diam selama kalibrasi).

  v2.1: indikator RGB: motor (biru), PS4 (hijau), dan E-STOP (merah).
  v1.8.1b: Chat Bridge USB/WiFi: perintah chat <teks> dan say <teks> khusus,
           ACK @NARAYAN JSON; pesan chat dipisahkan dari perintah sistem.
  v1.8.1: Emotion & Personality Engine: respons event GPS, WiFi, PS4, startup,
          dan perintah jaringan; prioritas ekspresi + durasi non-blocking.
  v1.8.0: Sensor Intelligence: klasifikasi orientasi (pitch/roll), aktivitas
          diam/bergerak/guncangan, indikasi jatuh (free-fall diikuti benturan),
          dan perintah imustatus. Fitur v1.7.0 dipertahankan.
  v1.7.0: System Health Monitor (perintah 'health'): memantau uptime, heap,
          OLED, IMU, GNSS/fix, NTP, WiFi dan status E-STOP.
          Monitor bersifat read-only dan tidak mengubah konfigurasi robot.
  v1.6.0: Jam WIB via NTP, menu jam + waktu sholat berbasis koordinat GNSS,
          notifikasi jam 09/12/15/18/21 dan pengingat waktu sholat.
  v1.5.0: Personality Engine: bosan, mengantuk, tidur, bangun, dan marah saat diguncang.
  v1.4.0: Integrasi DFRobot TEL0157 (Quectel L76K) via I2C, status GNSS,
          penyimpanan 8 waypoint di NVS, GPS lock/geofence, dan perintah Serial.
  v1.3.3: 10 ekspresi wajah, deteksi miring/guncangan MPU6050, menu sensor,
          dan buzzer pasif untuk efek suara/notifikasi.
  v1.3.1: indikator koneksi PS4: LED biru GPIO2 menyala saat stik terhubung,
          mati saat semua stik terputus; OLED menampilkan notifikasi singkat.
  Turunan dari NARAYAN VOLIOFUN INTEGRATED (versi robot beroda).
  Sistem SSC/servo humanoid dan Bluetooth HP dihapus. Penggerak motor DC L298N aktif:

  - Wajah OLED 10 ekspresi + reaksi MPU6050
  - Identitas permanen di NVS + protokol @URMK (USB + WiFi TCP 7788 + UDP 7789)
  - L298N: IN1=25, IN2=26, IN3=27, IN4=14; ENA/ENB jumper terpasang
  - PS4 Bluepad32: L1 motor enable, R1 speed, SHARE E-STOP, OPTIONS menu, CROSS sapaan, Circle mode

  WIRING
    L298N IN1=25, IN2=26, IN3=27, IN4=14; ENA/ENB jumper tetap terpasang
    L298N GND dan ESP32 GND wajib common; motor pakai suplai eksternal sesuai spesifikasi
    OLED SDA=21, SCL=22
    MPU6050 SDA=21, SCL=22 (satu bus dengan OLED), VCC 3.3V, AD0 ke GND (0x68)
    DFRobot TEL0157 GNSS: SDA/D-T=21, SCL/C-R=22, GND, VCC; switch posisi I2C
    Buzzer pasif (+) GPIO23, (-) GND
    Jangan memberi daya motor dari pin 3V3 ESP32. Satukan GND catu motor dan ESP32.

  Library : Bluepad32 board package, Adafruit GFX, Adafruit SSD1306, DFRobot_GNSS.
  Board   : ESP32 DevKit V1 (ESP32 klasik WROOM-32)
  Ukuran  : Tools -> Partition Scheme -> "Huge APP (3MB No OTA/1MB SPIFFS)"
  Bluetooth hanya untuk PS4; tidak ada Bluetooth HP.

  KEAMANAN (jujur):
  - Wi-Fi/USB mempertahankan protokol URMK desktop. Kendali motor langsung hanya PS4/USB.
  - Link Key bukan secure element; siapa pun dengan akses USB bisa membacanya.
  - E-STOP melatch motor OFF; reset lewat USB `emergencyreset` atau tahan OPTIONS 2 detik. Motor tetap OFF sampai L1.
  - E-STOP perangkat lunak bukan pengganti sakelar daya fisik.
*/

#define ENABLE_WIFI 1

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>
#include <time.h>

// Shared NVS storage; opened in loadRobotIdentity() before gpsInit().
Preferences robotPrefs;
#include "DFRobot_GNSS.h"
#include "mbedtls/md.h"
#include "esp_system.h"

#include <Bluepad32.h>
#include <sys/time.h>

ControllerPtr ps4Gamepad = nullptr;
unsigned long ps4LastInput = 0;
uint32_t ps4PrevButtons = 0;
bool ps4OptionsWasDown = false;
bool ps4ShareWasDown = false;
bool ps4L1WasDown = false;
bool ps4R1WasDown = false;
bool ps4Connected = false;
unsigned long ps4LastDrive = 0;
bool motorInvL = false, motorInvR = false, motorMoving = false;
int motorTargetL = 0, motorTargetR = 0, motorCurL = 0, motorCurR = 0;
// Putar balik otomatis 180 derajat menggunakan integrasi gyro MPU6050.
bool turn180Active = false;
int8_t turn180Direction = 0;          // +1 = kanan, -1 = kiri
float turn180Angle = 0.0f;
unsigned long turn180LastImuMs = 0;
unsigned long turn180StartedMs = 0;
bool ps4L2WasDown = false, ps4R2WasDown = false;
// Jika arah pembacaan gyro Z terbalik terhadap arah putaran robot, ubah menjadi -1.
#define TURN_GYRO_SIGN 1
#define TURN180_MAX_MS 6500UL
bool exploreActive = false;                // mode jelajah otonom
bool autoExplore = false;                  // jalan-jalan sendiri saat bosan (perintah: jalan on)
bool motorDebug = false;                   // cetak PWM tiap pin ke Serial (motordebug on)
int motorDuty[4] = {0, 0, 0, 0};           // PWM terakhir IN1..IN4
bool motorsEnabled = false;                 // mati saat boot; nyalakan dengan "motoron"
int motorMaxPct = 60;                       // batas kecepatan awal 60%
volatile unsigned long motorCmdUntil = 0;   // deadman: berhenti jika perintah tidak diperbarui
String btName = "";
bool btConnected = false;
bool emergencyStopLatched = false; // E-STOP latch untuk motor L298N
char navDir[9] = "", navDist[13] = "", navInfo[21] = "";
unsigned long navUntil = 0;
int gotoIndex = -1;   // lokasi tujuan GNSS, -1 = tidak aktif

enum MenuState { MENU_CLOSED, MENU_LIST, MENU_WIFI, MENU_DIAGNOSTIC, MENU_STATUS, MENU_IDENTITY, MENU_IMU, MENU_GPS, MENU_CLOCK, MENU_CONTROLS, MENU_LEDS };
MenuState menuState = MENU_CLOSED;
int menuSelectedIndex = 0;
int identityPage = 0;
int controlsPage = 0;

#if ENABLE_WIFI
  #include <WiFi.h>
  #include <WiFiUdp.h>
  #include <esp_sntp.h>
  #include <lwip/sockets.h>
  #include <errno.h>
#endif

// Forward declarations: Arduino IDE may generate function prototypes before
// the enum definitions below. Fixed underlying types make these declarations valid.
enum Channel : int;
enum RobotMode : int;
enum Expression : int;
enum EmotionPriority : uint8_t;  // diperlukan sebelum prototype otomatis Arduino IDE

// ---------- DISPLAY ----------
#define SCREEN_WIDTH  128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1
#define OLED_ADDRESS  0x3C
#define OLED_SDA      21
#define OLED_SCL      22
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
bool oledReady = false;

// ---------- INDIKATOR PS4 ----------
// ESP32 DevKit V1 umumnya memakai LED onboard biru pada GPIO2.
// Jika board berbeda, ubah pin ini. Untuk LED eksternal gunakan resistor 220-1k ohm.
#define PS4_LED_PIN 2
#define PS4_LED_ACTIVE HIGH
#define PS4_LED_INACTIVE LOW
bool ps4LedReady = false;
bool ps4IndicatorConnected = false;

void setPs4Indicator(bool connected) {
  ps4IndicatorConnected = connected;
  if (ps4LedReady) digitalWrite(PS4_LED_PIN, connected ? PS4_LED_ACTIVE : PS4_LED_INACTIVE);
}

// ---------- INDIKATOR RGB KONEKSI ----------
// LED RGB 4 kaki: default diasumsikan COMMON CATHODE (kaki common ke GND).
// Jika ternyata COMMON ANODE (common ke 3V3), ubah menjadi 1.
// Setiap jalur R/G/B wajib memakai resistor 220-330 ohm jika LED polos.
#define RGB_LED_R_PIN 18
#define RGB_LED_G_PIN 19
#define RGB_LED_B_PIN 5
#define RGB_COMMON_ANODE 0

bool rgbLedReady = false;
bool rgbLastMotor = false;
bool rgbLastPs4 = false;
bool rgbLastEstop = false;

void rgbWrite(uint8_t pin, bool on) {
  if (!rgbLedReady) return;
#if RGB_COMMON_ANODE
  digitalWrite(pin, on ? LOW : HIGH);
#else
  digitalWrite(pin, on ? HIGH : LOW);
#endif
}

void rgbInit() {
  pinMode(RGB_LED_R_PIN, OUTPUT);
  pinMode(RGB_LED_G_PIN, OUTPUT);
  pinMode(RGB_LED_B_PIN, OUTPUT);
  rgbLedReady = true;
  rgbWrite(RGB_LED_R_PIN, false);
  rgbWrite(RGB_LED_G_PIN, false);
  rgbWrite(RGB_LED_B_PIN, false);
}

// Merah = E-STOP, hijau = PS4, biru = MOTOR ON/OFF.
void rgbUpdate() {
  const bool motorActive = motorsEnabled && !emergencyStopLatched;
  const bool ps4Connected = btConnected;   // LED hijau = PS4 tersambung
  const bool estopActive = emergencyStopLatched;

  if (motorActive != rgbLastMotor) {
    rgbLastMotor = motorActive;
    rgbWrite(RGB_LED_B_PIN, motorActive);
  }
  if (ps4Connected != rgbLastPs4) {
    rgbLastPs4 = ps4Connected;
    rgbWrite(RGB_LED_G_PIN, ps4Connected);
  }
  if (estopActive != rgbLastEstop) {
    rgbLastEstop = estopActive;
    rgbWrite(RGB_LED_R_PIN, estopActive);
  }
}

// ---------- BUZZER: BAHASA ROBOT ----------
// Buzzer PASIF pada GPIO23 ke GND. Tiap "suku kata" adalah nada yang meluncur.
#define BUZZER_PIN 23     // buzzer pasif: (+) ke GPIO23, (-) ke GND
// Buzzer memakai kanal LEDC 8 sendiri (motor di kanal 0-3) agar tidak berebut timer PWM.
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  #define BUZZ_BEGIN()  ledcAttachChannel(BUZZER_PIN, 2000, 8, 8)
  #define BUZZ_TONE(f)  ledcWriteTone(BUZZER_PIN, (f))
#else
  #define BUZZ_BEGIN()  do { ledcSetup(8, 2000, 8); ledcAttachPin(BUZZER_PIN, 8); } while (0)
  #define BUZZ_TONE(f)  ledcWriteTone(8, (f))
#endif
unsigned long beepUntil = 0;
bool buzzerReady = false;
bool buzzerTalking = false;
bool voiceEnabled = true;
uint8_t voicePitch = 100;   // persen, khas tiap chip

enum : uint8_t { V_NORMAL, V_HAPPY, V_SAD, V_ANGRY, V_WOW, V_SLEEPY, V_THINK, V_THANKS, V_ALERT, V_MSG, V_CALL, V_BYE };
// nada dasar, variasi, luncuran (+naik/-turun), lama suku, jeda, jumlah suku
struct VoiceStyle { int base, spread, slide, len, gap, count; };
const VoiceStyle VOICE[] = {
  {1500, 500,  200,  80,  40, 4},  // normal
  {1900, 600,  700,  70,  30, 5},  // senang
  { 900, 150, -350, 220,  90, 3},  // sedih
  { 450, 250, -150,  60,  20, 7},  // marah
  {1200, 100, 1800, 180,  50, 2},  // kaget
  { 600, 100, -200, 300, 180, 2},  // ngantuk
  {1300, 400,    0,  90, 120, 4},  // mikir
  {1700, 200,  400, 130,  60, 3},  // makasih
  {2400,   0, -900, 180,  60, 5},  // darurat
  {2000, 700,  300,  55,  35, 6},  // pesan
  {1800,   0,  600, 120,  50, 4},  // panggilan
  {1600, 100, -500, 150,  60, 3},  // pamit
};
uint8_t voiceMood = V_NORMAL;
int voiceLeft = 0, voiceFrom = 0, voiceTo = 0, voiceLen = 0;
unsigned long voiceStart = 0, voiceNext = 0;
bool voiceInSyllable = false;

void buzzerSpeak(uint8_t mood, int syllables = 0) {
  if (!buzzerReady || !voiceEnabled) return;
  beepUntil = 0;
  voiceMood = mood;
  voiceLeft = syllables > 0 ? constrain(syllables, 2, 16) : VOICE[mood].count;
  voiceInSyllable = false;
  voiceNext = 0;
  buzzerTalking = true;
}

void buzzerBeep(uint16_t frequency = 1000, uint16_t duration = 100) {
  if (!buzzerReady || !voiceEnabled) return;
  buzzerTalking = false;
  BUZZ_TONE(frequency);
  beepUntil = millis() + duration;
}

void buzzerStartTalk() { buzzerSpeak(V_NORMAL, 8); }

void buzzerUpdate() {
  if (beepUntil && (long)(millis() - beepUntil) >= 0) { BUZZ_TONE(0); beepUntil = 0; }
  if (!buzzerTalking) return;
  const unsigned long now = millis();
  const VoiceStyle& v = VOICE[voiceMood];
  if (!voiceInSyllable) {
    if (now < voiceNext) return;
    if (voiceLeft <= 0) { buzzerTalking = false; return; }
    voiceFrom = (v.base + random(-v.spread, v.spread + 1)) * voicePitch / 100;
    voiceTo = constrain(voiceFrom + v.slide, 200, 4000);
    voiceLen = v.len + random(0, v.len / 2 + 1);
    voiceStart = now;
    voiceInSyllable = true;
    voiceLeft--;
  }
  const unsigned long t = now - voiceStart;
  if (t >= (unsigned long)voiceLen) {
    BUZZ_TONE(0);
    voiceInSyllable = false;
    voiceNext = now + v.gap;
    return;
  }
  static unsigned long lastStep = 0;
  if (now - lastStep >= 15) {
    lastStep = now;
    BUZZ_TONE(voiceFrom + (long)(voiceTo - voiceFrom) * (long)t / voiceLen);
  }
}


// ---------- DFRobot TEL0157 GNSS (Quectel L76K, I2C) ----------
#define GNSS_I2C_ADDRESS GNSS_DEVICE_ADDR  // DFRobot library default: 0x20
#define GNSS_UPDATE_MS 1000
#define GNSS_MAX_LOCATIONS 8
#define GNSS_DEFAULT_LOCK_RADIUS_M 30.0f
DFRobot_GNSS_I2C gnss(&Wire, GNSS_I2C_ADDRESS);
bool gnssReady = false;
bool gnssDataValid = false;
bool gnssLockEnabled = false;
bool gnssOutsideAlerted = false;
uint8_t gnssSatellites = 0;
uint8_t gnssConstellationMode = 0;
double gnssLatitude = 0.0, gnssLongitude = 0.0, gnssAltitude = 0.0;
double gnssSpeedKmh = 0.0, gnssCourse = 0.0;
unsigned long gnssLastRead = 0;
float gnssLockRadiusM = GNSS_DEFAULT_LOCK_RADIUS_M;
double gnssLockLat = 0.0, gnssLockLon = 0.0;
String gnssLastEvent = "NORMAL";

struct GpsSavedLocation { String name; double lat; double lon; };
GpsSavedLocation gpsLocations[GNSS_MAX_LOCATIONS];
uint8_t gpsLocationCount = 0;

bool gpsCoordinateValid(double lat, double lon) {
  return isfinite(lat) && isfinite(lon) && fabs(lat) <= 90.0 && fabs(lon) <= 180.0 &&
         (fabs(lat) > 0.000001 || fabs(lon) > 0.000001);
}

void gpsLoadMemory() {
  gpsLocationCount = (uint8_t)constrain((int)robotPrefs.getUChar("gps_count", 0), 0, GNSS_MAX_LOCATIONS);
  for (uint8_t i = 0; i < GNSS_MAX_LOCATIONS; i++) {
    String nk = "gps_n" + String(i), lk = "gps_l" + String(i), ok = "gps_o" + String(i);
    gpsLocations[i].name = robotPrefs.getString(nk.c_str(), "");
    gpsLocations[i].lat = robotPrefs.getDouble(lk.c_str(), 0.0);
    gpsLocations[i].lon = robotPrefs.getDouble(ok.c_str(), 0.0);
    if (i >= gpsLocationCount) gpsLocations[i].name = "";
  }
  gnssLockEnabled = robotPrefs.getBool("gps_lock", false);
  gnssLockLat = robotPrefs.getDouble("gps_locklat", 0.0);
  gnssLockLon = robotPrefs.getDouble("gps_locklon", 0.0);
  gnssLockRadiusM = robotPrefs.getFloat("gps_radius", GNSS_DEFAULT_LOCK_RADIUS_M);
  if (gnssLockRadiusM < 5.0f || gnssLockRadiusM > 1000.0f) gnssLockRadiusM = GNSS_DEFAULT_LOCK_RADIUS_M;
}

void gpsInit() {
  // Wire.begin() sudah dipanggil sebelum fungsi ini; GNSS berbagi bus I2C OLED + MPU6050.
  if (!gnss.begin()) {
    Serial.println("GNSS TEL0157 TIDAK TERDETEKSI pada I2C 0x20; cek switch I2C/kabel.");
    return;
  }
  gnss.enablePower();
  gnss.setGnss(eGPS_BeiDou_GLONASS);
  gnss.setRgbOn();
  gnssReady = true;
  gpsLoadMemory();
  Serial.println("GNSS TEL0157 READY (I2C 0x20, GPS+BeiDou+GLONASS)");
}

void gpsUpdate() {
  if (!gnssReady || millis() - gnssLastRead < GNSS_UPDATE_MS) return;
  gnssLastRead = millis();
  sLonLat_t lat = gnss.getLat();
  sLonLat_t lon = gnss.getLon();
  gnssSatellites = gnss.getNumSatUsed();
  gnssAltitude = gnss.getAlt();
  gnssSpeedKmh = gnss.getSog() * 1.852; // library returns knots
  gnssCourse = gnss.getCog();
  gnssConstellationMode = gnss.getGnssMode();
  gnssLatitude = lat.latitudeDegree;
  gnssLongitude = lon.lonitudeDegree;
  gnssDataValid = gnssSatellites >= 4 && gpsCoordinateValid(gnssLatitude, gnssLongitude);

  if (gnssLockEnabled && gnssDataValid) {
    double dLat = radians(gnssLatitude - gnssLockLat);
    double dLon = radians(gnssLongitude - gnssLockLon);
    double a = sin(dLat/2)*sin(dLat/2) + cos(radians(gnssLockLat))*cos(radians(gnssLatitude))*sin(dLon/2)*sin(dLon/2);
    double distanceM = 6371000.0 * 2.0 * atan2(sqrt(a), sqrt(1.0-a));
    if (distanceM > gnssLockRadiusM) {
      gnssLastEvent = "DI LUAR AREA";
      if (!gnssOutsideAlerted) {
        gnssOutsideAlerted = true;
        buzzerBeep(950, 250);
        Serial.printf("GPS ALERT: DI LUAR AREA (%.1f m, radius %.1f m)\n", distanceM, gnssLockRadiusM);
      }
    } else {
      gnssLastEvent = "DALAM AREA";
      gnssOutsideAlerted = false;
    }
  } else if (!gnssDataValid) {
    gnssLastEvent = "DATA BELUM VALID";
  } else {
    gnssLastEvent = "LOCK NONAKTIF";
  }
}

double gpsDistanceMeters(double lat1, double lon1, double lat2, double lon2) {
  double dLat = radians(lat2-lat1), dLon = radians(lon2-lon1);
  double a = sin(dLat/2)*sin(dLat/2) + cos(radians(lat1))*cos(radians(lat2))*sin(dLon/2)*sin(dLon/2);
  return 6371000.0 * 2.0 * atan2(sqrt(a), sqrt(1.0-a));
}

bool gpsSaveLocation(const String& rawName, Print* reply) {
  String name = rawName; name.trim();
  if (!gnssReady || !gnssDataValid) { reply->println("GPS SAVE GAGAL: koordinat belum valid (perlu >=4 satelit dan koordinat valid)."); return false; }
  if (name.length() == 0) name = "TITIK";
  if (name.length() > 14) name = name.substring(0,14);
  int slot = -1;
  for (uint8_t i=0; i<gpsLocationCount; i++) if (gpsLocations[i].name.equalsIgnoreCase(name)) { slot=i; break; }
  if (slot < 0) { if (gpsLocationCount >= GNSS_MAX_LOCATIONS) { reply->println("MEMORI PENUH: maksimum 8 lokasi."); return false; } slot = gpsLocationCount++; }
  gpsLocations[slot].name = name;
  gpsLocations[slot].lat = gnssLatitude;
  gpsLocations[slot].lon = gnssLongitude;
  String nk="gps_n"+String(slot), lk="gps_l"+String(slot), ok="gps_o"+String(slot);
  robotPrefs.putString(nk.c_str(), name);
  robotPrefs.putDouble(lk.c_str(), gnssLatitude);
  robotPrefs.putDouble(ok.c_str(), gnssLongitude);
  robotPrefs.putUChar("gps_count", gpsLocationCount);
  reply->print("LOKASI TERSIMPAN: "); reply->print(name); reply->print(" | ");
  reply->print(gnssLatitude,6); reply->print(", "); reply->println(gnssLongitude,6);
  return true;
}

void gpsPrintStatus(Print* outp) {
  outp->println("========== GNSS TEL0157 ==========");
  outp->print("Status       : "); outp->println(gnssReady ? (gnssDataValid ? "DATA VALID (indikasi satelit >=4)" : "MENUNGGU DATA VALID") : "TIDAK TERDETEKSI");
  if (gnssReady) {
    outp->print("Latitude     : "); outp->println(gnssLatitude,6);
    outp->print("Longitude    : "); outp->println(gnssLongitude,6);
    outp->print("Satelit dipakai: "); outp->println(gnssSatellites);
    outp->print("Altitude     : "); outp->print(gnssAltitude,2); outp->println(" m");
    outp->print("Speed        : "); outp->print(gnssSpeedKmh,2); outp->println(" km/h");
    outp->print("Course       : "); outp->print(gnssCourse,2); outp->println(" deg");
    outp->print("Constellation: "); outp->println(gnssConstellationMode);
    outp->print("Location Lock: "); outp->println(gnssLockEnabled ? "ON" : "OFF");
    if (gnssLockEnabled) { outp->print("Radius       : "); outp->print(gnssLockRadiusM,1); outp->println(" m"); }
  }
  outp->println("==================================");
}

void gpsPrintLocations(Print* outp) {
  outp->println("===== LOKASI TERSIMPAN =====");
  if (!gpsLocationCount) outp->println("Belum ada lokasi.");
  for (uint8_t i=0; i<gpsLocationCount; i++) {
    outp->print(i+1); outp->print(". "); outp->print(gpsLocations[i].name); outp->print(" : ");
    outp->print(gpsLocations[i].lat,6); outp->print(", "); outp->println(gpsLocations[i].lon,6);
  }
  outp->println("============================");
}

bool gpsSetLock(float radiusM, Print* reply) {
  if (!gnssDataValid) { reply->println("GPS LOCK GAGAL: data lokasi belum valid."); return false; }
  if (radiusM < 5.0f || radiusM > 1000.0f) { reply->println("Radius harus 5 sampai 1000 meter."); return false; }
  gnssLockLat = gnssLatitude; gnssLockLon = gnssLongitude; gnssLockRadiusM = radiusM;
  gnssLockEnabled = true; gnssOutsideAlerted = false;
  robotPrefs.putDouble("gps_locklat", gnssLockLat);
  robotPrefs.putDouble("gps_locklon", gnssLockLon);
  robotPrefs.putFloat("gps_radius", gnssLockRadiusM);
  robotPrefs.putBool("gps_lock", true);
  reply->print("LOCATION LOCK AKTIF. Radius "); reply->print(radiusM,1); reply->println(" meter.");
  return true;
}

void gpsUnlock(Print* reply) {
  gnssLockEnabled = false; gnssOutsideAlerted = false;
  robotPrefs.putBool("gps_lock", false);
  reply->println("LOCATION LOCK DIMATIKAN.");
}

// ---------- ACTUATOR HUMANOID DIHAPUS ----------
// Tidak ada UART SSC/servo pada Narayan Smart Car.
// ---------- IDENTITAS ----------
const char* DEFAULT_ROBOT_NAME = "Jaka";
const char* FIRMWARE        = "NARAYAN SMART CAR v2.4";
const char* PREF_NAMESPACE  = "narayan_h";
const char* DEFAULT_PROFILE = "humanoid"; // dipertahankan agar aplikasi desktop lama tetap kompatibel
const int   URMK_PROTO      = 1;

String robotName = DEFAULT_ROBOT_NAME;
String robotId = "";
String deviceProfile = DEFAULT_PROFILE;
String linkKeyHex = "";
uint8_t linkKey[16];
bool savedAutoIdle = true;

// ---------- JALUR KOMUNIKASI ----------
enum Channel : int { CH_USB, CH_WIFI, CH_PS4 };
const unsigned int LINE_MAX_LEN = 768;
const uint16_t TCP_PORT = 7788;
const uint16_t UDP_PORT = 7789;

Print* out = &Serial;
Channel currentChannel = CH_USB;
String usbBuffer = "";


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

// ---------- MODE ROBOT ----------
// (enum harus dideklarasikan SEBELUM fungsi pertama agar prototipe otomatis Arduino IDE valid)
enum RobotMode : int { MODE_AI, MODE_MANUAL };
RobotMode robotMode = MODE_AI;

// ---------- EKSPRESI ----------
enum Expression : int { NORMAL, THINKING, SORRY, BLINK, SLEEPY, HAPPY, SURPRISED, SLEEP, THANKS, ANGRY };
const char* EXPRESSION_NAMES[] = {"normal", "mikir", "maaf", "kedip", "ngantuk", "senang", "kaget", "tidur", "makasih", "marah"};
const uint8_t EXPRESSION_COUNT = sizeof(EXPRESSION_NAMES) / sizeof(EXPRESSION_NAMES[0]);
Expression currentExpression = NORMAL;

// ---------- PERSONALITY ENGINE v1.0 ----------
// Tanpa sensor sentuh: interaksi fisik hanya bisa diperkirakan dari MPU6050.
// Tombol X pada PS4 berfungsi sebagai simulasi sapaan/sentuhan positif.
bool personalityEnabled = true;
// ---------- KARAKTER ----------
const char* CHARACTER_NAMES[] = {"ceria", "penasaran", "semangat", "kalem"};
uint8_t robotCharacter = 0;
bool spontaneousEnabled = true;
unsigned long nextSpontaneous = 20000;
unsigned long personalityLastActivity = 0;
unsigned long personalityMoodUntil = 0;
unsigned long personalityShakeWindow = 0;
uint8_t personalityShakeCount = 0;
bool personalityShakeWasHigh = false;
const unsigned long PERSONALITY_BORED_MS  = 45000UL;
const unsigned long PERSONALITY_SLEEPY_MS = 90000UL;
const unsigned long PERSONALITY_SLEEP_MS  = 180000UL;
const unsigned long PERSONALITY_SHAKE_WINDOW_MS = 10000UL;
const unsigned long PERSONALITY_ANGRY_MS = 7000UL;

// ---------- EMOTION & PERSONALITY ENGINE v1.8.1 ----------
enum EmotionPriority : uint8_t { EMO_NONE=0, EMO_CONNECTIVITY=1, EMO_DEVICE=2, EMO_INTERACTION=3, EMO_MOTION=4, EMO_SAFETY=5 };
Expression emotionBaseExpression = NORMAL;
Expression emotionEventExpression = NORMAL;
EmotionPriority emotionPriority = EMO_NONE;
unsigned long emotionUntil = 0;
bool emotionOverrideActive = false;
bool emotionGpsFixSeen = false;
#if ENABLE_WIFI
bool emotionWifiStateKnown = false;
bool emotionWifiWasConnected = false;
#endif


bool autoIdle = true;
bool blinking = false;
int gazeX = 0, gazeY = 0;
int thinkFrame = 0;
unsigned long lastBlink = 0, blinkStart = 0, nextBlink = 3000;
unsigned long moodStart = 0, lastGaze = 0, gazeHoldUntil = 0;
unsigned long lastAuth = 0, lastDisplay = 0;

char msgText[22] = "";
unsigned long msgUntil = 0;
void setMsg(const char* s) {
  strncpy(msgText, s, sizeof(msgText) - 1);
  msgText[sizeof(msgText) - 1] = 0;
  msgUntil = millis() + 1800;
}

void emotionPost(Expression e, EmotionPriority priority, unsigned long durationMs, const char* message) {
  const unsigned long now = millis();
  if (emotionOverrideActive && now < emotionUntil && priority < emotionPriority) return;
  if (!emotionOverrideActive || now >= emotionUntil) emotionBaseExpression = currentExpression;
  emotionEventExpression = e;
  emotionPriority = priority;
  emotionUntil = now + durationMs;
  emotionOverrideActive = true;
  currentExpression = e;
  moodStart = now;
  if (message && message[0]) setMsg(message);
}

void emotionUpdate() {
  if (!emotionOverrideActive) return;
  if (millis() < emotionUntil) {
    currentExpression = emotionEventExpression;
    return;
  }
  emotionOverrideActive = false;
  emotionPriority = EMO_NONE;
  currentExpression = emotionBaseExpression;
  moodStart = millis();
}

void emotionGpsUpdate() {
  if (gnssDataValid && !emotionGpsFixSeen) {
    emotionGpsFixSeen = true;
    emotionPost(THINKING, EMO_DEVICE, 3500UL, "GPS MENEMUKAN LOKASI");
  } else if (!gnssDataValid) {
    emotionGpsFixSeen = false;
  }
}

// ---------- JAM WIB + JADWAL NOTIFIKASI + WAKTU SHOLAT ----------
// Jam disinkronkan dari NTP ketika Wi-Fi tersambung. Zona waktu default WIB (UTC+7).
// Waktu sholat dihitung lokal dari koordinat GNSS dengan pendekatan astronomi:
// Fajr -20°, Isha -18°, Asr Syafi'i (faktor bayangan 1), sunset -0.833°.
bool clockNtpStarted = false;
bool clockValid = false;
bool hourlyNotifyEnabled = true;
bool prayerNotifyEnabled = true;
int lastClockDayKey = -1;
int lastHourlyKey = -1;
uint8_t prayerNotifiedMask = 0;
struct PrayerTimes { int fajr, dhuhr, asr, maghrib, isha; bool valid; } todayPrayer = {0,0,0,0,0,false};
unsigned long lastPrayerCalc = 0;

void clockStartNtp() {
#if ENABLE_WIFI
  if (clockNtpStarted) return;
  // Atur zona waktu langsung pada SNTP agar localtime_r selalu WIB (UTC+7).
  configTzTime("WIB-7", "pool.ntp.org", "time.google.com", "time.cloudflare.com");
  clockNtpStarted = true;
  Serial.println("NTP: sinkronisasi dimulai (WIB / UTC+7)");
#endif
}

bool getLocalClock(struct tm &ti) {
  time_t now = time(nullptr);
  if (now < 1700000000) { clockValid = false; return false; }
  localtime_r(&now, &ti);
  clockValid = true;
  return true;
}

int wrapMinutes(double v) {
  int n = (int)lround(v);
  while (n < 0) n += 1440;
  while (n >= 1440) n -= 1440;
  return n;
}

double julianDay(int year, int month, int day) {
  if (month <= 2) { year--; month += 12; }
  int A = year / 100;
  int B = 2 - A + A / 4;
  return floor(365.25 * (year + 4716)) + floor(30.6001 * (month + 1)) + day + B - 1524.5;
}

// Equation of time (menit) dan deklinasi matahari (radian).
void solarPositionTerms(int year, int month, int day, double &eqMinutes, double &declRad) {
  double T = (julianDay(year, month, day) - 2451545.0) / 36525.0;
  double L0 = fmod(280.46646 + T * (36000.76983 + 0.0003032*T), 360.0);
  double M = 357.52911 + T * (35999.05029 - 0.0001537*T);
  double Mr = radians(M);
  double e = 0.016708634 - T * (0.000042037 + 0.0000001267*T);
  double C = sin(Mr)*(1.914602 - T*(0.004817 + 0.000014*T)) + sin(2*Mr)*(0.019993 - 0.000101*T) + sin(3*Mr)*0.000289;
  double omega = 125.04 - 1934.136*T;
  double lambda = radians(L0 + C - 0.00569 - 0.00478*sin(radians(omega)));
  double epsilon0 = 23.0 + (26.0 + (21.448 - T*(46.815 + T*(0.00059 - T*0.001813)))/60.0)/60.0;
  double epsilon = radians(epsilon0 + 0.00256*cos(radians(omega)));
  declRad = asin(sin(epsilon)*sin(lambda));
  double y = tan(epsilon/2.0); y *= y;
  double L0r = radians(L0);
  double eq = y*sin(2*L0r) - 2*e*sin(Mr) + 4*e*y*sin(Mr)*cos(2*L0r) - 0.5*y*y*sin(4*L0r) - 1.25*e*e*sin(2*Mr);
  eqMinutes = 4.0 * degrees(eq);
}

double solarHourAngle(double altitudeDeg, double latRad, double declRad) {
  double alt = radians(altitudeDeg);
  double den = cos(latRad)*cos(declRad);
  if (fabs(den) < 1e-9) return NAN;
  double c = (sin(alt) - sin(latRad)*sin(declRad)) / den;
  if (c < -1.0 || c > 1.0) return NAN;
  return degrees(acos(c));
}

// Mengisi variabel global todayPrayer dan mengembalikan status berhasil.
// Return type dibuat bool agar prototype otomatis Arduino IDE tidak perlu
// mengenali tipe struct khusus sebelum deklarasinya.
bool calculatePrayerTimes(int year, int month, int day, double lat, double lon) {
  todayPrayer.valid = false;
  if (!gpsCoordinateValid(lat, lon)) return false;
  double eq, dec;
  solarPositionTerms(year, month, day, eq, dec);
  double latR = radians(lat);
  const double tz = 7.0; // WIB
  double noon = 720.0 - 4.0*lon + tz*60.0 - eq;
  double fajrH = solarHourAngle(-20.0, latR, dec);
  double riseH = solarHourAngle(-0.833, latR, dec);
  double setH  = riseH;
  double ishaH = solarHourAngle(-18.0, latR, dec);
  double asrAlt = degrees(atan(1.0 / (1.0 + tan(fabs(latR-dec)))));
  double asrH = solarHourAngle(asrAlt, latR, dec);
  if (!isfinite(fajrH) || !isfinite(riseH) || !isfinite(ishaH) || !isfinite(asrH)) return false;
  todayPrayer.fajr = wrapMinutes(noon - 4.0*fajrH);
  todayPrayer.dhuhr = wrapMinutes(noon + 2.0); // zawal buffer 2 menit
  todayPrayer.asr = wrapMinutes(noon + 4.0*asrH);
  todayPrayer.maghrib = wrapMinutes(noon + 4.0*setH);
  todayPrayer.isha = wrapMinutes(noon + 4.0*ishaH);
  todayPrayer.valid = true;
  return true;
}

String formatPrayerMinute(int minute) {
  if (minute < 0 || minute >= 1440) return "--:--";
  char b[6]; snprintf(b, sizeof(b), "%02d:%02d", minute/60, minute%60);
  return String(b);
}

void prayerRefresh(const struct tm &ti) {
  if (!gnssDataValid) { todayPrayer.valid = false; return; }
  if (millis() - lastPrayerCalc < 60000UL && todayPrayer.valid) return;
  lastPrayerCalc = millis();
  calculatePrayerTimes(ti.tm_year+1900, ti.tm_mon+1, ti.tm_mday, gnssLatitude, gnssLongitude);
}

void clockPrayerUpdate() {
  struct tm ti;
  if (!getLocalClock(ti)) return;
  if (ti.tm_yday != lastClockDayKey) {
    lastClockDayKey = ti.tm_yday;
    prayerNotifiedMask = 0;
    lastHourlyKey = -1;
    lastPrayerCalc = 0;
  }
  prayerRefresh(ti);
  int minuteNow = ti.tm_hour*60 + ti.tm_min;
  bool prayerFired = false;
  if (prayerNotifyEnabled && todayPrayer.valid && ti.tm_sec < 8) {
    const int mins[5] = {todayPrayer.fajr,todayPrayer.dhuhr,todayPrayer.asr,todayPrayer.maghrib,todayPrayer.isha};
    const char* names[5] = {"SUBUH", "DZUHUR", "ASHAR", "MAGHRIB", "ISYA"};
    for (int i=0; i<5; i++) {
      uint8_t bit = (uint8_t)(1U<<i);
      if (minuteNow == mins[i] && !(prayerNotifiedMask & bit)) {
        prayerNotifiedMask |= bit;
        prayerFired = true;
        currentExpression = THANKS;
        moodStart = millis();
        setMsg(names[i]);
        buzzerBeep(1100, 180);
        Serial.print("NOTIF WAKTU SHOLAT: "); Serial.println(names[i]);
      }
    }
  }
  // Pengingat jam pilihan: 09:00, 12:00, 15:00, 18:00, 21:00.
  const uint8_t notifyHours[] = {9,12,15,18,21};
  if (hourlyNotifyEnabled && ti.tm_min == 0 && ti.tm_sec < 8 && !prayerFired) {
    int key = (ti.tm_yday*24) + ti.tm_hour;
    bool selected = false;
    for (uint8_t i=0; i<sizeof(notifyHours); i++) if (ti.tm_hour == notifyHours[i]) selected = true;
    if (selected && key != lastHourlyKey) {
      lastHourlyKey = key;
      char msg[22]; snprintf(msg, sizeof(msg), "SEKARANG %02d:00 WIB", ti.tm_hour);
      setMsg(msg);
      buzzerBeep(1500, 100);
      Serial.print("NOTIF JAM: "); Serial.println(msg);
    }
  }
}

String clockText() {
  struct tm ti;
  if (!getLocalClock(ti)) return "BELUM SYNC";
  char b[16]; snprintf(b, sizeof(b), "%02d:%02d:%02d", ti.tm_hour, ti.tm_min, ti.tm_sec);
  return String(b);
}


// ---------- MODE ROBOT ----------
const char* modeName() { return robotMode == MODE_AI ? "AI" : "MANUAL"; }

// ---------- STATUS AKTUATOR ----------
// Tidak ada servo, SSC, UART2, maupun gesture aktuator di Smart Car.
bool imuCalibrating = false;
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
  const char* h = "0123456789abcdef";
  String s = "";
  for (size_t i = 0; i < len; i++) { s += h[data[i] >> 4]; s += h[data[i] & 0x0F]; }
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
    int hi = hexVal(hex[i * 2]), lo = hexVal(hex[i * 2 + 1]);
    if (hi < 0 || lo < 0) return false;
    outBuf[i] = (uint8_t)((hi << 4) | lo);
  }
  return true;
}

bool isHexString(const String& s) {
  if (s.length() == 0) return false;
  for (unsigned int i = 0; i < s.length(); i++) if (hexVal(s[i]) < 0) return false;
  return true;
}

bool hmacSha256(const uint8_t* key, size_t keyLen, const uint8_t* msg, size_t msgLen, uint8_t result[32]) {
  const mbedtls_md_info_t* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if (info == NULL) return false;
  return mbedtls_md_hmac(info, key, keyLen, msg, msgLen, result) == 0;
}

const char* channelName(int ch) { return ch == CH_USB ? "usb" : (ch == CH_PS4 ? "ps4" : "wifi"); }

// ---------- GESTURE SERVO REMOVED ----------
bool gestureBusy() { return false; }
void stopGesture() {}
int findGesture(const String&) { return -1; }
void startGesture(int) {}
void updateGesture() {}

// ==========================================
// IMU MPU6050 + KALIBRASI GYRO
// Range: accel +-8g (4096 LSB/g), gyro +-500 dps (65.5 LSB/dps)
// ==========================================
#define MPU_ADDR 0x68
const float IMU_GYRO_SCALE = 65.5;
const float IMU_ACC_SCALE  = 4096.0;
const int   IMU_CAL_SAMPLES = 1000;
const unsigned long IMU_CAL_SETTLE_MS  = 2000;    // jeda agar robot benar-benar diam
const unsigned long IMU_CAL_TIMEOUT_MS = 20000;   // batal bila sensor tidak merespons

bool imuReady = false;
float gyroOffX = 0, gyroOffY = 0, gyroOffZ = 0;   // deg/s (disimpan di NVS)

int imuCalCount = 0;
long imuCalSumX = 0, imuCalSumY = 0, imuCalSumZ = 0;
unsigned long imuCalStart = 0, imuCalLast = 0;

float imuPitch = 0.0f, imuRoll = 0.0f;
float imuGx = 0.0f, imuGy = 0.0f, imuGz = 0.0f;
float imuMotionMagnitude = 0.0f;
float imuAccelMagnitude = 1.0f;
const char* imuOrientationText = "TEGAK";
const char* imuActivityText = "DIAM";
unsigned long imuLastUpdate = 0, imuLastEvent = 0;
unsigned long imuFreeFallStart = 0, imuFallArmedUntil = 0;
bool imuFreeFallDetected = false;
const float IMU_TILT_TRIGGER_DEG = 25.0f;
const float IMU_SHAKE_TRIGGER_DPS = 180.0f;
const float IMU_IMPACT_TRIGGER_G = 2.50f;       // ambang awal, perlu diuji pada rangka robot
const float IMU_FREEFALL_TRIGGER_G = 0.35f;     // indikasi jatuh bebas, bukan diagnosis pasti
const unsigned long IMU_FREEFALL_MIN_MS = 120;
const unsigned long IMU_FALL_WINDOW_MS = 1800;
const unsigned long IMU_EVENT_COOLDOWN_MS = 2200;
const char* imuEventText = "NORMAL";

bool imuWrite(byte reg, byte val) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

// Burst 14 byte dari 0x3B: r[0..2]=accel XYZ, r[3]=suhu, r[4..6]=gyro XYZ
bool imuReadRaw(int16_t r[7]) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)MPU_ADDR, (uint8_t)14) != 14) return false;
  for (int i = 0; i < 7; i++) {
    uint8_t hi = Wire.read();
    uint8_t lo = Wire.read();
    r[i] = (int16_t)((hi << 8) | lo);
  }
  return true;
}

void imuBegin() {
  imuReady = imuWrite(0x6B, 0x00);   // bangunkan dari sleep
  if (!imuReady) return;
  imuWrite(0x1C, 0x10);              // accel +-8g
  imuWrite(0x1B, 0x08);              // gyro  +-500 dps
  delay(100);
}

void imuLoadOffsets() {
  gyroOffX = robotPrefs.getFloat("gyro_ox", 0);
  gyroOffY = robotPrefs.getFloat("gyro_oy", 0);
  gyroOffZ = robotPrefs.getFloat("gyro_oz", 0);
}

void imuSaveOffsets() {
  robotPrefs.putFloat("gyro_ox", gyroOffX);
  robotPrefs.putFloat("gyro_oy", gyroOffY);
  robotPrefs.putFloat("gyro_oz", gyroOffZ);
}

void imuStartCal() {
  stopGesture();
  imuCalibrating = true;
  imuCalCount = 0;
  imuCalSumX = imuCalSumY = imuCalSumZ = 0;
  imuCalStart = millis();
  imuCalLast = 0;
  Serial.println();
  Serial.println("KALIBRASI GYRO - JANGAN GERAKKAN ROBOT! (+-5 detik)");
}

// Dipanggil dari loop(); mengambil sampel tanpa menahan program lain.
void imuUpdateCal() {
  if (!imuCalibrating) return;
  unsigned long now = millis();

  if (now - imuCalStart > IMU_CAL_TIMEOUT_MS) {
    imuCalibrating = false;
    Serial.println("KALIBRASI GAGAL: sensor tidak merespons (offset lama dipertahankan)");
    return;
  }
  if (now - imuCalStart < IMU_CAL_SETTLE_MS) return;
  if (now - imuCalLast < 3) return;
  imuCalLast = now;

  int16_t r[7];
  if (!imuReadRaw(r)) return;        // sampel gagal tidak ikut dihitung
  imuCalSumX += r[4]; imuCalSumY += r[5]; imuCalSumZ += r[6];
  imuCalCount++;

  if (imuCalCount >= IMU_CAL_SAMPLES) {
    gyroOffX = (float)imuCalSumX / IMU_CAL_SAMPLES / IMU_GYRO_SCALE;
    gyroOffY = (float)imuCalSumY / IMU_CAL_SAMPLES / IMU_GYRO_SCALE;
    gyroOffZ = (float)imuCalSumZ / IMU_CAL_SAMPLES / IMU_GYRO_SCALE;
    imuSaveOffsets();
    imuCalibrating = false;
    Serial.println("KALIBRASI SELESAI (tersimpan di NVS)");
    Serial.print("Offset X: "); Serial.println(gyroOffX, 3);
    Serial.print("Offset Y: "); Serial.println(gyroOffY, 3);
    Serial.print("Offset Z: "); Serial.println(gyroOffZ, 3);
  }
}

void printImu() {
  if (!imuReady) { out->println("IMU: TIDAK TERDETEKSI (cek SDA21/SCL22, VCC 3.3V, alamat 0x68)"); return; }
  int16_t r[7];
  if (!imuReadRaw(r)) { out->println("IMU: GAGAL BACA"); return; }

  float ax = r[0] / IMU_ACC_SCALE, ay = r[1] / IMU_ACC_SCALE, az = r[2] / IMU_ACC_SCALE;
  float gx = r[4] / IMU_GYRO_SCALE - gyroOffX;
  float gy = r[5] / IMU_GYRO_SCALE - gyroOffY;
  float gz = r[6] / IMU_GYRO_SCALE - gyroOffZ;
  float pitch = atan2(ax, sqrt(ay * ay + az * az)) * 180.0 / PI;
  float roll  = atan2(ay, az) * 180.0 / PI;

  out->println("===== IMU =====");
  out->print("ACC  (g)  : "); out->print(ax, 3); out->print(" | "); out->print(ay, 3); out->print(" | "); out->println(az, 3);
  out->print("GYRO (dps): "); out->print(gx, 2); out->print(" | "); out->print(gy, 2); out->print(" | "); out->println(gz, 2);
  out->print("PITCH     : "); out->println(pitch, 2);
  out->print("ROLL      : "); out->println(roll, 2);
  out->println("===============");
}

void printImuStatus() {
  if (!imuReady) { out->println("IMU STATUS: MPU6050 TIDAK TERDETEKSI"); return; }
  if (imuLastUpdate == 0) { out->println("IMU STATUS: menunggu sampel pertama"); return; }
  out->println("===== IMU INTELLIGENCE v1.8 =====");
  out->print("ORIENTASI : "); out->println(imuOrientationText);
  out->print("AKTIVITAS : "); out->println(imuActivityText);
  out->print("PITCH     : "); out->print(imuPitch, 1); out->println(" deg");
  out->print("ROLL      : "); out->print(imuRoll, 1); out->println(" deg");
  out->print("ACC MAG   : "); out->print(imuAccelMagnitude, 2); out->println(" g");
  out->print("GYRO MAG  : "); out->print(imuMotionMagnitude, 1); out->println(" dps");
  out->print("EVENT     : "); out->println(imuEventText);
  out->print("UPDATE    : "); out->print((millis() - imuLastUpdate) / 1000UL); out->println(" detik lalu");
  out->println("=================================");
}

void imuUpdateMotion() {
  if (!imuReady || imuCalibrating || millis() - imuLastUpdate < 40) return;
  imuLastUpdate = millis();
  int16_t r[7];
  if (!imuReadRaw(r)) return;

  float ax = r[0] / IMU_ACC_SCALE;
  float ay = r[1] / IMU_ACC_SCALE;
  float az = r[2] / IMU_ACC_SCALE;
  imuGx = r[4] / IMU_GYRO_SCALE - gyroOffX;
  imuGy = r[5] / IMU_GYRO_SCALE - gyroOffY;
  imuGz = r[6] / IMU_GYRO_SCALE - gyroOffZ;
  imuPitch = atan2(ax, sqrt(ay * ay + az * az)) * 180.0f / PI;
  imuRoll = atan2(ay, az) * 180.0f / PI;
  imuMotionMagnitude = sqrt(imuGx * imuGx + imuGy * imuGy + imuGz * imuGz);
  imuAccelMagnitude = sqrt(ax * ax + ay * ay + az * az);

  // Klasifikasi orientasi relatif terhadap pemasangan MPU6050.
  // Arah fisik DEPAN/BELAKANG/KIRI/KANAN perlu diverifikasi saat uji rangka.
  const bool tiltedFrontBack = fabs(imuPitch) >= 12.0f;
  const bool tiltedLeftRight = fabs(imuRoll) >= 12.0f;
  if (!tiltedFrontBack && !tiltedLeftRight) {
    imuOrientationText = "TEGAK";
  } else if (tiltedFrontBack && tiltedLeftRight) {
    // Arah tanda bergantung posisi pemasangan MPU6050; verifikasi saat uji fisik.
    const char* fb = (imuPitch >= 0) ? "DEPAN" : "BELAKANG";
    const char* lr = (imuRoll >= 0) ? "KANAN" : "KIRI";
    static char combinedOrientation[24];
    snprintf(combinedOrientation, sizeof(combinedOrientation), "%s-%s", fb, lr);
    imuOrientationText = combinedOrientation;
  } else if (tiltedFrontBack) {
    imuOrientationText = (imuPitch >= 0) ? "DEPAN" : "BELAKANG";
  } else {
    imuOrientationText = (imuRoll >= 0) ? "KANAN" : "KIRI";
  }

  // Aktivitas berbasis besar kecepatan sudut.
  if (imuMotionMagnitude >= IMU_SHAKE_TRIGGER_DPS) imuActivityText = "DIGUNCANG";
  else if (imuMotionMagnitude >= 45.0f || fabs(imuPitch) >= 12.0f || fabs(imuRoll) >= 12.0f)
    imuActivityText = "BERGERAK";
  else imuActivityText = "DIAM";

  const unsigned long now = millis();

  // Deteksi jatuh hanya sebagai indikasi: akselerasi rendah harus diikuti benturan.
  // Sensor tetap dipakai untuk kecerdasan orientasi dan ekspresi wajah.
  if (imuAccelMagnitude < IMU_FREEFALL_TRIGGER_G) {
    if (imuFreeFallStart == 0) imuFreeFallStart = now;
    if (!imuFreeFallDetected && now - imuFreeFallStart >= IMU_FREEFALL_MIN_MS) {
      imuFreeFallDetected = true;
      imuFallArmedUntil = now + IMU_FALL_WINDOW_MS;
    }
  } else {
    imuFreeFallStart = 0;
  }
  if (imuFreeFallDetected && now > imuFallArmedUntil) imuFreeFallDetected = false;

  if (now - imuLastEvent < IMU_EVENT_COOLDOWN_MS) return;

  if (imuFreeFallDetected && imuAccelMagnitude >= IMU_IMPACT_TRIGGER_G) {
    imuLastEvent = now;
    imuEventText = "INDIKASI JATUH";
    imuFreeFallDetected = false;
    imuFreeFallStart = 0;
    setExpression(SURPRISED, false);
    setMsg("INDIKASI ROBOT JATUH!");
    buzzerBeep(520, 260);
  } else if (imuAccelMagnitude >= IMU_IMPACT_TRIGGER_G) {
    imuLastEvent = now;
    imuEventText = "BENTURAN";
    setExpression(SURPRISED, false);
    setMsg("BENTURAN TERDETEKSI");
    buzzerBeep(900, 150);
  } else if (fabs(imuPitch) >= IMU_TILT_TRIGGER_DEG || fabs(imuRoll) >= IMU_TILT_TRIGGER_DEG) {
    imuLastEvent = now;
    imuEventText = "MIRING";
    setExpression(SURPRISED, false);
    setMsg("ROBOT MIRING!");
    buzzerBeep(1450, 160);
  } else if (imuMotionMagnitude >= IMU_SHAKE_TRIGGER_DPS) {
    imuLastEvent = now;
    imuEventText = "DIGUNCANG";
    setExpression(SURPRISED, false);
    setMsg("ADA GERAKAN!");
    buzzerBeep(1900, 100);
  } else if (fabs(imuPitch) < 12.0f && fabs(imuRoll) < 12.0f &&
             imuMotionMagnitude < 45.0f && imuAccelMagnitude > 0.80f && imuAccelMagnitude < 1.20f) {
    imuEventText = "NORMAL";
  }
}

// ==========================================
// EKSPRESI
// ==========================================
void setExpression(int expressionValue, bool trusted) {
  Expression e = (Expression)expressionValue;
  currentExpression = e;
  moodStart = millis();
  if (trusted) {
    personalityLastActivity = millis();
    personalityMoodUntil = 0;
  }
  // Personality hanya mengubah ekspresi OLED dan buzzer.
}

void setMode(int modeValue) {
  RobotMode m = (RobotMode)modeValue;
  stopGesture();
  robotMode = m;
  personalityLastActivity = millis();
  personalityMoodUntil = 0;
  if (m == MODE_AI) { currentExpression = HAPPY; setMsg("AI MODE"); }
  else { currentExpression = THINKING; setMsg("MANUAL MODE"); }
  moodStart = millis();
}

// ==========================================
// IDENTITAS & NVS
// ==========================================
void buildRobotId() {
  uint64_t chipId = ESP.getEfuseMac();
  char b[20];
  snprintf(b, sizeof(b), "NR-%04X%08X", (uint16_t)(chipId >> 32), (uint32_t)chipId);
  robotId = String(b);
}

void generateLinkKey() {
  for (int i = 0; i < 16; i++) linkKey[i] = (uint8_t)(esp_random() & 0xFF);
  linkKeyHex = bytesToHex(linkKey, 16);
  robotPrefs.putString("link_key", linkKeyHex);
}

void loadLinkKey() {
  linkKeyHex = robotPrefs.getString("link_key", "");
  if (!hexToBytes(linkKeyHex, linkKey, 16)) generateLinkKey();
}

void loadRobotIdentity() {
  robotPrefs.begin(PREF_NAMESPACE, false);

  robotName = robotPrefs.getString("robot_name", DEFAULT_ROBOT_NAME);
  robotName.trim();
  if (robotName.length() == 0) { robotName = DEFAULT_ROBOT_NAME; robotPrefs.putString("robot_name", robotName); }

  buildRobotId();
  if (robotPrefs.getString("device_id", "") != robotId) robotPrefs.putString("device_id", robotId);

  deviceProfile = robotPrefs.getString("profile", DEFAULT_PROFILE);
  if (deviceProfile.length() == 0) { deviceProfile = DEFAULT_PROFILE; robotPrefs.putString("profile", deviceProfile); }

  savedAutoIdle = robotPrefs.getBool("auto_idle", true);
  autoIdle = savedAutoIdle;


  loadLinkKey();

#if ENABLE_WIFI
  wifiSsid = robotPrefs.getString("wifi_ssid", "");
  wifiPass = robotPrefs.getString("wifi_pass", "");
  wifiConfigured = wifiSsid.length() > 0;
#endif
}

bool saveRobotName(String n) {
  n.trim();
  if (n.length() == 0 || n.length() > 16) return false;
  for (unsigned int i = 0; i < n.length(); i++) if ((uint8_t)n[i] < 32 || (uint8_t)n[i] > 126) return false;
  if (robotPrefs.putString("robot_name", n) == 0) return false;
  robotName = n;
  return true;
}

bool saveDeviceProfile(String p) {
  p.trim(); p.toLowerCase();
  if (p.length() == 0 || p.length() > 16) return false;
  for (unsigned int i = 0; i < p.length(); i++) {
    char c = p[i];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
  }
  if (robotPrefs.putString("profile", p) == 0) return false;
  deviceProfile = p;
  return true;
}

bool saveAutoIdleSetting(bool en) {
  if (robotPrefs.putBool("auto_idle", en) == 0) return false;
  savedAutoIdle = en;
  autoIdle = en;
  if (en) { currentExpression = NORMAL; gazeX = gazeY = 0; moodStart = millis(); }
  return true;
}

void printRobotIdentity() {
  out->println();
  out->println("===== DEVICE IDENTITY =====");
  out->print("ROBOT NAME : "); out->println(robotName);
  out->print("ROBOT ID   : "); out->println(robotId);
  out->println("CONTROLLER : Bluepad32 / PS4");
  out->print("FIRMWARE   : "); out->println(FIRMWARE);
  out->print("PROFILE    : "); out->println(deviceProfile);
  out->println("===========================");
}

void printMemoryStatus() {
  out->println();
  out->println("===== PERMANENT LOCAL MEMORY =====");
  out->print("NVS NAMESPACE : "); out->println(PREF_NAMESPACE);
  out->print("AUTO IDLE CFG : "); out->println(savedAutoIdle ? "ON" : "OFF");
  out->println("ACTUATOR       : L298N DC MOTOR");
  out->print("GYRO OFFSET   : "); out->print(gyroOffX, 3); out->print(" / "); out->print(gyroOffY, 3);
  out->print(" / "); out->println(gyroOffZ, 3);
  out->println("LINK KEY      : TERSIMPAN (lihat: pairkey, hanya USB)");
  out->println("==================================");
}

void printStatus() {
  out->println();
  out->println("===== STATUS =====");
  out->print("MODE       : "); out->println(modeName());
  out->print("EXPRESSION : "); out->println(EXPRESSION_NAMES[currentExpression]);
  out->print("MOTOR      : "); out->println(motorsEnabled ? "ENABLED" : "DISABLED");
  out->print("PS4        : "); out->println(btConnected ? "CONNECTED" : "WAITING");
  out->print("IMU        : "); out->print(imuReady ? "OK" : "TIDAK ADA");
  out->print(" (gyro offset "); out->print(gyroOffX, 2); out->print(" / "); out->print(gyroOffY, 2);
  out->print(" / "); out->print(gyroOffZ, 2); out->println(")");
  out->println("==================");
}


// ==========================================
// SYSTEM HEALTH MONITOR v1.7.0 (dipertahankan pada v1.8.0)
// Hanya membaca status; tidak mengubah mode atau menggerakkan servo.
// ==========================================
void printHealth() {
  const unsigned long now = millis();
  out->println();
  out->println("========== NARAYAN SYSTEM HEALTH ==========");
  out->print("Firmware       : "); out->println(FIRMWARE);
  out->print("Uptime         : "); out->print(now / 1000UL); out->println(" detik");
  out->print("Free heap      : "); out->print(ESP.getFreeHeap()); out->println(" byte");
  out->print("E-STOP         : "); out->println(emergencyStopLatched ? "AKTIF (LATCHED)" : "NORMAL");
  out->print("Motor output   : "); out->println(motorsEnabled ? "ENABLED" : "DISABLED");

  out->print("OLED           : "); out->println(oledReady ? "READY" : "TIDAK TERDETEKSI");
  out->print("MPU6050        : ");
  if (!imuReady) out->println("TIDAK TERDETEKSI");
  else if (imuCalibrating) out->println("KALIBRASI");
  else if (imuLastUpdate == 0) out->println("READY / MENUNGGU PEMBACAAN");
  else {
    out->print("AKTIF, data "); out->print((now - imuLastUpdate) / 1000UL); out->println(" detik lalu");
  }

  out->print("GNSS TEL0157   : ");
  if (!gnssReady) out->println("TIDAK TERDETEKSI");
  else if (!gnssDataValid) {
    out->print("READY, BELUM FIX ("); out->print(gnssSatellites); out->println(" satelit)");
  } else {
    out->print("FIX VALID, "); out->print(gnssSatellites);
    out->print(" satelit, data "); out->print((now - gnssLastRead) / 1000UL);
    out->println(" detik lalu");
  }

  out->print("NTP / JAM WIB  : "); out->println(clockValid ? "VALID" : "BELUM SINKRON");
#if ENABLE_WIFI
  out->print("WiFi           : ");
  if (!wifiConfigured) out->println("BELUM DIKONFIGURASI");
  else if (WiFi.status() == WL_CONNECTED) {
    out->print("CONNECTED, RSSI "); out->print(WiFi.RSSI());
    out->print(" dBm, IP "); out->println(WiFi.localIP());
  } else out->println("DISCONNECTED");
#else
  out->println("WiFi           : NONAKTIF DI FIRMWARE");
#endif

  out->print("PS4 Bluetooth  : "); out->println(btConnected ? "TERHUBUNG" : "MENUNGGU");

  out->print("Motor L298N    : "); out->println(motorsEnabled ? "ENABLED" : "DISABLED");
  out->print("PS4            : "); out->println(btConnected ? "CONNECTED" : "DISCONNECTED");
  out->println("==========================================");
}

// ==========================================
// PROTOKOL @URMK
// ==========================================
#if ENABLE_WIFI
bool wifiIsConnected() { return WiFi.status() == WL_CONNECTED; }
String liveSsid() { return WiFi.SSID(); }
String liveIp()   { return WiFi.localIP().toString(); }
int    liveRssi() { return WiFi.RSSI(); }
const char* wifiStateText() {
  if (!wifiConfigured) return "NOT SET";
  return wifiIsConnected() ? "CONNECTED" : "DISCONNECTED";
}
bool tcpClientAlive() {
  int fd = tcpClient.fd();
  if (fd < 0) return false;
  uint8_t b;
  int r = recv(fd, &b, 1, MSG_PEEK | MSG_DONTWAIT);
  if (r > 0) return true;
  if (r == 0) return false;
  return (errno == EWOULDBLOCK || errno == EAGAIN);
}
bool urmkAppConnected() { return serversStarted && wifiIsConnected() && tcpClientAlive(); }
#else
bool wifiIsConnected() { return false; }
String liveSsid() { return "-"; }
String liveIp()   { return "-"; }
int    liveRssi() { return 0; }
const char* wifiStateText() { return "DISABLED"; }
bool urmkAppConnected() { return false; }
#endif

String buildInfoJson() {
  String j = "{\"ok\":true,\"proto\":";
  j += String(URMK_PROTO);
  j += ",\"device\":\"narayan-smart-car-esp32\",\"robot_id\":\"";
  j += robotId;
  j += "\",\"name\":\"" + jsonEscape(robotName);
  j += "\",\"fw\":\"" + String(FIRMWARE);
  j += "\",\"profile\":\"" + jsonEscape(deviceProfile);
  j += "\",\"auto_idle\":" + String(savedAutoIdle ? "true" : "false");
  j += ",\"expression\":\"" + String(EXPRESSION_NAMES[currentExpression]);
  j += "\",\"robot_mode\":\"" + String(modeName());
  j += "\",\"uptime_s\":" + String((unsigned long)(millis() / 1000UL));
  j += ",\"heap\":" + String((unsigned long)ESP.getFreeHeap());
  j += ",\"channel\":\"" + String(channelName(currentChannel));
  j += "\",\"controller\":{\"type\":\"Bluepad32-PS4\",\"connected\":" + String(btConnected ? "true" : "false") + "}";
  j += ",\"servo\":{\"ch\":0,\"pos\":0,\"min\":0,\"max\":0,\"enabled\":false,\"ssc\":\"REMOVED\",\"baud\":0}"; // legacy schema only
  j += ",\"drive\":{\"type\":\"L298N\",\"enabled\":" + String(motorsEnabled ? "true" : "false") + ",\"speed_limit\":" + String(motorMaxPct) + "}";
#if ENABLE_WIFI
  j += ",\"wifi\":{\"enabled\":true,\"configured\":" + String(wifiConfigured ? "true" : "false");
  j += ",\"connected\":" + String(wifiIsConnected() ? "true" : "false");
  if (wifiIsConnected()) {
    j += ",\"ip\":\"" + WiFi.localIP().toString();
    j += "\",\"rssi\":" + String(WiFi.RSSI());
    j += ",\"tcp_port\":" + String(TCP_PORT);
  }
  j += "}";
#else
  j += ",\"wifi\":{\"enabled\":false}";
#endif
  j += "}";
  return j;
}

void sendUrmk(const String& json) { out->print("@URMK "); out->println(json); }

void urmkError(const char* code) {
  String j = "{\"ok\":false,\"err\":\"";
  j += code;
  j += "\"}";
  sendUrmk(j);
}

// urmk.auth <nonce_hex> -> HMAC-SHA256(link_key, "URMK1|<robot_id>|<nonce_hex>")
void urmkAuth(String nonce) {
  nonce.trim(); nonce.toLowerCase();
  if (nonce.length() < 16 || nonce.length() > 64 || !isHexString(nonce)) { urmkError("bad_nonce"); return; }
  if (millis() - lastAuth < 150) { urmkError("too_fast"); return; }
  lastAuth = millis();

  String msg = "URMK1|" + robotId + "|" + nonce;
  uint8_t digest[32];
  if (!hmacSha256(linkKey, 16, (const uint8_t*)msg.c_str(), msg.length(), digest)) { urmkError("crypto_fail"); return; }

  String j = "{\"ok\":true,\"robot_id\":\"" + robotId + "\",\"nonce\":\"" + nonce;
  j += "\",\"proof\":\"" + bytesToHex(digest, 32) + "\"}";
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
  const bool connectedNow = (WiFi.status() == WL_CONNECTED);
  if (!emotionWifiStateKnown) {
    emotionWifiWasConnected = connectedNow;
    emotionWifiStateKnown = true;
  } else if (connectedNow != emotionWifiWasConnected) {
    emotionWifiWasConnected = connectedNow;
    if (connectedNow) emotionPost(HAPPY, EMO_CONNECTIVITY, 3000UL, "WIFI TERHUBUNG");
    else emotionPost(SORRY, EMO_CONNECTIVITY, 4000UL, "WIFI TERPUTUS");
  }
  if (WiFi.status() != WL_CONNECTED && tcpClient.fd() >= 0) { tcpClient.stop(); tcpBuffer = ""; }
  if (!wifiConfigured) return;
  if (WiFi.status() == WL_CONNECTED) {
    if (!clockNtpStarted) clockStartNtp();
    if (!serversStarted) startNetworkServers();
  } else if (millis() - lastWifiTry > 15000UL) {
    WiFi.disconnect();
    startWifiConnect();
  }
}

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
  if (wifiConfigured) { out->print("SSID       : "); out->println(wifiSsid); }
  out->print("STATUS     : "); out->println(wifiIsConnected() ? "CONNECTED" : "NOT CONNECTED");
  if (wifiIsConnected()) {
    out->print("IP         : "); out->println(WiFi.localIP());
    out->print("RSSI       : "); out->println(WiFi.RSSI());
    out->print("TCP / UDP  : "); out->print(TCP_PORT); out->print(" / "); out->println(UDP_PORT);
  }
  out->print("APP URMK   : "); out->println(urmkAppConnected() ? "CONNECTED" : "DISCONNECTED");
  out->println("================");
}

// setwifi <ssid>|<password>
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
  wifiSsid = ssid; wifiPass = pass; wifiConfigured = true;
  startWifiConnect();
  return true;
}

void clearWifiCredentials() {
  robotPrefs.remove("wifi_ssid");
  robotPrefs.remove("wifi_pass");
  wifiSsid = ""; wifiPass = ""; wifiConfigured = false;
  tcpClient.stop(); tcpBuffer = "";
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
    currentChannel = CH_WIFI;
    String j = buildInfoJson();
    udp.beginPacket(udp.remoteIP(), udp.remotePort());
    udp.print("@URMK ");
    udp.print(j);
    udp.endPacket();
  }
}

void acceptTcp() {
  WiFiClient nc = tcpServer.available();
  if (!nc) return;
  if (tcpClientAlive()) { nc.stop(); return; }     // satu aplikasi pada satu waktu
  tcpClient = nc;
  tcpBuffer = "";
  tcpClient.setNoDelay(true);
  enableTcpKeepAlive(tcpClient);
}
#endif

// ==========================================
// TAMPILAN WAJAH
// ==========================================
void showBootAnimation() {
  if (!oledReady) return;
  motorsStop();
  motorsEnabled = false;
  const unsigned long started = millis();
  const unsigned long duration = 3900UL;
  unsigned long lastFrame = 0;

  while (millis() - started < duration) {
    const unsigned long now = millis();
    const unsigned long elapsed = now - started;
    if (now - lastFrame >= 55UL) {
      lastFrame = now;
      display.clearDisplay();
      display.setTextColor(SSD1306_WHITE);

      if (elapsed < 950UL) {
        // Tahap 1: logo dan garis pemindaian.
        display.setTextSize(2);
        display.setCursor(12, 7); display.print("NARAYAN");
        display.setTextSize(1);
        display.setCursor(25, 30); display.print("SMART CAR SYSTEM");
        display.drawLine(8, 43, 119, 43, SSD1306_WHITE);
        int scanX = 8 + (int)((elapsed / 12UL) % 112UL);
        display.drawLine(scanX, 39, scanX, 48, SSD1306_WHITE);
        display.drawRect(8, 53, 112, 7, SSD1306_WHITE);
        int progress = (int)(elapsed * 112UL / 950UL);
        display.fillRect(9, 54, constrain(progress, 0, 110), 5, SSD1306_WHITE);
      } else if (elapsed < 1900UL) {
        // Tahap 2: mata robot terbuka seperti sedang bangun.
        int h = constrain((int)((elapsed - 950UL) / 32UL), 2, 25);
        int y = 22 + (25 - h) / 2;
        display.drawRoundRect(13, y, 43, h, 8, SSD1306_WHITE);
        display.drawRoundRect(72, y, 43, h, 8, SSD1306_WHITE);
        if (h > 12) {
          display.fillCircle(34, 34, 5, SSD1306_WHITE);
          display.fillCircle(93, 34, 5, SSD1306_WHITE);
          display.drawPixel(34, 34, SSD1306_BLACK);
          display.drawPixel(93, 34, SSD1306_BLACK);
        }
        display.setCursor(30, 54); display.print("AWAKENING...");
      } else if (elapsed < 3300UL) {
        // Tahap 3: pemeriksaan komponen yang benar-benar terdeteksi.
        display.setCursor(0, 0); display.print("SYSTEM INITIALIZATION");
        display.drawLine(0, 9, 127, 9, SSD1306_WHITE);
        display.setCursor(0, 13); display.print("OLED DISPLAY");
        display.setCursor(91, 13); display.print(oledReady ? "OK" : "ERR");
        display.setCursor(0, 23); display.print("MPU6050");
        display.setCursor(91, 23); display.print(imuReady ? "READY" : "MISS");
        display.setCursor(0, 33); display.print("GNSS");
        display.setCursor(91, 33); display.print(gnssReady ? "READY" : "WAIT");
        display.setCursor(0, 43); display.print("WI-FI");
        display.setCursor(91, 43); display.print(wifiIsConnected() ? "ONLINE" : "OFF");
        display.setCursor(0, 53); display.print("PS4");
        display.setCursor(91, 53); display.print(btConnected ? "READY" : "WAIT");
      } else {
        // Tahap 4: identitas online.
        display.setTextSize(2);
        display.setCursor(20, 7); display.print("NARAYAN");
        display.setTextSize(1);
        display.drawRoundRect(17, 31, 94, 20, 9, SSD1306_WHITE);
        display.setCursor(43, 37); display.print("ONLINE");
        display.setCursor(43, 55); display.print("FW V2.4");
      }
      display.display();
    }

    // Jaga event loop dasar tetap hidup selama animasi boot.
    BP32.update();
#if ENABLE_WIFI
    updateWifi();
#endif
    buzzerUpdate();
    delay(8);
  }
  display.clearDisplay();
  display.display();
}

void eyeRect(int x, int y, int w, int h, int r) { display.fillRoundRect(x, y, w, h, r, SSD1306_WHITE); }
void pupil(int cx, int cy, int r) { display.fillCircle(cx + gazeX, cy + gazeY, r, SSD1306_BLACK); }
void thickLine(int x0, int y0, int x1, int y1) {
  display.drawLine(x0, y0, x1, y1, SSD1306_WHITE);
  display.drawLine(x0, y0 + 1, x1, y1 + 1, SSD1306_WHITE);
}

void drawFace() {
  if (!oledReady) return;
  const int LX = 20, RX = 73, EY = 8, EW = 35, EH = 30;
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  switch (currentExpression) {
    case NORMAL:
      if (blinking) {
        display.drawLine(LX, EY + 15, LX + EW, EY + 15, SSD1306_WHITE);
        display.drawLine(RX, EY + 15, RX + EW, EY + 15, SSD1306_WHITE);
      } else {
        eyeRect(LX, EY, EW, EH, 11); eyeRect(RX, EY, EW, EH, 11);
        pupil(LX + 17, EY + 15, 6); pupil(RX + 17, EY + 15, 6);
      }
      display.drawLine(54, 48, 74, 48, SSD1306_WHITE);
      break;

    case HAPPY:
      thickLine(LX, EY + 26, LX + 17, EY + 6); thickLine(LX + 17, EY + 6, LX + 35, EY + 26);
      thickLine(RX, EY + 26, RX + 17, EY + 6); thickLine(RX + 17, EY + 6, RX + 35, EY + 26);
      display.drawLine(52, 44, 58, 50, SSD1306_WHITE);
      display.drawLine(58, 50, 70, 50, SSD1306_WHITE);
      display.drawLine(70, 50, 76, 44, SSD1306_WHITE);
      break;

    case SORRY:
      eyeRect(LX, EY + 10, EW, 22, 9); eyeRect(RX, EY + 10, EW, 22, 9);
      pupil(LX + 17, EY + 21, 5); pupil(RX + 17, EY + 21, 5);
      display.drawLine(LX, EY + 9, LX + EW, EY + 1, SSD1306_WHITE);
      display.drawLine(RX, EY + 1, RX + EW, EY + 9, SSD1306_WHITE);
      display.drawLine(52, 50, 58, 44, SSD1306_WHITE);
      display.drawLine(58, 44, 70, 44, SSD1306_WHITE);
      display.drawLine(70, 44, 76, 50, SSD1306_WHITE);
      break;

    case ANGRY:
      eyeRect(LX, EY + 4, EW, EH - 2, 8); eyeRect(RX, EY + 4, EW, EH - 2, 8);
      display.fillTriangle(LX - 1, EY + 3, LX + EW + 1, EY + 3, LX + EW + 1, EY + 19, SSD1306_BLACK);
      display.fillTriangle(RX - 1, EY + 3, RX + EW + 1, EY + 3, RX - 1, EY + 19, SSD1306_BLACK);
      pupil(LX + 17, EY + 24, 5); pupil(RX + 17, EY + 24, 5);
      display.drawLine(52, 48, 58, 45, SSD1306_WHITE);
      display.drawLine(58, 45, 64, 48, SSD1306_WHITE);
      display.drawLine(64, 48, 70, 45, SSD1306_WHITE);
      display.drawLine(70, 45, 76, 48, SSD1306_WHITE);
      break;

    case SURPRISED:
      eyeRect(LX, EY, EW, EH, 11); eyeRect(RX, EY + 6, EW, EH - 6, 9);
      pupil(LX + 17, EY + 15, 6); pupil(RX + 17, EY + 18, 5);
      display.drawLine(RX, EY + 1, RX + EW, EY - 3, SSD1306_WHITE);
      display.drawCircle(64, 48, 3, SSD1306_WHITE);
      break;

    case SLEEPY:
      eyeRect(LX, EY, EW, EH, 11); eyeRect(RX, EY, EW, EH, 11);
      display.fillRect(LX - 1, EY - 1, EW + 2, 17, SSD1306_BLACK);
      display.fillRect(RX - 1, EY - 1, EW + 2, 17, SSD1306_BLACK);
      display.drawLine(LX, EY + 16, LX + EW, EY + 16, SSD1306_WHITE);
      display.drawLine(RX, EY + 16, RX + EW, EY + 16, SSD1306_WHITE);
      pupil(LX + 17, EY + 24, 4); pupil(RX + 17, EY + 24, 4);
      display.setTextSize(1); display.setCursor(112, 0); display.print("zZ");
      display.drawLine(58, 48, 70, 48, SSD1306_WHITE);
      break;

    case THINKING: {
      eyeRect(LX, EY, EW, EH, 11); eyeRect(RX, EY, EW, EH, 11);
      display.fillCircle(LX + 25, EY + 8, 6, SSD1306_BLACK);
      display.fillCircle(RX + 25, EY + 8, 6, SSD1306_BLACK);
      for (int i = 0; i < 3; i++) display.fillCircle(54 + i * 10, 48, (i == thinkFrame % 3) ? 3 : 1, SSD1306_WHITE);
      break;
    }

    case BLINK:
      display.drawLine(LX, EY + 15, LX + EW, EY + 15, SSD1306_WHITE);
      display.drawLine(RX, EY + 15, RX + EW, EY + 15, SSD1306_WHITE);
      display.drawLine(55, 48, 73, 48, SSD1306_WHITE);
      break;

    case SLEEP:
      display.drawLine(LX, EY + 18, LX + EW, EY + 18, SSD1306_WHITE);
      display.drawLine(RX, EY + 18, RX + EW, EY + 18, SSD1306_WHITE);
      display.setTextSize(1); display.setCursor(92, 0); display.print("Zzz");
      display.drawLine(58, 49, 70, 49, SSD1306_WHITE);
      break;

    case THANKS:
      eyeRect(LX, EY + 4, EW, EH - 4, 11); eyeRect(RX, EY + 4, EW, EH - 4, 11);
      pupil(LX + 17, EY + 19, 5); pupil(RX + 17, EY + 19, 5);
      display.drawLine(52, 45, 58, 51, SSD1306_WHITE);
      display.drawLine(58, 51, 70, 51, SSD1306_WHITE);
      display.drawLine(70, 51, 76, 45, SSD1306_WHITE);
      display.drawPixel(16, 4, SSD1306_WHITE); display.drawPixel(111, 4, SSD1306_WHITE);
      break;
  }

  if (buzzerTalking) {
    display.fillRect(46, 40, 36, 14, SSD1306_BLACK);
    int h = voiceInSyllable ? 8 + (millis() / 90) % 5 : 3;
    display.fillRoundRect(54, 47 - h / 2, 20, h, h / 2, SSD1306_WHITE);
  }

  // pesan singkat di bawah
  if (millis() < msgUntil && msgText[0]) {
    display.fillRect(0, 54, 128, 10, SSD1306_WHITE);
    display.setTextColor(SSD1306_BLACK);
    display.setTextSize(1);
    int w = strlen(msgText) * 6;
    display.setCursor((128 - w) / 2 > 0 ? (128 - w) / 2 : 0, 55);
    display.print(msgText);
    display.setTextColor(SSD1306_WHITE);
  }
  display.display();
}

// ==========================================
// PERINTAH
// ==========================================
void printHelp() {
  out->println("FACE : normal mikir maaf kedip ngantuk senang kaget tidur makasih marah");
  out->println("GAZE : lookleft lookright center idle");
  out->println("INFO : identity memory status health wifi");
  out->println("URMK : urmk.hello | urmk.info | urmk.auth <nonce_hex>");
  if (currentChannel == CH_USB) {
    out->println("RENAME: setname <nama> | setprofile <n> | setidle on|off");
    out->println("WIFI : setwifi <ssid>|<password> , clearwifi");
    out->println("LINK : pairkey , resetkey");
    out->println("IMU  : imu | imustatus | imucal (robot harus DIAM) | imuclear");
    out->println("PERSONALITY: personality on | personality off | personality status");
    out->println("SOUND: beep | talk (pola nada buzzer, bukan suara manusia)");
    out->println("GNSS : gps | gpssave <nama> | gpslist | gpslock <radius_m> | gpsunlock");
    out->println("JAM  : time | hourly on|off | prayer on|off (WIB, NTP + koordinat GNSS)");
    out->println("HEALTH: health (monitor kondisi sistem, read-only) | EMOTION: event ekspresi otomatis v1.8.1");
  } else {
  }
  out->println("JELAJAH: explore [detik] | explorestop | jalan on|off");
  out->println("RODA : motoron | motoroff | drive <x> <y> [ms] | motorstop | motor | (USB) motorraw 1..4 | motorspeed | motorinvert l|r | motortest");
  out->println("PS4  : L1 motor on/off | R1 speed | SHARE E-STOP | OPTIONS tap=menu/hold 2s=E-START | CROSS sapaan | CIRCLE mode");
  out->println("OLED : OPTIONS buka menu; D-PAD navigasi; CROSS/X pilih; KOTAK kembali/tutup");
  out->println("USB  : emergencyreset | motoron | motoroff | motorstop | motorspeed <10..100>");
  out->println("HELP : help");
}

bool requireTrusted() {          // USB
  if (currentChannel == CH_USB) return true;
  out->println("DENIED: USB ONLY");
  return false;
}

bool requireUsb() {
  if (currentChannel == CH_USB) return true;
  out->println("DENIED: USB ONLY");
  return false;
}

void handleCommand(String command, int channelValue, Print* replyTo) {
  Channel ch = (Channel)channelValue;
  out = replyTo;
  currentChannel = ch;
  command.trim();
  if (command.length() == 0) return;

  String lc = command; lc.toLowerCase();
  String cmd = lc, argRaw = "";
  int sp = command.indexOf(' ');
  if (sp > 0) { cmd = lc.substring(0, sp); argRaw = command.substring(sp + 1); argRaw.trim(); }
  String argLc = argRaw; argLc.toLowerCase();

  // ---- URMK (semua jalur) ----
  if (cmd == "urmk.hello" || cmd == "urmk.info") { sendUrmk(buildInfoJson()); return; }
  if (cmd == "urmk.auth") { urmkAuth(argRaw); return; }

  // ---- Wajah OLED (semua jalur; tidak menggerakkan aktuator servo) ----
  for (int i = 0; i < EXPRESSION_COUNT; i++) {
    if (cmd == EXPRESSION_NAMES[i]) {
      setExpression((Expression)i, ch != CH_WIFI);
      if (ch == CH_WIFI) emotionPost(THINKING, EMO_INTERACTION, 1800UL, "PERINTAH DITERIMA");
      out->print("EXPR: "); out->println(EXPRESSION_NAMES[i]);
      return;
    }
  }
  if (cmd == "lookleft")  { gazeX = -8; gazeY = 0; gazeHoldUntil = millis() + 5000; out->println("GAZE: LEFT"); return; }
  if (cmd == "lookright") { gazeX = 8;  gazeY = 0; gazeHoldUntil = millis() + 5000; out->println("GAZE: RIGHT"); return; }
  if (cmd == "center")    { gazeX = 0;  gazeY = 0; gazeHoldUntil = millis() + 5000; out->println("GAZE: CENTER"); return; }
  if (cmd == "idle")      { gazeHoldUntil = 0; out->println("GAZE: AUTO"); return; }

  // ---- Kanal percakapan khusus: teks tidak pernah dieksekusi sebagai command lain ----
  // Tersedia melalui USB dan WiFi. Maksimum teks dibatasi dan kontrol karakter dibuang.
  if (cmd == "chat") {
    String safeText = argRaw;
    safeText.replace("\r", " "); safeText.replace("\n", " ");
    if (safeText.length() > 180) safeText.remove(180);
    for (unsigned int i = 0; i < safeText.length(); i++) {
      if ((uint8_t)safeText[i] < 32 || (uint8_t)safeText[i] == 127) safeText.setCharAt(i, ' ');
    }
    safeText.trim();
    if (!safeText.length()) { out->println("CHAT: EMPTY"); return; }
    emotionPost(THINKING, EMO_INTERACTION, 2200UL, "MEMBACA PESAN...");
    out->print("@NARAYAN {\"type\":\"chat_received\",\"chars\":");
    out->print(safeText.length()); out->println("}");
    return;
  }
  if (cmd == "say") {
    String safeText = argRaw;
    safeText.replace("\r", " "); safeText.replace("\n", " ");
    if (safeText.length() > 120) safeText.remove(120);
    for (unsigned int i = 0; i < safeText.length(); i++) {
      if ((uint8_t)safeText[i] < 32 || (uint8_t)safeText[i] == 127) safeText.setCharAt(i, ' ');
    }
    safeText.trim();
    if (!safeText.length()) { out->println("SAY: EMPTY"); return; }
    // OLED saat ini memiliki baris notifikasi 21 karakter selama 1,8 detik.
    if (safeText.length() > 21) safeText.remove(21);
    setMsg(safeText.c_str());
    buzzerSpeak(V_NORMAL, argRaw.length() / 3 + 1);
    out->println("SAY: OLED PREVIEW SHOWN");
    return;
  }

  if (cmd == "estop") { emergencyStopNow(channelName(ch)); out->println("E-STOP AKTIF"); return; }
  if (cmd == "goto") { if (requireTrusted()) startGoto(argRaw); return; }
  if (cmd == "gotostop") { if (requireTrusted()) { gotoIndex = -1; navUntil = 0; out->println("GOTO: STOP"); } return; }
  if (cmd == "page") { showPage(argLc); return; }
  if (cmd == "help" || cmd == "?") { printHelp(); return; }
  if (cmd == "identity") { printRobotIdentity(); return; }
  if (cmd == "status")   { printStatus(); return; }
  if (cmd == "health")   { printHealth(); return; }
  if (cmd == "personality") {
    if (!requireUsb()) return;
    if (argLc == "on") {
      personalityEnabled = true;
      personalityLastActivity = millis();
      personalityMoodUntil = 0;
      currentExpression = NORMAL;
      moodStart = millis();
      out->println("PERSONALITY: ON");
    } else if (argLc == "off") {
      personalityEnabled = false;
      personalityMoodUntil = 0;
      currentExpression = NORMAL;
      moodStart = millis();
      out->println("PERSONALITY: OFF");
    } else {
      out->print("PERSONALITY: "); out->println(personalityEnabled ? "ON" : "OFF");
      out->print("IDLE DETIK: "); out->println((millis() - personalityLastActivity) / 1000UL);
      out->print("SHAKE COUNT: "); out->println(personalityShakeCount);
    }
    return;
  }
  if (cmd == "time") {
    struct tm ti;
    if (!getLocalClock(ti)) out->println("JAM BELUM TERSINKRON. Sambungkan Wi-Fi untuk NTP.");
    else {
      out->print("WIB: "); out->println(clockText());
      out->print("Tanggal: "); out->print(ti.tm_mday); out->print("-");
      out->print(ti.tm_mon+1); out->print("-"); out->println(ti.tm_year+1900);
      prayerRefresh(ti);
      if (todayPrayer.valid) {
        out->print("Subuh "); out->print(formatPrayerMinute(todayPrayer.fajr));
        out->print(" | Dzuhur "); out->print(formatPrayerMinute(todayPrayer.dhuhr));
        out->print(" | Ashar "); out->print(formatPrayerMinute(todayPrayer.asr));
        out->print(" | Maghrib "); out->print(formatPrayerMinute(todayPrayer.maghrib));
        out->print(" | Isya "); out->println(formatPrayerMinute(todayPrayer.isha));
      } else out->println("Waktu sholat menunggu koordinat GNSS valid.");
    }
    return;
  }
  if (cmd == "hourly") {
    if (!requireUsb()) return;
    hourlyNotifyEnabled = (argLc == "on");
    out->print("NOTIF JAM: "); out->println(hourlyNotifyEnabled ? "ON (09,12,15,18,21)" : "OFF");
    return;
  }
  if (cmd == "prayer") {
    if (!requireUsb()) return;
    prayerNotifyEnabled = (argLc == "on");
    out->print("NOTIF SHOLAT: "); out->println(prayerNotifyEnabled ? "ON" : "OFF");
    return;
  }
  if (cmd == "sound") {
    if (!requireTrusted()) return;
    voiceEnabled = argLc != "off";
    if (!voiceEnabled) { buzzerTalking = false; BUZZ_TONE(0); }
    robotPrefs.putBool("voice", voiceEnabled);
    out->println(voiceEnabled ? "SOUND: ON" : "SOUND: OFF");
    return;
  }
  if (cmd == "karakter") {
    if (argLc.length()) {
      if (!requireTrusted()) return;
      int found = -1;
      for (int i = 0; i < 4; i++) if (argLc == CHARACTER_NAMES[i]) found = i;
      if (argLc == "auto") { robotPrefs.remove("karakter"); found = strtol(robotId.substring(3, 7).c_str(), nullptr, 16) % 4; }
      else if (found >= 0) robotPrefs.putUChar("karakter", found);
      if (found < 0) { out->println("FORMAT: karakter ceria|penasaran|semangat|kalem|auto"); return; }
      robotCharacter = found;
      nextSpontaneous = millis() + 3000;
    }
    out->print("KARAKTER: "); out->println(CHARACTER_NAMES[robotCharacter]);
    return;
  }
  if (cmd == "spontan") {
    if (!requireTrusted()) return;
    spontaneousEnabled = argLc != "off";
    out->println(spontaneousEnabled ? "SPONTAN: ON" : "SPONTAN: OFF");
    return;
  }
  if (cmd == "beep") { buzzerBeep(1200, 120); out->println("BUZZER: BEEP"); return; }
  if (cmd == "talk") { buzzerStartTalk(); out->println("BUZZER: TALK PATTERN (bukan TTS)"); return; }
  if (cmd == "gps") { gpsPrintStatus(out); return; }
  if (cmd == "gpslist") { gpsPrintLocations(out); return; }
  if (cmd == "gpssave") { if (!requireTrusted()) return; gpsSaveLocation(argRaw, out); return; }
  if (cmd == "gpslock") { if (!requireTrusted()) return; float r = argRaw.length() ? argRaw.toFloat() : GNSS_DEFAULT_LOCK_RADIUS_M; gpsSetLock(r, out); return; }
  if (cmd == "gpsunlock") { if (!requireTrusted()) return; gpsUnlock(out); return; }
#if ENABLE_WIFI
  if (cmd == "wifi")     { printWifiStatus(); return; }
#else
  if (cmd == "wifi")     { out->println("WIFI DISABLED"); return; }
#endif

  // ---- Roda ----
  if (cmd == "explore") {
    if (!requireTrusted()) return;
    int sec = argRaw.length() ? argRaw.toInt() : 120;
    const char* err = exploreStart(constrain(sec, 15, 900));
    if (err) { out->print("DITOLAK: "); out->println(err); }
    else { setMsg("AYO JALAN-JALAN!"); buzzerSpeak(V_HAPPY, 6); out->println("JELAJAH: MULAI"); }
    return;
  }
  if (cmd == "jalan") {
    if (!requireTrusted()) return;
    autoExplore = argLc == "on";
    robotPrefs.putBool("autoexp", autoExplore);
    out->println(autoExplore ? "JALAN-JALAN OTOMATIS: ON (butuh motoron)" : "JALAN-JALAN OTOMATIS: OFF");
    return;
  }
  if (cmd == "motorstop" || cmd == "explorestop") { exploreStop(false); motorsStop(); out->println("RODA: BERHENTI"); return; }
  if (cmd == "drive") {
    if (!requireTrusted()) return;
    int x = 0, y = 0, ms = 500;
    int n = sscanf(argRaw.c_str(), "%d %d %d", &x, &y, &ms);
    if (n < 2) { out->println("FORMAT: drive <belok -100..100> <maju -100..100> [ms 100..3000]"); return; }
    ms = constrain(ms, 100, 3000);
    if (exploreActive) exploreStop(false);
    if (!motorDriveFor(x, y, ms)) out->println("DITOLAK: roda nonaktif (motoron) atau E-STOP");
    return;
  }
  if (cmd == "motoron") {
    if (!requireTrusted()) return;
    if (menuState != MENU_CLOSED) { out->println("DITOLAK: tutup menu terlebih dahulu"); return; }
    if (emergencyStopLatched) { out->println("DITOLAK: E-STOP aktif"); return; }
    motorsEnabled = true; buzzerSpeak(V_HAPPY, 3); out->println("RODA: AKTIF");
    return;
  }
  if (cmd == "motoroff") { if (requireTrusted()) { motorsStop(); motorsEnabled = false; out->println("RODA: NONAKTIF"); } return; }
  if (cmd == "motordebug") {
    if (!requireTrusted()) return;
    motorDebug = argLc != "off";
    out->println(motorDebug ? "MOTORDEBUG: ON (lihat Serial Monitor USB)" : "MOTORDEBUG: OFF");
    return;
  }
  if (cmd == "motor") {
    if (!requireTrusted()) return;
    out->printf("RODA: %s | batas %d%% | kiri %d%% kanan %d%% | balik L=%d R=%d\n",
                motorsEnabled ? "AKTIF" : "NONAKTIF", motorMaxPct, motorCurL, motorCurR, motorInvL, motorInvR);
    return;
  }
  if (cmd == "motorspeed" || cmd == "motorinvert" || cmd == "motortest" || cmd == "motorraw") {
    if (!requireUsb()) return;
    if ((cmd == "motortest" || cmd == "motorraw") && menuState != MENU_CLOSED) {
      out->println("DITOLAK: tutup menu sebelum tes motor"); return;
    }
    if (cmd == "motorspeed") {
      int v = argRaw.toInt();
      if (v < 10 || v > 100) { out->println("FORMAT: motorspeed 10..100"); return; }
      motorMaxPct = v; robotPrefs.putInt("motorMax", v);
      out->printf("BATAS KECEPATAN: %d%%\n", v);
    } else if (cmd == "motorraw") {
      int n = argRaw.toInt();
      if (n < 1 || n > 4) { out->println("FORMAT: motorraw 1..4  (IN1=25 IN2=26 IN3=27 IN4=14)"); return; }
      out->printf("IN%d aktif 1 detik (roda terangkat!)\n", n);
      motorRaw(n);
      out->println("SELESAI");
    } else if (cmd == "motorinvert") {
      if (argLc == "l") { motorInvL = !motorInvL; robotPrefs.putBool("invL", motorInvL); }
      else if (argLc == "r") { motorInvR = !motorInvR; robotPrefs.putBool("invR", motorInvR); }
      else { out->println("FORMAT: motorinvert l|r"); return; }
      out->printf("BALIK ARAH: L=%d R=%d\n", motorInvL, motorInvR);
    } else {
      if (emergencyStopLatched) { out->println("DITOLAK: E-STOP aktif"); return; }
      out->println("TES RODA: angkat roda dari lantai! Mulai..."); motorTest(); out->println("SELESAI");
    }
    return;
  }

  // ---- Perintah konfigurasi: USB. Desktop Wi-Fi tetap memakai URMK. ----
  if (!requireUsb()) return;

  if (cmd == "memory") { printMemoryStatus(); return; }

  // ---- IMU MPU6050 ----
  if (cmd == "imu") { printImu(); return; }
  if (cmd == "imustatus") { printImuStatus(); return; }
  if (cmd == "imucal") {
    if (imuCalibrating) { out->println("IMU: kalibrasi sedang berjalan"); return; }
    if (!imuReady) imuBegin();
    if (!imuReady) { out->println("IMU: TIDAK TERDETEKSI (cek SDA21/SCL22, VCC 3.3V, alamat 0x68)"); return; }
    imuStartCal();
    return;
  }
  if (cmd == "imuclear") {
    gyroOffX = gyroOffY = gyroOffZ = 0;
    imuSaveOffsets();
    out->println("GYRO OFFSET DIRESET ke 0 (jalankan imucal lagi)");
    return;
  }
  if (cmd == "emergencyreset") {
    if (!requireUsb()) return;
    emergencyStopLatched = false;
    motorsStop(); motorsEnabled = false;
    setMsg("E-STOP RESET");
    out->println("E-STOP RESET. Motor tetap NONAKTIF; tekan L1 untuk mengaktifkan.");
    return;
  }

  if (cmd == "mode") {
    if (argLc == "ai") setMode(MODE_AI);
    else if (argLc == "manual") setMode(MODE_MANUAL);
    else { out->println("FORMAT: mode ai|manual"); return; }
    out->print("MODE: "); out->println(modeName());
    return;
  }

  if (cmd == "setname") {
    if (saveRobotName(argRaw)) { out->print("NAME SAVED: "); out->println(robotName); out->println("Restart agar nama perangkat ikut diperbarui."); }
    else out->println("ERROR: nama 1-16 karakter ASCII");
    return;
  }
  if (cmd == "setprofile") {
    if (saveDeviceProfile(argRaw)) { out->print("PROFILE SAVED: "); out->println(deviceProfile); }
    else out->println("ERROR: profil a-z 0-9 _ - (maks 16)");
    return;
  }
  if (cmd == "setidle") {
    if (argLc == "on" || argLc == "off") { saveAutoIdleSetting(argLc == "on"); out->print("AUTO IDLE: "); out->println(savedAutoIdle ? "ON" : "OFF"); }
    else out->println("FORMAT: setidle on|off");
    return;
  }

#if ENABLE_WIFI
  if (cmd == "setwifi") {
    if (saveWifiCredentials(argRaw)) out->println("WIFI SAVED, menyambung...");
    else out->println("FORMAT: setwifi <ssid>|<password> (password kosong atau 8-63 karakter)");
    return;
  }
  if (cmd == "clearwifi") { clearWifiCredentials(); out->println("WIFI CLEARED"); return; }
#endif

  if (cmd == "pairkey") {
    out->print("ROBOT ID : "); out->println(robotId);
    out->print("LINK KEY : "); out->println(linkKeyHex);
    out->println("Rahasia! Masukkan ke aplikasi URMK, jangan dibagikan.");
    return;
  }
  if (cmd == "resetkey") {
    generateLinkKey();
    out->println("LINK KEY BARU DIBUAT. Pasangkan ulang aplikasi (pairkey).");
    return;
  }

  out->println("UNKNOWN COMMAND (ketik: help)");
}

void feedLine(String& buffer, char c, int channelValue, Print* replyTo) {
  Channel ch = (Channel)channelValue;
  if (c == '\r') return;
  if (c == '\n') {
    String line = buffer;
    buffer = "";
    if (line.startsWith("\x01")) return;
    handleCommand(line, ch, replyTo);
    return;
  }
  if (buffer.length() < LINE_MAX_LEN) buffer += c;
  else buffer = "\x01";   // baris terlalu panjang
}

void processSerial() {
  while (Serial.available()) feedLine(usbBuffer, (char)Serial.read(), CH_USB, &Serial);

#if ENABLE_WIFI
  if (serversStarted) {
    acceptTcp();
    if (tcpClient.fd() >= 0) {
      if (tcpClientAlive()) {
        while (tcpClient.available()) feedLine(tcpBuffer, (char)tcpClient.read(), CH_WIFI, &tcpClient);
      } else {
        tcpClient.stop();
        tcpBuffer = "";
      }
    }
    handleUdpDiscovery();
  }
#endif
  currentChannel = CH_USB;
  out = &Serial;
}

// ==========================================
// ANIMASI WAJAH + IDLE
// ==========================================
// ==========================================
// PERSONALITY ENGINE
// ==========================================
void personalityUpdate() {
  if (!personalityEnabled || !autoIdle || imuCalibrating) return;
  const unsigned long now = millis();

  // Satu burst guncangan dihitung sekali, bukan setiap sampel MPU.
  if (imuReady && imuMotionMagnitude >= 180.0f && !personalityShakeWasHigh) {
    personalityShakeWasHigh = true;
    if (now - personalityShakeWindow > PERSONALITY_SHAKE_WINDOW_MS) {
      personalityShakeWindow = now;
      personalityShakeCount = 0;
    }
    personalityShakeCount++;
    personalityLastActivity = now;
    if (personalityShakeCount >= 2) {
      currentExpression = ANGRY;
      moodStart = now;
      personalityMoodUntil = now + PERSONALITY_ANGRY_MS;
      setMsg("JANGAN DIGUNCANG!");
      buzzerBeep(520, 260);
      personalityShakeCount = 0;
      personalityShakeWindow = now;
      return;
    }
  }
  if (imuMotionMagnitude < 100.0f) personalityShakeWasHigh = false;

  // Gerakan yang cukup jelas membangunkan robot dari tidur.
  if (imuReady && (imuMotionMagnitude > 65.0f || fabs(imuPitch) > 18.0f || fabs(imuRoll) > 18.0f)) {
    personalityLastActivity = now;
    if (currentExpression == SLEEP || currentExpression == SLEEPY) {
      currentExpression = SURPRISED;
      moodStart = now;
      personalityMoodUntil = now + 2500UL;
      setMsg("OH! SUDAH BANGUN");
      buzzerBeep(1250, 90);
    }
  }

  // Emosi marah/terkejut sementara harus selesai sebelum tahap idle berikutnya.
  if (personalityMoodUntil && now < personalityMoodUntil) return;
  if (personalityMoodUntil && now >= personalityMoodUntil) {
    personalityMoodUntil = 0;
    currentExpression = NORMAL;
    moodStart = now;
  }

  const unsigned long idleFor = now - personalityLastActivity;
  // Siang: baru mengantuk setelah lama sekali. Malam (22-05): cepat tidur.
  struct tm ti;
  const bool night = getLocalClock(ti) && (ti.tm_hour >= 22 || ti.tm_hour < 5);
  const unsigned long sleepyAfter = night ? PERSONALITY_SLEEPY_MS : 900000UL;
  const unsigned long sleepAfter  = night ? PERSONALITY_SLEEP_MS  : 1200000UL;
  // Tidur siang tidak keterusan: bangun sendiri setelah beberapa menit.
  if (!night && idleFor >= sleepAfter + 180000UL) { personalityLastActivity = now; return; }
  Expression desired = NORMAL;
  if (idleFor >= sleepAfter) desired = SLEEP;
  else if (idleFor >= sleepyAfter) desired = SLEEPY;

  // Jangan menimpa ekspresi manual yang baru dipilih; biarkan tampil sebentar.
  if (now - moodStart < 5000UL && currentExpression != NORMAL &&
      currentExpression != SLEEP && currentExpression != SLEEPY) return;

  if (currentExpression != desired) {
    currentExpression = desired;
    moodStart = now;
    if (desired == SLEEP) {
      setMsg("Z z z...");
      buzzerBeep(420, 180);
    } else if (desired == SLEEPY) {
      setMsg("AKU MENGANTUK");
      buzzerBeep(700, 90);
    } else if (desired == SORRY) {
      setMsg("ADA YANG MAU MAIN?");
    } else if (desired == NORMAL) {
      setMsg("AKU SUDAH SEGAR");
    }
  }
}

void updateAnimation() {
  unsigned long now = millis();

  if (!blinking && now - lastBlink > nextBlink) { blinking = true; blinkStart = now; }
  if (blinking && now - blinkStart > 140) {
    blinking = false;
    lastBlink = now;
    nextBlink = 2500 + random(0, 3500);
  }

  if (autoIdle && now >= gazeHoldUntil && now - lastGaze > 1800) {
    gazeX = random(-6, 7);
    gazeY = random(-3, 4);
    lastGaze = now;
  }

  thinkFrame = (now / 300) % 4;


}

// ==========================================
// NARAYAN SMART CAR: NAVIGASI GNSS, TOMBOL, LAYAR
// ==========================================
void emergencyStopNow(const char* source) {
  turn180Active = false;
  motorsStop();
  motorsEnabled = false;
  emergencyStopLatched = true;
  setMsg("E-STOP AKTIF");
  buzzerSpeak(V_ALERT);
  Serial.print("EMERGENCY STOP LATCHED: "); Serial.println(source);
  Serial.println("Reset E-STOP: tahan OPTIONS PS4 2 detik atau USB emergencyreset; motor tetap OFF sampai L1.");
}

void wakeUp() {
  personalityLastActivity = millis();
  if (currentExpression == SLEEP || currentExpression == SLEEPY) currentExpression = NORMAL;
}

void startGoto(const String& name) {
  for (uint8_t i = 0; i < gpsLocationCount; i++) {
    if (gpsLocations[i].name.equalsIgnoreCase(name)) {
      gotoIndex = i;
      out->print("GOTO: "); out->println(gpsLocations[i].name);
      return;
    }
  }
  out->println("GOTO: nama tidak ada (lihat gpslist)");
}

// Arah panah relatif terhadap arah gerak GNSS. Saat diam (tanpa kompas)
// yang ditampilkan adalah arah mata angin.
void updateGoto() {
  static unsigned long last = 0;
  if (gotoIndex < 0 || millis() - last < 1000) return;
  last = millis();
  navUntil = millis() + 3000;
  if (!gnssDataValid) {
    navDir[0] = 0; strcpy(navDist, "--"); strcpy(navInfo, "MENUNGGU GPS");
    return;
  }
  const double lat = gpsLocations[gotoIndex].lat, lon = gpsLocations[gotoIndex].lon;
  double dist = gpsDistanceMeters(gnssLatitude, gnssLongitude, lat, lon);
  if (dist < 10.0) {
    gotoIndex = -1; navUntil = 0;
    setMsg("SUDAH SAMPAI"); buzzerSpeak(V_HAPPY, 9);
    return;
  }
  double p1 = radians(gnssLatitude), p2 = radians(lat), dl = radians(lon - gnssLongitude);
  double bearing = fmod(degrees(atan2(sin(dl) * cos(p2),
                   cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl))) + 360.0, 360.0);
  if (dist < 1000) snprintf(navDist, sizeof(navDist), "%d m", (int)dist);
  else snprintf(navDist, sizeof(navDist), "%.1f km", dist / 1000.0);

  if (gnssSpeedKmh >= 2.0) {
    double rel = fmod(bearing - gnssCourse + 540.0, 360.0) - 180.0;
    strcpy(navDir, fabs(rel) <= 35 ? "STRAIGHT" : (fabs(rel) >= 145 ? "UTURN" : (rel > 0 ? "RIGHT" : "LEFT")));
    snprintf(navInfo, sizeof(navInfo), "%s", gpsLocations[gotoIndex].name.c_str());
  } else {
    const char* wind[8] = {"UTARA", "TIMUR LAUT", "TIMUR", "TENGGARA", "SELATAN", "BARAT DAYA", "BARAT", "BARAT LAUT"};
    navDir[0] = 0;
    snprintf(navInfo, sizeof(navInfo), "%s", wind[(int)((bearing + 22.5) / 45.0) % 8]);
  }
}

const char* const menuItems[] = {
  "STATUS WI-FI", "DIAGNOSTIK", "STATUS ROBOT", "IDENTITAS",
  "MPU6050", "GNSS / GPS", "JAM & WAKTU", "FUNGSI TOMBOL", "INDIKATOR LED"
};
const int MENU_ITEM_COUNT = sizeof(menuItems) / sizeof(menuItems[0]);
const int MENU_ITEMS_PER_PAGE = 5;

void setMenuPage(MenuState page) {
  menuState = page;
}

void openMenu() {
  // Interlock: menu tidak boleh dibuka ketika motor masih diizinkan bergerak.
  turn180Active = false;
  motorsStop();
  motorsEnabled = false;
  menuSelectedIndex = 0;
  identityPage = 0;
  controlsPage = 0;
  setMenuPage(MENU_LIST);
  setMsg("MENU - MOTOR OFF");
}

void closeMenu() {
  motorsStop();
  motorsEnabled = false;
  menuState = MENU_CLOSED;
  setMsg("MENU DITUTUP - MOTOR OFF");
}

void menuBack() {
  if (menuState == MENU_LIST) closeMenu();
  else {
    identityPage = 0;
    setMenuPage(MENU_LIST);
  }
}

void menuSelect() {
  switch (menuSelectedIndex) {
    case 0: setMenuPage(MENU_WIFI); break;
    case 1: setMenuPage(MENU_DIAGNOSTIC); break;
    case 2: setMenuPage(MENU_STATUS); break;
    case 3: identityPage = 0; setMenuPage(MENU_IDENTITY); break;
    case 4: setMenuPage(MENU_IMU); break;
    case 5: setMenuPage(MENU_GPS); break;
    case 6: setMenuPage(MENU_CLOCK); break;
    case 7: setMenuPage(MENU_CONTROLS); break;
    case 8: setMenuPage(MENU_LEDS); break;
  }
}

void showPage(const String& name) {
  if (name == "status") setMenuPage(MENU_STATUS);
  else if (name == "identity") { identityPage = 0; setMenuPage(MENU_IDENTITY); }
  else if (name == "imu") setMenuPage(MENU_IMU);
  else if (name == "gps") setMenuPage(MENU_GPS);
  else if (name == "clock") setMenuPage(MENU_CLOCK);
  else if (name == "controls") setMenuPage(MENU_CONTROLS);
  else if (name == "leds") setMenuPage(MENU_LEDS);
  else { menuState = MENU_CLOSED; }
}

void nextPage() {
  // Tombol BOOT tidak boleh membuka halaman diagnostik secara langsung.
  if (menuState == MENU_CLOSED) { openMenu(); return; }
  if (menuState == MENU_LIST) {
    menuSelectedIndex = (menuSelectedIndex + 1) % MENU_ITEM_COUNT;
    return;
  }
  if (menuState == MENU_IDENTITY && identityPage == 0) {
    identityPage = 1; return;
  }
  menuBack();
}

// Tombol BOOT: tekan singkat = halaman berikutnya, tahan 1,5 detik = E-STOP
void buttonUpdate() {
  static bool down = false, longDone = false;
  static unsigned long since = 0;
  bool pressed = digitalRead(0) == LOW;
  if (pressed && !down) { down = true; longDone = false; since = millis(); }
  if (down && pressed && !longDone && millis() - since >= 1500) { longDone = true; emergencyStopNow("TOMBOL BOOT"); }
  if (down && !pressed && millis() - since > 40) {
    down = false;
    if (!longDone) { wakeUp(); if (exploreActive) exploreStop(false); else nextPage(); }
  }
}

// ---------- BLUEPAD32 / DUALSHOCK 4 ----------
void onPs4Connected(ControllerPtr gp) {
  if (!gp || !gp->isGamepad()) return;
  // Terima satu controller Sony DualShock 4 saja.
  const auto props = gp->getProperties();
  if (props.vendor_id != 0x054C) {
    Serial.println("CONTROLLER DITOLAK: hanya Sony PS4 DualShock 4 yang diizinkan.");
    gp->disconnect();
    return;
  }
  if (ps4Gamepad && ps4Gamepad->isConnected()) {
    Serial.println("CONTROLLER DITOLAK: satu stik PS4 sudah terhubung.");
    gp->disconnect();
    return;
  }
  ps4Gamepad = gp; btConnected = ps4Connected = true;
  ps4LastInput = millis(); ps4PrevButtons = 0;
  setPs4Indicator(true);
  emotionPost(HAPPY, EMO_DEVICE, 3000UL, "PS4 TERHUBUNG");
  buzzerSpeak(V_HAPPY);
  setMsg("STIK PS4 TERHUBUNG");
}

void onPs4Disconnected(ControllerPtr gp) {
  if (gp != ps4Gamepad) return;
  ps4Gamepad = nullptr; btConnected = ps4Connected = false;
  ps4ShareWasDown = ps4OptionsWasDown = ps4L1WasDown = ps4R1WasDown = false;
  ps4L2WasDown = ps4R2WasDown = false;
  turn180Active = false;
  setPs4Indicator(false);
  motorsStop();
  buzzerSpeak(V_BYE);
  emotionPost(SORRY, EMO_DEVICE, 2500UL, "PS4 TERPUTUS");
  if (robotMode == MODE_MANUAL) setMode(MODE_AI);
}


// Mulai putar balik sekali tekan. Memerlukan MPU6050 untuk mengukur sudut.
// Catatan: tanpa encoder roda, hasil 180 derajat adalah estimasi gyro dan perlu kalibrasi fisik.
bool startTurn180(int direction) {
  if (!motorsEnabled || emergencyStopLatched || !imuReady || imuCalibrating ||
      turn180Active || menuState != MENU_CLOSED) {
    setMsg(!imuReady ? "PUTAR 180 BUTUH MPU" : "PUTAR 180 TIDAK SIAP");
    return false;
  }
  motorsStop();
  turn180Direction = direction >= 0 ? 1 : -1;
  turn180Angle = 0.0f;
  turn180LastImuMs = imuLastUpdate;
  turn180StartedMs = millis();
  turn180Active = true;
  setMsg(turn180Direction > 0 ? "PUTAR KANAN 180" : "PUTAR KIRI 180");
  wakeUp();
  buzzerBeep(1450, 70);
  return true;
}

// Dipanggil terus dari loop. Mengintegrasikan gyro Z dan memperlambat motor
// ketika mendekati 180 derajat.
void turn180Update() {
  if (!turn180Active) return;

  if (!ps4Gamepad || !ps4Gamepad->isConnected() ||
      !motorsEnabled || emergencyStopLatched) {
    turn180Active = false;
    motorsStop();
    return;
  }

  const unsigned long now = millis();
  if (now - turn180StartedMs > TURN180_MAX_MS) {
    turn180Active = false;
    motorsStop();
    setMsg("PUTAR DIBATALKAN - TIMEOUT");
    buzzerBeep(650, 160);
    return;
  }

  // Integrasi satu sampel gyro baru. MPU6050 diproses sekitar setiap 40 ms.
  if (imuLastUpdate != turn180LastImuMs) {
    if (turn180LastImuMs != 0 && imuLastUpdate > turn180LastImuMs) {
      float dt = (imuLastUpdate - turn180LastImuMs) / 1000.0f;
      if (dt > 0.0f && dt < 0.15f) {
        // Gyro Z harus searah dengan sumbu putar vertikal robot.
        turn180Angle += (float)turn180Direction * (float)TURN_GYRO_SIGN *
                        imuGz * dt;
      }
    }
    turn180LastImuMs = imuLastUpdate;
  }

  const float turned = fabs(turn180Angle);
  const float remaining = 180.0f - turned;
  if (remaining <= 3.0f) {
    turn180Active = false;
    motorsStop();
    setMsg("PUTAR 180 SELESAI");
    buzzerBeep(1850, 90);
    return;
  }

  // Kecepatan bertahap diturunkan mendekati target untuk mengurangi overshoot.
  int pivot = (remaining > 55.0f) ? 75 : ((remaining > 22.0f) ? 48 : 30);
  // x positif = pivot kanan; x negatif = pivot kiri.
  motorDriveFor(turn180Direction * pivot, 0, 120);
}

void ps4Update() {
  BP32.update();
  if (!ps4Gamepad || !ps4Gamepad->isConnected()) {
    if (motorMoving) motorsStop();
    out = &Serial; currentChannel = CH_USB;
    return;
  }
  const uint32_t b = ps4Gamepad->buttons();
  const uint8_t d = ps4Gamepad->dpad();
  const bool share = ps4Gamepad->miscSelect();
  const bool options = ps4Gamepad->miscStart();
  const bool l1 = (b & BUTTON_SHOULDER_L) != 0;
  const bool r1 = (b & BUTTON_SHOULDER_R) != 0;
  const bool l2 = ps4Gamepad->brake() > 30;
  const bool r2 = ps4Gamepad->throttle() > 30;

  // SHARE = E-STOP. OPTIONS tahan 2 detik = E-START reset (motor tetap OFF);
  // OPTIONS ketuk singkat = buka/tutup menu OLED.
  static unsigned long optionsDownAt = 0;
  static bool optionsLongHandled = false;
  if (share && !ps4ShareWasDown) emergencyStopNow("PS4 SHARE");
  if (options && !ps4OptionsWasDown) {
    optionsDownAt = millis();
    optionsLongHandled = false;
  }
  if (options && !optionsLongHandled && emergencyStopLatched &&
      millis() - optionsDownAt >= 2000UL) {
    emergencyStopLatched = false;
    motorsStop();
    motorsEnabled = false;
    optionsLongHandled = true;
    setMsg("E-START - MOTOR OFF");
    buzzerBeep(1900, 100);
    Serial.println("E-START: E-STOP direset dari PS4. Motor masih OFF; tekan L1 untuk mengaktifkan.");
  }
  if (!options && ps4OptionsWasDown) {
    if (!optionsLongHandled) {
      wakeUp();
      if (menuState == MENU_CLOSED) openMenu();
      // Saat menu terbuka, navigasi dan keluar hanya melalui tombol PS4.
      buzzerBeep(1500, 55);
    }
    optionsLongHandled = false;
  }
  if (l1 && !ps4L1WasDown && !emergencyStopLatched && menuState == MENU_CLOSED) {
    motorsEnabled = !motorsEnabled;
    if (!motorsEnabled) motorsStop();
    setMsg(motorsEnabled ? "MOTOR AKTIF" : "MOTOR NONAKTIF");
    buzzerBeep(motorsEnabled ? 1700 : 800, 90);
  }
  if (r1 && !ps4R1WasDown && menuState == MENU_CLOSED) {
    motorMaxPct = motorMaxPct >= 90 ? 30 : motorMaxPct + 15;
    robotPrefs.putInt("motorMax", motorMaxPct);
    setMsg((String("SPEED ") + motorMaxPct + "%").c_str());
  }
  ps4ShareWasDown = share;
  ps4OptionsWasDown = options; ps4L1WasDown = l1; ps4R1WasDown = r1;

  // R2/L2: satu kali tekan memulai putar balik 180 derajat.
  // Jika keduanya ditekan bersamaan, jangan mulai putaran.
  if (r2 && l2) {
    if (turn180Active) { turn180Active = false; motorsStop(); }
  } else {
    if (r2 && !ps4R2WasDown) startTurn180(+1);
    if (l2 && !ps4L2WasDown) startTurn180(-1);
  }
  ps4R2WasDown = r2;
  ps4L2WasDown = l2;

  // Menu utama berupa daftar. D-pad memilih item; kiri/kanan berpindah halaman.
  static uint8_t lastDpad = 0;
  if (menuState != MENU_CLOSED) {
    if (d != lastDpad) {
      if (menuState == MENU_LIST) {
        if (d & DPAD_UP) menuSelectedIndex = (menuSelectedIndex - 1 + MENU_ITEM_COUNT) % MENU_ITEM_COUNT;
        if (d & DPAD_DOWN) menuSelectedIndex = (menuSelectedIndex + 1) % MENU_ITEM_COUNT;
        if (d & DPAD_LEFT) menuSelectedIndex = max(0, menuSelectedIndex - MENU_ITEMS_PER_PAGE);
        if (d & DPAD_RIGHT) menuSelectedIndex = min(MENU_ITEM_COUNT - 1, menuSelectedIndex + MENU_ITEMS_PER_PAGE);
      } else if (menuState == MENU_CONTROLS) {
        if (d & (DPAD_LEFT | DPAD_UP)) controlsPage = 0;
        if (d & (DPAD_RIGHT | DPAD_DOWN)) controlsPage = 1;
      }
    }
    // BUTTON_A = CROSS (X) untuk membuka item; BUTTON_X = SQUARE (kotak) untuk kembali/tutup.
    if ((b & BUTTON_A) && !(ps4PrevButtons & BUTTON_A)) {
      if (menuState == MENU_LIST) menuSelect();
    }
    if ((b & BUTTON_X) && !(ps4PrevButtons & BUTTON_X)) menuBack();
  } else {
    // Di luar menu, fungsi lama X/CROSS dan O/CIRCLE tetap dipertahankan.
    if ((b & BUTTON_A) && !(ps4PrevButtons & BUTTON_A)) {
      wakeUp(); emotionPost(HAPPY, EMO_INTERACTION, 2200UL, "HALO!"); buzzerSpeak(V_HAPPY);
    }
    if ((b & BUTTON_B) && !(ps4PrevButtons & BUTTON_B)) {
      setMode(robotMode == MODE_AI ? MODE_MANUAL : MODE_AI);
    }
  }
  lastDpad = d;

  // Left stick: tank-style arcade mix. Deadman refreshed every loop.
  int x = ps4Gamepad->axisX();
  int y = -ps4Gamepad->axisY();
  if (abs(x) < 35) x = 0;
  if (abs(y) < 35) y = 0;
  x = map(constrain(x, -512, 512), -512, 512, -100, 100);
  y = map(constrain(y, -512, 512), -512, 512, -100, 100);
  if (turn180Active) {
    // Putar otomatis menyelesaikan targetnya sendiri; stik kiri tidak menimpa perintah ini.
  } else if (menuState == MENU_CLOSED && motorsEnabled && !emergencyStopLatched) {
    if (x || y) { motorDriveFor(x, y, 220); ps4LastDrive = millis(); }
    else if (motorMoving) { motorTargetL = motorTargetR = 0; motorCmdUntil = millis() + 120; }
  } else if (motorMoving) motorsStop();
  ps4PrevButtons = b;
  ps4LastInput = millis();
  out = &Serial; currentChannel = CH_USB;
}

// ==========================================
// RODA: 2 MOTOR DC (L298N / TB6612 / sejenis)
// ==========================================
// Driver 4 pin (L298N, jumper ENA/ENB tetap terpasang): PWM langsung di pin IN.
// Sama dengan wiring program kendaraan: IN1=25, IN2=26, IN3=27, IN4=14.
#define MOTOR_L_A 25    // IN1
#define MOTOR_L_B 26    // IN2
#define MOTOR_R_A 27    // IN3
#define MOTOR_R_B 14    // IN4
// false = sama seperti program kendaraan Anda (kiri = IN1/IN2 = 25/26, kanan = IN3/IN4 = 27/14).
// true  = kiri dan kanan ditukar.
#define MOTOR_SWAP_SIDES false
#define MOTOR_MIN_DUTY 85      // PWM minimum agar motor mulai berputar
#define MOTOR_RAMP_STEP 10     // percepatan per 20 ms

#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  #define MOTOR_PWM_BEGIN(pin, ch) ledcAttachChannel(pin, 1000, 8, ch)
  #define MOTOR_PWM_WRITE(pin, ch, duty) ledcWrite(pin, duty)
#else
  #define MOTOR_PWM_BEGIN(pin, ch) do { ledcSetup(ch, 1000, 8); ledcAttachPin(pin, ch); } while (0)
  #define MOTOR_PWM_WRITE(pin, ch, duty) ledcWrite(ch, duty)
#endif


void motorOutput(bool left, int pct) {
  const bool useRight = left ? MOTOR_SWAP_SIDES : !MOTOR_SWAP_SIDES;
  const int a = useRight ? MOTOR_R_A : MOTOR_L_A, b = useRight ? MOTOR_R_B : MOTOR_L_B;
  const int ch = useRight ? 2 : 0;
  if (left ? motorInvL : motorInvR) pct = -pct;
  const int duty = pct == 0 ? 0 : MOTOR_MIN_DUTY + (255 - MOTOR_MIN_DUTY) * abs(pct) / 100;
  const int da = pct > 0 ? duty : 0, db = pct < 0 ? duty : 0;
  // Seperti program kendaraan: matikan pin lawan dulu, baru nyalakan pin arah.
  if (pct >= 0) { MOTOR_PWM_WRITE(b, ch + 1, 0); MOTOR_PWM_WRITE(a, ch, da); }
  else          { MOTOR_PWM_WRITE(a, ch, 0);     MOTOR_PWM_WRITE(b, ch + 1, db); }
  motorDuty[ch] = da; motorDuty[ch + 1] = db;
}

void motorsStop() {      // berhenti seketika
  motorTargetL = motorTargetR = motorCurL = motorCurR = 0;
  motorCmdUntil = 0;
  motorMoving = false;
  motorOutput(true, 0); motorOutput(false, 0);
}

// Tugas pengaman terpisah: roda berhenti walau loop utama macet/tertunda.
void motorGuardTask(void*) {
  for (;;) {
    if (motorMoving && (long)(millis() - motorCmdUntil) > 0) motorsStop();
    vTaskDelay(pdMS_TO_TICKS(40));
  }
}

void motorSetup() {
  MOTOR_PWM_BEGIN(MOTOR_L_A, 0);
  MOTOR_PWM_BEGIN(MOTOR_L_B, 1);
  MOTOR_PWM_BEGIN(MOTOR_R_A, 2);
  MOTOR_PWM_BEGIN(MOTOR_R_B, 3);
  motorInvL = robotPrefs.getBool("invL", false);
  motorInvR = robotPrefs.getBool("invR", false);
  motorMaxPct = robotPrefs.getInt("motorMax", 60);
  motorsStop();
  xTaskCreate(motorGuardTask, "motorGuard", 2048, nullptr, 2, nullptr);
}

// x = belok (-100 kiri .. 100 kanan), y = maju/mundur (-100..100)
bool motorDriveFor(int x, int y, unsigned long holdMs) {
  if (!motorsEnabled || emergencyStopLatched || menuState != MENU_CLOSED) return false;
  x = constrain(x, -100, 100); y = constrain(y, -100, 100);
  int l = y + x, r = y - x;
  int m = max(abs(l), abs(r));
  if (m > 100) { l = l * 100 / m; r = r * 100 / m; }
  motorTargetL = l * motorMaxPct / 100;
  motorTargetR = r * motorMaxPct / 100;
  motorCmdUntil = millis() + holdMs;
  motorMoving = true;
  gazeX = constrain(x / 12, -8, 8); gazeY = 0; gazeHoldUntil = millis() + 400;
  wakeUp();
  return true;
}

bool motorDrive(int x, int y) { return motorDriveFor(x, y, 500); }

void motorUpdate() {
  static unsigned long last = 0;
  if (millis() - last < 20) return;
  last = millis();
  if (!motorsEnabled || emergencyStopLatched) { if (motorMoving) motorsStop(); return; }
  if (!motorMoving) return;
  motorCurL += constrain(motorTargetL - motorCurL, -MOTOR_RAMP_STEP, MOTOR_RAMP_STEP);
  motorCurR += constrain(motorTargetR - motorCurR, -MOTOR_RAMP_STEP, MOTOR_RAMP_STEP);
  motorOutput(true, motorCurL); motorOutput(false, motorCurR);
  if (motorDebug) {
    static unsigned long lastDebug = 0;
    if (millis() - lastDebug > 300) {
      lastDebug = millis();
      Serial.printf("[MOTOR] L=%d%% R=%d%% | IN1=%d IN2=%d IN3=%d IN4=%d\n",
                    motorCurL, motorCurR, motorDuty[0], motorDuty[1], motorDuty[2], motorDuty[3]);
    }
  }
  if (motorCurL == 0 && motorCurR == 0 && motorTargetL == 0 && motorTargetR == 0) motorMoving = false;
}

void motorRaw(int n) {      // n = 1..4 -> IN1..IN4, satu pin saja, 1 detik
  const int pin[] = {MOTOR_L_A, MOTOR_L_B, MOTOR_R_A, MOTOR_R_B};
  motorsStop();
  MOTOR_PWM_WRITE(pin[n - 1], n - 1, 140);
  delay(1000);
  MOTOR_PWM_WRITE(pin[n - 1], n - 1, 0);
}

void motorTest() {     // roda harus DIANGKAT dari lantai
  for (int side = 0; side < 2; side++) {
    for (int dir = 1; dir >= -1; dir -= 2) {
      motorOutput(side == 0, 40 * dir);
      delay(500);
      motorOutput(side == 0, 0);
      delay(250);
    }
  }
  motorsStop();
}

// ==========================================
// JELAJAH OTONOM: sensor jarak HC-SR04 di depan
// ==========================================
#define SONAR_TRIG 13
#define SONAR_ECHO 34     // pin input saja; ECHO HC-SR04 (5V) harus lewat pembagi tegangan

float readDistanceCm() {
  digitalWrite(SONAR_TRIG, LOW);  delayMicroseconds(3);
  digitalWrite(SONAR_TRIG, HIGH); delayMicroseconds(10);
  digitalWrite(SONAR_TRIG, LOW);
  unsigned long d = pulseIn(SONAR_ECHO, HIGH, 23000UL);   // maks sekitar 4 m
  return d == 0 ? -1.0f : d * 0.01715f;
}

void sonarSetup() {
  pinMode(SONAR_TRIG, OUTPUT);
  pinMode(SONAR_ECHO, INPUT);
  autoExplore = robotPrefs.getBool("autoexp", false);
}

enum : uint8_t { X_FWD, X_LOOK, X_BACK, X_TURN };
uint8_t xState = X_FWD;
unsigned long xEnd = 0, xUntil = 0, xLookUntil = 0, xNextCurious = 0, xLastRead = 0, xLastEcho = 0,
              xNextDrift = 0, xHitWindow = 0;
int xDrift = 0, xHits = 0, xSpin = 0, xTurnDir = 1;
float xDist = -1;
bool xWasHit = false;

void exploreStop(bool finished) {
  if (!exploreActive) return;
  exploreActive = false;
  motorsStop();
  if (finished) { setMsg("CAPEK, ISTIRAHAT"); buzzerSpeak(V_THANKS, 5); }
}

const char* exploreStart(int seconds) {
  if (!motorsEnabled) return "RODA NONAKTIF (kirim motoron)";
  if (emergencyStopLatched) return "E-STOP AKTIF";
  if (robotMode != MODE_AI) return "HARUS MODE AI";
  bool ok = false;
  for (int i = 0; i < 6 && !ok; i++) { float d = readDistanceCm(); ok = d >= 2 && d <= 400; delay(60); }
  if (!ok) return "SENSOR JARAK TIDAK TERBACA";
  const unsigned long now = millis();
  exploreActive = true;
  xEnd = now + seconds * 1000UL;
  xState = X_FWD; xHits = 0; xHitWindow = now; xLastEcho = now; xLastRead = 0;
  xNextCurious = now + random(6000, 14000);
  xNextDrift = now;
  currentExpression = HAPPY;
  wakeUp();
  return nullptr;
}

void exploreUpdate() {
  const unsigned long now = millis();
  if (!exploreActive) {      // jalan-jalan sendiri (hanya jika roda sudah diaktifkan manusia)
    static unsigned long nextAuto = 0;
    if (!autoExplore || motorMoving) return;
    if (nextAuto == 0) nextAuto = now + 60000UL;
    if (now < nextAuto) return;
    nextAuto = now + ((robotCharacter == 3 ? 300UL : 150UL) + random(0, 150)) * 1000UL;
    if (!motorsEnabled || emergencyStopLatched || robotMode != MODE_AI || menuState != MENU_CLOSED ||
        now < navUntil || buzzerTalking ||
        currentExpression == SLEEP || currentExpression == SLEEPY) return;
    if (exploreStart(90)) { setMsg("SENSOR JARAK?"); nextAuto = now + 600000UL; return; }
    setMsg("AYO JALAN-JALAN!");
    buzzerSpeak(V_HAPPY, 6);
    return;
  }

  if (!motorsEnabled || emergencyStopLatched || robotMode != MODE_AI) { exploreStop(false); return; }
  if ((long)(now - xEnd) >= 0) { exploreStop(true); return; }

  if (now - xLastRead >= 70) {
    xLastRead = now;
    xDist = readDistanceCm();
    if (xDist > 0) xLastEcho = now;
  }
  if (now - xLastEcho > 4000) {      // sensor lepas / ruang terlalu luas
    setMsg("SENSOR TIDAK TERBACA"); buzzerSpeak(V_SAD); exploreStop(false); return;
  }

  const uint8_t speedByCharacter[] = {70, 60, 85, 50};
  const int y = speedByCharacter[robotCharacter];
  const bool close_ = xDist > 0 && xDist < 35;

  switch (xState) {
    case X_FWD:
      if (close_) {
        if (now - xHitWindow > 10000UL) { xHits = 0; xHitWindow = now; }
        xHits++;
        xWasHit = true;
        xTurnDir = random(2) ? 1 : -1;
        xState = X_LOOK; xLookUntil = now + 350;
        buzzerSpeak(V_WOW, 2);
        motorDrive(0, 0);
      } else if (now >= xNextCurious) {      // berhenti sebentar karena penasaran
        xWasHit = false;
        xState = X_LOOK; xLookUntil = now + 1600;
        currentExpression = THINKING;
        gazeX = random(-8, 9); gazeHoldUntil = now + 1600;
        buzzerSpeak(V_THINK, 4);
        xNextCurious = now + random(8000, 20000);
        motorDrive(0, 0);
      } else {
        if (now >= xNextDrift) { xDrift = random(-18, 19); xNextDrift = now + random(2500, 5000); }
        motorDrive(xDrift, (xDist > 0 && xDist < 80) ? y * 6 / 10 : y);
      }
      break;
    case X_LOOK:
      motorDrive(0, 0);
      if (now >= xLookUntil) {
        if (!xWasHit) { currentExpression = HAPPY; xState = X_FWD; }
        else if (xHits >= 3) { xState = X_BACK; xUntil = now + 900; }
        else if (xDist > 0 && xDist < 22) { xState = X_BACK; xUntil = now + 500; }
        else { xState = X_TURN; xUntil = now + random(500, 1100); xSpin = 0; }
      }
      break;
    case X_BACK:      // belakang tidak punya sensor: mundur hanya sebentar
      motorDrive(0, -60);
      if (now >= xUntil) {
        xState = X_TURN; xSpin = 0;
        xUntil = now + (xHits >= 3 ? random(1400, 2000) : random(500, 1100));
        if (xHits >= 3) xHits = 0;
      }
      break;
    case X_TURN:
      motorDrive(xTurnDir * 70, 0);
      if (now >= xUntil) {
        if (xDist > 0 && xDist < 45) {
          if (++xSpin > 8) { setMsg("AKU TERJEBAK"); buzzerSpeak(V_SAD); exploreStop(false); return; }
          xUntil = now + 400;
        } else {
          xState = X_FWD;
        }
      }
      break;
  }
}


// Tingkah spontan: acak, tetapi bobotnya mengikuti karakter.
void spontaneousUpdate() {
  const unsigned long now = millis();
  if (!spontaneousEnabled || !personalityEnabled || !autoIdle || now < nextSpontaneous) return;
  // jeda dasar (detik) per karakter: ceria, penasaran, semangat, kalem
  const uint8_t pace[] = {14, 18, 12, 35};
  nextSpontaneous = now + (pace[robotCharacter] + random(0, pace[robotCharacter] * 2)) * 1000UL;

  if (robotMode != MODE_AI || imuCalibrating || emergencyStopLatched || emotionOverrideActive ||
      buzzerTalking || motorMoving || gestureBusy() || menuState != MENU_CLOSED || now < navUntil || currentExpression == SLEEP || currentExpression == SLEEPY) return;

  // bobot: lihat-lihat, penasaran, semangat, senandung, ngobrol, iseng
  const uint8_t weight[4][6] = {
    {10, 10, 25, 25, 20, 10},
    {25, 35,  5, 10, 15, 10},
    {10, 10, 45, 10, 15, 10},
    {40, 20,  5, 15, 15,  5},
  };
  int total = 0;
  for (int i = 0; i < 6; i++) total += weight[robotCharacter][i];
  int roll = random(total), act = 0;
  while (roll >= weight[robotCharacter][act]) roll -= weight[robotCharacter][act++];

  Expression face = NORMAL;
  const char* gesture = nullptr;
  const char* text = "";
  int syllables = 0;
  uint8_t mood = V_NORMAL;
  const int pick = random(4);

  if (act == 0) {
    gazeX = random(2) ? 8 : -8; gazeY = random(-3, 4); gazeHoldUntil = now + 2500;
    gesture = "peek";
  } else if (act == 1) {
    const char* t[] = {"APA ITU YA?", "HMM... MENARIK", "KENAPA BEGITU YA?", "AKU MAU TAHU!"};
    face = THINKING; gesture = "think"; text = t[pick]; mood = V_THINK; syllables = 4;
    gazeX = random(-8, 9); gazeY = -3; gazeHoldUntil = now + 3000;
  } else if (act == 2) {
    const char* t[] = {"AYO SEMANGAT!", "AKU SIAP!", "HARI YANG SERU!", "KITA PASTI BISA!"};
    face = HAPPY; gesture = "wave"; text = t[pick]; mood = V_HAPPY; syllables = 6;
  } else if (act == 3) {
    face = HAPPY; gesture = "nod"; text = "LA LA LA~"; mood = V_THANKS; syllables = random(8, 15);
  } else if (act == 4) {
    struct tm ti;
    const bool haveClock = getLocalClock(ti);
    if (haveClock && pick == 0) text = ti.tm_hour < 11 ? "SELAMAT PAGI!" : ti.tm_hour < 15 ? "SUDAH MAKAN SIANG?" : ti.tm_hour < 18 ? "SORE YANG ASYIK" : "SELAMAT MALAM";
    else if (pick == 1 && gnssReady) text = gnssDataValid ? "AKU TAHU LOKASIKU!" : "CARI SATELIT DULU";
    else if (pick == 2 && btConnected) text = "HALO, TEMAN!";
    else text = "JANGAN LUPA MINUM";
    face = THANKS; mood = V_NORMAL; syllables = 7;
  } else {
    const char* t[] = {"CILUK... BA!", "HEHEHE", "EH, APA TADI?", "TEBAK AKU!"};
    face = pick == 2 ? SURPRISED : BLINK; gesture = "shake"; text = t[pick]; mood = V_WOW; syllables = 3;
  }

  currentExpression = face;
  moodStart = now;
  personalityMoodUntil = now + 4000UL;   // setelah itu kembali normal
  if (text[0]) setMsg(text);
  if (syllables) buzzerSpeak(mood, syllables);
  // Gesture servo dihilangkan; Personality tetap mengubah OLED dan buzzer.
}

// Setiap perubahan ekspresi memberi respons suara singkat, seperti firmware sebelumnya.
void voiceFollow() {
  static Expression last = NORMAL;
  static unsigned long lastRing = 0;
  // Fitur panggilan otomatis tidak digunakan pada build v2.1.
  // lastRing dipertahankan untuk kompatibilitas struktur fungsi.
  (void)lastRing;
  if (currentExpression == last) return;
  last = currentExpression;
  const int8_t map_[] = {-1, V_THINK, V_SAD, -1, V_SLEEPY, V_HAPPY, V_WOW, V_SLEEPY, V_THANKS, V_ANGRY};
  if (!buzzerTalking && (int)last >= 0 && (int)last < (int)(sizeof(map_) / sizeof(map_[0])) && map_[last] >= 0)
    buzzerSpeak(map_[last]);
}

void drawScreen() {
  if (!oledReady) return;
  if (menuState != MENU_CLOSED) drawMenu();
  else drawFace();
}

void drawHeader(const char* title) {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.print(title);
  display.drawLine(0, 9, 127, 9, SSD1306_WHITE);
}

void drawLV(int y, const char* label, const String& value) {
  display.setCursor(0, y);
  display.print(label);
  display.setCursor(48, y);
  String v = value;
  if (v.length() > 13) v = v.substring(0, 13);
  display.print(v);
}

void drawMenu() {
  if (!oledReady) return;
  switch (menuState) {
    case MENU_LIST: {
      const int page = menuSelectedIndex / MENU_ITEMS_PER_PAGE;
      const int first = page * MENU_ITEMS_PER_PAGE;
      drawHeader("MENU UTAMA");
      for (int row = 0; row < MENU_ITEMS_PER_PAGE; ++row) {
        const int idx = first + row;
        if (idx >= MENU_ITEM_COUNT) break;
        const int y = 12 + row * 9;
        display.setCursor(0, y);
        display.print(idx == menuSelectedIndex ? "> " : "  ");
        display.print(menuItems[idx]);
      }
      display.setCursor(92, 56);
      display.print(String(page + 1) + "/" + String((MENU_ITEM_COUNT + MENU_ITEMS_PER_PAGE - 1) / MENU_ITEMS_PER_PAGE));
      display.display();
      break;
    }

    case MENU_WIFI:
      drawHeader("STATUS WI-FI");
      drawLV(13, "STATUS", wifiStateText());
      drawLV(22, "SSID", wifiIsConnected() ? liveSsid() : String("-"));
      drawLV(31, "IP", wifiIsConnected() ? liveIp() : String("-"));
      drawLV(40, "RSSI", wifiIsConnected() ? String(liveRssi()) + " dBm" : String("-"));
      drawLV(49, "URMK", urmkAppConnected() ? "ONLINE" : "OFFLINE");
      display.display();
      break;

    case MENU_DIAGNOSTIC:
      drawHeader("DIAGNOSTIK ROBOT");
      drawLV(12, "OLED", oledReady ? "OK" : "ERROR");
      drawLV(21, "WI-FI", wifiIsConnected() ? "CONNECTED" : (wifiConfigured ? "NO LINK" : "NOT SET"));
      drawLV(30, "PS4", btConnected ? "CONNECTED" : "DISCONNECTED");
      drawLV(39, "MPU6050", imuReady ? (imuCalibrating ? "CALIBRATING" : "OK") : "NOT FOUND");
      drawLV(48, "GNSS", gnssReady ? (gnssDataValid ? "FIX OK" : "WAIT FIX") : "NOT FOUND");
      display.setCursor(0, 57); display.print("L298N: NO FEEDBACK");
      display.display();
      break;

    case MENU_STATUS:
      drawHeader("SMART CAR STATUS");
      drawLV(13, "MODE",   modeName());
      drawLV(22, "PS4", btConnected ? "CONNECTED" : "WAITING");
      drawLV(31, "MOTOR", motorsEnabled ? "ON" : "OFF");
      drawLV(40, "SPEED", String(motorMaxPct) + "%");
      drawLV(49, "E-STOP", emergencyStopLatched ? "ACTIVE" : "READY");
      display.display();
      break;

    case MENU_IDENTITY:
      drawHeader(identityPage == 0 ? "IDENTITAS 1/2" : "KONEKSI 2/2");
      if (identityPage == 0) {
        drawLV(13, "NAMA", robotName);
        drawLV(22, "ID",   robotId);
        drawLV(31, "FW",   FIRMWARE);
        drawLV(40, "PROFIL", deviceProfile);
        drawLV(49, "CTRL", "PS4 / L298N");
      } else {
        drawLV(13, "WIFI", String(wifiStateText()));
        drawLV(22, "SSID", wifiIsConnected() ? liveSsid() : String("-"));
        drawLV(31, "IP",   wifiIsConnected() ? liveIp() : String("-"));
        drawLV(40, "RSSI", wifiIsConnected() ? String(liveRssi()) + " dBm" : String("-"));
        drawLV(49, "URMK", urmkAppConnected() ? "CONNECTED" : "DISCONNECTED");
      }
      display.display();
      break;

    case MENU_IMU:
      drawHeader("MPU6050 LIVE");
      if (!imuReady) {
        display.setCursor(0, 20); display.println("SENSOR TIDAK ADA");
        display.println("Cek SDA21 SCL22");
        display.println("VCC 3.3V / ADDR 68");
      } else {
        display.setCursor(0, 13); display.print("ARAH: "); display.print(imuOrientationText);
        display.setCursor(0, 24); display.print("AKTIVITAS: "); display.print(imuActivityText);
        drawLV(35, "PITCH", String(imuPitch, 1) + " deg");
        drawLV(45, "ROLL", String(imuRoll, 1) + " deg");
        display.setCursor(0, 56); display.print("GYRO "); display.print(imuMotionMagnitude, 0); display.print(" dps");
      }
      display.display();
      break;

    case MENU_CLOCK: {
      struct tm ti;
      bool haveTime = getLocalClock(ti);
      char head[22];
      if (haveTime) snprintf(head, sizeof(head), "JAM WIB %02d:%02d", ti.tm_hour, ti.tm_min);
      else snprintf(head, sizeof(head), "JAM WIB BELUM SYNC");
      drawHeader(head);
      if (haveTime) prayerRefresh(ti);
      if (!haveTime) {
        display.setCursor(0, 23); display.println("MENUNGGU NTP WIFI");
        display.println("Sambungkan Wi-Fi");
      } else if (!todayPrayer.valid) {
        display.setCursor(0, 23); display.println("WAKTU SHOLAT: -");
        display.println("TUNGGU GPS VALID");
        display.print("SAT: "); display.println(gnssSatellites);
      } else {
        drawLV(12, "SUBUH", formatPrayerMinute(todayPrayer.fajr));
        drawLV(22, "DZUHUR", formatPrayerMinute(todayPrayer.dhuhr));
        drawLV(32, "ASHAR", formatPrayerMinute(todayPrayer.asr));
        drawLV(42, "MAGHRIB", formatPrayerMinute(todayPrayer.maghrib));
        drawLV(52, "ISYA", formatPrayerMinute(todayPrayer.isha));
      }
      display.display();
      break;
    }

    case MENU_GPS:
      drawHeader("GNSS TEL0157 LIVE");
      if (!gnssReady) {
        display.setCursor(0,18); display.println("GNSS TIDAK TERDETEKSI");
        display.println("Cek I2C 0x20 / switch");
      } else {
        drawLV(13, "FIX*", gnssDataValid ? "DATA VALID" : "MENUNGGU");
        drawLV(23, "SAT", String(gnssSatellites));
        drawLV(33, "LAT", String(gnssLatitude,5));
        drawLV(43, "LON", String(gnssLongitude,5));
        drawLV(53, "LOCK", gnssLockEnabled ? (String("ON ")+String(gnssLockRadiusM,0)+"m") : "OFF");
      }
      display.display();
      break;

    case MENU_CONTROLS:
      drawHeader(controlsPage == 0 ? "TOMBOL PS4 1/2" : "TOMBOL PS4 2/2");
      if (controlsPage == 0) {
        display.setCursor(0, 12); display.println("STICK: MAJU / BELOK");
        display.setCursor(0, 21); display.println("L1: MOTOR ON / OFF");
        display.setCursor(0, 30); display.println("R1: SPEED / O: MODE AI");
        display.setCursor(0, 39); display.println("L2: PUTAR KIRI 180");
        display.setCursor(0, 48); display.println("R2: PUTAR KANAN 180");
        display.setCursor(0, 57); display.println("SHARE: E-STOP");
      } else {
        display.setCursor(0, 12); display.println("OPTIONS: BUKA MENU");
        display.setCursor(0, 21); display.println("OPTIONS TAHAN 2S: START");
        display.setCursor(0, 30); display.println("UP/DOWN: PILIH MENU");
        display.setCursor(0, 39); display.println("LEFT/RIGHT: HALAMAN");
        display.setCursor(0, 48); display.println("X / CROSS: BUKA MENU");
        display.setCursor(0, 57); display.println("KOTAK: KEMBALI / TUTUP");
      }
      display.display();
      break;

    case MENU_LEDS:
      drawHeader("INDIKATOR LED");
      display.setCursor(0, 13); display.println("MERAH : E-STOP AKTIF");
      display.setCursor(0, 25); display.println("HIJAU : PS4 TERHUBUNG");
      display.setCursor(0, 37); display.println("BIRU  : MOTOR ON");
      display.setCursor(0, 51); display.println("ON = NYALA / OFF = MATI");
      display.display();
      break;

    default: break;
  }
}
// ==========================================
// SETUP & LOOP
// ==========================================
void setup() {
  Serial.setRxBufferSize(1024);   // baris panjang dari aplikasi PC (harus sebelum begin)
  Serial.begin(115200);
  delay(300);

  pinMode(BUZZER_PIN, OUTPUT);
  BUZZ_BEGIN();
  BUZZ_TONE(0);
  buzzerReady = true;

  rgbInit();

  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.setClock(400000);          // OLED lebih cepat -> loop tidak lama tertahan
  oledReady = display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS);
  if (!oledReady) Serial.println("OLED TIDAK DITEMUKAN (program tetap jalan)");

  loadRobotIdentity();
  voiceEnabled = robotPrefs.getBool("voice", true);
  motorsEnabled = false;
  motorSetup();
  sonarSetup();
  {
    const long chip = strtol(robotId.substring(3, 7).c_str(), nullptr, 16);
    robotCharacter = robotPrefs.getUChar("karakter", chip % 4) % 4;
    voicePitch = 80 + (chip / 4) % 41;   // 80..120 persen
  }
  imuLoadOffsets();
  imuBegin();
  if (!imuReady) Serial.println("IMU MPU6050 TIDAK DITEMUKAN (program tetap jalan)");
  gpsInit();
  randomSeed(esp_random());

  pinMode(PS4_LED_PIN, OUTPUT);
  ps4LedReady = true;
  setPs4Indicator(false);
  pinMode(0, INPUT_PULLUP);
  setenv("TZ", "WIB-7", 1);
  tzset();
  btName = "PS4-BLUEPAD32";
  BP32.setup(&onPs4Connected, &onPs4Disconnected);
  BP32.enableVirtualDevice(false);
  Serial.println("BLUETOOTH: Bluepad32 menunggu stik PS4");

#if ENABLE_WIFI
  if (wifiConfigured) startWifiConnect();
#endif

  showBootAnimation();

  currentExpression = HAPPY;
  moodStart = millis();
  emotionPost(SURPRISED, EMO_INTERACTION, 2800UL, "SELAMAT DATANG!");
  personalityLastActivity = millis();
  personalityMoodUntil = 0;
  lastBlink = millis();

  // Motor tetap nonaktif sampai L1 ditekan atau motoron dikirim lewat USB.

  Serial.println();
  Serial.println("NARAYAN SMART CAR v2.4 PS4 CORE READY");
  Serial.print("ROBOT: "); Serial.print(robotName); Serial.print("  ID: "); Serial.println(robotId);
  Serial.println("MOTOR: L298N IN1=25 IN2=26 IN3=27 IN4=14");
  Serial.println("PS4: L1 motor on/off | R1 speed | L2 putar kiri 180 | R2 putar kanan 180 | SHARE E-STOP | OPTIONS menu/E-START | CROSS sapaan | CIRCLE mode");
  Serial.println("Ketik 'help' untuk daftar perintah.");
}

void loop() {
  processSerial();
#if ENABLE_WIFI
  updateWifi();
#endif
  rgbUpdate();
  imuUpdateCal();
  imuUpdateMotion();
  personalityUpdate();
  spontaneousUpdate();
  gpsUpdate();
  emotionGpsUpdate();
  emotionUpdate();
  voiceFollow();
  clockPrayerUpdate();
  buzzerUpdate();
  updateAnimation();

  ps4Update();
  turn180Update();
  exploreUpdate();
  motorUpdate();
  buttonUpdate();
  updateGoto();

  if (millis() - lastDisplay >= 100) {
    lastDisplay = millis();
    drawScreen();
  }
  delay(1);
}
