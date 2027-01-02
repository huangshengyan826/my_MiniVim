#include "Window.hpp"
#include "TextLayout.hpp"

#include <algorithm>
#include <cctype>
#include <vector>

namespace sjtu {

namespace {
bool IsWordChar(char c) {
    unsigned char u = static_cast<unsigned char>(c);
    return std::isalnum(u) || c == '_';
}
bool IsBlank(char c) { return c == ' ' || c == '\t'; }
bool SameWordClass(char a, char b) {
    if (IsBlank(a) && IsBlank(b)) {
        return true;
    }
    if (IsBlank(a) != IsBlank(b)) {
        return false;
    }
    return IsWordChar(a) == IsWordChar(b);
}

bool IsWordStartAt(const std::string& line, std::size_t column, bool big_word) {
    if (column >= line.size() || IsBlank(line[column])) {
        return false;
    }
    if (column == 0) {
        return true;
    }
    if (IsBlank(line[column - 1])) {
        return true;
    }
    if (big_word) {
        return false;
    }
    return IsWordChar(line[column]) != IsWordChar(line[column - 1]);
}

bool IsWordEndAt(const std::string& line, std::size_t column, bool big_word) {
    if (column >= line.size() || IsBlank(line[column])) {
        return false;
    }
    if (column + 1 >= line.size()) {
        return true;
    }
    if (IsBlank(line[column + 1])) {
        return true;
    }
    if (big_word) {
        return false;
    }
    return IsWordChar(line[column]) != IsWordChar(line[column + 1]);
}

Position LastBufferPosition(const Buffer& buffer) {
    std::size_t row = buffer.GetLineCount() - 1;
    const std::string& line = buffer.GetLineAt(row);
    return Position{row, line.empty() ? 0 : line.size() - 1};
}
} // namespace

void Window::Resize(ScreenSize terminal_size) {
    //底部留一行给命令或提示,其余作为正文区域;正文行数和列数都至少取1
    //修改视口即可
    viewport_.rows_ = std::max<std::size_t>(1, terminal_size.rows_ - 1);
    viewport_.columns_ = std::max<std::size_t>(1, terminal_size.columns_);
}

bool Window::ApplyMotion(const Buffer& buffer, Motion motion) {
    return ApplyMotion(buffer, motion, 1);
}

bool Window::ApplyMotion(const Buffer& buffer, Motion motion, std::size_t count) {
    //1. 根据方向调用对应的移动函数,Basic中每次移动一步,在Advanced中你可以改变count/添加别的case
    //2. 将行列限制在Normal模式的合法范围内(Buffer应始终至少有一行)
    //3. 调整视口,让移动后的光标可见(EnsureCursorVisible)
    if (count == 0) {
        count = 1;
    }

    bool ok = true;
    switch (motion){
        case Motion::Left: 
            MoveLeft(buffer,count);
            break;
        case Motion::Right: 
            MoveRight(buffer,count);
            break;
        case Motion::Up: 
            if (cursor_.row_ == 0) {
                ok = false;
            }
            else {
                MoveUp(buffer,count);
            }
            break;
        case Motion::Down: 
            if (cursor_.row_ + 1 >= buffer.GetLineCount()) {
                ok = false;
            }
            else {
                MoveDown(buffer,count);
            }
            break;
        
        case Motion::LineBegin:
            MoveLineBegin(buffer);
            break;  // 0
        case Motion::LineFirstNonBlank:
            MoveLineFirstNonBlank(buffer);
            break;  // ^
        case Motion::LineEnd:
            ok = MoveLineEnd(buffer, count);
            break;  // $ / [count]$

        case Motion::GotoFirstLine:
            MoveGotoLine(buffer, 1);
            break;  // gg
        case Motion::GotoLastLine:
            MoveGotoLine(buffer, buffer.GetLineCount());
            break;  // G
        case Motion::GotoLine:
            MoveGotoLine(buffer, count);
            break;  // [count]gg / [count]G

        case Motion::WordForward:
            MoveWord(buffer, count, false, false, false);
            break;  // w
        case Motion::WordBackward:
            MoveWord(buffer, count, false, true,  false);
            break;  // b
        case Motion::WordEnd:
            MoveWordEnd(buffer, count, false);
            break;  // e
        case Motion::WordEndBackward:
            MoveWordEndBackward(buffer, count, false);
            break;  // ge
        case Motion::WORDForward:
            MoveWord(buffer, count, true, false, false);
            break;  // W
        case Motion::WORDBackward:
            MoveWord(buffer, count, true, true,  false);
            break;  // B
        case Motion::WORDEnd:
            MoveWordEnd(buffer, count, true);
            break;  // E
        case Motion::WORDEndBackward:
            MoveWordEndBackward(buffer, count, true);
            break;  // gE

        case Motion::MatchBracket:
            ok = MoveMatchBracket(buffer);
            break;  // %
        case Motion::PercentLine:
            ok = MovePercentLine(buffer, count);
            break;  // [count]%

        default:
            ok = false;
            break;
    }
    if (ok) {
        EnsureCursorVisible(buffer);
    }
    return ok;
}

void Window::EnsureCursorVisible(const Buffer& buffer) {
    //1. 光标高于或低于可见区域时,调整top_,使光标刚好进入区域
    //2. 把光标的字符下标换算成显示列,再用相同思路调整left_
    if (cursor_.row_ < viewport_.top_){
        viewport_.top_ = cursor_.row_;
    }
    else if(cursor_.row_ >= viewport_.top_ + viewport_.rows_){
        viewport_.top_ = cursor_.row_ - viewport_.rows_ + 1;
    }

    
    const std::string& line = buffer.GetLineAt(cursor_.row_);
    std::size_t display_col = BufferColumnToRenderColumn(line, cursor_.column_);
    std::size_t visible_columns = viewport_.columns_ > number_width_ ? viewport_.columns_ - number_width_ : 1;
    if (display_col < viewport_.left_){
        viewport_.left_ = display_col;
    }
    else if (display_col >= viewport_.left_ + visible_columns){
        viewport_.left_ = display_col - visible_columns + 1;
    }
}

const Position& Window::GetCursor() const {
    //返回当前光标位置的只读引用
    return cursor_;
}

const Viewport& Window::GetViewport() const {
    //返回当前可见区域的只读引用,供Renderer绘制
   return viewport_;
}


void Window::SetCursor(const Buffer& buffer, Position position, bool allow_line_end) {
    //1. 先限制行号,再根据该行长度和allow_line_end限制列号
    //2. 用新位置更新上下移动时的目标显示列
    //3. 调整视口,保证光标可见
    cursor_.row_ = std::min(position.row_, buffer.GetLineCount()-1);

    size_t line_length = buffer.GetLineAt(cursor_.row_).size();
    size_t max_column = allow_line_end ? line_length : (line_length==0 ? 0:line_length - 1);
    
    cursor_.column_ = std::min(position.column_, max_column);
    desired_column_ = BufferColumnToRenderColumn(buffer.GetLineAt(cursor_.row_), cursor_.column_);

    EnsureCursorVisible(buffer);
}

void Window::SetCursorKeepCurswant(const Buffer& buffer, Position position, bool allow_line_end) {
    cursor_.row_ = std::min(position.row_, buffer.GetLineCount() - 1);
    std::size_t line_length = buffer.GetLineAt(cursor_.row_).size();
    std::size_t max_column = allow_line_end ? line_length : (line_length == 0 ? 0 : line_length - 1);
    cursor_.column_ = std::min(position.column_, max_column);
    EnsureCursorVisible(buffer);
}

void Window::MoveLeft(const Buffer& buffer, std::size_t count) {
    std::size_t old_col = cursor_.column_;
    if (cursor_.column_ >= count) {
        cursor_.column_ -= count;
    }
    else {
        cursor_.column_ = 0;
    }

    if (cursor_.column_ != old_col) {
        const std::string& line = buffer.GetLineAt(cursor_.row_);
        desired_column_ = BufferColumnToRenderColumn(line, cursor_.column_);
    }
}

void Window::MoveRight(const Buffer& buffer, std::size_t count) {
    std::size_t old_col = cursor_.column_;
    std::size_t line_length = buffer.GetLineAt(cursor_.row_).size();
    std::size_t max_column = (line_length == 0) ? 0 : line_length - 1;
    cursor_.column_ = std::min(cursor_.column_ + count, max_column);
    if (cursor_.column_ != old_col) {
        desired_column_ = BufferColumnToRenderColumn(buffer.GetLineAt(cursor_.row_), cursor_.column_);
    }
}


void Window::MoveUp(const Buffer& buffer, std::size_t count) {
    if (cursor_.row_ >= count) {
        cursor_.row_ -= count;
    }
    else {
        cursor_.row_ = 0;
    }

    const std::string& line = buffer.GetLineAt(cursor_.row_);
    std::size_t column = RenderColumnToBufferColumn(line, desired_column_);
    std::size_t max_column = line.empty() ? 0 : line.size() - 1;
    cursor_.column_ = std::min(column, max_column);
}

void Window::MoveDown(const Buffer& buffer, std::size_t count) {
    std::size_t last_row = buffer.GetLineCount() - 1;
    if (count >= last_row - cursor_.row_) {
        cursor_.row_ = last_row;
    }
    else {
        cursor_.row_ += count;
    }

    const std::string& line = buffer.GetLineAt(cursor_.row_);
    std::size_t column = RenderColumnToBufferColumn(line, desired_column_);
    std::size_t max_column = line.empty() ? 0 : line.size() - 1;
    cursor_.column_ = std::min(column, max_column);
}

void Window::MoveLineBegin(const Buffer& buffer) {
    (void)buffer;
    cursor_.column_ = 0;
    desired_column_ = 0;
}

void Window::MoveLineFirstNonBlank(const Buffer& buffer) {
    const std::string& line = buffer.GetLineAt(cursor_.row_);
    std::size_t col = 0;
    while (col < line.size() && line[col] == ' ') {
        ++col;
    }

    if (col >= line.size()) {
        cursor_.column_ = line.empty() ? 0 : line.size() - 1;
    }
    else {
        cursor_.column_ = col;
    }
    desired_column_ = BufferColumnToRenderColumn(line, cursor_.column_);
}

bool Window::MoveLineEnd(const Buffer& buffer, std::size_t count) {
    std::size_t last_row = buffer.GetLineCount() - 1;
    if (count > 1) {
        if (cursor_.row_ == last_row) {
            desired_column_ = CURSWANT_MAX;
            return false;
        }
        std::size_t target = cursor_.row_ + (count - 1);
        cursor_.row_ = std::min(target, last_row);
    }
    const std::string& line = buffer.GetLineAt(cursor_.row_);
    cursor_.column_ = line.empty() ? 0 : line.size() - 1;
    desired_column_ = CURSWANT_MAX;
    return true;
}

void Window::MoveGotoLine(const Buffer& buffer, std::size_t line_number) {
    if (line_number == 0) {
        line_number = 1;
    }

    std::size_t target = line_number - 1;
    if (target >= buffer.GetLineCount()) {
        target = buffer.GetLineCount() - 1;
    }

    cursor_.row_ = target;
    const std::string& line = buffer.GetLineAt(cursor_.row_);
    std::size_t col = 0;
    while (col < line.size() && IsBlank(line[col])) {
        ++col;
    }

    if (col >= line.size()) {
        cursor_.column_ = line.empty() ? 0 : line.size() - 1;
    }
    else {
        cursor_.column_ = col;
    }
    desired_column_ = BufferColumnToRenderColumn(line, cursor_.column_);
}

void Window::MoveWord(const Buffer& buffer, std::size_t count, bool big_word, bool backward, bool dummy) {
    (void)dummy;
    if (count == 0) count = 1;

    Position position = cursor_;
    for (std::size_t step = 0; step < count; ++step) {
        Position target{};
        bool found = false;
        const std::string& current = buffer.GetLineAt(position.row_);

        if (!backward) {
            if (!current.empty()) {
                for (std::size_t c = position.column_ + 1; c < current.size(); ++c) {
                    if (IsWordStartAt(current, c, big_word)) {
                        target = Position{position.row_, c};
                        found = true;
                        break;
                    }
                }
            }
            if (!found) {
                for (std::size_t row = position.row_ + 1; row < buffer.GetLineCount(); ++row) {
                    const std::string& line = buffer.GetLineAt(row);
                    if (line.empty()) {
                        target = Position{row, 0};
                        found = true;
                        break;
                    }
                    std::size_t first = 0;
                    while (first < line.size() && IsBlank(line[first])) ++first;
                    if (first < line.size()) {
                        target = Position{row, first};
                        found = true;
                        break;
                    }
                }
            }
            if (!found) target = LastBufferPosition(buffer);
        }
        else {
            if (!current.empty()) {
                for (std::size_t c = position.column_; c-- > 0;) {
                    if (IsWordStartAt(current, c, big_word)) {
                        target = Position{position.row_, c};
                        found = true;
                        break;
                    }
                }
            }
            if (!found) {
                for (std::size_t row = position.row_; row-- > 0;) {
                    const std::string& line = buffer.GetLineAt(row);
                    if (line.empty()) {
                        target = Position{row, 0};
                        found = true;
                        break;
                    }
                    bool line_found = false;
                    for (std::size_t c = line.size(); c-- > 0;) {
                        if (IsWordStartAt(line, c, big_word)) {
                            target = Position{row, c};
                            found = true;
                            line_found = true;
                            break;
                        }
                    }
                    if (line_found) break;
                }
            }
            if (!found) target = Position{0, 0};
        }

        if (target.row_ == position.row_ && target.column_ == position.column_) {
            break;
        }
        position = target;
    }

    cursor_ = position;
    const std::string& line = buffer.GetLineAt(cursor_.row_);
    desired_column_ = BufferColumnToRenderColumn(line, cursor_.column_);
}

void Window::MoveWordEnd(const Buffer& buffer, std::size_t count, bool big_word) {
    if (count == 0) count = 1;

    Position position = cursor_;
    for (std::size_t step = 0; step < count; ++step) {
        Position target{};
        bool found = false;
        const std::string& current = buffer.GetLineAt(position.row_);

        if (!current.empty()) {
            for (std::size_t c = position.column_ + 1; c < current.size(); ++c) {
                if (IsWordEndAt(current, c, big_word)) {
                    target = Position{position.row_, c};
                    found = true;
                    break;
                }
            }
        }

        if (!found) {
            for (std::size_t row = position.row_ + 1; row < buffer.GetLineCount(); ++row) {
                const std::string& line = buffer.GetLineAt(row);
                if (line.empty()) continue;
                for (std::size_t c = 0; c < line.size(); ++c) {
                    if (IsWordEndAt(line, c, big_word)) {
                        target = Position{row, c};
                        found = true;
                        break;
                    }
                }
                if (found) break;
            }
        }

        if (!found) target = LastBufferPosition(buffer);
        if (target.row_ == position.row_ && target.column_ == position.column_) {
            break;
        }
        position = target;
    }

    cursor_ = position;
    const std::string& line = buffer.GetLineAt(cursor_.row_);
    desired_column_ = BufferColumnToRenderColumn(line, cursor_.column_);
}

void Window::MoveWordEndBackward(const Buffer& buffer, std::size_t count, bool big_word) {
    if (count == 0) count = 1;

    Position position = cursor_;
    for (std::size_t step = 0; step < count; ++step) {
        Position target{};
        bool found = false;
        const std::string& current = buffer.GetLineAt(position.row_);

        if (!current.empty()) {
            for (std::size_t c = position.column_; c-- > 0;) {
                if (IsWordEndAt(current, c, big_word)) {
                    target = Position{position.row_, c};
                    found = true;
                    break;
                }
            }
        }

        if (!found) {
            for (std::size_t row = position.row_; row-- > 0;) {
                const std::string& line = buffer.GetLineAt(row);
                if (line.empty()) {
                    target = Position{row, 0};
                    found = true;
                    break;
                }
                bool line_found = false;
                for (std::size_t c = line.size(); c-- > 0;) {
                    if (IsWordEndAt(line, c, big_word)) {
                        target = Position{row, c};
                        found = true;
                        line_found = true;
                        break;
                    }
                }
                if (line_found) break;
            }
        }

        if (!found) target = Position{0, 0};
        if (target.row_ == position.row_ && target.column_ == position.column_) {
            break;
        }
        position = target;
    }

    cursor_ = position;
    const std::string& line = buffer.GetLineAt(cursor_.row_);
    desired_column_ = BufferColumnToRenderColumn(line, cursor_.column_);
}

bool Window::MoveMatchBracket(const Buffer& buffer) {
    auto is_open = [](char c) { return c == '(' || c == '[' || c == '{'; };
    auto pair_of = [](char c) -> char {
        switch (c) {
            case '(': return ')'; case '[': return ']'; case '{': return '}';
            case ')': return '('; case ']': return '['; case '}': return '{';
            default: return 0;
        }
    };
    auto outside = [](const std::string& line) {
        std::vector<bool> flags(line.size(), false);
        bool in_quote = false;
        for (std::size_t i = 0; i < line.size(); ++i) {
            char ch = line[i];
            if (ch == '\\') {
                ++i;
                continue;
            }
            if (ch == '"') {
                in_quote = !in_quote;
                continue;
            }
            if (!in_quote) {
                flags[i] = true;
            }
        }
        return flags;
    };

    const std::string& current_line = buffer.GetLineAt(cursor_.row_);
    std::vector<bool> current_flags = outside(current_line);
    std::size_t start_col = std::string::npos;
    char target = 0;
    for (std::size_t c = cursor_.column_; c < current_line.size(); ++c) {
        if (!current_flags[c]) {
            continue;
        }
        char ch = current_line[c];
        if (ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == '{' || ch == '}') {
            start_col = c;
            target = ch;
            break;
        }
    }
    if (start_col == std::string::npos) {
        return false;
    }

    char match = pair_of(target);
    bool forward = is_open(target);
    int depth = 0;
    if (forward) {
        for (std::size_t r = cursor_.row_; r < buffer.GetLineCount(); ++r) {
            const std::string& line = buffer.GetLineAt(r);
            std::vector<bool> flags = outside(line);
            std::size_t begin = (r == cursor_.row_) ? start_col : 0;
            for (std::size_t c = begin; c < line.size(); ++c) {
                if (!flags[c]) continue;
                char ch = line[c];
                if (ch == target) {
                    ++depth;
                }
                else if (ch == match) {
                    --depth;
                    if (depth == 0) {
                        cursor_.row_ = r;
                        cursor_.column_ = c;
                        desired_column_ = BufferColumnToRenderColumn(line, c);
                        return true;
                    }
                }
            }
        }
    }
    else {
        for (std::size_t r = cursor_.row_ + 1; r-- > 0;) {
            const std::string& line = buffer.GetLineAt(r);
            std::vector<bool> flags = outside(line);
            std::size_t begin = (r == cursor_.row_) ? start_col + 1 : line.size();
            for (std::size_t c = begin; c-- > 0;) {
                if (!flags[c]) continue;
                char ch = line[c];
                if (ch == target) {
                    ++depth;
                }
                else if (ch == match) {
                    --depth;
                    if (depth == 0) {
                        cursor_.row_ = r;
                        cursor_.column_ = c;
                        desired_column_ = BufferColumnToRenderColumn(line, c);
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

bool Window::MovePercentLine(const Buffer& buffer, std::size_t count) {
    if (count < 1 || count > 100) {
        return false;
    }

    std::size_t N = buffer.GetLineCount();
    std::size_t target = count * (N / 100) + (count * (N % 100) + 99) / 100;
    if (target < 1) {
        target = 1;
    }
    if (target > N) {
        target = N;
    }
    MoveGotoLine(buffer, target);
    return true;
}


// ===== 窗口滚动 =====

void Window::ScrollLines(const Buffer& buffer, long delta) {
    std::size_t N = buffer.GetLineCount();
    long new_top = static_cast<long>(viewport_.top_) + delta;
    if (new_top < 0) {
        new_top = 0;
    }
    if (static_cast<std::size_t>(new_top) >= N) {
        new_top = static_cast<long>(N > 0 ? N - 1 : 0);
    }
    viewport_.top_ = static_cast<std::size_t>(new_top);
    // 光标保护
    std::size_t min_row = viewport_.top_;
    std::size_t max_row = std::min(N - 1, viewport_.top_ + viewport_.rows_ - 1);
    if (cursor_.row_ < min_row || cursor_.row_ > max_row) {
        std::size_t target_row = (cursor_.row_ < min_row) ? min_row : max_row;
        const std::string& line = buffer.GetLineAt(target_row);
        std::size_t column = RenderColumnToBufferColumn(line, desired_column_);
        std::size_t max_col = line.empty() ? 0 : line.size() - 1;
        cursor_.row_ = target_row;
        cursor_.column_ = std::min(column, max_col);
    }
    EnsureCursorVisible(buffer);
}

void Window::ScrollHalfScreen(const Buffer& buffer, long delta) {
    if (delta == 0) {
        return;
    }
    long N = static_cast<long>(buffer.GetLineCount());
    long top = static_cast<long>(viewport_.top_) + delta;
    if (top < 0) top = 0;
    if (top >= N) top = N - 1;
    long row = static_cast<long>(cursor_.row_) + delta;
    if (row < 0) row = 0;
    if (row >= N) row = N - 1;
    viewport_.top_ = static_cast<std::size_t>(top);
    cursor_.row_ = static_cast<std::size_t>(row);
    const std::string& line = buffer.GetLineAt(cursor_.row_);
    std::size_t column = RenderColumnToBufferColumn(line, desired_column_);
    std::size_t max_column = line.empty() ? 0 : line.size() - 1;
    cursor_.column_ = std::min(column, max_column);
    EnsureCursorVisible(buffer);
}

void Window::AlignTop(const Buffer&) {
    viewport_.top_ = cursor_.row_;
}

void Window::AlignCenter(const Buffer&) {
    std::size_t h = viewport_.rows_;
    std::size_t mid = h / 2;
    if (h % 2 == 0) {
        if (cursor_.row_ >= mid) {
            viewport_.top_ = cursor_.row_ - (mid - 1);
        }
        else {
            viewport_.top_ = 0;
        }
    }
    else {
        if (cursor_.row_ >= mid) {
            viewport_.top_ = cursor_.row_ - mid;
        }
        else {
            viewport_.top_ = 0;
        }
    }
}

void Window::AlignBottom(const Buffer&) {
    if (viewport_.rows_ > 0) {
        if (cursor_.row_ + 1 >= viewport_.rows_) {
            viewport_.top_ = cursor_.row_ + 1 - viewport_.rows_;}

        else {
            viewport_.top_ = 0;
        }
    }
}

} // namespace sjtu
