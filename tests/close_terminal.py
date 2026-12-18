"""F4 closes a directional neighbor, retains focus, and never discards its buffer."""
from pathlib import Path
import tempfile
from harness import Terminal

with tempfile.TemporaryDirectory() as folder:
    files = [Path(folder) / (name + '.txt') for name in ['one', 'two', 'three', 'four']]
    for name, file in zip(['ONE', 'TWO', 'THREE', 'FOUR'], files):
        file.write_text('BUF ' + name + '\nsecond line\n')
    with Terminal(files, 120, 36) as term:
        screen = term.screen
        term.ready()
        term.send(b'\x1bOR\x1b[C\x1bn\x1bOR\x1b[B\x1bn') # top-right two, bottom-right three
        term.send(b'\x1bOP\x1b[D\x1bOR\x1b[B\x1b-') # bottom-left four
        assert all(file.name in screen.text for file in files)
        term.send(b'Y\x1ba\x1b[C\x1bOS')
        assert 'Close: arrows / Esc' in screen.text and 'MARK-A' in screen.text
        term.drain(.2)
        assert 'one.txt' in screen.text, 'F4 alone must not close a pane'
        term.send(b'\x1b')
        assert 'MARK-A' in screen.text and 'Close:' not in screen.text
        term.send(b'\x1bOS\x1bOS')
        assert 'one.txt' in screen.text and 'MARK-A' in screen.text, 'second F4 cancels'
        term.send(b'\x1bOS\x1b[A') # close upper-left one; keep four focused
        assert 'one.txt' not in screen.text and 'YBUF FOUR' in screen.text
        assert 'MARK-A' in screen.text and (screen.row, screen.col) == (1, 3)
        term.send(b'\x1bOSq')
        assert 'YBqUF FOUR' in screen.text, 'unrelated key runs after cancelling F4'
        term.send(b'\x1bu')
        assert 'YBUF FOUR' in screen.text
        term.send(b'\x1bOS\x1b[A') # nothing above a full-height left pane
        assert 'No pane that way' in screen.text and all(name in screen.text for name in ['two.txt', 'three.txt', 'four.txt'])
        term.send(b'\x1bOS\x1b[D')
        assert 'No pane that way' in screen.text and 'three.txt' in screen.text, 'no wrapping or fallback for F4'
        term.send(b'\x1bOP\x1b[CX\x1ba\x1b[C') # edit two, then return to four
        assert 'XBUF TWO' in screen.text and 'MARK-A' in screen.text
        term.send(b'\x1bOP\x1b[D\x1b[1;3Q') # zoom four
        assert 'four.txt' in screen.text and 'two.txt' not in screen.text
        term.send(b'\x1bOS\x1b[C') # closes dirty two to the right in the real layout
        assert 'YBUF FOUR' in screen.text and 'Line: 1/3  Col: 3' in screen.text
        term.send(b'\x1b[1;3Q')
        assert 'two.txt' not in screen.text and 'three.txt' in screen.text
        assert (screen.row, screen.col) == (1, 3), 'renumbering must preserve the active view'
        term.send(b'\x1bw\x1b-\x1b-') # save four, switch to closed buffer two
        assert 'XBUF TWO' in screen.text and 'MARK-A' in screen.text, 'closing pane preserves dirty buffer and mark'
        term.send(b'\x03\x1bu\x1bw') # scrap still usable, undo survives closing
        assert 'XBUF TWO' not in screen.text and 'BUF TWO' in screen.text
        term.send(b'\x1bOR\x1b[B\x1bn') # create lower-left pane, then focus upper one
        term.send(b'\x1bOP\x1b[A\x1bOS\x1b[B') # F4 Down closes lower neighbor
        assert 'BUF TWO' in screen.text and 'Line: 1/3  Col: 1' in screen.text
        term.send(b'\x1bOP\x1b[C\x1bOS\x1b[D') # focus right three; close left two
        assert 'two.txt' not in screen.text and 'three.txt' in screen.text and 'four.txt' not in screen.text
        assert (screen.row, screen.col) == (1, 1)
        term.send(b'\x1bOS\x1b[C')
        assert 'Only one pane' in screen.text and 'three.txt' in screen.text
        term.send(b'\x1bx')
        term.expect_exit()
        assert files[1].read_text() == 'BUF TWO\nsecond line\n'
        assert files[3].read_text() == 'YBUF FOUR\nsecond line\n'
print('F4 all directions, cancellation, no-wrap edges, preserved focus, dirty buffers, undo and zoom passed')
