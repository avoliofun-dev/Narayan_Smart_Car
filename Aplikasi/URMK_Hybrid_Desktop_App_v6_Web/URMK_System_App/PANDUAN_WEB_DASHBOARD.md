# URMK Web Dashboard (v6)

Antarmuka modern untuk URMK. Jalankan `Jalankan_URMK_Web.bat` (butuh `Install_Dependency.bat` sekali).
Jendela aplikasi terbuka otomatis (Edge/Chrome mode aplikasi; bila tidak ada, browser bawaan). Tutup jendela konsol atau tombol **Keluar** untuk berhenti.

## Isi
- **Ringkasan**: kunci Owner digambar sebagai bilah kunci (takikan dari fingerprint) + login Owner.
- **Fleet**: fleet key, robot simulasi dan ESP32, otorisasi, mulai/berhenti, cabut, hapus.
- **Robot ESP32**: USB / Bluetooth / WiFi, tampilan wajah robot, identitas, pairing (otomatis / password / hex), daftarkan ke Fleet, log besar.
- **Keamanan**: sesi, kunci tepercaya, audit log.

## Belum ada di dashboard web (tetap di aplikasi Tkinter, `Jalankan_URMK.bat`)
Membuat flashdisk baru, membuat/mengganti pasangan kunci Owner, mendaftarkan public key tepercaya, mencabut kunci Owner, simulator grid robot.
Kedua aplikasi memakai data yang sama (registry, sesi, audit) tetapi jangan dijalankan bersamaan untuk menulis registry yang sama.

## Keamanan server lokal
Hanya mendengarkan 127.0.0.1. Setiap permintaan API membawa token acak per peluncuran, header Host diperiksa (anti DNS-rebinding),
body dibatasi 64 KB. Proses lain di komputer ini yang berjalan sebagai Anda tetap bisa membuka halaman dan mengambil token;
itu batas kepercayaan yang sama dengan berkas kunci Anda.

## Uji
`python3 test_robot_link.py` (protokol) dan, dengan Chrome + Playwright, skenario menyeluruh dijalankan terhadap robot tiruan sebelum rilis ini.
