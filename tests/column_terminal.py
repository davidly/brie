"""Verify virtual column navigation, rendering, and cross-buffer copy in a TTY."""
import os
import tempfile
from harness import Terminal

with tempfile.TemporaryDirectory() as folder:
    src = os.path.join(folder, 'source.txt')
    dst = os.path.join(folder, 'pasted.txt')
    with open(src, 'wb') as f:
        f.write(b'a\n123456\n\nxy')
    with Terminal(['--paged', src, dst], 80, 24) as term:
        screen = term.screen
        term.ready()
        term.write(b'\x1b[C\x1bc' + b'\x1b[C' * 3)
        term.wait_for('Line: 1/4  Col: 5')
        term.drain()
        assert (screen.row, screen.col) == (1, 5), 'cursor should render in virtual space'
        term.write(b'\x1b[B\x1b[B')
        term.wait_for('Line: 3/4  Col: 5')
        term.drain()
        assert (screen.row, screen.col) == (3, 5), 'empty line must preserve virtual cursor'
        assert screen.cells[3][3] == (' ', (0, 30, 46)), 'virtual columns should be highlighted'
        term.write(b'\x03\x1bb')
        term.wait_for('Buffer number')
        term.send(b'2\r')
        term.write(b'\x16\x1bw')
        term.wait_for('Wrote ')
        with open(dst, 'rb') as f:
            assert f.read() == b'    \n2345\n    '
        with open(src, 'rb') as f:
            assert f.read() == b'a\n123456\n\nxy'
        term.send(b'\x1bx')
        term.expect_exit()
print('Virtual column navigation, highlighting, and cross-buffer paste passed')
