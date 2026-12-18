# Panduan Narayan Smart Car v2.1

## Perubahan pada v2.1

1. **LED RGB**
   - Merah: E-STOP sedang aktif.
   - Hijau: stik PS4 terhubung.
   - Biru: sistem motor diaktifkan/nonaktifkan (L1).
   - LED biru tidak lagi menunjukkan koneksi Wi-Fi.

2. **Jam WIB**
   - Sinkronisasi NTP menggunakan zona waktu `WIB-7` secara langsung.
   - ESP32 harus tersambung ke Wi-Fi agar waktu dapat disinkronkan.

3. **E-STOP dan E-START**
   - SHARE: aktifkan E-STOP. Motor langsung dihentikan dan status E-STOP dikunci.
   - Tahan OPTIONS selama 2 detik: reset E-STOP.
   - Setelah reset, motor tetap OFF. Tekan L1 untuk mengaktifkan motor kembali.
   - Alternatif reset melalui USB Serial: `emergencyreset`, lalu tekan L1 atau kirim `motoron`.
   - E-STOP perangkat lunak bukan pengganti sakelar daya fisik.

4. **Menu OLED**
   - Saat berpindah halaman, OLED menampilkan judul halaman terlebih dahulu.
   - Halaman: Status, Identitas, MPU6050, GNSS, Jam, Fungsi Tombol PS4, dan Fungsi LED.
   - OPTIONS ketuk singkat: buka/tutup menu.
   - D-pad UP/DOWN: pindah halaman.
   - Tombol BOOT ESP32 tekan singkat: halaman berikutnya.

5. **Informasi dan orientasi**
   - Halaman Identitas menampilkan nama robot, ID, dan firmware v2.1.
   - Halaman Fungsi Tombol dan Fungsi LED menjelaskan pemetaan kontrol.
   - Halaman MPU6050 menampilkan arah kemiringan, aktivitas, pitch, roll, dan gyro.
   - Kombinasi arah seperti DEPAN-KIRI dapat ditampilkan jika kedua sumbu melewati ambang.
   - Arah fisik DEPAN/BELAKANG/KIRI/KANAN bergantung pada orientasi pemasangan MPU6050. Verifikasi tanda arah saat pengujian fisik.

6. **Personality Engine**
   - `voiceFollow()` dipulihkan agar perubahan ekspresi kembali memicu respons buzzer.
   - Personality spontan, ekspresi wajah, animasi mata, dan interaksi tetap dipertahankan.
   - Sistem servo/SSC tidak ditambahkan kembali.

## Kontrol PS4 DualShock 4

| Kontrol | Fungsi |
|---|---|
| Analog kiri | Maju, mundur, belok |
| L1 | Motor ON/OFF |
| R1 | Mengubah batas kecepatan |
| SHARE | E-STOP |
| OPTIONS ketuk | Buka/tutup menu OLED |
| OPTIONS tahan 2 detik | E-START / reset latch E-STOP |
| CROSS / X | Sapaan/interaksi personality |
| CIRCLE / O | Ganti mode AI/MANUAL |
| D-pad UP/DOWN | Navigasi menu OLED |

## Catatan pengujian

- Target board: ESP32 klasik WROOM-32 / ESP32 DevKit V1.
- Driver motor: L298N.
- Motor tetap nonaktif saat boot.
- Sebelum menguji motor, angkat roda dari lantai dan pastikan arah motor benar.
- Periksa bahwa E-STOP mematikan motor dan E-START hanya membuka latch; motor harus tetap OFF sampai L1 ditekan.
- Periksa orientasi MPU6050 dengan memiringkan robot satu arah pada satu waktu. Jika arah depan/belakang atau kiri/kanan terbalik, kalibrasi pemetaan tanda sesuai posisi sensor.

**Status validasi:** perubahan sumber dan keseimbangan tanda kurung telah diperiksa secara statis. Firmware belum dikompilasi dengan Arduino IDE/Bluepad32 toolchain dan belum diuji pada perangkat fisik. Lakukan Verify/Compile di Arduino IDE sebelum mengunggah ke ESP32.
