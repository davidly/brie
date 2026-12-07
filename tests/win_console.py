"""Exercise the native Windows input path using a hidden console."""
import ctypes
from ctypes import wintypes as w
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time


class Key(ctypes.Structure):
    _fields_ = [
        ("down", w.BOOL), ("repeat", w.WORD), ("vk", w.WORD), ("scan", w.WORD),
        ("text", w.WORD), ("modifiers", w.DWORD),
    ]


class Input(ctypes.Structure):
    _fields_ = [("kind", w.WORD), ("key", Key)]


kernel = ctypes.WinDLL("kernel32", use_last_error=True)
kernel.AttachConsole.argtypes = [w.DWORD]
kernel.CreateFileW.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, w.LPVOID, w.DWORD, w.DWORD, w.HANDLE]
kernel.CreateFileW.restype = w.HANDLE
kernel.CloseHandle.argtypes = [w.HANDLE]
invalid_handle = ctypes.c_void_p(-1).value
kernel.GetConsoleMode.argtypes = [w.HANDLE, ctypes.POINTER(w.DWORD)]
kernel.WriteConsoleInputW.argtypes = [
    w.HANDLE, ctypes.POINTER(Input), w.DWORD, ctypes.POINTER(w.DWORD),
]


def stroke(vk, text=0, modifiers=0):
    return Input(1, Key(True, 1, vk, 0, text, modifiers))


def console_edit(executable, arguments, env, events):
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = subprocess.SW_HIDE
    process = subprocess.Popen([executable, *arguments], env=env,
                               creationflags=subprocess.CREATE_NEW_CONSOLE,
                               startupinfo=startup)
    kernel.FreeConsole()
    attached = False
    handle = invalid_handle
    try:
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline and process.poll() is None:
            if kernel.AttachConsole(process.pid):
                attached = True
                break
            time.sleep(.025)
        if not attached:
            raise RuntimeError(f"Cannot attach to Brie console, exit={process.poll()}")
        handle = kernel.CreateFileW("CONIN$", 0xC0000000, 3, None, 3, 0, None)
        if handle == invalid_handle:
            raise ctypes.WinError(ctypes.get_last_error())
        mode = w.DWORD()
        while time.monotonic() < deadline and process.poll() is None:
            if kernel.GetConsoleMode(handle, ctypes.byref(mode)) and not (mode.value & 1):
                break
            time.sleep(.025)
        else:
            raise RuntimeError(f"Brie did not enter console edit mode, exit={process.poll()}")
        records = (Input * len(events))(*events)
        written = w.DWORD()
        if not kernel.WriteConsoleInputW(handle, records, len(records), ctypes.byref(written)):
            raise ctypes.WinError(ctypes.get_last_error())
        if written.value != len(records):
            raise RuntimeError("Could not send all key events")
        if process.wait(timeout=8) != 0:
            raise RuntimeError(f"Brie failed with exit code {process.returncode}")
        if not kernel.GetConsoleMode(handle, ctypes.byref(mode)) or not (mode.value & 1):
            raise RuntimeError("Brie did not restore the console input mode")
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()
        if handle != invalid_handle:
            kernel.CloseHandle(handle)
        if attached:
            kernel.FreeConsole()


with tempfile.TemporaryDirectory(prefix="brie-console-") as temp:
    root = Path(temp)
    source = root / "日本 source.txt"
    source.write_bytes(b"hello\r\n")
    env = dict(os.environ, LOCALAPPDATA=temp)
    alt = 2
    console_edit(sys.argv[1], ["--paged", str(source)], env, [
        stroke(0x23),                              # End
        stroke(0x0D, 13),                          # Enter
        stroke(0xE7, 0xD83C), stroke(0xE7, 0xDF0D), # Unicode surrogate pair
        stroke(ord("W"), modifiers=alt),            # Brief save
        stroke(ord("X"), modifiers=alt),            # Brief exit
    ])
    assert source.read_bytes() == "hello\r\n🌍\r\n".encode()
    assert (root / "brie" / "session.state").is_file()
    console_edit(sys.argv[1], ["--paged"], env, [
        stroke(0xE7, ord("!")),                     # Unicode packet
        stroke(0x6B), stroke(0x2D),                 # Keypad Plus, Insert
        stroke(ord("W"), modifiers=alt),
        stroke(ord("X"), modifiers=alt),
    ])
    assert source.read_bytes() == "hello\r\n🌍!\r\n🌍!\r\n".encode()


    def text(value):
        return [stroke(0xE7, ord(ch)) for ch in value]

    search = root / "search.txt"
    search.write_bytes(b"one\nTwo\nthree42\none\n")
    ctrl, shift = 8, 16
    enter = stroke(0x0D, 13)
    console_edit(sys.argv[1], ["--paged", str(search)], env, [
        stroke(0x74), *text("one"), enter, *text("!"),             # F5
        stroke(0x74, modifiers=shift), *text("?"),                 # Shift+F5
        stroke(0x74, modifiers=alt), enter, *text("%"),            # Alt+F5
        stroke(0x74, modifiers=ctrl | shift), enter, *text("&"),   # Ctrl+Shift+F5
        stroke(0x74, modifiers=ctrl),                             # Ctrl+F5
        stroke(ord("S"), modifiers=ctrl), *text("two"), enter, *text("#"),
        stroke(ord("S"), modifiers=ctrl), *text("one"), stroke(0x1B), *text("+"),
        stroke(0x75, modifiers=ctrl),                             # Ctrl+F6
        stroke(0x74), *[stroke(0x08, 8) for _ in range(3)],
        *text("three[0-9]+"), enter, *text("*"),
        stroke(ord("W"), modifiers=alt), stroke(ord("X"), modifiers=alt),
    ])
    assert search.read_bytes() == b"!%one\n#+Two\n*three42\n?&one\n"
