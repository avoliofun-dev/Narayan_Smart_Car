
/*
  ==========================================
       VOLIOFUN RC V1.1
       ESP32 + PS4 + L298N
  ==========================================

  Motor KIRI  : IN1=25, IN2=26
  Motor KANAN : IN3=27, IN4=14

  ENA / ENB   : Jumper terpasang
  PWM         : 1000 Hz, 8 bit

  Bluetooth   : Bluepad32
*/

#include <Bluepad32.h>

// ---------- PIN MOTOR ----------

#define IN1 25
#define IN2 26
#define IN3 27
#define IN4 14

#define LEFT_INVERT  false
#define RIGHT_INVERT false

#define PWM_FREQ 1000
#define PWM_BITS 8

// ---------- PENGATURAN ----------

#define DEADZONE 40
#define MAX_PWM 200

#define DATA_TIMEOUT 300
#define RAMP_STEP 8

#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3

  #define PWM_BEGIN(pin, ch) ledcAttach(pin, PWM_FREQ, PWM_BITS)
  #define PWM_WRITE(pin, ch, duty) ledcWrite(pin, duty)

#else

  #define PWM_BEGIN(pin, ch) do { \
    ledcSetup(ch, PWM_FREQ, PWM_BITS); \
    ledcAttachPin(pin, ch); \
  } while (0)

  #define PWM_WRITE(pin, ch, duty) ledcWrite(ch, duty)

#endif

// ---------- CONTROLLER ----------

ControllerPtr controllers[BP32_MAX_GAMEPADS];

unsigned long lastPacketMillis = 0;
unsigned long lastRampMillis = 0;
unsigned long lastPrintMillis = 0;

int targetLeft = 0;
int targetRight = 0;

int actualLeft = 0;
int actualRight = 0;

bool controllerReady = false;

// ==========================================
// MOTOR
// ==========================================

void setMotor(bool left, int dir, int duty) {

  if (left ? LEFT_INVERT : RIGHT_INVERT)
    dir = -dir;

  int a = left ? IN1 : IN3;
  int b = left ? IN2 : IN4;

  int ca = left ? 0 : 2;
  int cb = left ? 1 : 3;

  duty = constrain(duty, 0, 255);

  PWM_WRITE(a, ca, dir > 0 ? duty : 0);
  PWM_WRITE(b, cb, dir < 0 ? duty : 0);
}

void stopAll() {

  setMotor(true, 0, 0);
  setMotor(false, 0, 0);

  targetLeft = 0;
  targetRight = 0;

  actualLeft = 0;
  actualRight = 0;
}

void applyMotor(int left, int right) {

  setMotor(true,
    left > 0 ? 1 : left < 0 ? -1 : 0,
    abs(left));

  setMotor(false,
    right > 0 ? 1 : right < 0 ? -1 : 0,
    abs(right));
}

// ==========================================
// SOFT START / SOFT STOP
// ==========================================

int approachValue(int current, int target) {

  if (current < target)
    return min(current + RAMP_STEP, target);

  if (current > target)
    return max(current - RAMP_STEP, target);

  return current;
}

void updateMotorRamp() {

  if (millis() - lastRampMillis < 10)
    return;

  lastRampMillis = millis();

  actualLeft = approachValue(actualLeft, targetLeft);
  actualRight = approachValue(actualRight, targetRight);

  applyMotor(actualLeft, actualRight);
}

// ==========================================
// CONTROLLER CONNECT
// ==========================================

void onConnectedController(ControllerPtr ctl) {

  for (int i = 0; i < BP32_MAX_GAMEPADS; i++) {

    if (controllers[i] == nullptr) {

      controllers[i] = ctl;

      Serial.println();
      Serial.println("PS4 TERHUBUNG!");

      ControllerProperties p = ctl->getProperties();

      Serial.printf(
        "VID: 0x%04X | PID: 0x%04X\n",
        p.vendor_id,
        p.product_id
      );

      Serial.println("VOLIOFUN SIAP");
      return;
    }
  }

  Serial.println("Slot controller penuh!");
}

// ==========================================
// CONTROLLER DISCONNECT
// ==========================================

void onDisconnectedController(ControllerPtr ctl) {

  for (int i = 0; i < BP32_MAX_GAMEPADS; i++) {

    if (controllers[i] == ctl) {

      controllers[i] = nullptr;

      stopAll();

      controllerReady = false;

      Serial.println("PS4 TERPUTUS!");
      Serial.println("MOTOR STOP!");
      return;
    }
  }
}

// ==========================================
// PS4 ANALOG
// ==========================================

void readController(ControllerPtr ctl) {

  int throttle = -ctl->axisY();
  int steering = ctl->axisX();

  // Deadzone
  if (abs(throttle) < DEADZONE)
    throttle = 0;

  if (abs(steering) < DEADZONE)
    steering = 0;

  // Differential drive
  int left = throttle + steering;
  int right = throttle - steering;

  // Normalisasi
  int maximum = max(abs(left), abs(right));

  if (maximum > 512) {

    left = left * 512 / maximum;
    right = right * 512 / maximum;
  }

  // PWM
  targetLeft = map(left, -512, 512, -MAX_PWM, MAX_PWM);
  targetRight = map(right, -512, 512, -MAX_PWM, MAX_PWM);

  controllerReady = true;

  Serial.printf(
    "THR:%4d | STR:%4d | L:%4d | R:%4d\n",
    throttle,
    steering,
    targetLeft,
    targetRight
  );
}

// ==========================================
// SETUP
// ==========================================

void setup() {

  Serial.begin(115200);

  const int pins[] = {IN1, IN2, IN3, IN4};

  for (int i = 0; i < 4; i++) {

    pinMode(pins[i], OUTPUT);
    digitalWrite(pins[i], LOW);

    PWM_BEGIN(pins[i], i);
  }

  stopAll();

  Serial.println();
  Serial.println("================================");
  Serial.println("       VOLIOFUN RC V1.1");
  Serial.println("================================");

  Serial.println("Initializing Bluetooth...");

  BP32.setup(
    &onConnectedController,
    &onDisconnectedController
  );

  BP32.enableNewBluetoothConnections(true);

  Serial.println("BLUETOOTH READY");
  Serial.println("Menunggu stik PS4...");
}

// ==========================================
// MAIN LOOP
// ==========================================

void loop() {

  bool updated = BP32.update();

  if (updated) {

    for (int i = 0; i < BP32_MAX_GAMEPADS; i++) {

      ControllerPtr ctl = controllers[i];

      if (ctl &&
          ctl->isConnected() &&
          ctl->hasData() &&
          ctl->isGamepad()) {

        readController(ctl);

        lastPacketMillis = millis();
      }
    }
  }

  // Pengaman data timeout
  if (controllerReady &&
      millis() - lastPacketMillis > DATA_TIMEOUT) {

    targetLeft = 0;
    targetRight = 0;

    controllerReady = false;

    Serial.println("WARNING: DATA TIMEOUT!");
  }

  // Tidak ada controller
  bool connected = false;

  for (int i = 0; i < BP32_MAX_GAMEPADS; i++) {

    if (controllers[i] &&
        controllers[i]->isConnected()) {

      connected = true;
      break;
    }
  }

  if (!connected) {
    stopAll();
  } else {
    updateMotorRamp();
  }

  delay(10);
}