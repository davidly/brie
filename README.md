# Brie

A small C++17 terminal programming editor inspired by DOS Brief and SlickEdit's
Brief bindings. Insert mode is the default. The screen uses a blue editing area,
double-line pane borders with centered filenames, a compact gray status line,
yellow messages, and basic syntax colors. There is no top menu bar. No macro
language, GUI framework, curses dependency, or package downloads are required.

## Build and run

On macOS, install the Xcode Command Line Tools and CMake. On Ubuntu, install
`build-essential` and `cmake`. Then:

```sh
cd ~/github/brie
./m.sh
b path/to/source.cpp
```

`./m.sh` builds on macOS and Linux and can be run from any directory. Extra
arguments are passed to CMake configuration, for example
`./m.sh -DBRIE_COPY_TO_BIN=OFF`.

On 64-bit Windows, install Visual Studio with **Desktop development with C++**
and make CMake available on PATH. From Command Prompt or PowerShell, build and
launch Brie with:

```bat
cd C:\github\brie
m.bat
build-windows\Release\brie.exe path\to\source.cpp
```

Use Windows Terminal or the Windows console on Windows 10 or 11. Brie reads
native console key events, including Alt shortcuts and keypad operators. Press
F12 for the binding reference. After a successful Release build, `m.bat` copies
the executable to `C:\ntbin\b.exe`. Add `C:\ntbin` to PATH to launch it as `b`.

On macOS and Linux, every normal build (including `make`) creates `~/bin` if necessary and copies the
built editor there as `b`. Ensure `~/bin` is on your PATH. The build updates `b`
even when the executable is already up to date, and overwrites an existing `b`.
To choose another directory, configure with `-DBRIE_BIN_DIR=/your/bin`; to skip the
copy for CI or sanitizer builds, use `-DBRIE_COPY_TO_BIN=OFF`.

The original executable remains available at `./build/brie`.

`./build/brie` without file arguments reopens the file active when the previous
session ended and restores its cursor line and column. If the file is unavailable
or session state cannot be read, it starts an unnamed buffer. Explicit file
arguments override session restoration. Cursor positions are clamped if the file
has changed. State is saved on exit (including terminal disconnect), without saving
unsaved document edits. An unnamed or nonexistent file leaves the previous state
intact.

Session state lives in `~/Library/Application Support/brie/session.state` on macOS
and `%LOCALAPPDATA%\brie\session.state` on Windows. Linux uses
`$XDG_STATE_HOME/brie/session.state`, defaulting to
`~/.local/state/brie/session.state` when the variable is unset, empty, or relative.
State writes are atomic and failures do not prevent editing.

Multiple file arguments open multiple buffers; use Alt+N / Alt+Minus to cycle through them, or Alt+B to choose one. Names after `--` may start with a dash.

Optional installation:

```sh
cmake --install build --prefix "$HOME/.local"
```

Add `~/.local/bin` to your PATH to run `brie` anywhere.

Brie uses POSIX terminal APIs on macOS and Linux, and native console input with
virtual-terminal rendering on Windows.

## Mac and terminal setup

For macOS Terminal.app, Brie can configure Option as Meta for you:

```sh
./build/brie --setup-terminal
```

This enables **Use Option as Meta key** for Terminal.app's default profile. To
configure a different profile, supply its exact name:

```sh
./build/brie --setup-terminal 'Homebrew'
```

Quit Terminal.app with Cmd+Q and reopen it afterward so it reloads the preference.
The command preserves other profiles and unrelated settings, reports an unknown
profile without writing anything, and is safe to repeat. It uses macOS's native
preferences API; no Python, AppleScript, or Accessibility permission is needed.
Setup runs before the editor starts and also works without an interactive TTY.

The setting applies to **every tab using that profile**, including shells outside
Brie. Option-letter combinations then send shortcuts instead of special
characters, which matters for non-US keyboard layouts. To undo, open Terminal >
Settings > Profiles > your profile > Keyboard and uncheck **Use Option as Meta
key**. Brie does not silently change terminal preferences at normal startup.

This setup command configures Apple Terminal only. In iTerm2 or other terminals,
use their Option-as-Alt setting if needed. Brie already requests Kitty's enhanced
keyboard protocol automatically on startup and restores the previous protocol
state on exit or while running a shell. Whether Option is delivered as Alt still
depends on the terminal and its keyboard configuration; the protocol request is
not a universal switch for macOS keyboard preferences.

Alternatively, press Esc then the shortcut letter within 45 milliseconds.

`brie --mac-option` optionally interprets US-layout Option-letter symbols such as
`µ`, `å`, and `∑` as Alt commands. Leave this off when entering those characters as
text. Dead-key combinations such as Option+U cannot be reliably recovered when
the terminal consumes them; Option-as-Meta remains the preferred setup.

On a Mac laptop, Fn+Left/Right normally sends Home/End; Fn+Up/Down sends PageUp/
PageDown. Function keys may need Fn as well. Terminal or OS shortcuts can intercept
keys before Brie sees them. Ctrl shortcuts below avoid the missing keypad and
Insert keys. Cmd+C/V are controlled by the terminal, not Brie.

## Keys

F12 opens a scrollable reference inside the editor. Esc cancels a prompt or clears
a mark. Alt+X and Ctrl+Q ask once about all modified buffers. Press Y to exit
and discard changes, N or Esc to keep editing, or W to write all modified buffers
and exit. Each choice takes effect immediately without Enter. Brie asks for a
filename for an unnamed buffer. Cancelling a save keeps the editor open.

| Action | Brief key | Laptop alternative |
| --- | --- | --- |
| Open file | Alt+E | |
| Save | Alt+W | |
| Save as | Alt+O | |
| Exit | Alt+X | Ctrl+Q |
| Buffer list | Alt+B | |
| Next open buffer (wraps) | Alt+N | |
| Previous open buffer (wraps) | Alt+Minus | |
| Copy mark, or current line without a mark | Keypad + | Ctrl+C |
| Cut mark, or current line without a mark | Keypad - | Ctrl+X |
| Paste scrap | Insert | Ctrl+V |
| Undo | Alt+U, Keypad * | Ctrl+Z |
| Redo | | Ctrl+Y |
| Toggle insert/overwrite | Alt+I | |
| Delete line | Alt+D | |
| Delete to end of line | Alt+K | |
| Exclusive character mark | Alt+A | Shift+movement starts this mark |
| Inclusive character mark | Alt+M | |
| Whole-line mark | Alt+L | |
| Rectangular column mark | Alt+C | |
| Mark current word | Alt+H | |
| Go to line | Alt+G | |
| Set bookmark 0–9 | Alt+0 through Alt+9 | |
| Jump to bookmark | Alt+J, then number and Enter | |
| Search forward | Alt+S or F5 | |
| Search next | Shift+F5 | |
| Search backward | Alt+F5 or Ctrl+Shift+F5 | |
| Toggle search case sensitivity | Ctrl+F5 | |
| Toggle regular expression search | Ctrl+F6 | |
| Incremental search forward | Ctrl+S | |
| Replace all literal occurrences, with confirmation | F6 | |
| Use word at cursor as replacement search text | Alt+T | |
| Split pane in chosen direction | F3, then Arrow | |
| Close neighboring pane | F4, then Arrow | |
| Toggle focused pane zoom | Alt+F2 | |
| Switch pane | F1, then Arrow | Alt+Arrow |
| Help | F12 | Fn+F12 on some Mac keyboards |
| Open shell; `exit` returns to Brie | Alt+Z | |

On Windows, Brie distinguishes keypad operators directly. On macOS and Linux,
they are distinguished when the terminal sends application-keypad
or enhanced-keyboard sequences. If it sends plain `+`, `-`, or `*`, Brie inserts
those characters; use Ctrl+C/X or Alt+U instead.

### Navigation and marks

Successive Home presses go to line start, top of the visible pane, then file
start. End goes to line end, bottom of the pane, then file end. Another command
resets the sequence. Ctrl+Home and Ctrl+End jump to the top and bottom of the
visible pane. Ctrl+Page Up and Ctrl+Page Down jump to the start and end of the file.
Ctrl+Left/Right moves by word.

As in Brief, the cursor can move past the end of any line. Left/Right stay on
the current line, and Right continues into the virtual space beyond its end.
Up/Down and PageUp/PageDown keep the cursor column even on shorter or empty
lines. Moving through virtual space never changes the file. Typing, Tab, overwrite
and scrap pasting there first pad the line with spaces up to the cursor. Enter
splits the line at its end without adding trailing spaces. Backspace in virtual
space just moves left. Delete there pads the line to the cursor and joins the
next line at the cursor; on the last line it does nothing.

Alt+A excludes the final cursor position. Alt+M includes it. Column marks include
both endpoint columns; line marks include both endpoint lines. A column mark's
rectangle highlights virtual space without adding characters to the file.
Copy pads missing columns with spaces so the scrap retains its rectangular shape;
cut removes only characters that actually exist. Pressing the same
mark key again clears it. Typing inserts at the cursor without deleting the
marked text, keeps the mark active, and includes the inserted text in the mark.
This also applies to Enter, Tab and terminal bracketed paste. Typing in virtual
space pads only the current line to reach the cursor. Alt+I overwrite mode
still overwrites characters at the cursor without deleting the marked region.
Ctrl+V/Insert scrap pasting still replaces a mark. Copy clears the mark;
cut removes it. Copy/cut without a mark uses the whole line. Line scraps paste at
the beginning of the current line. Column scraps paste as a rectangle and pad
short destination lines with spaces. The scrap is internal and shared by buffers.

F5 shows the previous search. Press Enter to reuse it, start typing or paste to
replace it, or press Left or Right to edit it in place.

Search starts in literal, case-sensitive mode and wraps around the file. A new
forward search includes the cursor position. Search next starts after the cursor;
backward search starts before it. Ctrl+S moves to a match as you type. Enter
keeps the result, and Esc returns to the original cursor and view. Regex search
uses ECMAScript syntax and matches within one line at a time. On Windows the
regex engine operates on UTF-16 code units; literal search uses Unicode
characters on all platforms.

F6 and Alt+T still replace all literal, case-sensitive occurrences.
Alt+T seeds that operation with the current word, and can match inside longer
words. Prompts accept text, Backspace, Enter and Esc; Backspace edits their default
value. Bookmarks belong to each buffer and retain their coordinates after edits.

## Opening files with Tab completion

Press Alt+E, type part of a path, and press Tab to list matching files. With an
empty prompt, Tab lists all entries in the current working directory, including
hidden files. Matches use a literal, case-sensitive filename prefix; directories
sort first and end in `/`.

Use Up/Down to highlight a match, PageUp/PageDown to scroll, Home/End to jump to
the first/last match, and Enter to open the highlighted file. Enter on a directory
browses inside it and shows its contents. Further typing or Backspace filters the
list; another Tab cycles through choices. Esc dismisses the list while preserving
the typed prefix, and a second Esc cancels Alt+E. If there are no matches, Enter
uses the typed name so you can create a new file. You can still type an entire
filename and press Enter without using the list.

Relative and absolute paths, `~/` home paths, filenames with spaces, and UTF-8
filenames are supported. Browsing does not change the editor's working directory.

## Switching panes and help

Press **F3**, release it, then choose where the new pane goes with an arrow:
Left/Right splits side by side; Up/Down puts the new pane above/below the current
one. The new pane is focused and initially shows the same buffer. Only the focused
pane is divided, so you can combine both kinds of split into nested layouts.
Esc or another F3 cancels without clearing a text mark. Unrelated keys cancel the
prefix and run normally. Splits need at least 16 columns and 4 rows per resulting
pane; a failed split leaves the layout untouched. Splitting while zoomed restores
the underlying layout and divides the focused pane there.

Press **F4**, release it, then press an arrow to close the neighboring pane in
that direction. The current pane stays focused, with its cursor and mark intact.
The target uses the same cursor-aligned geometry as F1, but never wraps: if there
is no pane in that direction, nothing is closed. Esc or another F4 cancels;
unrelated keys cancel the prefix and run normally. The last pane cannot be closed.
The closed pane's sibling fills its parent area; its buffer, edits, and undo
history remain available through buffer switching. The layout tree preserves split
proportions when the terminal resizes, including shrinking and growing it again.

Press **F1**, release it, then press an arrow to switch panes. Focus moves toward
the arrow to a neighbor aligned with the text cursor, wrapping to the opposite edge when necessary.
Along an axis with no aligned neighbors (Left/Right in a purely vertical stack,
for example), Up/Left retains the previous-pane and Down/Right the next-pane
behavior. The arrow changes focus without moving the text cursor. This also
works while zoomed, using the underlying layout. Alt+Arrow is a direct alternative.
Esc or another F1 cancels without clearing a mark; unrelated keys run normally.
With one pane, the arrow leaves its text cursor alone.

**F12** opens the key reference and closes it again; Esc or Enter also closes help.
The editor's bottom status row shows **F12 Help**, including beside messages.
Mac keyboards may require Fn+F1 and Fn+F12 for those function keys.

## Screen layout

The layout follows the DOS Brief editing screen: a filename in the top border,
text inside the frame, vertical and horizontal scrollbar indicators, and a single
bottom line for status, messages and prompts. The existing blue/white editing
palette, gray status, cyan selection and syntax colors are retained. Scrollbars
are position indicators; they do not currently respond to mouse input.

## Large, editable files

Large files use the same editing commands as small files. They are not opened in a
read-only viewer. Brie scans the file once to validate UTF-8, count lines, and build
a page index. It keeps the original text and subsequent edits in an append-only
backing store; buffers above **16 MiB** automatically spill that store to a private
temporary file. A buffer that grows past the threshold spills too.

```sh
./build/brie enormous.log
./build/brie --paged enormous.log                # always use disk backing
./build/brie --page-threshold 64 enormous.log    # spill above 64 MiB
```

`--page-threshold` accepts 0–1024 MiB; 0 has the same effect as `--paged`.
The pane header shows `PAGED`, and the status line includes the exact line count.
Indexing, search, replacement and save show progress. Esc cancels those operations;
cancelled saves leave the destination intact, and cancelled replacements leave the
buffer and undo history intact. Other keystrokes received during a long operation
are queued for afterward. Initial-open cancellation exits the editor; cancelling
Alt+E leaves the previous buffer open.

Copy/cut puts the selected region into Brie's internal scrap. Paste can insert
that scrap into any other open buffer. Use Alt+A/M/L/C to mark, Ctrl+C or Ctrl+X
to copy/cut, Alt+B to switch buffers, and Ctrl+V to paste. With no mark, copy/cut
uses the entire current line.

Opening takes a private snapshot of the file, so disk backing needs roughly the
file's size in temporary space, and saving needs a second copy's worth of space in
the destination directory. Changes made to the file by other programs after it is
opened (such as appends to a live log) are not followed. There is no swap-file
recovery yet.

## Files and implementation

Files are UTF-8 text. Tabs use eight-column
stops in the visible text area. Saving preserves LF versus CRLF and the presence
or absence of a final newline. Invalid UTF-8 and NUL-containing binary files are
rejected during the initial scan. Wide-character width uses the active locale.
Combining characters are rendered by the terminal; movement and deletion operate
on code points rather than complete grapheme clusters. Syntax colors use a small
line-local lexer over the visible slice, rather than a language parser.

Save syncs a temporary file in the destination directory, preserves permission
bits, then renames it over the destination. Symlinks are followed. Replacing a
file breaks hard-link identity; ACLs and extended attributes are not preserved.
There is no external-change detection before overwrite, autosave or crash
recovery yet. Normal exit asks before discarding changes; a terminal hangup or
termination restores terminal state where possible but does not save buffers.

Multiple panes have independent scroll positions and may show different buffers.
Panes showing the same buffer share its cursor and mark. Closing a pane leaves
its buffer available through Alt+B. Alt+N and Alt+Minus cycle forward/backward in
opening order, wrapping at either end. They change only the focused pane and keep
each buffer's cursor, mark, edits and undo history. With one buffer they do nothing.
Undo/redo restores cursor and text; history is
limited to 500 edits per buffer. F2 resizing, macros, compiler integration,
configurable bindings and an OS clipboard bridge are not implemented.

Source layout:

- `src/document.hpp`: paged backing store, piece tree, UTF-8 conversion,
  indexing, search and replacement.
- `src/editor.hpp`: mark geometry, scrap, history, commands and file save.
- `src/terminal.hpp`: terminal lifecycle, input decoding and cancellation queuing.
- `src/terminal_setup.hpp`: optional macOS Terminal.app profile configuration.
- `src/screen.hpp`: styled cell frames and terminal output.
- `src/panes.hpp`: nested directional split layout, spatial navigation and closing.
- `src/file_completion.hpp`: prefix matching, path expansion and file-list navigation.
- `src/main.cpp`: layout, prompts, panes and Brief command dispatch.
- `tests/tests.cpp`: editing commands and keyboard decoder checks.
- `tests/document.cpp`: randomized storage tests, cancellation and large-file checks.
- `tests/terminal.py`: basic pseudoterminal integration checks in both storage modes.
- `tests/paged_terminal.py`: huge-line editing and copying between buffers.
- `tests/screen.cpp`: terminal output, wide glyphs and invalidation.
- `tests/panes.cpp`: directional layout, neighbors, closing and resize geometry.
- `tests/splits_terminal.py`: F3 directions, nested panes and terminal rendering.
- `tests/rendering_terminal.py`: screen updates, selection, frame layout and resizing.
- `tests/vt.py`: terminal screen model used by the terminal tests.
- `tests/harness.py`: runs Brie for the terminal tests, through `tests/unix_pty.py` on macOS and Linux and `tests/conpty.py` on Windows.
- `tests/file_completion.cpp`: filename matching and path handling.
- `tests/completion_terminal.py`: Alt+E browsing, selection and cancellation.

## Test

```sh
cmake --build build -j
ctest --test-dir build --output-on-failure
```

`./smoke.sh` and `smoke.bat` build Brie in a separate directory and run these tests.

Python 3 enables terminal integration tests. On Windows they use a pseudoconsole
(ConPTY), which needs Windows 10 version 2004 or later. macOS profile setup tests use
in-memory dictionaries and do not modify your Terminal preferences.

The optional gigabyte test creates and removes a real file slightly larger than
1 GiB, with about 15.8 million lines. Allow several GiB of free temporary disk
space. It searches through the file, edits the middle and end, exercises undo/redo,
copies a small selection to a different buffer, and streams a save over the
source. It is disabled by default:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBRIE_LARGE_TESTS=ON
cmake --build build -j
ctest --test-dir build -V -R gigabyte
```

Terminal references: [Apple's Keyboard settings](https://support.apple.com/guide/terminal/change-profiles-keyboard-settings-trmlkbrd/mac),
[Kitty keyboard protocol](https://sw.kovidgoyal.net/kitty/keyboard-protocol/).
