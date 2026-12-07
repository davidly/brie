"""Typing at either end of a mark preserves text, highlighting and scrap contents."""
import fcntl
import os
import pty
import select
import struct
import subprocess
import sys
import tempfile
import termios
import time
from vt import VTScreen

screen = VTScreen(100, 24)


def drain(fd, delay=.15):
    end = time.monotonic() + delay
    while time.monotonic() < end:
        if select.select([fd], [], [], .02)[0]:
            try:
                screen.feed(os.read(fd, 65536))
            except OSError:
                break


with tempfile.TemporaryDirectory() as folder:
    src = os.path.join(folder, 'source.txt')
    dest = os.path.join(folder, 'scrap.txt')
    with open(src, 'w') as f:
        f.write('abcdef\n123456\n')
    master, slave = pty.openpty()
    before = termios.tcgetattr(slave)
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 100, 0, 0))
    p = subprocess.Popen([sys.argv[1], '--paged', src, dest], stdin=slave, stdout=slave, stderr=slave)
    try:
        drain(master, 1)
        os.write(master, b'\x1ba' + b'\x1b[C' * 3 + b'x')
        drain(master)
        assert 'abcxdef' in screen.text
        assert screen.cells[1][4] == ('x', (0, 30, 46)), 'new character must remain highlighted'
        assert 'MARK-A' in screen.text
        os.write(master, b'\x03\x1bb')
        drain(master)
        os.write(master, b'2\r')
        drain(master)
        os.write(master, b'\x16\x1bw')
        drain(master)
        with open(dest) as f:
            assert f.read() == 'abcx', 'copy after typing must include existing and inserted text'
        os.write(master, b'\x1bb')
        drain(master)
        os.write(master, b'1\r')
        drain(master)
        os.write(master, b'\x1b[1;5H' + b'\x1b[C' * 5 + b'\x1ba' + b'\x1b[D' * 3 + b'q')
        drain(master)
        assert 'abqcxdef' in screen.text
        assert screen.cells[1][3] == ('q', (0, 30, 46)), 'reverse mark must include typed character'
        os.write(master, b'\x1bw')
        drain(master)
        with open(src) as f:
            assert f.read() == 'abqcxdef\n123456\n'
        os.write(master, b'\x1bx')
        drain(master)
        p.wait(timeout=3)
        assert p.returncode == 0
        assert termios.tcgetattr(slave) == before
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
        os.close(master)
        os.close(slave)
print('Forward/reverse marked typing, highlighting, copy and save passed')
