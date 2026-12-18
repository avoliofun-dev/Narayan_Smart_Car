"""
URMK Simulator - Tahap 2 (simulasi login robot dengan USB Owner)

Alur:
  1. Colok flashdisk URMK -> aplikasi mendeteksi folder URMK/owner dan URMK/backup
  2. Masukkan passphrase kunci -> aplikasi membuat challenge acak,
     "USB" menandatangani dengan private key, "robot" memverifikasi
     dengan public key tepercaya (folder trusted_keys/)
  3. Jika berhasil -> tampil "BERHASIL", jendela login ditutup, dashboard robot simulasi terbuka

Instal:  pip install cryptography
Jalankan: python urmk_app.py
"""
import os
import sys
import time
import shutil
import string
import random
import secrets
from pathlib import Path

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey
from cryptography.exceptions import InvalidSignature

try:
    import tkinter as tk
    from tkinter import ttk, messagebox, filedialog
except ImportError:  # memungkinkan pengujian logika tanpa GUI
    tk = None

APP_DIR = Path(__file__).resolve().parent
TRUSTED_DIR = APP_DIR / "trusted_keys"      # daftar public key tepercaya milik "robot"
MAX_ATTEMPTS = 3
LOCK_SECONDS = 30

KEY_FILES = {
    "Kunci Utama": ("owner", "owner_primary_private.pem", "owner_primary_public.pem"),
    "Kunci Cadangan": ("backup", "owner_backup_private.pem", "owner_backup_public.pem"),
}


# ------------------------------------------------------------------ logika inti
def _nt_drive_letters():
    """Huruf drive Windows yang ada dan bertipe removable/fixed. Melewati drive jaringan terputus
    dan slot kosong yang dapat membuat Path.is_dir() menggantung berpuluh detik."""
    try:
        import ctypes
        k32 = ctypes.windll.kernel32
        mask = k32.GetLogicalDrives()
        letters = []
        for i, L in enumerate(string.ascii_uppercase):
            if mask & (1 << i) and k32.GetDriveTypeW(f"{L}:\\") in (2, 3):
                letters.append(L)
        return letters
    except Exception:
        return list(string.ascii_uppercase)


def find_urmk_roots():
    """Cari folder URMK di semua drive/flashdisk yang terpasang."""
    roots = []
    if os.name == "nt":
        for letter in _nt_drive_letters():
            p = Path(f"{letter}:/URMK")
            if p.is_dir():
                roots.append(p)
    else:
        bases = [Path("/mnt"), Path("/media"), Path("/run/media"), Path("/Volumes")]
        for base in bases:
            if not base.is_dir():
                continue
            try:
                for child in base.iterdir():
                    if (child / "URMK").is_dir():
                        roots.append(child / "URMK")
                    elif child.is_dir():  # /media/<user>/<label>
                        for sub in child.iterdir():
                            if (sub / "URMK").is_dir():
                                roots.append(sub / "URMK")
            except (PermissionError, OSError):
                pass
    return roots


def list_usb_keys(root: Path):
    """Kembalikan {nama_tampil: (path_private, path_public)} yang ada di flashdisk."""
    found = {}
    for label, (folder, priv, pub) in KEY_FILES.items():
        p = root / folder / priv
        if p.is_file() and p.stat().st_size > 0:
            found[label] = (p, root / folder / pub)
    return found


def load_trusted_keys():
    keys = []
    if TRUSTED_DIR.is_dir():
        for f in sorted(TRUSTED_DIR.glob("*.pem")):
            try:
                k = serialization.load_pem_public_key(f.read_bytes())
                if isinstance(k, Ed25519PublicKey):
                    keys.append((f.name, k))
            except Exception:
                pass
    return keys


def usb_sign(private_path: Path, passphrase: str, challenge: bytes) -> bytes:
    """Sisi USB: buka private key dengan passphrase, tandatangani challenge."""
    data = private_path.read_bytes()
    key = serialization.load_pem_private_key(data, password=passphrase.encode("utf-8"))
    if not isinstance(key, Ed25519PrivateKey):
        raise ValueError("Kunci bukan Ed25519")
    return key.sign(challenge)


def robot_verify(challenge: bytes, signature: bytes, trusted):
    """Sisi robot: cek tanda tangan dengan semua public key tepercaya."""
    for name, pub in trusted:
        try:
            pub.verify(signature, challenge)
            return name
        except InvalidSignature:
            continue
    return None


def authenticate(private_path: Path, passphrase: str):
    """Jalankan challenge-response penuh. Return (ok, pesan, nama_key_cocok)."""
    trusted = load_trusted_keys()
    if not trusted:
        return False, "Robot belum punya public key tepercaya (folder trusted_keys kosong).", None
    challenge = secrets.token_bytes(32)           # challenge acak baru tiap login
    try:
        sig = usb_sign(private_path, passphrase, challenge)
    except (ValueError, TypeError):
        return False, "Passphrase salah atau file kunci rusak.", None
    except OSError as e:
        return False, f"Flashdisk tidak bisa dibaca: {e}", None
    matched = robot_verify(challenge, sig, trusted)
    if matched:
        return True, "Tanda tangan valid.", matched
    return False, "Kunci tidak terdaftar di robot.", None


# ------------------------------------------------------------------ GUI login
class LoginWindow:
    def __init__(self, root):
        self.root = root
        self.success = False
        self.attempts = 0
        self.locked_until = 0
        self.roots = []
        self.keys = {}
        self.manual_mode = False
        self.last_auto = []
        root.title("URMK - Autentikasi Owner")
        root.geometry("520x470")
        root.resizable(False, False)
        root.configure(bg="#0E1B24")
        self._build()
        self.scan()
        root.lift()
        root.attributes("-topmost", True)          # muncul di depan saat dibuka otomatis
        root.after(800, lambda: root.attributes("-topmost", False))
        root.focus_force()
        self._poll()

    def _poll(self):
        """Pantau flashdisk tiap 1 detik: colok/cabut terdeteksi otomatis."""
        if self.success:
            return
        try:
            if self.manual_mode:
                sel = self.cb_usb.get()
                if sel and not Path(sel).is_dir():
                    self.manual_mode = False
                    self.on_removed()
            else:
                cur = [str(r) for r in find_urmk_roots()]
                if cur != self.last_auto:
                    had = bool(self.last_auto)
                    self.last_auto = cur
                    if not cur:
                        if had:
                            self.on_removed()
                    else:
                        self.scan()
        except Exception:
            pass
        self.root.after(1000, self._poll)

    def on_removed(self):
        self.ent.delete(0, "end")                 # hapus passphrase yang sudah diketik
        self.roots, self.keys = [], {}
        self.cb_usb.set("")
        self.cb_usb["values"] = []
        self.cb_key.set("")
        self.cb_key["values"] = []
        self.set_status("Flashdisk dicabut. Colok kembali untuk melanjutkan.", "#C8553D")

    def _build(self):
        bg = "#0E1B24"
        tk.Label(self.root, text="UNIVERSAL ROBOT MASTER KEY", bg=bg, fg="#F2A93B",
                 font=("Cambria", 16, "bold")).pack(pady=(18, 0))
        tk.Label(self.root, text="Simulasi autentikasi robot dengan USB Owner", bg=bg,
                 fg="#7FB7BE", font=("Calibri", 11)).pack(pady=(0, 12))

        self.status = tk.Label(self.root, text="", bg="#12303B", fg="white",
                               font=("Calibri", 12, "bold"), width=48, height=2)
        self.status.pack(padx=20, pady=6)

        frm = tk.Frame(self.root, bg=bg)
        frm.pack(fill="x", padx=30, pady=6)
        tk.Label(frm, text="Flashdisk", bg=bg, fg="white", font=("Calibri", 11)).grid(row=0, column=0, sticky="w")
        self.cb_usb = ttk.Combobox(frm, state="readonly", width=38)
        self.cb_usb.grid(row=1, column=0, pady=(0, 8), sticky="we")
        self.cb_usb.bind("<<ComboboxSelected>>", lambda e: self.refresh_keys())
        tk.Label(frm, text="Kunci di flashdisk", bg=bg, fg="white", font=("Calibri", 11)).grid(row=2, column=0, sticky="w")
        self.cb_key = ttk.Combobox(frm, state="readonly", width=38)
        self.cb_key.grid(row=3, column=0, pady=(0, 8), sticky="we")
        tk.Label(frm, text="Passphrase kunci", bg=bg, fg="white", font=("Calibri", 11)).grid(row=4, column=0, sticky="w")
        self.ent = tk.Entry(frm, show="•", width=40, font=("Calibri", 12))
        self.ent.grid(row=5, column=0, pady=(0, 8), sticky="we")
        self.ent.bind("<Return>", lambda e: self.login())
        frm.columnconfigure(0, weight=1)

        btns = tk.Frame(self.root, bg=bg)
        btns.pack(pady=6)
        tk.Button(btns, text="Scan ulang", command=self.scan, width=12).grid(row=0, column=0, padx=4)
        self.btn_login = tk.Button(btns, text="Masuk", command=self.login, width=14,
                                   bg="#0F8B8D", fg="white", font=("Calibri", 11, "bold"))
        self.btn_login.grid(row=0, column=1, padx=4)
        tk.Button(btns, text="Pilih folder manual", command=self.manual, width=18).grid(row=0, column=2, padx=4)

        tk.Button(self.root, text="Setup robot: daftarkan public key dari flashdisk",
                  command=self.enroll).pack(pady=(10, 2))
        self.info = tk.Label(self.root, text="", bg=bg, fg="#7FB7BE", font=("Calibri", 10), wraplength=470)
        self.info.pack(pady=4)

    def set_status(self, text, color="#12303B"):
        self.status.config(text=text, bg=color)

    def scan(self):
        self.manual_mode = False
        self.roots = find_urmk_roots()
        self.last_auto = [str(r) for r in self.roots]
        self.cb_usb["values"] = [str(r) for r in self.roots]
        if self.roots:
            self.cb_usb.current(0)
            self.refresh_keys()
        else:
            self.cb_usb.set("")
            self.cb_key.set("")
            self.cb_key["values"] = []
            self.set_status("Flashdisk URMK tidak ditemukan. Colok lalu Scan ulang.", "#C8553D")
        n = len(load_trusted_keys())
        self.info.config(text=f"Public key tepercaya di robot: {n}")

    def refresh_keys(self):
        sel = self.cb_usb.get()
        if not sel:
            return
        self.keys = list_usb_keys(Path(sel))
        self.cb_key["values"] = list(self.keys)
        if self.keys:
            self.cb_key.current(0)
            self.set_status("Flashdisk terdeteksi. Masukkan passphrase.", "#0F8B8D")
            self.ent.focus_set()
        else:
            self.cb_key.set("")
            self.set_status("Folder URMK ada, tetapi file kunci tidak ditemukan.", "#C8553D")

    def manual(self):
        d = filedialog.askdirectory(title="Pilih folder URMK di flashdisk")
        if d:
            p = Path(d)
            if p.name != "URMK" and (p / "URMK").is_dir():
                p = p / "URMK"
            self.roots = [p]
            self.manual_mode = True
            self.cb_usb["values"] = [str(p)]
            self.cb_usb.current(0)
            self.refresh_keys()

    def enroll(self):
        """Setup awal robot: salin public key dari flashdisk ke trusted_keys/."""
        if not self.keys:
            messagebox.showwarning("Setup", "Tidak ada kunci terdeteksi di flashdisk.")
            return
        if not messagebox.askyesno("Setup robot",
                                   "Daftarkan public key (utama dan cadangan) dari flashdisk ini ke robot?\n"
                                   "Lakukan hanya pada flashdisk milik Anda sendiri."):
            return
        TRUSTED_DIR.mkdir(exist_ok=True)
        count = 0
        for label, (_, pub) in self.keys.items():
            if pub.is_file():
                shutil.copy(pub, TRUSTED_DIR / pub.name)
                count += 1
        self.info.config(text=f"{count} public key didaftarkan. Total tepercaya: {len(load_trusted_keys())}")

    def login(self):
        if time.time() < self.locked_until:
            sisa = int(self.locked_until - time.time())
            self.set_status(f"Terkunci. Coba lagi dalam {sisa} detik.", "#C8553D")
            return
        label = self.cb_key.get()
        if not label or label not in self.keys:
            self.set_status("Pilih flashdisk dan kunci terlebih dahulu.", "#C8553D")
            return
        pw = self.ent.get()
        if not pw:
            self.set_status("Passphrase belum diisi.", "#C8553D")
            return
        if not self.keys[label][0].is_file():
            self.on_removed()
            return
        ok, msg, matched = authenticate(self.keys[label][0], pw)
        self.ent.delete(0, "end")
        if ok:
            self.success = True
            self.set_status("BERHASIL - Autentikasi sukses", "#0F8B8D")
            self.root.update()
            self.root.after(1200, self.root.destroy)   # tutup, lalu dashboard dibuka
        else:
            self.attempts += 1
            sisa = MAX_ATTEMPTS - self.attempts
            if sisa <= 0:
                self.locked_until = time.time() + LOCK_SECONDS
                self.attempts = 0
                self.set_status(f"GAGAL. Terkunci {LOCK_SECONDS} detik.", "#C8553D")
            else:
                self.set_status(f"GAGAL: {msg} (sisa percobaan {sisa})", "#C8553D")


# ------------------------------------------------------------------ dashboard robot simulasi
class Dashboard:
    CELL = 40
    COLS, ROWS = 16, 10
    LOCK_ON_REMOVE = False   # True = dashboard menutup sendiri saat flashdisk dicabut

    def __init__(self, root, session_start):
        self.root = root
        self.session_start = session_start
        self.estop = False
        self.running = False
        self.x, self.y = 2, 5
        self.dx = self.dy = 0
        self.battery = 100.0
        self.speed = tk.DoubleVar(value=2.0)
        self.dist = 0
        self.obstacles = {(6, 3), (6, 4), (6, 5), (10, 6), (10, 7), (11, 2)}
        root.title("Dashboard Robot Simulasi - Sesi Owner aktif (RAM)")
        root.configure(bg="#0E1B24")
        self._build()
        self.log("Sesi Owner dibuka. Robot siap.")
        self.usb_ok = True
        self.tick()
        self.check_usb()

    def check_usb(self):
        ok = bool(find_urmk_roots())
        if ok != self.usb_ok:
            self.usb_ok = ok
            self.log("Flashdisk dicabut." if not ok else "Flashdisk terpasang kembali.")
            if not ok and self.LOCK_ON_REMOVE:
                self.log("Sesi dikunci karena flashdisk dicabut.")
                self.root.after(800, self.logout)
        self.lbl_usb.config(text="Flashdisk: " + ("terpasang" if ok else "DICABUT"),
                            fg="#7FE0A8" if ok else "#F2A93B")
        self.root.after(1000, self.check_usb)

    def _build(self):
        bg = "#0E1B24"
        left = tk.Frame(self.root, bg=bg)
        left.grid(row=0, column=0, padx=10, pady=10)
        self.canvas = tk.Canvas(left, width=self.COLS * self.CELL, height=self.ROWS * self.CELL,
                                bg="#EAF3F2", highlightthickness=0)
        self.canvas.pack()
        right = tk.Frame(self.root, bg=bg)
        right.grid(row=0, column=1, sticky="n", padx=10, pady=10)

        def lab(t):
            return tk.Label(right, text=t, bg=bg, fg="white", font=("Calibri", 11))
        self.lbl_state = tk.Label(right, text="", font=("Calibri", 14, "bold"), width=22, pady=6)
        self.lbl_state.pack(pady=4)
        self.lbl_batt = lab("")
        self.lbl_batt.pack(anchor="w")
        self.lbl_pos = lab("")
        self.lbl_pos.pack(anchor="w")
        self.lbl_dist = lab("")
        self.lbl_dist.pack(anchor="w")
        self.lbl_sens = lab("")
        self.lbl_sens.pack(anchor="w")
        self.lbl_sess = lab("")
        self.lbl_sess.pack(anchor="w")
        self.lbl_usb = lab("")
        self.lbl_usb.pack(anchor="w", pady=(0, 6))

        pad = tk.Frame(right, bg=bg)
        pad.pack(pady=6)
        tk.Button(pad, text="▲", width=4, command=lambda: self.move(0, -1)).grid(row=0, column=1)
        tk.Button(pad, text="◄", width=4, command=lambda: self.move(-1, 0)).grid(row=1, column=0)
        tk.Button(pad, text="■", width=4, command=self.stop).grid(row=1, column=1)
        tk.Button(pad, text="►", width=4, command=lambda: self.move(1, 0)).grid(row=1, column=2)
        tk.Button(pad, text="▼", width=4, command=lambda: self.move(0, 1)).grid(row=2, column=1)
        lab("Kecepatan (sel/detik)").pack(anchor="w")
        tk.Scale(right, from_=1, to=5, resolution=0.5, orient="horizontal", variable=self.speed,
                 bg="#0E1B24", fg="white", highlightthickness=0, length=200).pack()
        self.btn_es = tk.Button(right, text="EMERGENCY STOP", bg="#C8553D", fg="white",
                                font=("Calibri", 12, "bold"), command=self.toggle_estop, width=20)
        self.btn_es.pack(pady=6)
        tk.Button(right, text="Isi baterai", command=self.charge, width=20).pack()
        tk.Button(right, text="Akhiri sesi (Logout)", command=self.logout, width=20).pack(pady=6)

        self.txt = tk.Text(self.root, height=6, width=100, bg="#12303B", fg="#EAF3F2",
                           font=("Courier New", 9), state="disabled")
        self.txt.grid(row=1, column=0, columnspan=2, padx=10, pady=(0, 6))
        tk.Label(self.root, bg="#0E1B24", fg="#7FB7BE", font=("Calibri", 9),
                 text="Simulasi. Autentikasi Owner bukan sistem keselamatan; E-stop nyata harus berdiri sendiri.").grid(
            row=2, column=0, columnspan=2, pady=(0, 8))
        self.root.protocol("WM_DELETE_WINDOW", self.logout)

    def log(self, msg):
        self.txt.config(state="normal")
        self.txt.insert("end", time.strftime("[%H:%M:%S] ") + msg + "\n")
        self.txt.see("end")
        self.txt.config(state="disabled")

    def move(self, dx, dy):
        if self.estop:
            self.log("Perintah ditolak: E-STOP aktif.")
            return
        if self.battery <= 0:
            self.log("Perintah ditolak: baterai habis.")
            return
        self.dx, self.dy, self.running = dx, dy, True
        self.log(f"Perintah gerak ({dx},{dy})")

    def stop(self):
        self.running = False
        self.log("Robot berhenti.")

    def toggle_estop(self):
        self.estop = not self.estop
        if self.estop:
            self.running = False
            self.btn_es.config(text="RESET E-STOP")
            self.log("EMERGENCY STOP diaktifkan.")
        else:
            self.btn_es.config(text="EMERGENCY STOP")
            self.log("E-STOP direset.")

    def charge(self):
        self.battery = 100.0
        self.log("Baterai diisi penuh.")

    def logout(self):
        self.session_start = None   # sesi di RAM dihapus
        self.root.destroy()

    def blocked(self, nx, ny):
        return not (0 <= nx < self.COLS and 0 <= ny < self.ROWS) or (nx, ny) in self.obstacles

    def tick(self):
        step_ms = int(1000 / self.speed.get())
        if self.running and not self.estop and self.battery > 0:
            nx, ny = self.x + self.dx, self.y + self.dy
            if self.blocked(nx, ny):
                self.running = False
                self.log("Sensor: rintangan, robot berhenti otomatis.")
            else:
                self.x, self.y = nx, ny
                self.dist += 1
                self.battery = max(0.0, self.battery - 0.6 - 0.2 * self.speed.get())
                if self.battery <= 0:
                    self.running = False
                    self.log("Baterai habis.")
        self.draw()
        self.root.after(step_ms, self.tick)

    def draw(self):
        c, s = self.canvas, self.CELL
        c.delete("all")
        for i in range(self.COLS + 1):
            c.create_line(i * s, 0, i * s, self.ROWS * s, fill="#CFE0DE")
        for j in range(self.ROWS + 1):
            c.create_line(0, j * s, self.COLS * s, j * s, fill="#CFE0DE")
        for (ox, oy) in self.obstacles:
            c.create_rectangle(ox * s, oy * s, ox * s + s, oy * s + s, fill="#5B7B86", outline="")
        color = "#C8553D" if self.estop else "#0F8B8D"
        c.create_oval(self.x * s + 5, self.y * s + 5, self.x * s + s - 5, self.y * s + s - 5, fill=color, outline="")
        if self.dx or self.dy:
            cx, cy = self.x * s + s / 2, self.y * s + s / 2
            c.create_line(cx, cy, cx + self.dx * 14, cy + self.dy * 14, fill="white", width=3)
        state = "E-STOP" if self.estop else ("BERGERAK" if self.running else "SIAGA")
        self.lbl_state.config(text=state, bg="#C8553D" if self.estop else ("#0F8B8D" if self.running else "#2E5E6B"), fg="white")
        self.lbl_batt.config(text=f"Baterai: {self.battery:.0f}%")
        self.lbl_pos.config(text=f"Posisi: ({self.x}, {self.y})")
        self.lbl_dist.config(text=f"Jarak tempuh: {self.dist} sel")
        ahead = self.blocked(self.x + self.dx, self.y + self.dy) if (self.dx or self.dy) else False
        self.lbl_sens.config(text="Sensor depan: " + ("RINTANGAN" if ahead else "bebas"))
        up = int(time.time() - self.session_start) if self.session_start else 0
        self.lbl_sess.config(text=f"Sesi Owner (RAM): {up // 60:02d}:{up % 60:02d}")


def main():
    if tk is None:
        print("tkinter tidak tersedia. Di Linux: sudo apt install python3-tk")
        sys.exit(1)
    root = tk.Tk()
    login = LoginWindow(root)
    root.mainloop()
    if login.success:
        dash_root = tk.Tk()
        Dashboard(dash_root, time.time())
        dash_root.mainloop()


if __name__ == "__main__":
    main()
