"""
URMK Fleet Core — logika Hybrid Fleet tanpa GUI (dipakai dashboard web).
Setara dengan urmk_fleet_manager.py (Tkinter), memakai registry yang sama: fleet_data/registry.json.
Semua operasi hanya SIMULASI desktop; jangan dihubungkan ke aktuator fisik.
"""
import base64
import hashlib
import json
import os
import threading
import time
import uuid
from pathlib import Path

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey


class FleetError(Exception):
    pass


def canonical(obj):
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode("utf-8")


def public_raw(pub):
    return pub.public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)


def public_pem(pub):
    return pub.public_bytes(serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo)


LEASE_FIELDS = ("version", "robot_id", "robot_identity_fp", "fleet_id", "owner_fp", "scopes", "issued_at", "expires_at")


class FleetCore:
    def __init__(self, sec, base_dir):
        self.sec = sec
        self.base = Path(base_dir)
        self.data_dir = self.base / "fleet_data"
        self.robot_dir = self.data_dir / "robots"
        self.data_dir.mkdir(exist_ok=True)
        self.robot_dir.mkdir(exist_ok=True)
        self.registry_path = self.data_dir / "registry.json"
        self.lock = threading.RLock()
        self.registry = self._load()
        self.manifest = None
        self.fleet_root = None
        self.events = []          # log aktivitas ringan untuk UI

    # ------------------------------------------------------------ registry
    def _load(self):
        try:
            d = json.loads(self.registry_path.read_text(encoding="utf-8"))
            if isinstance(d, dict) and isinstance(d.get("robots"), list):
                return d
        except Exception:
            pass
        return {"version": 1, "robots": [], "revoked_fleets": []}

    def _save(self):
        tmp = self.registry_path.with_suffix(".tmp")
        tmp.write_text(json.dumps(self.registry, indent=2, ensure_ascii=False), encoding="utf-8")
        os.replace(tmp, self.registry_path)

    def log(self, msg):
        self.events.append({"t": time.strftime("%H:%M:%S"), "msg": msg})
        del self.events[:-200]
        try:
            self.sec.audit("FLEET_SIM", detail=msg.replace(" ", "_")[:100])
        except Exception:
            pass

    def _get(self, rid):
        r = next((x for x in self.registry["robots"] if x["robot_id"] == rid), None)
        if not r:
            raise FleetError("Robot tidak ditemukan: %s" % rid)
        return r

    # ------------------------------------------------------------ lease
    def lease_valid(self, r):
        lease = r.get("authorization")
        if (not lease or r["robot_id"] in self.registry.get("revoked_robots", [])
                or lease.get("fleet_id") in self.registry.get("revoked_fleets", [])):
            return False
        try:
            if int(time.time()) >= int(lease["expires_at"]):
                return False
            if lease["robot_id"] != r["robot_id"] or lease["robot_identity_fp"] != r["identity_fp"]:
                return False
            pinned = r.get("trusted_fleet_public_pem")
            if not pinned or pinned != lease["fleet_public_pem"]:
                return False
            pub = serialization.load_pem_public_key(base64.b64decode(pinned))
            pub.verify(bytes.fromhex(lease["signature"]), canonical({k: lease[k] for k in LEASE_FIELDS}))
            return True
        except Exception:
            return False

    def _normalize(self):
        for r in self.registry["robots"]:
            valid = self.lease_valid(r)
            if r.get("status") not in ("REVOKED", "RUNNING") and not valid:
                r["status"] = "LOCKED"
            elif valid and r.get("status") == "LOCKED":
                r["status"] = "AUTHORIZED"

    def view(self):
        with self.lock:
            self._normalize()
            robots = []
            for r in self.registry["robots"]:
                lease = r.get("authorization") or {}
                robots.append({
                    "robot_id": r["robot_id"], "name": r.get("name"), "status": r.get("status"), "task": r.get("task", "Standby"),
                    "kind": r.get("kind", "sim"), "transport": r.get("transport"), "target": r.get("target"),
                    "identity_fp": r.get("identity_fp"), "identity_verified": r.get("identity_verified"),
                    "battery": round(float(r.get("battery", 100)), 1), "distance": int(r.get("distance", 0)),
                    "x": int(r.get("x", 1)), "y": int(r.get("y", 1)),
                    "lease_valid": self.lease_valid(r), "lease_expires": lease.get("expires_at"),
                    "last_seen": r.get("last_seen"),
                })
            m = self.manifest
            return {
                "fleet_key": ({"fleet_id": m["fleet_id"], "owner_fp": m["owner_fp"], "fleet_fp": m["fleet_public_fp"]} if m else None),
                "robots": robots,
                "authorized": sum(1 for x in robots if x["lease_valid"]),
                "events": self.events[-40:],
            }

    # ------------------------------------------------------------ robot
    def _create_robot(self, name, robot_id=None, extra=None):
        rid = robot_id or "ROBOT-" + uuid.uuid4().hex[:10].upper()
        pair = Ed25519PrivateKey.generate()
        pub = pair.public_key()
        rdir = self.robot_dir / rid
        rdir.mkdir(parents=True, exist_ok=True)
        priv = pair.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption())
        pubpem = public_pem(pub)
        (rdir / "robot_identity_private.pem").write_bytes(priv)
        (rdir / "robot_identity_public.pem").write_bytes(pubpem)
        try:
            os.chmod(rdir / "robot_identity_private.pem", 0o600)
        except OSError:
            pass
        n = len(self.registry["robots"])
        rec = {"robot_id": rid, "name": name, "identity_fp": self.sec.fp_of_public(pub),
               "public_pem": base64.b64encode(pubpem).decode(), "x": 1 + n % 8, "y": 1 + (n // 8) % 5,
               "status": "LOCKED", "task": "Standby", "authorization": None, "distance": 0, "battery": 100,
               "created_at": int(time.time())}
        if extra:
            rec.update(extra)
        self.registry["robots"].append(rec)
        self._save()
        self.log("Robot %s terdaftar: %s / %s" % (name, rid, rec["identity_fp"]))
        return rec

    def register_sim(self, name):
        with self.lock:
            return self._create_robot((name or "").strip()[:24] or "Robot")

    def register_physical(self, hw_id, name, transport, target, link_key_fp, verified):
        info = {"kind": "esp32", "hw_id": hw_id, "transport": transport, "target": target,
                "link_key_fp": link_key_fp, "identity_verified": bool(verified), "last_seen": int(time.time())}
        with self.lock:
            ex = next((r for r in self.registry["robots"] if r["robot_id"] == hw_id), None)
            if ex:
                ex.update(info)
                ex["name"] = name
                self._save()
                self.log("Robot fisik %s diperbarui (%s)." % (hw_id, "VERIFIED" if verified else "UNVERIFIED"))
                return ex, False
            return self._create_robot(name, robot_id=hw_id, extra=info), True

    def revoke(self, rid):
        with self.lock:
            r = self._get(rid)
            self.registry.setdefault("revoked_robots", [])
            if rid not in self.registry["revoked_robots"]:
                self.registry["revoked_robots"].append(rid)
            r["status"], r["task"] = "REVOKED", "Safe stop"
            self._save()
            self.log("Otorisasi %s dicabut pada simulator lokal." % rid)

    def delete(self, rid):
        with self.lock:
            self._get(rid)
            self.registry["robots"] = [x for x in self.registry["robots"] if x["robot_id"] != rid]
            self._save()
            self.log("Robot %s dihapus dari registry." % rid)

    def start(self, rid, task):
        with self.lock:
            r = self._get(rid)
            if not self.lease_valid(r):
                r["status"] = "LOCKED"
                self._save()
                self.log("Perintah ditolak untuk %s: local authorization tidak valid/kedaluwarsa." % rid)
                raise FleetError("Otorisasi lokal robot tidak valid atau sudah kedaluwarsa. Lakukan Authorize ulang.")
            r["status"], r["task"] = "RUNNING", task or "Patroli area"
            self._save()
            self.log("%s memulai simulasi tugas: %s" % (rid, r["task"]))

    def stop(self, rid):
        with self.lock:
            r = self._get(rid)
            r["status"] = "AUTHORIZED" if self.lease_valid(r) else "LOCKED"
            r["task"] = "Stopped"
            self._save()
            self.log("%s dihentikan." % rid)

    def tick(self):
        """Dipanggil berkala: gerakkan robot RUNNING; hentikan terkontrol bila lease habis."""
        with self.lock:
            changed = False
            for r in self.registry["robots"]:
                if r.get("status") == "RUNNING":
                    if not self.lease_valid(r):
                        r["status"], r["task"] = "LOCKED", "Controlled stop"
                    else:
                        r["x"] = (int(r.get("x", 1)) + 1) % 10
                        r["distance"] = int(r.get("distance", 0)) + 1
                        r["battery"] = max(0, float(r.get("battery", 100)) - .15)
                        if r["battery"] <= 0:
                            r["status"], r["task"] = "AUTHORIZED", "Battery empty"
                    changed = True
            if changed:
                self._save()

    # ------------------------------------------------------------ fleet key & authorize
    def _owner_session(self):
        ok, why, data = self.sec.check_session()
        if not ok:
            raise FleetError("Sesi Owner tidak aktif: " + why + ". Login Owner terlebih dahulu.")
        return data

    @staticmethod
    def _urmk_root(usb):
        if not usb:
            raise FleetError("Pilih folder URMK pada USB.")
        p = Path(usb)
        if p.name != "URMK" and (p / "URMK").is_dir():
            p = p / "URMK"
        if not p.is_dir():
            raise FleetError("Folder URMK tidak ditemukan: %s" % usb)
        return p

    def create_fleet_key(self, usb, role, owner_pw, fleet_pw):
        with self.lock:
            session = self._owner_session()
            root = self._urmk_root(usb)
            if role not in self.sec.KEYS:
                raise FleetError("Peran kunci tidak dikenal.")
            folder, priv_name, pub_name = self.sec.KEYS[role]
            priv_path, pub_path = root / folder / priv_name, root / folder / pub_name
            if not priv_path.is_file() or not pub_path.is_file():
                raise FleetError("Pasangan kunci Owner tidak lengkap pada USB.")
            try:
                owner_private = serialization.load_pem_private_key(priv_path.read_bytes(), password=(owner_pw or "").encode())
            except (ValueError, TypeError):
                raise FleetError("Passphrase Owner salah.")
            owner_public = serialization.load_pem_public_key(pub_path.read_bytes())
            owner_fp = self.sec.fp_of_public(owner_public)
            if owner_fp != session.get("key_fp"):
                raise FleetError("Fingerprint USB tidak cocok dengan sesi Owner aktif.")
            if len(fleet_pw or "") < 10:
                raise FleetError("Passphrase Fleet Key minimal 10 karakter.")
            fleet_dir = root / "fleet"
            if (fleet_dir / "fleet_operation_key.json").exists():
                raise FleetError("Fleet Key sudah ada di USB ini. Hapus folder URMK/fleet dulu bila ingin menggantinya.")
            fpriv = Ed25519PrivateKey.generate()
            priv_pem = fpriv.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                                           serialization.BestAvailableEncryption(fleet_pw.encode()))
            pub = fpriv.public_key()
            pub_pem = public_pem(pub)
            fleet_id = "FLEET-" + uuid.uuid4().hex[:12].upper()
            payload = {"version": 1, "fleet_id": fleet_id, "owner_fp": owner_fp, "owner_role": role, "created_at": int(time.time()),
                       "fleet_public_pem": base64.b64encode(pub_pem).decode(), "fleet_public_fp": self.sec.fp_of_public(pub)}
            signature = owner_private.sign(canonical(payload)).hex()
            fleet_dir.mkdir(parents=True, exist_ok=True)
            (fleet_dir / "fleet_operation_private.pem").write_bytes(priv_pem)
            try:
                os.chmod(fleet_dir / "fleet_operation_private.pem", 0o600)
            except OSError:
                pass
            (fleet_dir / "fleet_operation_public.pem").write_bytes(pub_pem)
            (fleet_dir / "fleet_operation_key.json").write_text(json.dumps({**payload, "owner_signature": signature}, indent=2), encoding="utf-8")
            self.manifest = {**payload, "owner_signature": signature}
            self.fleet_root = root
            self.log("Fleet Operation Key %s dibuat dan disahkan Owner %s." % (fleet_id, owner_fp))
            return fleet_id

    def load_fleet_key(self, usb):
        with self.lock:
            try:
                root = self._urmk_root(usb)
                path = root / "fleet" / "fleet_operation_key.json"
                if not path.is_file():
                    raise FleetError("Fleet Operation Key tidak ditemukan di URMK/fleet.")
                m = json.loads(path.read_text(encoding="utf-8"))
                payload = {k: m[k] for k in ("version", "fleet_id", "owner_fp", "owner_role", "created_at", "fleet_public_pem", "fleet_public_fp")}
                trusted = self.sec.load_trusted()
                owner_pub = next((pub for _, pub, fp in trusted if fp == payload["owner_fp"]), None)
                if owner_pub is None:
                    raise FleetError("Owner public key belum terdaftar sebagai trusted key.")
                owner_pub.verify(bytes.fromhex(m["owner_signature"]), canonical(payload))
                fleet_pub = serialization.load_pem_public_key(base64.b64decode(payload["fleet_public_pem"]))
                if self.sec.fp_of_public(fleet_pub) != payload["fleet_public_fp"]:
                    raise FleetError("Fingerprint Fleet public key tidak cocok.")
                if not (root / "fleet" / "fleet_operation_private.pem").is_file():
                    raise FleetError("Private Fleet Key tidak ditemukan pada USB.")
            except FleetError:
                self.manifest = self.fleet_root = None
                raise
            except Exception as e:
                self.manifest = self.fleet_root = None
                raise FleetError("Fleet Key tidak valid: %s" % e)
            self.manifest = {**payload, "owner_signature": m["owner_signature"]}
            self.fleet_root = root
            self.log("Fleet Key %s diverifikasi dengan Owner signature." % payload["fleet_id"])
            return payload["fleet_id"]

    def unload_fleet_key(self):
        with self.lock:
            fid = self.manifest["fleet_id"] if self.manifest else None
            self.manifest = self.fleet_root = None
            if fid:
                self.log("USB/Fleet Key %s dilepas. Otorisasi lokal yang valid tetap berjalan." % fid)

    def authorize(self, rid, fleet_pw):
        with self.lock:
            r = self._get(rid)
            if rid in self.registry.get("revoked_robots", []):
                raise FleetError("Robot ini sudah dicabut (REVOKED) dan tidak bisa diotorisasi lagi. Hapus lalu daftarkan ulang bila perlu.")
            session = self._owner_session()
            if not self.manifest or not self.fleet_root:
                raise FleetError("Muat Fleet Operation Key terlebih dahulu.")
            if self.manifest["fleet_id"] in self.registry.get("revoked_fleets", []):
                raise FleetError("Fleet Key sudah dicabut di registry lokal.")
            fp = session.get("key_fp")
            if fp != self.manifest["owner_fp"]:
                raise FleetError("Owner yang aktif tidak cocok dengan Owner penerbit Fleet Key.")
            try:
                fleet_priv = serialization.load_pem_private_key(
                    (self.fleet_root / "fleet" / "fleet_operation_private.pem").read_bytes(), password=(fleet_pw or "").encode())
            except (ValueError, TypeError):
                raise FleetError("Passphrase Fleet Key salah.")
            fleet_pub = serialization.load_pem_public_key(base64.b64decode(self.manifest["fleet_public_pem"]))
            if public_raw(fleet_priv.public_key()) != public_raw(fleet_pub):
                raise FleetError("Private Fleet Key tidak cocok dengan sertifikat.")
            now = int(time.time())
            payload = {"version": 1, "robot_id": r["robot_id"], "robot_identity_fp": r["identity_fp"], "fleet_id": self.manifest["fleet_id"],
                       "owner_fp": fp, "scopes": ["status.read", "task.simulate"], "issued_at": now, "expires_at": now + int(self.sec.SESSION_TTL)}
            sig = fleet_priv.sign(canonical(payload))
            fleet_pub.verify(sig, canonical(payload))
            lease = {**payload, "fleet_public_pem": self.manifest["fleet_public_pem"], "signature": sig.hex(), "verified_locally": True}
            r["trusted_fleet_public_pem"] = self.manifest["fleet_public_pem"]
            # bukti kepemilikan identitas robot (simulasi)
            robot_priv = serialization.load_pem_private_key((self.robot_dir / r["robot_id"] / "robot_identity_private.pem").read_bytes(), password=None)
            robot_pub = serialization.load_pem_public_key(base64.b64decode(r["public_pem"]))
            ch = os.urandom(32)
            robot_pub.verify(robot_priv.sign(ch), ch)
            r["authorization"], r["status"], r["task"] = lease, "AUTHORIZED", "Standby"
            self._save()
            (self.robot_dir / r["robot_id"] / "authorization.json").write_text(json.dumps(lease, indent=2), encoding="utf-8")
            self.log("%s menerima Local Operation Authorization; USB boleh dilepas." % rid)
