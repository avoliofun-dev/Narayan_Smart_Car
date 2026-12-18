
/*
  ==========================================
       AI ROBOT CORE v1.0
       ESP32 DevKit V1 + OLED SSD1306
  ==========================================

  Board : ESP32 DevKit V1 (30 Pin)
  OLED  : 0.96 Inch 128x64 I2C
  SDA   : GPIO 21
  SCL   : GPIO 22
  I2C   : 0x3C
*/

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// OLED configuration
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define OLED_ADDRESS 0x3C

// I2C pins
#define OLED_SDA 21
#define OLED_SCL 22

Adafruit_SSD1306 display(
  SCREEN_WIDTH,
  SCREEN_HEIGHT,
  &Wire,
  OLED_RESET
);

// Robot identity
const char* ROBOT_NAME = "NARAYAN";
const char* FIRMWARE_VERSION = "CORE v1.0";

// System state
enum RobotState {
  BOOTING,
  READY,
  THINKING
};

RobotState robotState = BOOTING;

// Animation
unsigned long previousBlink = 0;
unsigned long previousFrame = 0;

bool eyesClosed = false;

const unsigned long BLINK_INTERVAL = 3500;
const unsigned long FRAME_INTERVAL = 100;

// Draw robot eyes
void drawEyes(bool closed) {

  if (closed) {
    display.drawLine(28, 34, 52, 34, SSD1306_WHITE);
    display.drawLine(76, 34, 100, 34, SSD1306_WHITE);
  } else {
    // Left eye
    display.fillRoundRect(
      28, 23, 25, 20, 7, SSD1306_WHITE
    );

    // Right eye
    display.fillRoundRect(
      75, 23, 25, 20, 7, SSD1306_WHITE
    );

    // Pupils
    display.fillCircle(40, 33, 4, SSD1306_BLACK);
    display.fillCircle(87, 33, 4, SSD1306_BLACK);
  }
}

// Draw mouth
void drawMouth() {

  display.drawLine(55, 48, 60, 51, SSD1306_WHITE);
  display.drawLine(60, 51, 68, 51, SSD1306_WHITE);
  display.drawLine(68, 51, 73, 48, SSD1306_WHITE);
}

// Draw status text
void drawStatus() {

  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(2, 56);

  switch (robotState) {

    case BOOTING:
      display.print("SYSTEM: BOOTING");
      break;

    case READY:
      display.print("SYSTEM: READY");
      break;

    case THINKING:
      display.print("SYSTEM: THINKING");
      break;
  }
}

// Main display
void drawRobot() {

  display.clearDisplay();

  // Header
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(2, 2);
  display.print("AI ROBOT CORE");

  display.setCursor(91, 2);
  display.print("V1.0");

  display.drawLine(0, 12, 127, 12, SSD1306_WHITE);

  // Face
  drawEyes(eyesClosed);
  drawMouth();

  // Footer
  display.drawLine(0, 54, 127, 54, SSD1306_WHITE);
  drawStatus();

  display.display();
}

// Boot screen
void showBootScreen() {

  display.clearDisplay();

  display.setTextColor(SSD1306_WHITE);

  display.setTextSize(1);
  display.setCursor(20, 12);
  display.print("INITIALIZING");

  display.setTextSize(2);
  display.setCursor(14, 29);
  display.print("AI ROBOT");

  display.setTextSize(1);
  display.setCursor(37, 52);
  display.print("CORE v1.0");

  display.display();
}

// Initialization
void setup() {

  Serial.begin(115200);

  delay(500);

  Serial.println();
  Serial.println("========================");
  Serial.println(" AI ROBOT CORE v1.0");
  Serial.println("========================");

  // Initialize I2C
  Wire.begin(OLED_SDA, OLED_SCL);

  // Initialize OLED
  if (!display.begin(
    SSD1306_SWITCHCAPVCC,
    OLED_ADDRESS
  )) {

    Serial.println("ERROR: OLED NOT FOUND");

    while (true) {
      delay(1000);
    }
  }

  Serial.println("OLED: CONNECTED");
  Serial.println("ROBOT: NARAYAN");
  Serial.println("FIRMWARE: CORE v1.0");

  showBootScreen();

  delay(2000);

  robotState = READY;

  Serial.println("SYSTEM: READY");
  Serial.println("AI ROBOT CORE STARTED");
}

// Main loop
void loop() {

  unsigned long currentTime = millis();

  // Automatic blinking
  if (currentTime - previousBlink >= BLINK_INTERVAL) {

    previousBlink = currentTime;
    eyesClosed = true;

  }

  // Reopen eyes after short blink
  static unsigned long blinkStart = 0;

  if (eyesClosed && blinkStart == 0) {
    blinkStart = currentTime;
  }

  if (eyesClosed && currentTime - blinkStart >= 150) {

    eyesClosed = false;
    blinkStart = 0;

  }

  // Refresh display
  if (currentTime - previousFrame >= FRAME_INTERVAL) {

    previousFrame = currentTime;

    drawRobot();

  }

}
