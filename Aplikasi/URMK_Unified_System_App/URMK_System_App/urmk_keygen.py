"""
URMK Key Generator - membuat / mengganti pasangan kunci di flashdisk
Hasilnya sama dengan panduan Tahap 1 (Ed25519, private key terenkripsi passphrase,
nama file dan folder sama), dan kompatibel dengan OpenSSL & urmk_app.py.

Fitur:
  - Periksa: bandingkan sidik jari public key utama vs cadangan (sama/beda)
  - Buat/ganti kunci cadangan (atau utama) sebagai pasangan BARU
  - Menolak passphrase yang sama dengan kunci lainnya
  - Memverifikasi kunci baru (tanda tangan uji) sebelum menimpa file lama
  - Opsional: perbarui trusted_keys milik robot simulasi
Jalankan: python urmk_keygen.py     (butuh: pip install cryptography)
"""
import os
import shutil
import hashlib
import secrets
from pathlib import Path

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

from urmk_app import find_urmk_roots, TRUSTED_DIR

try:
    import tkinter as tk
    from tkinter import ttk, messagebox, filedialog
except ImportError:
    tk = None

PAIRS = {
    "Kunci Cadangan": ("backup", "owner_backup_private.pem", "owner_backup_public.pem"),
    "Kunci Utama": ("owner", "owner_primary_private.pem", "owner_primary_public.pem"),
}
MIN_PASS = 10


# ------------------------------------------------------------------ logika inti
def fingerprint(pub_path: Path) -> str:
    pub = serialization.load_pem_public_key(pub_path.read_bytes())
    raw = pub.public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    h = hashlib.sha256(raw).hexdigest()[:24]
    return ":".join(h[i:i + 4] for i in range(0, len(h), 4))


def passphrase_opens(private_path: Path, passphrase: str) -> bool:
    if not private_path.is_file():
        return False
    try:
        serialization.load_pem_private_key(private_path.read_bytes(), password=passphrase.encode("utf-8"))
        return True
    except (ValueError, TypeError):
        return False


def check_pair(root: Path):
    """Kembalikan (fp_utama, fp_cadangan, sama?) atau None jika file tidak lengkap."""
    p = root / "owner" / "owner_primary_public.pem"
    b = root / "backup" / "owner_backup_public.pem"
    res = {}
    for name, f in (("utama", p), ("cadangan", b)):
        try:
            res[name] = fingerprint(f) if f.is_file() else None
        except Exception:
            res[name] = None
    same = res["utama"] is not None and res["utama"] == res["cadangan"]
    return res["utama"], res["cadangan"], same


def generate_pair(root: Path, label: str, passphrase: str):
    """Buat pasangan kunci baru. File lama baru ditimpa setelah kunci baru lolos uji."""
    folder, priv_name, pub_name = PAIRS[label]
    other_label = "Kunci Utama" if label == "Kunci Cadangan" else "Kunci Cadangan"
    o_folder, o_priv, _ = PAIRS[other_label]

    if len(passphrase) < MIN_PASS:
        raise ValueError(f"Passphrase minimal {MIN_PASS} karakter.")
    if len(set(passphrase)) < 5:
        raise ValueError("Passphrase terlalu sederhana.")
    if passphrase_opens(root / o_folder / o_priv, passphrase):
        raise ValueError(f"Passphrase ini sama dengan passphrase {other_label}. Pakai passphrase yang berbeda.")

    target = root / folder
    target.mkdir(parents=True, exist_ok=True)
    priv_path, pub_path = target / priv_name, target / pub_name
    tmp_priv, tmp_pub = target / (priv_name + ".tmp"), target / (pub_name + ".tmp")

    key = Ed25519PrivateKey.generate()
    priv_pem = key.private_bytes(
        serialization.Encoding.PEM,
        serialization.PrivateFormat.PKCS8,
        serialization.BestAvailableEncryption(passphrase.encode("utf-8")),
    )
    pub_pem = key.public_key().public_bytes(
        serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo
    )
    tmp_priv.write_bytes(priv_pem)
    tmp_pub.write_bytes(pub_pem)

    # uji: buka dengan passphrase, tandatangani, verifikasi dengan public key
    try:
        k2 = serialization.load_pem_private_key(tmp_priv.read_bytes(), password=passphrase.encode("utf-8"))
        pub2 = serialization.load_pem_public_key(tmp_pub.read_bytes())
        msg = secrets.token_bytes(32)
        pub2.verify(k2.sign(msg), msg)
        new_fp = fingerprint(tmp_pub)
        other_pub = root / o_folder / PAIRS[other_label][2]
        if other_pub.is_file() and fingerprint(other_pub) == new_fp:
            raise ValueError("Kunci baru sama dengan kunci lainnya (tidak mungkin terjadi, dibatalkan).")
    except Exception:
        for f in (tmp_priv, tmp_pub):
            f.unlink(missing_ok=True)
        raise

    os.replace(tmp_priv, priv_path)
    os.replace(tmp_pub, pub_path)
    return new_fp


def update_trusted(root: Path):
    TRUSTED_DIR.mkdir(exist_ok=True)
    n = 0
    for label, (folder, _, pub) in PAIRS.items():
        src = root / folder / pub
        if src.is_file():
            shutil.copy(src, TRUSTED_DIR / pub)
            n += 1
    return n


# ------------------------------------------------------------------ GUI
class KeygenApp:
    def __init__(self, win):
        self.win = win
        self.root_path = None
        win.title("URMK - Pembuat Kunci Owner")
        win.geometry("560x640")
        win.configure(bg="#0E1B24")
        bg = "#0E1B24"
        tk.Label(win, text="PEMBUAT KUNCI URMK", bg=bg, fg="#F2A93B", font=("Cambria", 16, "bold")).pack(pady=(14, 0))
        tk.Label(win, text="Buat / ganti pasangan kunci langsung di flashdisk", bg=bg, fg="#7FB7BE",
                 font=("Calibri", 11)).pack(pady=(0, 8))

        f = tk.Frame(win, bg=bg)
        f.pack(fill="x", padx=24)
        tk.Label(f, text="Flashdisk", bg=bg, fg="white").grid(row=0, column=0, sticky="w")
        self.cb = ttk.Combobox(f, state="readonly", width=42)
        self.cb.grid(row=1, column=0, sticky="we")
        self.cb.bind("<<ComboboxSelected>>", lambda e: self.select())
        tk.Button(f, text="Scan", command=self.scan, width=8).grid(row=1, column=1, padx=4)
        tk.Button(f, text="Manual", command=self.manual, width=8).grid(row=1, column=2)
        f.columnconfigure(0, weight=1)

        box = tk.LabelFrame(win, text=" 1. Periksa kunci ", bg=bg, fg="#F2A93B", font=("Calibri", 11, "bold"))
        box.pack(fill="x", padx=24, pady=10)
        self.lbl_p = tk.Label(box, text="Utama    : -", bg=bg, fg="white", font=("Courier New", 10), anchor="w")
        self.lbl_p.pack(fill="x", padx=8)
        self.lbl_b = tk.Label(box, text="Cadangan : -", bg=bg, fg="white", font=("Courier New", 10), anchor="w")
        self.lbl_b.pack(fill="x", padx=8)
        self.lbl_r = tk.Label(box, text="", bg=bg, fg="white", font=("Calibri", 12, "bold"), anchor="w")
        self.lbl_r.pack(fill="x", padx=8, pady=(2, 0))
        tk.Button(box, text="Periksa ulang", command=self.check).pack(pady=6)

        box2 = tk.LabelFrame(win, text=" 2. Buat kunci baru ", bg=bg, fg="#F2A93B", font=("Calibri", 11, "bold"))
        box2.pack(fill="x", padx=24, pady=4)
        tk.Label(box2, text="Kunci yang dibuat/diganti", bg=bg, fg="white").pack(anchor="w", padx=8)
        self.cb_which = ttk.Combobox(box2, state="readonly", values=list(PAIRS), width=30)
        self.cb_which.current(0)
        self.cb_which.pack(anchor="w", padx=8, pady=(0, 6))
        tk.Label(box2, text=f"Passphrase baru (min. {MIN_PASS} karakter)", bg=bg, fg="white").pack(anchor="w", padx=8)
        self.e1 = tk.Entry(box2, show="•", width=40, font=("Calibri", 12))
        self.e1.pack(anchor="w", padx=8, pady=(0, 6))
        tk.Label(box2, text="Ulangi passphrase", bg=bg, fg="white").pack(anchor="w", padx=8)
        self.e2 = tk.Entry(box2, show="•", width=40, font=("Calibri", 12))
        self.e2.pack(anchor="w", padx=8, pady=(0, 6))
        self.var_trust = tk.BooleanVar(value=True)
        tk.Checkbutton(box2, text="Perbarui trusted_keys robot simulasi otomatis", variable=self.var_trust,
                       bg=bg, fg="white", selectcolor="#12303B", activebackground=bg,
                       activeforeground="white").pack(anchor="w", padx=8)
        tk.Button(box2, text="BUAT KUNCI BARU", command=self.generate, bg="#0F8B8D", fg="white",
                  font=("Calibri", 12, "bold"), width=24).pack(pady=8)

        self.log = tk.Text(win, height=7, bg="#12303B", fg="#EAF3F2", font=("Courier New", 9), state="disabled")
        self.log.pack(fill="both", expand=True, padx=24, pady=(4, 12))
        self.scan()

    def say(self, m):
        self.log.config(state="normal")
        self.log.insert("end", m + "\n")
        self.log.see("end")
        self.log.config(state="disabled")

    def scan(self):
        roots = find_urmk_roots()
        self.cb["values"] = [str(r) for r in roots]
        if roots:
            self.cb.current(0)
            self.select()
        else:
            self.cb.set("")
            self.root_path = None
            self.say("Folder URMK tidak ditemukan. Colok flashdisk lalu Scan, atau pilih Manual.")

    def manual(self):
        d = filedialog.askdirectory(title="Pilih folder URMK (atau drive flashdisk)")
        if d:
            p = Path(d)
            if p.name != "URMK":
                p = p / "URMK"        # dibuat otomatis jika belum ada
            self.cb["values"] = [str(p)]
            self.cb.current(0)
            self.select()

    def select(self):
        self.root_path = Path(self.cb.get())
        self.check()

    def check(self):
        if not self.root_path:
            return
        fp, fb, same = check_pair(self.root_path)
        self.lbl_p.config(text=f"Utama    : {fp or 'tidak ada'}")
        self.lbl_b.config(text=f"Cadangan : {fb or 'tidak ada'}")
        if fp and fb:
            if same:
                self.lbl_r.config(text="SAMA - cadangan perlu diganti", fg="#F2A93B")
            else:
                self.lbl_r.config(text="BEDA - kunci sudah benar", fg="#7FE0A8")
        else:
            self.lbl_r.config(text="Salah satu kunci belum ada", fg="#F2A93B")

    def generate(self):
        if not self.root_path:
            messagebox.showwarning("URMK", "Pilih flashdisk dulu.")
            return
        label = self.cb_which.get()
        pw1, pw2 = self.e1.get(), self.e2.get()
        if pw1 != pw2:
            messagebox.showerror("URMK", "Kedua passphrase tidak sama.")
            return
        folder, priv, _ = PAIRS[label]
        exists = (self.root_path / folder / priv).is_file()
        msg = f"Buat {label} baru di {self.root_path}?"
        if exists:
            msg += f"\n\n{label} yang lama akan DITIMPA dan tidak bisa dipakai lagi."
        if not messagebox.askyesno("Konfirmasi", msg):
            return
        try:
            fp = generate_pair(self.root_path, label, pw1)
        except Exception as e:
            self.say(f"GAGAL: {e}")
            messagebox.showerror("URMK", str(e))
            return
        finally:
            self.e1.delete(0, "end")
            self.e2.delete(0, "end")
        self.say(f"BERHASIL: {label} baru dibuat dan lolos uji tanda tangan.")
        self.say(f"Sidik jari: {fp}")
        if self.var_trust.get():
            n = update_trusted(self.root_path)
            self.say(f"trusted_keys diperbarui ({n} public key).")
        self.check()
        messagebox.showinfo("URMK", f"{label} baru berhasil dibuat.\nCatat passphrase di tempat aman.")


def main():
    if tk is None:
        print("tkinter tidak tersedia.")
        return
    w = tk.Tk()
    KeygenApp(w)
    w.mainloop()


if __name__ == "__main__":
    main()
