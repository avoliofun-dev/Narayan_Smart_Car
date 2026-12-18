"""Jalankan perintah di bawah pty dan isi prompt passphrase dari stdin. Dipakai oleh URMK Desktop."""
import os, pty, select, sys, time
pw = sys.stdin.readline().rstrip("\n")
cmd = sys.argv[1:]
pid, fd = pty.fork()
if pid == 0:
    os.execvp(cmd[0], cmd)
out, sent, end = b"", False, time.time() + 45
while time.time() < end:
    r, _, _ = select.select([fd], [], [], 1)
    if not r:
        continue
    try:
        d = os.read(fd, 4096)
    except OSError:
        break
    if not d:
        break
    out += d
    if not sent and b"assphrase" in out:
        os.write(fd, (pw + "\n").encode()); sent = True
else:
    os.kill(pid, 9); os.waitpid(pid, 0)
    print("Timeout: CLI tidak selesai dalam 45 detik.\n" + out.decode(errors="replace").replace("\r", ""))
    sys.exit(124)
_, st = os.waitpid(pid, 0)
print(out.decode(errors="replace").replace("\r", ""), end="")
sys.exit(os.waitstatus_to_exitcode(st))
