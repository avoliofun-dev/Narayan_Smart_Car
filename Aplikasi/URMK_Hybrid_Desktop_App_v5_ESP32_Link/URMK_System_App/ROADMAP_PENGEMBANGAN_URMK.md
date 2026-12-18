# ROADMAP RESMI PENGEMBANGAN URMK
## Universal Robot Master Key — Unified System App

**Dokumen:** ROADMAP_PENGEMBANGAN_URMK.md  
**Versi dokumen:** 1.0  
**Status:** Rencana pengembangan  
**Basis:** URMK_System.zip dan URMK Unified System App

---

## 1. Tujuan akhir

URMK dikembangkan menjadi satu sistem terpusat untuk:
1. Mengelola identitas Owner utama dan Owner cadangan.
2. Memverifikasi hak akses Owner secara kriptografis.
3. Mengelola perangkat USB, pasangan kunci, trusted keys, dan pencabutan kunci.
4. Menerbitkan, memeriksa, dan mengakhiri sesi akses.
5. Memberikan otorisasi kepada robot/perangkat yang terdaftar.
6. Mencatat aktivitas autentikasi dan perintah sebagai audit trail.
7. Menyediakan dashboard pemantauan dan pengelolaan robot.

**Batas penting:** URMK adalah sistem identitas dan otorisasi. URMK tidak menggantikan emergency stop fisik, safety controller, sensor keselamatan, interlock, atau mekanisme fail-safe robot.

## 2. Kondisi basis saat ini

### Modul sumber yang tersedia
- `urmk_app.py`: deteksi folder URMK pada drive dan autentikasi dasar.
- `urmk_keygen.py`: pembuatan/pemeriksaan pasangan kunci Ed25519, passphrase, fingerprint, dan pembaruan trusted keys.
- `urmk_newusb.py`: persiapan flashdisk baru dan penyalinan folder kunci cadangan.
- `urmk_stage2.py`: challenge-response, sesi bertenggat, status/logout, pembatasan percobaan, daftar revoke, audit, dan demo robot CLI.
- `urmk_desktop.py`, `urmk_watcher.py`, serta file BAT: antarmuka Windows/WSL dan watcher USB.
- `URMK_System_App.py`: dashboard terpadu untuk login, USB, kunci, security/audit, dan robot simulator.

### Status integrasi
Aplikasi terpadu menggunakan `urmk_stage2.py` sebagai mesin autentikasi/sesi. Modul pembuatan kunci dan USB dipanggil dari aplikasi yang sama. Simulator adalah simulasi grid lokal, bukan driver robot fisik.

### Batasan yang harus diselesaikan
- Jalur sesi Linux menggunakan `/dev/shm/urmk`; fallback Windows menggunakan temporary directory OS dan **bukan jaminan penyimpanan RAM murni**.
- Dukungan Windows, WSL, Linux, pencabutan kunci, dan deteksi USB perlu diuji lintas lingkungan.
- Watcher USB dan aplikasi desktop lama masih merupakan modul pendamping; belum seluruh perilakunya dilebur ke satu lifecycle aplikasi.
- Belum ada protokol komunikasi atau driver untuk robot fisik.
- Belum ada manajemen multi-robot terpusat yang lengkap.
- Belum ada paket installer/EXE dan rangkaian pengujian keamanan formal.

---


## KEPUTUSAN ARSITEKTUR BARU — MODEL B MASTER KEY HYBRID

Owner telah memilih **Model B — Master Key Hybrid**. Keputusan ini menjadi dasar Tahap 3 dan Tahap 4. Detail normatif berada di `ARSITEKTUR_MASTER_KEY_HYBRID.md`.

Prinsip yang wajib diterapkan:
- Satu Owner Master Key dapat mengotorisasi banyak robot.
- Setelah autentikasi berhasil, setiap robot memiliki otorisasi lokal dan tetap menjalankan tugas yang sah meskipun USB dicabut.
- Keberadaan USB bukan syarat validitas sesi setelah autentikasi.
- Otorisasi dan sesi dikelola per `robot_id`, dengan scope dan masa berlaku/kebijakan.
- Logout Owner, pencabutan kunci, pencabutan otorisasi robot, pembatalan tugas, dan Emergency Stop adalah tindakan berbeda.
- Robot offline tidak dapat mengetahui pencabutan baru sampai menerima pembaruan; batas ini harus ditangani dengan kebijakan lease dan sinkronisasi revocation.
- E-stop dan safety controller selalu independen dari URMK.

**Status:** keputusan desain telah ditetapkan; kode belum diubah. Jangan menganggap perilaku Model B sudah tersedia pada aplikasi sampai refaktor dan pengujian selesai.

---

## 3. Tahap pengembangan

## TAHAP 3 — UNIFIED SECURITY & OWNER IDENTITY
**Prioritas:** Paling tinggi  
**Tujuan:** Menjadikan identitas Owner, autentikasi, sesi, dan pengelolaan kunci konsisten serta dapat diaudit.

### 3.1 Identitas dan peran Owner
- Tetapkan identitas Owner utama dan Owner cadangan secara eksplisit.
- Setiap public key memiliki fingerprint, label pemilik/peran, status aktif/revoked, tanggal pendaftaran, dan metadata perangkat.
- Pastikan Owner cadangan adalah identitas/kunci tersendiri, bukan salinan private key Owner utama.
- Tampilkan status kedua identitas di dashboard tanpa pernah menampilkan private key atau passphrase.

### 3.2 Proses autentikasi
- Pertahankan challenge-response Ed25519.
- Pastikan challenge acak, sekali pakai, terikat pada identitas robot, dan memiliki batas waktu.
- Pastikan autentikasi gagal jika key tidak dikenal, revoked, format salah, passphrase salah, atau challenge kedaluwarsa.
- Terapkan pembatasan percobaan dan jeda penguncian secara konsisten.
- Jangan mengirim passphrase melalui argumen command line atau menuliskannya ke log.
- Pastikan pencabutan key berlaku pada autentikasi berikutnya dan sesi aktif terkait dapat dihentikan sesuai kebijakan.

### 3.3 Manajemen USB dan kunci
- Satukan scan, pilih drive, buat USB baru, salin backup, validasi struktur, dan verifikasi fingerprint.
- Beri peringatan sebelum overwrite.
- Verifikasi hasil salinan backup dengan hash dan pemeriksaan pasangan kunci.
- Jangan pernah memformat drive secara otomatis.
- Berikan prosedur pemulihan jika USB utama hilang/rusak.
- Tambahkan ekspor/backup public-key registry; private key tidak boleh ikut diekspor tanpa tindakan eksplisit dan perlindungan.

### 3.4 Sesi dan keamanan platform
- Definisikan satu format sesi yang konsisten: robot ID, fingerprint key, peran, waktu terbit, waktu kedaluwarsa, dan status.
- Terapkan TTL, logout, invalidasi saat revoke, serta pemeriksaan sesi pada setiap aksi yang dilindungi.
- Evaluasi penyimpanan sesi per OS. Untuk klaim sesi di RAM, gunakan platform/mekanisme yang benar-benar menjamin karakteristik tersebut; jangan menyebut temporary folder Windows sebagai RAM.
- Pertimbangkan proteksi file konfigurasi, trusted keys, revoked list, dan audit log dari perubahan tidak sah.
- Batasi permission folder dan file sesuai kebutuhan.

### 3.5 Audit dan pengujian
- Catat login berhasil/gagal, key terdaftar, key dicabut, sesi dibuka/ditutup, timeout, dan perintah yang ditolak.
- Log tidak boleh memuat passphrase, private key, atau data rahasia.
- Buat pengujian otomatis untuk validasi signature, perubahan challenge, replay, key salah, key revoked, lockout, TTL, logout, dan backup USB.
- Buat self-test yang hasilnya dapat dibaca dari dashboard.

### Kriteria selesai Tahap 3
- Owner utama dan cadangan dapat diverifikasi secara terpisah.
- Key tidak dikenal dan revoked selalu ditolak.
- Sesi kedaluwarsa/logout/revoke tidak dapat dipakai kembali.
- Audit log mencatat kejadian penting tanpa rahasia.
- Alur USB baru dan backup terverifikasi.
- Pengujian otomatis inti lulus di setiap OS target yang dinyatakan didukung.

**Deliverable:** Unified Security Engine, Owner/Key Registry, Session Manager, USB Manager, Audit & Security Test Report.

---

## TAHAP 4 — ROBOT INTEGRATION
**Prioritas:** Setelah Tahap 3 lulus  
**Tujuan:** Menghubungkan otorisasi URMK ke robot fisik secara aman dan terukur.

### 4.1 Arsitektur koneksi
- Tentukan perangkat komputasi robot/gateway yang menjalankan URMK verifier.
- Tentukan transport yang sesuai (misalnya USB lokal, serial, Ethernet, atau Wi-Fi terlindungi) berdasarkan hardware yang dipilih.
- Definisikan protokol pesan dengan versi, robot ID, nonce/challenge, timestamp atau counter, jenis perintah, dan signature/MAC yang sesuai.
- Gunakan autentikasi dua arah bila arsitektur dan perangkat mendukungnya.
- Jangan menganggap dashboard web sebagai otoritas keamanan; pemeriksaan hak akses harus dilakukan di sisi robot/gateway.

### 4.2 Otorisasi perintah
- Kelompokkan perintah berdasarkan tingkat risiko: baca status, gerak, konfigurasi, pairing, dan administrasi.
- Setiap perintah yang dilindungi harus memeriksa sesi dan izin yang relevan.
- Terapkan allowlist perintah; tolak perintah yang tidak dikenal atau formatnya tidak valid.
- Terapkan batas kecepatan, area gerak, dan kondisi operasi pada controller keselamatan/firmware, bukan hanya UI.
- Kehilangan koneksi atau sesi harus menghasilkan perilaku aman yang telah ditentukan untuk robot terkait.

### 4.3 Safety dan Emergency Stop
- Emergency stop fisik harus bekerja tanpa aplikasi, jaringan, USB, atau sesi Owner.
- Interlock, sensor, limit switch, watchdog, dan fail-safe harus berada pada lapisan kontrol yang sesuai.
- Uji kondisi kehilangan daya, kehilangan jaringan, proses URMK crash, sesi habis, sensor gagal, dan perintah berulang.
- Simulator tidak boleh dipakai sebagai bukti bahwa robot fisik aman.

### 4.4 Tahap uji integrasi
1. Uji dengan mock controller tanpa motor.
2. Uji komunikasi dan otorisasi pada perangkat bench.
3. Uji aktuator tanpa beban dan dengan pembatasan fisik.
4. Uji sensor/interlock/E-stop secara independen.
5. Uji skenario kegagalan dan pemulihan.
6. Baru lakukan uji operasi terbatas setelah penilaian keselamatan oleh pihak yang kompeten.

### Kriteria selesai Tahap 4
- Robot hanya menerima perintah terotorisasi.
- Replay/perintah palsu/robot ID salah ditolak.
- Kehilangan sesi/koneksi memicu respons aman yang telah ditetapkan.
- E-stop hardware tetap berfungsi independen.
- Hasil pengujian bench dan keselamatan terdokumentasi.

**Deliverable:** Robot Agent/Verifier, protokol komunikasi, adapter controller, dokumentasi wiring dan safety, integration test report.

---

## TAHAP 5 — OWNER CONTROL CENTER
**Prioritas:** Setelah integrasi robot stabil  
**Tujuan:** Menyediakan pusat kendali untuk memantau Owner, robot, akses, dan aktivitas sistem.

### 5.1 Dashboard
- Ringkasan status sistem dan kesehatan layanan.
- Status autentikasi Owner dan sisa masa sesi.
- Daftar robot terdaftar, online/offline, status operasi, dan versi agent.
- Indikator peringatan keamanan dan kegagalan koneksi.

### 5.2 Manajemen robot
- Registrasi robot dengan identitas unik.
- Detail robot: nama, ID, lokasi/area, tipe perangkat, versi firmware/agent, dan status.
- Pengelompokan robot dan hak akses per robot.
- Status terakhir dan riwayat koneksi.

### 5.3 Kontrol dan monitoring
- Tampilan status sensor dan telemetri yang memang tersedia dari perangkat.
- Panel perintah hanya menampilkan aksi yang diizinkan untuk Owner/sesi tersebut.
- Konfirmasi tambahan untuk perintah berisiko tinggi.
- Riwayat perintah dan hasil eksekusi.
- Tidak menyediakan kontrol yang melewati interlock keselamatan.

### 5.4 Audit dan administrasi
- Pencarian/filter log berdasarkan waktu, Owner, robot, fingerprint, dan jenis kejadian.
- Ekspor laporan audit.
- Peringatan untuk percobaan login berulang, key dicabut, robot offline, dan kejadian keamanan.
- Pengelolaan kebijakan sesi dan izin dengan prinsip least privilege.

### 5.5 Deployment dan pemeliharaan
- Installer desktop dan mekanisme update bertanda tangan.
- Backup/restore konfigurasi dan public-key registry.
- Versioning database, protokol, dan agent.
- Dokumentasi instalasi, pemulihan, dan troubleshooting.
- Rencana dukungan offline dan sinkronisasi jika beberapa robot tidak selalu terhubung.

### Kriteria selesai Tahap 5
- Owner dapat melihat status semua robot terdaftar dari satu pusat.
- Hak akses dan status sesi terlihat jelas.
- Perintah dan kejadian dapat ditelusuri melalui audit.
- Backup/restore dan upgrade dapat diuji.
- Sistem tetap menerapkan pemeriksaan otorisasi di sisi robot.

**Deliverable:** Owner Control Center, Robot Registry, monitoring/telemetry view, audit reporting, installer dan dokumentasi operasional.

---

## 4. Urutan kerja yang disarankan

| Urutan | Pekerjaan | Ketergantungan |
|---|---|---|
| 1 | Audit dan rapikan kontrak API modul | Basis aplikasi sekarang |
| 2 | Selesaikan Tahap 3: identity, key, session, revoke, audit | 1 |
| 3 | Pengujian lintas Windows/WSL/Linux dan hardening | 2 |
| 4 | Pilih robot/controller dan transport nyata | Spesifikasi hardware |
| 5 | Implementasi Tahap 4 dan uji bench/safety | 3 dan 4 |
| 6 | Implementasi Tahap 5 dan multi-robot | 5 |

**Tahap aktif berikutnya adalah Tahap 3.** Jangan mulai mengendalikan motor robot sebelum otorisasi, sesi, pencabutan, dan pengujian keamanan Tahap 3 dinyatakan lulus.

## 5. Keputusan yang masih perlu ditetapkan

Hal berikut belum dapat dipastikan hanya dari source ZIP:
- Sistem operasi target final: Windows native, Windows + WSL, atau Linux pada robot.
- Jenis robot, controller, motor driver, sensor, dan interface komunikasi.
- Apakah satu Owner mengelola banyak robot secara lokal/offline atau melalui server.
- Apakah dibutuhkan beberapa level operator selain Owner utama/cadangan.
- Kebijakan saat jaringan terputus dan apakah robot harus berhenti, menyelesaikan tugas aman, atau masuk mode lokal.
- Kebutuhan installer, update, dan distribusi.

Keputusan tersebut harus dibuat berdasarkan perangkat dan kebutuhan operasi sebenarnya, bukan diasumsikan oleh aplikasi.

---

## 6. Prinsip desain yang tidak boleh dilanggar

1. Private key dan passphrase tidak pernah ditulis ke audit log.
2. Private key tidak pernah dikirim ke robot; robot menyimpan public key tepercaya.
3. Semua perintah terlindungi diverifikasi di sisi robot/gateway.
4. Sesi memiliki masa berlaku dan dapat dicabut.
5. Owner utama dan cadangan memiliki pasangan kunci independen.
6. USB biasa bukan perangkat anti-kloning.
7. E-stop dan safety controller selalu independen dari URMK.
8. Simulator hanya untuk pengembangan UI/logika, bukan validasi keselamatan hardware.
9. Klaim keamanan harus sesuai hasil pengujian nyata.
10. Setiap tahap memiliki deliverable dan kriteria selesai sebelum tahap berikutnya dimulai.


---

## Catatan implementasi prototype desktop — pembaruan

Fitur awal berikut sudah ditambahkan ke aplikasi terpadu:
- Tab **Hybrid Fleet** untuk registrasi multi-robot simulasi.
- Pembuatan Fleet Operation Key Ed25519 terpisah pada USB.
- Sertifikat/manifest Fleet ditandatangani Owner Master Key.
- Robot Identity Ed25519 unik per robot.
- Local Operation Authorization bertanda tangan Fleet, terikat pada robot ID dan fingerprint identitas.
- Simulasi pelepasan USB tanpa menghapus lease lokal yang sudah sah.
- Status robot, tugas simulasi, revoke lokal, dan audit event.

Ini bukan berarti Tahap 3–5 seluruhnya selesai. Sinkronisasi revocation lintas robot, penyimpanan kunci produksi, agent pada perangkat robot, transport jaringan, installer bertanda tangan, dan pengujian keamanan formal masih menjadi pekerjaan berikutnya.
