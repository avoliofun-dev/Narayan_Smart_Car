#!/usr/bin/env python3
"""
Narayan Brain — otak AI untuk robot Narayan (ESP32, firmware v3.3 URMK Link).

Arsitektur: ESP32 = tubuh (wajah OLED), PC = otak (LLM). Tidak ada API key di firmware.

  teks Anda -> PC -> Claude API -> {"ucap": "...", "ekspresi": "happy"} -> PC -> ESP32 (WiFi TCP 7788)

Memakai modul urmk_robot_link.py yang sudah ada, jadi identitas robot diverifikasi
(HMAC Link Key) SEBELUM robot diberi perintah apa pun.

Pakai:
  pip install anthropic pyserial cryptography        (pyttsx3 opsional untuk suara)
  export ANTHROPIC_API_KEY=sk-ant-...                (Windows: setx ANTHROPIC_API_KEY ...)
  python narayan_brain.py --robot 192.168.1.50 --link-key <32 hex>
  python narayan_brain.py --robot 192.168.1.50       (Link Key diambil dari fleet_data/robot_links.json)

Lewat Bluetooth / kabel USB (tanpa WiFi):
  python narayan_brain.py --daftar-port              (cari port COM; yang bertanda Bluetooth)
  python narayan_brain.py --port COM5 --otak ollama

Model lokal gratis (Ollama):
  ollama pull qwen2.5:3b
  python narayan_brain.py --robot 192.168.1.50 --otak ollama [--model llama3.2:3b]

Uji tanpa hardware dan tanpa API:
  python mock_narayan_robot.py                       (terminal 1, catat Link Key)
  python narayan_brain.py --robot 127.0.0.1 --link-key <hex> --offline
"""
import argparse
import json
import os
import re
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import urmk_robot_link as rl  # noqa: E402

MODEL = "claude-sonnet-5-5"
# Hanya perintah ini yang boleh diteruskan ke robot. Apa pun di luar daftar dibuang.
ALLOWED = {"normal", "happy", "sad", "angry", "curious", "sleepy", "think",
           "lookleft", "lookright", "center", "idle"}
MAX_HISTORY = 20

SYSTEM = """Kamu adalah Narayan, robot kecil berwajah OLED yang ramah dan penasaran.
Jawab dalam bahasa Indonesia, singkat (maksimal 2 kalimat), natural.
Balas HANYA dengan satu objek JSON tanpa teks lain:
{"ucap": "kalimat jawabanmu", "ekspresi": "<salah satu>"}
Pilihan ekspresi: normal, happy, sad, angry, curious, sleepy, lookleft, lookright.
Pilih ekspresi yang cocok dengan emosi jawabanmu."""


# ------------------------------------------------------------------ koneksi robot

class Robot:
    """Satu koneksi ke robot. kind: 'wifi' | 'usb' | 'bt'. target: IP[:port] atau nama port (COM5)."""

    def __init__(self, kind, target):
        self.kind, self.target = kind, target
        self.link_key, self.verify = None, True
        self.link = None
        self.lock = threading.Lock()
        self.info = None
        self.connect()

    def connect(self):
        if self.link:
            try:
                self.link.close()
            except Exception:
                pass
        self.link = rl.open_link(self.kind, self.target)
        self.info = self.link.info(10.0)
        if self.link_key and self.verify:
            self._verifikasi()

    def _verifikasi(self):
        if not self.link.prove(self.link_key, self.info["robot_id"]):
            raise rl.RobotLinkError("Identitas robot GAGAL diverifikasi (Link Key tidak cocok).")

    def set_key(self, link_key, verify=True):
        self.link_key, self.verify = link_key, verify
        if link_key and verify:
            self._verifikasi()

    def kirim(self, cmd):
        if cmd not in ALLOWED:
            return []
        with self.lock:
            for percobaan in (1, 2):
                try:
                    return self.link.send_plain(cmd, wait=0.6)
                except Exception as e:  # koneksi putus -> sambung ulang sekali
                    if percobaan == 2:
                        print("[robot] gagal kirim '%s': %s" % (cmd, e))
                        return []
                    try:
                        self.connect()
                    except Exception as e2:
                        print("[robot] gagal sambung ulang: %s" % e2)
                        return []
        return []


# ------------------------------------------------------------------ otak

def parse_balasan(teks):
    """Ambil {"ucap","ekspresi"} dari balasan model; toleran terhadap pagar ```json."""
    bersih = re.sub(r"```(?:json)?", "", teks).strip()
    m = re.search(r"\{.*\}", bersih, re.S)
    try:
        d = json.loads(m.group(0)) if m else {}
    except json.JSONDecodeError:
        d = {}
    ucap = str(d.get("ucap") or bersih or "...")[:300]
    ekspresi = str(d.get("ekspresi", "normal")).lower().strip()
    return ucap, (ekspresi if ekspresi in ALLOWED else "normal")


class OtakClaude:
    def __init__(self):
        import anthropic  # impor ditunda agar mode --offline tidak butuh paket ini
        self.client = anthropic.Anthropic()  # ANTHROPIC_API_KEY dari environment
        self.history = []

    def jawab(self, teks):
        self.history.append({"role": "user", "content": teks})
        self.history = self.history[-MAX_HISTORY:]
        try:
            r = self.client.messages.create(model=MODEL, max_tokens=300, system=SYSTEM,
                                            messages=self.history)
            mentah = "".join(b.text for b in r.content if b.type == "text")
        except Exception as e:
            self.history.pop()
            return "Maaf, otakku sedang tidak terhubung.", "sad", str(e)
        self.history.append({"role": "assistant", "content": mentah})
        ucap, eks = parse_balasan(mentah)
        return ucap, eks, None


class OtakOllama:
    """Model lokal lewat Ollama (http://localhost:11434). Gratis, offline, tanpa API key."""

    def __init__(self, model, url="http://localhost:11434"):
        self.model, self.url = model, url.rstrip("/")
        self.history = []
        self._cek()

    def _post(self, path, payload, timeout):
        import urllib.request
        req = urllib.request.Request(self.url + path, json.dumps(payload).encode("utf-8"),
                                     {"Content-Type": "application/json"})
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return json.loads(r.read().decode("utf-8"))

    def _cek(self):
        import urllib.request
        try:
            with urllib.request.urlopen(self.url + "/api/tags", timeout=4) as r:
                nama = [m["name"] for m in json.loads(r.read().decode("utf-8")).get("models", [])]
        except Exception:
            sys.exit("Ollama tidak berjalan di %s. Pasang dari https://ollama.com lalu jalankan: "
                     "ollama pull %s" % (self.url, self.model))
        if not any(n == self.model or n.split(":")[0] == self.model for n in nama):
            sys.exit("Model '%s' belum diunduh. Jalankan: ollama pull %s" % (self.model, self.model))

    def jawab(self, teks):
        self.history.append({"role": "user", "content": teks})
        self.history = self.history[-MAX_HISTORY:]
        try:
            d = self._post("/api/chat", {
                "model": self.model, "stream": False, "format": "json",
                "messages": [{"role": "system", "content": SYSTEM}] + self.history,
                "options": {"temperature": 0.7, "num_predict": 150}}, timeout=180)
            mentah = d["message"]["content"]
        except Exception as e:
            self.history.pop()
            return "Maaf, otakku sedang tidak terhubung.", "sad", str(e)
        self.history.append({"role": "assistant", "content": mentah})
        ucap, eks = parse_balasan(mentah)
        return ucap, eks, None


class OtakOffline:
    """Aturan kata kunci sederhana: cadangan bila internet/API mati, dan untuk uji robot."""
    ATURAN = [(("halo", "hai", "hi", "selamat"), "happy", "Halo! Senang bertemu denganmu."),
              (("sedih", "kecewa", "gagal"), "sad", "Aku ikut sedih. Semoga cepat membaik."),
              (("marah", "kesal", "benci"), "angry", "Wah, tarik napas dulu ya."),
              (("kenapa", "mengapa", "apa", "bagaimana", "siapa"), "curious", "Hmm, pertanyaan menarik!"),
              (("ngantuk", "tidur", "malam"), "sleepy", "Aku mulai mengantuk...")]

    def jawab(self, teks):
        t = teks.lower()
        for kata, eks, ucap in self.ATURAN:
            if any(k in t for k in kata):
                return ucap, eks, None
        return "Aku mendengarkan.", "normal", None


# ------------------------------------------------------------------ suara (opsional)

def buat_tts():
    try:
        import pyttsx3
        mesin = pyttsx3.init()
        return lambda teks: (mesin.say(teks), mesin.runAndWait())
    except Exception:
        return None


# ------------------------------------------------------------------ utama

def cari_link_key(args, robot_id):
    if args.link_key:
        return rl.normalize_key(args.link_key)
    if os.environ.get("NARAYAN_LINK_KEY"):
        return rl.normalize_key(os.environ["NARAYAN_LINK_KEY"])
    entry = rl.LinkStore(args.store).get(robot_id)
    return entry["link_key"] if entry else None


def main():
    ap = argparse.ArgumentParser(description="Narayan Brain — otak AI untuk robot ESP32")
    jalur = ap.add_mutually_exclusive_group()
    jalur.add_argument("--robot", help="WiFi: IP robot, mis. 192.168.1.50 (atau ip:port)")
    jalur.add_argument("--port", help="Bluetooth/USB: nama port COM, mis. COM5 (Linux: /dev/rfcomm0, /dev/ttyUSB0)")
    ap.add_argument("--daftar-port", action="store_true", help="tampilkan port serial/Bluetooth lalu keluar")
    ap.add_argument("--link-key", help="Link Key 32 hex (atau env NARAYAN_LINK_KEY)")
    ap.add_argument("--store", default=str(HERE / "fleet_data" / "robot_links.json"))
    ap.add_argument("--otak", choices=["claude", "ollama", "offline"], default="claude",
                    help="claude = API berbayar, ollama = model lokal gratis, offline = kata kunci")
    ap.add_argument("--model", default="qwen2.5:3b", help="nama model Ollama (default qwen2.5:3b)")
    ap.add_argument("--ollama-url", default="http://localhost:11434")
    ap.add_argument("--offline", action="store_true", help="sama dengan --otak offline")
    ap.add_argument("--suara", action="store_true", help="ucapkan jawaban (butuh pyttsx3)")
    ap.add_argument("--tanpa-verifikasi", action="store_true",
                    help="LEWATI verifikasi identitas (tidak disarankan)")
    args = ap.parse_args()

    if args.daftar_port:
        try:
            for dev, desc, is_bt in rl.list_serial_ports():
                print("%-8s %s%s" % (dev, desc, "   <- Bluetooth" if is_bt else ""))
        except rl.RobotLinkError as e:
            sys.exit(str(e))
        return
    if not args.robot and not args.port:
        ap.error("pilih salah satu: --robot IP (WiFi) atau --port COMx (Bluetooth/USB)")

    kind, target = ("wifi", args.robot) if args.robot else ("bt", args.port)

    # 1. Sambung, baca identitas, lalu verifikasi dengan Link Key (koneksi dibuka sekali).
    print("Menyambung ke %s ...%s" % (target, "" if kind == "wifi" else " (Bluetooth bisa butuh beberapa detik)"))
    try:
        robot = Robot(kind, target)
        key = None if args.tanpa_verifikasi else cari_link_key(args, robot.info["robot_id"])
        if key is None and not args.tanpa_verifikasi:
            sys.exit("Link Key untuk %s tidak ditemukan. Lakukan PAIRING di aplikasi URMK atau "
                     "beri --link-key. (Atau --tanpa-verifikasi, tidak disarankan.)" % robot.info["robot_id"])
        robot.set_key(key, verify=not args.tanpa_verifikasi)
    except rl.RobotLinkError as e:
        sys.exit("Gagal: %s" % e)
    print("Terhubung: %s (%s) via %s — identitas %s" % (
        robot.info["name"], robot.info["robot_id"], kind,
        "TIDAK diverifikasi" if args.tanpa_verifikasi else "terverifikasi"))

    # 2. Pilih otak
    if args.offline or args.otak == "offline":
        otak = OtakOffline()
    elif args.otak == "ollama":
        otak = OtakOllama(args.model, args.ollama_url)
    else:
        if not os.environ.get("ANTHROPIC_API_KEY"):
            sys.exit("ANTHROPIC_API_KEY belum diset. Pakai --otak ollama (gratis) atau --otak offline.")
        otak = OtakClaude()
    bicara = buat_tts() if args.suara else None
    if args.suara and not bicara:
        print("(pyttsx3 tidak tersedia, suara dimatikan)")

    timer = [None]

    def kembali_idle(detik):
        if timer[0]:
            timer[0].cancel()
        timer[0] = threading.Timer(detik, lambda: robot.kirim("idle"))
        timer[0].daemon = True
        timer[0].start()

    print("Ketik pesan (Ctrl+C / 'keluar' untuk berhenti).\n")
    try:
        while True:
            teks = input("Anda   : ").strip()
            if not teks:
                continue
            if teks.lower() in ("keluar", "exit", "quit"):
                break
            if timer[0]:
                timer[0].cancel()
            robot.kirim("think")                      # wajah "berpikir" selama menunggu LLM
            ucap, eks, err = otak.jawab(teks)
            if err:
                print("[otak] %s" % err)
            print("Narayan: %s  [%s]" % (ucap, eks))
            robot.kirim(eks)
            if bicara:
                bicara(ucap)
            kembali_idle(min(10.0, 2.0 + len(ucap) / 12.0))
    except (KeyboardInterrupt, EOFError):
        pass
    finally:
        robot.kirim("idle")
        print("\nSelesai.")


if __name__ == "__main__":
    main()
