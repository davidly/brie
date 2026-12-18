"""Verify Brief-style virtual space without a mark in a TTY."""
import os
import tempfile
from harness import Terminal

with tempfile.TemporaryDirectory() as folder:
    src = os.path.join(folder, 'source.txt')
    with open(src, 'wb') as f:
        f.write(b'ab\n\nlonger')
    with Terminal([src], 80, 24) as term:
        screen = term.screen
        term.ready()
        term.write(b'\x1b[57422;5u')  # Ctrl+keypad Page Down
        term.wait_for('Line: 3/3  Col: 7')
        term.write(b'\x1b[57421;5u')
        term.wait_for('Line: 1/3  Col: 1')
        # Kitty keypad arrows must move the cursor without inserting private-use text.
        for code, row, col in [(57418, 1, 2), (57420, 2, 2), (57419, 1, 2), (57417, 1, 1)]:
            term.write(f'\x1b[{code}u'.encode())
            term.wait_for(f'Line: {row}/3  Col: {col}')
        term.write(b'\x1b[C' * 5)
        term.wait_for('Line: 1/3  Col: 6'); term.drain()
        assert (screen.row, screen.col) == (1, 6), 'cursor should render past the end of the line'
        term.write(b'\x1b[B')
        term.wait_for('Line: 2/3  Col: 6'); term.drain()
        assert (screen.row, screen.col) == (2, 6), 'empty line must keep the virtual column'
        term.write(b'\x1b[A\x7f')
        term.wait_for('Line: 1/3  Col: 5')
        term.write(b'\x1bw')
        term.wait_for('Wrote ')
        with open(src, 'rb') as f:
            assert f.read() == b'ab\n\nlonger', 'navigation and backspace must not change the file'
        term.write(b'x\x1bw')
        term.wait_for('Line: 1/3  Col: 6')
        # The message from the first save may still be showing; the title is not ambiguous.
        term.wait_until(lambda: 'source.txt *' not in screen.text, 'second save did not finish')
        with open(src, 'rb') as f:
            assert f.read() == b'ab  x\n\nlonger', 'typing past the end pads with spaces'
        term.send(b'\x1bx')
        term.expect_exit()
print('Virtual space navigation, backspace and padded typing passed')
