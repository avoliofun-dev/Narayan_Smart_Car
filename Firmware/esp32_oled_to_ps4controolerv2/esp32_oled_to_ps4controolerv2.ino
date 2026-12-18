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
  SCREEN_WIDTH,
  SCREEN_HEIGHT,
  &Wire,
  OLED_RESET
);

bool oledReady = false;

// ==========================================
// RELAY PIN CONFIGURATION
// ==========================================
#define RELAY_FRONT_LEFT   16
#define RELAY_FRONT_RIGHT  17
#define RELAY_REAR_LEFT    18
#define RELAY_REAR_RIGHT   19

// Relay module aktif LOW
#define RELAY_ON  LOW
#define RELAY_OFF HIGH

// ==========================================
// BLUETOOTH CONTROLLER
// ==========================================
ControllerPtr myControllers[BP32_MAX_GAMEPADS];

char controllerName[32] = "NONE";

uint16_t controllerVID = 0;
uint16_t controllerPID = 0;

unsigned long lastDisplay = 0;

// ==========================================
// CAR STATE
// ==========================================
bool relayFL = false;
bool relayFR = false;
bool relayRL = false;
bool relayRR = false;

String carDirection = "STOP";

// ==========================================
// RELAY CONTROL
// ==========================================
void setRelay(
  bool fl,
  bool fr,
  bool rl,
  bool rr
) {

  relayFL = fl;
  relayFR = fr;
  relayRL = rl;
  relayRR = rr;

  digitalWrite(RELAY_FRONT_LEFT,
    fl ? RELAY_ON : RELAY_OFF);

  digitalWrite(RELAY_FRONT_RIGHT,
    fr ? RELAY_ON : RELAY_OFF);

  digitalWrite(RELAY_REAR_LEFT,
    rl ? RELAY_ON : RELAY_OFF);

  digitalWrite(RELAY_REAR_RIGHT,
    rr ? RELAY_ON : RELAY_OFF);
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

      controllerVID = properties.vendor_id;
      controllerPID = properties.product_id;

      Serial.println("========================");
      Serial.println("PS4 CONNECTED!");
      Serial.println(controllerName);

      Serial.printf(
        "VID:%04X PID:%04X\n",
        controllerVID,
        controllerPID
      );

      // Stik terhubung = relay mati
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

      controllerVID = 0;
      controllerPID = 0;

      Serial.println("PS4 DISCONNECTED!");

      // Stik terputus = semua relay hidup
      allRelayON();

      break;
    }
  }
}

// ==========================================
// GET CONNECTED CONTROLLER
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
// CAR MOVEMENT CONTROL
// ==========================================
void controlCar(ControllerPtr ctl) {

  if (ctl == nullptr) {
    carDirection = "WAITING";
    allRelayON();
    return;
  }

  int x = ctl->axisX();
  int y = ctl->axisY();

  const int DEADZONE = 100;

  bool forward  = y < -DEADZONE;
  bool backward = y > DEADZONE;
  bool left     = x < -DEADZONE;
  bool right    = x > DEADZONE;

  bool fl = false;
  bool fr = false;
  bool rl = false;
  bool rr = false;

  // MAJU
  if (forward) {
    fl = true;
    fr = true;
  }

  // MUNDUR
  if (backward) {
    rl = true;
    rr = true;
  }

  // BELOK KIRI
  if (left) {
    fl = true;
    rl = true;
  }

  // BELOK KANAN
  if (right) {
    fr = true;
    rr = true;
  }

  // Tentukan arah untuk OLED
  if (forward && left) {
    carDirection = "FORWARD LEFT";
  }
  else if (forward && right) {
    carDirection = "FORWARD RIGHT";
  }
  else if (backward && left) {
    carDirection = "BACK LEFT";
  }
  else if (backward && right) {
    carDirection = "BACK RIGHT";
  }
  else if (forward) {
    carDirection = "FORWARD";
  }
  else if (backward) {
    carDirection = "BACKWARD";
  }
  else if (left) {
    carDirection = "LEFT";
  }
  else if (right) {
    carDirection = "RIGHT";
  }
  else {
    carDirection = "STOP";
  }

  setRelay(fl, fr, rl, rr);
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

    display.setCursor(0, 14);
    display.println("PS4: DISCONNECTED");

    display.setCursor(0, 27);
    display.println("ALL RELAYS: ON");

    display.setCursor(0, 42);
    display.println("WAITING CONTROLLER");

  } else {

    display.setCursor(0, 13);
    display.print("PS4: CONNECTED ");

    display.setCursor(0, 23);
    display.print("MODEL: ");
    display.println(controllerName);

    display.setCursor(0, 34);
    display.print("DIR: ");
    display.println(carDirection);

    display.setCursor(0, 46);

    display.print("FL:");
    display.print(relayFL);
    display.print(" FR:");
    display.print(relayFR);

    display.print(" RL:");
    display.print(relayRL);
    display.print(" RR:");
    display.println(relayRR);

    display.setCursor(0, 56);
    display.printf(
      "X:%d Y:%d",
      ctl->axisX(),
      ctl->axisY()
    );
  }

  display.display();
}

// ==========================================
// SERIAL MONITOR
// ==========================================
void printRelayStatus() {

  Serial.print("DIRECTION: ");
  Serial.print(carDirection);

  Serial.print(" | FL:");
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
  Serial.println("VOLIO RC CAR SYSTEM");
  Serial.println("===================");

  // Relay setup
  pinMode(RELAY_FRONT_LEFT, OUTPUT);
  pinMode(RELAY_FRONT_RIGHT, OUTPUT);
  pinMode(RELAY_REAR_LEFT, OUTPUT);
  pinMode(RELAY_REAR_RIGHT, OUTPUT);

  // Default semua ON
  allRelayON();

  // OLED initialization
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

  // Bluetooth information
  Serial.printf(
    "Bluepad32: %s\n",
    BP32.firmwareVersion()
  );

  const uint8_t* addr = BP32.localBdAddress();

  Serial.printf(
    "BT ADDRESS: %02X:%02X:%02X:%02X:%02X:%02X\n",
    addr[0], addr[1], addr[2],
    addr[3], addr[4], addr[5]
  );

  // Bluetooth start
  BP32.setup(
    &onConnectedController,
    &onDisconnectedController
  );

  Serial.println("BLUETOOTH READY");
  Serial.println("WAITING FOR PS4...");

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

  delay(10);
}
