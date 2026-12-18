# URMK Unified System App

## Tujuan
Satu aplikasi desktop untuk mengakses modul URMK:
- Dashboard dan autentikasi Owner
- Deteksi USB URMK
- Pembuatan/penggantian pasangan kunci
- Pendaftaran public key tepercaya
- Status sesi, pencabutan kunci, dan audit log
- Robot simulator dengan gerbang sesi Owner

## Menjalankan di Windows
1. Install Python 3.10 atau lebih baru dari python.org dan aktifkan opsi **Add Python to PATH**.
2. Buka folder ini.
3. Jalankan `Install_Dependency.bat` satu kali.
4. Jalankan `Jalankan_URMK.bat`.

Atau lewat terminal:
```bat
py -3 -m pip install -r requirements.txt
py -3 URMK_System_App.py
```

## Menjalankan di Linux
```bash
python3 -m pip install -r requirements.txt
python3 URMK_System_App.py
```

## Alur setup awal
1. Siapkan flashdisk URMK dengan folder `URMK/owner` dan `URMK/backup` berisi pasangan private/public key.
2. Buka tab **Keamanan & Audit** lalu pilih **Daftarkan Public Key USB** pada komputer/robot yang dipercaya.
3. Pilih USB dan Owner Utama atau Cadangan di Dashboard.
4. Masukkan passphrase. Autentikasi menggunakan challenge-response Stage 2.
5. Jika berhasil, sesi sementara dibuka dan perintah simulator diizinkan.

## Catatan penting
- Engine autentikasi utama yang dipakai aplikasi terpadu ini adalah `urmk_stage2.py`.
- Pada Linux, sesi default berada di `/dev/shm/urmk` (tmpfs/RAM). Pada Windows, fallback memakai folder temporary OS; ini bukan RAM murni. Untuk pengujian konsep sesi RAM, gunakan Linux/WSL.
- `urmk-robot.service` adalah contoh systemd dan belum divalidasi pada robot nyata.
- Robot simulator bukan driver motor/hardware. Integrasi perangkat fisik membutuhkan controller/firmware, protokol komunikasi, sensor, dan interlock yang diuji terpisah.
- Flashdisk biasa dapat dikloning; passphrase kuat tetap penting. Ini bukan hardware security key.
- Jangan menganggap autentikasi Owner sebagai fitur keselamatan. Emergency stop hardware, sensor, interlock, dan proteksi gerak harus berdiri sendiri.
- Aplikasi ini merupakan integrasi prototype dari modul yang disertakan, bukan sertifikasi keamanan atau keselamatan.
