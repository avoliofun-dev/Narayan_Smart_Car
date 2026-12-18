
/*
  ==========================================
       AI ROBOT CORE v2.1
       FULLSCREEN FACE ENGINE
  ==========================================

  ESP32 DevKit V1 - 30 Pin
  OLED SSD1306 128x64 I2C

  SDA = GPIO 21
  SCL = GPIO 22
  I2C = 0x3C

  Libraries:
  Adafruit GFX
  Adafruit SSD1306
*/

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// DISPLAY
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define OLED_ADDRESS 0x3C

#define OLED_SDA 21
#define OLED_SCL 22

Adafruit_SSD1306 display(
  SCREEN_WIDTH,
  SCREEN_HEIGHT,
  &Wire,
  OLED_RESET
);

// ROBOT IDENTITY
const char* ROBOT_NAME = "NARAYAN";
const char* FIRMWARE = "CORE v2.1";

// EXPRESSIONS
enum Expression {
  NORMAL,
  HAPPY,
  SAD,
  ANGRY,
  CURIOUS,
  SLEEPY,
  THINKING
};

Expression currentExpression = NORMAL;

// SYSTEM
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

unsigned long nextBlink = 3000;

int thinkFrame = 0;

String serialBuffer = "";

// ==========================================
// BOOT SCREEN
// ==========================================

void showBootScreen() {

  display.clearDisplay();

  display.setTextColor(SSD1306_WHITE);

  display.setTextSize(2);
  display.setCursor(25, 5);
  display.print(ROBOT_NAME);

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

// ==========================================
// DRAW NORMAL EYE
// ==========================================

void drawNormalEye(int x, int y, bool closed) {

  if (closed) {

    display.drawLine(
      x, y + 12,
      x + 35, y + 12,
      SSD1306_WHITE
    );

    return;
  }

  display.fillRoundRect(
    x, y, 35, 32,
    11, SSD1306_WHITE
  );

  display.fillCircle(
    x + 17 + gazeX,
    y + 16 + gazeY,
    6,
    SSD1306_BLACK
  );
}

// ==========================================
// DRAW HAPPY EYE
// ==========================================

void drawHappyEyes() {

  display.drawLine(20, 37, 37, 19, SSD1306_WHITE);
  display.drawLine(37, 19, 55, 37, SSD1306_WHITE);

  display.drawLine(73, 37, 91, 19, SSD1306_WHITE);
  display.drawLine(91, 19, 108, 37, SSD1306_WHITE);
}

// ==========================================
// DRAW SAD EYE
// ==========================================

void drawSadEyes() {

  display.fillRoundRect(19, 22, 36, 23, 9, SSD1306_WHITE);
  display.fillRoundRect(73, 22, 36, 23, 9, SSD1306_WHITE);

  display.fillCircle(37 + gazeX, 34, 5, SSD1306_BLACK);
  display.fillCircle(91 + gazeX, 34, 5, SSD1306_BLACK);

  // Eyebrows
  display.drawLine(19, 12, 53, 22, SSD1306_WHITE);
  display.drawLine(75, 22, 109, 12, SSD1306_WHITE);
}

// ==========================================
// DRAW ANGRY EYE
// ==========================================

void drawAngryEyes() {

  display.fillRoundRect(19, 23, 36, 25, 7, SSD1306_WHITE);
  display.fillRoundRect(73, 23, 36, 25, 7, SSD1306_WHITE);

  // Angry eyebrows
  display.drawLine(18, 12, 55, 26, SSD1306_WHITE);
  display.drawLine(73, 26, 110, 12, SSD1306_WHITE);

  display.fillCircle(37 + gazeX, 34, 5, SSD1306_BLACK);
  display.fillCircle(91 + gazeX, 34, 5, SSD1306_BLACK);
}

// ==========================================
// DRAW CURIOUS EYES
// ==========================================

void drawCuriousEyes() {

  display.fillCircle(37, 29, 18, SSD1306_WHITE);
  display.fillCircle(91, 29, 18, SSD1306_WHITE);

  display.fillCircle(37 + gazeX, 29 + gazeY, 7, SSD1306_BLACK);
  display.fillCircle(91 + gazeX, 29 + gazeY, 7, SSD1306_BLACK);
}

// ==========================================
// DRAW SLEEPY EYES
// ==========================================

void drawSleepyEyes() {

  display.fillRoundRect(19, 25, 36, 18, 8, SSD1306_WHITE);
  display.fillRoundRect(73, 25, 36, 18, 8, SSD1306_WHITE);

  display.fillRect(19, 25, 36, 10, SSD1306_BLACK);
  display.fillRect(73, 25, 36, 10, SSD1306_BLACK);

  display.drawLine(19, 35, 55, 35, SSD1306_WHITE);
  display.drawLine(73, 35, 109, 35, SSD1306_WHITE);
}

// ==========================================
// DRAW THINKING EYES
// ==========================================

void drawThinkingEyes() {

  display.fillRoundRect(19, 20, 36, 32, 9, SSD1306_WHITE);
  display.fillRoundRect(73, 20, 36, 32, 9, SSD1306_WHITE);

  display.fillCircle(43, 26, 6, SSD1306_BLACK);
  display.fillCircle(97, 26, 6, SSD1306_BLACK);
}

// ==========================================
// DRAW MOUTH
// ==========================================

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

// ==========================================
// FACE RENDER ENGINE
// ==========================================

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

    case SAD:
      drawSadEyes();
      break;

    case ANGRY:
      drawAngryEyes();
      break;

    case CURIOUS:
      drawCuriousEyes();
      break;

    case SLEEPY:
      drawSleepyEyes();
      break;

    case THINKING:
      drawThinkingEyes();
      break;
  }

  drawMouth();

  // Thinking animation dots
  if (currentExpression == THINKING) {

    int position = (thinkFrame / 4) % 3;

    for (int i = 0; i < 3; i++) {

      int y = 8 - (i == position ? 4 : 0);

      display.fillCircle(
        50 + i * 14,
        y + 4,
        2,
        SSD1306_WHITE
      );
    }

    thinkFrame++;
  }

  // FULLSCREEN FACE
  display.display();
}

// ==========================================
// EXPRESSION COMMAND
// ==========================================

void handleCommand(String command) {

  command.trim();
  command.toLowerCase();

  if (command == "normal") {
    currentExpression = NORMAL;
    autoIdle = false;
  }

  else if (command == "happy") {
    currentExpression = HAPPY;
    autoIdle = false;
  }

  else if (command == "sad") {
    currentExpression = SAD;
    autoIdle = false;
  }

  else if (command == "angry") {
    currentExpression = ANGRY;
    autoIdle = false;
  }

  else if (command == "curious") {
    currentExpression = CURIOUS;
    autoIdle = false;
  }

  else if (command == "sleepy") {
    currentExpression = SLEEPY;
    autoIdle = false;
  }

  else if (command == "think") {
    currentExpression = THINKING;
    autoIdle = false;
  }

  else if (command == "lookleft") {
    currentExpression = NORMAL;
    gazeX = -8;
    gazeY = 0;
    autoIdle = false;
  }

  else if (command == "lookright") {
    currentExpression = NORMAL;
    gazeX = 8;
    gazeY = 0;
    autoIdle = false;
  }

  else if (command == "center") {
    gazeX = 0;
    gazeY = 0;
  }

  else if (command == "idle") {

    autoIdle = true;
    currentExpression = NORMAL;
    gazeX = 0;
    gazeY = 0;

    lastIdle = millis();
    moodStart = millis();
  }

  else if (command == "help") {

    Serial.println("normal, happy, sad, angry");
    Serial.println("curious, sleepy, think");
    Serial.println("lookleft, lookright, center");
    Serial.println("idle, help");
    return;
  }

  else {
    Serial.println("UNKNOWN COMMAND");
    return;
  }

  Serial.print("EXPRESSION: ");
  Serial.println(command);
}

// ==========================================
// SERIAL ENGINE
// ==========================================

void processSerial() {

  while (Serial.available()) {

    char c = Serial.read();

    if (c == '\n' || c == '\r') {

      if (serialBuffer.length() > 0) {
        handleCommand(serialBuffer);
        serialBuffer = "";
      }

    } else if (serialBuffer.length() < 40) {

      serialBuffer += c;
    }
  }
}

// ==========================================
// ANIMATION ENGINE
// ==========================================

void updateAnimation() {

  unsigned long now = millis();

  // Random blink
  if (!blinking && now - lastBlink >= nextBlink) {

    blinking = true;
    blinkStart = now;
  }

  if (blinking && now - blinkStart >= 150) {

    blinking = false;
    lastBlink = now;
    nextBlink = random(2200, 5000);
  }

  // Idle gaze
  if (autoIdle && now - lastGaze >= 1800) {

    lastGaze = now;

    gazeX = random(-3, 4);
    gazeY = random(-1, 2);
  }

  // Idle expression
  if (autoIdle && now - lastIdle >= 7000) {

    lastIdle = now;
    moodStart = now;

    int mood = random(0, 4);

    switch (mood) {

      case 0:
        currentExpression = NORMAL;
        break;

      case 1:
        currentExpression = HAPPY;
        break;

      case 2:
        currentExpression = CURIOUS;
        break;

      case 3:
        currentExpression = SLEEPY;
        break;
    }
  }

  // Restore normal expression
  if (autoIdle &&
      currentExpression != NORMAL &&
      now - moodStart >= 3500) {

    currentExpression = NORMAL;
  }
}

// ==========================================
// SETUP
// ==========================================

void setup() {

  Serial.begin(115200);
  Serial.setTimeout(30);

  randomSeed(micros());

  Wire.begin(OLED_SDA, OLED_SCL);

  if (!display.begin(
    SSD1306_SWITCHCAPVCC,
    OLED_ADDRESS
  )) {

    Serial.println("OLED ERROR");

    while (true) {
      delay(1000);
    }
  }

  display.clearDisplay();
  display.display();

  Serial.println();
  Serial.println("==========================");
  Serial.println(" AI ROBOT CORE v2.1");
  Serial.println(" FULLSCREEN FACE ENGINE");
  Serial.println("==========================");

  showBootScreen();

  delay(2500);

  currentExpression = NORMAL;

  lastBlink = millis();
  lastIdle = millis();
  lastGaze = millis();
  moodStart = millis();

  Serial.println("SYSTEM READY");
  Serial.println("FACE ENGINE ACTIVE");
  Serial.println("TYPE HELP FOR COMMANDS");
}

// ==========================================
// MAIN LOOP
// ==========================================

void loop() {

  processSerial();

  updateAnimation();

  if (millis() - lastFrame >= 80) {

    lastFrame = millis();

    drawFace();
  }
}
