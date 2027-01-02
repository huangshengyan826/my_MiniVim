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
} // namespace

void Window::Resize(ScreenSize terminal_size) {
    //底部留一行给命令或提示,其余作为正文区域;正文行数和列数都至少取1
    //修改视口即可
    viewport_.rows_ = std::max<std::size_t>(1, terminal_size.rows_ - 1);
    viewport_.columns_ = std::max<std::size_t>(1, terminal_size.columns_);
}

void Window::ApplyMotion(const Buffer& buffer, Motion motion) {
    ApplyMotion(buffer, motion, 1);
}

void Window::ApplyMotion(const Buffer& buffer, Motion motion, std::size_t count) {
    //1. 根据方向调用对应的移动函数,Basic中每次移动一步,在Advanced中你可以改变count/添加别的case
    //2. 将行列限制在Normal模式的合法范围内(Buffer应始终至少有一行)
    //3. 调整视口,让移动后的光标可见(EnsureCursorVisible)
    if (count == 0) {
        count = 1;
    }
    
    switch (motion){
        case Motion::Left: 
            MoveLeft(buffer,count);
            break;
        case Motion::Right: 
            MoveRight(buffer,count);
            break;
        case Motion::Up: 
            MoveUp(buffer,count);
            break;
        case Motion::Down: 
            MoveDown(buffer,count);
            break;
        
        case Motion::LineBegin:
            MoveLineBegin(buffer);
            break;  // 0
        case Motion::LineFirstNonBlank:
            MoveLineFirstNonBlank(buffer);
            break;  // ^
        case Motion::LineEnd:
            MoveLineEnd(buffer, count);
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
            MoveMatchBracket(buffer);
            break;  // %
        case Motion::PercentLine:
            MovePercentLine(buffer, count);
            break;  // [count]%

        default: break;
    }
    EnsureCursorVisible(buffer);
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
    if (display_col < viewport_.left_){
        viewport_.left_ = display_col;
    }
    else if (display_col >= viewport_.left_ + viewport_.columns_){
        viewport_.left_ = display_col - viewport_.columns_ + 1;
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

void Window::MoveLineEnd(const Buffer& buffer, std::size_t count) {
    std::size_t last_row = buffer.GetLineCount() - 1;
    if (count > 1) {
        if (cursor_.row_ == last_row) {
            desired_column_ = CURSWANT_MAX;
            return;
        }
        std::size_t target = cursor_.row_ + (count - 1);
        cursor_.row_ = std::min(target, last_row);
    }
    const std::string& line = buffer.GetLineAt(cursor_.row_);
    cursor_.column_ = line.empty() ? 0 : line.size() - 1;
    desired_column_ = CURSWANT_MAX;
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

void Window::MoveWord(const Buffer& buffer, std::size_t count, bool big_word, bool backward, bool dummy) {
    (void)dummy;
    if (count == 0) {
        count = 1;
    }

    for (std::size_t step = 0; step < count; ++step) {
        std::size_t r = cursor_.row_;
        std::size_t c = cursor_.column_;
        const std::string& line = buffer.GetLineAt(r);
        bool found = false;

        if (!backward) {
            if (!line.empty()) {
                if (!IsBlank(line[c])) {
                    char cur = line[c];
                    while (c < line.size() && !IsBlank(line[c]) && (big_word || SameWordClass(line[c], cur))) {
                        ++c;
                    }
                }
                else {
                    while (c < line.size() && IsBlank(line[c])) {
                        ++c;
                    }
                }

                while (c < line.size() && IsBlank(line[c])) {
                    ++c;
                }

                if (c < line.size()) {
                    cursor_.column_ = c;
                    found = true;
                }
            }

            if (!found) {
                bool moved = false;
                for (std::size_t nr = r + 1; nr < buffer.GetLineCount(); ++nr) {
                    const std::string& nl = buffer.GetLineAt(nr);
                    if (nl.empty()) {
                        cursor_.row_ = nr; cursor_.column_ = 0; moved = true;
                        break;
                    }

                    std::size_t cc = 0;
                    while (cc < nl.size() && IsBlank(nl[cc])) {
                        ++cc;
                    }
                    if (cc < nl.size()) {
                        cursor_.row_ = nr; cursor_.column_ = cc; moved = true;
                        break;
                    }
                }

                if (!moved) {
                    std::size_t lr = buffer.GetLineCount() - 1;
                    const std::string& ll = buffer.GetLineAt(lr);
                    cursor_.row_ = lr;
                    cursor_.column_ = ll.empty() ? 0 : ll.size() - 1;
                    break;
                }
            }
        }
        else {
            if (c > 0) {
                std::size_t p = c - 1;
                while (p > 0 && IsBlank(line[p])) {
                    --p;
                }

                if (!IsBlank(line[p])) {
                    char ch = line[p];
                    while (p > 0 && !IsBlank(line[p - 1]) && (big_word || SameWordClass(line[p - 1], ch))) {
                        --p;
                    }

                    cursor_.column_ = p;
                    found = true;
                }
            }

            if (!found) {
                bool moved = false;
                for (std::size_t back = 1; back <= r; ++back) {
                    std::size_t nr = r - back;
                    const std::string& nl = buffer.GetLineAt(nr);
                    if (nl.empty()) {
                        cursor_.row_ = nr; cursor_.column_ = 0; moved = true;
                        break;
                    }

                    std::size_t cc = nl.size();
                    while (cc > 0 && IsBlank(nl[cc - 1])) {
                        --cc;
                    }

                    if (cc > 0) {
                        std::size_t start = cc - 1;
                        char ch = nl[start];
                        while (start > 0 && !IsBlank(nl[start - 1]) && (big_word || SameWordClass(nl[start - 1], ch))) {
                            --start;
                        }

                        cursor_.row_ = nr;
                        cursor_.column_ = start;
                        moved = true;
                        break;
                    }
                }

                if (!moved) {
                    cursor_.row_ = 0;
                    cursor_.column_ = 0;
                    break;
                }
            }
        }
    }

    const std::string& line = buffer.GetLineAt(cursor_.row_);
    desired_column_ = BufferColumnToRenderColumn(line, cursor_.column_);
}

void Window::MoveWordEnd(const Buffer& buffer, std::size_t count, bool big_word) {
    if (count == 0) {
        count = 1;
    }

    for (std::size_t step = 0; step < count; ++step) {
        std::size_t r = cursor_.row_;
        std::size_t c = cursor_.column_;
        const std::string& line = buffer.GetLineAt(r);
        bool found = false;
        if (c < line.size()) {
            if (!IsBlank(line[c])) {
                char ch = line[c];
                while (c + 1 < line.size() && !IsBlank(line[c + 1]) && (big_word || SameWordClass(line[c + 1], ch))) {
                    ++c;
                }
            }
            
            std::size_t t = c;
            while (t < line.size() && IsBlank(line[t])) {
                ++t;
            }

            if (t < line.size()) {
                char ch = line[t];
                std::size_t e = t;
                while (e + 1 < line.size() && !IsBlank(line[e + 1]) && (big_word || SameWordClass(line[e + 1], ch))) {
                    ++e;
                }

                cursor_.column_ = e;
                found = true;
            }
        }

        if (!found) {
            bool moved = false;
            for (std::size_t nr = r + 1; nr < buffer.GetLineCount(); ++nr) {
                const std::string& nl = buffer.GetLineAt(nr);
                std::size_t t = 0;
                while (t < nl.size() && IsBlank(nl[t])) {
                    ++t;
                }

                if (t < nl.size()) {
                    char ch = nl[t];
                    std::size_t e = t;
                    while (e + 1 < nl.size() && !IsBlank(nl[e + 1]) && (big_word || SameWordClass(nl[e + 1], ch))) {
                        ++e;
                    }

                    cursor_.row_ = nr;
                    cursor_.column_ = e;
                    moved = true;
                    break;
                }
            }

            if (!moved) {
                std::size_t lr = buffer.GetLineCount() - 1;
                const std::string& ll = buffer.GetLineAt(lr);
                cursor_.row_ = lr;
                cursor_.column_ = ll.empty() ? 0 : ll.size() - 1;
                break;
            }
        }
    }

    const std::string& line = buffer.GetLineAt(cursor_.row_);
    desired_column_ = BufferColumnToRenderColumn(line, cursor_.column_);
}

void Window::MoveWordEndBackward(const Buffer& buffer, std::size_t count, bool big_word) {
    if (count == 0) {
        count = 1;
    }

    for (std::size_t step = 0; step < count; ++step) {
        std::size_t r = cursor_.row_;
        std::size_t c = cursor_.column_;
        const std::string& line = buffer.GetLineAt(r);
        bool found = false;

        if (c > 0) {
            std::size_t p = c - 1;
            while (p > 0 && IsBlank(line[p])) {
                --p;
            }

            if (!IsBlank(line[p])) {
                char ch = line[p];
                while (p > 0 && !IsBlank(line[p - 1]) && (big_word || SameWordClass(line[p - 1], ch))) {
                    --p;
                }

                if (p > 0) {
                    std::size_t q = p - 1;
                    while (q > 0 && IsBlank(line[q])) {
                        --q;
                    }
                    
                    if (!IsBlank(line[q])) {
                        cursor_.column_ = q;
                        found = true;
                    }
                }
            }
        }

        if (!found) {
            bool moved = false;
            for (std::size_t back = 1; back <= r; ++back) {
                std::size_t nr = r - back;
                const std::string& nl = buffer.GetLineAt(nr);
                if (nl.empty()) {
                    cursor_.row_ = nr; cursor_.column_ = 0; moved = true;
                    break;
                }

                std::size_t cc = nl.size();
                while (cc > 0 && IsBlank(nl[cc - 1])) {
                    --cc;
                }

                if (cc > 0) {
                    cursor_.row_ = nr;
                    cursor_.column_ = cc - 1;
                    moved = true;
                    break;
                }
            }

            if (!moved) {
                cursor_.row_ = 0;
                cursor_.column_ = 0;
                break;
            }
        }
    }

    const std::string& line = buffer.GetLineAt(cursor_.row_);
    desired_column_ = BufferColumnToRenderColumn(line, cursor_.column_);
}

void Window::MoveMatchBracket(const Buffer& buffer) {
    const std::string& line = buffer.GetLineAt(cursor_.row_);
    std::size_t start_col = std::string::npos;
    char target = 0;
    bool in_quote = false;
    for (std::size_t c = cursor_.column_; c < line.size(); ++c) {
        char ch = line[c];
        if (ch == '\\') {
            ++c;
            continue;
        }

        if (ch == '"') {
            in_quote = !in_quote;
            continue;
        }

        if (in_quote) {
            continue;
        }

        if (ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == '{' || ch == '}') {
            start_col = c; target = ch;
            break;
        }
    }

    if (start_col == std::string::npos) {
        return;
    }

    auto is_open = [](char c){ return c == '(' || c == '[' || c == '{'; };
    auto pair_of = [](char c)->char {
        switch (c) {
            case '(': return ')'; case '[': return ']'; case '{': return '}';
            case ')': return '('; case ']': return '['; case '}': return '{';
            default: return 0;
        }
    };

    char match = pair_of(target);
    struct Ch { std::size_t r, c; char ch; };
    std::vector<Ch> flat;
    for (std::size_t r = 0; r < buffer.GetLineCount(); ++r) {
        const std::string& l = buffer.GetLineAt(r);
        for (std::size_t c = 0; c < l.size(); ++c) {
            flat.push_back({r, c, l[c]});
        }
    }

    std::size_t start_idx = 0;
    for (std::size_t i = 0; i < flat.size(); ++i) {
        if (flat[i].r == cursor_.row_ && flat[i].c == start_col) {
            start_idx = i;
            break;
        }
    }

    bool forward = is_open(target);
    int depth = 0;
    for (std::size_t i = start_idx; ; ) {
        if (forward) {
            if (i >= flat.size()) {
                break;
            }

            char ch = flat[i].ch;
            if (ch == target) {
                ++depth;
            }
            else if (ch == match) {
                --depth;
                if (depth == 0) {
                    cursor_.row_ = flat[i].r; cursor_.column_ = flat[i].c;
                    desired_column_ = BufferColumnToRenderColumn(buffer.GetLineAt(cursor_.row_), cursor_.column_);
                    return;
                }
            }
            ++i;
        }
        else {
            if (i == 0) {
                break;
            }
            --i;
            char ch = flat[i].ch;
            if (ch == target) ++depth;
            else if (ch == match) {
                --depth;
                if (depth == 0) {
                    cursor_.row_ = flat[i].r; cursor_.column_ = flat[i].c;
                    desired_column_ = BufferColumnToRenderColumn(buffer.GetLineAt(cursor_.row_), cursor_.column_);
                    return;
                }
            }
        }
    }
}

void Window::MovePercentLine(const Buffer& buffer, std::size_t count) {
    if (count < 1 || count > 100) {
        return;
    }

    std::size_t N = buffer.GetLineCount();
    std::size_t target = (count * N + 99) / 100;
    if (target < 1) {
        target = 1;
    }
    if (target > N) {
        target = N;
    }
    MoveGotoLine(buffer, target);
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
}

void Window::ScrollHalfScreen(const Buffer& buffer, long delta) {
    ScrollLines(buffer, delta);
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
