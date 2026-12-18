"""
URMK Robot Link — komunikasi aplikasi URMK dengan robot ESP32 (Narayan Core v3.3+).

Tiga jalur, satu protokol baris teks:
  - USB Serial        : kabel USB (115200 baud)
  - Bluetooth Classic : muncul sebagai port COM/tty setelah pairing -> dipakai sebagai serial
  - WiFi              : TCP port 7788, penemuan lewat UDP broadcast port 7789

Protokol:  perintah  "urmk.hello" | "urmk.info" | "urmk.auth <nonce_hex>"
           balasan   "@URMK {json}"   (baris lain dari robot diabaikan)

Bukti identitas: HMAC-SHA256(link_key, "URMK1|<robot_id>|<nonce_hex>") dengan nonce acak
baru setiap verifikasi, sehingga balasan lama tidak dapat dipakai ulang.

Modul ini tidak bergantung pada Tkinter agar dapat diuji tanpa GUI.
pyserial hanya dibutuhkan untuk jalur USB/Bluetooth dan diimpor saat dipakai.
"""
import hashlib
import hmac
import json
import os
import re
import secrets
import socket
import time
from pathlib import Path

PREFIX = "@URMK "
TCP_PORT = 7788
UDP_PORT = 7789
BAUD = 115200
PROTO = 1


class RobotLinkError(Exception):
    pass


# ---------------------------------------------------------------- kripto

def make_nonce():
    return secrets.token_hex(16)


def normalize_key(link_key_hex):
    k = (link_key_hex or "").strip().lower().replace(" ", "")
    if len(k) != 32:
        raise RobotLinkError("Link Key harus 32 karakter heksadesimal (16 byte).")
    try:
        bytes.fromhex(k)
    except ValueError:
        raise RobotLinkError("Link Key mengandung karakter non-heksadesimal.")
    return k


MIN_PASSPHRASE, MAX_PASSPHRASE = 8, 48
KDF_ITERATIONS = 10000


def check_passphrase(pw):
    if not (MIN_PASSPHRASE <= len(pw) <= MAX_PASSPHRASE):
        raise RobotLinkError("Password harus %d-%d karakter." % (MIN_PASSPHRASE, MAX_PASSPHRASE))
    if any(ord(c) < 32 or ord(c) > 126 for c in pw):
        raise RobotLinkError("Password hanya boleh karakter ASCII biasa (huruf, angka, simbol; tanpa huruf beraksen/emoji).")


def derive_key(passphrase, robot_id):
    """Link Key (hex 32) dari password: PBKDF2-HMAC-SHA256(pw, 'URMK-LINK1|<robot_id>', 10000, 16 byte).
    Rumus sama persis dengan perintah setkey di firmware."""
    check_passphrase(passphrase)
    return hashlib.pbkdf2_hmac("sha256", passphrase.encode("ascii"),
                               ("URMK-LINK1|" + robot_id).encode("ascii"), KDF_ITERATIONS, 16).hex()


def expected_proof(link_key_hex, robot_id, nonce_hex):
    key = bytes.fromhex(normalize_key(link_key_hex))
    msg = ("URMK1|%s|%s" % (robot_id, nonce_hex)).encode("ascii")
    return hmac.new(key, msg, hashlib.sha256).hexdigest()


def verify_proof(link_key_hex, robot_id, nonce_hex, proof_hex):
    try:
        exp = expected_proof(link_key_hex, robot_id, nonce_hex)
    except RobotLinkError:
        return False
    return hmac.compare_digest(exp, (proof_hex or "").strip().lower())


def link_key_fingerprint(link_key_hex):
    h = hashlib.sha256(bytes.fromhex(normalize_key(link_key_hex))).hexdigest()[:12]
    return ":".join(h[i:i + 4] for i in range(0, 12, 4))


def parse_urmk_line(line):
    """Kembalikan dict jika baris adalah balasan @URMK yang valid, selain itu None."""
    if not line or not line.startswith(PREFIX):
        return None
    try:
        d = json.loads(line[len(PREFIX):])
    except ValueError:
        return None
    return d if isinstance(d, dict) else None


# ---------------------------------------------------------------- transport

class _LineTransport:
    """Dasar: kumpulkan byte -> baris. Subclass mengisi _recv() dan write_line()."""

    def __init__(self):
        self._buf = b""

    def _recv(self, wait):  # -> bytes (boleh kosong)
        raise NotImplementedError

    def write_line(self, text):
        raise NotImplementedError

    def close(self):
        pass

    def _pop_line(self):
        while True:
            idx = [i for i in (self._buf.find(b"\n"), self._buf.find(b"\r")) if i >= 0]
            if not idx:
                return None
            i = min(idx)
            line, self._buf = self._buf[:i], self._buf[i + 1:]
            text = line.decode("utf-8", errors="ignore").strip()
            if text:
                return text

    def read_line(self, timeout):
        deadline = time.monotonic() + timeout
        while True:
            text = self._pop_line()
            if text is not None:
                return text
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                return None
            self._buf += self._recv(min(remaining, 0.25))


class TcpTransport(_LineTransport):
    def __init__(self, host, port=TCP_PORT, connect_timeout=4.0):
        super().__init__()
        try:
            self.sock = socket.create_connection((host, port), timeout=connect_timeout)
        except OSError as e:
            raise RobotLinkError("Tidak bisa terhubung ke %s:%s (%s)" % (host, port, e))

    def _recv(self, wait):
        self.sock.settimeout(wait)
        try:
            data = self.sock.recv(1024)
        except socket.timeout:
            return b""
        except OSError as e:
            raise RobotLinkError("Koneksi WiFi terputus: %s" % e)
        if not data:
            raise RobotLinkError("Robot menutup koneksi WiFi.")
        return data

    def write_line(self, text):
        try:
            self.sock.sendall((text + "\n").encode("utf-8"))
        except OSError as e:
            raise RobotLinkError("Gagal mengirim lewat WiFi: %s" % e)

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass


def _import_serial():
    try:
        import serial  # pyserial
        return serial
    except ImportError:
        raise RobotLinkError("Modul pyserial belum terpasang. Jalankan: py -3 -m pip install pyserial")


class SerialTransport(_LineTransport):
    def __init__(self, port, baud=BAUD):
        super().__init__()
        serial = _import_serial()
        try:
            ser = serial.Serial()
            ser.port = port
            ser.baudrate = baud
            ser.timeout = 0.2
            ser.write_timeout = 2
            # Cegah DTR/RTS mereset ESP32 setiap port dibuka (tidak semua board menurut).
            ser.dtr = False
            ser.rts = False
            ser.open()
        except Exception as e:
            raise RobotLinkError("Tidak bisa membuka %s (%s). Tutup Serial Monitor/program lain yang memakai port ini." % (port, e))
        self.ser = ser

    def _recv(self, wait):
        self.ser.timeout = wait
        try:
            n = self.ser.in_waiting
            return self.ser.read(n if n else 1)
        except Exception as e:
            raise RobotLinkError("Port serial terputus: %s" % e)

    def write_line(self, text):
        try:
            self.ser.write((text + "\n").encode("utf-8"))
            self.ser.flush()
        except Exception as e:
            raise RobotLinkError("Gagal menulis ke port serial: %s" % e)

    def close(self):
        try:
            self.ser.close()
        except Exception:
            pass


# ---------------------------------------------------------------- penemuan

def list_serial_ports():
    """[(device, deskripsi, is_bluetooth)] — membutuhkan pyserial."""
    _import_serial()
    from serial.tools import list_ports
    result = []
    for p in sorted(list_ports.comports(), key=lambda x: x.device):
        desc = p.description or ""
        is_bt = "bluetooth" in desc.lower() or "bluetooth" in (p.hwid or "").lower()
        result.append((p.device, desc, is_bt))
    return result


def discover_wifi(timeout=2.0, port=UDP_PORT, targets=("255.255.255.255",)):
    """Kirim UDP 'URMK?' dan kumpulkan balasan. Mengembalikan list dict info + 'ip'."""
    found = {}
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        sock.settimeout(0.3)
        for t in targets:
            try:
                sock.sendto(b"URMK?", (t, port))
            except OSError:
                pass
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                data, addr = sock.recvfrom(2048)
            except socket.timeout:
                continue
            except OSError:
                break
            d = parse_urmk_line(data.decode("utf-8", errors="ignore").strip())
            if d and d.get("ok") and d.get("robot_id"):
                d["ip"] = addr[0]
                found[d["robot_id"]] = d
    finally:
        sock.close()
    return list(found.values())


# ---------------------------------------------------------------- sesi robot

class RobotLink:
    def __init__(self, transport):
        self.t = transport

    def close(self):
        self.t.close()

    def request(self, cmd, timeout=8.0, resend=1.5, match_nonce=None):
        """Kirim perintah, tunggu balasan @URMK. Kirim ulang berkala (robot mungkin baru reset)."""
        deadline = time.monotonic() + timeout
        next_send = 0.0
        while time.monotonic() < deadline:
            now = time.monotonic()
            if now >= next_send:
                self.t.write_line(cmd)
                next_send = now + resend
            line = self.t.read_line(min(0.5, max(0.05, deadline - time.monotonic())))
            d = parse_urmk_line(line)
            if d is None:
                continue
            if match_nonce is not None and d.get("nonce") != match_nonce and d.get("ok"):
                continue  # balasan lama/lain
            return d
        raise RobotLinkError("Robot tidak membalas (timeout). Pastikan firmware v3.3 dan jalur benar.")

    def info(self, timeout=8.0):
        d = self.request("urmk.info", timeout)
        if not d.get("ok"):
            raise RobotLinkError("Robot menolak: %s" % d.get("err", "?"))
        if d.get("proto") != PROTO or not str(d.get("robot_id", "")).startswith("NR-"):
            raise RobotLinkError("Perangkat tidak dikenali sebagai robot Narayan (proto/robot_id).")
        return d

    def prove(self, link_key_hex, expected_robot_id, timeout=6.0):
        """Tantang robot dengan nonce acak. Return True jika HMAC cocok."""
        nonce = make_nonce()
        d = self.request("urmk.auth " + nonce, timeout, match_nonce=nonce)
        if not d.get("ok"):
            raise RobotLinkError("Robot menolak verifikasi: %s" % d.get("err", "?"))
        if d.get("robot_id") != expected_robot_id or d.get("nonce") != nonce:
            return False
        return verify_proof(link_key_hex, expected_robot_id, nonce, d.get("proof"))

    def send_plain(self, cmd, wait=1.0):
        """Kirim perintah teks biasa (mis. 'happy') dan kembalikan baris balasan."""
        self.t.write_line(cmd)
        lines = []
        deadline = time.monotonic() + wait
        while time.monotonic() < deadline:
            line = self.t.read_line(max(0.05, deadline - time.monotonic()))
            if line is None:
                break
            lines.append(line)
            if line.startswith(("EXPRESSION:", "DENIED", "UNKNOWN", "INVALID")):
                break
        return lines


def open_link(kind, target):
    """kind: 'usb' | 'bt' | 'wifi'. target: nama port, atau 'ip' / 'ip:port'."""
    if not target:
        raise RobotLinkError("Isi port/alamat IP terlebih dahulu.")
    if kind in ("usb", "bt"):
        return RobotLink(SerialTransport(target))
    if kind == "wifi":
        host, port = target, TCP_PORT
        if ":" in target:
            host, _, p = target.rpartition(":")
            try:
                port = int(p)
            except ValueError:
                raise RobotLinkError("Port tidak valid.")
        return RobotLink(TcpTransport(host, port))
    raise RobotLinkError("Jenis koneksi tidak dikenal: %s" % kind)


def read_robot(kind, target, timeout=8.0):
    link = open_link(kind, target)
    try:
        return link.info(timeout)
    finally:
        link.close()


def verify_robot(kind, target, link_key_hex, timeout=8.0):
    """Return (info, verified: bool)."""
    link = open_link(kind, target)
    try:
        info = link.info(timeout)
        return info, link.prove(link_key_hex, info["robot_id"])
    finally:
        link.close()


def fetch_link_key_usb(port, timeout=8.0):
    """Ambil robot_id + Link Key langsung dari robot lewat USB (perintah pairkey, hanya USB)."""
    link = RobotLink(SerialTransport(port))
    try:
        info = link.info(timeout)
        link.t.write_line("pairkey")
        deadline = time.monotonic() + 3.0
        while time.monotonic() < deadline:
            line = link.t.read_line(0.4)
            if not line:
                continue
            if line.startswith("DENIED"):
                raise RobotLinkError("Robot menolak: perintah ini hanya lewat kabel USB.")
            m = re.search(r"LINK KEY\s*:\s*([0-9a-fA-F]{32})\b", line)
            if m:
                return info, m.group(1).lower()
        raise RobotLinkError("Robot tidak mengirim Link Key. Pastikan firmware v3.3 dengan perintah pairkey.")
    finally:
        link.close()


def set_passphrase_usb(port, passphrase, timeout=8.0):
    """Setel password baru di robot (perintah setkey, hanya USB), lalu uji hasilnya.
    Return (info, key_hex, verified)."""
    check_passphrase(passphrase)
    link = RobotLink(SerialTransport(port))
    try:
        info = link.info(timeout)
        key = derive_key(passphrase, info["robot_id"])
        link.t.write_line("setkey " + passphrase)
        deadline = time.monotonic() + 8.0
        done = False
        while time.monotonic() < deadline:
            line = link.t.read_line(0.5)
            if not line:
                continue
            if "LINK KEY SET" in line:
                done = True
                break
            if line.startswith(("INVALID", "DENIED")):
                raise RobotLinkError("Robot menolak password: " + line)
        if not done:
            raise RobotLinkError("Robot tidak mengonfirmasi setkey (timeout).")
        return info, key, link.prove(key, info["robot_id"])
    finally:
        link.close()


def send_expression(kind, target, name):
    link = open_link(kind, target)
    try:
        link.info(8.0)  # pastikan robot siap (menunggu reset bila perlu)
        return link.send_plain(name)
    finally:
        link.close()


# ---------------------------------------------------------------- penyimpanan pairing

class LinkStore:
    """Menyimpan Link Key per robot. File rahasia: izin 600 (di Windows hanya best-effort)."""

    def __init__(self, path):
        self.path = Path(path)
        self.data = {}
        try:
            d = json.loads(self.path.read_text(encoding="utf-8"))
            if isinstance(d, dict):
                self.data = d
        except Exception:
            pass

    def _save(self):
        tmp = self.path.with_suffix(".tmp")
        tmp.write_text(json.dumps(self.data, indent=2), encoding="utf-8")
        try:
            os.chmod(tmp, 0o600)
        except OSError:
            pass
        os.replace(tmp, self.path)

    def get(self, robot_id):
        return self.data.get(robot_id)

    def put(self, robot_id, link_key_hex, kind=None, target=None):
        entry = {"link_key": normalize_key(link_key_hex), "paired_at": int(time.time())}
        if kind:
            entry["kind"] = kind
        if target:
            entry["target"] = target
        self.data[robot_id] = entry
        self._save()

    def remove(self, robot_id):
        if self.data.pop(robot_id, None) is not None:
            self._save()
