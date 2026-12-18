"""
URMK Watcher - memantau flashdisk dan membuka urmk_app.py otomatis
saat flashdisk URMK dicolok. Jalankan di latar belakang (pythonw).
"""
import subprocess
import sys
import time
from pathlib import Path

from urmk_app import find_urmk_roots

APP = Path(__file__).resolve().parent / "urmk_app.py"
POLL_SECONDS = 2
CLOSE_ON_REMOVE = False   # True = aplikasi/dashboard ditutup otomatis saat flashdisk dicabut


def main():
    known = set()
    proc = None
    while True:
        current = {str(r) for r in find_urmk_roots()}
        new = current - known
        running = proc is not None and proc.poll() is None
        if new and not running:
            proc = subprocess.Popen([sys.executable, str(APP)], cwd=str(APP.parent))
        if CLOSE_ON_REMOVE and running and not current:
            proc.terminate()
        known = current
        time.sleep(POLL_SECONDS)


if __name__ == "__main__":
    main()
