"""Protect against full-screen repaints and idle output, using real terminal I/O."""
import json
import os
import re
import sys
import tempfile
from harness import Terminal

with tempfile.TemporaryDirectory() as folder:
    file = os.path.join(folder, 'foo.txt')
    with open(file, 'w') as f:
        for i in range(80):
            f.write(f'November {i + 1}, 2025 from x64os - a line of sample text\n')
    with Terminal([file], 80, 24, allow_clear=False) as term:
        screen = term.screen
        term.ready()
        assert 'foo.txt' in ''.join(c[0] for c in screen.cells[0])
        assert screen.cells[0][0][0] == '╔' and screen.cells[22][0][0] == '╚'
        assert screen.cells[1][1][0] == 'N', 'text starts inside top border'
        assert ' File  Edit ' not in screen.text, 'no menu bar'
        assert 'BRIE' in ''.join(c[0] for c in screen.cells[-1])
        assert term.drain(.3) == b'', 'idle editor must produce no terminal writes'
        # A 24-row terminal has 21 text rows. Scroll once so neither pane edge is a file edge.
        for keys, line, col in [(b'\x1b[6~', 22, 1), (b'\x1b[1;5H' * 3, 2, 1),
                                (b'\x1b[1;5F' * 3, 22, len('November 22, 2025 from x64os - a line of sample text') + 1),
                                (b'\x1b[6;5~', 81, 1), (b'\x1b[5;5~', 1, 1)]:
            term.send(keys)
            assert f'Line: {line}/81  Col: {col} ' in screen.text, screen.text
        initial = [row[:] for row in screen.cells]
        ordinary = term.send(b'\x1b[C')
        assert len(ordinary) < 180 or not term.sees_raw_output, ordinary
        assert b'November' not in ordinary
        assert screen.cells[:-1] == initial[:-1], 'plain movement must preserve all pane cells'
        term.send(b'\x1bc')
        selection = term.send(b'\x1b[C')
        assert len(selection) < 180 or not term.sees_raw_output, selection
        assert screen.cells[1][3][1] == (0, 30, 46)
        assert screen.cells[2] == initial[2], 'column-right must not repaint lower rows'
        assert term.drain(.3) == b'', 'selection idle must not repaint'
        vertical = term.send(b'\x1b[B')
        assert len(vertical) < 250 or not term.sees_raw_output, vertical
        assert screen.cells[2][2][1] == (0, 30, 46)
        assert screen.cells[3] == initial[3], 'extending mark must preserve unaffected rows'
        if len(sys.argv) > 2:
            with open(sys.argv[2], 'w') as f:
                json.dump({'width': screen.width, 'height': screen.height,
                           'cells': screen.cells, 'cursor': [screen.row, screen.col]}, f)
        # Do not scroll all rows when the cursor merely crosses the screen midpoint.
        term.send(b'\x1b[C' * 40)
        assert screen.cells[1][1][0] == 'N', 'horizontal viewport must stay fixed until the right edge'
        # Force scrolling while marking: changed viewport is allowed, screen clears are not.
        term.send(b'\x1b[6~')
        # Resize while idle; the new frame must use the actual terminal dimensions.
        term.resize(48, 12)
        assert screen.cells[0][0][0] == '╔' and screen.cells[10][0][0] == '╚'
        assert 0 <= screen.row < 12 and 0 <= screen.col < 48
        # A tiny terminal must not emit out-of-bounds cursor addressing or scroll.
        tiny = term.resize(2, 2)
        for row, col in re.findall(rb'\x1b\[(\d+);(\d+)H', tiny if term.sees_raw_output else b''):
            assert 1 <= int(row) <= 2 and 1 <= int(col) <= 2
        term.send(b'\x1bx')
        term.expect_exit()
print(f'Incremental redraw passed: cursor {len(ordinary)} bytes, column-right {len(selection)} bytes, column-down {len(vertical)} bytes; idle 0 bytes')
