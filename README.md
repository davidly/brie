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
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
b path/to/source.cpp
```

Every normal build (including `make`) creates `~/bin` if necessary and copies the
built editor there as `b`. Ensure `~/bin` is on your PATH. The build updates `b`
even when the executable is already up to date, and overwrites an existing `b`.
To choose another directory, configure with `-DBRIE_BIN_DIR=/your/bin`; to skip the
copy for CI or sanitizer builds, use `-DBRIE_COPY_TO_BIN=OFF`.

The original executable remains available at `./build/brie`.

`./build/brie` starts an unnamed buffer. Multiple file arguments open multiple
buffers; use Alt+B to choose one. Names after `--` may start with a dash.

Optional installation:

```sh
cmake --install build --prefix "$HOME/.local"
```

Add `~/.local/bin` to your PATH to run `brie` anywhere.

Developed and tested on macOS. The terminal implementation uses POSIX APIs shared
with Linux; Linux has not yet been exercised in a VM. Windows needs a replacement
terminal/file platform layer.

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

F1 opens a scrollable reference inside the editor. Esc cancels a prompt or clears
a mark. Alt+X and Ctrl+Q prompt about each modified buffer before exiting.

| Action | Brief key | Laptop alternative |
| --- | --- | --- |
| Open file | Alt+E | |
| Save | Alt+W | Ctrl+S |
| Save as | Alt+O | |
| Exit | Alt+X | Ctrl+Q |
| Buffer list | Alt+B | |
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
| Search forward | Alt+S | |
| Repeat search forward | F5 | |
| Repeat search backward | Alt+F5 | |
| Replace all literal occurrences, with confirmation | F6 | |
| Use word at cursor as replacement search text | Alt+T | |
| Split pane horizontally | F3 | |
| Close pane | F4 | |
| Toggle focused pane zoom | Alt+F2 | |
| Switch pane | Alt+Arrow | |
| Open shell; `exit` returns to Brie | Alt+Z | |

Keypad operators are distinguished when the terminal sends application-keypad
or enhanced-keyboard sequences. If it sends plain `+`, `-`, or `*`, Brie inserts
those characters; use Ctrl+C/X or Alt+U instead.

### Navigation and marks

Successive Home presses go to line start, top of the visible pane, then file
start. End goes to line end, bottom of the pane, then file end. Another command
resets the sequence. Ctrl+Home/End goes directly to the file boundaries.
Ctrl+Left/Right moves by word. Arrows and PageUp/PageDown move normally.

Alt+A excludes the final cursor position. Alt+M includes it. Column marks include
both endpoint columns; line marks include both endpoint lines. While a column mark
is active, Left/Right stays on the current line and Right can move beyond its end.
Up/Down and PageUp/PageDown preserve that column even on shorter or empty lines.
The rectangle highlights virtual space without adding characters to the file.
Copy pads missing columns with spaces so the scrap retains its rectangular shape;
cut removes only characters that actually exist. Clearing the mark returns the
cursor to the line end if it was in virtual space. Pressing the same
mark key again clears it. Typing or pasting replaces a mark. Copy clears the mark;
cut removes it. Copy/cut without a mark uses the whole line. Line scraps paste at
the beginning of the current line. Column scraps paste as a rectangle and pad
short destination lines with spaces. The scrap is internal and shared by buffers.

Search is literal, case sensitive, wraps around the file, and starts after the
cursor (before it when searching backward). Replacement is explicitly **replace
all**, not an interactive per-occurrence query; replacement text is literal too.
Alt+T seeds that operation with the current word, and can match inside longer
words. Prompts accept text, Backspace, Enter and Esc; Backspace edits their default
value. Bookmarks belong to each buffer and retain their coordinates after edits.

## Screen updates

The layout follows the DOS Brief editing screen: a filename in the top border,
text inside the frame, vertical and horizontal scrollbar indicators, and a single
bottom line for status, messages and prompts. The existing blue/white editing
palette, gray status, cyan selection and syntax colors are retained. Scrollbars
are position indicators; they do not currently respond to mouse input.

The renderer compares cells (text and colors) with the last displayed frame and
writes only changed spans in one output batch. Arrow movement normally updates
only the cursor and row/column status. Column marks repaint the added or removed
selection cells, including virtual spaces. Idle polling emits no terminal output.
Scrolling, help, resizing and split changes update the areas whose contents
changed; routine drawing never clears the screen first. Wide glyphs and combining
marks are kept together when comparing and repainting cells. Returning from the
shell invalidates the cached display so Brie can repaint it correctly.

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

The storage design:

- Immutable UTF-8 pages hold at most 64 KiB. An LRU cache budgets **8 MiB per backing
  store** for decoded pages and estimated cache overhead. Text is paged on demand;
  the original file is not mapped into the process address space.
- A persistent piece tree indexes character and newline counts per subtree.
  Metadata scales with pages and edits, rather than allocating an object for every
  line. Line count is constant time; seeking to a line or character follows the
  tree and inspects a bounded page.
- Insert/delete operations change tree paths and append changed text. Undo/redo
  retains shared roots and page references, rather than making full text copies.
  All versions of a buffer share its backing store and page cache.
- Search runs a streaming KMP matcher across pieces, including matches spanning
  page boundaries or newlines. Forward and backward search wrap as before.
- Replace-all streams into packed new pages in the same store. It does not collect
  all matches or allocate a node for each occurrence. Dense replacements therefore
  keep metadata proportional to the output's page count. The change is one undo.
- Saving streams the current tree through an atomic temporary output file. It does
  not assemble the entire file in a string. Existing undo history still works
  after save, including when overwriting the original filename.
- Rendering requests viewport-sized slices. Even a multi-megabyte single line does
  not need to be decoded or syntax-colored as one large allocation.

Copy/cut reads **only the selected region** into Brie's internal scrap. Paste can
insert that scrap into any other open buffer. Use Alt+A/M/L/C to mark, Ctrl+C or
Ctrl+X to copy/cut, Alt+B to switch buffers, and Ctrl+V to paste. With no mark,
copy/cut still uses the entire current line. Scrap memory is proportional to what
you copy, so selecting a gigabyte of text will require a large scrap allocation;
copying a few log records does not load the surrounding file.

There are resource tradeoffs. Opening performs a full sequential scan and creates
a private snapshot before editing, so startup time grows with file size and disk
backing needs roughly the normalized file size in temporary space. This avoids
later source-file truncations corrupting the buffer or its undo pages. Appends to
a live log after opening are not automatically followed. The scan captures the
length at open and rejects truncation during the scan.

The backing store grows with inserted text and replaced output. Bytes belonging
to discarded edits are reclaimed when the buffer/store closes, not compacted
in-session. Saving needs a second file's worth of space in the destination
directory. A whole-file replace appends a new output version to the backing store;
ordinary small edits append only their changed text. Metadata and undo structures
remain in RAM, so memory is small relative to the file, rather than a fixed total
independent of file size and edit history. There is no swap-file recovery yet.

## Files and implementation

UTF-8 pages are decoded to Unicode scalar values on demand. Tabs use eight-column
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
its buffer available through Alt+B. Undo/redo restores cursor and text; history is
limited to 500 edits per buffer. F2 resizing, macros, compiler integration,
configurable bindings and an OS clipboard bridge are not implemented.

Source layout:

- `src/document.hpp`: paged backing store, LRU cache, persistent piece tree,
  UTF-8 conversion, streaming indexing/search/replacement.
- `src/editor.hpp`: mark geometry, scrap, history, commands, streaming file save.
- `src/terminal.hpp`: terminal lifecycle, input decoding and cancellation queuing.
- `src/terminal_setup.hpp`: optional macOS Terminal.app profile configuration.
- `src/screen.hpp`: styled cell frames and incremental terminal output.
- `src/main.cpp`: layout, prompts, panes and Brief command dispatch.
- `tests/tests.cpp`: editing commands and keyboard decoder checks.
- `tests/document.cpp`: randomized storage tests, cancellation and large-file checks.
- `tests/terminal.py`: basic pseudoterminal integration checks in both storage modes.
- `tests/paged_terminal.py`: huge-line editing and copying between buffers.
- `tests/screen.cpp`: incremental output, wide glyphs and invalidation.
- `tests/rendering_terminal.py`: terminal output volume, idle behavior, selection
  updates, frame layout and resizing.
- `tests/vt.py`: terminal screen model used to verify partial redraws.

## Test

```sh
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Python 3 enables terminal integration tests. Storage tests compare randomized
edits and saved tree roots with a reference string, exercise page-boundary UTF-8
and CRLF, forward/backward search, dense replacement, paging after growth, and
operation cancellation. macOS profile setup tests use in-memory dictionaries and
do not modify your Terminal preferences.

The optional gigabyte test creates and removes a real file slightly larger than
1 GiB, with about 15.8 million lines. Allow several GiB of free temporary disk
space. It searches through the file, edits the middle and end, exercises undo/redo,
copies a small selection to a different buffer, and streams a save over the
source. It verifies peak RSS stays below 160 MiB and prints measured memory and
timings. It is disabled by default:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBRIE_LARGE_TESTS=ON
cmake --build build -j
ctest --test-dir build -V -R gigabyte
```

Terminal references: [Apple's Keyboard settings](https://support.apple.com/guide/terminal/change-profiles-keyboard-settings-trmlkbrd/mac),
[Kitty keyboard protocol](https://sw.kovidgoyal.net/kitty/keyboard-protocol/).
