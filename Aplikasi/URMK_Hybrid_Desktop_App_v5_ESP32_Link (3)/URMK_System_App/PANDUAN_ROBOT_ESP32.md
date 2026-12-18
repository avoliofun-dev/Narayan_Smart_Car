# Panduan Robot ESP32 (Narayan Core v3.3) + URMK

## 1. Flash firmware
1. Buka `Narayan_Robot_Core_v3_3_URMK_Link.ino` di Arduino IDE (board: ESP32 Dev Module).
2. **Tools → Partition Scheme → Huge APP (3MB No OTA/1MB SPIFFS)** — wajib bila WiFi + Bluetooth aktif.
3. Library: Adafruit GFX, Adafruit SSD1306. Upload.
   (Hanya butuh satu jalur? Ubah `ENABLE_WIFI` / `ENABLE_BLUETOOTH` menjadi 0.)

## 2. Setup awal lewat USB (Serial Monitor 115200, line ending Newline)
```
pairkey                         -> tampil ROBOT ID dan LINK KEY (rahasia) — atau lewati: pairing otomatis dari aplikasi
setkey PasswordKamu123          -> (opsional) Link Key dari password 8-48 karakter, tanpa hex
setwifi NamaWiFi|PasswordWiFi   -> simpan WiFi (password kosong atau 8-63 karakter)
wifi                            -> cek status & IP
```
Link Key dibuat acak saat boot pertama dan disimpan di NVS. `resetkey` membuat yang baru.

## 3. Aplikasi URMK → tab "Robot ESP32"
| Jalur | Cara |
|---|---|
| USB Serial | Pilih USB Serial → SCAN → pilih COM → BACA ROBOT. Tutup Serial Monitor Arduino dulu. |
| Bluetooth | Pairing "NARAYAN-XXXX" di Windows → pilih Bluetooth → SCAN → port COM *outgoing* → BACA ROBOT. |
| WiFi | Pilih WiFi → SCAN (UDP broadcast, port 7789) atau isi IP → BACA ROBOT (TCP 7788). |

Urutan: **BACA ROBOT → PAIRING (A: ambil otomatis via USB / B: password sendiri / C: hex manual) → VERIFIKASI IDENTITAS → DAFTARKAN KE FLEET.**
Setelah pairing, setiap BACA ROBOT memverifikasi identitas otomatis. Robot terdaftar di tab Hybrid Fleet
dengan `robot_id` = ID perangkat (`NR-...`) dan lingkaran emas di peta.

## 4. Protokol (untuk integrasi lain)
Perintah: `urmk.hello`, `urmk.info`, `urmk.auth <nonce_hex 16-64>`. Balasan satu baris: `@URMK {json}`.
Bukti: `HMAC-SHA256(link_key, "URMK1|<robot_id>|<nonce>")`, nonce baru tiap verifikasi.
Perintah konfigurasi (`setname`, `setprofile`, `setidle`, `setwifi`, `clearwifi`, `pairkey`, `resetkey`)
hanya diterima lewat USB; lewat WiFi/Bluetooth dijawab `DENIED: USB ONLY`.

## 5. Uji tanpa hardware
```
python3 mock_narayan_robot.py     # robot tiruan, cetak Link Key
python3 test_robot_link.py        # 19 uji otomatis protokol
```
Di aplikasi: WiFi → `127.0.0.1` → BACA ROBOT → PAIRING dengan Link Key dari mock.

## 6. Batas (jujur)
- Firmware **belum diuji di ESP32 nyata** dan belum dikompilasi di sini; kemungkinan perlu penyesuaian kecil
  (mis. versi core ESP32 Arduino 2.x vs 3.x). Panel Tkinter juga belum dijalankan di layar.
- WiFi/Bluetooth tidak terenkripsi; info robot terlihat jelas. HMAC hanya membuktikan identitas, bukan menyembunyikan data.
- Link Key bisa dibaca siapa pun yang punya akses USB ke robot, dan disimpan di komputer di `fleet_data/robot_links.json`
  (izin 600 di Linux; di Windows tidak ada perlindungan setara).
- Lease Fleet masih simulasi: firmware belum memverifikasi lease Ed25519. Langkah berikutnya: kirim lease ke robot dan
  verifikasi di firmware (butuh library Ed25519 di ESP32).
- Bukan safety controller; jangan dihubungkan ke aktuator berbahaya berdasarkan otorisasi ini.
