
/*
  ==========================================
       AI ROBOT CORE v2.0
       ROBOT FACE ENGINE
  ==========================================

  Hardware:
  ESP32 DevKit V1 30 Pin
  OLED SSD1306 128x64 I2C

  SDA = GPIO 21
  SCL = GPIO 22
  I2C = 0x3C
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
const char* FIRMWARE = "FACE ENGINE 2.0";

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

bool autoIdle = true;
bool blinking = false;

int gazeX = 0;
int gazeY = 0;

unsigned long lastBlink = 0;
unsigned long blinkStart = 0;
unsigned long lastFrame = 0;
unsigned long lastIdle = 0;
unsigned long lastGaze = 0;

unsigned long nextBlink = 2500;
int thinkFrame = 0;

// DISPLAY SETTINGS
const int LEFT_EYE_X = 25;
const int RIGHT_EYE_X = 77;
const int EYE_Y = 21;
const int EYE_W = 27;
const int EYE_H = 25;

// =================================
// DRAW EYES
// =================================

void drawEye(int x, int y, int pupilX, int pupilY,
             bool closed, bool wide) {

  if (closed) {
    display.drawLine(
      x + 2, y + 12,
      x + EYE_W - 2, y + 12,
      SSD1306_WHITE
    );
    return;
  }

  int height = wide ? 27 : EYE_H;

  display.fillRoundRect(
    x, y, EYE_W, height,
    7, SSD1306_WHITE
  );

  // Pupils
  display.fillCircle(
    x + EYE_W / 2 + pupilX,
    y + height / 2 + pupilY,
    wide ? 5 : 4,
    SSD1306_BLACK
  );

  // Eye highlight
  display.fillCircle(
    x + EYE_W / 2 + pupilX - 2,
    y + height / 2 + pupilY - 2,
    1,
    SSD1306_WHITE
  );
}

// =================================
// DRAW MOUTH
// =================================

void drawMouth() {

  switch (currentExpression) {

    case HAPPY:
      display.drawLine(54, 47, 59, 52, SSD1306_WHITE);
      display.drawLine(59, 52, 68, 52, SSD1306_WHITE);
      display.drawLine(68, 52, 73, 47, SSD1306_WHITE);
      break;

    case SAD:
      display.drawLine(55, 51, 62, 46, SSD1306_WHITE);
      display.drawLine(62, 46, 70, 46, SSD1306_WHITE);
      display.drawLine(70, 46, 74, 51, SSD1306_WHITE);
      break;

    case ANGRY:
      display.drawLine(56, 49, 72, 49, SSD1306_WHITE);
      break;

    case CURIOUS:
      display.drawCircle(64, 49, 3, SSD1306_WHITE);
      break;

    case SLEEPY:
      display.drawLine(57, 50, 71, 50, SSD1306_WHITE);
      break;

    case THINKING:
      display.drawCircle(65, 49, 2, SSD1306_WHITE);
      break;

    default:
      display.drawLine(56, 49, 72, 49, SSD1306_WHITE);
      break;
  }
}

// =================================
// DRAW EYEBROWS
// =================================

void drawEyebrows() {

  if (currentExpression == ANGRY) {

    display.drawLine(25, 17, 51, 22, SSD1306_WHITE);
    display.drawLine(77, 22, 103, 17, SSD1306_WHITE);

  }

  if (currentExpression == SAD) {

    display.drawLine(26, 16, 50, 20, SSD1306_WHITE);
    display.drawLine(78, 20, 102, 16, SSD1306_WHITE);

  }

  if (currentExpression == CURIOUS) {

    display.drawLine(27, 14, 50, 12, SSD1306_WHITE);
    display.drawLine(78, 12, 101, 14, SSD1306_WHITE);

  }
}

// =================================
// DRAW THINKING ANIMATION
// =================================

void drawThinking() {

  int position = (thinkFrame / 4) % 3;

  for (int i = 0; i < 3; i++) {

    int y = 43 - (i == position ? 4 : 0);

    display.fillCircle(
      106 + (i * 7),
      y,
      2,
      SSD1306_WHITE
    );
  }

  thinkFrame++;
}

// =================================
// EXPRESSION RENDERER
// =================================

void drawFace() {

  display.clearDisplay();

  // HEADER
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(2, 2);
  display.print("NARAYAN AI");

  display.setCursor(91, 2);
  display.print("V2.0");

  display.drawLine(0, 12, 127, 12, SSD1306_WHITE);

  bool closed = blinking;

  if (currentExpression == SLEEPY) {
    closed = closed || ((millis() / 900) % 3 == 0);
  }

  bool wide = currentExpression == CURIOUS;

  int pupilX = gazeX;
  int pupilY = gazeY;

  if (currentExpression == THINKING) {
    pupilX = 5;
    pupilY = -3;
  }

  if (currentExpression == SAD) {
    pupilY = 3;
  }

  if (currentExpression == ANGRY) {
    pupilY = -2;
  }

  drawEye(
    LEFT_EYE_X,
    EYE_Y,
    pupilX,
    pupilY,
    closed,
    wide
  );

  drawEye(
    RIGHT_EYE_X,
    EYE_Y,
    pupilX,
    pupilY,
    closed,
    wide
  );

  drawEyebrows();
  drawMouth();

  if (currentExpression == THINKING) {
    drawThinking();
  }

  // FOOTER
  display.drawLine(0, 55, 127, 55, SSD1306_WHITE);

  display.setCursor(2, 57);

  switch (currentExpression) {

    case NORMAL:
      display.print("READY");
      break;

    case HAPPY:
      display.print("HAPPY");
      break;

    case SAD:
      display.print("SAD");
      break;

    case ANGRY:
      display.print("ANGRY");
      break;

    case CURIOUS:
      display.print("CURIOUS");
      break;

    case SLEEPY:
      display.print("SLEEPY");
      break;

    case THINKING:
      display.print("THINKING");
      break;
  }

  display.display();
}

// =================================
// COMMAND HANDLER
// =================================

void handleCommand(String command) {

  command.trim();
  command.toLowerCase();

  Serial.print("COMMAND: ");
  Serial.println(command);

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
    gazeX = -5;
    gazeY = 0;
    autoIdle = false;
  }

  else if (command == "lookright") {
    gazeX = 5;
    gazeY = 0;
    autoIdle = false;
  }

  else if (command == "idle") {
    autoIdle = true;
    currentExpression = NORMAL;
    gazeX = 0;
    gazeY = 0;
  }

  else if (command == "help") {

    Serial.println("normal, happy, sad, angry");
    Serial.println("curious, sleepy, think");
    Serial.println("lookleft, lookright, idle");
  }

  else {
    Serial.println("UNKNOWN COMMAND");
  }
}

// =================================
// SERIAL INPUT
// =================================

void processSerial() {

  if (Serial.available()) {

    String command = Serial.readStringUntil('\n');

    handleCommand(command);
  }
}

// =================================
// ANIMATION ENGINE
// =================================

void updateAnimation() {

  unsigned long now = millis();

  // Random blinking
  if (!blinking && now - lastBlink >= nextBlink) {

    blinking = true;
    blinkStart = now;
  }

  if (blinking && now - blinkStart >= 150) {

    blinking = false;
    lastBlink = now;
    nextBlink = random(2200, 5000);
  }

  // Automatic gaze movement
  if (autoIdle && now - lastGaze >= 1800) {

    lastGaze = now;

    gazeX = random(-3, 4);
    gazeY = random(-1, 2);
  }

  // Idle personality
  if (autoIdle && now - lastIdle >= 7000) {

    lastIdle = now;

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

  // Restore normal after idle mood
  if (autoIdle && currentExpression != NORMAL &&
      now - lastIdle >= 3500) {

    currentExpression = NORMAL;
  }
}

// =================================
// SETUP
// =================================

void setup() {

  Serial.begin(115200);
  Serial.setTimeout(30);

  randomSeed(analogRead(34) + micros());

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
  Serial.println("======================");
  Serial.println(" AI ROBOT CORE v2.0");
  Serial.println(" ROBOT FACE ENGINE");
  Serial.println("======================");

  Serial.println("ROBOT: NARAYAN");
  Serial.println("DISPLAY: CONNECTED");
  Serial.println("SYSTEM: READY");

  Serial.println();
  Serial.println("Type HELP for commands");

  lastBlink = millis();
  lastIdle = millis();
  lastGaze = millis();
}

// =================================
// MAIN LOOP
// =================================

void loop() {

  processSerial();

  updateAnimation();

  if (millis() - lastFrame >= 80) {

    lastFrame = millis();

    drawFace();
  }
}