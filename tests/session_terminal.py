"""Brie reopens the last file and cursor when started without arguments."""
import os
import tempfile
from harness import Terminal

with tempfile.TemporaryDirectory() as folder:
    file = os.path.join(folder, 'resume.txt')
    other = os.path.join(folder, 'other.txt')
    with open(file, 'w') as f:
        f.write('first\nsecond line\nthird\n')
    with open(other, 'w') as f:
        f.write('explicit file\n')

    def launch(args, keys=b'', expected=()):
        with Terminal(args, 80, 24, state=folder, cwd='/') as term:
            term.ready()
            if keys:
                term.send(keys)
            for text in expected:
                assert text in term.screen.text, text
            term.send(b'\x1bx')
            term.expect_exit()

    launch([file], b'\x1b[B\x1b[C\x1b[C\x1b[C', ['Line: 2/', 'Col: 4'])
    launch([], expected=['resume.txt', 'Line: 2/', 'Col: 4'])
    with open(file, 'w') as f:
        f.write('x')
    launch([], expected=['resume.txt', 'Line: 1/', 'Col: 2'])
    launch([other], expected=['other.txt', 'Line: 1/', 'Col: 1'])
    os.remove(other)
    launch([], expected=['[untitled]'])
print('Session file, cursor restoration and missing-file fallback passed')
