"""URMK Desktop v1.0 - antarmuka Windows untuk mesin autentikasi URMK di Ubuntu WSL.
Tidak membuat/mengubah kunci. Hanya: deteksi USB -> pilih Owner -> passphrase -> panggil CLI di WSL."""
import json, os, shlex, subprocess, threading, tkinter as tk

BASE = os.path.dirname(os.path.abspath(__file__))
CFG = json.load(open(os.path.join(BASE, "config.json"), encoding="utf-8"))
NOWIN = 0x08000000 if os.name == "nt" else 0  # sembunyikan jendela console

def _dec(b):
    if not b: return ""
    return (b.decode("utf-16-le", "replace") if b"\x00" in b else b.decode("utf-8", "replace")).replace("\x00", "").strip()

class R:
    def __init__(self, rc, out, err): self.returncode, self.stdout, self.stderr = rc, _dec(out), _dec(err)

def run(args, input=None, timeout=None):
    p = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, creationflags=NOWIN)
    try:
        out, err = p.communicate(input.encode() if input else None, timeout=timeout)
    except subprocess.TimeoutExpired:
        p.kill()  # tidak menunggu lagi supaya tidak menggantung
        raise
    return R(p.returncode, out, err)

def wsl(*extra):
    d = (CFG.get("wsl_distro") or "").strip()
    return ["wsl.exe"] + (["-d", d] if d else []) + list(extra)

def detect_usb():
    ps = ("Get-CimInstance Win32_LogicalDisk -Filter 'DriveType=2' | "
          "Select-Object DeviceID,VolumeName,Size | ConvertTo-Json -Compress")
    try:
        out = run(["powershell", "-NoProfile", "-Command", ps], timeout=15).stdout.strip()
        if not out:
            return []
        d = json.loads(out)
        return d if isinstance(d, list) else [d]
    except Exception:
        return []

def mount_path(letter):  # "E:" -> "/mnt/e"
    return "/mnt/" + letter.rstrip(":").lower()

def ensure_mount(letter):
    mp = mount_path(letter)
    sh = f"mkdir -p {mp} && (mountpoint -q {mp} || mount -t drvfs {letter} {mp})"
    r = run(wsl("-u", "root", "--", "sh", "-c", sh), timeout=30)
    return r.returncode == 0, (r.stderr or r.stdout)

def authenticate(letter, role, passphrase):
    if CFG.get("auto_mount_usb", True):
        ok, err = ensure_mount(letter)
        if not ok:
            return False, "Gagal mount USB di WSL: " + err
    cmd = CFG["auth_command"].format(role=role, mount=mount_path(letter))
    if CFG.get("use_pty", True):
        h = run(wsl("wslpath", "-a", os.path.join(BASE, "pty_run.py")), timeout=15).stdout.strip()
        if not h:
            return False, "Gagal menemukan pty_run.py di WSL (wslpath)."
        cmd = "python3 " + shlex.quote(h) + " " + cmd
    r = run(wsl("--", "bash", "-lc", cmd),
            input=passphrase + "\n", timeout=CFG.get("timeout_seconds", 60))
    return r.returncode == 0, (r.stdout + "\n" + r.stderr).strip()

class App(tk.Tk):
    BG, FG, ACC = "#0d1117", "#e6edf3", "#2f81f7"
    def __init__(self):
        super().__init__()
        self.title("URMK Desktop v1.0")
        self.configure(bg=self.BG); self.geometry("460x560"); self.resizable(False, False)
        self.usb = []; self.busy = False
        L = lambda t, **k: tk.Label(self, text=t, bg=self.BG, fg=k.pop("fg", self.FG), **k)
        L("UNIVERSAL ROBOT MASTER KEY", font=("Segoe UI", 14, "bold")).pack(pady=(24, 0))
        L("Owner Authentication System · Prototype", fg="#8b949e").pack(pady=(0, 16))
        L("USB Device", fg="#8b949e").pack(anchor="w", padx=30)
        self.usb_var = tk.StringVar(value="Mencari USB...")
        self.usb_lbl = tk.Label(self, textvariable=self.usb_var, bg="#161b22", fg=self.FG,
                                anchor="w", padx=10, pady=8); self.usb_lbl.pack(fill="x", padx=30, pady=(2, 14))
        L("Pilih identitas Owner", fg="#8b949e").pack(anchor="w", padx=30)
        self.role = tk.StringVar(value="primary")
        for val, txt in (("primary", "Owner Utama (Primary)"), ("backup", "Owner Cadangan (Backup)")):
            tk.Radiobutton(self, text=txt, variable=self.role, value=val, bg=self.BG, fg=self.FG,
                           selectcolor="#161b22", activebackground=self.BG, activeforeground=self.FG
                           ).pack(anchor="w", padx=30)
        L("Owner Passphrase", fg="#8b949e").pack(anchor="w", padx=30, pady=(14, 0))
        self.pw = tk.Entry(self, show="•", bg="#161b22", fg=self.FG, insertbackground=self.FG, relief="flat")
        self.pw.pack(fill="x", padx=30, ipady=6); self.pw.bind("<Return>", lambda e: self.go())
        self.btn = tk.Button(self, text="AUTHENTICATE OWNER", command=self.go, bg=self.ACC, fg="white",
                             relief="flat", font=("Segoe UI", 10, "bold"), pady=8)
        self.btn.pack(fill="x", padx=30, pady=18)
        self.status = tk.Label(self, text="", bg=self.BG, fg=self.FG, font=("Segoe UI", 16, "bold")); self.status.pack()
        self.detail = tk.Label(self, text="", bg=self.BG, fg="#8b949e", wraplength=400, justify="left"); self.detail.pack(pady=6)
        self.poll()

    def poll(self):
        def work():
            u = detect_usb(); self.after(0, lambda: self.set_usb(u))
        threading.Thread(target=work, daemon=True).start()
        self.after(4000, self.poll)

    def set_usb(self, u):
        self.usb = u
        if u:
            d = u[0]; gb = round(int(d.get("Size") or 0) / 1e9, 1)
            self.usb_var.set(f"Detected · {d['DeviceID']} {d.get('VolumeName') or ''} · {gb} GB")
        else:
            self.usb_var.set("USB tidak terdeteksi")

    def go(self):
        if self.busy: return
        if not self.usb: return self.show("ACCESS DENIED", "#f85149", "USB tidak terdeteksi.")
        if not self.pw.get(): return self.show("ACCESS DENIED", "#f85149", "Passphrase kosong.")
        self.busy = True; self.btn.config(state="disabled"); self.show("Memverifikasi...", self.FG, "")
        pw, letter, role = self.pw.get(), self.usb[0]["DeviceID"], self.role.get()
        self.pw.delete(0, "end")
        def work():
            try: ok, msg = authenticate(letter, CFG["role_" + role], pw)
            except subprocess.TimeoutExpired: ok, msg = False, "Timeout: tidak ada respons dari WSL."
            except Exception as e: ok, msg = False, str(e)
            self.after(0, lambda: self.done(ok, msg))
        threading.Thread(target=work, daemon=True).start()

    def done(self, ok, msg):
        self.busy = False; self.btn.config(state="normal")
        if ok: self.show("ACCESS GRANTED", "#3fb950", "Sesi aktif di WSL. USB boleh dilepas.\n" + msg[-200:])
        else: self.show("ACCESS DENIED", "#f85149", msg[-300:] or "Autentikasi gagal.")

    def show(self, t, color, d):
        self.status.config(text=t, fg=color); self.detail.config(text=d)

if __name__ == "__main__":
    App().mainloop()
