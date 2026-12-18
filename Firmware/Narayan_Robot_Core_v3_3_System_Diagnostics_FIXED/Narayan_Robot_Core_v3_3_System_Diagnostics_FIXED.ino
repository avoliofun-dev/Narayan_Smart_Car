
/*
  ==========================================
       NARAYAN AI ROBOT CORE v3.3
       SYSTEM DIAGNOSTICS + LOCAL MEMORY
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
#include <Preferences.h>
#include <esp_system.h>  // ESP-IDF reset reason API for Arduino-ESP32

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

// DEVICE IDENTITY — STAGE 3.1
// PERMANENT LOCAL MEMORY — STAGE 3.2
const char* DEFAULT_ROBOT_NAME = "NARAYAN";
const char* FIRMWARE = "CORE v3.3";
const char* PREF_NAMESPACE = "narayan";
const char* DEFAULT_PROFILE = "standard";

String robotName = DEFAULT_ROBOT_NAME;
String robotId = "";
String deviceProfile = DEFAULT_PROFILE;
bool savedAutoIdle = true;
uint32_t bootCount = 0;
String lastResetReason = "UNKNOWN";
Preferences robotPrefs;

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
// DEVICE IDENTITY ENGINE — STAGE 3.1
// ==========================================

void buildRobotId() {
  // Stable hardware identity derived from the ESP32 eFuse MAC address.
  uint64_t chipId = ESP.getEfuseMac();
  char idBuffer[20];
  snprintf(idBuffer, sizeof(idBuffer), "NR-%04X%08X",
           (uint16_t)(chipId >> 32), (uint32_t)chipId);
  robotId = String(idBuffer);
}

void loadRobotIdentity() {
  // Open NVS namespace. Data remains available after power loss/restart.
  robotPrefs.begin(PREF_NAMESPACE, false);

  robotName = robotPrefs.getString("robot_name", DEFAULT_ROBOT_NAME);
  robotName.trim();

  if (robotName.length() == 0) {
    robotName = DEFAULT_ROBOT_NAME;
    robotPrefs.putString("robot_name", robotName);
  }

  // Stage 3.1 identity is derived from the ESP32 eFuse MAC.
  buildRobotId();

  // Keep a copy of the identity in NVS for diagnostics and consistency checks.
  String storedId = robotPrefs.getString("device_id", "");
  if (storedId != robotId) {
    robotPrefs.putString("device_id", robotId);
  }

  // Persistent user configuration.
  deviceProfile = robotPrefs.getString("profile", DEFAULT_PROFILE);
  if (deviceProfile.length() == 0) {
    deviceProfile = DEFAULT_PROFILE;
    robotPrefs.putString("profile", deviceProfile);
  }

  savedAutoIdle = robotPrefs.getBool("auto_idle", true);
  autoIdle = savedAutoIdle;

  // Stage 3.3: count each successful firmware boot and persist it in NVS.
  bootCount = robotPrefs.getUInt("boot_count", 0);
  if (bootCount < UINT32_MAX) {
    bootCount++;
  } else {
    bootCount = 1; // Restart counter safely if the 32-bit value reaches its limit.
  }

  if (robotPrefs.putUInt("boot_count", bootCount) == 0) {
    Serial.println("WARNING: FAILED TO SAVE BOOT COUNTER");
  }
}

bool saveDeviceProfile(String newProfile) {
  newProfile.trim();
  newProfile.toLowerCase();

  if (newProfile.length() == 0 || newProfile.length() > 16) return false;

  for (unsigned int i = 0; i < newProfile.length(); i++) {
    char c = newProfile[i];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) {
      return false;
    }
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

void printMemoryStatus() {
  Serial.println();
  Serial.println("===== PERMANENT LOCAL MEMORY =====");
  Serial.print("NVS NAMESPACE : ");
  Serial.println(PREF_NAMESPACE);
  Serial.print("DEVICE NAME   : ");
  Serial.println(robotName);
  Serial.print("DEVICE ID     : ");
  Serial.println(robotId);
  Serial.print("FIRMWARE      : ");
  Serial.println(FIRMWARE);
  Serial.print("PROFILE       : ");
  Serial.println(deviceProfile);
  Serial.print("AUTO IDLE CFG : ");
  Serial.println(savedAutoIdle ? "ON" : "OFF");
  Serial.println("STORAGE       : ESP32 NVS / Preferences");
  Serial.println("==================================");
}

// ==========================================
// SYSTEM DIAGNOSTICS — STAGE 3.3
// ==========================================

String getResetReasonText() {
  // ESP.getResetReason() is not available in all Arduino-ESP32 core versions.
  // Use the ESP-IDF API for compatibility with ESP32 Arduino core 2.x/3.x.
  esp_reset_reason_t reason = esp_reset_reason();

  switch (reason) {
    case ESP_RST_POWERON:  return "POWERON";
    case ESP_RST_EXT:      return "EXTERNAL RESET";
    case ESP_RST_SW:       return "SOFTWARE RESET";
    case ESP_RST_PANIC:    return "PANIC / EXCEPTION";
    case ESP_RST_INT_WDT:  return "INTERRUPT WATCHDOG";
    case ESP_RST_TASK_WDT: return "TASK WATCHDOG";
    case ESP_RST_WDT:      return "WATCHDOG";
    case ESP_RST_DEEPSLEEP:return "DEEP SLEEP WAKE";
    case ESP_RST_BROWNOUT: return "BROWNOUT / LOW VOLTAGE";
    case ESP_RST_SDIO:     return "SDIO RESET";
    case ESP_RST_UNKNOWN:
    default:               return "UNKNOWN";
  }
}

String getUptimeText() {
  uint32_t totalSeconds = millis() / 1000UL;
  uint32_t days = totalSeconds / 86400UL;
  uint32_t hours = (totalSeconds % 86400UL) / 3600UL;
  uint32_t minutes = (totalSeconds % 3600UL) / 60UL;
  uint32_t seconds = totalSeconds % 60UL;

  char buffer[40];
  snprintf(buffer, sizeof(buffer), "%lu days %02lu:%02lu:%02lu",
           (unsigned long)days,
           (unsigned long)hours,
           (unsigned long)minutes,
           (unsigned long)seconds);
  return String(buffer);
}

void printUptime() {
  Serial.println();
  Serial.println("===== NARAYAN UPTIME =====");
  Serial.print("UPTIME : ");
  Serial.println(getUptimeText());
  Serial.println("==========================");
}

void printSystemDiagnostics() {
  uint32_t freeHeap = ESP.getFreeHeap();
  uint32_t minFreeHeap = ESP.getMinFreeHeap();
  uint32_t totalHeap = ESP.getHeapSize();
  uint32_t sketchSize = ESP.getSketchSize();
  uint32_t freeSketchSpace = ESP.getFreeSketchSpace();

  Serial.println();
  Serial.println("===== NARAYAN SYSTEM DIAGNOSTICS =====");
  Serial.print("ROBOT NAME       : "); Serial.println(robotName);
  Serial.print("ROBOT ID         : "); Serial.println(robotId);
  Serial.print("FIRMWARE         : "); Serial.println(FIRMWARE);
  Serial.print("BOOT COUNT       : "); Serial.println(bootCount);
  Serial.print("LAST RESET REASON: "); Serial.println(lastResetReason);
  Serial.print("UPTIME           : "); Serial.println(getUptimeText());
  Serial.print("CPU FREQUENCY    : "); Serial.print(ESP.getCpuFreqMHz()); Serial.println(" MHz");
  Serial.print("TOTAL HEAP       : "); Serial.print(totalHeap); Serial.println(" bytes");
  Serial.print("FREE HEAP        : "); Serial.print(freeHeap); Serial.println(" bytes");
  Serial.print("MIN FREE HEAP    : "); Serial.print(minFreeHeap); Serial.println(" bytes");
  Serial.print("SKETCH SIZE      : "); Serial.print(sketchSize); Serial.println(" bytes");
  Serial.print("FREE SKETCH SPACE: "); Serial.print(freeSketchSpace); Serial.println(" bytes");
  Serial.print("PROFILE          : "); Serial.println(deviceProfile);
  Serial.print("AUTO IDLE        : "); Serial.println(savedAutoIdle ? "ON" : "OFF");
  Serial.println("======================================");
}

bool saveRobotName(String newName) {
  newName.trim();
  if (newName.length() == 0 || newName.length() > 16) return false;

  for (unsigned int i = 0; i < newName.length(); i++) {
    if (newName[i] < 32) return false;
  }

  size_t written = robotPrefs.putString("robot_name", newName);
  if (written == 0) return false;
  robotName = newName;
  return true;
}

void printRobotIdentity() {
  Serial.println();
  Serial.println("===== DEVICE IDENTITY =====");
  Serial.print("ROBOT NAME : ");
  Serial.println(robotName);
  Serial.print("ROBOT ID   : ");
  Serial.println(robotId);
  Serial.print("FIRMWARE   : ");
  Serial.println(FIRMWARE);
  Serial.println("===========================");
}

// ==========================================
// BOOT SCREEN
// ==========================================

void showBootScreen() {

  display.clearDisplay();

  display.setTextColor(SSD1306_WHITE);

  // Use a smaller title if the saved robot name is longer than 8 characters.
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
  String lowerCommand = command;
  lowerCommand.toLowerCase();

  if (lowerCommand == "normal") {
    currentExpression = NORMAL;
    autoIdle = false;
  } else if (lowerCommand == "happy") {
    currentExpression = HAPPY;
    autoIdle = false;
  } else if (lowerCommand == "sad") {
    currentExpression = SAD;
    autoIdle = false;
  } else if (lowerCommand == "angry") {
    currentExpression = ANGRY;
    autoIdle = false;
  } else if (lowerCommand == "curious") {
    currentExpression = CURIOUS;
    autoIdle = false;
  } else if (lowerCommand == "sleepy") {
    currentExpression = SLEEPY;
    autoIdle = false;
  } else if (lowerCommand == "think") {
    currentExpression = THINKING;
    autoIdle = false;
  } else if (lowerCommand == "lookleft") {
    currentExpression = NORMAL;
    gazeX = -8;
    gazeY = 0;
    autoIdle = false;
  } else if (lowerCommand == "lookright") {
    currentExpression = NORMAL;
    gazeX = 8;
    gazeY = 0;
    autoIdle = false;
  } else if (lowerCommand == "center") {
    gazeX = 0;
    gazeY = 0;
  } else if (lowerCommand == "idle") {
    autoIdle = true;
    currentExpression = NORMAL;
    gazeX = 0;
    gazeY = 0;
    lastIdle = millis();
    moodStart = millis();
  } else if (lowerCommand == "identity" || lowerCommand == "whoami") {
    printRobotIdentity();
    return;
  } else if (lowerCommand == "memory") {
    printMemoryStatus();
    return;
  } else if (lowerCommand == "diagnostics" || lowerCommand == "system" || lowerCommand == "status") {
    printSystemDiagnostics();
    return;
  } else if (lowerCommand == "uptime") {
    printUptime();
    return;
  } else if (lowerCommand.startsWith("setprofile ")) {
    String requestedProfile = command.substring(11);
    if (saveDeviceProfile(requestedProfile)) {
      Serial.println("PROFILE SAVED TO NVS");
      printMemoryStatus();
    } else {
      Serial.println("INVALID PROFILE. USE 1-16: a-z, 0-9, _ OR -");
    }
    return;
  } else if (lowerCommand == "setidle on") {
    if (saveAutoIdleSetting(true)) {
      Serial.println("AUTO IDLE SETTING SAVED: ON");
    } else {
      Serial.println("ERROR: FAILED TO SAVE AUTO IDLE SETTING");
    }
    return;
  } else if (lowerCommand == "setidle off") {
    if (saveAutoIdleSetting(false)) {
      Serial.println("AUTO IDLE SETTING SAVED: OFF");
    } else {
      Serial.println("ERROR: FAILED TO SAVE AUTO IDLE SETTING");
    }
    return;
  } else if (lowerCommand.startsWith("setname ")) {
    String requestedName = command.substring(8);
    if (saveRobotName(requestedName)) {
      Serial.println("NAME SAVED");
      printRobotIdentity();
    } else {
      Serial.println("INVALID NAME. USE 1-16 CHARACTERS.");
    }
    return;
  } else if (lowerCommand == "help") {
    Serial.println("FACE: normal, happy, sad, angry");
    Serial.println("FACE: curious, sleepy, think");
    Serial.println("GAZE: lookleft, lookright, center, idle");
    Serial.println("IDENTITY: identity");
    Serial.println("MEMORY: memory");
    Serial.println("SYSTEM: diagnostics | system | status");
    Serial.println("UPTIME: uptime");
    Serial.println("RENAME: setname <new name>");
    Serial.println("CONFIG: setprofile <name>");
    Serial.println("CONFIG: setidle on | setidle off");
    Serial.println("HELP: help");
    return;
  } else {
    Serial.println("UNKNOWN COMMAND");
    return;
  }

  Serial.print("EXPRESSION: ");
  Serial.println(lowerCommand);
}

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

  loadRobotIdentity();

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
  Serial.println(" NARAYAN AI ROBOT CORE v3.3");
  Serial.println(" SYSTEM DIAGNOSTICS");
  Serial.println("==========================");
  lastResetReason = getResetReasonText();
  printRobotIdentity();
  printMemoryStatus();
  printSystemDiagnostics();

  showBootScreen();

  delay(2500);

  currentExpression = NORMAL;

  // Restore the persistent idle preference after the boot screen.
  autoIdle = savedAutoIdle;

  lastBlink = millis();
  lastIdle = millis();
  lastGaze = millis();
  moodStart = millis();

  Serial.println("SYSTEM READY");
  Serial.println("FACE ENGINE ACTIVE");
  Serial.println("STAGE 3.2 NVS MEMORY READY");
  Serial.println("STAGE 3.3 SYSTEM DIAGNOSTICS READY");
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
