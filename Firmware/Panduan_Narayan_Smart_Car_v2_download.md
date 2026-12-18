# Narayan Smart Car v2.0 PS4 Core

## Panduan Konsep dan Fitur untuk Pengguna Awam

**Nama program:** `Narayan Smart Car.ino`\
**Firmware yang tertulis di dalam kode:** `NARAYAN SMART CAR v2.0 PS4`\
**Platform utama:** ESP32 klasik WROOM-32 / ESP32 DevKit V1\
**Pengendali motor:** L298N untuk dua motor DC\
**Controller nirkabel:** Stik PS4 DualShock 4 melalui Bluepad32

------------------------------------------------------------------------

## 1. Narayan Smart Car itu apa?

Narayan Smart Car adalah robot mobil berbasis ESP32 yang dapat
dikendalikan menggunakan stik PS4. ESP32 bertindak sebagai otak utama
robot: menerima perintah dari stik, mengatur arah dan kecepatan dua
motor, membaca sensor, menampilkan ekspresi pada layar OLED, menyimpan
identitas dan pengaturan, serta berkomunikasi dengan aplikasi desktop
melalui Wi-Fi atau kabel USB.

Bayangkan robot ini seperti mobil kecil yang memiliki karakter:

-   **Stik PS4** adalah remote untuk mengemudikan mobil dan membuka
    menu.
-   **ESP32** adalah otak yang memproses perintah.
-   **L298N dan motor DC** adalah sistem penggerak roda.
-   **OLED** adalah wajah robot yang menampilkan ekspresi dan informasi.
-   **MPU6050** membantu robot mengetahui kemiringan dan guncangan.
-   **GNSS/GPS TEL0157** menerima informasi lokasi dari satelit.
-   **Wi-Fi/USB** menjadi jalur komunikasi dengan komputer atau aplikasi
    desktop.

Program ini merupakan pengembangan dari program V1.9.12, bukan rancangan
konsep dari nol. Kode mempertahankan sejumlah modul Narayan lama sambil
mengarahkan penggerak utamanya menjadi mobil dua motor DC.

## 2. Gambaran hubungan antarbagian

``` text
                STIK PS4
           Bluetooth / Bluepad32
                    |
                    v
       +---------------------------+
       |       ESP32 NARAYAN       |
       |                           |
       |  Pemroses perintah        |
       |  Mode AI / Manual         |
       |  Personality & ekspresi   |
       |  Memori NVS               |
       |  Pengelola sensor         |
       +---------------------------+
          |        |        |
          |        |        +------------------+
          |        |                           |
          v        v                           v
       L298N     OLED                    Wi-Fi / USB
          |      Wajah                   Aplikasi desktop
          v
      Dua motor DC

       Sensor tambahan ke ESP32:
       - MPU6050 (kemiringan dan gerakan)
       - GNSS TEL0157 (lokasi)
       - Sensor ultrasonik (jarak di depan)
```

Koneksi sensor dan aksesori harus mengikuti pin serta tegangan yang
benar. Diagram ini menjelaskan hubungan fungsi, bukan gambar kabel
berskala.

## 3. Fitur utama robot

### A. Kendali menggunakan stik PS4

Stik PS4 terhubung langsung ke ESP32 melalui Bluetooth dengan library
Bluepad32. Program tidak menggunakan Bluetooth HP sebagai remote.

  Kontrol PS4        Fungsi dalam program
  ------------------ -------------------------------------------------
  Analog kiri        Mengatur gerak maju/mundur dan belok
  L1                 Mengaktifkan atau menonaktifkan penggerak motor
  R1                 Mengubah batas kecepatan secara bertahap
  SHARE              Emergency Stop (E-STOP)
  OPTIONS            Membuka atau menutup menu OLED
  CROSS / X          Memberi respons sapaan/reaksi senang
  CIRCLE / O         Berpindah antara mode AI dan Manual
  D-Pad atas/bawah   Berpindah halaman menu ketika menu terbuka

**Catatan:** fungsi tombol di atas mengikuti pemetaan pada kode.
Perilaku dapat berubah jika pemetaan program diedit.

### B. Penggerak dua motor DC dengan L298N

L298N adalah modul driver motor. ESP32 tidak boleh menggerakkan motor DC
secara langsung karena motor membutuhkan arus lebih besar daripada
kemampuan pin mikrokontroler.

Program mengatur dua sisi motor:

-   Motor kiri: IN1 dan IN2.
-   Motor kanan: IN3 dan IN4.
-   Kecepatan diatur menggunakan sinyal PWM pada pin input driver.
-   Perubahan kecepatan dibuat bertahap (*ramp*) agar gerakan tidak
    langsung menghentak.
-   Batas kecepatan awal disimpan dengan nilai 60%.

Pemetaan pin yang tertulis di program:

  L298N                        ESP32
  ------- --------------------------
  IN1                        GPIO 25
  IN2                        GPIO 26
  IN3                        GPIO 27
  IN4                        GPIO 14
  ENA               Jumper terpasang
  ENB               Jumper terpasang
  GND       GND bersama dengan ESP32

Jumper ENA dan ENB dipertahankan. Program mengatur PWM pada pin
IN1--IN4. Motor harus memakai sumber daya eksternal yang sesuai
spesifikasi motor dan driver. Jangan mengambil daya motor dari pin 3V3
ESP32. Satukan GND sumber motor, L298N, dan ESP32.

Arah maju/mundur aktual bergantung pada polaritas kabel motor dan
pemasangan roda. Jika arah salah, lakukan pemeriksaan dan penyesuaian
konfigurasi setelah pengujian aman.

### C. Sistem keselamatan motor

Program memiliki beberapa lapisan pengaman perangkat lunak:

1.  Motor dalam keadaan nonaktif saat ESP32 baru menyala.
2.  Motor perlu diaktifkan dengan L1 atau perintah `motoron`.
3.  SHARE pada stik mengaktifkan E-STOP.
4.  E-STOP bersifat *latch*: melepas tombol SHARE tidak otomatis
    mengaktifkan motor kembali.
5.  Setelah E-STOP, reset dilakukan melalui USB dengan perintah
    `emergencyreset`. Motor tetap nonaktif sampai diaktifkan lagi.
6.  Perintah gerak memiliki batas waktu (*deadman*). Jika perintah gerak
    tidak diperbarui, motor dihentikan.
7.  Terdapat tugas pengaman motor terpisah yang memeriksa batas waktu
    perintah.
8.  Program membatasi kecepatan awal hingga 60%, kecuali batas tersebut
    diubah.

**Penting:** E-STOP perangkat lunak bukan pengganti sakelar daya fisik.
Untuk pengujian dan penggunaan nyata, sediakan cara memutus daya motor
secara fisik. Uji pertama dengan roda terangkat dan area sekitar kosong.

### D. Wajah OLED dan ekspresi

OLED 128 × 64 berfungsi sebagai wajah sekaligus layar informasi. Program
memiliki sepuluh ekspresi yang didefinisikan di kode:

-   Normal
-   Thinking / berpikir
-   Sorry / sedih atau meminta maaf
-   Blink / berkedip
-   Sleepy / mengantuk
-   Happy / senang
-   Surprised / terkejut
-   Sleep / tidur
-   Thanks / berterima kasih
-   Angry / marah

Ekspresi dapat dipicu oleh interaksi, kondisi koneksi, aktivitas sensor,
dan perintah yang didukung. OLED juga memiliki halaman menu untuk
status, identitas, IMU, GPS, dan jam.

Ekspresi wajah adalah animasi pada layar. Ini bukan gerakan kepala atau
servo fisik.

### E. Personality Engine dan buzzer

Personality Engine memberi robot perilaku karakter sederhana, misalnya
respons ketika diajak berinteraksi, perubahan suasana, mengantuk/tidur,
bangun, atau bereaksi ketika diguncang.

Buzzer pasif pada GPIO23 menghasilkan pola nada untuk notifikasi dan
respons. Suara buzzer **bukan suara manusia dan bukan text-to-speech**.
Program dapat memainkan pola nada seperti sapaan, senang, sedih, atau
peringatan.

Fitur Personality tidak berarti robot memiliki kecerdasan umum atau
model AI lokal yang memahami semua percakapan. Perilakunya berasal dari
aturan dan event yang diprogram.

### F. Sensor MPU6050

MPU6050 adalah sensor gerak yang menggabungkan akselerometer dan
giroskop. Pada program ini sensor digunakan untuk memperkirakan:

-   Kemiringan depan/belakang (*pitch*).
-   Kemiringan kiri/kanan (*roll*).
-   Kondisi diam, bergerak, atau diguncang.
-   Indikasi benturan.
-   Indikasi kemungkinan jatuh berdasarkan pola jatuh bebas yang diikuti
    benturan.

Program menyediakan pembacaan status dan kalibrasi gyro. Hasil deteksi
adalah indikasi dari ambang sensor, bukan pengukuran keselamatan
tersertifikasi. Ambang perlu diuji dan disesuaikan dengan bentuk serta
berat robot.

### G. GNSS/GPS TEL0157

Modul DFRobot TEL0157 (berbasis Quectel L76K menurut komentar kode)
digunakan untuk memperoleh informasi posisi dari satelit.

Fitur yang disediakan kode antara lain:

-   Membaca status GNSS dan informasi lokasi.
-   Menyimpan hingga delapan lokasi/waypoint di memori.
-   Menampilkan daftar lokasi tersimpan.
-   Mengatur radius GPS lock/geofence.
-   Memberi indikasi ketika posisi keluar dari radius yang ditentukan.
-   Memilih lokasi tujuan melalui perintah `goto` dan menghentikannya
    dengan `gotostop`.

GPS membutuhkan penerimaan satelit yang memadai. Di dalam ruangan, dekat
gedung tinggi, atau saat antena tertutup, posisi bisa lambat diperoleh
atau tidak akurat.

**Batas penting:** keberadaan GPS dan perintah `goto` tidak otomatis
berarti robot dapat bernavigasi aman ke lokasi seperti mobil otonom.
Kode harus diuji lebih lanjut bersama sensor, mekanik, dan algoritma
navigasi. GPS juga bukan sensor untuk menghindari rintangan.

### H. Sensor ultrasonik dan jelajah

Program juga memuat sensor ultrasonik dengan pin TRIG GPIO13 dan ECHO
GPIO34. Sensor ini digunakan oleh rutinitas jelajah untuk mengukur jarak
di depan dan membantu mendeteksi halangan.

Kode menyediakan perintah `explore`, `explorestop`, dan `jalan on|off`.
Fitur jelajah memiliki syarat motor diaktifkan dan mode robot sesuai
ketentuan program.

Jelajah otomatis ini adalah perilaku eksperimental berbasis sensor
jarak, bukan sistem navigasi otonom lengkap. Sensor harus dipasang
menghadap arah yang benar. Jika memakai HC-SR04 dengan keluaran ECHO 5V,
gunakan pembagi tegangan atau level shifter sebelum masuk ke GPIO34
ESP32.

### I. Wi-Fi dan aplikasi desktop

Program menyediakan koneksi Wi-Fi untuk komunikasi dengan aplikasi
desktop melalui protokol URMK:

-   TCP port **7788** untuk koneksi aplikasi.
-   UDP port **7789** untuk penemuan/perkenalan perangkat.
-   Pesan identitas/status dikirim dengan awalan `@URMK`.
-   Program hanya menerima satu klien TCP aktif pada satu waktu.
-   Wi-Fi memakai SSID dan kata sandi yang disimpan pada NVS.

Kredensial Wi-Fi awalnya perlu disetel melalui USB dengan perintah
`setwifi`. Setelah tersambung, aplikasi desktop dapat melakukan
komunikasi melalui protokol yang tersedia.

Program juga menyediakan perintah `chat <teks>` dan `say <teks>` pada
jalur USB/Wi-Fi. Perlu dipahami bahwa implementasi `chat` yang terlihat
pada firmware ini menerima teks, membatasi panjangnya, lalu mengirim
notifikasi/ACK bahwa pesan diterima. Perintah tersebut **belum
membuktikan adanya koneksi ke model AI/LLM atau mesin percakapan
desktop**. Integrasi AI percakapan harus disediakan dan diuji pada
aplikasi desktop atau firmware tambahan.

Kode mempertahankan bentuk data status URMK lama, termasuk sebuah objek
`servo` berisi nilai kompatibilitas dengan status `SSC: REMOVED`. Objek
tersebut hanya untuk menjaga bentuk skema lama; bukan berarti servo atau
SSC masih aktif.

### J. USB Serial

ESP32 dapat dihubungkan ke komputer melalui kabel USB data. Serial
berjalan pada **115200 baud**.

USB digunakan untuk:

-   Konfigurasi Wi-Fi.
-   Membaca status dan diagnostik.
-   Mengatur identitas/profil.
-   Kalibrasi sensor.
-   Mengatur motor dan pengujian pin.
-   Mereset E-STOP.
-   Melihat pesan boot dan log.

Tidak semua perintah konfigurasi tersedia melalui Wi-Fi. Sejumlah
perintah penting sengaja dibatasi untuk USB.

### K. Identitas dan memori NVS

NVS adalah memori non-volatile di ESP32. Data tertentu tetap tersimpan
walaupun robot dimatikan, misalnya:

-   Identitas dan nama robot.
-   Profil perangkat.
-   Kredensial Wi-Fi.
-   Batas kecepatan motor.
-   Pengaturan arah motor kiri/kanan.
-   Pengaturan Personality/idle.
-   Offset kalibrasi gyro.
-   Data waypoint GNSS.
-   Kunci tautan URMK.

NVS bukan penyimpanan cloud. Data tersimpan di memori internal ESP32.

### L. Jam WIB dan informasi kesehatan sistem

Kode mengatur zona waktu WIB dan memulai sinkronisasi waktu melalui NTP
saat Wi-Fi tersedia. Terdapat fitur jam, pengingat jam tertentu, dan
perhitungan waktu sholat yang bergantung pada waktu serta koordinat
GNSS.

Perintah `health` menampilkan informasi kesehatan sistem seperti uptime,
memori bebas, status OLED, IMU, GNSS, NTP, Wi-Fi, dan E-STOP. Ini adalah
monitor status, bukan diagnosis otomatis untuk seluruh kerusakan
hardware.

------------------------------------------------------------------------

## 4. Mode AI dan Mode Manual

Program mendefinisikan dua mode:

-   **Manual:** pengemudi mengendalikan arah gerak dengan stik PS4.
-   **AI:** mode yang dipakai oleh perilaku otomatis/Personality dan
    rutinitas jelajah yang tersedia di firmware.

Berpindah mode dilakukan dengan tombol CIRCLE. Nama "AI" di sini merujuk
pada logika otomatis yang ditanamkan di program. Jangan mengartikannya
sebagai bukti bahwa firmware sudah menjalankan model AI generatif atau
dapat memahami perintah bahasa bebas secara mandiri.

Aplikasi desktop tetap menjadi jalur komunikasi melalui Wi-Fi/USB,
tetapi fungsi yang benar-benar dapat dilakukan aplikasi bergantung pada
protokol dan implementasi aplikasi desktop yang cocok.

## 5. Daftar perintah yang tersedia

Perintah diketik melalui Serial Monitor USB atau jalur jaringan sesuai
pembatasan masing-masing perintah.

  -----------------------------------------------------------------------
  Perintah                            Kegunaan
  ----------------------------------- -----------------------------------
  `help`                              Melihat daftar perintah

  `identity`                          Melihat identitas robot

  `status`                            Melihat status umum

  `health`                            Melihat kesehatan sistem

  `wifi`                              Melihat status Wi-Fi

  `setname <nama>`                    Mengubah nama robot

  `setprofile <n>`                    Mengatur profil perangkat

  `setwifi <ssid>\|<password>`        Menyimpan Wi-Fi

  `clearwifi`                         Menghapus konfigurasi Wi-Fi

  `urmk.info`                         Meminta informasi perangkat URMK

  `urmk.hello`                        Meminta identitas/status perangkat

  `urmk.auth <nonce_hex>`             Meminta bukti autentikasi URMK

  `motoron`                           Mengaktifkan izin motor

  `motoroff`                          Menonaktifkan motor

  `drive <x> <y> [ms]`                Mengirim perintah gerak dengan
                                      durasi

  `motorstop`                         Menghentikan motor

  `motorspeed <10..100>`              Mengubah batas kecepatan

  `motorinvert l` / `motorinvert r`   Membalik arah sisi motor

  `motortest`                         Menguji motor; roda wajib terangkat

  `motorraw 1..4`                     Menguji satu input driver; USB saja

  `emergencyreset`                    Mereset latch E-STOP; USB saja

  `imu`                               Membaca data MPU6050

  `imustatus`                         Melihat status MPU6050

  `imucal`                            Kalibrasi gyro saat robot diam

  `imuclear`                          Menghapus offset gyro

  `gps`                               Melihat status GNSS

  `gpssave <nama>`                    Menyimpan waypoint

  `gpslist`                           Melihat waypoint

  `gpslock <radius_m>`                Mengatur radius geofence

  `gpsunlock`                         Menonaktifkan GPS lock

  `explore [detik]`                   Memulai rutinitas jelajah

  `explorestop`                       Menghentikan jelajah

  `jalan on` / `jalan off`            Mengaktifkan/menonaktifkan jelajah
                                      otomatis saat idle

  `chat <teks>`                       Mengirim teks melalui jalur chat
                                      bridge

  `say <teks>`                        Memicu respons suara buzzer sesuai
                                      implementasi

  `personality on/off`                Mengaktifkan/menonaktifkan
                                      Personality

  `time`                              Melihat waktu

  `hourly on/off`                     Mengatur pengingat jam

  `prayer on/off`                     Mengatur pengingat waktu sholat
  -----------------------------------------------------------------------

Daftar di atas adalah ringkasan perintah yang didefinisikan kode. Hak
aksesnya berbeda: beberapa perintah hanya bisa dilakukan melalui USB,
sedangkan perintah tertentu tersedia melalui Wi-Fi.

------------------------------------------------------------------------

## 6. Perangkat keras dan koneksi

  Komponen               Pin ESP32 / koneksi yang ditulis dalam program
  ---------------------- ------------------------------------------------
  L298N IN1              GPIO25
  L298N IN2              GPIO26
  L298N IN3              GPIO27
  L298N IN4              GPIO14
  OLED SDA               GPIO21
  OLED SCL               GPIO22
  MPU6050 SDA            GPIO21
  MPU6050 SCL            GPIO22
  GNSS TEL0157 SDA/D-T   GPIO21 (I2C)
  GNSS TEL0157 SCL/C-R   GPIO22 (I2C)
  Buzzer pasif           GPIO23
  LED PS4                GPIO2
  LED RGB merah          GPIO18
  LED RGB hijau          GPIO19
  LED RGB biru           GPIO5
  Ultrasonik TRIG        GPIO13
  Ultrasonik ECHO        GPIO34

OLED, MPU6050, dan GNSS menggunakan bus I2C yang sama pada GPIO21/22
sesuai kode. Pastikan alamat I2C perangkat tidak bentrok dan modul GNSS
berada pada mode I2C.

**Peringatan kelistrikan:** - Pastikan tegangan suplai tiap modul sesuai
spesifikasi modulnya. - Jangan menghubungkan sinyal ECHO 5V HC-SR04
langsung ke ESP32. - Gunakan catu daya motor terpisah yang sesuai;
satukan ground. - Jangan mengubah kabel saat sistem menyala. - Periksa
polaritas dan arus motor sebelum pengujian. - Pin GPIO dan konfigurasi
dapat perlu disesuaikan jika board berbeda dari ESP32 klasik yang
ditargetkan.

## 7. Hal yang dihapus atau tidak digunakan lagi

Arah versi ini adalah robot mobil, bukan robot humanoid dengan aktuator
servo. Karena itu:

-   Bluetooth HP sebagai controller tidak digunakan.
-   RTRobot SSC tidak digunakan sebagai pengendali aktuator.
-   Sistem servo/gerakan humanoid tidak menjadi penggerak robot.
-   Penggerak utama menggunakan dua motor DC melalui L298N.

Beberapa nama atau struktur data lama dapat tetap muncul untuk
kompatibilitas protokol desktop. Contohnya properti `servo` pada JSON
URMK yang diberi status `REMOVED`; itu bukan bukti perangkat servo masih
dikendalikan.

## 8. Hal yang belum boleh dianggap selesai

Dokumentasi ini menjelaskan apa yang tertulis di file program. Hal-hal
berikut tetap perlu pengujian nyata:

1.  Kompilasi firmware dengan versi board package ESP32 dan Bluepad32
    yang sesuai.
2.  Pairing dan koneksi stik PS4 yang benar-benar digunakan.
3.  Arah maju/mundur dan kiri/kanan pada motor.
4.  Kesesuaian PWM dengan driver L298N dan karakter motor.
5.  Fungsi E-STOP dan pemutusan daya fisik.
6.  Kestabilan Wi-Fi, TCP, UDP, dan kecocokan protokol dengan aplikasi
    desktop lama.
7.  Pembacaan OLED, MPU6050, GNSS, buzzer, LED, dan ultrasonik.
8.  Rutinitas jelajah dan GPS di lingkungan terbuka serta kondisi nyata.
9.  Keamanan autentikasi dan penyimpanan kredensial.

File program sendiri menyatakan bahwa E-STOP perangkat lunak bukan
pengganti sakelar daya fisik. Selain itu, komentar kode menyebut Link
Key bukan secure element dan dapat dibaca oleh pihak yang memiliki akses
USB. Lindungi akses fisik ke port USB dan jangan menganggap protokol ini
sudah aman untuk penggunaan publik tanpa audit keamanan.

## 9. Cara uji awal yang disarankan

Lakukan bertahap, jangan langsung menguji robot di lantai:

1.  Pastikan wiring, polaritas, tegangan, dan ground sudah benar.
2.  Lepaskan roda dari lantai atau angkat seluruh mobil pada penyangga
    yang kokoh.
3.  Unggah firmware dan buka Serial Monitor pada 115200 baud.
4.  Pastikan ESP32 menyala dan menampilkan status awal.
5.  Hubungkan stik PS4 dan periksa indikator koneksi.
6.  Pastikan motor tetap nonaktif saat boot.
7.  Aktifkan motor dengan L1, uji analog perlahan, lalu nonaktifkan
    lagi.
8.  Uji SHARE/E-STOP dan pastikan motor berhenti.
9.  Reset E-STOP melalui USB dengan `emergencyreset`; aktifkan motor
    kembali hanya setelah area aman.
10. Uji OLED, MPU6050, GNSS, buzzer, Wi-Fi, dan komunikasi desktop satu
    per satu.
11. Uji jelajah hanya setelah sensor jarak, arah motor, dan tombol
    penghentian dipastikan bekerja.

Jika motor berputar terbalik atau sisi kiri/kanan tertukar, hentikan
pengujian dan koreksi wiring atau konfigurasi. Jangan melakukan
perubahan kabel ketika motor masih mendapat daya.

------------------------------------------------------------------------

## 10. Kesimpulan sederhana

Narayan Smart Car adalah mobil robot ESP32 yang dapat dikemudikan
memakai stik PS4. Robot memiliki layar wajah OLED, respons karakter
sederhana, sensor gerak, penerima lokasi GNSS, sensor jarak, penyimpanan
pengaturan, dan komunikasi komputer melalui Wi-Fi atau USB.

Fokus utama program adalah menggabungkan kendali mobil, karakter
Narayan, pembacaan sensor, dan komunikasi desktop dalam satu firmware.
Fitur otomatis seperti jelajah masih harus diuji dan disempurnakan.
Koneksi aplikasi desktop juga harus dicocokkan dengan versi aplikasi
yang digunakan.

**Status dokumen:** penjelasan berdasarkan pemeriksaan kode
`Narayan Smart Car.ino` yang diberikan. Dokumen ini bukan sertifikat
bahwa firmware telah berhasil dikompilasi atau diuji pada perangkat
fisik.
