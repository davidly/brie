import os, pty, select, struct, subprocess, sys, tempfile, termios, time, fcntl

from vt import VTScreen
screen = VTScreen(80, 24)

def drain(fd, delay=.15):
    end = time.monotonic() + delay
    data = b''
    while time.monotonic() < end:
        if select.select([fd], [], [], .02)[0]:
            try:
                chunk = os.read(fd, 65536)
                screen.feed(chunk)
                data += chunk
            except OSError:
                break
    return data

with tempfile.TemporaryDirectory() as folder:
    file = os.path.join(folder, 'sample.cpp')
    master, slave = pty.openpty()
    before = termios.tcgetattr(slave)
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 80, 0, 0))
    p = subprocess.Popen([sys.argv[1]] + sys.argv[2:] + [file], stdin=slave, stdout=slave, stderr=slave)
    try:
        output = drain(master, 2)
        assert 'BRIE' in screen.text, output
        os.write(master, b'\x1b[200~int main() {\r\n    return 0;\r\n}\r\n\x1b[201~')
        drain(master)
        os.write(master, b'\x1bw') # Alt+W
        drain(master)
        with open(file, 'rb') as f:
            assert f.read() == b'int main() {\n    return 0;\n}\n'
        os.write(master, b'\x1bOR\x1b[B') # F3 then Down
        drain(master)
        assert screen.text.count('sample.cpp') >= 2
        os.write(master, b'\x1b[1;3Q') # Alt+F2 zoom
        drain(master)
        os.write(master, b'\x1b[24~') # F12 help
        drain(master)
        assert 'Brief bindings' in screen.text
        os.write(master, b'\r')
        drain(master)
        # Modify after saving, cancel exit, then discard explicitly.
        os.write(master, b'x')
        drain(master)
        os.write(master, b'\x1bx')
        drain(master)
        assert 'exit with 1 saved buffers modified? (Y/N/W)' in screen.text
        os.write(master, b'\x1b')
        drain(master)
        assert p.poll() is None, 'cancel should keep the editor running'
        os.write(master, b'\x1bx')
        drain(master)
        os.write(master, b'Y')
        drain(master)
        p.wait(timeout=3)
        assert p.returncode == 0
        with open(file, 'rb') as f:
            assert f.read() == b'int main() {\n    return 0;\n}\n'
        assert termios.tcgetattr(slave) == before, 'terminal settings were not restored'
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
        os.close(master)
        os.close(slave)
print('Terminal editing, saving, split, help, exit and restoration passed')
