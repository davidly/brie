"""Small VT screen model for checking final display state across partial writes."""
import codecs
import re
import unicodedata


class VTScreen:
    def __init__(self, width, height):
        self.width, self.height = width, height
        self.row = self.col = 0
        self.style = (0, 37, 44)  # bold, foreground, background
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

    def set_style(self, values):
        bold, foreground, background = self.style
        for value in values:
            if value == 0:
                bold, foreground, background = 0, 39, 49
            elif value in (1, 22):
                bold = int(value == 1)
            elif 30 <= value <= 39:
                foreground = value
            elif 40 <= value <= 49:
                background = value
        self.style = (bold, foreground, background)

    def erase(self, row, start, end):
        for x in range(start, min(end, self.width)):
            self.cells[row][x] = (' ', self.style)

    def feed(self, data):
        self.pending += self.decoder.decode(data)
        while self.pending:
            ch = self.pending[0]
            if ch == '\x1b':
                if len(self.pending) < 2:
                    return
                if self.pending[1] == ']':  # Title or other OSC string
                    match = re.search('\x07|\x1b\\\\', self.pending)
                    if not match:
                        return
                    self.pending = self.pending[match.end():]
                    continue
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
                    self.set_style(values)
                elif command == 'J':
                    if values[0] == 0:
                        self.erase(self.row, self.col, self.width)
                    for y in range(self.row + 1 if values[0] == 0 else 0,
                                   self.row if values[0] == 1 else self.height):
                        self.erase(y, 0, self.width)
                    if values[0] == 1:
                        self.erase(self.row, 0, self.col + 1)
                elif command == 'K':
                    self.erase(self.row, self.col if values[0] == 0 else 0,
                               self.col + 1 if values[0] == 1 else self.width)
                elif command == 'X':
                    self.erase(self.row, self.col, self.col + (values[0] or 1))
                elif command in 'ABCD':
                    distance = values[0] or 1
                    if command in 'AB':
                        self.row += distance if command == 'B' else -distance
                        self.row = max(0, min(self.height - 1, self.row))
                    else:
                        self.col += distance if command == 'C' else -distance
                        self.col = max(0, min(self.width - 1, self.col))
                continue
            self.pending = self.pending[1:]
            if ch == '\r':
                self.col = 0
            elif ch == '\b':
                self.col = max(0, self.col - 1)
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
