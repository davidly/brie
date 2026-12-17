"""Repeat search accepts xterm, Kitty, and legacy shifted function keys."""
import fcntl
import os
import pty
import select
import struct
import subprocess
import sys
import tempfile
import termios
import time
from vt import VTScreen

binary = os.path.abspath(sys.argv[1])
for paged in [False, True]:
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, 'search.txt')
        original = 'one\ntwo\none\nthree\none\n'
        with open(path, 'w') as f:
            f.write(original)
        env = dict(os.environ, HOME=folder, XDG_STATE_HOME=os.path.join(folder, 'state'))
        master, slave = pty.openpty()
        before = termios.tcgetattr(slave)
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 100, 0, 0))
        screen = VTScreen(100, 24)
        process = subprocess.Popen([binary] + (['--paged'] if paged else []) + [path],
                                   stdin=slave, stdout=slave, stderr=slave, env=env)

        def drain(delay=.15):
            end = time.monotonic() + delay
            while time.monotonic() < end:
                if select.select([master], [], [], .02)[0]:
                    try:
                        screen.feed(os.read(master, 65536))
                    except OSError:
                        break

        def send(keys):
            os.write(master, keys)
            drain()

        def at(row):
            assert 'Search:' not in screen.text and 'Search backward:' not in screen.text, screen.text
            assert f'Line: {row}/6  Col: 1' in screen.text, screen.text
            assert 'Found: one' in screen.text, screen.text

        try:
            drain(1)
            send(b'\x1b[15~')  # F5 prompts, and includes the current position.
            assert 'Search:' in screen.text, screen.text
            send(b'one\r')
            at(1)
            for keys, row in [(b'\x1b[15;2~', 3),     # xterm Shift+F5
                              (b'\x1b[57368;2u', 5), # Kitty Shift+F5
                              (b'\x1b[25~', 1),      # captured Terminal.app Shift+F5: wrap
                              (b'\x1b[25~', 3),
                              (b'\x1b[31~', 5),
                              (b'\x1b[25~', 1),
                              (b'\x1b[25~', 3)]:
                send(keys)
                at(row)
            # Neither Kitty key releases nor unknown function keys repeat search.
            send(b'\x1b[57368;2:3u')
            at(3)
            send(b'\x1b[99~')
            at(3)
            # Ctrl+Shift+F5 still prompts for a reverse search.
            send(b'\x1b[15;6~')
            assert 'Search backward:' in screen.text, screen.text
            send(b'\r')
            at(1)
            # Ctrl+F5 toggles case rather than moving or opening a prompt.
            send(b'\x1b[15;5~')
            assert 'Case-insensitive search' in screen.text, screen.text
            send(b'\x1b[31~')
            at(3)
            # F5 recalls the query. Typing replaces it, but arrows enter editing mode.
            send(b'\x1b[15~')
            assert 'Search: one' in screen.text
            send(b'two\r')
            assert 'Found: two' in screen.text and 'Line: 2/6' in screen.text
            send(b'\x1b[15~\x1b[C!')
            assert 'Search: two!' in screen.text
            send(b'\x1b')  # Cancelling preserves the accepted query.
            send(b'\x1b[15~\x1b[D\x1b[D\x1b[C')
            assert screen.col == len('Search: tw') and 'Search: two' in screen.text
            send(b'\x7f\x1b[3~hree\r')
            assert 'Found: three' in screen.text and 'Line: 4/6' in screen.text
            send(b'\x1b[15~\x1b[200~one\x1b[201~\r')
            at(5)
            send(b'\x1bx')
            process.wait(timeout=3)
            assert process.returncode == 0
            assert termios.tcgetattr(slave) == before
            with open(path) as f:
                assert f.read() == original, 'repeat search must not edit the document'
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
            os.close(master)
            os.close(slave)
print('Repeat search, legacy Shift+F5, forward wrapping and reverse modifiers passed (memory/paged)')
