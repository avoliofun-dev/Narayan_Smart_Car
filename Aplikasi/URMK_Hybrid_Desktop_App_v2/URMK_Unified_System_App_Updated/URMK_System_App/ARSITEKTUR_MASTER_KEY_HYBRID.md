# ARSITEKTUR RESMI — URMK MASTER KEY HYBRID

**Produk:** Universal Robot Master Key (URMK)  
**Dokumen:** ARSITEKTUR_MASTER_KEY_HYBRID.md  
**Versi:** 1.0  
**Status:** DESAIN DASAR DIIMPLEMENTASIKAN PADA PROTOTYPE DESKTOP SIMULATOR — BELUM SIAP PRODUKSI  
**Keputusan Owner:** Model B — Master Key Hybrid

---

## 1. Keputusan arsitektur

URMK menggunakan satu **Owner Master Key** untuk mengautentikasi dan mengotorisasi banyak robot. Setelah robot berhasil memverifikasi tanda tangan Owner dan menerbitkan otorisasi operasi lokal, flashdisk boleh dilepas. Robot yang telah diotorisasi tetap menjalankan tugasnya secara mandiri tanpa ketergantungan pada keberadaan USB.

USB adalah alat pembuktian identitas dan pemberi otorisasi, bukan perangkat yang harus terus terpasang, bukan remote control, dan bukan sumber daya robot.

### Prinsip wajib

1. **One Master Key, Multiple Robots:** satu identitas Owner dapat mengotorisasi banyak robot yang terdaftar.
2. **Authenticate Once, Operate Locally:** autentikasi USB dilakukan untuk memperoleh izin; setelah itu robot memvalidasi otorisasi lokal.
3. **USB Removal Is Not Logout:** mencabut USB tidak mengakhiri sesi dan tidak menghentikan tugas yang sedang berjalan.
4. **Robot-Side Enforcement:** setiap robot/gateway memverifikasi izin sendiri. Dashboard bukan satu-satunya penjaga keamanan.
5. **Owner Authority With Scope:** Owner dapat mengelola robot, tetapi setiap jenis tindakan memiliki lingkup izin dan tingkat risiko.
6. **Safe Stop Is Independent:** E-stop, interlock, sensor keselamatan, watchdog, dan controller keselamatan tidak bergantung pada USB atau aplikasi URMK.

## 2. Komponen sistem

### 2.1 Owner Master Key (USB)

Menyimpan atau mengakses identitas kriptografis Owner untuk menandatangani challenge dan permintaan administratif. USB utama dan cadangan memakai pasangan kunci independen.

**Rekomendasi keamanan:** untuk penggunaan nyata, gunakan perangkat kriptografi yang menyimpan private key dan melakukan operasi tanda tangan di dalam perangkat. Pada prototype saat ini, private key terenkripsi berbentuk file di flashdisk masih dapat disalin jika file dan passphrase berhasil diperoleh; flashdisk biasa bukan hardware security key.

### 2.2 Owner Identity Registry

Daftar identitas Owner yang dipercaya oleh robot, minimal memuat:
- fingerprint public key;
- label identitas dan peran (Owner utama/cadangan);
- status aktif atau dicabut;
- lingkup kewenangan;
- tanggal pendaftaran dan metadata audit.

Robot hanya menyimpan public key tepercaya, bukan private key Owner.

### 2.3 Robot Identity & Local Agent

Setiap robot memiliki `robot_id` unik, public-key registry, verifier URMK, kebijakan lokal, penyimpanan status otorisasi, audit log, dan adapter ke controller robot. Agent di sisi robot yang memutuskan apakah suatu perintah boleh diterima.

### 2.4 Owner Control Center

Aplikasi desktop/web untuk melihat armada, memilih robot, melakukan autentikasi Owner, mengelola identitas, menerbitkan izin, memperbarui konfigurasi, dan membaca audit. Jika koneksi jaringan tidak tersedia, pengelolaan dilakukan langsung secara lokal melalui transport yang didukung.

### 2.5 Fleet Registry

Daftar robot terdaftar dan metadata masing-masing robot: `robot_id`, nama, tipe, lokasi/kelompok, status, versi agent, public identity, dan kebijakan. Registry pusat adalah inventaris/pengelolaan; keputusan menerima perintah tetap diverifikasi pada robot.

## 3. Alur autentikasi dan operasi normal

1. Owner menghubungkan USB ke perangkat Owner Control Center atau antarmuka lokal yang dipercaya.
2. Owner memilih robot tujuan atau kelompok robot yang memang diizinkan.
3. Robot tujuan membuat challenge acak sekali pakai yang memuat setidaknya protokol, `robot_id`, nonce, waktu terbit, dan konteks permintaan.
4. USB/komponen kunci menandatangani challenge setelah verifikasi passphrase/PIN atau mekanisme perangkat.
5. Robot memverifikasi tanda tangan dengan public key tepercaya, status pencabutan yang diketahui, waktu challenge, dan lingkup kewenangan.
6. Robot membuat **Local Operation Authorization** yang terikat pada `robot_id`, fingerprint Owner, scope, waktu terbit, masa berlaku/kebijakan, dan identitas sesi.
7. Robot menyimpan bukti otorisasi dan status runtime secara lokal dengan permission yang ketat.
8. USB boleh dicabut. Robot melanjutkan tugas yang sudah diizinkan dan tidak memeriksa keberadaan USB sebagai syarat operasi.
9. Perintah baru yang dilindungi diperiksa oleh agent robot terhadap izin, scope, status keselamatan, dan kebijakan lokal.
10. Setiap penerimaan/penolakan perintah dicatat ke audit log tanpa menyimpan private key, passphrase, atau token rahasia.

**Catatan:** autentikasi awal tidak otomatis memberi izin tanpa batas. Otorisasi memiliki scope dan kebijakan masa berlaku yang ditetapkan. Pekerjaan yang sedang berjalan ditangani melalui aturan kelanjutan tugas yang aman.

## 4. Kebijakan sesi dan kelanjutan tugas

URMK membedakan tiga hal:

- **Owner Authentication:** bukti bahwa Owner menguasai kunci yang dipercaya.
- **Robot Authorization Lease:** izin lokal untuk robot tertentu, dengan scope dan masa berlaku/kondisi yang jelas.
- **Active Task:** tugas yang sudah diterima robot dan sedang dieksekusi.

### Perilaku yang wajib

| Kejadian | Perilaku URMK |
|---|---|
| USB dicabut setelah otorisasi valid | Sesi lokal tetap aktif; tidak ada lock hanya karena USB hilang |
| Owner menutup aplikasi dashboard | Tidak otomatis menghentikan robot yang telah diotorisasi |
| Robot menerima tugas yang sah | Robot menjalankan tugas sesuai kontrol lokal dan safety controller |
| Lease kedaluwarsa saat robot idle | Tolak perintah baru yang memerlukan lease sampai otorisasi diperbarui |
| Lease kedaluwarsa saat tugas berlangsung | Jangan memutus aktuator secara mendadak; jalankan kebijakan penyelesaian terbatas atau penghentian terkontrol yang telah ditetapkan untuk jenis robot |
| Owner melakukan logout | Akhiri hak untuk memulai tindakan baru dari sesi Owner; jangan mengubah pencabutan USB menjadi emergency stop |
| Kunci Owner dicabut | Tolak autentikasi baru dengan kunci itu; sesi robot yang offline tidak dapat mengetahui pencabutan sampai menerima pembaruan tepercaya |
| Emergency Stop aktif | Hentikan gerakan sesuai rancangan keselamatan hardware, tanpa bergantung pada URMK |
| Robot restart/mati daya | Pulihkan hanya otorisasi yang memang dirancang tahan restart dan masih sah; jika tidak, minta autentikasi ulang sebelum menerima tugas baru |

### Kebijakan masa berlaku

Prototype sekarang memiliki TTL sesi 8 jam. Angka ini belum menjadi keputusan final untuk robot fisik. Tahap implementasi harus menyediakan kebijakan yang dapat dikonfigurasi berdasarkan jenis robot dan risiko. Jangan membuat izin permanen secara default. Untuk tugas panjang, definisikan secara eksplisit apakah robot boleh menyelesaikan tugas yang telah diterima setelah lease habis.

## 5. Scope kewenangan

Gunakan prinsip least privilege. Rekomendasi awal scope:

| Scope | Contoh |
|---|---|
| `fleet.read` | Melihat daftar dan status robot |
| `robot.authorize` | Memberi izin operasi kepada robot tertentu |
| `robot.operate` | Memulai/mengendalikan tugas dalam batas aman |
| `robot.configure` | Mengubah konfigurasi yang diizinkan |
| `robot.update` | Memasang firmware/software bertanda tangan |
| `fleet.manage` | Mendaftarkan, mengelompokkan, dan mengelola robot |
| `key.manage` | Mendaftarkan atau mencabut identitas Owner |

Operasi berisiko tinggi seperti pembaruan firmware, pairing kunci, perubahan batas keselamatan, atau perubahan identitas memerlukan autentikasi ulang/konfirmasi kuat. Perubahan batas keselamatan tidak boleh mengalahkan hardware safety.

## 6. Multi-robot dan transport

Satu Owner Master Key dapat mengotorisasi robot satu per satu atau melalui kelompok yang dipilih. Untuk setiap robot, challenge harus terikat ke `robot_id` sehingga tanda tangan untuk Robot A tidak dapat dipakai ulang pada Robot B.

Transport (USB lokal, serial, Ethernet, Wi-Fi, atau gateway) belum diputuskan. Apapun transportnya:
- pesan harus memiliki versi protokol dan identitas robot;
- challenge/nonce harus sekali pakai dan memiliki masa berlaku;
- perintah harus memiliki ID unik, scope, dan proteksi replay;
- agent robot memverifikasi signature/izin sebelum perintah diteruskan;
- dashboard tidak boleh menjadi satu-satunya lapisan otorisasi.

## 7. Pencabutan kunci dan operasi offline

Pencabutan kunci memiliki dua konteks:

1. **Pencabutan untuk autentikasi berikutnya:** semua robot yang menerima daftar pencabutan terbaru harus menolak kunci tersebut.
2. **Sesi yang sudah berjalan:** kebijakan pencabutan sesi aktif harus ditentukan terpisah dari pencabutan USB. Untuk robot online, perintah pencabutan dapat dikirim dan diverifikasi. Untuk robot offline, pencabutan tidak dapat diketahui secara instan tanpa kanal komunikasi.

Karena itu, URMK harus memilih strategi sinkronisasi revocation: pembaruan langsung saat online, daftar pencabutan bertanda tangan, masa berlaku lease yang membatasi risiko offline, serta prosedur saat robot kembali tersambung. Jangan mengklaim pencabutan instan pada robot yang sedang offline.

## 8. Keamanan dan keselamatan

- Private key tidak pernah dikirim ke robot atau ditulis ke log.
- Public key Owner dipasang melalui proses enrollment yang terverifikasi.
- Challenge terikat pada robot, nonce acak, waktu, dan tujuan operasi.
- Signature tidak boleh dapat digunakan ulang untuk robot/perintah lain.
- File registry, session, policy, dan audit dilindungi permission dan integritasnya.
- Update software/firmware harus ditandatangani dan diverifikasi di sisi robot.
- Perintah harus memakai allowlist dan pemeriksaan scope.
- Kehilangan jaringan, crash agent, sensor gagal, dan lease habis memiliki kebijakan aman yang ditentukan per robot.
- E-stop fisik, safety controller, interlock, limit switch, dan watchdog bekerja independen dari USB, jaringan, dashboard, dan sesi Owner.
- Simulator URMK bukan bukti keamanan atau keselamatan robot fisik.

## 9. Perubahan yang diperlukan terhadap kode sekarang

Berdasarkan pemeriksaan source saat ini:

- `urmk_stage2.py` memakai `REQUIRE_USB` dengan nilai default aktif.
- `open_session()` menyimpan `usb_root` dan `require_usb` dalam sesi.
- `check_session()` menggagalkan sesi jika path USB tidak tersedia.
- Simulator memanggil `check_session()` pada perintah gerak dan selama robot bergerak.
- Sesi saat ini disimpan pada direktori sesi sementara; Windows fallback bukan jaminan RAM murni.

### Rencana refaktor (belum diterapkan)

1. Pisahkan `OwnerAuthenticator`, `AuthorizationManager`, `SessionManager`, `RobotRegistry`, `RevocationManager`, dan `AuditLogger`.
2. Hapus keberadaan USB sebagai syarat validitas sesi setelah autentikasi berhasil.
3. Ganti sesi tunggal global menjadi otorisasi per `robot_id`.
4. Tambahkan scope, waktu terbit, masa berlaku, identitas Owner, dan status pada record otorisasi.
5. Simpan status otorisasi robot secara lokal dengan proteksi integritas dan permission sesuai OS.
6. Pisahkan `logout Owner`, `revoke key`, `revoke robot authorization`, `cancel task`, dan `emergency stop` sebagai tindakan yang berbeda.
7. Tambahkan kebijakan tugas aktif ketika lease habis atau pencabutan diterima.
8. Tambahkan registrasi multi-robot dan pengujian anti-replay lintas robot.
9. Jangan menyatakan penyimpanan sesi sebagai RAM-only pada Windows sebelum mekanismenya benar-benar dibuktikan.

## 10. Tahapan implementasi dan kriteria penerimaan

### Tahap A — Kontrak keamanan dan sesi
- Definisikan struktur Owner identity, robot identity, authorization lease, scope, dan audit event.
- Unit test: USB dilepas tidak membatalkan sesi; logout, expiry, revoke, dan E-stop berbeda.

### Tahap B — Multi-robot registry
- Daftarkan beberapa robot dengan ID unik.
- Challenge Robot A tidak valid untuk Robot B.
- Otorisasi satu robot tidak otomatis mengotorisasi robot lain kecuali Owner memilih scope/kelompok yang tepat.

### Tahap C — Local authorization agent
- Verifikasi lokal di robot.
- Tugas yang sah tetap berjalan setelah USB dan dashboard dilepas.
- Perintah baru tanpa izin ditolak.
- Lease expiry saat idle dan saat tugas aktif mengikuti kebijakan yang ditetapkan.

### Tahap D — Revocation dan offline policy
- Uji robot online dan offline.
- Dokumentasikan jeda maksimum penyebaran pencabutan.
- Uji pemulihan ketika robot tersambung kembali.

### Tahap E — Hardening dan integrasi fisik
- Uji replay, key salah/revoked, robot ID salah, file session diubah, agent crash, restart, jaringan putus, dan audit.
- Integrasi hardware hanya setelah protokol dan uji bench selesai.

**Syarat sebelum robot fisik dikendalikan:** tahap A–D lulus, controller dan transport ditetapkan, serta seluruh safety hardware diuji terpisah.

## 11. Keputusan yang masih terbuka

Desain Model B telah ditetapkan, tetapi detail berikut harus diputuskan sebelum implementasi final:

1. Apakah robot harus menyelesaikan tugas aktif ketika lease berakhir, atau melakukan penghentian terkontrol pada titik aman?
2. Berapa durasi lease untuk setiap kategori robot/tugas?
3. Apakah satu otorisasi diberikan per robot, per kelompok, atau keduanya?
4. OS dan perangkat komputasi apa yang akan menjadi host agent robot?
5. Transport pertama yang akan digunakan untuk prototype robot?
6. Apakah robot selalu offline-capable, atau ada server lokal yang menjadi pengelola fleet?

---

**Status akhir:** Model B disetujui sebagai dasar desain. Dokumen ini tidak mengubah kode program. Implementasi hanya dimulai setelah keputusan operasional yang masih terbuka ditetapkan.


---

## Implementasi prototype desktop (pembaruan)

Prototype desktop kini memisahkan tiga lapisan berikut:
1. **Owner Master Key:** pasangan Ed25519 utama/cadangan yang sudah dikelola modul autentikasi URMK.
2. **Fleet Operation Key:** pasangan Ed25519 tersendiri yang dibuat di `URMK/fleet/`. Manifest public key Fleet ditandatangani oleh Owner Master Key.
3. **Robot Identity:** setiap robot simulasi memiliki pasangan identitas Ed25519 dan `robot_id` unik.

Ketika Owner yang sesuai memiliki sesi aktif, Fleet Operation Key dapat menandatangani Local Operation Authorization untuk robot tertentu. Lease memuat `robot_id`, fingerprint identitas robot, `fleet_id`, fingerprint Owner, scope, waktu terbit, dan waktu kedaluwarsa. Robot simulator memverifikasi tanda tangan lease dengan public key Fleet yang dipatok secara lokal.

**Perilaku hybrid yang diterapkan:** USB tidak diwajibkan tetap terpasang setelah autentikasi dan penerbitan lease. Mencabut USB tidak menghapus lease robot yang sudah tersimpan. Lease tetap dibatasi TTL dan robot dapat direvoke dari registry simulator. Simulasi ini belum memiliki kanal sinkronisasi revocation ke robot offline.

**Batas:** semua operasi robot pada tab Hybrid Fleet hanya simulasi desktop. Penyimpanan private key identitas robot, komunikasi robot-gateway, secure element, secure boot, hardware E-stop, dan pengujian bench belum diimplementasikan.


## Penyelarasan dua dokumen konsep
Dokumen spesifikasi Tahap 1 sebelumnya menyebut Fleet Operation Key harus tetap terpasang selama operasi dan pelepasannya memicu prosedur berhenti aman. Dokumen arsitektur Model B menyatakan USB hanya untuk autentikasi/otorisasi awal, lalu robot tetap beroperasi mandiri setelah USB dilepas. Kedua perilaku itu tidak dapat berlaku bersamaan untuk satu mode operasi.

Prototype ini mengikuti keputusan Model B yang dipilih: USB diperlukan untuk membuat/memperbarui otorisasi, tetapi pelepasannya tidak menghentikan robot yang sudah memiliki lease lokal valid. Perilaku berhenti aman tetap disediakan sebagai kebijakan untuk lease kedaluwarsa/revoke atau kondisi keselamatan; bukan semata-mata karena USB dicabut. Jika kelak diperlukan mode operasi yang mewajibkan USB selalu terpasang, itu harus menjadi mode kebijakan terpisah dan eksplisit.
