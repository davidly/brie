"""Small VT screen model for checking final display state across partial writes."""
import codecs
import re
import unicodedata


class VTScreen:
    def __init__(self, width, height):
        self.width, self.height = width, height
        self.row = self.col = 0
        self.style = (0, 37, 44)
        self.cells = [[(' ', self.style) for _ in range(width)] for _ in range(height)]
        self.pending = ''
        self.decoder = codecs.getincrementaldecoder('utf-8')('replace')

    @property
    def text(self):
        return '\n'.join(''.join(c[0] for c in row) for row in self.cells)

    def resize(self, width, height):
        self.cells = [row[:width] + [(' ', self.style)] * max(0, width - len(row))
                      for row in self.cells[:height]]
        self.cells += [[(' ', self.style) for _ in range(width)] for _ in range(max(0, height - len(self.cells)))]
        self.width, self.height = width, height

    def feed(self, data):
        self.pending += self.decoder.decode(data)
        while self.pending:
            ch = self.pending[0]
            if ch == '\x1b':
                if len(self.pending) < 2:
                    return
                if self.pending[1] != '[':
                    self.pending = self.pending[2:]
                    continue
                match = re.match(r'\x1b\[([0-?]*)([ -/]*)([@-~])', self.pending)
                if not match:
                    return
                args, intermediate, command = match.groups()
                self.pending = self.pending[match.end():]
                if args.startswith(('?', '>', '<', '=')) or intermediate:
                    continue
                values = [int(v or '0') for v in args.split(';')] if args else [0]
                if command in 'Hf':
                    self.row = max(0, min(self.height - 1, (values[0] or 1) - 1))
                    self.col = max(0, min(self.width - 1, (values[1] if len(values) > 1 else 1) - 1))
                elif command == 'm':
                    self.style = tuple(values)
                elif command == 'J' and values[0] == 2:
                    self.cells = [[(' ', self.style) for _ in range(self.width)] for _ in range(self.height)]
                elif command == 'K':
                    for x in range(self.col, self.width):
                        self.cells[self.row][x] = (' ', self.style)
                continue
            self.pending = self.pending[1:]
            if ch == '\r':
                self.col = 0
            elif ch == '\n':
                self.row = min(self.height - 1, self.row + 1)
            elif ch >= ' ':
                if unicodedata.combining(ch):
                    if self.col:
                        glyph, style = self.cells[self.row][self.col - 1]
                        self.cells[self.row][self.col - 1] = (glyph + ch, style)
                    continue
                width = 2 if unicodedata.east_asian_width(ch) in ('W', 'F') else 1
                self.cells[self.row][self.col] = (ch, self.style)
                if width == 2 and self.col + 1 < self.width:
                    self.cells[self.row][self.col + 1] = ('', self.style)
                self.col = min(self.width - 1, self.col + width)
