"""Exercise the Alt+E filename picker using actual terminal input and display."""
from pathlib import Path
import tempfile
from harness import Terminal

with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    for name, text in {'initial.txt': 'ORIGINAL BUFFER', 'alpha.txt': 'ALPHA CONTENT',
                       'alps.txt': 'ALPS CONTENT', 'beta.txt': 'BETA CONTENT',
                       '.hidden': 'HIDDEN CONTENT', 'space name.txt': 'SPACES CONTENT'}.items():
        (root / name).write_text(text + '\n')
    for i in range(30):
        (root / f'f{i:02}.txt').write_text(f'SCROLL FILE {i}\n')
    (root / 'sub').mkdir()
    (root / 'sub' / 'inside.txt').write_text('NESTED CONTENT\n')
    with Terminal(['--paged', 'initial.txt'], 100, 24, cwd=folder, allow_clear=False) as term:
        screen = term.screen
        term.ready()
        term.send(b'\x1be\t')
        assert 'Files:' in screen.text and 'alpha.txt' in screen.text and '.hidden' in screen.text
        assert 'sub/' in screen.text
        term.send(b'alz')
        assert 'No matching files' in screen.text
        term.send(b'\x7f')
        assert 'Files: 1/2' in screen.text and 'alpha.txt' in screen.text and 'alps.txt' in screen.text
        assert 'beta.txt' not in screen.text, 'typing should refilter the list'
        term.send(b'\x1b[B')
        assert 'Files: 2/2' in screen.text
        term.send(b'\x1b[A')
        assert 'Files: 1/2' in screen.text
        term.send(b'\x1b[B\r')
        assert 'ALPS CONTENT' in screen.text and 'Edit file:' not in screen.text
        # Repeated Tab cycles through matches; Enter opens the current choice.
        term.send(b'\x1beal\t\t\r')
        assert 'ALPS CONTENT' in screen.text
        term.send(b'\x1besub\t\r')
        assert 'inside.txt' in screen.text and 'Edit file: sub/' in screen.text
        term.send(b'\r')
        assert 'NESTED CONTENT' in screen.text
        term.send(b'\x1bespace \t\r')
        assert 'SPACES CONTENT' in screen.text
        # A long list scrolls with arrows and Page keys and can reach its last item.
        term.send(b'\x1bef\t' + b'\x1b[B' * 15)
        assert 'Files: 16/30' in screen.text and 'f15.txt' in screen.text
        term.send(b'\x1b[6~')
        assert 'Files: 28/30' in screen.text
        assert term.drain(.2) == b'', 'idle picker must not redraw'
        term.resize(60, 10)
        assert 'f27.txt' in screen.text and 'Files: 28/30' in screen.text
        term.send(b'\x1b[F\r')
        assert 'SCROLL FILE 29' in screen.text
        term.resize(100, 24)
        # Esc dismisses the list without changing typed text; Esc again cancels.
        term.send(b'\x1beal\t')
        term.send(b'\x1b')
        assert 'Files:' not in screen.text and 'Edit file: al' in screen.text
        term.send(b'\x1b')
        assert 'Edit file:' not in screen.text and 'SCROLL FILE 29' in screen.text
        # No-match completion still permits creating a new buffer by name.
        term.send(b'\x1benew.txt\t')
        assert 'No matching files' in screen.text
        term.send(b'\rHELLO\x1bw')
        assert (root / 'new.txt').read_text() == 'HELLO'
        # Missing directory is recoverable without leaving the current buffer.
        term.send(b'\x1beabsent/in\t')
        assert 'Cannot list directory' in screen.text
        term.send(b'\x1b')
        term.send(b'\x1b')
        assert 'HELLO' in screen.text
        term.send(b'\x1bx')
        term.expect_exit()
print('Alt+E completion, filtering, arrows, paging, directories, spaces and cancellation passed')
