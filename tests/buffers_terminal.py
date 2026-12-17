"""Brief next/previous buffer keys preserve state and affect only the active pane."""
import fcntl
from pathlib import Path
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


def drain(fd, screen, delay=.12):
    end = time.monotonic() + delay
    while time.monotonic() < end:
        if select.select([fd], [], [], .02)[0]:
            try:
                screen.feed(os.read(fd, 65536))
            except OSError:
                break


def send(fd, screen, data):
    os.write(fd, data)
    drain(fd, screen)


with tempfile.TemporaryDirectory() as folder:
    paths = [Path(folder) / name for name in ['one.txt', 'two.txt', 'three.txt']]
    for path, text in zip(paths, ['FIRST BUFFER', 'SECOND BUFFER', 'THIRD BUFFER']):
        path.write_text(text + '\n')
    master, slave = pty.openpty()
    before = termios.tcgetattr(slave)
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 100, 0, 0))
    screen = VTScreen(100, 24)
    p = subprocess.Popen([sys.argv[1], '--paged', '--mac-option', *map(str, paths)],
                         stdin=slave, stdout=slave, stderr=slave)
    try:
        drain(master, screen, 1)
        send(master, screen, b'X\x1ba\x1b[C')
        assert 'XFIRST BUFFER' in screen.text and 'MARK-A' in screen.text
        send(master, screen, b'\x1bn')
        assert 'SECOND BUFFER' in screen.text and 'Line: 1/2  Col: 1' in screen.text
        send(master, screen, b'\x1bn')
        assert 'THIRD BUFFER' in screen.text
        send(master, screen, b'\x1bn')
        assert 'XFIRST BUFFER' in screen.text and 'MARK-A' in screen.text
        assert 'Line: 1/2  Col: 3' in screen.text, 'restore cursor and mark'
        assert screen.cells[1][2][1] == (0, 30, 46)
        # Undo history survives switching away and back; scrap is shared.
        send(master, screen, b'\x03\x1bn\x16')
        assert 'FSECOND BUFFER' in screen.text
        send(master, screen, b'\x1b-')
        assert 'XFIRST BUFFER' in screen.text
        send(master, screen, b'\x1b-')
        assert 'THIRD BUFFER' in screen.text, 'previous wraps first to last'
        # Enhanced keyboard reporting and US-layout Option symbols use the same commands.
        send(master, screen, b'\x1b[110;3u')
        assert 'XFIRST BUFFER' in screen.text
        send(master, screen, b'\x1b[45;3u')
        assert 'THIRD BUFFER' in screen.text
        send(master, screen, '˜'.encode())
        assert 'XFIRST BUFFER' in screen.text
        send(master, screen, '–'.encode())
        assert 'THIRD BUFFER' in screen.text
        send(master, screen, b'\x1bn\x1bOR\x1b[B')  # return to first; F3 split
        assert screen.text.count('one.txt') >= 2
        send(master, screen, b'\x1bn')
        assert 'one.txt' in screen.text and 'two.txt' in screen.text
        assert 'XFIRST BUFFER' in screen.text and 'FSECOND BUFFER' in screen.text
        send(master, screen, b'\x1b-')
        assert screen.text.count('one.txt') >= 2, 'cycle only the focused pane'
        send(master, screen, b'\x1bOS\x1b[A\x1bu')  # F4+Up closes other pane; undo X
        assert 'XFIRST BUFFER' not in screen.text and 'FIRST BUFFER' in screen.text
        send(master, screen, b'Z\x1bx')
        assert 'exit with 2 saved buffers modified? (Y/N/W)' in screen.text
        send(master, screen, b'N')
        assert p.poll() is None and 'exit with' not in screen.text
        assert paths[0].read_text() == 'FIRST BUFFER\n' and paths[1].read_text() == 'SECOND BUFFER\n'
        send(master, screen, b'\x11w')  # Ctrl+Q, write all and exit without Enter
        p.wait(timeout=3)
        assert p.returncode == 0 and termios.tcgetattr(slave) == before
        assert paths[0].read_text() == 'ZFIRST BUFFER\n'
        assert paths[1].read_text() == 'FSECOND BUFFER\n'
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
        os.close(master)
        os.close(slave)
    # Cycling an unnamed, single buffer must not reset its cursor or mark.
    master, slave = pty.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 100, 0, 0))
    screen = VTScreen(100, 24)
    env = dict(os.environ, HOME=os.path.join(folder, 'empty-home'),
               XDG_STATE_HOME=os.path.join(folder, 'empty-state'))
    p = subprocess.Popen([sys.argv[1]], stdin=slave, stdout=slave, stderr=slave, env=env)
    try:
        drain(master, screen, 1)
        send(master, screen, b'abc\x1ba\x1b[D\x1bn\x1b-')
        assert 'abc' in screen.text and 'MARK-A' in screen.text and 'Col: 3' in screen.text
        send(master, screen, b'\x1bxW')
        assert 'Write file:' in screen.text
        send(master, screen, b'\x1b')
        assert p.poll() is None and 'abc' in screen.text
        send(master, screen, b'\x1bxy')
        p.wait(timeout=3)
        assert p.returncode == 0
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
        os.close(master)
        os.close(slave)
print('Next/previous wrapping, cursor, marks, undo, shared scrap, splits and single-buffer behavior passed')
