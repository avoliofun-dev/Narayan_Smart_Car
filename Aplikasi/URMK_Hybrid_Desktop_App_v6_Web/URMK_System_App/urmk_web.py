#!/usr/bin/env python3
"""
URMK Web Dashboard — antarmuka modern untuk URMK Hybrid (berjalan lokal di komputer ini).

Menjalankan server HTTP HANYA di 127.0.0.1 dan membuka jendela aplikasi (Edge/Chrome mode --app,
atau browser bawaan). Semua logika keamanan tetap memakai modul yang sama dengan aplikasi Tkinter:
urmk_stage2 (autentikasi/sesi), urmk_fleet_core (fleet), urmk_robot_link (robot ESP32).

Perlindungan server lokal: token acak per peluncuran pada setiap permintaan API, pemeriksaan header Host
(anti DNS-rebinding), batas ukuran body. Ini simulator; bukan safety controller.
"""
import hmac
import json
import os
import secrets
import shutil
import subprocess
import sys
import threading
import time
import traceback
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import urmk_stage2 as sec
import urmk_robot_link as link
from urmk_fleet_core import FleetCore, FleetError

BASE = Path(__file__).resolve().parent
WEB = BASE / "web"
HOST = "127.0.0.1"
PORT = int(os.environ.get("URMK_WEB_PORT", "8765"))
TOKEN = secrets.token_urlsafe(24)
MAX_BODY = 64 * 1024

fleet = FleetCore(sec, BASE)
store = link.LinkStore(BASE / "fleet_data" / "robot_links.json")
robot_lock = threading.Lock()
SERVER = None


class ApiError(Exception):
    pass


# ====================================================================== util

def _need(body, *keys):
    for k in keys:
        if body.get(k) in (None, ""):
            raise ApiError("Field wajib kosong: %s" % k)
    return [body[k] for k in keys]


def _kind_target(body):
    kind = body.get("kind")
    target = (body.get("target") or "").strip()
    if kind not in ("usb", "bt", "wifi"):
        raise ApiError("Jenis koneksi tidak valid.")
    if not target:
        raise ApiError("Isi port/alamat IP robot terlebih dahulu.")
    return kind, target


class robot_busy:
    """Satu operasi robot pada satu waktu (port serial tidak boleh dibuka ganda)."""

    def __enter__(self):
        if not robot_lock.acquire(blocking=False):
            raise ApiError("Operasi robot lain masih berjalan. Tunggu sebentar.")

    def __exit__(self, *a):
        robot_lock.release()


def _public_info(info):
    keep = ("robot_id", "name", "fw", "profile", "auto_idle", "expression", "uptime_s", "heap", "wifi", "bt", "proto")
    return {k: info.get(k) for k in keep}


def _read_verify(kind, target):
    """Satu koneksi: baca info; bila sudah dipairing, verifikasi identitas dengan HMAC."""
    lk = link.open_link(kind, target)
    try:
        info = lk.info(8.0)
        entry = store.get(info["robot_id"])
        verified = None
        if entry:
            verified = lk.prove(entry["link_key"], info["robot_id"])
        return info, entry, verified
    finally:
        lk.close()


# ====================================================================== API: state & keamanan

def api_state(_):
    ok, why, d = sec.check_session()
    roots = []
    for r in sec.find_usb_roots():
        roots.append({"path": str(r), "owner": (r / "owner" / sec.KEYS["utama"][1]).is_file(),
                      "backup": (r / "backup" / sec.KEYS["cadangan"][1]).is_file(),
                      "fleet": (r / "fleet" / "fleet_operation_key.json").is_file()})
    fv = fleet.view()
    try:
        import serial  # noqa: F401
        has_serial = True
    except ImportError:
        has_serial = False
    return {
        "session": {"ok": ok, "why": why,
                    "key_fp": (d or {}).get("key_fp"), "key_file": (d or {}).get("key_file"),
                    "expires": (d or {}).get("expires"), "created": (d or {}).get("created")},
        "robot_id": sec.ROBOT_ID, "usb_roots": roots, "trusted": len(sec.load_trusted()), "revoked": len(sec.load_revoked()),
        "lock_remaining": sec.lock_remaining(), "fleet_key": fv["fleet_key"],
        "robots": len(fv["robots"]), "authorized": fv["authorized"], "has_pyserial": has_serial,
        "version": "v6 web", "server_time": int(time.time()),
    }


def api_login(b):
    usb, role, pw = _need(b, "usb", "role", "passphrase")
    if role not in sec.KEYS:
        raise ApiError("Peran kunci tidak dikenal.")
    root = Path(usb)
    if root.name != "URMK" and (root / "URMK").is_dir():
        root = root / "URMK"
    if not root.is_dir():
        raise ApiError("Folder URMK tidak ditemukan.")
    ok, msg, _d = sec.authenticate(root, role, pw)
    if not ok:
        raise ApiError(msg[:1].upper() + msg[1:])
    return {"message": msg}


def api_logout(_):
    sec.close_session("logout")
    return {}


def api_audit(_):
    f = sec.ROBOT_DIR / "audit.log"
    lines = f.read_text(errors="replace").splitlines()[-150:] if f.exists() else []
    return {"lines": lines}


def api_security(_):
    keys = []
    revoked = sec.load_revoked()
    if sec.TRUSTED_DIR.exists():
        for f in sorted(sec.TRUSTED_DIR.glob("*.pem")):
            try:
                fp = sec.fp_of_public(sec.load_public(f))
                keys.append({"file": f.name, "fp": fp, "revoked": fp in revoked})
            except Exception:
                keys.append({"file": f.name, "fp": None, "revoked": False})
    return {"keys": keys, "revoked": sorted(revoked), "session_dir": str(sec.session_dir()), "ttl_hours": sec.SESSION_TTL / 3600,
            "require_usb": sec.REQUIRE_USB}


# ====================================================================== API: fleet

def api_fleet(_):
    return fleet.view()


def api_fleet_register(b):
    r = fleet.register_sim(b.get("name"))
    return {"robot_id": r["robot_id"]}


def api_fleet_key_create(b):
    usb, role, opw, fpw = _need(b, "usb", "role", "owner_pw", "fleet_pw")
    return {"fleet_id": fleet.create_fleet_key(usb, role, opw, fpw)}


def api_fleet_key_load(b):
    (usb,) = _need(b, "usb")
    return {"fleet_id": fleet.load_fleet_key(usb)}


def api_fleet_key_unload(_):
    fleet.unload_fleet_key()
    return {}


def api_fleet_authorize(b):
    rid, pw = _need(b, "robot_id", "fleet_pw")
    fleet.authorize(rid, pw)
    return {}


def api_fleet_revoke(b):
    fleet.revoke(_need(b, "robot_id")[0])
    return {}


def api_fleet_delete(b):
    fleet.delete(_need(b, "robot_id")[0])
    return {}


def api_fleet_start(b):
    fleet.start(_need(b, "robot_id")[0], b.get("task") or "Patroli area")
    return {}


def api_fleet_stop(b):
    fleet.stop(_need(b, "robot_id")[0])
    return {}


# ====================================================================== API: robot ESP32

def api_robot_ports(_):
    ports = link.list_serial_ports()
    return {"ports": [{"device": d, "desc": desc, "bt": bt} for d, desc, bt in ports]}


def api_robot_discover(_):
    found = link.discover_wifi(2.0)
    return {"robots": [{"ip": d["ip"], "robot_id": d["robot_id"], "name": d.get("name"), "fw": d.get("fw")} for d in found]}


def api_robot_read(b):
    kind, target = _kind_target(b)
    with robot_busy():
        info, entry, verified = _read_verify(kind, target)
    return {"info": _public_info(info), "paired": bool(entry), "verified": verified,
            "key_fp": link.link_key_fingerprint(entry["link_key"]) if entry else None}


def api_robot_verify(b):
    kind, target = _kind_target(b)
    (rid,) = _need(b, "robot_id")
    entry = store.get(rid)
    if not entry:
        raise ApiError("Robot ini belum dipairing.")
    with robot_busy():
        info, ok = link.verify_robot(kind, target, entry["link_key"])
    if info["robot_id"] != rid:
        raise ApiError("Perangkat di jalur ini bukan %s." % rid)
    return {"verified": ok, "key_fp": link.link_key_fingerprint(entry["link_key"])}


def api_robot_pair(b):
    kind, target = _kind_target(b)
    method = b.get("method")
    (rid,) = _need(b, "robot_id")
    with robot_busy():
        if method == "auto":
            if kind != "usb":
                raise ApiError("Cara otomatis membutuhkan kabel USB (mode USB Serial).")
            info, key = link.fetch_link_key_usb(target)
            if info["robot_id"] != rid:
                raise ApiError("Robot di port ini bukan %s." % rid)
            ok = link.verify_robot("usb", target, key)[1]
        elif method == "set":
            if kind != "usb":
                raise ApiError("Menyetel password membutuhkan kabel USB (mode USB Serial).")
            info, key, ok = link.set_passphrase_usb(target, b.get("password") or "")
            if info["robot_id"] != rid:
                raise ApiError("Robot di port ini bukan %s." % rid)
        elif method == "use":
            key = link.derive_key(b.get("password") or "", rid)
            info, ok = link.verify_robot(kind, target, key)
            if info["robot_id"] != rid:
                raise ApiError("Robot di port ini bukan %s." % rid)
        elif method == "hex":
            key = link.normalize_key(b.get("hex") or "")
            info, ok = link.verify_robot(kind, target, key)
            if info["robot_id"] != rid:
                raise ApiError("Robot di port ini bukan %s." % rid)
        else:
            raise ApiError("Metode pairing tidak dikenal.")
    if ok:
        store.put(rid, key, kind, target)
    return {"verified": bool(ok), "key_fp": link.link_key_fingerprint(key) if ok else None}


def api_robot_expression(b):
    kind, target = _kind_target(b)
    name = b.get("name")
    if name not in ("normal", "happy", "sad", "angry", "curious", "sleepy", "think"):
        raise ApiError("Ekspresi tidak dikenal.")
    with robot_busy():
        lines = link.send_expression(kind, target, name)
    return {"lines": lines}


def api_robot_register(b):
    kind, target = _kind_target(b)
    with robot_busy():
        info, entry, verified = _read_verify(kind, target)
    fp = link.link_key_fingerprint(entry["link_key"]) if entry else ""
    rec, created = fleet.register_physical(info["robot_id"], info.get("name", "Narayan"), kind, target, fp, verified is True)
    return {"robot_id": rec["robot_id"], "created": created, "verified": verified is True}


def api_quit(_):
    threading.Thread(target=lambda: (time.sleep(0.3), SERVER.shutdown()), daemon=True).start()
    return {}


ROUTES = {
    ("GET", "/api/state"): api_state, ("POST", "/api/login"): api_login, ("POST", "/api/logout"): api_logout,
    ("GET", "/api/audit"): api_audit, ("GET", "/api/security"): api_security,
    ("GET", "/api/fleet"): api_fleet, ("POST", "/api/fleet/register"): api_fleet_register,
    ("POST", "/api/fleet/key/create"): api_fleet_key_create, ("POST", "/api/fleet/key/load"): api_fleet_key_load,
    ("POST", "/api/fleet/key/unload"): api_fleet_key_unload, ("POST", "/api/fleet/authorize"): api_fleet_authorize,
    ("POST", "/api/fleet/revoke"): api_fleet_revoke, ("POST", "/api/fleet/delete"): api_fleet_delete,
    ("POST", "/api/fleet/start"): api_fleet_start, ("POST", "/api/fleet/stop"): api_fleet_stop,
    ("GET", "/api/robot/ports"): api_robot_ports, ("POST", "/api/robot/discover"): api_robot_discover,
    ("POST", "/api/robot/read"): api_robot_read, ("POST", "/api/robot/verify"): api_robot_verify,
    ("POST", "/api/robot/pair"): api_robot_pair, ("POST", "/api/robot/expression"): api_robot_expression,
    ("POST", "/api/robot/register"): api_robot_register, ("POST", "/api/quit"): api_quit,
}


# ====================================================================== HTTP

class Handler(BaseHTTPRequestHandler):
    server_version = "URMKWeb"
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):   # jangan mencatat body/token
        pass

    def _host_ok(self):
        host = (self.headers.get("Host") or "").lower()
        return host in ("127.0.0.1:%d" % self.server.server_address[1], "localhost:%d" % self.server.server_address[1])

    def _send(self, code, body, ctype="application/json; charset=utf-8"):
        data = body if isinstance(body, bytes) else body.encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Content-Security-Policy", "default-src 'self'; style-src 'self' 'unsafe-inline'; script-src 'self' 'unsafe-inline'; img-src 'self' data:")
        self.end_headers()
        self.wfile.write(data)

    def _json(self, code, obj):
        self._send(code, json.dumps(obj, ensure_ascii=False))

    def _dispatch(self, method):
        if not self._host_ok():
            return self._json(403, {"ok": False, "error": "Host tidak diizinkan."})
        path = self.path.split("?", 1)[0]
        if method == "GET" and path in ("/", "/index.html"):
            html = (WEB / "index.html").read_text(encoding="utf-8").replace("__URMK_TOKEN__", TOKEN)
            return self._send(200, html, "text/html; charset=utf-8")
        if method == "GET" and path == "/favicon.ico":
            return self._send(204, b"", "image/x-icon")
        fn = ROUTES.get((method, path))
        if fn is None:
            return self._json(404, {"ok": False, "error": "Tidak ditemukan."})
        if not hmac.compare_digest(self.headers.get("X-URMK-Token", ""), TOKEN):
            return self._json(403, {"ok": False, "error": "Token tidak valid. Buka ulang dashboard."})
        body = {}
        if method == "POST":
            n = int(self.headers.get("Content-Length") or 0)
            if n > MAX_BODY:
                return self._json(413, {"ok": False, "error": "Body terlalu besar."})
            raw = self.rfile.read(n) if n else b""
            try:
                body = json.loads(raw.decode("utf-8")) if raw else {}
                if not isinstance(body, dict):
                    raise ValueError
            except ValueError:
                return self._json(400, {"ok": False, "error": "JSON tidak valid."})
        try:
            return self._json(200, {"ok": True, "data": fn(body)})
        except (ApiError, FleetError, link.RobotLinkError) as e:
            return self._json(200, {"ok": False, "error": str(e)})
        except Exception as e:
            traceback.print_exc()
            return self._json(500, {"ok": False, "error": "Kesalahan internal (%s). Lihat jendela konsol." % type(e).__name__})

    def do_GET(self):
        self._dispatch("GET")

    def do_POST(self):
        self._dispatch("POST")


def _tick_loop():
    while True:
        time.sleep(2.5)
        try:
            fleet.tick()
        except Exception:
            traceback.print_exc()


def _open_window(url):
    if os.environ.get("URMK_WEB_NOBROWSER") == "1":
        return
    if os.name == "nt":
        cands = []
        for env in ("ProgramFiles(x86)", "ProgramFiles", "LocalAppData"):
            root = os.environ.get(env)
            if root:
                cands += [Path(root) / "Microsoft/Edge/Application/msedge.exe", Path(root) / "Google/Chrome/Application/chrome.exe"]
        for exe in cands:
            if exe.is_file():
                try:
                    subprocess.Popen([str(exe), "--app=" + url, "--window-size=1440,900"])
                    return
                except OSError:
                    pass
    else:
        for name in ("google-chrome", "chromium", "chromium-browser", "microsoft-edge"):
            exe = shutil.which(name)
            if exe:
                try:
                    subprocess.Popen([exe, "--app=" + url, "--window-size=1440,900"])
                    return
                except OSError:
                    pass
    webbrowser.open(url)


def main():
    global SERVER, PORT
    for p in range(PORT, PORT + 15):
        try:
            SERVER = ThreadingHTTPServer((HOST, p), Handler)
            PORT = p
            break
        except OSError:
            continue
    else:
        print("Tidak ada port kosong dari %d." % PORT)
        sys.exit(1)
    SERVER.daemon_threads = True
    url = "http://127.0.0.1:%d/" % PORT
    threading.Thread(target=_tick_loop, daemon=True).start()
    print("URMK Web Dashboard berjalan di %s" % url)
    print("Tutup jendela ini (atau tekan Ctrl+C) untuk menghentikan server. Hanya menerima koneksi dari komputer ini.")
    threading.Timer(0.6, _open_window, args=(url,)).start()
    try:
        SERVER.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        SERVER.server_close()


if __name__ == "__main__":
    main()
