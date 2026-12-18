"""Repeat search accepts xterm, Kitty, and legacy shifted function keys."""
import os
import tempfile
from harness import Terminal

for paged in [False, True]:
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, 'search.txt')
        original = 'one\ntwo\none\nthree\none\n'
        with open(path, 'w') as f:
            f.write(original)
        with Terminal((['--paged'] if paged else []) + [path], 100, 24) as term:
            screen = term.screen

            def at(row):
                assert 'Search:' not in screen.text and 'Search backward:' not in screen.text
                assert f'Line: {row}/6  Col: 1' in screen.text
                assert 'Found: one' in screen.text

            term.ready()
            term.send(b'\x1b[15~')  # F5 prompts, and includes the current position.
            assert 'Search:' in screen.text, screen.text
            term.send(b'one\r')
            at(1)
            for keys, row in [(b'\x1b[15;2~', 3),     # xterm Shift+F5
                              (b'\x1b[57368;2u', 5), # Kitty Shift+F5
                              (b'\x1b[25~', 1),      # captured Terminal.app Shift+F5: wrap
                              (b'\x1b[25~', 3),
                              (b'\x1b[31~', 5),
                              (b'\x1b[25~', 1),
                              (b'\x1b[25~', 3)]:
                term.send(keys)
                at(row)
            # Neither Kitty key releases nor unknown function keys repeat search.
            term.send(b'\x1b[57368;2:3u')
            at(3)
            term.send(b'\x1b[99~')
            at(3)
            # Ctrl+Shift+F5 still prompts for a reverse search.
            term.send(b'\x1b[15;6~')
            assert 'Search backward:' in screen.text, screen.text
            term.send(b'\r')
            at(1)
            # Ctrl+F5 toggles case rather than moving or opening a prompt.
            term.send(b'\x1b[15;5~')
            assert 'Case-insensitive search' in screen.text, screen.text
            term.send(b'\x1b[31~')
            at(3)
            # F5 recalls the query. Typing replaces it, but arrows enter editing mode.
            term.send(b'\x1b[15~')
            assert 'Search: one' in screen.text
            term.send(b'two\r')
            assert 'Found: two' in screen.text and 'Line: 2/6' in screen.text
            term.send(b'\x1b[15~\x1b[C!')
            assert 'Search: two!' in screen.text
            term.send(b'\x1b')  # Cancelling preserves the accepted query.
            term.send(b'\x1b[15~\x1b[D\x1b[D\x1b[C')
            assert screen.col == len('Search: tw') and 'Search: two' in screen.text
            term.send(b'\x7f\x1b[3~hree\r')
            assert 'Found: three' in screen.text and 'Line: 4/6' in screen.text
            term.send(b'\x1b[15~\x1b[200~one\x1b[201~\r')
            at(5)
            term.send(b'\x1bx')
            term.expect_exit()
            with open(path) as f:
                assert f.read() == original, 'repeat search must not edit the document'
print('Repeat search, legacy Shift+F5, forward wrapping and reverse modifiers passed (memory/paged)')
