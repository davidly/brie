"""F1 is a window-selection prefix; F12 is help without changing editing keys."""
import fcntl
import os
from pathlib import Path
import pty
import select
import struct
import subprocess
import sys
import tempfile
import termios
import time
from vt import VTScreen


def drain(fd, screen, delay=.12):
    end = time.monotonic() + delay
    while time.monotonic() < end:
        if select.select([fd], [], [], .02)[0]:
            try:
                screen.feed(os.read(fd, 65536))
            except OSError:
                break


def send(fd, screen, keys):
    os.write(fd, keys)
    drain(fd, screen)


with tempfile.TemporaryDirectory() as folder:
    files = [Path(folder) / name for name in ['one.txt', 'two.txt', 'three.txt']]
    for index, file in enumerate(files):
        file.write_text(f'FILE {index+1}\nsecond line\nthird line\n')
    master, slave = pty.openpty()
    original = termios.tcgetattr(slave)
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 30, 100, 0, 0))
    screen = VTScreen(100, 30)
    p = subprocess.Popen([sys.argv[1], *map(str, files)], stdin=slave, stdout=slave, stderr=slave)
    try:
        drain(master, screen, 1)
        assert 'F12 Help' in screen.text
        send(master, screen, b'\x1bOR\x1b[B\x1bn\x1bOR\x1b[B\x1bn') # two F3 splits, each on next buffer
        assert all(file.name in screen.text for file in files)
        send(master, screen, b'\x1bOP') # F1
        assert 'Window: arrows / Esc' in screen.text and 'F12 Help' in screen.text
        assert 'Brief bindings' not in screen.text
        # Waiting for an arrow is not timed out by idle input polling.
        drain(master, screen, .3)
        send(master, screen, b'\x1b[AX') # Up selects second pane, X is inserted there
        assert 'XFILE 2' in screen.text and 'Line: 1/4  Col: 2' in screen.text
        send(master, screen, b'\x1bOP\x1b[BY') # Down selects third pane
        assert 'YFILE 3' in screen.text and 'Line: 1/4  Col: 2' in screen.text
        send(master, screen, b'\x1bOP\x1b[CZ') # Right wraps to first pane
        assert 'ZFILE 1' in screen.text
        send(master, screen, b'\x1bOP\x1b[D') # Left wraps back to third pane
        assert screen.row >= 19 and 'Line: 1/4  Col: 2' in screen.text
        send(master, screen, b'\x1ba\x1b[C\x1bOP')
        assert 'MARK-A' in screen.text
        send(master, screen, b'\x1b') # Cancel F1 without clearing text mark
        assert 'MARK-A' in screen.text and 'Window:' not in screen.text
        send(master, screen, b'\x1b') # Ordinary Esc still clears mark
        assert 'MARK-A' not in screen.text
        send(master, screen, b'\x1bOPq') # An unrelated key cancels prefix, then types normally
        assert 'YFqILE 3' in screen.text and 'Window:' not in screen.text
        send(master, screen, b'\x1b[1;3Q') # Alt+F2 zoom
        assert 'YFqILE 3' in screen.text and 'one.txt' not in screen.text
        send(master, screen, b'\x1bOP\x1b[A') # F1+Up changes the zoomed window
        assert 'XFILE 2' in screen.text and 'three.txt' not in screen.text
        send(master, screen, b'\x1b[24~') # F12
        assert 'Brief bindings' in screen.text and 'F12 Help' in screen.text
        send(master, screen, b'\x1b[24~')
        assert 'XFILE 2' in screen.text and 'Brief bindings' not in screen.text
        # Enhanced Ctrl+H remains unbound, and legacy Ctrl+H remains Backspace.
        send(master, screen, b'\x08')
        assert 'XFILE 2' not in screen.text and 'FILE 2' in screen.text
        send(master, screen, b'\x1bw\x1b[1;3Q') # save second, unzoom
        send(master, screen, b'\x1bOP\x1b[A\x1bw') # save first
        send(master, screen, b'\x1bOP\x1b[D\x1bw\x1bx') # previous wraps to third, save and quit
        p.wait(timeout=3)
        assert p.returncode == 0
        assert files[0].read_text().startswith('ZFILE 1\n')
        assert files[1].read_text().startswith('FILE 2\n')
        assert files[2].read_text().startswith('YFqILE 3\n')
        assert termios.tcgetattr(slave) == original
    finally:
        if p.poll() is None:
            p.kill(); p.wait()
        os.close(master); os.close(slave)
    master, slave = pty.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 100, 0, 0))
    screen = VTScreen(100, 24)
    p = subprocess.Popen([sys.argv[1], str(files[0])], stdin=slave, stdout=slave, stderr=slave)
    try:
        drain(master, screen, 1)
        send(master, screen, b'\x1bOP\x1b[B')
        assert 'Only one pane' in screen.text and 'Line: 1/4  Col: 1' in screen.text
        send(master, screen, b'\x1bOP\x1bOP\x1b[B') # second F1 cancels, Down moves normally
        assert 'Line: 2/4  Col: 1' in screen.text
        send(master, screen, b'\x1bx')
        p.wait(timeout=3)
        assert p.returncode == 0
    finally:
        if p.poll() is None:
            p.kill(); p.wait()
        os.close(master); os.close(slave)
print('F1 window selection, direction/wrap, cancellation, zoom, single pane and F12 help passed')
