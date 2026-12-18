// =============================
//
// esp32 integrasi dengan oled menampilkan data stik ps4 jika terhubung
//
// ============================


#include <Bluepad32.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ======================================
// OLED CONFIGURATION
// ======================================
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

// ======================================
// BLUETOOTH CONTROLLER
// ======================================
ControllerPtr myControllers[BP32_MAX_GAMEPADS];

bool oledReady = false;
bool screenDirty = true;

char controllerName[32] = "NONE";

uint16_t controllerVID = 0;
uint16_t controllerPID = 0;

unsigned long lastDisplay = 0;

// ======================================
// CONTROLLER CONNECTION
// ======================================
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

      Serial.println();
      Serial.println("======================");
      Serial.println("CONTROLLER CONNECTED!");
      Serial.print("Model: ");
      Serial.println(controllerName);

      Serial.printf(
        "VID: 0x%04X PID: 0x%04X\n",
        controllerVID,
        controllerPID
      );

      Serial.println("======================");

      screenDirty = true;
      break;
    }
  }
}

// ======================================
// CONTROLLER DISCONNECTED
// ======================================
void onDisconnectedController(ControllerPtr ctl) {

  for (int i = 0; i < BP32_MAX_GAMEPADS; i++) {

    if (myControllers[i] == ctl) {

      myControllers[i] = nullptr;

      Serial.println();
      Serial.println("CONTROLLER DISCONNECTED!");

      strcpy(controllerName, "NONE");

      controllerVID = 0;
      controllerPID = 0;

      screenDirty = true;
      break;
    }
  }
}

// ======================================
// OLED DISPLAY
// ======================================
void updateOLED() {

  if (!oledReady) return;

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  display.setCursor(0, 0);
  display.println("BLUEPAD32 DIAGNOSTIC");

  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);

  ControllerPtr ctl = nullptr;

  for (int i = 0; i < BP32_MAX_GAMEPADS; i++) {

    if (myControllers[i] != nullptr &&
        myControllers[i]->isConnected()) {

      ctl = myControllers[i];
      break;
    }
  }

  if (ctl == nullptr) {

    display.setCursor(0, 20);
    display.println("STATUS: WAITING");

    display.setCursor(0, 34);
    display.println("PS4 NOT CONNECTED");

    display.setCursor(0, 48);
    display.println("Hold SHARE + PS");

  } else {

    // Controller terhubung
    display.setCursor(0, 13);
    display.println("STATUS: CONNECTED");

    display.setCursor(0, 23);
    display.print("MODEL: ");
    display.println(controllerName);

    display.setCursor(0, 33);
    display.printf(
      "VID:%04X PID:%04X",
      controllerVID,
      controllerPID
    );

    uint16_t buttons = ctl->buttons();

    display.setCursor(0, 43);
    display.printf(
      "A:%d B:%d X:%d Y:%d",
      ctl->a(),
      ctl->b(),
      ctl->x(),
      ctl->y()
    );

    display.setCursor(0, 53);

    display.printf(
      "LX:%d LY:%d",
      ctl->axisX(),
      ctl->axisY()
    );

    display.setCursor(78, 53);

    bool inputActive =
      buttons != 0 ||
      ctl->dpad() != 0 ||
      abs(ctl->axisX()) > 80 ||
      abs(ctl->axisY()) > 80 ||
      abs(ctl->axisRX()) > 80 ||
      abs(ctl->axisRY()) > 80;

    display.print(
      inputActive ? "INPUT!" : "READY"
    );
  }

  display.display();
}

// ======================================
// PROCESS CONTROLLER
// ======================================
void processControllers() {

  for (int i = 0; i < BP32_MAX_GAMEPADS; i++) {

    ControllerPtr ctl = myControllers[i];

    if (ctl &&
        ctl->isConnected() &&
        ctl->isGamepad()) {

      uint16_t buttons = ctl->buttons();

      static uint16_t previousButtons[BP32_MAX_GAMEPADS] = {0};

      static uint8_t previousDpad[BP32_MAX_GAMEPADS] = {0};

      uint8_t dpad = ctl->dpad();

      // Cetak jika tombol berubah
      if (buttons != previousButtons[i] ||
          dpad != previousDpad[i]) {

        Serial.println("----------------------");

        Serial.print("Controller Index: ");
        Serial.println(ctl->index());

        Serial.printf(
          "BUTTONS: 0x%04X\n",
          buttons
        );

        Serial.printf(
          "DPAD: 0x%02X\n",
          dpad
        );

        Serial.printf(
          "A:%d B:%d X:%d Y:%d\n",
          ctl->a(),
          ctl->b(),
          ctl->x(),
          ctl->y()
        );

        previousButtons[i] = buttons;
        previousDpad[i] = dpad;

        screenDirty = true;
      }

      // Deteksi gerakan analog
      static int oldAxisX[BP32_MAX_GAMEPADS] = {0};
      static int oldAxisY[BP32_MAX_GAMEPADS] = {0};

      if (abs(ctl->axisX() - oldAxisX[i]) > 20 ||
          abs(ctl->axisY() - oldAxisY[i]) > 20) {

        oldAxisX[i] = ctl->axisX();
        oldAxisY[i] = ctl->axisY();

        screenDirty = true;
      }
    }
  }
}

// ======================================
// SETUP
// ======================================
void setup() {

  Serial.begin(115200);

  delay(500);

  Serial.println();
  Serial.println("ESP32 PS4 DIAGNOSTIC");
  Serial.println("====================");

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
    display.setCursor(10, 25);
    display.println("STARTING BLUETOOTH");
    display.display();

    Serial.println("OLED: OK");

  } else {

    Serial.println("OLED: ERROR");
  }

  // Bluepad32 information
  Serial.printf(
    "Bluepad32 Firmware: %s\n",
    BP32.firmwareVersion()
  );

  const uint8_t* addr = BP32.localBdAddress();

  Serial.printf(
    "ESP32 BT Address: %02X:%02X:%02X:%02X:%02X:%02X\n",
    addr[0], addr[1], addr[2],
    addr[3], addr[4], addr[5]
  );

  // Start Bluetooth
  BP32.setup(
    &onConnectedController,
    &onDisconnectedController
  );

  Serial.println();
  Serial.println("BLUETOOTH READY");
  Serial.println("Waiting for PS4...");
  Serial.println("Hold SHARE + PS");

  screenDirty = true;
}

// ======================================
// MAIN LOOP
// ======================================
void loop() {

  // Update Bluetooth
  BP32.update();

  // Read controller
  processControllers();

  // Refresh OLED
  if (screenDirty ||
      millis() - lastDisplay >= 150) {

    updateOLED();

    lastDisplay = millis();
    screenDirty = false;
  }

  delay(10);
}