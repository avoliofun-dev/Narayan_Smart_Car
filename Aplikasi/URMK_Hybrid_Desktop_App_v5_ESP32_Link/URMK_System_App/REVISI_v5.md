# URMK Hybrid Desktop — v5 (ESP32 Link)
- Baru: tab **Robot ESP32** (`urmk_robot_panel.py`) + modul protokol `urmk_robot_link.py` (USB/Bluetooth/WiFi, verifikasi HMAC).
- Baru: firmware `Narayan_Robot_Core_v3_3_URMK_Link.ino`, robot tiruan `mock_narayan_robot.py`, uji `test_robot_link.py`.
- Fleet: `register_physical()` mendaftarkan robot fisik dengan ID perangkat; lingkaran emas di peta.
- `requirements.txt`: tambah `pyserial`.
- Perbaikan: nama method/atribut panel Robot ESP32 bentrok dengan Tkinter (register, info) -> register_fleet, robot_info.
- Perbaikan startup macet: scan drive Windows melewati drive jaringan/slot kosong (GetLogicalDrives/GetDriveTypeW); list_removable (PowerShell) dipindah ke cache thread latar; ditambah diagnostik faulthandler 20 detik.
- Firmware: btStarted -> btReady (bentrok dengan fungsi btStarted() di core ESP32 3.x).
- Pairing mudah: dialog PAIRING (otomatis via USB / password sendiri / hex). Firmware: perintah `setkey <password>` (PBKDF2-HMAC-SHA256, 10000 iterasi). Log diperbesar + tombol SALIN LOG/BERSIHKAN.
- Panel Robot ESP32: tata letak dua kolom (log setinggi penuh di kanan), kartu, tombol hover, log berwarna.
