# VOLIO AMR

## Konsep dan Roadmap Pengembangan Autonomous Mobile Robot

**Versi dokumen:** 1.0\
**Status:** Konsep awal / prototype\
**Platform awal:** ESP32 DevKit V1, Bluepad32, stik PS4, OLED SSD1306,
driver motor L298N, dan 4 relay.

------------------------------------------------------------------------

## 1. Ringkasan Proyek

VOLIO AMR adalah platform robot bergerak yang dirancang memiliki dua
mode operasi utama:

1.  **Manual Mode** --- robot dikendalikan operator menggunakan stik PS4
    melalui Bluetooth.
2.  **Autonomous Mode** --- robot bergerak berdasarkan pembacaan sensor,
    aturan navigasi, dan tujuan yang ditentukan.

Sistem juga memiliki **Emergency Stop** sebagai fungsi keselamatan
dengan prioritas tertinggi. Tujuan pengembangan adalah membangun satu
robot fisik yang sama, kemudian meningkatkan kemampuannya secara
bertahap dari mobil kendali jarak dekat menjadi prototype AMR.

Pada tahap awal, ESP32 menjadi pengendali utama. Untuk navigasi yang
lebih kompleks seperti pemetaan ruangan dan SLAM, sistem dapat
dikembangkan menjadi arsitektur dua komputer: ESP32 sebagai pengendali
tingkat rendah dan Raspberry Pi atau Mini PC sebagai komputer navigasi.

## 2. Tujuan

-   Membuat platform robot bergerak berbasis ESP32.
-   Menyediakan kendali manual menggunakan stik PS4.
-   Menyediakan mode autonomous secara bertahap.
-   Mengendalikan dua motor DC dengan driver motor.
-   Menampilkan status sistem melalui OLED.
-   Menambahkan sensor jarak, encoder, IMU, dan sensor navigasi.
-   Menyiapkan arsitektur software modular agar fitur dapat dikembangkan
    tanpa menulis ulang seluruh program.
-   Menyiapkan kemungkinan integrasi ROS 2, LiDAR, SLAM, dan dashboard
    web pada tahap lanjutan.

## 3. Mode Operasi

### 3.1 Manual Mode

Operator mengendalikan robot menggunakan stik PS4 yang terhubung ke
ESP32 melalui Bluetooth dan Bluepad32.

Fungsi yang direncanakan: - Analog kiri mengatur gerakan maju, mundur,
dan belok. - Tombol stik dapat dipetakan untuk lampu, klakson, pilihan
kecepatan, dan fungsi tambahan. - OLED menampilkan status koneksi, mode,
arah, dan kondisi sensor. - Jika koneksi stik terputus, motor harus
berhenti.

### 3.2 Autonomous Mode

Robot mengambil keputusan gerak berdasarkan sensor dan algoritma
navigasi.

Tahapan kemampuan: - Deteksi objek atau halangan. - Menghindari halangan
dengan aturan sederhana. - Mengikuti jalur yang telah ditentukan. -
Mengukur jarak dan kecepatan menggunakan encoder. - Menggunakan IMU
untuk membaca orientasi dan gerakan. - Pada tahap lanjutan, membuat peta
dan menavigasi menuju titik tujuan menggunakan LiDAR dan SLAM.

Mode autonomous tidak boleh mengendalikan motor bersamaan dengan mode
manual.

### 3.3 Emergency Stop

Emergency Stop harus memiliki prioritas lebih tinggi daripada seluruh
mode.

Ketika aktif: - Perintah gerak manual dan autonomous diabaikan. -
Perintah motor dihentikan. - Sistem tidak boleh bergerak kembali sebelum
kondisi aman dan prosedur reset/aktivasi dilakukan.

Untuk prototype yang beroperasi di dunia nyata, Emergency Stop sebaiknya
menggunakan rangkaian perangkat keras yang dapat memutus daya penggerak
motor, bukan hanya mengandalkan program ESP32.

## 4. Arsitektur Sistem

### 4.1 Arsitektur tahap awal

``` text
              STIK PS4
                 |
          Bluetooth / Bluepad32
                 |
              ESP32
       __________|____________
      |          |            |
   OLED       L298N       4 Relay
   Status    Motor DC    Lampu indikator
                 |
          Motor kiri/kanan

Sensor tambahan terhubung ke ESP32 sesuai tahap pengembangan.
```

### 4.2 Arsitektur lanjutan

``` text
       LiDAR / Kamera / Sensor
                 |
          Raspberry Pi
          atau Mini PC
       (ROS 2, SLAM, Planner)
                 |
          UART / komunikasi
                 |
               ESP32
       (kontrol motor real-time,
        encoder, sensor dasar,
        keselamatan, PS4)
                 |
          Motor Driver
                 |
             Motor roda
```

Pembagian tugas: - **Komputer tingkat tinggi:** pemetaan, lokalisasi,
perencanaan jalur, dan navigasi. - **ESP32:** pembacaan input,
pengendalian motor, encoder, sensor dasar, komunikasi, dan interlock
keselamatan.

## 5. Rekomendasi Mekanik

### Differential Drive --- rekomendasi awal

Konfigurasi: - Dua motor DC penggerak, satu di sisi kiri dan satu di
sisi kanan. - Roda bebas/caster untuk menopang bagian robot lainnya. -
Kecepatan motor kiri dan kanan dapat diatur secara terpisah.

Kelebihan: - Mekanik relatif sederhana. - Dapat berputar di tempat. -
Cocok untuk kendali manual dan navigasi indoor. - Mudah dikembangkan
menjadi kontrol kecepatan diferensial.

Alternatif berikutnya adalah 4-wheel drive, tetapi membutuhkan perhatian
lebih pada sinkronisasi motor, konsumsi daya, dan mekanik.

## 6. Hardware

### 6.1 Komponen tahap prototype

  Komponen                           Peran
  ---------------------------------- ------------------------------------------
  ESP32 DevKit V1 / ESP32-WROOM-32   Pengendali utama tahap awal
  Stik PS4                           Kendali manual Bluetooth
  Bluepad32                          Library koneksi dan pembacaan controller
  OLED SSD1306 128x64 I2C            Tampilan status
  L298N Dual H-Bridge                Driver dua motor DC untuk prototype
  4-channel relay                    Simulasi lampu indikator
  Dua motor DC gearbox               Penggerak kiri dan kanan
  Baterai motor                      Sumber daya penggerak
  Regulator daya yang sesuai         Catu daya ESP32 dan sensor
  Emergency Stop                     Penghentian gerak darurat

### 6.2 Komponen pengembangan

  Komponen                       Fungsi
  ------------------------------ ----------------------------------------
  Encoder roda                   Mengukur putaran, kecepatan, dan jarak
  MPU6050 atau IMU setara        Membaca percepatan dan rotasi
  Ultrasonic / ToF               Deteksi jarak dan halangan
  LiDAR                          Pemetaan dan navigasi
  Sensor tegangan/arus baterai   Monitoring daya
  Buzzer                         Peringatan suara
  Lampu indikator                Status dan arah gerak
  Raspberry Pi / Mini PC         Komputasi navigasi tingkat tinggi

### 6.3 Catatan driver motor

L298N dapat digunakan untuk pembelajaran dan prototype awal. Driver ini
memiliki rugi tegangan dan efisiensi lebih rendah dibanding sejumlah
driver modern. Pemilihan driver tahap lanjut harus berdasarkan: -
Tegangan nominal motor. - Arus operasi motor. - Arus stall motor. -
Kebutuhan pendinginan. - Tegangan dan kapasitas baterai.

Alternatif driver dapat mencakup TB6612FNG untuk motor kecil yang sesuai
spesifikasinya, atau driver berarus lebih besar seperti keluarga
Cytron/BTS7960 sesuai kebutuhan motor. Jangan memilih driver hanya
berdasarkan nama atau rating puncak; cocokkan dengan arus kontinu dan
arus stall motor.

## 7. Pin Mapping Prototype Awal

Berikut pemetaan pin yang digunakan dalam rancangan kode awal. Ini
merupakan rancangan sementara dan wajib diperiksa terhadap board yang
benar-benar digunakan.

  Fungsi                   GPIO ESP32 Catatan
  ---------------------- ------------ ------------------
  L298N IN1                        25 Arah motor kiri
  L298N IN2                        26 Arah motor kiri
  L298N IN3                        27 Arah motor kanan
  L298N IN4                        14 Arah motor kanan
  Relay depan kiri                 16 Lampu indikator
  Relay depan kanan                17 Lampu indikator
  Relay belakang kiri              18 Lampu indikator
  Relay belakang kanan             19 Lampu indikator
  OLED SDA                         21 I2C
  OLED SCL                         22 I2C

Catatan: - ENA dan ENB L298N menggunakan jumper untuk tahap uji
kecepatan penuh. Untuk PWM, jumper dilepas dan pin enable dihubungkan ke
GPIO PWM yang dipilih. - Pin 14, 16, 17, 18, dan 19 sudah dialokasikan
pada rancangan ini. Jangan gunakan kembali untuk perangkat lain tanpa
memperbarui pin map. - GPIO 34--39 pada ESP32 klasik hanya input dan
tidak dapat digunakan sebagai output. - GPIO 6--11 umumnya digunakan
oleh flash internal dan harus dihindari. - GPIO boot-strapping seperti
0, 2, 5, 12, dan 15 perlu digunakan dengan hati-hati. - Sisakan pin
untuk encoder, sensor, PWM, komunikasi, dan ekspansi. - Revisi pin map
sebelum pemasangan final setelah semua komponen dan jenis board
dipastikan.

## 8. Wiring dan Daya

### 8.1 L298N

  -----------------------------------------------------------------------
  Terminal L298N                      Sambungan
  ----------------------------------- -----------------------------------
  IN1--IN4                            GPIO sesuai tabel pin mapping

  OUT1 dan OUT2                       Motor kiri

  OUT3 dan OUT4                       Motor kanan

  ENA                                 Jumper untuk kecepatan penuh tahap
                                      awal

  ENB                                 Jumper untuk kecepatan penuh tahap
                                      awal

  12V / VS                            Positif baterai motor sesuai
                                      rentang modul dan motor

  GND                                 Negatif baterai dan ground bersama

  5V                                  Ikuti konfigurasi regulator modul;
                                      jangan menghubungkan sembarang
                                      sumber 5V
  -----------------------------------------------------------------------

Penting: - Tegangan baterai harus sesuai spesifikasi motor dan modul. -
Jangan memasok motor dari pin 3.3V ESP32. - ESP32 dapat diberi daya
melalui USB atau regulator yang sesuai. - Ground ESP32 dan ground driver
motor harus disatukan untuk referensi sinyal. - Periksa jumper 5V-EN
pada modul L298N. Jangan menyatukan dua sumber 5V yang saling memberi
daya. - Pastikan arus stall motor tidak melampaui kemampuan driver.

### 8.2 Relay

  Modul relay   Sambungan
  ------------- ------------------------------------
  IN1           GPIO 16
  IN2           GPIO 17
  IN3           GPIO 18
  IN4           GPIO 19
  VCC           Catu daya sesuai spesifikasi modul
  GND           Ground bersama

Kode awal mengasumsikan modul relay aktif LOW. Jika modul aktif HIGH,
sesuaikan definisi `RELAY_ON` dan `RELAY_OFF`.

Untuk keselamatan, jangan menjadikan kondisi semua relay menyala ketika
controller terputus sebagai perilaku final kendaraan. Pada prototype
lampu hal itu dapat dipakai sebagai indikator, tetapi motor harus
berhenti dan sistem harus masuk kondisi aman. Output saat boot juga
perlu dirancang agar tidak menimbulkan aktivasi relay yang tidak
diinginkan.

## 9. Logika Gerak Prototype

### 9.1 Gerak motor

-   Maju: kedua motor bergerak maju.
-   Mundur: kedua motor bergerak mundur.
-   Netral: kedua motor berhenti.
-   Belok: pada versi awal, belok masih ditampilkan melalui indikator
    relay.
-   Pengembangan steering: kecepatan motor kiri dan kanan dibuat berbeda
    (differential steering).

### 9.2 Lampu indikator relay

  Kondisi                           Relay aktif
  --------------------------------- ------------------------------------------
  Controller belum terhubung        Semua relay ON untuk simulasi awal
  Controller terhubung dan netral   Semua relay OFF
  Maju                              Depan kiri dan depan kanan
  Mundur                            Belakang kiri dan belakang kanan
  Belok kiri                        Depan kiri dan belakang kiri
  Belok kanan                       Depan kanan dan belakang kanan
  Maju + kiri                       Dua relay depan dan relay kiri belakang
  Maju + kanan                      Dua relay depan dan relay kanan belakang
  Mundur + kiri                     Dua relay belakang dan relay kiri depan
  Mundur + kanan                    Dua relay belakang dan relay kanan depan

Prioritas keselamatan: - Controller hilang: motor berhenti. - Emergency
Stop aktif: motor berhenti tanpa memedulikan perintah lain. - Mode hanya
boleh berganti setelah validasi status sistem.

## 10. Arsitektur Software

Struktur modular yang disarankan:

``` text
VOLIO_AMR/
├── Core/
│   ├── SystemManager.cpp
│   ├── ModeManager.cpp
│   └── SafetyManager.cpp
├── Controller/
│   ├── PS4Controller.cpp
│   └── ManualControl.cpp
├── Motor/
│   ├── MotorDriver.cpp
│   └── DifferentialDrive.cpp
├── Sensors/
│   ├── Ultrasonic.cpp
│   ├── Encoder.cpp
│   ├── IMU.cpp
│   └── LiDAR.cpp
├── Navigation/
│   ├── ObstacleAvoidance.cpp
│   ├── PathPlanner.cpp
│   └── AutonomousControl.cpp
├── Display/
│   └── OLEDDashboard.cpp
└── VOLIO_AMR.ino
```

Tanggung jawab modul: - `SystemManager`: inisialisasi dan siklus
utama. - `ModeManager`: pemilihan manual/auto. - `SafetyManager`:
emergency stop, timeout komunikasi, dan interlock. - `PS4Controller`:
koneksi dan pembacaan stik. - `ManualControl`: mengubah input joystick
menjadi perintah gerak. - `MotorDriver`: kendali arah dan PWM motor. -
`DifferentialDrive`: mengubah perintah linear/angular menjadi kecepatan
motor kiri/kanan. - `Sensors`: abstraksi pembacaan sensor. -
`Navigation`: penghindaran halangan dan perencanaan jalur. -
`OLEDDashboard`: informasi status robot.

## 11. Roadmap Pengembangan

### Tahap 1 --- Basic Mobile Robot

Target: - ESP32 dan Bluepad32. - Stik PS4 terhubung. - OLED menampilkan
status. - L298N menggerakkan dua motor. - Empat relay menjadi
indikator. - Uji maju, mundur, dan berhenti.

Kriteria selesai: - Kedua motor bergerak sesuai perintah. - Motor
berhenti saat stik terputus. - Relay menunjukkan status sesuai tabel. -
Tidak ada reset akibat gangguan daya motor.

### Tahap 2 --- Manual Driving System

Target: - Steering diferensial. - PWM kecepatan motor. - Encoder roda. -
Estimasi kecepatan dan jarak. - Emergency Stop fisik. - Timeout perintah
dan failsafe.

Kriteria selesai: - Robot dapat bergerak maju, mundur, dan berbelok
dengan kontrol halus. - Kecepatan kiri dan kanan dapat diatur
terpisah. - Perintah yang hilang menyebabkan robot berhenti.

### Tahap 3 --- Sensor System

Target: - Sensor jarak Ultrasonic atau ToF. - IMU. - Monitoring
baterai. - Deteksi halangan. - Tampilan sensor di OLED atau dashboard.

Kriteria selesai: - Data sensor terbaca stabil. - Halangan pada jarak
yang ditentukan dapat dikenali. - Nilai sensor tidak valid ditangani
dengan kondisi aman.

### Tahap 4 --- Autonomous Mode Dasar

Target: - Mode manual/auto. - Penghindaran halangan sederhana. -
Mengikuti jalur atau aturan gerak sederhana. - Pengendalian kecepatan
tertutup menggunakan encoder. - Interlock agar manual dan auto tidak
aktif bersamaan.

Kriteria selesai: - Robot menjalankan perilaku otomatis yang
terdefinisi. - Robot berhenti ketika sensor kritis gagal atau kondisi
tidak aman. - Operator dapat mengambil alih melalui prosedur yang jelas.

### Tahap 5 --- Mapping dan Navigation

Target: - LiDAR. - Komputer pendamping. - ROS 2. - SLAM dan
lokalisasi. - Peta lingkungan. - Perencanaan rute ke titik tujuan.

Kriteria selesai: - Robot dapat membangun atau menggunakan peta pada
lingkungan uji. - Robot dapat merencanakan rute dan mencapai tujuan
dengan batas keselamatan. - Kegagalan lokalisasi menyebabkan robot
berhenti atau masuk kondisi aman.

### Tahap 6 --- AMR Dashboard

Target: - Dashboard web untuk memilih mode. - Status koneksi dan kondisi
robot. - Visualisasi peta dan posisi. - Monitoring baterai, sensor, dan
kecepatan. - Riwayat perjalanan dan log kesalahan. - Fondasi monitoring
beberapa robot pada pengembangan berikutnya.

## 12. Keselamatan dan Pengujian

Sebelum robot diuji bergerak: 1. Uji rangkaian motor tanpa roda
menyentuh lantai. 2. Pastikan arah motor benar. 3. Uji tombol Emergency
Stop secara fisik. 4. Pastikan motor berhenti saat koneksi PS4 hilang.
5. Pastikan pergantian mode tidak menghasilkan lonjakan perintah motor.
6. Pastikan sensor gagal atau tidak terbaca tidak dianggap sebagai jalur
aman. 7. Uji pada kecepatan rendah dan area terkendali. 8. Lindungi
kabel, terminal baterai, dan bagian berputar.

Emergency Stop untuk robot fisik harus dirancang dengan jalur perangkat
keras yang sesuai untuk memutus energi penggerak. Software ESP32 menjadi
lapisan tambahan, bukan satu-satunya perlindungan.

## 13. Keputusan Desain yang Belum Final

Hal berikut perlu ditetapkan sebelum desain mekanik dan wiring final: -
Jenis chassis: differential drive 2 motor atau 4-wheel drive. -
Lingkungan operasi: indoor, outdoor, atau keduanya. - Tegangan, arus
nominal, dan arus stall motor. - Jenis serta kapasitas baterai. - Jenis
driver motor final. - Jenis encoder dan sensor jarak. - Pilihan komputer
pendamping. - Metode komunikasi ESP32 dengan komputer pendamping. -
Metode pemilihan mode dan desain Emergency Stop.

Rekomendasi awal: - Mulai dengan differential drive dua motor. - Uji di
lingkungan indoor yang terkendali. - Gunakan ESP32 saja pada tahap
awal. - Tambahkan komputer pendamping ketika masuk tahap LiDAR, SLAM,
dan navigasi kompleks.

## 14. Definisi Keberhasilan Produk

VOLIO AMR dianggap mencapai prototype dual-mode awal ketika: - Operator
dapat mengendalikan robot menggunakan stik PS4. - Robot dapat berjalan
dalam mode autonomous dasar. - Mode manual dan autonomous tidak pernah
mengendalikan motor bersamaan. - Emergency Stop memiliki prioritas
tertinggi. - Robot berhenti pada kehilangan komunikasi atau kondisi
sensor kritis. - Status sistem dapat dipantau melalui OLED. - Hardware
dan software dapat dikembangkan tanpa merombak keseluruhan platform.

------------------------------------------------------------------------

**Catatan status:** Dokumen ini adalah konsep dan rencana pengembangan,
bukan sertifikasi keselamatan atau desain produksi. Seluruh pin, wiring,
rating daya, dan perilaku failsafe harus diverifikasi pada perangkat
fisik sebelum pengoperasian.
