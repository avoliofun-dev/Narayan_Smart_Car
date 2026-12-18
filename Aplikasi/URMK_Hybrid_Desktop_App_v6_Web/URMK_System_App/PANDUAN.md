# URMK Desktop v1.0 — Panduan

## Pasang
1. Windows: Python 3.10+ (centang "tcl/tk" saat install; centang "Add to PATH").
2. Ekstrak zip, lalu **edit `config.json`** → `auth_command` harus sama dengan perintah CLI URMK yang sudah kamu uji di WSL.
   Placeholder: `{role}` (primary/backup), `{mount}` (mis. /mnt/e).
3. Klik dua kali `URMK_Desktop.bat`.

## Syarat CLI di WSL
- Exit code 0 = granted, selain itu = denied.
- Passphrase dibaca dari **stdin** (bukan argumen, supaya tidak muncul di daftar proses). Jika CLI memakai `getpass` (tty), tambahkan opsi baca stdin.
- Sesi tetap ditulis ke /dev/shm oleh CLI (tidak diubah).

## Catatan
- USB dimount ke WSL otomatis via `wsl -u root ... mount -t drvfs E: /mnt/e`. Matikan dengan `auto_mount_usb: false` jika sudah mount sendiri.
- Aplikasi tidak membuat/mengubah kunci.
- Sesi /dev/shm hilang jika WSL dimatikan (`wsl --shutdown`) atau Windows restart.
- `wsl_distro` kosong = distro default WSL. Isi nama persis dari `wsl -l -v` jika perlu.
