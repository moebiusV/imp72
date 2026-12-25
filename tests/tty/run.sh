#!/bin/sh
# GETLCH and SETLCH on a terminal: tests/tty/lch.imp runs on a pseudo-terminal of 30 rows and 100 columns (python3 makes it; skipped without python3 or where there is no pty),
# and the characteristics it prints are checked: a terminal with echo, line mode and signals and the size, then none of the three, then echo only, then all three again.
# On a file (the other tests) GETLCH is 0 and SETLCH is -1: tests/native/chanopen.  Run from the top of the tree.
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root" || exit 1
command -v python3 >/dev/null 2>&1 || { echo "skipped: no python3"; exit 77; }
driver=${DRIVER:-stage0/impstage0}
out=build/tty
mkdir -p $out
$driver -o $out/lch tests/tty/lch.imp > $out/lch.log 2>&1 || { cat $out/lch.log; echo "FAILED: lch did not compile" >&2; exit 1; }
python3 -I - $out/lch <<'PYEOF'
import os, sys, pty, fcntl, termios, struct, select, time
try:
    pid, fd = pty.fork()
except OSError:
    print("skipped: no pty"); sys.exit(77)
if pid == 0:
    os.execv(sys.argv[1], [sys.argv[1]])
try:
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack('HHHH', 30, 100, 0, 0))
except OSError:
    print("skipped: cannot set the window size"); sys.exit(77)
out = b''
end = time.time() + 20
while time.time() < end:
    r, _, _ = select.select([fd], [], [], 1)
    if not r:
        if out.count(b'\n') >= 7: break
        continue
    try: d = os.read(fd, 4096)
    except OSError: break
    if not d: break
    out += d
_, status = os.waitpid(pid, 0)
if status != 0:
    print("lch: wait status", status); sys.exit(1)
size = 30 * 16777216 + 100 * 256
want = ['START %d' % (size + 15), 'SET 0 0', 'GET %d' % (size + 1), 'SET 2 0', 'GET %d' % (size + 3), 'SET 14 0', 'GET %d' % (size + 15)]
got = [l.strip() for l in out.decode().replace('\r', '').split('\n') if l.strip()]
if got != want:
    print("got", got); print("want", want); sys.exit(1)
print("ok")
PYEOF
rc=$?
[ $rc = 77 ] && exit 77
[ $rc = 0 ] || { echo "FAILED: tty" >&2; exit 1; }
