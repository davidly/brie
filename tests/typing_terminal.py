"""Typing at either end of a mark preserves text, highlighting and scrap contents."""
import os
import tempfile
from harness import Terminal

with tempfile.TemporaryDirectory() as folder:
    src = os.path.join(folder, 'source.txt')
    dest = os.path.join(folder, 'scrap.txt')
    with open(src, 'w') as f:
        f.write('abcdef\n123456\n')
    with Terminal(['--paged', src, dest], 100, 24) as term:
        screen = term.screen
        term.ready()
        term.send(b'\x1ba' + b'\x1b[C' * 3 + b'x')
        assert 'abcxdef' in screen.text
        assert screen.cells[1][4] == ('x', (0, 30, 46)), 'new character must remain highlighted'
        assert 'MARK-A' in screen.text
        term.send(b'\x03\x1bb')
        term.send(b'2\r')
        term.send(b'\x16\x1bw')
        with open(dest) as f:
            assert f.read() == 'abcx', 'copy after typing must include existing and inserted text'
        term.send(b'\x1bb')
        term.send(b'1\r')
        term.send(b'\x1b[1;5H' + b'\x1b[C' * 5 + b'\x1ba' + b'\x1b[D' * 3 + b'q')
        assert 'abqcxdef' in screen.text
        assert screen.cells[1][3] == ('q', (0, 30, 46)), 'reverse mark must include typed character'
        term.send(b'\x1bw')
        with open(src) as f:
            assert f.read() == 'abqcxdef\n123456\n'
        term.send(b'\x1bx')
        term.expect_exit()
print('Forward/reverse marked typing, highlighting, copy and save passed')
