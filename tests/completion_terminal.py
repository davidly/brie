"""Exercise the Alt+E filename picker using actual terminal input and display."""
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

screen = VTScreen(100, 24)


def drain(fd, delay=.15):
    raw = b''
    end = time.monotonic() + delay
    while time.monotonic() < end:
        if select.select([fd], [], [], .02)[0]:
            try:
                data = os.read(fd, 65536)
                screen.feed(data)
                raw += data
            except OSError:
                break
    return raw


def send(fd, data, delay=.15):
    os.write(fd, data)
    raw = drain(fd, delay)
    assert b'\x1b[2J' not in raw, 'completion must not clear the screen'
    return raw


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    for name, text in {'initial.txt': 'ORIGINAL BUFFER', 'alpha.txt': 'ALPHA CONTENT',
                       'alps.txt': 'ALPS CONTENT', 'beta.txt': 'BETA CONTENT',
                       '.hidden': 'HIDDEN CONTENT', 'space name.txt': 'SPACES CONTENT'}.items():
        (root / name).write_text(text + '\n')
    for i in range(30):
        (root / f'f{i:02}.txt').write_text(f'SCROLL FILE {i}\n')
    (root / 'sub').mkdir()
    (root / 'sub' / 'inside.txt').write_text('NESTED CONTENT\n')
    master, slave = pty.openpty()
    before = termios.tcgetattr(slave)
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 100, 0, 0))
    executable = str(Path(sys.argv[1]).resolve())
    p = subprocess.Popen([executable, '--paged', 'initial.txt'], cwd=folder,
                         stdin=slave, stdout=slave, stderr=slave)
    try:
        drain(master, 1)
        send(master, b'\x1be\t')
        assert 'Files:' in screen.text and 'alpha.txt' in screen.text and '.hidden' in screen.text
        assert 'sub/' in screen.text
        send(master, b'alz')
        assert 'No matching files' in screen.text
        send(master, b'\x7f')
        assert 'Files: 1/2' in screen.text and 'alpha.txt' in screen.text and 'alps.txt' in screen.text
        assert 'beta.txt' not in screen.text, 'typing should refilter the list'
        send(master, b'\x1b[B')
        assert 'Files: 2/2' in screen.text
        send(master, b'\x1b[A')
        assert 'Files: 1/2' in screen.text
        send(master, b'\x1b[B\r')
        assert 'ALPS CONTENT' in screen.text and 'Edit file:' not in screen.text
        # Repeated Tab cycles through matches; Enter opens the current choice.
        send(master, b'\x1beal\t\t\r')
        assert 'ALPS CONTENT' in screen.text
        send(master, b'\x1besub\t\r')
        assert 'inside.txt' in screen.text and 'Edit file: sub/' in screen.text
        send(master, b'\r')
        assert 'NESTED CONTENT' in screen.text
        send(master, b'\x1bespace \t\r')
        assert 'SPACES CONTENT' in screen.text
        # A long list scrolls with arrows and Page keys and can reach its last item.
        send(master, b'\x1bef\t' + b'\x1b[B' * 15)
        assert 'Files: 16/30' in screen.text and 'f15.txt' in screen.text
        send(master, b'\x1b[6~')
        assert 'Files: 28/30' in screen.text
        assert drain(master, .2) == b'', 'idle picker must not redraw'
        screen.resize(60, 10)
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 10, 60, 0, 0))
        drain(master)
        assert 'f27.txt' in screen.text and 'Files: 28/30' in screen.text
        send(master, b'\x1b[F\r')
        assert 'SCROLL FILE 29' in screen.text
        screen.resize(100, 24)
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 100, 0, 0))
        drain(master)
        # Esc dismisses the list without changing typed text; Esc again cancels.
        send(master, b'\x1beal\t')
        send(master, b'\x1b')
        assert 'Files:' not in screen.text and 'Edit file: al' in screen.text
        send(master, b'\x1b')
        assert 'Edit file:' not in screen.text and 'SCROLL FILE 29' in screen.text
        # No-match completion still permits creating a new buffer by name.
        send(master, b'\x1benew.txt\t')
        assert 'No matching files' in screen.text
        send(master, b'\rHELLO\x1bw')
        assert (root / 'new.txt').read_text() == 'HELLO'
        # Missing directory is recoverable without leaving the current buffer.
        send(master, b'\x1beabsent/in\t')
        assert 'Cannot list directory' in screen.text
        send(master, b'\x1b')
        send(master, b'\x1b')
        assert 'HELLO' in screen.text
        send(master, b'\x1bx')
        p.wait(timeout=3)
        assert p.returncode == 0 and termios.tcgetattr(slave) == before
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
        os.close(master)
        os.close(slave)
print('Alt+E completion, filtering, arrows, paging, directories, spaces and cancellation passed')
