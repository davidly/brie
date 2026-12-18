"""Run Brie in a pseudoterminal: a pty on macOS and Linux, ConPTY on Windows.

Tests describe keys with the byte sequences a Unix terminal sends. The Windows
backend turns them into the equivalent native key events, because Brie reads
console key records there rather than escape sequences.
"""
import os
import sys
import tempfile
import time

from vt import VTScreen

WINDOWS = os.name == 'nt'
if WINDOWS:
    from conpty import ConPty as Backend
else:
    from unix_pty import UnixPty as Backend


class Terminal:
    # ConPTY draws its own version of the screen, so the bytes Brie writes (their
    # number, and whether it clears the screen) can only be checked on Unix.
    sees_raw_output = not WINDOWS

    def __init__(self, arguments, width=80, height=24, state=None, cwd=None, allow_clear=True):
        """Start sys.argv[1]. Its session and home directories are in state,
        or in a temporary directory, so tests never change the user's session."""
        self.allow_clear = allow_clear
        self.recent = b''
        self.screen = VTScreen(width, height)
        self.temporary = None if state else tempfile.TemporaryDirectory()
        state = str(state or self.temporary.name)
        env = dict(os.environ, HOME=state, USERPROFILE=state, LOCALAPPDATA=state,
                   XDG_STATE_HOME=os.path.join(state, 'state'))
        command = [os.path.abspath(sys.argv[1]), *map(str, arguments)]
        self.backend = Backend(command, width, height, env, cwd)

    def __enter__(self):
        return self

    def __exit__(self, kind, value, trace):
        if kind:
            print('Screen at failure:\n' + self.screen.text, file=sys.stderr)
        self.backend.close()
        if self.temporary:
            self.temporary.cleanup()

    def _read(self):
        data = self.backend.read(.02)
        self.screen.feed(data)
        if self.sees_raw_output and not self.allow_clear:
            self.recent = self.recent[-3:] + data
            assert b'\x1b[2J' not in self.recent, 'must not clear the screen'
        return data

    def drain(self, delay=.15):
        """Process output for delay seconds, then until it pauses."""
        raw = b''
        start = last = time.monotonic()
        while True:
            data = self._read()
            now = time.monotonic()
            if data:
                raw += data
                last = now
            if now >= start + delay and (now >= last + .04 or now >= start + delay + 2):
                break
        return raw

    def wait_for(self, text, timeout=3):
        self.wait_until(lambda: text in self.screen.text, f'missing {text!r}', timeout)

    def wait_until(self, condition, message, timeout=3):
        deadline = time.monotonic() + timeout
        self._read()  # Output that is already pending may change the answer
        while not condition():
            assert time.monotonic() < deadline, message
            self._read()

    def ready(self):
        """Wait for the first complete frame."""
        self.wait_for('Line: ', 10)
        self.drain()

    def write(self, keys):
        self.backend.write(keys)

    def send(self, keys):
        self.write(keys)
        return self.drain()

    def resize(self, width, height):
        self.screen.resize(width, height)
        self.backend.resize(width, height)
        return self.drain(.3)

    def running(self):
        return self.backend.poll() is None

    def expect_exit(self):
        """Brie must exit successfully and restore the terminal settings."""
        deadline = time.monotonic() + 5
        while self.running():
            assert time.monotonic() < deadline, 'Brie did not exit'
            self._read()
        assert self.backend.poll() == 0, f'exit code {self.backend.poll()}'
        assert self.backend.restored(), 'terminal settings were not restored'
