# URMK Hybrid — Catatan Implementasi Desktop

## Apa yang berubah pada ZIP ini
Aplikasi utama tetap aplikasi desktop Python/Tkinter yang berasal dari `URMK_Unified_System_App.zip`. Implementasi Hybrid Fleet ditambahkan ke dalam aplikasi tersebut, bukan menggantinya dengan web app.

### Tiga lapisan kunci
1. **Owner Master Key** — tetap menggunakan identitas Owner utama/cadangan Ed25519 yang sudah ada.
2. **Fleet Operation Key** — pasangan Ed25519 terpisah yang dibuat di `URMK/fleet/`. Manifest Fleet ditandatangani oleh Owner Master Key.
3. **Robot Identity** — setiap robot simulasi memiliki `robot_id`, pasangan Ed25519 unik, dan fingerprint sendiri.

### Alur operasi
1. Siapkan USB URMK dengan Owner key yang sudah terdaftar sebagai trusted key.
2. Login melalui tab Dashboard & Login.
3. Pada tab Hybrid Fleet, buat Fleet Operation Key pada USB.
4. Daftarkan robot simulasi.
5. Muat/verifikasi Fleet Operation Key.
6. Pilih robot dan berikan otorisasi. Fleet Key menandatangani lease lokal yang terikat ke robot ID dan fingerprint identitasnya.
7. Gunakan **Simulasikan USB Dilepas**. Robot yang sudah memiliki lease valid tetap dapat menjalankan tugas simulasi.
8. Revoke robot untuk menguji pencabutan akses lokal.

## Penyelarasan dua dokumen konsep
Satu dokumen Tahap 1 menyebut Fleet Key harus terus terpasang selama operasi; dokumen Model B Hybrid yang dipilih menyebut robot tetap mandiri setelah USB dilepas. Kedua aturan ini saling bertentangan jika diterapkan sekaligus.

Versi ini mengikuti Model B Hybrid: USB diperlukan untuk autentikasi dan penerbitan otorisasi, bukan untuk operasi terus-menerus. Lease lokal memiliki TTL. Pencabutan pada robot offline memerlukan sinkronisasi; prototype belum memiliki jaringan sinkronisasi fleet.

## Cara menjalankan di Windows
1. Install Python 3.10+ dari python.org dan aktifkan **Add Python to PATH**.
2. Ekstrak ZIP.
3. Jalankan `Install_Dependency.bat`.
4. Jalankan `Jalankan_URMK.bat`.

## Validasi yang dilakukan
- Semua file Python lolos pemeriksaan sintaks/compile.
- Uji tanda tangan Owner → Fleet lulus.
- Uji tanda tangan Fleet → local robot lease lulus.
- Uji proof-of-possession identitas robot lulus.

## Batasan yang belum selesai
- Ini desktop simulator, belum .EXE installer.
- USB detection yang ada tetap bergantung pada modul/platform Windows dan folder URMK.
- Fleet key pada USB biasa dapat disalin; belum memakai secure element/hardware token.
- Robot private identity key pada simulator disimpan lokal tanpa hardware-backed keystore.
- Lease lokal disimpan pada disk dan TTL; belum ada secure storage/TPM integration.
- Belum ada network transport, agent pada robot fisik, controller adapter, telemetry hardware, secure boot, atau uji keselamatan bench.
- Emergency Stop pada aplikasi hanya simulasi. E-stop hardware wajib independen.
- Jangan hubungkan modul simulator ini ke motor atau aktuator robot sungguhan.
