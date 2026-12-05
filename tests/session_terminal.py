import os, pty, select, struct, subprocess, sys, tempfile, termios, time, fcntl
from vt import VTScreen

binary = os.path.abspath(sys.argv[1])
with tempfile.TemporaryDirectory() as folder:
    env = dict(os.environ, HOME=folder, XDG_STATE_HOME=os.path.join(folder, "state"))
    file = os.path.join(folder, 'resume.txt')
    other = os.path.join(folder, 'other.txt')
    with open(file, 'w') as f:
        f.write('first\nsecond line\nthird\n')
    with open(other, 'w') as f:
        f.write('explicit file\n')

    def launch(args, keys=b'', expected=None):
        master, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 24, 80, 0, 0))
        screen = VTScreen(80, 24)
        process = subprocess.Popen([binary] + args, stdin=slave, stdout=slave,
                                   stderr=slave, env=env, cwd='/')
        def drain():
            end = time.monotonic() + .4
            while time.monotonic() < end:
                if select.select([master], [], [], .02)[0]:
                    try:
                        screen.feed(os.read(master, 65536))
                    except OSError:
                        break
        try:
            drain()
            if keys:
                os.write(master, keys)
                drain()
            if expected:
                for text in expected:
                    assert text in screen.text, screen.text
            os.write(master, b'\x1bx')
            drain()
            process.wait(timeout=3)
            assert process.returncode == 0
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
            os.close(master)
            os.close(slave)

    launch([file], b'\x1b[B\x1b[C\x1b[C\x1b[C', ['Line: 2/', 'Col: 4'])
    launch([], expected=['resume.txt', 'Line: 2/', 'Col: 4'])
    with open(file, 'w') as f:
        f.write('x')
    launch([], expected=['resume.txt', 'Line: 1/', 'Col: 2'])
    launch([other], expected=['other.txt', 'Line: 1/', 'Col: 1'])
    os.remove(other)
    launch([], expected=['[untitled]'])
