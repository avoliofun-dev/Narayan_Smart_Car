"""
Panel "Robot ESP32" untuk aplikasi URMK: baca, verifikasi, dan daftarkan robot Narayan fisik
lewat USB Serial, Bluetooth (port COM), atau WiFi. Logika protokol ada di urmk_robot_link.py.
"""
import queue, threading, time
import tkinter as tk
from tkinter import ttk, messagebox, simpledialog

import urmk_robot_link as link

BG, PANEL, FG, MUTED = "#101820", "#192631", "#e8f0f5", "#9aabb8"
ACC, WARN, RED, GREEN, GOLD = "#1f8a83", "#d89b36", "#c65353", "#42ad79", "#e2b86c"

MODES = {"USB Serial": "usb", "Bluetooth (port COM)": "bt", "WiFi (IP)": "wifi"}
EXPRESSIONS = ["normal", "happy", "sad", "angry", "curious", "sleepy", "think"]


class RobotLinkFrame(tk.Frame):
    def __init__(self, parent, fleet_manager, base_dir):
        super().__init__(parent, bg=BG)
        self.fleet = fleet_manager
        self.store = link.LinkStore(f"{base_dir}/fleet_data/robot_links.json")
        self.robot_info = None
        self.verified = None          # None = belum dicek, True/False
        self.q = queue.Queue()
        self.busy = False
        self._build()
        self._draw_face("normal", offline=True)
        self.after(120, self._poll)

    # ---------------------------------------------------------- UI
    @staticmethod
    def _shade(hexcolor, f):
        h = hexcolor.lstrip("#")
        r, g, b = (int(h[i:i + 2], 16) for i in (0, 2, 4))
        return "#%02x%02x%02x" % tuple(max(0, min(255, int(v * f))) for v in (r, g, b))

    def _btn(self, parent, text, cmd, color=ACC):
        b = tk.Button(parent, text=text, command=cmd, bg=color, fg="white", relief="flat", bd=0,
                      padx=14, pady=8, cursor="hand2", font=("Segoe UI", 9, "bold"),
                      activebackground=self._shade(color, 1.2), activeforeground="white")
        b.bind("<Enter>", lambda e: b.config(bg=self._shade(color, 1.15)))
        b.bind("<Leave>", lambda e: b.config(bg=color))
        return b

    def _card(self, parent, title=None):
        card = tk.Frame(parent, bg=PANEL, highlightthickness=1, highlightbackground="#2a3d4a")
        if title:
            tk.Label(card, text=title, bg=PANEL, fg="#79c9c0", font=("Segoe UI", 10, "bold")).pack(anchor="w", padx=14, pady=(12, 4))
        return card

    def _build(self):
        self.grid_columnconfigure(0, weight=0)
        self.grid_columnconfigure(1, weight=1)
        self.grid_rowconfigure(0, weight=1)

        left = tk.Frame(self, bg=BG); left.grid(row=0, column=0, sticky="ns", padx=(18, 9), pady=14)
        right = tk.Frame(self, bg=BG); right.grid(row=0, column=1, sticky="nsew", padx=(9, 18), pady=14)

        # ---- kolom kiri ----
        head = tk.Frame(left, bg=BG); head.pack(fill="x")
        tk.Label(head, text="Robot ESP32", bg=BG, fg=FG, font=("Segoe UI", 22, "bold")).pack(side="left")
        tk.Label(head, text="NARAYAN CORE v3.3+", bg="#173b3b", fg="#83d6c9", font=("Segoe UI", 8, "bold"),
                 padx=10, pady=5).pack(side="left", padx=12)
        tk.Label(left, text="Baca, verifikasi, dan daftarkan robot fisik lewat USB, Bluetooth, atau WiFi.",
                 bg=BG, fg=MUTED, font=("Segoe UI", 10)).pack(anchor="w", pady=(2, 10))

        conn = self._card(left, "KONEKSI"); conn.pack(fill="x", pady=(0, 10))
        row = tk.Frame(conn, bg=PANEL); row.pack(fill="x", padx=14, pady=(2, 4))
        self.mode = tk.StringVar(value="USB Serial")
        cb = ttk.Combobox(row, textvariable=self.mode, values=list(MODES), state="readonly", width=19)
        cb.pack(side="left", padx=(0, 8)); cb.bind("<<ComboboxSelected>>", lambda e: self._mode_changed())
        self.target = tk.StringVar()
        self.target_cb = ttk.Combobox(row, textvariable=self.target, width=26)
        self.target_cb.pack(side="left", padx=4)
        row2 = tk.Frame(conn, bg=PANEL); row2.pack(fill="x", padx=14, pady=(4, 2))
        self._btn(row2, "SCAN", self.scan, "#304957").pack(side="left", padx=(0, 8))
        self._btn(row2, "BACA ROBOT", self.read).pack(side="left")
        self.hint = tk.Label(conn, text="", bg=PANEL, fg=MUTED, font=("Segoe UI", 9), anchor="w", justify="left", wraplength=690)
        self.hint.pack(fill="x", padx=14, pady=(6, 12))

        mid = tk.Frame(left, bg=BG); mid.pack(fill="x")
        facecard = self._card(mid, "TAMPILAN ROBOT"); facecard.pack(side="left", fill="y", padx=(0, 10))
        self.face = tk.Canvas(facecard, width=192, height=96, bg="black", highlightthickness=2, highlightbackground="#2a3d4a")
        self.face.pack(padx=14, pady=6)
        ex = tk.Frame(facecard, bg=PANEL); ex.pack(fill="x", padx=14, pady=(2, 14))
        self.expr = tk.StringVar(value="happy")
        ttk.Combobox(ex, textvariable=self.expr, values=EXPRESSIONS, state="readonly", width=9).pack(side="left")
        self._btn(ex, "KIRIM", self.send_expr, "#304957").pack(side="left", padx=6)

        infocard = self._card(mid, "INFORMASI & IDENTITAS"); infocard.pack(side="left", fill="both", expand=True)
        grid = tk.Frame(infocard, bg=PANEL); grid.pack(fill="x", padx=14, pady=(0, 12))
        self.v = {}
        for i, (key, label) in enumerate([("robot_id", "Robot ID"), ("name", "Nama"), ("fw", "Firmware"), ("profile", "Profile"),
                                          ("uptime", "Uptime"), ("wifi", "WiFi"), ("bt", "Bluetooth"), ("ident", "Identitas")]):
            tk.Label(grid, text=label, bg=PANEL, fg=MUTED, font=("Segoe UI", 9), width=10, anchor="w").grid(row=i, column=0, sticky="w", pady=2)
            self.v[key] = tk.StringVar(value="-")
            lbl = tk.Label(grid, textvariable=self.v[key], bg=PANEL, fg=FG, font=("Consolas", 10), anchor="w")
            lbl.grid(row=i, column=1, sticky="w", pady=2)
            if key == "ident": self.ident_lbl = lbl

        act = tk.Frame(left, bg=BG); act.pack(fill="x", pady=10)
        self._btn(act, "PAIRING", self.pair_dialog, "#304957").pack(side="left", padx=(0, 8))
        self._btn(act, "VERIFIKASI IDENTITAS", self.verify).pack(side="left", padx=8)
        self._btn(act, "DAFTARKAN KE FLEET", self.register_fleet, "#8d6530").pack(side="left", padx=8)

        tk.Label(left, text="ℹ  PAIRING: kunci diambil otomatis lewat USB atau dibuat dari password sendiri.\n"
                            "WiFi/Bluetooth hanya membaca & memverifikasi; ubah konfigurasi hanya lewat USB. Bukan safety controller.",
                 bg=BG, fg=GOLD, justify="left", font=("Segoe UI", 9), wraplength=720, anchor="w").pack(fill="x")

        # ---- kolom kanan: log setinggi penuh ----
        logf = self._card(right); logf.pack(fill="both", expand=True)
        lh = tk.Frame(logf, bg=PANEL); lh.pack(fill="x", padx=14, pady=(12, 6))
        tk.Label(lh, text="LOG & STATUS", bg=PANEL, fg="#79c9c0", font=("Segoe UI", 11, "bold")).pack(side="left")
        self._btn(lh, "BERSIHKAN", lambda: self.logbox.delete("1.0", "end"), "#304957").pack(side="right", padx=(6, 0))
        self._btn(lh, "SALIN LOG", self.copy_log, "#304957").pack(side="right")
        lb = tk.Frame(logf, bg=PANEL); lb.pack(fill="both", expand=True, padx=14, pady=(0, 14))
        sb = tk.Scrollbar(lb); sb.pack(side="right", fill="y")
        self.logbox = tk.Text(lb, bg="#0b1218", fg="#cfe3ee", insertbackground="white", width=40, height=10, relief="flat",
                              font=("Consolas", 11), wrap="word", yscrollcommand=sb.set, padx=10, pady=8)
        self.logbox.pack(side="left", fill="both", expand=True)
        sb.config(command=self.logbox.yview)
        self.logbox.tag_configure("err", foreground="#f08a8a")
        self.logbox.tag_configure("ok", foreground="#7fd8a6")
        self._mode_changed()

    def _mode_changed(self):
        kind = MODES[self.mode.get()]
        self.target.set("")
        self.target_cb.configure(values=[])
        self.hint.config(text={
            "usb": "Pilih port USB ESP32 (mis. COM5). Tutup Serial Monitor Arduino lebih dulu. Baud 115200.",
            "bt": "Pairing 'NARAYAN-XXXX' di Pengaturan Bluetooth Windows lebih dulu, lalu pilih port COM 'outgoing' (Standard Serial over Bluetooth).",
            "wifi": "Isi IP robot (mis. 192.168.1.50) atau tekan SCAN untuk mencari lewat broadcast UDP. Robot harus sudah diberi  setwifi  lewat USB.",
        }[kind])

    # ---------------------------------------------------------- util
    def copy_log(self):
        text = self.logbox.get("1.0", "end").strip()
        self.clipboard_clear(); self.clipboard_append(text)
        self._log("Log disalin ke clipboard.")

    def _log(self, msg):
        low = msg.lower()
        tag = "err" if low.startswith(("gagal", "pairing gagal", "verifikasi gagal")) else ("ok" if ("berhasil" in low or "terverifikasi" in low or low.startswith("terbaca")) else "")
        self.logbox.insert("end", time.strftime("[%H:%M:%S] ") + msg + "\n", tag); self.logbox.see("end")

    def _target(self):
        kind = MODES[self.mode.get()]
        t = self.target.get().strip()
        if kind in ("usb", "bt") and " - " in t:     # entri combobox "COM5 - deskripsi"
            t = t.split(" - ")[0].strip()
        return kind, t

    def _run(self, fn, done, label):
        if self.busy:
            return
        self.busy = True
        self._log(label + " ...")

        def work():
            try:
                self.q.put((done, fn(), None))
            except Exception as e:
                self.q.put((done, None, e))
        threading.Thread(target=work, daemon=True).start()

    def _poll(self):
        try:
            while True:
                done, res, err = self.q.get_nowait()
                self.busy = False
                if err is not None:
                    self._log("GAGAL: " + str(err))
                    if not isinstance(err, link.RobotLinkError):
                        self._log("(kesalahan tak terduga: %s)" % type(err).__name__)
                else:
                    done(res)
        except queue.Empty:
            pass
        self.after(120, self._poll)

    # ---------------------------------------------------------- aksi
    def scan(self):
        kind, _ = self._target()
        if kind == "wifi":
            def done(found):
                self._log("Ditemukan %d robot lewat WiFi." % len(found))
                self.target_cb.configure(values=[d["ip"] for d in found])
                if found:
                    self.target.set(found[0]["ip"])
                    for d in found: self._log("  %s  %s  %s" % (d["ip"], d["robot_id"], d.get("name", "")))
            self._run(lambda: link.discover_wifi(2.0), done, "Mencari robot lewat WiFi")
        else:
            try:
                ports = link.list_serial_ports()
            except link.RobotLinkError as e:
                self._log("GAGAL: " + str(e)); return
            want_bt = kind == "bt"
            items = ["%s - %s" % (d, desc) for d, desc, is_bt in ports if is_bt == want_bt]
            self.target_cb.configure(values=items)
            if items: self.target.set(items[0])
            self._log("%d port %s ditemukan." % (len(items), "Bluetooth" if want_bt else "USB/serial"))

    def read(self):
        kind, t = self._target()

        def done(info):
            self._show(info)
            key = self.store.get(info["robot_id"])
            if key:
                self._log("Link Key tersimpan — memverifikasi identitas otomatis...")
                self.verify()
            else:
                self.verified = None
                self._set_ident("BELUM PAIRING", WARN)
        self._run(lambda: link.read_robot(kind, t), done, "Membaca robot via %s" % kind.upper())

    def _show(self, info):
        self.robot_info = info
        up = int(info.get("uptime_s", 0))
        w, b = info.get("wifi", {}), info.get("bt", {})
        self.v["robot_id"].set(info.get("robot_id", "-"))
        self.v["name"].set(info.get("name", "-"))
        self.v["fw"].set(info.get("fw", "-"))
        self.v["profile"].set("%s | auto idle %s" % (info.get("profile", "-"), "ON" if info.get("auto_idle") else "OFF"))
        self.v["uptime"].set("%dj %02dm %02ds" % (up // 3600, up % 3600 // 60, up % 60))
        self.v["wifi"].set(("%s (RSSI %s)" % (w.get("ip"), w.get("rssi"))) if w.get("connected")
                           else ("terkonfigurasi, belum tersambung" if w.get("configured") else "nonaktif / belum diatur"))
        self.v["bt"].set(b.get("name", "nonaktif") if b.get("enabled") else "nonaktif")
        self._draw_face(info.get("expression", "normal"))
        self._log("Terbaca: %s (%s) %s" % (info.get("name"), info.get("robot_id"), info.get("fw")))

    def _set_ident(self, text, color):
        self.v["ident"].set(text); self.ident_lbl.config(fg=color)

    def _need_info(self):
        if not self.robot_info:
            messagebox.showwarning("URMK Robot", "Baca robot terlebih dahulu.", parent=self); return False
        return True

    def _finish_pair(self, rid, key, ok, kind, t, dlg=None):
        if ok:
            self.store.put(rid, key, kind, t)
            self.verified = True
            self._set_ident("VERIFIED  (key %s)" % link.link_key_fingerprint(key), GREEN)
            self._log("Pairing berhasil dan kunci disimpan di komputer ini.")
            if dlg is not None:
                try: dlg.destroy()
                except Exception: pass
        else:
            self._set_ident("KEY TIDAK COCOK", RED)
            self._log("Pairing GAGAL: bukti HMAC tidak cocok. Kunci tidak disimpan.")

    def pair_dialog(self):
        if not self._need_info(): return
        rid = self.robot_info["robot_id"]
        kind, t = self._target()
        dlg = tk.Toplevel(self)
        dlg.title("Pairing " + rid); dlg.configure(bg=PANEL); dlg.resizable(False, False)
        try:
            dlg.transient(self.winfo_toplevel())
        except Exception:
            pass

        def lab(text, bold=False, color=FG, top=10):
            tk.Label(dlg, text=text, bg=PANEL, fg=color, font=("Segoe UI", 10, "bold" if bold else "normal"),
                     justify="left", wraplength=540, anchor="w").pack(fill="x", padx=18, pady=(top, 2))

        def entry(show=None):
            e = tk.Entry(dlg, bg="#0e171e", fg=FG, insertbackground="white", relief="flat", show=show or "", width=44)
            e.pack(anchor="w", padx=18, pady=3, ipady=5); return e

        def need_usb():
            if kind != "usb":
                messagebox.showinfo("URMK Robot", "Langkah ini membutuhkan kabel USB. Pilih mode 'USB Serial' dan port COM robot, "
                                    "lalu buka dialog Pairing lagi.", parent=dlg)
                return False
            return True

        # A. otomatis
        lab("A. Otomatis lewat USB (paling mudah)", True, "#79c9c0", 14)
        lab("Aplikasi mengambil kunci dari robot sendiri. Anda tidak perlu tahu atau mengetik kunci apa pun.")

        def do_auto():
            if not need_usb(): return
            def work():
                info, key = link.fetch_link_key_usb(t)
                if info["robot_id"] != rid: raise link.RobotLinkError("Robot di port ini bukan %s." % rid)
                return key, link.verify_robot("usb", t, key)[1]
            self._run(work, lambda r: self._finish_pair(rid, r[0], r[1], kind, t, dlg), "Mengambil Link Key dari robot via USB")
        self._btn(dlg, "AMBIL KEY DARI ROBOT (USB)", do_auto).pack(anchor="w", padx=18, pady=6)

        # B. password sendiri
        lab("B. Pakai password buatan sendiri", True, "#79c9c0", 14)
        lab("Password 8-48 karakter biasa (huruf/angka/simbol, tanpa huruf beraksen). Disarankan 12+ karakter: "
            "orang yang merekam lalu lintas WiFi/Bluetooth bisa mencoba menebak password dari rekaman tersebut.")
        pw1 = entry("•")
        tk.Label(dlg, text="Ulangi password (hanya untuk menyetel baru):", bg=PANEL, fg=MUTED, font=("Segoe UI", 9)).pack(anchor="w", padx=18)
        pw2 = entry("•")

        def do_set():
            if not need_usb(): return
            a1 = pw1.get()
            try: link.check_passphrase(a1)
            except link.RobotLinkError as e:
                messagebox.showerror("URMK Robot", str(e), parent=dlg); return
            if a1 != pw2.get():
                messagebox.showerror("URMK Robot", "Kedua password tidak sama.", parent=dlg); return

            def work():
                info, key, ok = link.set_passphrase_usb(t, a1)
                if info["robot_id"] != rid: raise link.RobotLinkError("Robot di port ini bukan %s." % rid)
                return key, ok
            self._run(work, lambda r: self._finish_pair(rid, r[0], r[1], kind, t, dlg), "Menyetel password baru di robot (USB)")

        def do_use():
            try: key = link.derive_key(pw1.get(), rid)
            except link.RobotLinkError as e:
                messagebox.showerror("URMK Robot", str(e), parent=dlg); return
            self._run(lambda: (key, link.verify_robot(kind, t, key)[1]),
                      lambda r: self._finish_pair(rid, r[0], r[1], kind, t, dlg), "Menguji password")
        row = tk.Frame(dlg, bg=PANEL); row.pack(anchor="w", padx=18, pady=6)
        self._btn(row, "SETEL PASSWORD BARU DI ROBOT (USB)", do_set).pack(side="left", padx=(0, 8))
        self._btn(row, "PAKAI PASSWORD YANG SUDAH DISETEL", do_use, "#304957").pack(side="left")

        # C. hex manual
        lab("C. Tempel Link Key hex (cara lama)", True, "#79c9c0", 14)
        lab("Hasil perintah  pairkey  di Serial Monitor (32 karakter 0-9 / a-f).")
        hx = entry()

        def do_hex():
            try: key = link.normalize_key(hx.get())
            except link.RobotLinkError as e:
                messagebox.showerror("URMK Robot", str(e), parent=dlg); return
            self._run(lambda: (key, link.verify_robot(kind, t, key)[1]),
                      lambda r: self._finish_pair(rid, r[0], r[1], kind, t, dlg), "Menguji Link Key hex")
        self._btn(dlg, "SIMPAN & UJI KEY HEX", do_hex, "#304957").pack(anchor="w", padx=18, pady=(6, 16))

    def verify(self):
        if not self._need_info(): return
        rid = self.robot_info["robot_id"]
        entry = self.store.get(rid)
        if not entry:
            messagebox.showinfo("URMK Robot", "Robot ini belum dipairing. Tekan PAIRING terlebih dahulu.", parent=self); return
        key = entry["link_key"]; kind, t = self._target()

        def work():
            info, ok = link.verify_robot(kind, t, key)
            return info, ok

        def done(res):
            info, ok = res
            if info.get("robot_id") != rid:
                self._set_ident("ROBOT BERBEDA!", RED); self._log("Perangkat di jalur ini bukan %s." % rid); return
            self.verified = ok
            if ok:
                self._set_ident("VERIFIED  (key %s)" % link.link_key_fingerprint(key), GREEN)
                self._log("Identitas terverifikasi (HMAC cocok, nonce baru).")
            else:
                self._set_ident("GAGAL — mungkin robot palsu / key direset", RED)
                self._log("Verifikasi GAGAL: HMAC tidak cocok.")
        self._run(work, done, "Verifikasi identitas robot")

    def register_fleet(self):
        if not self._need_info(): return
        rid = self.robot_info["robot_id"]
        entry = self.store.get(rid)
        if self.verified is not True:
            if not messagebox.askyesno("Identitas belum terverifikasi",
                                       "Robot ini belum lolos verifikasi Link Key. Tetap daftarkan ke Fleet sebagai UNVERIFIED?", parent=self):
                return
        kind, t = self._target()
        fp = link.link_key_fingerprint(entry["link_key"]) if entry else ""
        rec, created = self.fleet.register_physical(rid, self.robot_info.get("name", "Narayan"), kind, t, fp, self.verified is True)
        self._log("%s di Fleet: %s" % ("Didaftarkan" if created else "Diperbarui", rid))
        messagebox.showinfo("URMK Robot", "%s ke tab Hybrid Fleet.\nOtorisasi (lease) tetap simulasi: firmware belum menegakkan lease." %
                            ("Robot didaftarkan" if created else "Data robot diperbarui"), parent=self)

    def send_expr(self):
        kind, t = self._target()
        name = self.expr.get()
        self._run(lambda: link.send_expression(kind, t, name),
                  lambda lines: (self._log("Robot: " + " | ".join(lines) if lines else "Perintah terkirim."), self._draw_face(name)),
                  "Mengirim ekspresi %s" % name)

    # ---------------------------------------------------------- gambar wajah (cermin OLED 128x64 x2)
    def _draw_face(self, expr, offline=False):
        c = self.face; c.delete("all"); S = 1.5
        if offline:
            c.create_text(96, 48, text="Belum terhubung", fill="#50727d", font=("Segoe UI", 11)); return
        W = "white"
        def rect(x, y, w, h): c.create_oval(x * S, y * S, (x + w) * S, (y + h) * S, fill=W, outline=W)
        def dot(x, y, r): c.create_oval((x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S, fill="black", outline="black")
        def ln(*p): c.create_line(*[v * S for v in p], fill=W, width=2)
        if expr == "happy":
            ln(20, 37, 37, 19, 55, 37); ln(73, 37, 91, 19, 108, 37)
            ln(50, 52, 59, 59, 69, 59, 78, 52)
        elif expr == "sad":
            rect(19, 22, 36, 23); rect(73, 22, 36, 23); dot(37, 34, 5); dot(91, 34, 5)
            ln(19, 12, 53, 22); ln(75, 22, 109, 12); ln(50, 57, 64, 49, 78, 57)
        elif expr == "angry":
            rect(19, 23, 36, 25); rect(73, 23, 36, 25); dot(37, 34, 5); dot(91, 34, 5)
            ln(18, 12, 55, 26); ln(73, 26, 110, 12); ln(52, 53, 76, 53)
        elif expr == "curious":
            rect(19, 11, 36, 36); rect(73, 11, 36, 36); dot(37, 29, 7); dot(91, 29, 7)
            c.create_oval(59 * S, 49 * S, 69 * S, 59 * S, outline=W, width=2)
        elif expr == "sleepy":
            ln(19, 35, 55, 35); ln(73, 35, 109, 35); ln(57, 54, 71, 54)
        elif expr == "think":
            rect(19, 20, 36, 32); rect(73, 20, 36, 32); dot(43, 26, 6); dot(97, 26, 6)
            c.create_oval(61 * S, 51 * S, 67 * S, 57 * S, outline=W, width=2)
        else:
            rect(19, 18, 35, 32); rect(73, 18, 35, 32); dot(36, 34, 6); dot(90, 34, 6); ln(54, 54, 74, 54)
