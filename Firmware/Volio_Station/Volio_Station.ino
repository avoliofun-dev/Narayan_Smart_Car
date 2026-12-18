// =====================================================================
// VOLIO STATION - ESP32 TERMINAL / TUJUAN + OLED
//
// STATION_ID:
//   0 = TERMINAL utama -> SSID VOLIO-TERMINAL
//   1 = TUJUAN 1       -> SSID VOLIO-TUJUAN-1
//   2 = TUJUAN 2       -> SSID VOLIO-TUJUAN-2
//   3 = TUJUAN 3       -> SSID VOLIO-TUJUAN-3
//   baris 33
//
// OLED:
//   SSD1306 128x64 I2C
//   SDA = GPIO 21
//   SCL = GPIO 22
//   Address = 0x3C
//
// LED:
//   GPIO 2 (LED bawaan ESP32)
//
// WiFi:
//   Mode Access Point
//   Channel 1
//   Tanpa password
// =====================================================================

#include <WiFi.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ================= KONFIGURASI =================

#define STATION_ID   0
// ganti 1,2,3 untuk tujua, 0 untuk terminal utama
#define WIFI_CHANNEL 1

#define LED_PIN 2

#define OLED_WIDTH  128
#define OLED_HEIGHT 64

#define OLED_SDA 21
#define OLED_SCL 22
#define OLED_ADDRESS 0x3C

Adafruit_SSD1306 display(
  OLED_WIDTH,
  OLED_HEIGHT,
  &Wire,
  -1
);

// ================= VARIABEL =================

char stationSSID[32];

bool apStatus = false;

unsigned long lastOLEDUpdate = 0;

int blinkCount = 0;
bool ledState = false;

unsigned long lastBlink = 0;
unsigned long blinkInterval = 150;

unsigned long cycleStart = 0;

// ================= SETUP =================

void setup() {

  Serial.begin(115200);

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  // Inisialisasi OLED
  Wire.begin(OLED_SDA, OLED_SCL);

  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
    Serial.println("OLED tidak ditemukan!");
    while (true) {
      delay(1000);
    }
  }

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  showBootScreen();

  // Tentukan nama SSID
  if (STATION_ID == 0) {
    strcpy(stationSSID, "VOLIO-TERMINAL");
  } else {
    snprintf(
      stationSSID,
      sizeof(stationSSID),
      "VOLIO-TUJUAN-%d",
      STATION_ID
    );
  }

  // Konfigurasi WiFi
  WiFi.mode(WIFI_AP);

  apStatus = WiFi.softAP(
    stationSSID,
    NULL,
    WIFI_CHANNEL,
    0,
    1
  );

  WiFi.setTxPower(WIFI_POWER_8_5dBm);

  cycleStart = millis();

  // Informasi serial
  Serial.println("==============================");
  Serial.println("VOLIO STATION STARTED");
  Serial.print("Station ID : ");
  Serial.println(STATION_ID);

  Serial.print("SSID       : ");
  Serial.println(stationSSID);

  Serial.print("AP Status  : ");
  Serial.println(apStatus ? "ACTIVE" : "FAILED");

  Serial.print("IP Address : ");
  Serial.println(WiFi.softAPIP());

  Serial.print("Channel     : ");
  Serial.println(WIFI_CHANNEL);

  Serial.println("==============================");

  updateOLED();
}

// ================= BOOT SCREEN =================

void showBootScreen() {

  display.clearDisplay();

  display.setTextSize(2);
  display.setCursor(10, 8);
  display.println("VOLIO");

  display.setTextSize(1);
  display.setCursor(10, 34);
  display.println("STATION SYSTEM");

  display.setCursor(10, 48);
  display.println("Initializing...");

  display.display();

  delay(1500);
}

// ================= OLED DISPLAY =================

void updateOLED() {

  display.clearDisplay();

  // Header
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("VOLIO STATION");

  display.drawLine(0, 10, 127, 10, SSD1306_WHITE);

  // Station name
  display.setTextSize(2);
  display.setCursor(0, 15);

  if (STATION_ID == 0) {
    display.println("TERMINAL");
  } else {
    display.print("TUJUAN ");
    display.println(STATION_ID);
  }

  // Station ID
  display.setTextSize(1);
  display.setCursor(0, 35);

  display.print("ID: ");
  display.println(STATION_ID);

  // SSID
  display.setCursor(0, 45);

  display.print("SSID: ");
  display.println(stationSSID);

  // Status
  display.setCursor(0, 56);

  display.print("AP:");

  if (apStatus) {
    display.print(" ACTIVE");
  } else {
    display.print(" FAILED");
  }

  display.setCursor(90, 56);
  display.print("CH:");
  display.print(WIFI_CHANNEL);

  // Indikator status AP
  if (apStatus) {
    display.fillCircle(122, 4, 3, SSD1306_WHITE);
  } else {
    display.drawCircle(122, 4, 3, SSD1306_WHITE);
  }

  display.display();
}

// ================= LED TERMINAL =================

void terminalLED() {

  // Terminal utama LED selalu ON
  digitalWrite(LED_PIN, HIGH);
}

// ================= LED TUJUAN =================

void destinationLED() {

  unsigned long currentMillis = millis();

  // Jumlah kedipan mengikuti Station ID
  // ID 1 = 1 kedipan
  // ID 2 = 2 kedipan
  // ID 3 = 3 kedipan

  if (currentMillis - cycleStart >= 2000) {

    cycleStart = currentMillis;

    blinkCount = 0;
    ledState = false;

    lastBlink = currentMillis;
  }

  if (blinkCount < STATION_ID) {

    if (currentMillis - lastBlink >= blinkInterval) {

      lastBlink = currentMillis;

      ledState = !ledState;

      digitalWrite(LED_PIN, ledState);

      if (!ledState) {
        blinkCount++;
      }
    }

  } else {
    digitalWrite(LED_PIN, LOW);
  }
}

// ================= LOOP =================

void loop() {

  // LED behavior
  if (STATION_ID == 0) {
    terminalLED();
  } else {
    destinationLED();
  }

  // Refresh OLED setiap 1 detik
  if (millis() - lastOLEDUpdate >= 1000) {

    lastOLEDUpdate = millis();

    updateOLED();
  }

}