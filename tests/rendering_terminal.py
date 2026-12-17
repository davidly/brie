"""Protect against full-screen repaints and idle output, using real terminal I/O."""
import fcntl
import json
import os
import pty
import re
import select
import struct
import subprocess
import sys
import tempfile
import termios
import time
from vt import VTScreen

screen = VTScreen(80, 24)


def drain(fd, delay=.18):
    data = b''
    end = time.monotonic() + delay
    while time.monotonic() < end:
        if select.select([fd], [], [], .02)[0]:
            try:
                chunk = os.read(fd, 65536)
                screen.feed(chunk)
                data += chunk
            except OSError:
                break
    return data


with tempfile.TemporaryDirectory() as folder:
    file = os.path.join(folder, 'foo.txt')
    with open(file, 'w') as f:
        for i in range(80):
            f.write(f'November {i + 1}, 2025 from x64os - a line of sample text\n')
    master, slave = pty.openpty()
    before = termios.tcgetattr(slave)
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 80, 0, 0))
    p = subprocess.Popen([sys.argv[1], file], stdin=slave, stdout=slave, stderr=slave)
    try:
        data = drain(master, 1)
        assert 'foo.txt' in ''.join(c[0] for c in screen.cells[0])
        assert screen.cells[0][0][0] == '╔' and screen.cells[22][0][0] == '╚'
        assert screen.cells[1][1][0] == 'N', 'text starts inside top border'
        assert ' File  Edit ' not in screen.text, 'no menu bar'
        assert 'BRIE' in ''.join(c[0] for c in screen.cells[-1])
        assert b'\x1b[2J' not in data
        assert drain(master, .3) == b'', 'idle editor must produce no terminal writes'
        # A 24-row terminal has 21 text rows. Scroll once so neither pane edge is a file edge.
        for keys, line, col in [(b'\x1b[6~', 22, 1), (b'\x1b[1;5H' * 3, 2, 1),
                                (b'\x1b[1;5F' * 3, 22, len('November 22, 2025 from x64os - a line of sample text') + 1),
                                (b'\x1b[6;5~', 81, 1), (b'\x1b[5;5~', 1, 1)]:
            os.write(master, keys)
            drain(master)
            assert f'Line: {line}/81  Col: {col} ' in screen.text, screen.text
        initial = [row[:] for row in screen.cells]
        os.write(master, b'\x1b[C')
        ordinary = drain(master)
        assert len(ordinary) < 180, ordinary
        assert b'\x1b[2J' not in ordinary and b'November' not in ordinary
        assert screen.cells[:-1] == initial[:-1], 'plain movement must preserve all pane cells'
        os.write(master, b'\x1bc')
        drain(master)
        os.write(master, b'\x1b[C')
        selection = drain(master)
        assert len(selection) < 180, selection
        assert screen.cells[1][3][1] == (0, 30, 46)
        assert screen.cells[2] == initial[2], 'column-right must not repaint lower rows'
        assert drain(master, .3) == b'', 'selection idle must not repaint'
        os.write(master, b'\x1b[B')
        vertical = drain(master)
        assert len(vertical) < 250, vertical
        assert screen.cells[2][2][1] == (0, 30, 46)
        assert screen.cells[3] == initial[3], 'extending mark must preserve unaffected rows'
        if len(sys.argv) > 2:
            with open(sys.argv[2], 'w') as f:
                json.dump({'width': screen.width, 'height': screen.height,
                           'cells': screen.cells, 'cursor': [screen.row, screen.col]}, f)
        # Do not scroll all rows when the cursor merely crosses the screen midpoint.
        os.write(master, b'\x1b[C' * 40)
        midpoint = drain(master)
        assert screen.cells[1][1][0] == 'N', 'horizontal viewport must stay fixed until the right edge'
        assert b'\x1b[2J' not in midpoint
        # Force scrolling while marking: changed viewport is allowed, screen clears are not.
        os.write(master, b'\x1b[6~')
        scrolling = drain(master)
        assert b'\x1b[2J' not in scrolling
        # Resize while idle; the new frame must use the actual terminal dimensions.
        screen.resize(48, 12)
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 12, 48, 0, 0))
        resized = drain(master, .3)
        assert b'\x1b[2J' not in resized
        assert screen.cells[0][0][0] == '╔' and screen.cells[10][0][0] == '╚'
        assert 0 <= screen.row < 12 and 0 <= screen.col < 48
        # A tiny terminal must not emit out-of-bounds cursor addressing or scroll.
        screen.resize(2, 2)
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 2, 2, 0, 0))
        tiny = drain(master, .3)
        for row, col in re.findall(rb'\x1b\[(\d+);(\d+)H', tiny):
            assert 1 <= int(row) <= 2 and 1 <= int(col) <= 2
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
print(f'Incremental redraw passed: cursor {len(ordinary)} bytes, column-right {len(selection)} bytes, column-down {len(vertical)} bytes; idle 0 bytes')
