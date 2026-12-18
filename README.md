# 🤖 NARAYAN SMART CAR
### Intelligent ESP32-Based Robot Car
**Created by Voliofun**

Narayan Smart Car adalah proyek pengembangan robot mobil pintar berbasis ESP32 yang dirancang untuk menggabungkan sistem kendali manual, sensor lingkungan, navigasi, komunikasi nirkabel, dan kecerdasan buatan sederhana dalam satu platform robot.

Proyek ini dikembangkan secara bertahap dengan tujuan menciptakan robot yang tidak hanya mampu bergerak, tetapi juga dapat menerima informasi dari sensor, memahami kondisi operasional, mengambil keputusan berdasarkan program, dan berinteraksi dengan penggunanya.

---

## 🚀 Project Overview

Narayan Smart Car menggunakan ESP32 sebagai pusat kendali utama dengan dukungan controller PlayStation 4, sensor MPU6050, GNSS, OLED display, dan motor driver.

Fokus pengembangan:

- Manual robot control menggunakan PS4 DualShock 4.
- Sensor-based perception.
- AI and personality engine.
- Autonomous movement functions.
- Wireless communication.
- Robot identity and memory.
- Real-time diagnostic information.
- Interactive OLED expressions.

## ✨ Main Features

### 1. PS4 Wireless Controller
- Kendali gerakan menggunakan analog stick.
- Motor ON/OFF.
- Pengaturan tingkat kecepatan.
- Emergency Stop.
- Emergency Start.
- Mode AI dan Manual.
- Automatic 180-degree turning.

### 2. Sensor System
- MPU6050 untuk membaca orientasi dan pergerakan robot.
- GNSS untuk informasi posisi dan navigasi.
- Ultrasonic sensor untuk mendeteksi objek atau jarak.

### 3. AI & Personality Engine
- Sistem kepribadian robot.
- Respons interaktif.
- Pengelolaan identitas robot.
- Dasar pengambilan keputusan berbasis kondisi dan sensor.

### 4. OLED Interactive Display
- Tampilan wajah robot.
- Ekspresi interaktif.
- Informasi status robot.
- Animasi pembukaan saat robot dinyalakan.
- Informasi diagnostik.

### 5. Wireless Communication
- Wi-Fi connectivity.
- TCP communication pada port 7788.
- UDP communication pada port 7789.
- USB Serial communication pada 115200 baud.
- Integrasi dengan aplikasi desktop URMK.

### 6. Safety System
- Emergency Stop melalui tombol SHARE.
- Motor otomatis berhenti ketika controller terputus.
- Motor dinonaktifkan ketika menu dibuka.
- Motor tidak otomatis aktif setelah menu ditutup.
- Motor harus diaktifkan kembali melalui tombol L1.

---

## 🧰 Hardware Components

| Component | Function |
|---|---|
| ESP32 DevKit V1 | Main controller |
| L298N | DC motor driver |
| DC Motors | Robot movement |
| PS4 DualShock 4 | Wireless controller |
| MPU6050 | Motion and orientation sensor |
| GNSS TEL0157 | Positioning |
| OLED Display | Robot interface |
| HC-SR04 | Ultrasonic distance sensing |
| Buzzer | Audio feedback |
| RGB LED | Status indicator |

## 🔌 ESP32 Pin Configuration

| Component | ESP32 GPIO |
|---|---|
| Motor IN1 | GPIO 25 |
| Motor IN2 | GPIO 26 |
| Motor IN3 | GPIO 27 |
| Motor IN4 | GPIO 14 |
| OLED SDA | GPIO 21 |
| OLED SCL | GPIO 22 |
| MPU6050 SDA | GPIO 21 |
| MPU6050 SCL | GPIO 22 |
| Buzzer | GPIO 23 |
| PS4 LED | GPIO 2 |
| RGB Red | GPIO 18 |
| RGB Green | GPIO 19 |
| RGB Blue | GPIO 5 |
| Ultrasonic TRIG | GPIO 13 |
| Ultrasonic ECHO | GPIO 34 |

**Note:** OLED, MPU6050, dan GNSS menggunakan komunikasi I2C. Pastikan konfigurasi alamat I2C dan tegangan sensor sesuai dengan hardware yang digunakan.

## 🎮 PS4 Controller Mapping

| Button | Function |
|---|---|
| Left Analog Stick | Robot movement |
| L1 | Motor ON/OFF |
| R1 | Speed adjustment |
| SHARE | Emergency Stop |
| OPTIONS (short press) | Open menu |
| OPTIONS (hold 2 seconds) | Emergency Start reset |
| CROSS (X) | Personality greeting / Menu select |
| CIRCLE (O) | AI / Manual mode |
| D-Pad Up/Down | Menu navigation |
| R2 | Automatic 180° right turn |
| L2 | Automatic 180° left turn |
| SQUARE (□) | Back / Close menu |

## 💻 Software & Development

- Arduino IDE
- Arduino Framework for ESP32
- ESP32 DevKit V1
- Bluepad32
- C/C++ Arduino
- Wi-Fi communication
- I2C sensor communication
- NVS persistent storage

Additional libraries and dependencies should follow the `#include` declarations in the firmware source.

## 📂 Repository Structure

```text
Narayan_Smart_Car/
│
├── README.md
│
├── firmware/
│   ├── V2.2/
│   ├── V2.3/
│   └── V2.4/
│
├── documentation/
│   ├── hardware.md
│   ├── wiring.md
│   └── changelog.md
│
└── LICENSE
```

## ⚙️ Installation & Upload

1. Install Arduino IDE.
2. Install the ESP32 board package.
3. Install Bluepad32 and other required libraries.
4. Download or clone this repository.
5. Open the `.ino` firmware file.
6. Select the correct ESP32 board and COM port.
7. Compile and upload the firmware.
8. Connect the PS4 controller and test the robot.

## 🛡️ Safety Notice

- Test the robot with its wheels lifted before floor operation.
- Check motor wiring and power connections.
- Verify sensor readings before enabling autonomous movement.
- Test Emergency Stop before normal operation.
- Do not operate the robot near people or obstacles during initial testing.
- Automatic 180-degree turning is approximate without wheel encoders.
- Hardware motor-driver faults cannot be fully diagnosed without current or feedback sensors.

## 🗺️ Development Roadmap

- [x] ESP32-based robot platform.
- [x] PS4 wireless controller integration.
- [x] Motor control system.
- [x] OLED interface and expressions.
- [x] MPU6050 integration.
- [x] Wi-Fi communication architecture.
- [x] Robot personality and identity architecture.
- [x] Menu and diagnostic interface development.
- [ ] Improve autonomous navigation.
- [ ] Advanced environmental perception.
- [ ] More sophisticated decision-making.
- [ ] Expanded AI interaction.
- [ ] Enhanced robot memory and learning architecture.

*Roadmap items represent development goals and should be updated as each feature is verified.*

## 📌 Project Status

**Project:** Narayan Smart Car  
**Platform:** ESP32  
**Firmware baseline:** V2.4  
**Development:** Ongoing  
**Developer:** Voliofun

This project is continuously developed. Features and hardware configurations may change between firmware versions.

---

## 👨‍💻 Developer

**Voliofun**

Building intelligent systems through experimentation, engineering, and continuous development.

**Narayan Smart Car — Beyond Remote Control, Toward Intelligent Robotics.**
