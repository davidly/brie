"""Exercise paged editing and cross-buffer scrap through a real terminal."""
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
screen = VTScreen(100, 24)

def output(fd, until=None, timeout=.2):
    data = b''
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if select.select([fd], [], [], .02)[0]:
            try:
                chunk = os.read(fd, 65536)
                screen.feed(chunk)
                data += chunk
            except OSError:
                break
        if until is not None and until.decode() in screen.text:
            return data
    if until is not None:
        raise AssertionError(f'Missing {until!r}: {data[-2000:]!r}')
    return data


with tempfile.TemporaryDirectory() as folder:
    log = os.path.join(folder, 'long.log')
    dest = os.path.join(folder, 'excerpt.txt')
    length = 8 * 1024 * 1024
    with open(log, 'wb') as f:
        f.write(b'x' * length + b'\nEND\n')
    master, slave = pty.openpty()
    before = termios.tcgetattr(slave)
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 100, 0, 0))
    process = subprocess.Popen([sys.argv[1], '--page-threshold', '1', log, dest],
                               stdin=slave, stdout=slave, stderr=slave)
    try:
        output(master, b'PAGED', 8)
        # An 8 MiB line must not be rendered or decoded as one in-memory string.
        os.write(master, b'\x1b[F')  # End of the huge first line
        output(master)
        os.write(master, b'TAIL')
        output(master)
        os.write(master, b'\x1bw')
        output(master, b'Wrote ', 5)
        with open(log, 'rb') as f:
            f.seek(length)
            assert f.read() == b'TAIL\nEND\n'
        # Cancel a streaming search. The buffer and cursor remain usable.
        os.write(master, b'\x1bs')
        output(master, b'Search: ', 2)
        os.write(master, b'not-present\r\x1b')
        output(master, b'Operation cancelled', 3)
        # Search the other line and copy it to the shared internal scrap.
        os.write(master, b'\x1bs')
        output(master, b'Search: ', 2)
        os.write(master, b'\x7f' * len('not-present') + b'END\r')
        output(master, b'Found: END', 3)
        os.write(master, b'\x03')
        output(master, b'Copied to scrap', 2)
        os.write(master, b'\x1bb')
        output(master, b'Buffer number', 2)
        os.write(master, b'2\r')
        output(master)
        os.write(master, b'\x16\x1bw')
        output(master, b'Wrote ', 3)
        with open(dest, 'rb') as f:
            assert f.read() == b'END\n'
        os.write(master, b'\x1bx')
        output(master)
        process.wait(timeout=3)
        assert process.returncode == 0
        assert termios.tcgetattr(slave) == before
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()
        os.close(master)
        os.close(slave)
print('Long-line editing, paged save, search cancellation and cross-buffer scrap passed')
