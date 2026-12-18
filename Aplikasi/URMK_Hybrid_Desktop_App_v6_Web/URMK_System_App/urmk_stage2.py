#!/usr/bin/env python3
"""
URMK Tahap 2 - autentikasi challenge-response otomatis + sesi di RAM + gerbang robot

Perintah:
  selftest   uji kunci utama dan cadangan (tanda tangan, uji silang, uji ubah-data)
  auth       autentikasi Owner: robot membuat challenge, USB menandatangani, robot memverifikasi,
             lalu sesi dibuka di RAM (tmpfs)
  status     lihat status sesi
  logout     akhiri sesi
  robot      demo layanan robot: terkunci sampai sesi valid
  revoke     cabut (blokir) sebuah public key / lihat daftar pencabutan

Contoh (WSL, flashdisk H: sudah di-mount di /mnt/h):
  python3 urmk_stage2.py selftest --usb /mnt/h
  python3 urmk_stage2.py auth --usb /mnt/h --key utama
  python3 urmk_stage2.py robot --usb /mnt/h

Butuh: pip install cryptography
"""
import argparse
import getpass
import hashlib
import json
import os
import secrets
import string
import sys
import tempfile
import threading
import time
from pathlib import Path

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey
from cryptography.exceptions import InvalidSignature

BASE = Path(__file__).resolve().parent
TRUSTED_DIR = Path(os.environ.get("URMK_TRUSTED_DIR", BASE / "trusted_keys"))   # sama dengan urmk_app.py
ROBOT_DIR = Path(os.environ.get("URMK_ROBOT_DIR", BASE / "robot_data"))          # revoked.txt, audit.log
ROBOT_ID = os.environ.get("URMK_ROBOT_ID", "ROBOT-001")

SESSION_TTL = int(os.environ.get("URMK_SESSION_TTL", 8 * 3600))   # umur sesi (detik)
CHALLENGE_MAX_AGE = 30                                            # challenge hanya berlaku 30 detik
MAX_FAILS, LOCK_SECONDS = 3, 60
# Model B Hybrid: USB proves Owner identity during authentication only.
# Once a local session/robot lease is issued, USB removal does not invalidate it.
REQUIRE_USB = os.environ.get("URMK_REQUIRE_USB", "0") == "1"
MAGIC = b"URMK-AUTH-v1\x00"

KEYS = {
    "utama": ("owner", "owner_primary_private.pem", "owner_primary_public.pem"),
    "cadangan": ("backup", "owner_backup_private.pem", "owner_backup_public.pem"),
}


def session_dir() -> Path:
    env = os.environ.get("URMK_SESSION_DIR")
    if env:
        return Path(env)
    if os.name != "nt" and Path("/dev/shm").is_dir():
        return Path("/dev/shm/urmk")                     # tmpfs = RAM
    return Path(tempfile.gettempdir()) / "urmk"          # Windows: BUKAN RAM (hanya simulasi)


def boot_id() -> str:
    try:
        return Path("/proc/sys/kernel/random/boot_id").read_text().strip()
    except OSError:
        return "n/a"


# ------------------------------------------------------------------ util kunci
def fp_of_public(pub: Ed25519PublicKey) -> str:
    raw = pub.public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    h = hashlib.sha256(raw).hexdigest()[:24]
    return ":".join(h[i:i + 4] for i in range(0, len(h), 4))


def load_public(path: Path) -> Ed25519PublicKey:
    k = serialization.load_pem_public_key(path.read_bytes())
    if not isinstance(k, Ed25519PublicKey):
        raise ValueError("bukan kunci Ed25519")
    return k


def load_revoked() -> set:
    f = ROBOT_DIR / "revoked.txt"
    out = set()
    if f.is_file():
        for line in f.read_text().splitlines():
            line = line.split("#")[0].strip()
            if line:
                out.add(line)
    return out


def load_trusted():
    """Daftar kunci tepercaya robot: [(nama_file, pub, fp)] tanpa yang sudah dicabut."""
    revoked = load_revoked()
    res = []
    if TRUSTED_DIR.is_dir():
        for f in sorted(TRUSTED_DIR.glob("*.pem")):
            try:
                pub = load_public(f)
            except Exception:
                continue
            fp = fp_of_public(pub)
            if fp not in revoked:
                res.append((f.name, pub, fp))
    return res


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


def find_usb_roots():
    roots = []
    if os.name == "nt":
        for L in _nt_drive_letters():
            if Path(f"{L}:/URMK").is_dir():
                roots.append(Path(f"{L}:/URMK"))
    else:
        for base in (Path("/mnt"), Path("/media"), Path("/run/media"), Path("/Volumes")):
            if not base.is_dir():
                continue
            try:
                for c in base.iterdir():
                    if (c / "URMK").is_dir():
                        roots.append(c / "URMK")
                    elif c.is_dir():
                        for s in c.iterdir():
                            if (s / "URMK").is_dir():
                                roots.append(s / "URMK")
            except OSError:
                pass
    return roots


def resolve_usb(arg):
    if arg:
        p = Path(arg)
        if p.name != "URMK" and (p / "URMK").is_dir():
            p = p / "URMK"
        if not p.is_dir():
            raise SystemExit(f"Folder URMK tidak ditemukan di {arg}")
        return p
    roots = find_usb_roots()
    if not roots:
        raise SystemExit("Flashdisk URMK tidak ditemukan. Mount dulu atau pakai --usb PATH.")
    return roots[0]


def ask(prompt: str) -> str:
    return getpass.getpass(prompt)


# ------------------------------------------------------------------ audit
def audit(event: str, **kv):
    try:
        ROBOT_DIR.mkdir(parents=True, exist_ok=True)
        extra = " ".join(f"{k}={v}" for k, v in kv.items())
        with open(ROBOT_DIR / "audit.log", "a", encoding="utf-8") as f:
            f.write(f"{time.strftime('%Y-%m-%d %H:%M:%S')} {event} {extra}\n")
    except OSError:
        pass


# ------------------------------------------------------------------ protokol challenge-response
class Robot:
    """Sisi robot: membuat challenge sekali pakai dan memverifikasi tanda tangan."""

    def __init__(self, robot_id=ROBOT_ID):
        self.robot_id = robot_id
        self.pending = None

    def issue(self) -> bytes:
        ts = int(time.time())
        msg = MAGIC + self.robot_id.encode() + b"\x00" + ts.to_bytes(8, "big") + secrets.token_bytes(32)
        self.pending = (msg, ts)
        return msg

    def verify(self, msg: bytes, sig: bytes, trusted):
        """Return (nama_file, fp) bila valid, selain itu raise ValueError."""
        if self.pending is None:
            raise ValueError("tidak ada challenge yang aktif")
        expected, ts = self.pending
        self.pending = None                              # sekali pakai (anti-replay)
        if msg != expected:
            raise ValueError("challenge tidak cocok")
        if time.time() - ts > CHALLENGE_MAX_AGE:
            raise ValueError("challenge kedaluwarsa")
        for name, pub, fp in trusted:
            try:
                pub.verify(sig, msg)
                return name, fp
            except InvalidSignature:
                continue
        raise ValueError("tanda tangan tidak cocok dengan kunci tepercaya")


def usb_sign(priv_path: Path, passphrase: str, msg: bytes) -> bytes:
    """Sisi USB: hanya menandatangani pesan berawalan URMK-AUTH-v1 (bukan data sembarang)."""
    if not msg.startswith(MAGIC):
        raise ValueError("USB menolak menandatangani data di luar protokol URMK")
    key = serialization.load_pem_private_key(priv_path.read_bytes(), password=passphrase.encode())
    if not isinstance(key, Ed25519PrivateKey):
        raise ValueError("bukan kunci Ed25519")
    return key.sign(msg)


# ------------------------------------------------------------------ lockout (di RAM)
def _lock_file():
    return session_dir() / "lockout.json"


def lock_remaining() -> int:
    try:
        d = json.loads(_lock_file().read_text())
        return max(0, int(d.get("until", 0) - time.time()))
    except (OSError, ValueError):
        return 0


def register_fail():
    sd = session_dir()
    sd.mkdir(parents=True, exist_ok=True)
    try:
        d = json.loads(_lock_file().read_text())
    except (OSError, ValueError):
        d = {"fails": 0, "until": 0}
    d["fails"] = d.get("fails", 0) + 1
    if d["fails"] >= MAX_FAILS:
        d = {"fails": 0, "until": time.time() + LOCK_SECONDS}
    _lock_file().write_text(json.dumps(d))


def clear_fails():
    _lock_file().unlink(missing_ok=True)


# ------------------------------------------------------------------ sesi di RAM
def session_path() -> Path:
    return session_dir() / "session.json"


def open_session(fp: str, key_name: str, usb_root: Path):
    sd = session_dir()
    sd.mkdir(parents=True, exist_ok=True)
    try:
        os.chmod(sd, 0o700)
    except OSError:
        pass
    now = time.time()
    data = {"v": 1, "token": secrets.token_hex(32), "key_fp": fp, "key_file": key_name,
            "boot_id": boot_id(), "created": now, "expires": now + SESSION_TTL,
            "usb_root": str(usb_root), "require_usb": REQUIRE_USB}
    tmp = sd / "session.tmp"
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as f:
        json.dump(data, f)
    os.replace(tmp, session_path())
    return data


def check_session():
    """Dipanggil layanan gerak robot. Return (ok, alasan, data)."""
    try:
        d = json.loads(session_path().read_text())
    except (OSError, ValueError):
        return False, "belum ada sesi", None
    if d.get("boot_id") != boot_id():
        return False, "sesi berasal dari boot sebelumnya", None
    if time.time() >= d.get("expires", 0):
        return False, "sesi kedaluwarsa", None
    if d.get("key_fp") in load_revoked():
        return False, "kunci sudah dicabut", None
    if d.get("require_usb") and not Path(d.get("usb_root", "")).is_dir():
        return False, "flashdisk dicabut (kebijakan legacy REQUIRE_USB aktif)", None
    return True, "ok", d


def close_session(reason="logout"):
    had = session_path().exists()
    session_path().unlink(missing_ok=True)
    if had:
        audit("SESSION_CLOSED", reason=reason)
    return had


# ------------------------------------------------------------------ alur autentikasi
def authenticate(usb_root: Path, role: str, passphrase: str):
    """Return (ok, pesan, data_sesi)."""
    left = lock_remaining()
    if left:
        return False, f"terkunci, coba lagi {left} detik", None
    folder, priv_name, _ = KEYS[role]
    priv = usb_root / folder / priv_name
    if not priv.is_file():
        return False, f"file kunci {role} tidak ada di flashdisk", None
    trusted = load_trusted()
    if not trusted:
        return False, "robot belum punya kunci tepercaya (trusted_keys kosong/semua dicabut)", None
    robot = Robot()
    msg = robot.issue()
    try:
        sig = usb_sign(priv, passphrase, msg)
    except (ValueError, TypeError):
        register_fail()
        audit("AUTH_FAIL", role=role, reason="passphrase/file")
        return False, "passphrase salah atau file kunci rusak", None
    try:
        name, fp = robot.verify(msg, sig, trusted)
    except ValueError as e:
        register_fail()
        audit("AUTH_FAIL", role=role, reason=str(e))
        return False, str(e), None
    clear_fails()
    data = open_session(fp, name, usb_root)
    audit("AUTH_OK", role=role, fp=fp)
    return True, "autentikasi berhasil", data


# ------------------------------------------------------------------ perintah CLI
def cmd_auth(a):
    root = resolve_usb(a.usb)
    role = a.key
    if role is None:
        role = "utama" if (root / "owner" / KEYS["utama"][1]).is_file() else "cadangan"
    print(f"Flashdisk: {root}   Kunci: {role}")
    pw = ask(f"Passphrase kunci {role}: ")
    ok, msg, d = authenticate(root, role, pw)
    pw = None
    if ok:
        print(f"BERHASIL: {msg}")
        print(f"  sidik jari : {d['key_fp']}")
        print(f"  sesi di    : {session_path()}  (berlaku {SESSION_TTL // 60} menit)")
        return 0
    print(f"GAGAL: {msg}")
    return 1


def cmd_status(a):
    ok, why, d = check_session()
    if ok:
        sisa = int(d["expires"] - time.time())
        print(f"SESI AKTIF  kunci={d['key_file']}  sisa={sisa // 60} menit  usb={d['usb_root']}")
        return 0
    print(f"TERKUNCI ({why})")
    return 1


def cmd_logout(a):
    print("Sesi diakhiri." if close_session("logout") else "Tidak ada sesi aktif.")
    return 0


def cmd_revoke(a):
    ROBOT_DIR.mkdir(parents=True, exist_ok=True)
    f = ROBOT_DIR / "revoked.txt"
    if a.list:
        rv = sorted(load_revoked())
        print("\n".join(rv) if rv else "(daftar pencabutan kosong)")
        return 0
    fp = a.fp
    if a.pub:
        fp = fp_of_public(load_public(Path(a.pub)))
    if not fp:
        print("Pakai --fp SIDIK_JARI atau --pub FILE_PUBLIC.pem atau --list")
        return 2
    with open(f, "a", encoding="utf-8") as fh:
        fh.write(f"{fp}   # dicabut {time.strftime('%Y-%m-%d %H:%M')}\n")
    audit("KEY_REVOKED", fp=fp)
    print(f"Dicabut: {fp}")
    return 0


def cmd_selftest(a):
    root = resolve_usb(a.usb)
    print(f"Flashdisk: {root}\n")
    results = []

    def rec(name, status, note=""):
        results.append((name, status, note))

    pubs, privs = {}, {}
    for role, (folder, pr, pb) in KEYS.items():
        privs[role] = root / folder / pr
        try:
            pubs[role] = load_public(root / folder / pb)
        except Exception:
            pubs[role] = None
        ok = privs[role].is_file() and pubs[role] is not None
        rec(f"File kunci {role} lengkap", "LULUS" if ok else "GAGAL")
    if all(p is not None for p in pubs.values()):
        fu, fc = fp_of_public(pubs["utama"]), fp_of_public(pubs["cadangan"])
        rec("Kunci utama berbeda dari cadangan", "LULUS" if fu != fc else "GAGAL",
            "" if fu != fc else "sidik jari sama!")
    sigs = {}
    for role in ("utama", "cadangan"):
        if not privs[role].is_file() or pubs[role] is None:
            continue
        pw = ask(f"Passphrase kunci {role}: ")
        robot = Robot()
        msg = robot.issue()
        try:
            sig = usb_sign(privs[role], pw, msg)
        except (ValueError, TypeError):
            rec(f"Tanda tangan {role}", "GAGAL", "passphrase salah/file rusak")
            continue
        finally:
            pw = None
        sigs[role] = (msg, sig)
        try:
            pubs[role].verify(sig, msg)
            rec(f"Tanda tangan {role} diverifikasi public key-nya", "LULUS")
        except InvalidSignature:
            rec(f"Tanda tangan {role} diverifikasi public key-nya", "GAGAL")
        # uji ubah-data
        bad = bytearray(msg)
        bad[-1] ^= 1
        try:
            pubs[role].verify(sig, bytes(bad))
            rec(f"Challenge diubah ditolak ({role})", "GAGAL")
        except InvalidSignature:
            rec(f"Challenge diubah ditolak ({role})", "LULUS")
    if "cadangan" in sigs and pubs.get("utama") is not None:
        msg, sig = sigs["cadangan"]
        try:
            pubs["utama"].verify(sig, msg)
            rec("Uji silang: tanda tangan cadangan ditolak public utama", "GAGAL", "kunci masih sama?")
        except InvalidSignature:
            rec("Uji silang: tanda tangan cadangan ditolak public utama", "LULUS")
    trusted_fps = {fp for _, _, fp in load_trusted()}
    for role in ("utama", "cadangan"):
        if pubs.get(role) is not None:
            ok = fp_of_public(pubs[role]) in trusted_fps
            rec(f"Public key {role} terdaftar di robot", "LULUS" if ok else "PERINGATAN",
                "" if ok else "daftarkan ke trusted_keys")

    w = max(len(r[0]) for r in results)
    for n, s, note in results:
        print(f"  [{s:^10}] {n:<{w}} {note}")
    fails = sum(1 for r in results if r[1] == "GAGAL")
    print("\nHASIL:", "SEMUA UJI LULUS" if fails == 0 else f"{fails} UJI GAGAL")
    audit("SELFTEST", fails=fails)
    return 0 if fails == 0 else 1


def cmd_robot(a):
    """Demo layanan robot: gerak hanya diterima jika sesi valid."""
    state = {"locked": None, "run": True}

    def watcher():
        last = None
        while state["run"]:
            ok, why, _ = check_session()
            cur = "AKTIF" if ok else "TERKUNCI"
            if cur != last:
                print(f"\n[ROBOT] status -> {cur}" + ("" if ok else f" ({why})"))
                if not ok and last == "AKTIF":
                    audit("ROBOT_LOCKED", reason=why)
                last = cur
            time.sleep(1)

    t = threading.Thread(target=watcher, daemon=True)
    t.start()
    print("Layanan robot simulasi. Perintah: maju mundur kiri kanan stop status quit")
    print("Autentikasi di terminal lain:  python3 urmk_stage2.py auth\n")
    while True:
        try:
            cmd = input("robot> ").strip().lower()
        except (EOFError, KeyboardInterrupt):
            break
        if cmd in ("quit", "exit"):
            break
        if cmd in ("maju", "mundur", "kiri", "kanan", "stop"):
            ok, why, _ = check_session()
            print(f"[ROBOT] {cmd.upper()} dijalankan" if ok else f"[ROBOT] DITOLAK: terkunci ({why})")
        elif cmd == "status":
            cmd_status(a)
        elif cmd:
            print("perintah tidak dikenal")
    state["run"] = False
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description="URMK Tahap 2")
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name, fn in (("selftest", cmd_selftest), ("auth", cmd_auth), ("status", cmd_status),
                     ("logout", cmd_logout), ("robot", cmd_robot), ("revoke", cmd_revoke)):
        p = sub.add_parser(name)
        p.set_defaults(fn=fn)
        if name in ("selftest", "auth", "robot"):
            p.add_argument("--usb", help="path flashdisk atau folder URMK, mis. /mnt/h")
        if name == "auth":
            p.add_argument("--key", choices=["utama", "cadangan"])
        if name == "revoke":
            p.add_argument("--fp")
            p.add_argument("--pub")
            p.add_argument("--list", action="store_true")
    a = ap.parse_args(argv)
    return a.fn(a)


if __name__ == "__main__":
    sys.exit(main())
