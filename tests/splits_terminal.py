"""All F3 directions, nested layout, spatial focus, merging and resize in a TTY."""
from pathlib import Path
import re
import tempfile
from harness import Terminal


def region(screen, y, x, width):
    return ''.join(c[0] for c in screen.cells[y][x:x + width])


with tempfile.TemporaryDirectory() as folder:
    files = [Path(folder) / (name + '.txt') for name in ['one', 'two', 'three', 'four', 'five']]
    for index, file in enumerate(files):
        file.write_text(f'CONTENTS {index+1}\n' + ('L' * 180 if index == 0 else '日本🌍\t' * 50 if index == 1 else 'second line') + '\n', encoding='utf-8')
    with Terminal(['--paged', *files], 128, 36, allow_clear=False) as term:
        screen = term.screen
        term.ready()
        term.send(b'\x1ba\x1b[C\x1bOR') # mark then F3
        assert screen.text.count('one.txt') == 1 and 'Split: arrows / Esc' in screen.text
        term.drain(.2)
        term.send(b'\x1b')
        assert screen.text.count('one.txt') == 1 and 'MARK-A' in screen.text
        term.send(b'\x1b') # clear mark
        term.send(b'\x1bOR\x1bOR')
        assert screen.text.count('one.txt') == 1, 'second F3 cancels'
        term.send(b'\x1bOR\x1b[C\x1bn') # Right, second buffer
        assert 'one.txt' in region(screen, 0, 0, 64) and 'two.txt' in region(screen, 0, 64, 64)
        assert screen.col == 65 and screen.row == 1
        assert screen.cells[2][63][0] in '░▓▲▼' and screen.cells[2][64][0] == '║', 'long and Unicode text must stay inside pane borders'
        term.send(b'\x1bOR\x1b[B\x1bn') # Down inside right pane
        assert 'two.txt' in region(screen, 0, 64, 64) and 'three.txt' in region(screen, 17, 64, 64)
        term.send(b'\x1bOR\x1b[D\x1bn') # Left in lower-right pane
        assert 'four.txt' in region(screen, 17, 64, 32) and 'three.txt' in region(screen, 17, 96, 32)
        term.send(b'\x1bOR\x1b[A\x1bn') # Up inside that new left pane
        assert 'five.txt' in region(screen, 17, 64, 32) and 'four.txt' in region(screen, 26, 64, 32)
        assert 'Line: 1/3  Col: 1' in screen.text, 'split arrows must not move the text cursor'
        term.send(b'\x1bOP\x1b[B\x1bOS\x1b[A') # Focus four, close five above; four fills parent
        assert 'five.txt' not in screen.text and 'four.txt' in region(screen, 17, 64, 32)
        assert screen.row == 18 and screen.col == 65
        term.send(b'\x1bOP\x1b[C') # physically right -> three
        assert screen.col == 97 and screen.row == 18
        term.send(b'\x1bOP\x1b[A') # physically above -> two
        assert screen.col == 65 and screen.row == 1
        assert screen.cells[2][63][0] in '░▓▲▼' and screen.cells[2][64][0] == '║', 'long and Unicode text must stay inside pane borders'
        term.send(b'\x1b[B' + b'\x1b[C' * 20) # wide characters and tabs put cursor in right half
        term.send(b'\x1bOP\x1b[B')
        assert screen.col == 97 and screen.row == 18, 'spatial focus must use display columns, not code-point offsets'
        term.send(b'\x1bOP\x1b[A\x1b[1;5H') # back to two, reset its cursor
        term.send(b'\x1bOP\x1b[D') # physically left -> one
        assert (screen.col, screen.row) == (2, 1), 'returning to the left pane must preserve its cursor'
        term.send(b'\x1b[1;3Q') # zoom one
        assert 'one.txt' in screen.text and 'two.txt' not in screen.text
        term.send(b'\x1bOP\x1b[C') # zoomed navigation still uses real layout
        assert 'two.txt' in screen.text and 'one.txt' not in screen.text
        term.send(b'\x1bOR\x1b[B') # split the zoomed pane in its real layout
        assert 'one.txt' in screen.text and screen.text.count('two.txt') == 2
        term.send(b'\x1bOS\x1b[A') # close upper duplicate; remaining pane fills parent
        # Proportions survive resizing; pane text, borders and cursor stay in bounds.
        term.resize(100, 28)
        assert 'one.txt' in region(screen, 0, 0, 50) and 'two.txt' in region(screen, 0, 50, 50)
        assert 'four.txt' in region(screen, 13, 50, 25) and 'three.txt' in region(screen, 13, 75, 25)
        raw = term.resize(20, 6)
        raw += term.send(b'\x1bOR\x1b[C') # too narrow
        assert 'Split:' not in screen.text
        for row, col in re.findall(rb'\x1b\[(\d+);(\d+)H', raw if term.sees_raw_output else b''):
            assert 1 <= int(row) <= 6 and 1 <= int(col) <= 20
        term.resize(128, 36)
        assert all(name in screen.text for name in ['one.txt', 'two.txt', 'three.txt', 'four.txt'])
        assert 'five.txt' not in screen.text, 'failed split must leave layout unchanged'
        term.send(b'\x1bORq') # unrelated key cancels prefix and types normally
        assert 'qCONTENTS 2' in screen.text
        term.send(b'\x1bw\x1bx')
        term.expect_exit()
        assert files[1].read_text(encoding='utf-8').startswith('qCONTENTS 2\n')
print('F3 all directions, cancellation, nested splits, merge, spatial navigation, zoom and resize passed')
