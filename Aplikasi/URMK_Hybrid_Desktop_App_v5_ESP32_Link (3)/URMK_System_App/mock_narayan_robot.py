"""
Robot Narayan TIRUAN untuk menguji aplikasi URMK tanpa hardware.
Meniru protokol firmware v3.3 lewat WiFi (TCP 7788 + UDP 7789) di komputer ini.

Jalankan:   python3 mock_narayan_robot.py
Lalu di aplikasi URMK: tab "Robot ESP32" -> WiFi -> 127.0.0.1 -> Baca Robot.
Link Key dicetak saat start (untuk uji Pairing/Verifikasi).
"""
import hashlib, hmac, json, secrets, socket, sys, threading, time

TCP_PORT, UDP_PORT = 7788, 7789
EXPR = {"normal", "happy", "sad", "angry", "curious", "sleepy", "think"}


class MockRobot:
    def __init__(self, robot_id="NR-A1B2C3D4E5F6", name="NARAYAN", link_key=None, tcp_port=TCP_PORT, udp_port=UDP_PORT, host="0.0.0.0"):
        self.robot_id, self.name = robot_id, name
        self.link_key = link_key or secrets.token_hex(16)
        self.expression = "normal"
        self.channel = "wifi"   # 'usb' mengizinkan pairkey/setkey seperti firmware asli
        self.t0 = time.time()
        self.tcp_port, self.udp_port, self.host = tcp_port, udp_port, host
        self._stop = threading.Event()
        self.tcp = self.udp = None

    def info(self):
        return {"ok": True, "proto": 1, "device": "narayan-esp32", "robot_id": self.robot_id, "name": self.name,
                "fw": "CORE v3.3", "profile": "standard", "auto_idle": True, "expression": self.expression,
                "uptime_s": int(time.time() - self.t0), "heap": 180000, "channel": "wifi",
                "wifi": {"enabled": True, "configured": True, "connected": True, "ip": "127.0.0.1", "rssi": -52, "tcp_port": self.tcp_port},
                "bt": {"enabled": True, "name": "NARAYAN-" + self.robot_id[-4:]}}

    def handle(self, line):
        c = line.strip(); lc = c.lower()
        if lc in ("urmk.hello", "urmk.info"):
            return "@URMK " + json.dumps(self.info())
        if lc.startswith("urmk.auth "):
            nonce = c[10:].strip().lower()
            if not (16 <= len(nonce) <= 64) or any(ch not in "0123456789abcdef" for ch in nonce):
                return '@URMK {"ok":false,"err":"bad_nonce"}'
            msg = ("URMK1|%s|%s" % (self.robot_id, nonce)).encode()
            proof = hmac.new(bytes.fromhex(self.link_key), msg, hashlib.sha256).hexdigest()
            return "@URMK " + json.dumps({"ok": True, "robot_id": self.robot_id, "nonce": nonce, "proof": proof})
        if lc.startswith("urmk."):
            return '@URMK {"ok":false,"err":"unknown_cmd"}'
        if lc in EXPR:
            self.expression = lc
            return "EXPRESSION: " + lc
        if lc.startswith(("setname ", "setprofile ", "setwifi ", "pairkey", "setkey ", "resetkey", "clearwifi", "setidle ")) and self.channel != "usb":
            return "DENIED: USB ONLY"
        if lc == "pairkey":
            return "ROBOT ID : %s\nLINK KEY : %s" % (self.robot_id, self.link_key)
        if lc.startswith("setkey "):
            pw = c[7:]
            if not (8 <= len(pw) <= 48):
                return "INVALID PASSPHRASE. USE 8-48 PRINTABLE CHARACTERS."
            self.link_key = hashlib.pbkdf2_hmac("sha256", pw.encode(), ("URMK-LINK1|" + self.robot_id).encode(), 10000, 16).hex()
            return "MENURUNKAN KEY...\nLINK KEY SET FROM PASSPHRASE"
        return "UNKNOWN COMMAND"

    def start(self):
        self.tcp = socket.socket(); self.tcp.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.tcp.bind((self.host, self.tcp_port)); self.tcp.listen(2); self.tcp.settimeout(0.3)
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.udp.bind((self.host, self.udp_port)); self.udp.settimeout(0.3)
        threading.Thread(target=self._tcp_loop, daemon=True).start()
        threading.Thread(target=self._udp_loop, daemon=True).start()
        return self

    def stop(self):
        self._stop.set()
        for s in (self.tcp, self.udp):
            try: s.close()
            except Exception: pass

    def _udp_loop(self):
        while not self._stop.is_set():
            try: data, addr = self.udp.recvfrom(64)
            except socket.timeout: continue
            except OSError: break
            if data.startswith(b"URMK?"):
                self.udp.sendto(("@URMK " + json.dumps(self.info())).encode(), addr)

    def _tcp_loop(self):
        while not self._stop.is_set():
            try: conn, _ = self.tcp.accept()
            except socket.timeout: continue
            except OSError: break
            threading.Thread(target=self._client, args=(conn,), daemon=True).start()

    def _client(self, conn):
        conn.settimeout(0.3); buf = b""
        while not self._stop.is_set():
            try: d = conn.recv(256)
            except socket.timeout: continue
            except OSError: break
            if not d: break
            buf += d
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                if line.strip():
                    conn.sendall((self.handle(line.decode(errors="ignore")) + "\n").encode())
        conn.close()


if __name__ == "__main__":
    r = MockRobot().start()
    print("Robot tiruan aktif | ID:", r.robot_id)
    print("LINK KEY (untuk Pairing di aplikasi):", r.link_key)
    print("TCP %d / UDP %d  — Ctrl+C untuk berhenti" % (TCP_PORT, UDP_PORT))
    try:
        while True: time.sleep(1)
    except KeyboardInterrupt:
        r.stop()
