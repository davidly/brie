"""Unix pseudoterminal backend for harness.py."""
import fcntl
import os
import pty
import select
import struct
import subprocess
import termios


class UnixPty:
    def __init__(self, command, width, height, env, cwd):
        self.master, self.slave = pty.openpty()
        self.original = termios.tcgetattr(self.slave)
        self.resize(width, height)
        self.process = subprocess.Popen(command, stdin=self.slave, stdout=self.slave,
                                        stderr=self.slave, env=env, cwd=cwd)

    def read(self, timeout):
        if select.select([self.master], [], [], timeout)[0]:
            try:
                return os.read(self.master, 65536)
            except OSError:
                pass
        return b''

    def write(self, keys):
        os.write(self.master, keys)

    def resize(self, width, height):
        fcntl.ioctl(self.slave, termios.TIOCSWINSZ, struct.pack('HHHH', height, width, 0, 0))

    def poll(self):
        return self.process.poll()

    def restored(self):
        return termios.tcgetattr(self.slave) == self.original

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
            self.process.wait()
        os.close(self.master)
        os.close(self.slave)
