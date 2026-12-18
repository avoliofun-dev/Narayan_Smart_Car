"""Uji urmk_robot_link terhadap robot tiruan (tanpa hardware, tanpa GUI). Jalankan: python3 test_robot_link.py"""
import os, sys, tempfile, threading, time, types
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import urmk_robot_link as L
from mock_narayan_robot import MockRobot

ok = 0
def check(name, cond):
    global ok
    print(("PASS " if cond else "FAIL ") + name)
    if not cond: sys.exit(1)
    ok += 1

# --- kripto
key = "00112233445566778899aabbccddeeff"
p = L.expected_proof(key, "NR-X", "ab" * 8)
check("verify_proof benar", L.verify_proof(key, "NR-X", "ab" * 8, p))
check("verify_proof salah nonce", not L.verify_proof(key, "NR-X", "cd" * 8, p))
check("verify_proof salah robot", not L.verify_proof(key, "NR-Y", "ab" * 8, p))
check("verify_proof salah key", not L.verify_proof("ff" * 16, "NR-X", "ab" * 8, p))
for bad in ("", "zz" * 16, "00" * 15):
    try: L.normalize_key(bad); check("normalize_key tolak " + repr(bad), False)
    except L.RobotLinkError: check("normalize_key tolak " + repr(bad), True)

# --- WiFi
r = MockRobot(tcp_port=17788, udp_port=17789, host="127.0.0.1").start()
time.sleep(0.2)
try:
    info = L.read_robot("wifi", "127.0.0.1:17788")
    check("info via TCP", info["robot_id"] == r.robot_id and info["fw"] == "CORE v3.3")
    i2, v = L.verify_robot("wifi", "127.0.0.1:17788", r.link_key)
    check("verifikasi key benar", v is True)
    i2, v = L.verify_robot("wifi", "127.0.0.1:17788", "11" * 16)
    check("verifikasi key salah ditolak", v is False)
    found = L.discover_wifi(timeout=1.0, port=17789, targets=("127.0.0.1",))
    check("discovery UDP", len(found) == 1 and found[0]["ip"] == "127.0.0.1")
    lines = L.send_expression("wifi", "127.0.0.1:17788", "happy")
    check("ekspresi via WiFi", any("EXPRESSION: happy" in x for x in lines) and r.expression == "happy")
    link = L.open_link("wifi", "127.0.0.1:17788")
    check("setname via WiFi ditolak", link.send_plain("setname HACK")[0].startswith("DENIED"))
    check("pairkey via WiFi ditolak", link.send_plain("pairkey")[0].startswith("DENIED"))
    link.close()
    try: L.read_robot("wifi", "127.0.0.1:1", 1); check("koneksi gagal -> error", False)
    except L.RobotLinkError: check("koneksi gagal -> error", True)
finally:
    r.stop()

# --- Serial (pyserial dipalsukan: robot baru reset -> noise boot dulu, baru siap)
class FakeSerial:
    robot = None
    def __init__(self): self.rx = b""; self.buf = b""; self.t0 = None; self.lock = threading.Lock(); self.in_waiting_v = 0; self.timeout = 0.2
    def open(self):
        self.t0 = time.time(); self.rx = b"ets Jun  8 2016\r\nNARAYAN AI ROBOT CORE v3.3\r\nSYSTEM READY\r\n"
    @property
    def in_waiting(self): return len(self.rx)
    def read(self, n):
        end = time.time() + self.timeout
        while not self.rx and time.time() < end: time.sleep(0.01)
        d, self.rx = self.rx[:n], self.rx[n:]; return d
    def write(self, data):
        if time.time() - self.t0 < 1.2: return  # masih boot: perintah hilang
        for ln in data.decode().splitlines():
            self.rx += (FakeSerial.robot.handle(ln) + "\r\n").encode()
    def flush(self): pass
    def close(self): pass
fake = types.ModuleType("serial"); fake.Serial = FakeSerial
sys.modules["serial"] = fake
r2 = MockRobot(host="127.0.0.1"); r2.channel = "usb"; FakeSerial.robot = r2
t0 = time.time()
info = L.read_robot("usb", "COM_FAKE", timeout=6)
check("serial: kirim ulang sampai robot selesai boot", info["robot_id"] == r2.robot_id and time.time() - t0 >= 1.2)
i, v = L.verify_robot("bt", "COM_FAKE", r2.link_key, timeout=6)
check("serial/bt: verifikasi HMAC", v)

info, k = L.fetch_link_key_usb("COM_FAKE")
check("pairkey otomatis via USB", k == r2.link_key and info["robot_id"] == r2.robot_id)
info, k, ok2 = L.set_passphrase_usb("COM_FAKE", "rahasia-ku-123")
check("setkey password via USB + uji", ok2 and k == L.derive_key("rahasia-ku-123", r2.robot_id) and r2.link_key == k)
check("password lama tidak lagi valid", not L.verify_robot("usb", "COM_FAKE", L.derive_key("salah-password", r2.robot_id))[1])
for bad in ("pendek", "x" * 49, "passwörd-ä-123"):
    try: L.derive_key(bad, "NR-X"); check("tolak password " + bad[:8], False)
    except L.RobotLinkError: check("tolak password " + bad[:8], True)
import hashlib
check("derive_key == PBKDF2 referensi", L.derive_key("rahasia123", "NR-A1B2C3D4E5F6") == hashlib.pbkdf2_hmac("sha256", b"rahasia123", b"URMK-LINK1|NR-A1B2C3D4E5F6", 10000, 16).hex())

# --- LinkStore
d = tempfile.mkdtemp(); s = L.LinkStore(os.path.join(d, "links.json"))
s.put("NR-X", key, "wifi", "1.2.3.4")
check("LinkStore simpan/muat", L.LinkStore(os.path.join(d, "links.json")).get("NR-X")["link_key"] == key)
if os.name == "posix": check("LinkStore izin 600", oct(os.stat(os.path.join(d, "links.json")).st_mode & 0o777) == "0o600")
print("\nSEMUA %d UJI LULUS" % ok)
