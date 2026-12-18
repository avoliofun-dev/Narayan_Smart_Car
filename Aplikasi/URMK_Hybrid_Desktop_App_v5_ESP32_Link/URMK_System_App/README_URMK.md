# URMK Unified System App

## Dokumen pengembangan
- `PANDUAN_ROBOT_ESP32.md`: tab **Robot ESP32** — baca/verifikasi robot Narayan (firmware v3.3) lewat USB, Bluetooth, atau WiFi.
- `ARSITEKTUR_MASTER_KEY_HYBRID.md`: desain resmi Model B — satu Owner Master Key untuk banyak robot, otorisasi lokal, dan operasi mandiri setelah USB dilepas. Statusnya desain; belum diterapkan ke kode.
- `ROADMAP_PENGEMBANGAN_URMK.md`: roadmap Tahap 3–5 dan kriteria penyelesaian.

## Catatan implementasi Hybrid\nLihat `HYBRID_IMPLEMENTATION_NOTES.md` untuk alur tiga lapisan kunci, penyelarasan dua dokumen konsep, dan batasan prototype.\n\n## Tujuan
Satu aplikasi desktop untuk mengakses modul URMK:
- Dashboard dan autentikasi Owner
- Deteksi USB URMK
- Pembuatan/penggantian pasangan kunci
- Pendaftaran public key tepercaya
- Status sesi, pencabutan kunci, dan audit log
- Robot simulator dengan gerbang sesi Owner\n- Hybrid Fleet Manager: Fleet Operation Key bertanda tangan Owner, identitas unik per robot, local authorization lease, multi-robot simulator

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
5. Jika berhasil, sesi Owner dibuka.
6. Buka tab **Hybrid Fleet** untuk membuat Fleet Operation Key yang ditandatangani Owner.
7. Daftarkan beberapa robot simulasi, muat/verifikasi Fleet Key, lalu berikan otorisasi per robot.
8. Setelah otorisasi lokal diterbitkan, uji **Simulasikan USB Dilepas**. Robot yang memiliki lease valid tetap dapat menjalankan tugas simulasi.

## Catatan penting
- Engine autentikasi utama yang dipakai aplikasi terpadu ini adalah `urmk_stage2.py`.
- Pada Linux, sesi default berada di `/dev/shm/urmk` (tmpfs/RAM). Pada Windows, fallback memakai folder temporary OS; ini bukan RAM murni. Untuk pengujian konsep sesi RAM, gunakan Linux/WSL.
- `urmk-robot.service` adalah contoh systemd dan belum divalidasi pada robot nyata.
- Robot simulator bukan driver motor/hardware. Integrasi perangkat fisik membutuhkan controller/firmware, protokol komunikasi, sensor, dan interlock yang diuji terpisah.
- Flashdisk biasa dapat dikloning; passphrase kuat tetap penting. Ini bukan hardware security key.
- Fleet Operation Key merupakan pasangan Ed25519 terpisah yang sertifikatnya ditandatangani Owner Master Key. Private Fleet Key tetap di USB; setiap robot menyimpan lease lokal bertanda tangan dan public key Fleet.
- Penghapusan USB tidak menghapus lease lokal. Lease dibatasi TTL; pencabutan pada robot offline baru diketahui setelah sinkronisasi/revoke lokal.
- Jangan menganggap autentikasi Owner sebagai fitur keselamatan. Emergency stop hardware, sensor, interlock, dan proteksi gerak harus berdiri sendiri.
- Aplikasi ini merupakan integrasi prototype dari modul yang disertakan, bukan sertifikasi keamanan atau keselamatan.


## Penyelarasan dua konsep sumber
Dokumen Tahap 1 menyebut USB Fleet Key harus terus terpasang; dokumen Model B Hybrid menyebut robot tetap mandiri setelah USB dilepas. Keduanya bertentangan bila diberlakukan sekaligus. Prototype ini mengikuti Model B Hybrid yang telah dipilih: USB dipakai untuk autentikasi/penerbitan lease, bukan syarat operasi terus-menerus. Lease tetap memiliki TTL dan mekanisme revoke. Jika dibutuhkan, mode wajib-USB dapat ditambahkan sebagai kebijakan terpisah.
