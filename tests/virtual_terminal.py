"""Verify Brief-style virtual space without a mark in a TTY."""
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
    with open(src, 'wb') as f:
        f.write(b'ab\n\nlonger')
    master, slave = pty.openpty()
    before = termios.tcgetattr(slave)
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 80, 0, 0))
    env = dict(os.environ, XDG_STATE_HOME=os.path.join(folder, 'state'))
    p = subprocess.Popen([sys.argv[1], src], stdin=slave, stdout=slave, stderr=slave, env=env)
    try:
        read(master, b'Line: 1/3  Col: 1', 3)
        os.write(master, b'\x1b[57422;5u')  # Ctrl+keypad Page Down
        read(master, b'Line: 3/3  Col: 7', 2)
        os.write(master, b'\x1b[57421;5u')
        read(master, b'Line: 1/3  Col: 1', 2)
        # Kitty keypad arrows must move the cursor without inserting private-use text.
        for code, row, col in [(57418, 1, 2), (57420, 2, 2), (57419, 1, 2), (57417, 1, 1)]:
            os.write(master, f'\x1b[{code}u'.encode())
            read(master, f'Line: {row}/3  Col: {col}'.encode(), 2)
        os.write(master, b'\x1b[C' * 5)
        read(master, b'Line: 1/3  Col: 6', 2); read(master)
        assert (screen.row, screen.col) == (1, 6), 'cursor should render past the end of the line'
        os.write(master, b'\x1b[B')
        read(master, b'Line: 2/3  Col: 6', 2); read(master)
        assert (screen.row, screen.col) == (2, 6), 'empty line must keep the virtual column'
        os.write(master, b'\x1b[A\x7f')
        read(master, b'Line: 1/3  Col: 5', 2)
        os.write(master, b'\x1bw')
        read(master, b'Wrote ', 3)
        with open(src, 'rb') as f:
            assert f.read() == b'ab\n\nlonger', 'navigation and backspace must not change the file'
        os.write(master, b'x\x1bw')
        read(master, b'Line: 1/3  Col: 6', 2)
        read(master, b'Wrote ', 3)
        with open(src, 'rb') as f:
            assert f.read() == b'ab  x\n\nlonger', 'typing past the end pads with spaces'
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
print('Virtual space navigation, backspace and padded typing passed')
