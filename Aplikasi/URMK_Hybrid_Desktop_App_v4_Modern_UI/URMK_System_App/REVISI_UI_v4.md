# URMK Hybrid Desktop — Revisi UI v4

## Perbaikan utama
- Memperbaiki tab Hybrid Fleet yang sebelumnya kosong: `FleetManagerFrame` kini dipasang (`pack(fill="both", expand=True)`) ke halaman Notebook.
- Menata ulang header aplikasi dengan identitas URMK yang lebih jelas.
- Memperbarui gaya tab, tabel, combobox, tombol, jarak, dan warna agar lebih konsisten.
- Memperbarui halaman Hybrid Fleet dengan judul, badge simulator, panel status USB, panel registry, dan area operasi yang lebih rapi.
- Menambahkan empty state pada peta fleet ketika belum ada robot terdaftar.
- Area peta mengikuti perubahan ukuran jendela.

## Catatan
Fitur keamanan, otorisasi, penyimpanan registry, dan simulasi robot dipertahankan. Aplikasi tetap merupakan simulator desktop dan tidak boleh dihubungkan ke aktuator robot fisik.
