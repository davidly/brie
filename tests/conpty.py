"""Windows pseudoconsole (ConPTY) backend for harness.py. Needs Windows 10 2004."""
import ctypes
from ctypes import wintypes as w
import os
import queue
import re
import subprocess
import threading

ALT, CTRL, SHIFT, ENHANCED = 0x02, 0x08, 0x10, 0x100
NAVIGATION = {'Up': 0x26, 'Down': 0x28, 'Right': 0x27, 'Left': 0x25, 'Home': 0x24, 'End': 0x23,
              'Insert': 0x2D, 'Delete': 0x2E, 'PageUp': 0x21, 'PageDown': 0x22}
FINALS = dict(zip('ABCDHF', ['Up', 'Down', 'Right', 'Left', 'Home', 'End']), P=1, Q=2, R=3, S=4)
TILDES = {1: 'Home', 2: 'Insert', 3: 'Delete', 4: 'End', 5: 'PageUp', 6: 'PageDown', 15: 5, 17: 6,
          18: 7, 19: 8, 20: 9, 21: 10, 23: 11, 24: 12}
KITTY_KEYPAD = dict(enumerate(['Left', 'Right', 'Up', 'Down', 'PageUp', 'PageDown', 'Home', 'End',
                               'Insert', 'Delete'], 57417))


def record(vk, text=0, modifiers=0, down=True):
    """One key event in ConPTY's win32-input-mode encoding."""
    return f'\x1b[{vk};0;{text};{int(down)};{modifiers};1_'


def press(vk, text=0, modifiers=0):
    return record(vk, text, modifiers) + record(vk, text, modifiers, False)


def special(key, modifiers=0):
    """A navigation key by name, or a function key by number."""
    if isinstance(key, int):
        return press(0x6F + key, 0, modifiers)
    return press(NAVIGATION[key], 0, modifiers | ENHANCED)


def character(ch, modifiers=0):
    if ch in '\r\n':
        return press(0x0D, 13, modifiers)
    if ch == '\t':
        return press(0x09, 9, modifiers)
    if ch in '\x7f\b':
        return press(0x08, 8, modifiers)
    if ch < ' ':  # Ctrl+letter
        return press(ord(ch) + 64, ord(ch), modifiers | CTRL)
    if modifiers:
        return press(0xBD if ch == '-' else ord(ch.upper()), ord(ch), modifiers)
    units = ch.encode('utf-16-le')
    return ''.join(press(0xE7, int.from_bytes(units[i:i + 2], 'little'))  # VK_PACKET
                   for i in range(0, len(units), 2))


def sequence(parameters, final):
    fields = [field.split(':') for field in parameters.split(';')]
    code = int(fields[0][0] or 0)
    bits = int(fields[1][0]) - 1 if len(fields) > 1 else 0
    modifiers = (SHIFT if bits & 1 else 0) | (ALT if bits & 2 else 0) | (CTRL if bits & 4 else 0)
    if final == 'u':
        released = len(fields) > 1 and fields[1][1:] == ['3']
        if code in KITTY_KEYPAD:
            return special(KITTY_KEYPAD[code], modifiers)
        if 57364 <= code <= 57375:
            key = code - 57363
            return record(0x6F + key, 0, modifiers, False) if released else special(key, modifiers)
        if code < 57344:
            return character(chr(code), modifiers)
    elif final == '~':
        if code in (25, 31):  # Shift+F5 in some Unix terminals
            return special(5, SHIFT)
        if code in TILDES:
            return special(TILDES[code], modifiers)
        return ''  # Unix terminals may send keys Windows has no equivalent for
    elif final in FINALS:
        return special(FINALS[final], modifiers)
    raise ValueError(f'No Windows key for {parameters}{final}')


def translate(keys):
    """Convert Unix terminal input to win32-input-mode key events."""
    text, output = keys.decode(), ''
    while text:
        paste = re.match('\x1b\\[200~(.*?)\x1b\\[201~', text, re.S)
        control = re.match(r'\x1b(?:\[([0-9;:]*)|O)([@-~])', text)
        if paste:
            output += ''.join(map(character, paste.group(1).replace('\r\n', '\r')))
            text = text[paste.end():]
        elif control:
            output += sequence(control.group(1) or '', control.group(2))
            text = text[control.end():]
        elif text[0] == '\x1b' and len(text) > 1 and text[1] != '\x1b':
            output += character(text[1], ALT)
            text = text[2:]
        elif text[0] == '\x1b':
            output += press(0x1B, 27)
            text = text[1:]
        else:
            output += character(text[0])
            text = text[1:]
    return output.encode()


class StartupInfo(ctypes.Structure):
    _fields_ = [('cb', w.DWORD), ('reserved', w.LPWSTR), ('desktop', w.LPWSTR), ('title', w.LPWSTR),
                ('x', w.DWORD), ('y', w.DWORD), ('width', w.DWORD), ('height', w.DWORD),
                ('columns', w.DWORD), ('rows', w.DWORD), ('fill', w.DWORD), ('flags', w.DWORD),
                ('show', w.WORD), ('reserved_size', w.WORD), ('reserved_data', w.LPVOID),
                ('input', w.HANDLE), ('output', w.HANDLE), ('error', w.HANDLE),
                ('attributes', w.LPVOID)]


class ProcessInformation(ctypes.Structure):
    _fields_ = [('process', w.HANDLE), ('thread', w.HANDLE), ('pid', w.DWORD), ('tid', w.DWORD)]


kernel = ctypes.WinDLL('kernel32', use_last_error=True)
PSEUDOCONSOLE_ATTRIBUTE = 0x00020016
SIZE_P = ctypes.POINTER(ctypes.c_size_t)


def declare(name, *arguments, result=w.BOOL):
    function = getattr(kernel, name)
    function.argtypes, function.restype = arguments, result
    return function


create_pipe = declare('CreatePipe', w.LPHANDLE, w.LPHANDLE, w.LPVOID, w.DWORD)
read_file = declare('ReadFile', w.HANDLE, w.LPVOID, w.DWORD, w.LPDWORD, w.LPVOID)
write_file = declare('WriteFile', w.HANDLE, w.LPCVOID, w.DWORD, w.LPDWORD, w.LPVOID)
close_handle = declare('CloseHandle', w.HANDLE)
wait_for_object = declare('WaitForSingleObject', w.HANDLE, w.DWORD, result=w.DWORD)
get_exit_code = declare('GetExitCodeProcess', w.HANDLE, w.LPDWORD)
terminate_process = declare('TerminateProcess', w.HANDLE, w.UINT)
create_console = declare('CreatePseudoConsole', w._COORD, w.HANDLE, w.HANDLE, w.DWORD, w.LPHANDLE,
                         result=ctypes.c_long)
resize_console = declare('ResizePseudoConsole', w.HANDLE, w._COORD, result=ctypes.c_long)
close_console = declare('ClosePseudoConsole', w.HANDLE, result=None)
initialize_attributes = declare('InitializeProcThreadAttributeList', w.LPVOID, w.DWORD, w.DWORD, SIZE_P)
update_attribute = declare('UpdateProcThreadAttribute', w.LPVOID, w.DWORD, ctypes.c_size_t, w.HANDLE,
                           ctypes.c_size_t, w.LPVOID, SIZE_P)
delete_attributes = declare('DeleteProcThreadAttributeList', w.LPVOID, result=None)
create_process = declare('CreateProcessW', w.LPCWSTR, w.LPWSTR, w.LPVOID, w.LPVOID, w.BOOL, w.DWORD,
                         w.LPVOID, w.LPCWSTR, ctypes.POINTER(StartupInfo), ctypes.POINTER(ProcessInformation))


def check(result):
    if not result:
        raise ctypes.WinError(ctypes.get_last_error())


def check_hresult(result):
    if result < 0:
        raise OSError(f'Pseudoconsole error {result & 0xffffffff:#x}')


class ConPty:
    def __init__(self, command, width, height, env, cwd):
        console_input, self.input, self.output, console_output = (w.HANDLE() for _ in range(4))
        check(create_pipe(ctypes.byref(console_input), ctypes.byref(self.input), None, 0))
        check(create_pipe(ctypes.byref(self.output), ctypes.byref(console_output), None, 0))
        self.console = w.HANDLE()
        check_hresult(create_console(w._COORD(width, height), console_input, console_output, 0,
                                     ctypes.byref(self.console)))
        close_handle(console_input)
        close_handle(console_output)
        self.chunks = queue.Queue()
        self.reader = threading.Thread(target=self._pump, daemon=True)
        self.reader.start()
        self.process = None
        try:
            self._start(command, env, cwd)
        except BaseException:
            self.close()
            raise

    def _start(self, command, env, cwd):
        size = ctypes.c_size_t()
        initialize_attributes(None, 1, 0, ctypes.byref(size))
        attributes = ctypes.create_string_buffer(size.value)
        check(initialize_attributes(attributes, 1, 0, ctypes.byref(size)))
        try:
            check(update_attribute(attributes, 0, PSEUDOCONSOLE_ATTRIBUTE, self.console,
                                   ctypes.sizeof(w.HANDLE), None, None))
            invalid = w.HANDLE(-1)
            # Explicit invalid handles stop the child from using our redirected
            # output (as under CTest) in place of the pseudoconsole.
            startup = StartupInfo(cb=ctypes.sizeof(StartupInfo), flags=subprocess.STARTF_USESTDHANDLES,
                                  input=invalid, output=invalid, error=invalid,
                                  attributes=ctypes.cast(attributes, w.LPVOID))
            block = ctypes.create_unicode_buffer(
                ''.join(f'{key}={env[key]}\0' for key in sorted(env, key=str.upper)) + '\0')
            line = ctypes.create_unicode_buffer(subprocess.list2cmdline(command))
            information = ProcessInformation()
            check(create_process(None, line, None, None, False,
                                 0x00080000 | 0x00000400,  # EXTENDED_STARTUPINFO, UNICODE_ENVIRONMENT
                                 block, os.path.abspath(cwd) if cwd else None,
                                 ctypes.byref(startup), ctypes.byref(information)))
        finally:
            delete_attributes(attributes)
        close_handle(information.thread)
        self.process = information.process

    def _pump(self):
        buffer = ctypes.create_string_buffer(65536)
        count = w.DWORD()
        while read_file(self.output, buffer, len(buffer), ctypes.byref(count), None) and count.value:
            data = buffer.raw[:count.value]
            if b'\x1b[c' in data:  # Newer versions wait for a reply to this query
                self._write(b'\x1b[?61c')
            self.chunks.put(data)

    def _write(self, data):
        count = w.DWORD()
        while data:
            check(write_file(self.input, data, len(data), ctypes.byref(count), None))
            data = data[count.value:]

    def read(self, timeout):
        try:
            return self.chunks.get(timeout=timeout)
        except queue.Empty:
            return b''

    def write(self, keys):
        self._write(translate(keys))

    def resize(self, width, height):
        check_hresult(resize_console(self.console, w._COORD(width, height)))

    def poll(self):
        if wait_for_object(self.process, 0):
            return None
        code = w.DWORD()
        check(get_exit_code(self.process, ctypes.byref(code)))
        return code.value

    def restored(self):
        return True  # win_console.py checks console modes; they cannot be read from here

    def close(self):
        if self.process:
            if self.poll() is None:
                terminate_process(self.process, 1)
                wait_for_object(self.process, 5000)
            close_handle(self.process)
        close_console(self.console)  # Ends the reader, which must still be draining output
        self.reader.join(5)
        close_handle(self.input)
        close_handle(self.output)
