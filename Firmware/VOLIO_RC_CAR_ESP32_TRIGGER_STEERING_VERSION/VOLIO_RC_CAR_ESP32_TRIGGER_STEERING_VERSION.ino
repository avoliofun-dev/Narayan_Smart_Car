// =====================================================================
// VOLIO RC CAR - ESP32 UTAMA (mobil)
//
// Kontrol : PS4 via Bluepad32
// Display : OLED SSD1306 (SDA 21, SCL 22)
// Motor   : L298N (IN1 25, IN2 26, IN3 27, IN4 14)  -> ENA/ENB jumper
// Relay   : FL 16, FR 17, RL 18, RR 19 (aktif LOW) = lampu/sen
// Stasiun : ESP32 lain (Volio_Station.ino) sebagai TERMINAL & TUJUAN.
//           Mobil mengukur kekuatan sinyal (RSSI) WiFi tiap stasiun.
//
// TOMBOL
//   R2          : maju (tahan) + analog kiri/kanan untuk steering
//   L2          : mundur (tahan) + analog kiri/kanan untuk steering
//   Analog saja : pivot putar kanan/kiri
//   Segitiga   : kembali ke TERMINAL utama via navigasi otomatis
//   L1 / R1     : sen kiri / sen kanan (toggle)
//   Lingkaran   : STOP DARURAT (batal otomatis -> manual)
//   Options     : buka/tutup menu
//   Share       : layar daftar sinyal stasiun
//   Di menu     : D-pad atas/bawah = pilih, X = OK, Kotak = batal/tutup
// Menggerakkan stik saat mode otomatis = ambil alih ke manual.
// =====================================================================

#include <Bluepad32.h>
#include <Wire.h>
#include <WiFi.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ==========================================
// TUNING (sesuaikan di lapangan)
// ==========================================
#define DEADZONE          100     // zona mati stik untuk manual
#define OVERRIDE_AXIS     350     // stik > ini saat auto = ambil alih
#define STEER_WITH_MOTOR  true    // true = belok menggunakan motor

// Kalibrasi arah motor:
// Jika motor berputar terbalik terhadap perintah maju, ubah flag motor tersebut ke true.
#define LEFT_MOTOR_INVERT  false
#define RIGHT_MOTOR_INVERT false

#define MENU_MASK   MISC_BUTTON_HOME   // tombol Options. Kalau tidak bereaksi,
#define SHARE_MASK  MISC_BUTTON_BACK   // lihat log "MISC: 0x...." di Serial lalu ganti

#define UTURN_MS          900     // durasi putar balik (kalibrasi!)
#define TURN_MS           350     // durasi belok koreksi saat auto
#define ARRIVE_RSSI       -45     // RSSI >= ini dianggap sampai (dBm)
#define NAV_TICK_MS       600     // interval evaluasi arah saat auto
#define WORSE_DB          2       // turun >= ini dianggap menjauh
#define LOST_MS           4000    // stasiun dianggap hilang bila tak terlihat
#define TRANSIT_WAIT_MS   5000    // berhenti di titik transit
#define ARRIVE_END_MS     2500    // berhenti di titik akhir
#define SCAN_INTERVAL_MS  300
#define SCAN_CHANNEL      1       // harus sama dengan channel softAP stasiun
#define RSSI_ALPHA        0.4f    // penghalusan RSSI (0..1)

// ==========================================
// OLED
// ==========================================
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define OLED_ADDRESS 0x3C

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
bool oledReady = false;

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

enum MenuState { MENU_CLOSED, MENU_MAIN, MENU_DEST, MENU_VERSION };
MenuState menuState = MENU_CLOSED;
int menuCursor = 0;

bool showSignal = false;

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
void setMotorLeft(int speed) {
  if (LEFT_MOTOR_INVERT) speed = -speed;

  if (speed > 0) {
    digitalWrite(IN1, HIGH);
    digitalWrite(IN2, LOW);
  } else if (speed < 0) {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, HIGH);
  } else {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
  }
}

void setMotorRight(int speed) {
  if (RIGHT_MOTOR_INVERT) speed = -speed;

  if (speed > 0) {
    digitalWrite(IN3, HIGH);
    digitalWrite(IN4, LOW);
  } else if (speed < 0) {
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, HIGH);
  } else {
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, LOW);
  }
}

void drive(int l, int r) {
  setMotorLeft(l);
  setMotorRight(r);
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
  route[0] = idx;
  routeLen = 1;
  routeIdx = 0;
  beginAuto();
}

void startTour() {
  // Tujuan 1..N lalu kembali ke terminal
  routeLen = 0;
  for (int i = 1; i < NUM_STATIONS && routeLen < 7; i++) route[routeLen++] = i;
  route[routeLen++] = 0;
  routeIdx = 0;
  beginAuto();
}

void cancelAuto() {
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
  fFwd   = forwardHeld;
  fBack  = reverseHeld && !forwardHeld;
  fLeft  = x < -DEADZONE;
  fRight = x >  DEADZONE;

  // Trigger R2 = maju; L2 = mundur. Analog X mengarahkan.
  // Analog tanpa trigger = pivot di tempat.
  if (forwardHeld && !reverseHeld) {
    if (fLeft)       drive(0, 1);  // maju sambil arah kiri
    else if (fRight) drive(1, 0);  // maju sambil arah kanan
    else             drive(1, 1);
  } else if (reverseHeld && !forwardHeld) {
    if (fLeft)       drive(0, -1); // mundur sambil arah kiri
    else if (fRight) drive(-1, 0); // mundur sambil arah kanan
    else             drive(-1, -1);
  } else if (!forwardHeld && !reverseHeld) {
    if (fLeft)       pivotLeft();
    else if (fRight) pivotRight();
    else             motorStop();
  } else {
    // Jika R2 dan L2 ditekan bersamaan, berhenti aman.
    fFwd = fBack = false;
    motorStop();
  }
}

// ==========================================
// PUTAR BALIK
// ==========================================
void startUturn() {
  uturning = true;
  uturnEnd = millis() + UTURN_MS;
  setMsg("PUTAR BALIK");
}

// ==========================================
// MENU
// ==========================================
const char* mainItems[] = {"MODE MANUAL", "MODE OTOMATIS", "ARAHKAN KE...", "VERSI PROGRAM"};
const int MAIN_COUNT = 4;
const char* PROGRAM_VERSION = "VOLIO RC v2.0";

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
  menuState = MENU_CLOSED;
  motorStop();
  setMsg("STOP DARURAT");
}

void menuHandle(uint32_t pressed) {
  if (pressed & B_SQUARE) {
    if (menuState == MENU_DEST) { menuState = MENU_MAIN; menuCursor = 2; }
    else closeMenu();
    return;
  }

  int count = menuCount();
  if (pressed & B_UP)   menuCursor = (menuCursor + count - 1) % count;
  if (pressed & B_DOWN) menuCursor = (menuCursor + 1) % count;

  if (pressed & B_X) {
    if (menuState == MENU_MAIN) {
      if (menuCursor == 0) {                 // manual
        cancelAuto();
        setMsg("MODE MANUAL");
        closeMenu();
      } else if (menuCursor == 1) {          // otomatis
        if (routeLen > 0 && navState != NAV_IDLE) {
          mode = MODE_AUTO;
          setMsg("LANJUT OTOMATIS");
          closeMenu();
        } else {                             // belum ada tujuan
          menuState = MENU_DEST;
          menuCursor = 0;
        }
      } else if (menuCursor == 2) {          // pilih tujuan
        menuState = MENU_DEST;
        menuCursor = 0;
      } else {                            // versi program
        menuState = MENU_VERSION;
        menuCursor = 0;
      }
    } else if (menuState == MENU_DEST) {
      if (menuCursor < NUM_STATIONS) startRoute(menuCursor);
      else startTour();
      uturning = false;
      setMsg("OTOMATIS AKTIF");
      closeMenu();
    }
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
      uturning = false;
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
  if (pressed & B_CIRCLE) emergencyStop();
  if (pressed & B_SHARE)  showSignal = !showSignal;
  if (pressed & B_TRIANGLE) {
    uturning = false;
    startRoute(0);
    setMsg("KEMBALI TERMINAL");
  }

  if (pressed & B_MENU) {
    if (menuState == MENU_CLOSED) { menuState = MENU_MAIN; menuCursor = 0; }
    else closeMenu();
    pressed &= ~(B_X | B_SQUARE | B_UP | B_DOWN);   // jangan dobel proses
  }

  // --- menu terbuka: mobil berhenti ---
  if (menuState == MENU_VERSION) {
    if (pressed & (B_X | B_SQUARE)) menuState = MENU_MAIN;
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

  // --- lampu ---
  if (pressed & B_L1) { senL = !senL; if (senL) senR = false; }
  if (pressed & (B_R1)) { senR = !senR; if (senR) senL = false; }

  // --- ambil alih manual ---
  bool stickActive = (abs(x) > OVERRIDE_AXIS) || (abs(y) > OVERRIDE_AXIS);
  if (stickActive && (mode == MODE_AUTO || uturning)) {
    cancelAuto();
    uturning = false;
    setMsg("MANUAL (STIK)");
  }

  // --- pilih sumber gerak ---
  if (uturning) {
    if (now >= uturnEnd) {
      uturning = false;
      motorStop();
      navResume();
    } else {
      pivotRight();           // putar di tempat (arah kanan)
      fRight = true;
    }
  } else if (mode == MODE_AUTO) {
    navUpdate();
  } else {
    manualDrive(x, y, (cur & B_R2) != 0, (cur & B_L2) != 0);
  }

  computeDirection();
  updateRelays();
}

// ==========================================
// OLED
// ==========================================
void drawMenu() {
  display.setCursor(0, 0);
  display.println(menuState == MENU_MAIN ? "MENU X=OK []=BATAL" : "TUJUAN X=OK []=BACK");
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
      bool active = (i == 0 && mode == MODE_MANUAL) || (i == 1 && mode == MODE_AUTO);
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

  snprintf(line, sizeof(line), "VOLIO | %s", mode == MODE_AUTO ? "OTOMATIS" : "MANUAL");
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
  else display.println("OPT=MENU SHR=SINYAL TRI=TERM");
}

void updateOLED() {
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
    display.println("VOLIO RC CAR ESP32");
    display.setCursor(0, 52);
    display.println("X / [] UNTUK KEMBALI");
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
  Serial.printf("MODE:%s DIR:%s NAV:%s | FL:%d FR:%d RL:%d RR:%d",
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
void setup() {
  Serial.begin(115200);
  delay(500);

  Serial.println();
  Serial.println("VOLIO RC CAR - NAVIGASI");
  Serial.println("========================");
  Serial.printf("Motor inversion - LEFT:%s RIGHT:%s\n",
                LEFT_MOTOR_INVERT ? "ON" : "OFF",
                RIGHT_MOTOR_INVERT ? "ON" : "OFF");

  pinMode(IN1, OUTPUT); pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT); pinMode(IN4, OUTPUT);

  pinMode(RELAY_FL, OUTPUT); pinMode(RELAY_FR, OUTPUT);
  pinMode(RELAY_RL, OUTPUT); pinMode(RELAY_RR, OUTPUT);

  motorStop();
  allRelayON();   // belum ada stik = semua relay ON

  Wire.begin(21, 22);
  if (display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
    oledReady = true;
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(15, 25);
    display.println("VOLIO RC CAR");
    display.display();
    Serial.println("OLED: OK");
  } else {
    Serial.println("OLED ERROR!");
  }

  // WiFi hanya untuk scan stasiun
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();

  Serial.printf("Bluepad32: %s\n", BP32.firmwareVersion());
  BP32.setup(&onConnectedController, &onDisconnectedController);

  Serial.println("BLUETOOTH READY");
  Serial.println("WAITING PS4...");

  updateOLED();
}

// ==========================================
// LOOP
// ==========================================
void loop() {
  BP32.update();
  scanLoop();

  ControllerPtr ctl = getController();

  if (ctl != nullptr) {
    processController(ctl);
  } else {
    // Failsafe
    motorStop();
    allRelayON();
    carDirection = "DISCONNECTED";
  }

  if (millis() - lastDisplay >= 150) {
    updateOLED();
    lastDisplay = millis();
  }

  if (millis() - lastSerial >= 500) {
    printStatus();
    lastSerial = millis();
  }

  delay(10);
}
