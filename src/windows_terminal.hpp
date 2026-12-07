#pragma once

namespace brie {
inline std::atomic<bool> stopping{false};
inline BOOL WINAPI console_stop(DWORD action) {
    if (action != CTRL_BREAK_EVENT && action != CTRL_C_EVENT) return FALSE;
    stopping = true;
    return TRUE;
}

class Terminal {
    HANDLE input_ = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE output_ = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD input_mode_ = 0, output_mode_ = 0;
    bool active_ = false;
    std::deque<Event> queued_;
    Event repeated_;
    unsigned repeats_ = 0;
    wchar_t surrogate_ = 0;

    Event translate(const KEY_EVENT_RECORD& record) {
        if (!record.bKeyDown) return {};
        DWORD state = record.dwControlKeyState;
        bool alt = (state & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) != 0;
        bool ctrl = (state & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
        bool shift = (state & SHIFT_PRESSED) != 0;
        auto key = record.wVirtualKeyCode;
        char32_t text = record.uChar.UnicodeChar;
        if (text >= 0xd800 && text <= 0xdbff) {
            surrogate_ = static_cast<wchar_t>(text);
            return {};
        }
        if (text >= 0xdc00 && text <= 0xdfff) {
            if (!surrogate_) return {};
            text = 0x10000 + ((surrogate_ - 0xd800) << 10) + text - 0xdc00;
        }
        surrogate_ = 0;

        // AltGr generates Ctrl+Right Alt but represents printable text.
        if (text >= 32 && (state & RIGHT_ALT_PRESSED) && ctrl) return {Character, text};
        Event e(None, 0, alt, ctrl, shift);
        if (key >= VK_F1 && key <= VK_F12) {
            e.key = F1 + key - VK_F1;
            return e;
        }
        switch (key) {
        case VK_ESCAPE: e.key = Escape; break;
        case VK_RETURN: e.key = Enter; break;
        case VK_BACK: e.key = Backspace; break;
        case VK_TAB: e.key = Tab; break;
        case VK_UP: e.key = Up; break;
        case VK_DOWN: e.key = Down; break;
        case VK_LEFT: e.key = Left; break;
        case VK_RIGHT: e.key = Right; break;
        case VK_HOME: e.key = Home; break;
        case VK_END: e.key = End; break;
        case VK_INSERT: e.key = Insert; break;
        case VK_DELETE: e.key = Delete; break;
        case VK_PRIOR: e.key = PageUp; break;
        case VK_NEXT: e.key = PageDown; break;
        case VK_ADD: e.key = KeypadCopy; break;
        case VK_SUBTRACT: e.key = alt ? Character : KeypadCut; e.ch = U'-'; break;
        case VK_MULTIPLY: e.key = KeypadUndo; break;
        default:
            if ((alt || ctrl) && key >= 'A' && key <= 'Z') text = U'a' + key - 'A';
            if (alt && key >= '0' && key <= '9') text = U'0' + key - '0';
            if (alt && !text && key == VK_OEM_MINUS) text = U'-';
            if (!alt && !ctrl && (text == U'\r' || text == U'\n' || text == U'\t'))
                return ascii(text);
            if (text >= 32 && text != 127) { e.key = Character; e.ch = text; }
            break;
        }
        return e;
    }

    Event read_input(DWORD timeout) {
        if (repeats_) {
            --repeats_;
            return repeated_;
        }
        while (true) {
            auto ready = WaitForSingleObject(input_, timeout);
            if (ready == WAIT_TIMEOUT) return {};
            if (ready != WAIT_OBJECT_0) return {Eof};
            INPUT_RECORD record{};
            DWORD count = 0;
            if (!ReadConsoleInputW(input_, &record, 1, &count) || !count) return {Eof};
            if (record.EventType == WINDOW_BUFFER_SIZE_EVENT) return {};
            if (record.EventType == KEY_EVENT) {
                auto e = translate(record.Event.KeyEvent);
                if (e.key != None) {
                    repeated_ = e;
                    auto repeat = record.Event.KeyEvent.wRepeatCount;
                    repeats_ = repeat > 1 ? repeat - 1 : 0;
                    return e;
                }
            }
            timeout = 0;
        }
    }

public:
    Terminal() {
        if (!GetConsoleMode(input_, &input_mode_) || !GetConsoleMode(output_, &output_mode_))
            throw std::runtime_error("Brie needs an interactive Windows console");
        resume();
        SetConsoleCtrlHandler(console_stop, TRUE);
    }
    ~Terminal() {
        suspend();
        SetConsoleCtrlHandler(console_stop, FALSE);
    }
    void resume() {
        auto mode = (input_mode_ | ENABLE_EXTENDED_FLAGS | ENABLE_WINDOW_INPUT) &
                    ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT |
                      ENABLE_QUICK_EDIT_MODE | ENABLE_VIRTUAL_TERMINAL_INPUT);
        if (!SetConsoleMode(input_, mode))
            throw std::runtime_error("Cannot enable Windows console input mode");
        if (!SetConsoleMode(output_, output_mode_ | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
            SetConsoleMode(input_, input_mode_);
            SetConsoleMode(output_, output_mode_);
            throw std::runtime_error("Cannot enable Windows console VT output");
        }
        active_ = true;
        std::cout << "\033[?1049h\033[?7l\033[?25l" << std::flush;
    }
    void suspend() {
        if (!active_) return;
        std::cout << "\033[0m\033[?25h\033[?7h\033[?1049l" << std::flush;
        SetConsoleMode(output_, output_mode_);
        SetConsoleMode(input_, input_mode_);
        active_ = false;
    }
    void paint(const std::string& output) {
        if (output.empty()) return;
        auto size = static_cast<int>(output.size());
        int units = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, output.data(), size, nullptr, 0);
        if (!units) throw std::runtime_error("Cannot decode screen output");
        std::wstring wide(static_cast<size_t>(units), L'\0');
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, output.data(), size, wide.data(), units))
            throw std::runtime_error("Cannot decode screen output");
        size_t offset = 0;
        while (offset < wide.size()) {
            auto count = static_cast<DWORD>(std::min(size_t(16384), wide.size() - offset));
            auto last = wide[offset + count - 1];
            if (last >= 0xd800 && last <= 0xdbff) --count;
            DWORD written = 0;
            if (!WriteConsoleW(output_, wide.data() + offset, count, &written, nullptr) || !written) {
                stopping = true;
                return;
            }
            offset += written;
        }
    }
    std::pair<int, int> size() {
        CONSOLE_SCREEN_BUFFER_INFO info{};
        if (!GetConsoleScreenBufferInfo(output_, &info)) return {80, 24};
        return {info.srWindow.Right - info.srWindow.Left + 1,
                info.srWindow.Bottom - info.srWindow.Top + 1};
    }
    Event read_key(bool) {
        if (queued_.empty()) return read_input(100);
        auto e = std::move(queued_.front());
        queued_.pop_front();
        return e;
    }
    void check_cancel(bool) {
        if (stopping) throw std::runtime_error("Operation interrupted");
        if (queued_.size() >= 64) return;
        auto e = read_input(0);
        if (e.key == Escape) throw std::runtime_error("Operation cancelled");
        if (e.key == Eof) { stopping = true; throw std::runtime_error("Terminal disconnected"); }
        if (e.key != None) queued_.push_back(std::move(e));
    }
};
} // namespace brie
