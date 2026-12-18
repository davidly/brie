"""Brief next/previous buffer keys preserve state and affect only the active pane."""
from pathlib import Path
import os
import tempfile
from harness import Terminal, WINDOWS

with tempfile.TemporaryDirectory() as folder:
    paths = [Path(folder) / name for name in ['one.txt', 'two.txt', 'three.txt']]
    for path, text in zip(paths, ['FIRST BUFFER', 'SECOND BUFFER', 'THIRD BUFFER']):
        path.write_text(text + '\n')
    with Terminal(['--paged', '--mac-option', *paths], 100, 24) as term:
        screen = term.screen
        term.ready()
        term.send(b'X\x1ba\x1b[C')
        assert 'XFIRST BUFFER' in screen.text and 'MARK-A' in screen.text
        term.send(b'\x1bn')
        assert 'SECOND BUFFER' in screen.text and 'Line: 1/2  Col: 1' in screen.text
        term.send(b'\x1bn')
        assert 'THIRD BUFFER' in screen.text
        term.send(b'\x1bn')
        assert 'XFIRST BUFFER' in screen.text and 'MARK-A' in screen.text
        assert 'Line: 1/2  Col: 3' in screen.text, 'restore cursor and mark'
        assert screen.cells[1][2][1] == (0, 30, 46)
        # Undo history survives switching away and back; scrap is shared.
        term.send(b'\x03\x1bn\x16')
        assert 'FSECOND BUFFER' in screen.text
        term.send(b'\x1b-')
        assert 'XFIRST BUFFER' in screen.text
        term.send(b'\x1b-')
        assert 'THIRD BUFFER' in screen.text, 'previous wraps first to last'
        # Enhanced keyboard reporting and US-layout Option symbols use the same commands.
        term.send(b'\x1b[110;3u')
        assert 'XFIRST BUFFER' in screen.text
        term.send(b'\x1b[45;3u')
        assert 'THIRD BUFFER' in screen.text
        if not WINDOWS:  # --mac-option has no effect on native Windows key events
            term.send('˜'.encode())
            assert 'XFIRST BUFFER' in screen.text
            term.send('–'.encode())
            assert 'THIRD BUFFER' in screen.text
        term.send(b'\x1bn\x1bOR\x1b[B')  # return to first; F3 split
        assert screen.text.count('one.txt') >= 2
        term.send(b'\x1bn')
        assert 'one.txt' in screen.text and 'two.txt' in screen.text
        assert 'XFIRST BUFFER' in screen.text and 'FSECOND BUFFER' in screen.text
        term.send(b'\x1b-')
        assert screen.text.count('one.txt') >= 2, 'cycle only the focused pane'
        term.send(b'\x1bOS\x1b[A\x1bu')  # F4+Up closes other pane; undo X
        assert 'XFIRST BUFFER' not in screen.text and 'FIRST BUFFER' in screen.text
        term.send(b'Z\x1bx')
        assert 'exit with 2 saved buffers modified? (Y/N/W)' in screen.text
        term.send(b'N')
        assert term.running() and 'exit with' not in screen.text
        assert paths[0].read_text() == 'FIRST BUFFER\n' and paths[1].read_text() == 'SECOND BUFFER\n'
        term.send(b'\x11w')  # Ctrl+Q, write all and exit without Enter
        term.expect_exit()
        assert paths[0].read_text() == 'ZFIRST BUFFER\n'
        assert paths[1].read_text() == 'FSECOND BUFFER\n'
    # Cycling an unnamed, single buffer must not reset its cursor or mark.
    with Terminal([], 100, 24, state=os.path.join(folder, 'empty')) as term:
        screen = term.screen
        term.ready()
        term.send(b'abc\x1ba\x1b[D\x1bn\x1b-')
        assert 'abc' in screen.text and 'MARK-A' in screen.text and 'Col: 3' in screen.text
        term.send(b'\x1bxW')
        assert 'Write file:' in screen.text
        term.send(b'\x1b')
        assert term.running() and 'abc' in screen.text
        term.send(b'\x1bxy')
        term.expect_exit()
print('Next/previous wrapping, cursor, marks, undo, shared scrap, splits and single-buffer behavior passed')
