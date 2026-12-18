"""Exercise paged editing and cross-buffer scrap through a real terminal."""
import os
import tempfile
from harness import Terminal

with tempfile.TemporaryDirectory() as folder:
    log = os.path.join(folder, 'long.log')
    dest = os.path.join(folder, 'excerpt.txt')
    length = 8 * 1024 * 1024
    with open(log, 'wb') as f:
        f.write(b'x' * length + b'\nEND\n')
    with Terminal(['--page-threshold', '1', log, dest], 100, 24) as term:
        term.wait_for('PAGED', 10)
        # An 8 MiB line must not be rendered or decoded as one in-memory string.
        term.send(b'\x1b[F')  # End of the huge first line
        term.send(b'TAIL')
        term.write(b'\x1bw')
        term.wait_for('Wrote ', 5)
        with open(log, 'rb') as f:
            f.seek(length)
            assert f.read() == b'TAIL\nEND\n'
        # Cancel a streaming search. The buffer and cursor remain usable.
        term.write(b'\x1bs')
        term.wait_for('Search: ')
        term.write(b'not-present\r\x1b')
        term.wait_for('Operation cancelled')
        # Search the other line and copy it to the shared internal scrap.
        term.write(b'\x1bs')
        term.wait_for('Search: ')
        term.write(b'\x7f' * len('not-present') + b'END\r')
        term.wait_for('Found: END')
        term.write(b'\x03')
        term.wait_for('Copied to scrap')
        term.write(b'\x1bb')
        term.wait_for('Buffer number')
        term.send(b'2\r')
        term.write(b'\x16\x1bw')
        term.wait_for('Wrote ')
        with open(dest, 'rb') as f:
            assert f.read() == b'END\n'
        term.send(b'\x1bx')
        term.expect_exit()
print('Long-line editing, paged save, search cancellation and cross-buffer scrap passed')
