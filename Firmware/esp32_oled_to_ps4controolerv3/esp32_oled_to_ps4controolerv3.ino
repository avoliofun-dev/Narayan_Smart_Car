// =============================
//
// esp32 integrasi dengan oled menampilkan data stik ps4 jika terhubung

// simulasi ber
// Komponen	GPIO ESP32
// Relay depan kiri	16
// Relay depan kanan	17
// Relay belakang kiri	18
// Relay belakang kanan	19
// OLED SDA	21
// OLED SCL	22
// simulaskan kita memprogram mobil, ada 4 relay, depan 2, belakang 2, relai simulasikan sebagai lampu sen untuk mobil,
// saya bisa mengarahkan mobil dengan analog bisa kanan atau kiri, jika maju relay 2 depan akan hidup, jika mundur relay belakang akan hidup,
// jika kekiri relai kanan akan hidup depan belakang, dan jika kekiri relai kiri depan belakang akan hidup.
// jika stik belom terhubung semua relay menyala, jika esp terhubung relay akan mati
// ============================

#include <Bluepad32.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ==========================================
// OLED CONFIGURATION
// ==========================================
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define OLED_ADDRESS 0x3C

Adafruit_SSD1306 display(
  SCREEN_WIDTH, SCREEN_HEIGHT,
  &Wire, OLED_RESET
);

bool oledReady = false;

// ==========================================
// L298N MOTOR DRIVER
// ==========================================
#define IN1 25
#define IN2 26
#define IN3 27
#define IN4 14

// ENA dan ENB menggunakan jumper bawaan
// Kecepatan motor = 100%

// ==========================================
// 4 RELAY
// ==========================================
#define RELAY_FL 16
#define RELAY_FR 17
#define RELAY_RL 18
#define RELAY_RR 19

#define RELAY_ON  LOW
#define RELAY_OFF HIGH

// ==========================================
// BLUETOOTH PS4
// ==========================================
ControllerPtr myControllers[BP32_MAX_GAMEPADS];

char controllerName[32] = "NONE";

unsigned long lastDisplay = 0;
unsigned long lastSerial = 0;

// ==========================================
// CAR STATE
// ==========================================
bool relayFL = false;
bool relayFR = false;
bool relayRL = false;
bool relayRR = false;

String carDirection = "STOP";

// ==========================================
// MOTOR CONTROL
// ==========================================

void motorStop() {

  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);

  digitalWrite(IN3, LOW);
  digitalWrite(IN4, LOW);
}

void motorForward() {

  // Motor kiri maju
  digitalWrite(IN1, HIGH);
  digitalWrite(IN2, LOW);

  // Motor kanan maju
  digitalWrite(IN3, HIGH);
  digitalWrite(IN4, LOW);
}

void motorBackward() {

  // Motor kiri mundur
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, HIGH);

  // Motor kanan mundur
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, HIGH);
}

// ==========================================
// RELAY CONTROL
// ==========================================
void setRelay(bool fl, bool fr, bool rl, bool rr) {

  relayFL = fl;
  relayFR = fr;
  relayRL = rl;
  relayRR = rr;

  digitalWrite(RELAY_FL, fl ? RELAY_ON : RELAY_OFF);
  digitalWrite(RELAY_FR, fr ? RELAY_ON : RELAY_OFF);
  digitalWrite(RELAY_RL, rl ? RELAY_ON : RELAY_OFF);
  digitalWrite(RELAY_RR, rr ? RELAY_ON : RELAY_OFF);
}

void allRelayON() {
  setRelay(true, true, true, true);
}

void allRelayOFF() {
  setRelay(false, false, false, false);
}

// ==========================================
// CONTROLLER CONNECTED
// ==========================================
void onConnectedController(ControllerPtr ctl) {

  for (int i = 0; i < BP32_MAX_GAMEPADS; i++) {

    if (myControllers[i] == nullptr) {

      myControllers[i] = ctl;

      ControllerProperties properties =
        ctl->getProperties();

      snprintf(
        controllerName,
        sizeof(controllerName),
        "%s",
        ctl->getModelName().c_str()
      );

      Serial.println("======================");
      Serial.println("PS4 CONNECTED!");
      Serial.println(controllerName);

      Serial.printf(
        "VID:%04X PID:%04X\n",
        properties.vendor_id,
        properties.product_id
      );

      // Saat terhubung:
      motorStop();
      allRelayOFF();

      break;
    }
  }
}

// ==========================================
// CONTROLLER DISCONNECTED
// ==========================================
void onDisconnectedController(ControllerPtr ctl) {

  for (int i = 0; i < BP32_MAX_GAMEPADS; i++) {

    if (myControllers[i] == ctl) {

      myControllers[i] = nullptr;

      strcpy(controllerName, "NONE");

      Serial.println("PS4 DISCONNECTED!");

      // Motor wajib berhenti
      motorStop();

      // Sesuai permintaan: semua relay ON
      allRelayON();

      carDirection = "DISCONNECTED";

      break;
    }
  }
}

// ==========================================
// GET CONTROLLER
// ==========================================
ControllerPtr getController() {

  for (int i = 0; i < BP32_MAX_GAMEPADS; i++) {

    ControllerPtr ctl = myControllers[i];

    if (ctl != nullptr &&
        ctl->isConnected() &&
        ctl->isGamepad()) {

      return ctl;
    }
  }

  return nullptr;
}

// ==========================================
// CAR MOVEMENT
// ==========================================
void controlCar(ControllerPtr ctl) {

  if (ctl == nullptr) {

    motorStop();
    allRelayON();

    carDirection = "DISCONNECTED";

    return;
  }

  int x = ctl->axisX();
  int y = ctl->axisY();

  const int DEADZONE = 100;

  bool forward  = y < -DEADZONE;
  bool backward = y > DEADZONE;

  bool left  = x < -DEADZONE;
  bool right = x > DEADZONE;

  // =====================================
  // MOTOR MOVEMENT
  // =====================================

  if (forward) {

    motorForward();

  }
  else if (backward) {

    motorBackward();

  }
  else {

    motorStop();
  }

  // =====================================
  // RELAY INDICATOR
  // =====================================

  bool fl = false;
  bool fr = false;
  bool rl = false;
  bool rr = false;

  // Lampu depan
  if (forward) {
    fl = true;
    fr = true;
  }

  // Lampu belakang
  if (backward) {
    rl = true;
    rr = true;
  }

  // Belok kiri
  if (left) {
    fl = true;
    rl = true;
  }

  // Belok kanan
  if (right) {
    fr = true;
    rr = true;
  }

  setRelay(fl, fr, rl, rr);

  // =====================================
  // DIRECTION STATUS
  // =====================================

  if (forward && left)
    carDirection = "FORWARD LEFT";

  else if (forward && right)
    carDirection = "FORWARD RIGHT";

  else if (backward && left)
    carDirection = "BACK LEFT";

  else if (backward && right)
    carDirection = "BACK RIGHT";

  else if (forward)
    carDirection = "FORWARD";

  else if (backward)
    carDirection = "BACKWARD";

  else if (left)
    carDirection = "LEFT";

  else if (right)
    carDirection = "RIGHT";

  else
    carDirection = "STOP";
}

// ==========================================
// OLED DASHBOARD
// ==========================================
void updateOLED() {

  if (!oledReady) return;

  display.clearDisplay();

  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  display.setCursor(0, 0);
  display.println("VOLIO RC CAR SYSTEM");

  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);

  ControllerPtr ctl = getController();

  if (ctl == nullptr) {

    display.setCursor(0, 17);
    display.println("PS4: DISCONNECTED");

    display.setCursor(0, 29);
    display.println("MOTOR: STOP");

    display.setCursor(0, 42);
    display.println("ALL RELAYS: ON");

    display.setCursor(0, 54);
    display.println("WAITING PS4...");

  } else {

    display.setCursor(0, 13);
    display.println("PS4: CONNECTED");

    display.setCursor(0, 24);
    display.print("DIR: ");
    display.println(carDirection);

    display.setCursor(0, 35);
    display.printf(
      "X:%d Y:%d",
      ctl->axisX(),
      ctl->axisY()
    );

    display.setCursor(0, 47);
    display.printf(
      "FL:%d FR:%d RL:%d RR:%d",
      relayFL,
      relayFR,
      relayRL,
      relayRR
    );

    display.setCursor(0, 57);
    display.println("MOTOR: ACTIVE/READY");
  }

  display.display();
}

// ==========================================
// SERIAL MONITOR
// ==========================================
void printStatus() {

  Serial.print("DIRECTION: ");
  Serial.print(carDirection);

  Serial.print(" | RELAY FL:");
  Serial.print(relayFL);

  Serial.print(" FR:");
  Serial.print(relayFR);

  Serial.print(" RL:");
  Serial.print(relayRL);

  Serial.print(" RR:");
  Serial.println(relayRR);
}

// ==========================================
// SETUP
// ==========================================
void setup() {

  Serial.begin(115200);

  delay(500);

  Serial.println();
  Serial.println("VOLIO RC CAR");
  Serial.println("========================");

  // Motor pins
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);

  // Relay pins
  pinMode(RELAY_FL, OUTPUT);
  pinMode(RELAY_FR, OUTPUT);
  pinMode(RELAY_RL, OUTPUT);
  pinMode(RELAY_RR, OUTPUT);

  // Initial state
  motorStop();
  allRelayON();

  // OLED
  Wire.begin(21, 22);

  if (display.begin(
    SSD1306_SWITCHCAPVCC,
    OLED_ADDRESS
  )) {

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

  // Bluetooth
  Serial.printf(
    "Bluepad32: %s\n",
    BP32.firmwareVersion()
  );

  BP32.setup(
    &onConnectedController,
    &onDisconnectedController
  );

  Serial.println("BLUETOOTH READY");
  Serial.println("WAITING PS4...");

  updateOLED();
}

// ==========================================
// MAIN LOOP
// ==========================================
void loop() {

  BP32.update();

  ControllerPtr ctl = getController();

  controlCar(ctl);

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