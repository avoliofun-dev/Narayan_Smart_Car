# URMK Hybrid — Desktop Robot Simulator

Prototype aplikasi desktop berbasis web untuk mensimulasikan konsep URMK Hybrid sebelum robot fisik tersedia.

## Menjalankan
1. Ekstrak ZIP.
2. Buka `index.html` di browser desktop modern (Chrome / Edge).
3. Jika Web Crypto tidak tersedia pada `file://`, jalankan folder ini melalui server lokal:
   - Python: `python -m http.server 8080`
   - Buka `http://localhost:8080`

## Alur uji
1. Buka **Key Management** → buat Owner Master Key.
2. Buat Fleet Operation Key. File `.urmkey` akan diunduh.
3. Simpan file tersebut di flashdisk, lalu muat melalui tombol **Muat Fleet Key**.
4. Buka **Robot Fleet** → daftarkan beberapa robot simulasi.
5. Klik **Authorize** pada robot.
6. Buka **Simulator** → pilih robot dan tugas → Jalankan tugas.
7. Lepas Fleet Key. Robot yang sudah authorized tetap berstatus authorized.
8. Uji **Revoke**, kunci yang salah, dan Emergency Stop.

## Batasan yang disengaja
- Ini simulasi lokal, bukan pengendali robot fisik.
- Pemilihan file meniru proses membawa Fleet Key dari USB; browser tidak melakukan pemantauan colok/cabut USB otomatis.
- Fleet Key adalah file biasa yang dapat disalin, sehingga belum anti-kloning.
- Master private key disimpan di LocalStorage browser pada prototype ini; tidak aman untuk produksi.
- Status revokasi robot offline memerlukan sinkronisasi saat kembali online.
- Emergency Stop di sini hanya mengubah status simulasi. Robot nyata wajib memiliki emergency stop hardware independen.
- Jangan gunakan aplikasi ini untuk mengotorisasi atau mengendalikan robot fisik.

## Isi
- `index.html` — aplikasi mandiri (UI, simulasi, penyimpanan lokal, audit trail).
- `README.md` — panduan ini.

Versi: Prototype Tahap 1 — 2026-12
