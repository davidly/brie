import os
import sys
import tempfile
from harness import Terminal

with tempfile.TemporaryDirectory() as folder:
    file = os.path.join(folder, 'sample.cpp')
    with Terminal(sys.argv[2:] + [file], 80, 24) as term:
        screen = term.screen
        term.ready()
        assert 'BRIE' in screen.text
        term.send(b'\x1b[200~int main() {\r\n    return 0;\r\n}\r\n\x1b[201~')
        term.send(b'\x1bw') # Alt+W
        with open(file, 'rb') as f:
            assert f.read() == b'int main() {\n    return 0;\n}\n'
        term.send(b'\x1bOR\x1b[B') # F3 then Down
        assert screen.text.count('sample.cpp') >= 2
        term.send(b'\x1b[1;3Q') # Alt+F2 zoom
        term.send(b'\x1b[24~') # F12 help
        assert 'Brief bindings' in screen.text
        term.send(b'\r')
        # Modify after saving, cancel exit, then discard explicitly.
        term.send(b'x')
        term.send(b'\x1bx')
        assert 'exit with 1 saved buffers modified? (Y/N/W)' in screen.text
        term.send(b'\x1b')
        assert term.running(), 'cancel should keep the editor running'
        term.send(b'\x1bx')
        term.send(b'Y')
        term.expect_exit()
        with open(file, 'rb') as f:
            assert f.read() == b'int main() {\n    return 0;\n}\n'
print('Terminal editing, saving, split, help, exit and restoration passed')
