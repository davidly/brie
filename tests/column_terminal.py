"""Verify virtual column navigation, rendering, and cross-buffer copy in a TTY."""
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
screen = VTScreen(80, 24)

def read(fd, expected=None, timeout=.15):
    data = b''
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if select.select([fd], [], [], .02)[0]:
            try:
                chunk = os.read(fd, 65536)
                screen.feed(chunk)
                data += chunk
            except OSError:
                break
        if expected is not None and expected.decode() in screen.text:
            return data
    if expected is not None:
        assert expected.decode() in screen.text, (expected, data[-2000:])
    return data


with tempfile.TemporaryDirectory() as folder:
    src = os.path.join(folder, 'source.txt')
    dst = os.path.join(folder, 'pasted.txt')
    with open(src, 'wb') as f:
        f.write(b'a\n123456\n\nxy')
    master, slave = pty.openpty()
    before = termios.tcgetattr(slave)
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 80, 0, 0))
    p = subprocess.Popen([sys.argv[1], '--paged', src, dst], stdin=slave, stdout=slave, stderr=slave)
    try:
        read(master, b'Line: 1/4  Col: 1', 3)
        os.write(master, b'\x1b[C\x1bc' + b'\x1b[C' * 3)
        data = read(master, b'Line: 1/4  Col: 5', 2) + read(master)
        assert (screen.row, screen.col) == (1, 5), 'cursor should render in virtual space'
        os.write(master, b'\x1b[B\x1b[B')
        data = read(master, b'Line: 3/4  Col: 5', 2) + read(master)
        assert (screen.row, screen.col) == (3, 5), 'empty line must preserve virtual cursor'
        assert screen.cells[3][3] == (' ', (0, 30, 46)), 'virtual columns should be highlighted'
        os.write(master, b'\x03\x1bb')
        read(master, b'Buffer number', 2)
        os.write(master, b'2\r')
        read(master)
        os.write(master, b'\x16\x1bw')
        read(master, b'Wrote ', 3)
        with open(dst, 'rb') as f:
            assert f.read() == b'    \n2345\n    '
        with open(src, 'rb') as f:
            assert f.read() == b'a\n123456\n\nxy'
        os.write(master, b'\x1bx')
        read(master)
        p.wait(timeout=3)
        assert p.returncode == 0
        assert termios.tcgetattr(slave) == before
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
        os.close(master)
        os.close(slave)
print('Virtual column navigation, highlighting, and cross-buffer paste passed')
