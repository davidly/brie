"""F1 is a window-selection prefix; F12 is help without changing editing keys."""
from pathlib import Path
import tempfile
from harness import Terminal

with tempfile.TemporaryDirectory() as folder:
    files = [Path(folder) / name for name in ['one.txt', 'two.txt', 'three.txt']]
    for index, file in enumerate(files):
        file.write_text(f'FILE {index+1}\nsecond line\nthird line\n')
    with Terminal(files, 100, 30) as term:
        screen = term.screen
        term.ready()
        assert 'F12 Help' in screen.text
        term.send(b'\x1bOR\x1b[B\x1bn\x1bOR\x1b[B\x1bn') # two F3 splits, each on next buffer
        assert all(file.name in screen.text for file in files)
        term.send(b'\x1bOP') # F1
        assert 'Window: arrows / Esc' in screen.text and 'F12 Help' in screen.text
        assert 'Brief bindings' not in screen.text
        # Waiting for an arrow is not timed out by idle input polling.
        term.drain(.3)
        term.send(b'\x1b[AX') # Up selects second pane, X is inserted there
        assert 'XFILE 2' in screen.text and 'Line: 1/4  Col: 2' in screen.text
        term.send(b'\x1bOP\x1b[BY') # Down selects third pane
        assert 'YFILE 3' in screen.text and 'Line: 1/4  Col: 2' in screen.text
        term.send(b'\x1bOP\x1b[CZ') # Right wraps to first pane
        assert 'ZFILE 1' in screen.text
        term.send(b'\x1bOP\x1b[D') # Left wraps back to third pane
        assert screen.row >= 19 and 'Line: 1/4  Col: 2' in screen.text
        term.send(b'\x1ba\x1b[C\x1bOP')
        assert 'MARK-A' in screen.text
        term.send(b'\x1b') # Cancel F1 without clearing text mark
        assert 'MARK-A' in screen.text and 'Window:' not in screen.text
        term.send(b'\x1b') # Ordinary Esc still clears mark
        assert 'MARK-A' not in screen.text
        term.send(b'\x1bOPq') # An unrelated key cancels prefix, then types normally
        assert 'YFqILE 3' in screen.text and 'Window:' not in screen.text
        term.send(b'\x1b[1;3Q') # Alt+F2 zoom
        assert 'YFqILE 3' in screen.text and 'one.txt' not in screen.text
        term.send(b'\x1bOP\x1b[A') # F1+Up changes the zoomed window
        assert 'XFILE 2' in screen.text and 'three.txt' not in screen.text
        term.send(b'\x1b[24~') # F12
        assert 'Brief bindings' in screen.text and 'F12 Help' in screen.text
        term.send(b'\x1b[24~')
        assert 'XFILE 2' in screen.text and 'Brief bindings' not in screen.text
        # Enhanced Ctrl+H remains unbound, and legacy Ctrl+H remains Backspace.
        term.send(b'\x08')
        assert 'XFILE 2' not in screen.text and 'FILE 2' in screen.text
        term.send(b'\x1bw\x1b[1;3Q') # save second, unzoom
        term.send(b'\x1bOP\x1b[A\x1bw') # save first
        term.send(b'\x1bOP\x1b[D\x1bw\x1bx') # previous wraps to third, save and quit
        term.expect_exit()
        assert files[0].read_text().startswith('ZFILE 1\n')
        assert files[1].read_text().startswith('FILE 2\n')
        assert files[2].read_text().startswith('YFqILE 3\n')
    with Terminal([files[0]], 100, 24) as term:
        screen = term.screen
        term.ready()
        term.send(b'\x1bOP\x1b[B')
        assert 'Only one pane' in screen.text and 'Line: 1/4  Col: 1' in screen.text
        term.send(b'\x1bOP\x1bOP\x1b[B') # second F1 cancels, Down moves normally
        assert 'Line: 2/4  Col: 1' in screen.text
        term.send(b'\x1bx')
        term.expect_exit()
print('F1 window selection, direction/wrap, cancellation, zoom, single pane and F12 help passed')
