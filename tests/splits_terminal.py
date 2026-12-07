"""All F3 directions, nested layout, spatial focus, merging and resize in a TTY."""
import fcntl
import os
from pathlib import Path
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


def drain(fd, screen, delay=.13):
    raw = b''
    end = time.monotonic() + delay
    while time.monotonic() < end:
        if select.select([fd], [], [], .02)[0]:
            try:
                data = os.read(fd, 65536)
                raw += data
                screen.feed(data)
            except OSError:
                break
    assert b'\x1b[2J' not in raw, 'splitting must not clear the screen'
    return raw


def send(fd, screen, keys):
    os.write(fd, keys)
    return drain(fd, screen)


def region(screen, y, x, width):
    return ''.join(c[0] for c in screen.cells[y][x:x + width])


with tempfile.TemporaryDirectory() as folder:
    files = [Path(folder) / (name + '.txt') for name in ['one', 'two', 'three', 'four', 'five']]
    for index, file in enumerate(files):
        file.write_text(f'CONTENTS {index+1}\n' + ('L' * 180 if index == 0 else '日本🌍\t' * 50 if index == 1 else 'second line') + '\n')
    master, slave = pty.openpty()
    original = termios.tcgetattr(slave)
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 36, 128, 0, 0))
    screen = VTScreen(128, 36)
    p = subprocess.Popen([sys.argv[1], '--paged', *map(str, files)], stdin=slave, stdout=slave, stderr=slave)
    try:
        drain(master, screen, 1)
        send(master, screen, b'\x1ba\x1b[C\x1bOR') # mark then F3
        assert screen.text.count('one.txt') == 1 and 'Split: arrows / Esc' in screen.text
        drain(master, screen, .2)
        send(master, screen, b'\x1b')
        assert screen.text.count('one.txt') == 1 and 'MARK-A' in screen.text
        send(master, screen, b'\x1b') # clear mark
        send(master, screen, b'\x1bOR\x1bOR')
        assert screen.text.count('one.txt') == 1, 'second F3 cancels'
        send(master, screen, b'\x1bOR\x1b[C\x1bn') # Right, second buffer
        assert 'one.txt' in region(screen, 0, 0, 64) and 'two.txt' in region(screen, 0, 64, 64)
        assert screen.col == 65 and screen.row == 1
        assert screen.cells[2][63][0] in '░▓▲▼' and screen.cells[2][64][0] == '║', 'long and Unicode text must stay inside pane borders'
        send(master, screen, b'\x1bOR\x1b[B\x1bn') # Down inside right pane
        assert 'two.txt' in region(screen, 0, 64, 64) and 'three.txt' in region(screen, 17, 64, 64)
        send(master, screen, b'\x1bOR\x1b[D\x1bn') # Left in lower-right pane
        assert 'four.txt' in region(screen, 17, 64, 32) and 'three.txt' in region(screen, 17, 96, 32)
        send(master, screen, b'\x1bOR\x1b[A\x1bn') # Up inside that new left pane
        assert 'five.txt' in region(screen, 17, 64, 32) and 'four.txt' in region(screen, 26, 64, 32)
        assert 'Line: 1/3  Col: 1' in screen.text, 'split arrows must not move the text cursor'
        send(master, screen, b'\x1bOP\x1b[B\x1bOS\x1b[A') # Focus four, close five above; four fills parent
        assert 'five.txt' not in screen.text and 'four.txt' in region(screen, 17, 64, 32)
        assert screen.row == 18 and screen.col == 65
        send(master, screen, b'\x1bOP\x1b[C') # physically right -> three
        assert screen.col == 97 and screen.row == 18
        send(master, screen, b'\x1bOP\x1b[A') # physically above -> two
        assert screen.col == 65 and screen.row == 1
        assert screen.cells[2][63][0] in '░▓▲▼' and screen.cells[2][64][0] == '║', 'long and Unicode text must stay inside pane borders'
        send(master, screen, b'\x1b[B' + b'\x1b[C' * 20) # wide characters and tabs put cursor in right half
        send(master, screen, b'\x1bOP\x1b[B')
        assert screen.col == 97 and screen.row == 18, 'spatial focus must use display columns, not code-point offsets'
        send(master, screen, b'\x1bOP\x1b[A\x1b[1;5H') # back to two, reset its cursor
        send(master, screen, b'\x1bOP\x1b[D') # physically left -> one
        assert (screen.col, screen.row) == (2, 1), 'returning to the left pane must preserve its cursor'
        send(master, screen, b'\x1b[1;3Q') # zoom one
        assert 'one.txt' in screen.text and 'two.txt' not in screen.text
        send(master, screen, b'\x1bOP\x1b[C') # zoomed navigation still uses real layout
        assert 'two.txt' in screen.text and 'one.txt' not in screen.text
        send(master, screen, b'\x1bOR\x1b[B') # split the zoomed pane in its real layout
        assert 'one.txt' in screen.text and screen.text.count('two.txt') == 2
        send(master, screen, b'\x1bOS\x1b[A') # close upper duplicate; remaining pane fills parent
        # Proportions survive resizing; pane text, borders and cursor stay in bounds.
        screen.resize(100, 28)
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 28, 100, 0, 0))
        drain(master, screen, .25)
        assert 'one.txt' in region(screen, 0, 0, 50) and 'two.txt' in region(screen, 0, 50, 50)
        assert 'four.txt' in region(screen, 13, 50, 25) and 'three.txt' in region(screen, 13, 75, 25)
        screen.resize(20, 6)
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 6, 20, 0, 0))
        raw = drain(master, screen, .25)
        raw += send(master, screen, b'\x1bOR\x1b[C') # too narrow
        assert 'Split:' not in screen.text
        for row, col in re.findall(rb'\x1b\[(\d+);(\d+)H', raw):
            assert 1 <= int(row) <= 6 and 1 <= int(col) <= 20
        screen.resize(128, 36)
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 36, 128, 0, 0))
        drain(master, screen, .25)
        assert all(name in screen.text for name in ['one.txt', 'two.txt', 'three.txt', 'four.txt'])
        assert 'five.txt' not in screen.text, 'failed split must leave layout unchanged'
        send(master, screen, b'\x1bORq') # unrelated key cancels prefix and types normally
        assert 'qCONTENTS 2' in screen.text
        send(master, screen, b'\x1bw\x1bx')
        p.wait(timeout=3)
        assert p.returncode == 0 and termios.tcgetattr(slave) == original
        assert files[1].read_text().startswith('qCONTENTS 2\n')
    finally:
        if p.poll() is None:
            p.kill(); p.wait()
        os.close(master); os.close(slave)
print('F3 all directions, cancellation, nested splits, merge, spatial navigation, zoom and resize passed')
