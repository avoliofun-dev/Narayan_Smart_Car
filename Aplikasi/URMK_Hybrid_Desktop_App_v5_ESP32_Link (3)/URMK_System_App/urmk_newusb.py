"""
URMK New USB - menyiapkan flashdisk BARU untuk sistem URMK

Dua mode:
  1. Kunci baru sepenuhnya : buat folder URMK + pasangan kunci utama dan cadangan baru
                             (masing-masing passphrase berbeda)
  2. Salin kunci cadangan  : salin URMK/backup dari flashdisk lama ke flashdisk baru
                             (flashdisk kedua untuk menyimpan cadangan, kunci sama)

Aplikasi TIDAK memformat flashdisk. Jalankan: python urmk_newusb.py
Butuh urmk_app.py dan urmk_keygen.py di folder yang sama.
"""
import os
import shutil
import hashlib
import string
import subprocess
from pathlib import Path

from urmk_app import find_urmk_roots, TRUSTED_DIR
from urmk_keygen import generate_pair, fingerprint, PAIRS, MIN_PASS

try:
    import tkinter as tk
    from tkinter import ttk, messagebox
except ImportError:
    tk = None


# ------------------------------------------------------------------ logika inti
_REM_CACHE = {"data": [], "t": 0.0, "running": False}

def list_removable_cached(max_age=4.0):
    """Hasil list_removable() dari cache; pembaruan dijalankan di thread latar agar UI tidak membeku
    (pemanggilan PowerShell bisa memakan beberapa detik)."""
    import threading, time
    now = time.time()
    if not _REM_CACHE["running"] and now - _REM_CACHE["t"] > max_age:
        _REM_CACHE["running"] = True
        def work():
            try:
                _REM_CACHE["data"] = list_removable()
            except Exception:
                pass
            finally:
                _REM_CACHE["t"] = time.time()
                _REM_CACHE["running"] = False
        threading.Thread(target=work, daemon=True).start()
    return list(_REM_CACHE["data"])


def list_removable():
    """Daftar media removable beserta label volume dan kapasitas.

    Windows: gunakan CIM terlebih dahulu agar label/drive letter konsisten.
    Fallback GetDriveTypeW dipakai bila PowerShell tidak tersedia.
    """
    out = []
    if os.name == "nt":
        try:
            ps = ("Get-CimInstance Win32_LogicalDisk -Filter 'DriveType=2' | "
                  "Select-Object DeviceID,VolumeName,Size,FileSystem | ConvertTo-Json -Compress")
            raw = subprocess.check_output(
                ["powershell", "-NoProfile", "-Command", ps],
                text=True, stderr=subprocess.DEVNULL, timeout=8
            ).strip()
            if raw:
                import json
                data = json.loads(raw)
                if isinstance(data, dict): data = [data]
                for item in data:
                    device = item.get("DeviceID")
                    if not device: continue
                    root = Path(device + "\\")
                    if not root.exists(): continue
                    try: gb = int(item.get("Size") or 0) / 1e9
                    except (TypeError, ValueError): gb = shutil.disk_usage(root).total / 1e9
                    label = item.get("VolumeName") or "(tanpa nama)"
                    fs = item.get("FileSystem") or ""
                    out.append((root, f"{device}  {label}  {gb:.1f} GB  {fs}".strip()))
                if out: return out
        except Exception:
            pass
        import ctypes
        k32 = ctypes.windll.kernel32
        sysdrive = os.environ.get("SystemDrive", "C:")[0].upper()
        for L in string.ascii_uppercase:
            if L == sysdrive: continue
            p = f"{L}:\\"
            if k32.GetDriveTypeW(p) != 2 or not os.path.exists(p): continue
            label = ctypes.create_unicode_buffer(261)
            fs = ctypes.create_unicode_buffer(261)
            k32.GetVolumeInformationW(p, label, 261, None, None, None, fs, 261)
            try: gb = shutil.disk_usage(p).total / 1e9
            except OSError: continue
            out.append((Path(p), f"{L}:  {label.value or '(tanpa nama)'}  {gb:.1f} GB  {fs.value}"))
    else:
        for base in (Path("/media"), Path("/run/media"), Path("/Volumes"), Path("/mnt")):
            if not base.is_dir(): continue
            try:
                for c in base.iterdir():
                    candidates = [c]
                    if c.is_dir() and not os.path.ismount(c):
                        try: candidates.extend(x for x in c.iterdir() if x.is_dir())
                        except OSError: pass
                    for mount in candidates:
                        if mount.is_dir() and os.path.ismount(mount):
                            try: gb = shutil.disk_usage(mount).total / 1e9
                            except OSError: gb = 0
                            out.append((mount, f"{mount.name}  {gb:.1f} GB"))
            except OSError:
                pass
    # Hilangkan mount point duplikat yang ditemukan dari beberapa basis.
    unique = {}
    for path, label in out: unique[str(path.resolve())] = (path, label)
    return list(unique.values())


def has_keys(drive: Path):
    root = drive / "URMK"
    return any((root / f / pr).is_file() for _, (f, pr, _) in PAIRS.items())


def validate_passphrases(p_main, p_backup):
    if len(p_main) < MIN_PASS or len(p_backup) < MIN_PASS:
        raise ValueError(f"Setiap passphrase minimal {MIN_PASS} karakter.")
    if p_main == p_backup:
        raise ValueError("Passphrase utama dan cadangan harus berbeda.")


def create_new_usb(drive: Path, p_main: str, p_backup: str):
    """Mode 1. Return (root, fp_utama, fp_cadangan)."""
    validate_passphrases(p_main, p_backup)
    root = drive / "URMK"
    (root / "owner").mkdir(parents=True, exist_ok=True)
    (root / "backup").mkdir(parents=True, exist_ok=True)
    fp1 = generate_pair(root, "Kunci Utama", p_main)
    fp2 = generate_pair(root, "Kunci Cadangan", p_backup)
    return root, fp1, fp2


def _sha(path: Path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def copy_backup(src_root: Path, dst_drive: Path):
    """Mode 2. Salin URMK/backup ke flashdisk baru dan verifikasi byte-per-byte."""
    src = src_root / "backup"
    files = [src / PAIRS["Kunci Cadangan"][1], src / PAIRS["Kunci Cadangan"][2]]
    for f in files:
        if not f.is_file() or f.stat().st_size == 0:
            raise ValueError(f"File tidak ditemukan/kosong: {f.name}")
    dst = dst_drive / "URMK" / "backup"
    dst.mkdir(parents=True, exist_ok=True)
    for f in files:
        shutil.copy2(f, dst / f.name)
        if _sha(f) != _sha(dst / f.name):
            raise IOError(f"Verifikasi salinan gagal: {f.name}")
    return dst


def add_trusted(root: Path):
    """Tambahkan public key ke trusted_keys tanpa menimpa yang lama (nama unik per sidik jari)."""
    TRUSTED_DIR.mkdir(exist_ok=True)
    existing = set()
    for f in TRUSTED_DIR.glob("*.pem"):
        try:
            existing.add(fingerprint(f))
        except Exception:
            pass
    added = 0
    for label, (folder, _, pub) in PAIRS.items():
        src = root / folder / pub
        if not src.is_file():
            continue
        fp = fingerprint(src)
        if fp in existing:
            continue
        short = fp.replace(":", "")[:8]
        shutil.copy(src, TRUSTED_DIR / f"{Path(pub).stem}_{short}.pem")
        added += 1
    return added


# ------------------------------------------------------------------ GUI
class App:
    def __init__(self, win):
        self.win = win
        win.title("URMK - Siapkan Flashdisk Baru")
        win.geometry("580x700")
        win.configure(bg="#0E1B24")
        bg = self.bg = "#0E1B24"
        tk.Label(win, text="FLASHDISK BARU URMK", bg=bg, fg="#F2A93B", font=("Cambria", 16, "bold")).pack(pady=(14, 0))
        tk.Label(win, text="Aplikasi ini tidak memformat flashdisk", bg=bg, fg="#7FB7BE",
                 font=("Calibri", 11)).pack(pady=(0, 8))

        f = tk.Frame(win, bg=bg)
        f.pack(fill="x", padx=24)
        tk.Label(f, text="Flashdisk BARU (tujuan)", bg=bg, fg="white").grid(row=0, column=0, sticky="w")
        self.cb = ttk.Combobox(f, state="readonly", width=52)
        self.cb.grid(row=1, column=0, sticky="we")
        tk.Button(f, text="Scan", command=self.scan, width=8).grid(row=1, column=1, padx=4)
        f.columnconfigure(0, weight=1)
        tk.Label(win, text="Pastikan hanya flashdisk yang tujuan yang tercolok dan huruf drive-nya benar.",
                 bg=bg, fg="#7FB7BE", font=("Calibri", 9)).pack(anchor="w", padx=24)

        self.mode = tk.IntVar(value=1)
        mf = tk.Frame(win, bg=bg)
        mf.pack(fill="x", padx=24, pady=8)
        for v, t in ((1, "Buat kunci utama + cadangan BARU"), (2, "Salin kunci cadangan dari flashdisk lama")):
            tk.Radiobutton(mf, text=t, variable=self.mode, value=v, command=self.switch, bg=bg, fg="white",
                           selectcolor="#12303B", activebackground=bg, activeforeground="white",
                           font=("Calibri", 11, "bold")).pack(anchor="w")

        self.area = tk.Frame(win, bg=bg)
        self.area.pack(fill="x", padx=24)
        self.entries = {}
        self.src_cb = None
        self.var_trust = tk.BooleanVar(value=True)
        self.log = tk.Text(win, height=8, bg="#12303B", fg="#EAF3F2", font=("Courier New", 9), state="disabled")
        self.log.pack(fill="both", expand=True, padx=24, pady=(8, 12))
        self.scan()
        self.switch()

    def say(self, m):
        self.log.config(state="normal")
        self.log.insert("end", m + "\n")
        self.log.see("end")
        self.log.config(state="disabled")

    def scan(self):
        self.drives = list_removable()
        self.cb["values"] = [d[1] for d in self.drives]
        if self.drives:
            self.cb.current(0)
        else:
            self.cb.set("")
            self.say("Tidak ada flashdisk terdeteksi. Colok flashdisk lalu klik Scan.")

    def label(self, t):
        tk.Label(self.area, text=t, bg=self.bg, fg="white").pack(anchor="w")

    def entry(self, key):
        e = tk.Entry(self.area, show="•", width=42, font=("Calibri", 12))
        e.pack(anchor="w", pady=(0, 5))
        self.entries[key] = e

    def switch(self):
        for w in self.area.winfo_children():
            w.destroy()
        self.entries = {}
        if self.mode.get() == 1:
            self.label(f"Passphrase KUNCI UTAMA (min. {MIN_PASS} karakter)")
            self.entry("m1")
            self.label("Ulangi passphrase kunci utama")
            self.entry("m2")
            self.label("Passphrase KUNCI CADANGAN (harus berbeda)")
            self.entry("b1")
            self.label("Ulangi passphrase kunci cadangan")
            self.entry("b2")
            tk.Checkbutton(self.area, text="Daftarkan public key ke robot simulasi (menambah, tidak menghapus yang lama)",
                           variable=self.var_trust, bg=self.bg, fg="white", selectcolor="#12303B",
                           activebackground=self.bg, activeforeground="white", wraplength=500,
                           justify="left").pack(anchor="w")
            tk.Button(self.area, text="SIAPKAN FLASHDISK BARU", command=self.run1, bg="#0F8B8D", fg="white",
                      font=("Calibri", 12, "bold"), width=28).pack(pady=8)
        else:
            self.label("Flashdisk LAMA (sumber, berisi folder URMK)")
            self.src_cb = ttk.Combobox(self.area, state="readonly", width=52,
                                       values=[str(r) for r in find_urmk_roots()])
            if self.src_cb["values"]:
                self.src_cb.current(0)
            self.src_cb.pack(anchor="w", pady=(0, 8))
            tk.Label(self.area, text="Hanya URMK/backup yang disalin. Kunci utama tidak ikut.\n"
                     "Kunci cadangan akan ada di dua flashdisk dengan passphrase yang sama.",
                     bg=self.bg, fg="#7FB7BE", justify="left").pack(anchor="w")
            tk.Button(self.area, text="SALIN KUNCI CADANGAN", command=self.run2, bg="#0F8B8D", fg="white",
                      font=("Calibri", 12, "bold"), width=28).pack(pady=10)

    def target(self):
        i = self.cb.current()
        if i < 0:
            messagebox.showwarning("URMK", "Pilih flashdisk tujuan dulu.")
            return None
        return self.drives[i][0]

    def run1(self):
        drive = self.target()
        if not drive:
            return
        e = {k: v.get() for k, v in self.entries.items()}
        if e["m1"] != e["m2"] or e["b1"] != e["b2"]:
            messagebox.showerror("URMK", "Ada passphrase yang konfirmasinya tidak sama.")
            return
        try:
            validate_passphrases(e["m1"], e["b1"])
        except ValueError as ex:
            messagebox.showerror("URMK", str(ex))
            return
        if has_keys(drive) and not messagebox.askyesno(
                "Peringatan", f"{drive} SUDAH berisi kunci URMK.\nMenimpanya membuat kunci lama tidak bisa dipakai.\nLanjutkan?"):
            return
        if not messagebox.askyesno("Konfirmasi", f"Buat folder URMK dan dua pasang kunci baru di {drive} ?"):
            return
        try:
            root, fp1, fp2 = create_new_usb(drive, e["m1"], e["b1"])
        except Exception as ex:
            self.say(f"GAGAL: {ex}")
            messagebox.showerror("URMK", str(ex))
            return
        finally:
            for w in self.entries.values():
                w.delete(0, "end")
        self.say(f"BERHASIL di {root}")
        self.say(f"Utama    : {fp1}")
        self.say(f"Cadangan : {fp2}")
        if self.var_trust.get():
            self.say(f"trusted_keys: {add_trusted(root)} public key ditambahkan.")
        messagebox.showinfo("URMK", "Flashdisk baru siap.\nCatat kedua passphrase di tempat aman.")

    def run2(self):
        drive = self.target()
        if not drive:
            return
        src = self.src_cb.get()
        if not src:
            messagebox.showwarning("URMK", "Flashdisk lama (URMK) tidak ditemukan. Colok keduanya lalu ganti mode untuk memuat ulang.")
            return
        if Path(src).parent == drive:
            messagebox.showerror("URMK", "Sumber dan tujuan adalah flashdisk yang sama.")
            return
        try:
            dst = copy_backup(Path(src), drive)
        except Exception as ex:
            self.say(f"GAGAL: {ex}")
            messagebox.showerror("URMK", str(ex))
            return
        self.say(f"BERHASIL: kunci cadangan disalin ke {dst} dan terverifikasi.")
        messagebox.showinfo("URMK", "Kunci cadangan tersalin dan terverifikasi.")


def main():
    if tk is None:
        print("tkinter tidak tersedia.")
        return
    w = tk.Tk()
    App(w)
    w.mainloop()


if __name__ == "__main__":
    main()
