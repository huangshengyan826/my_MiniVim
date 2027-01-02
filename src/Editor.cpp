#include "Editor.hpp"
#include "TextLayout.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <vector>

//以下提示均可用于Basic部分的实现,部分函数在Advanced部分中需要修改
//在该文件中,有些函数我们完整保留了正确的实现,有些函数去掉了一些,其余的完全需要你自己填写
namespace sjtu {

namespace {
//匿名namespace,提供了只给当前文件使用的辅助函数

std::string Trim(std::string value) {
    //去掉字符串两端的空白,保留中间的内容;全部是空白时返回空字符串
    //你可以分别从两端找到第一个非空白字符,注意反向迭代器转回正向迭代器时的边界
    auto not_space=[](char ch){
        return !std::isspace(static_cast<unsigned char>(ch));
    };
    
    auto left = std::find_if(value.begin(), value.end(), not_space);
    if(left==value.end()){
        return "";
    }
    
    auto right_rev = std::find_if(value.rbegin(), value.rend(), not_space);
    auto right=right_rev.base();
    return std::string(left, right);
}

//判断是否为ASCII可打印字符,Tab由插入模式另外处理
bool IsPrintable(char value) { return value >= 0x20U && value < 0x7FU; }

} // namespace

//用path初始化文件缓冲区,Terminal构造时会准备好终端输入环境
Editor::Editor(const std::filesystem::path& path) : buffer_(path), terminal_() {}

void Editor::Run() {
    //每轮先刷新画面,再读取并处理一个按键;退出循环后清屏
    terminal_.ClearScreen();
    while (running_) {
        RefreshScreen();
        ProcessKey(terminal_.ReadKey());
    }
    terminal_.ClearScreen();
}

//返回编辑器是否还需要继续运行
bool Editor::IsRunning() const noexcept { return false; }

void Editor::RefreshScreen() {
    //1. 获取终端大小(GetScreenSize),更新窗口可显示的范围,并让光标落在可见区域内
    //2. 把当前模式、命令和提示打包成RenderState
    //3. 让Renderer生成一帧字符串,再交给Terminal输出
    //这里是你唯一需要调用Terminal中的接口的地方,请调用WriteOutput
    window_.Resize(terminal_.GetScreenSize());
    window_.EnsureCursorVisible(buffer_);

    RenderState state;
    state.mode_ = mode_;
    state.command_ = command_;
    state.message_ = message_;

    terminal_.WriteOutput(renderer_.Render(buffer_,window_,state));
}


// ===== ProcessKey / Execute =====

void Editor::ProcessKey(KeyEvent key) {
    //1. (可选)先处理所有模式都能使用的Ctrl-Q,用于紧急退出
    //2. 按当前模式分发给命令行或插入模式的处理函数
    //3. Normal模式下清除旧提示,将按键交给parser,再执行生成的Action
    if(key.IsControl('q')) {
        running_ = false;
        return;
    }
    
    switch(mode_) {
        case Mode::Insert:
            HandleInsert(key);
            return;
        case Mode::CommandLine:
            HandleCommandLine(key);
            return;
        case Mode::Normal:
        default:
            break;
    }

    message_.clear();
    EditorAction action = normal_parser_.Feed(key);
    Execute(action);
}

void Editor::Execute(const EditorAction& action) {
    switch (action.kind_) {
        case ActionKind::None:
            return;
        case ActionKind::Move:
            if (action.motion_.has_value()) {
                if (*action.motion_ == Motion::SearchNext || *action.motion_ == Motion::SearchPrev) {
                    if (has_last_search_) {
                        bool fwd = (*action.motion_ == Motion::SearchNext) ? last_search_forward_ : !last_search_forward_;
                        DoSearch(last_search_pattern_, fwd, action.count_);
                    }
                }
                else {
                    window_.ApplyMotion(buffer_, *action.motion_, action.count_);
                }
            }
            return;
        case ActionKind::InsertBefore:
            EnterInsert(window_.GetCursor());
            return;
        case ActionKind::InsertAfter: {
            Position position = window_.GetCursor();
            const std::string& line = buffer_.GetLineAt(position.row_);
            if (!line.empty()) {
                position.column_++;
            }

            EnterInsert(position);
            return;
        }
        case ActionKind::EnterCommandLine:
            mode_ = Mode::CommandLine;
            command_.clear();
            message_.clear();
            return;
        case ActionKind::SetMark:
            marks_[action.char_arg_] = window_.GetCursor();
            return;
        case ActionKind::GotoMark: {
            auto it = marks_.find(action.char_arg_);
            if (it != marks_.end()) {
                window_.SetCursor(buffer_, it->second, false);
                window_.SetCurswant(BufferColumnToRenderColumn(buffer_.GetLineAt(it->second.row_), it->second.column_));
            }
            return;
        }
        case ActionKind::StartSearch:
            in_search_input_ = true;
            search_forward_ = action.search_forward_;
            search_pattern_.clear();
            message_.clear();
            return;

        case ActionKind::InsertLineBegin: { // I
            Position p = window_.GetCursor();
            const std::string& line = buffer_.GetLineAt(p.row_);
            std::size_t col = 0;
            while (col < line.size() && line[col] == ' ') ++col;
            if (col >= line.size()) col = 0;
            EnterInsert(Position{p.row_, col});
            return;
        }
        case ActionKind::InsertLineEnd: { // A
            Position p = window_.GetCursor();
            std::size_t len = buffer_.GetLineAt(p.row_).size();
            EnterInsert(Position{p.row_, len});
            return;
        }
        case ActionKind::OpenLineBelow:
            OpenLine(true);
            return;
        case ActionKind::OpenLineAbove:
            OpenLine(false);
            return;
        case ActionKind::DeleteChar:
            DoDeleteChar(action.count_);
            return;
        case ActionKind::DeleteCharBackward:
            DoDeleteCharBackward(action.count_);
            return;
        case ActionKind::ReplaceChar:
            DoReplaceChar(action.char_arg_, action.count_);
            return;
        case ActionKind::ToggleCase:
            DoToggleCase(action.count_);
            return;
        case ActionKind::JoinLines:
            DoJoinLines(action.count_);
            return;

        case ActionKind::Delete:
            DoDeleteMotion(action);
            return;
        case ActionKind::DeleteToEnd:
            DoDeleteToEnd(action.count_);
            return;

        case ActionKind::Change:
            DoChangeMotion(action);
            return;
        case ActionKind::ChangeToEnd:
            DoChangeToEnd(action.count_);
            return;
        
        case ActionKind::Yank:
            DoYankMotion(action);
            return;
        case ActionKind::YankLine:
            DoYankLine(action.count_);
            return;
        case ActionKind::Put:
            DoPut(action.count_, false);
            return;
        case ActionKind::PutBefore:
            DoPut(action.count_, true);
            return;

        case ActionKind::Indent:
            DoIndentMotion(action, true);
            return;
        case ActionKind::Outdent:
            DoIndentMotion(action, false);
            return;
        case ActionKind::IndentLine:
            DoIndentLine(action.count_, true);
            return;
        case ActionKind::OutdentLine:
            DoIndentLine(action.count_, false);
            return;

        case ActionKind::SetRegister:
            DoSetRegister(action.char_arg_);
            return;
        case ActionKind::StartRecord:
            DoStartRecord(action.char_arg_);
            return;
        case ActionKind::StopRecord:
            DoStopRecord();
            return;
        case ActionKind::ExecuteMacro:
            DoExecuteMacro(action.char_arg_, action.count_);
            return;
        case ActionKind::ExecuteLastMacro:
            if (last_recorded_register_ != 0) {
                DoExecuteMacro(last_recorded_register_, action.count_);
            }
            return;

        case ActionKind::Undo:
            DoUndo(action.count_);
            return;
        case ActionKind::Redo:
            DoRedo(action.count_);
            return;
        case ActionKind::UndoLine:
            DoUndoLine();
            return;

        case ActionKind::Repeat:
            DoRepeat(action.count_);
            return;

        case ActionKind::EnterVisual:
            EnterVisualMode(false, action.count_);
            return;
        case ActionKind::EnterVisualLine:
            EnterVisualMode(true, action.count_);
            return;

        case ActionKind::TextObject: {
            bool ok = false;
            Range r = ComputeTextObjectRange(action.textobj_kind_, action.textobj_delim_, action.count_, ok);
            if (ok && r.valid_) {
                window_.SetCursor(buffer_, r.end_, false);
            }
            return;
        }

        case ActionKind::ScrollTop:
            window_.AlignTop(buffer_);
            return;
        case ActionKind::ScrollCenter:
            window_.AlignCenter(buffer_);
            return;
        case ActionKind::ScrollBottom:
            window_.AlignBottom(buffer_);
            return;
        case ActionKind::ScrollLinesUp:
            window_.ScrollLines(buffer_, -static_cast<long>(action.count_));
            return;
        case ActionKind::ScrollLinesDown:
            window_.ScrollLines(buffer_, static_cast<long>(action.count_));
            return;
        case ActionKind::ScrollHalfUp: {
            std::size_t step = action.has_count_ ? action.count_ : std::max<std::size_t>(1, window_.GetViewport().rows_ / 2);
            window_.ScrollHalfScreen(buffer_, -static_cast<long>(step)); return;
        }
        case ActionKind::ScrollHalfDown: {
            std::size_t step = action.has_count_ ? action.count_ : std::max<std::size_t>(1, window_.GetViewport().rows_ / 2);
            window_.ScrollHalfScreen(buffer_, static_cast<long>(step)); return;
        }
        default: return;
    }
}


// ===== Insert =====

//Insert模式下Editor对于KeyEvent的处理.
void Editor::HandleInsert(KeyEvent key) {
    //在该函数中你需要同时照顾Buffer和Window的状态
    //1. 若是Escape退出插入模式
    //2. Enter在光标处分行,光标移动到新行开头
    //3. Backspace删除前一个字符;若在行首且不是第一行,则与上一行合并
    //4. 可打印字符和Tab插入当前位置,光标向后移动一列
    //修改内容后记得同步Window中的光标,插入模式允许光标位于line.size()
    Position cursor = window_.GetCursor();

    if (key.code_ == KeyCode::Escape) {
        LeaveInsert();
        return;
    }
    else if (key.code_ == KeyCode::Enter) {
        buffer_.SplitLine(cursor.row_, cursor.column_);
        window_.SetCursor(buffer_, Position{cursor.row_ + 1, 0}, true);
        insert_session_modified_ = true;
        return;
    }
    else if (key.code_ == KeyCode::Backspace) {
        if (cursor.column_ > 0) {
            buffer_.EraseCharacter(cursor.row_, cursor.column_ - 1);
            window_.SetCursor(buffer_, Position{cursor.row_, cursor.column_ - 1}, true);
            insert_session_modified_ = true;
        }
        else if (cursor.row_ > 0) {
            std::size_t prev_len = buffer_.GetLineAt(cursor.row_ - 1).size();
            buffer_.JoinLine(cursor.row_ - 1);
            window_.SetCursor(buffer_, Position{cursor.row_ - 1, prev_len}, true);
            insert_session_modified_ = true;
        }
    }
    else if (key.code_ == KeyCode::Delete) {
        // <Del>：删当前字符，或在行末删换行合并下一行
        const std::string& line = buffer_.GetLineAt(cursor.row_);
        if (cursor.column_ < line.size()) {
            buffer_.EraseCharacter(cursor.row_, cursor.column_);
            window_.SetCursor(buffer_, cursor, true);
            insert_session_modified_ = true;
        }
        else if (cursor.row_ + 1 < buffer_.GetLineCount()) {
            buffer_.JoinLine(cursor.row_);
            window_.SetCursor(buffer_, cursor, true);
            insert_session_modified_ = true;
        }
        return;
    }
    else if (key.code_ == KeyCode::Character) {
        if (key.value_ == '\t') {
            buffer_.InsertCharacter(cursor.row_, cursor.column_, '\t');
            window_.SetCursor(buffer_, Position{cursor.row_, cursor.column_ + 1}, true);
            insert_session_modified_ = true;
        }
        else if (IsPrintable(key.value_)) {
            buffer_.InsertCharacter(cursor.row_, cursor.column_, key.value_);
            window_.SetCursor(buffer_, Position{cursor.row_, cursor.column_ + 1}, true);
            insert_session_modified_ = true;
        }
        return;
    }
}

void Editor::EnterInsert(Position position) {
    mode_ = Mode::Insert;
    message_.clear();
    insert_session_modified_ = false;
    insert_session_active_ = true;
    window_.SetCursor(buffer_, position, true);
}

void Editor::LeaveInsert() {
    mode_ = Mode::Normal;
    Position cursor_position = window_.GetCursor();
    if (cursor_position.column_ > 0) {
        cursor_position.column_--;
    }

    window_.SetCursor(buffer_, cursor_position, false);
    insert_session_active_ = false;
}


// ===== CommandLine =====

void Editor::HandleCommandLine(KeyEvent key) {
    //命令内容保存在command_中,不修改Buffer
    //Escape取消命令,Enter执行命令,Backspace/Delete删除末尾字符,可打印字符追加到末尾
    //注意空命令不能再删除字符
    if (key.code_==KeyCode::Escape){
        LeaveCommandLine();
        return;
    }
    else if (key.code_==KeyCode::Enter){
        ExecuteCommandLine();
        return;
    }
    else if (key.code_==KeyCode::Backspace || key.code_ == KeyCode::Delete){
        if(!command_.empty()){
            command_.pop_back();
        }
        return;
    }
    else if(key.code_==KeyCode::Character && IsPrintable(key.value_)){
        command_.push_back(key.value_);
    }
}

void Editor::ExecuteCommandLine() {
    //1. 保存去掉首尾空白后的命令(用trim),再退出命令行模式,因为退出会清空command_
    //2. 空命令直接返回,否则按第一个空格或Tab拆成命令名和参数
    //3. 在Basic部分中你会发现最后命令就一个命令名,直接根据要求的命令名执行
    //4. 无法识别的命令写入message_,供下一次刷新显示
    std::string command = Trim(command_);
    LeaveCommandLine();

    if (command.empty()){
        return;
    }

    std::string name = command;
    std::string arg;
    auto sep = command.find_first_of(" \t");
    if(sep != std::string::npos) {
        name = command.substr(0, sep);
        arg = Trim(command.substr(sep + 1));
    }

    if (name == "w" ) {
        SaveBuffer(arg.empty() ? std::filesystem::path{} : std::filesystem::path{arg});
    }
    else if (name=="wq"){
        if (SaveBuffer(arg.empty() ? std::filesystem::path{} : std::filesystem::path{arg})){
            running_ = false;
        }
    }
    else if (name=="q!" || name=="quit!"){
        running_ = false;
    }
    else{
        message_ = "Unknown command: " + name;
    }

}

void Editor::LeaveCommandLine() {
    //恢复Normal模式并清空正在输入的命令
    mode_ = Mode::Normal;
    message_.clear();
}


bool Editor::SaveBuffer(const std::filesystem::path& path) {
    //1. path为空时调用Save,否则调用SaveAs
    //2. 捕获保存时的异常,把错误写入message_并返回false
    //3. 成功后生成包含文件名和行数的提示,返回true,供wq判断是否可以退出
    try{
        if (path.empty()){
            buffer_.Save();
        }
        else {
            buffer_.SaveAs(path);
        }
    }
    catch(const std::exception& e){
        message_ = "Save failed:" + std::string(e.what());
        return false;
    }

    message_ = "\"" + buffer_.GetDisplayName() + "\"saved" + std::to_string(buffer_.GetLineCount()) + "L written";
    return true;
}


// ===== Search =====

void Editor::HandleSearchInput(KeyEvent key) {
    if (key.code_ == KeyCode::Escape) {
        in_search_input_ = false;
        search_pattern_.clear();
        return;
    }
    if (key.code_ == KeyCode::Enter) {
        std::string pat = search_pattern_;
        in_search_input_ = false;
        search_pattern_.clear();
        if (pat.empty()) {
            if (!has_last_search_) {
                return;
            }
            pat = last_search_pattern_;
        }
        else {
            last_search_pattern_ = pat;
            has_last_search_ = true;
        }

        last_search_forward_ = search_forward_;
        DoSearch(pat, search_forward_, 1);
        return;
    }

    if (key.code_ == KeyCode::Backspace) {
        if (!search_pattern_.empty()) {
            search_pattern_.pop_back();
        }
        return;
    }

    if (key.code_ == KeyCode::Character && IsPrintable(key.value_)) {
        search_pattern_.push_back(key.value_);
    }
}

void Editor::DoSearch(const std::string& pattern, bool forward, std::size_t count) {
    if (pattern.empty()) {
        return;
    }

    struct Match { std::size_t r, c; };
    std::vector<Match> matches;
    for (std::size_t r = 0; r < buffer_.GetLineCount(); ++r) {
        const std::string& line = buffer_.GetLineAt(r);
        if (line.empty()) {
            continue;
        }

        for (std::size_t c = 0; c + pattern.size() <= line.size(); ++c) {
            if (line.compare(c, pattern.size(), pattern) == 0) {
                matches.push_back({r, c});
            }
        }
    }

    if (matches.empty()) {
        return;
    }

    Position cur = window_.GetCursor();
    auto less = [](const Match& m, const Position& p) {
        return m.r < p.row_ || (m.r == p.row_ && m.c < p.column_);
    };
    std::size_t n = matches.size();
    std::size_t idx = 0;

    if (forward) {
        std::size_t lo = 0, hi = n;
        while (lo < hi) {
            std::size_t mid = (lo + hi) / 2;
            if (less(matches[mid], cur)) {
                lo = mid + 1;
            }
            else {
                hi = mid;
            }
        }

        idx = lo;
        if (idx < n && matches[idx].r == cur.row_ && matches[idx].c == cur.column_) {
            ++idx;
        }
        if (idx >= n) {
            idx = 0;
        }
    }
    else {
        std::size_t lo = 0, hi = n;
        while (lo < hi) {
            std::size_t mid = (lo + hi) / 2;
            if (less(matches[mid], cur)) {
                lo = mid + 1;
            }
            else {
                hi = mid;
            }
        }

        if (lo == 0) {
            idx = n - 1;
        }
        else {
            idx = lo - 1;
        }
    }

    std::size_t steps = (count == 0) ? 0 : count - 1;
    if (forward) {
        idx = (idx + steps) % n;
    }
    else {
        std::size_t back = steps % n;
        idx = (idx + n - back) % n;
    }

    Position target{matches[idx].r, matches[idx].c};
    window_.SetCursor(buffer_, target, false);
    window_.SetCurswant(BufferColumnToRenderColumn(buffer_.GetLineAt(target.row_), target.column_));
}


// ===== edits (all with undo snapshot) =====

void Editor::OpenLine(bool below) {
    Position p = window_.GetCursor();
    std::size_t insert_row = below ? p.row_ + 1 : p.row_;
    buffer_.InsertLine(insert_row, "");
    EnterInsert(Position{insert_row, 0});
}

void Editor::DoDeleteChar(std::size_t count) {
    Position p = window_.GetCursor();
    const std::string& line = buffer_.GetLineAt(p.row_);
    if (line.empty()) {
        return;
    }

    std::size_t del = std::min(count, line.size() - p.column_);
    for (std::size_t i = 0; i < del; ++i) {
        buffer_.EraseCharacter(p.row_, p.column_);
    }

    const std::string& nl = buffer_.GetLineAt(p.row_);
    if (p.column_ >= nl.size() && !nl.empty()) {
        window_.SetCursor(buffer_, Position{p.row_, nl.size() - 1}, false);
    }
    else {
        window_.SetCursor(buffer_, Position{p.row_, p.column_}, false);
    }
}

void Editor::DoDeleteCharBackward(std::size_t count) {
    Position p = window_.GetCursor();
    if (p.column_ == 0) {
        return;
    }

    std::size_t del = std::min(count, p.column_);
    for (std::size_t i = 0; i < del; ++i) {
        buffer_.EraseCharacter(p.row_, p.column_ - 1 - i);
    }

    window_.SetCursor(buffer_, Position{p.row_, p.column_ - del}, false);
}

void Editor::DoReplaceChar(char ch, std::size_t count) {
    Position p = window_.GetCursor();
    const std::string& line = buffer_.GetLineAt(p.row_);
    if (line.empty() || p.column_ + count > line.size()) {
        return;
    }

    std::string newline = line;
    for (std::size_t i = 0; i < count; ++i) {
        newline[p.column_ + i] = ch;
    }

    buffer_.SetLine(p.row_, newline);
    window_.SetCursor(buffer_, Position{p.row_, p.column_ + count - 1}, false);
}

void Editor::DoToggleCase(std::size_t count) {
    Position p = window_.GetCursor();
    std::string line = buffer_.GetLineAt(p.row_);
    if (line.empty()) {
        return;
    }

    std::size_t n = std::min(count, line.size() - p.column_);
    bool changed = false;
    for (std::size_t i = 0; i < n; ++i) {
        char& c = line[p.column_ + i];
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
            changed = true;
        }
        else if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
            changed = true;
        }
    }

    if (changed) {
        buffer_.SetLine(p.row_, line);
    }

    std::size_t target = p.column_ + n;
    if (target >= line.size()) {
        target = line.size() - 1;
    }
    
    window_.SetCursor(buffer_, Position{p.row_, target}, false);
}

void Editor::DoJoinLines(std::size_t count) {
    std::size_t join_count = std::max<std::size_t>(2, count);
    Position p = window_.GetCursor();
    std::size_t row = p.row_;
    std::size_t merged_len = buffer_.GetLineAt(row).size();
    std::size_t last_append_start = merged_len;

    for (std::size_t k = 1; k < join_count && row + 1 < buffer_.GetLineCount(); ++k) {
        std::string cur = buffer_.GetLineAt(row);
        std::string next = buffer_.GetLineAt(row + 1);

        std::size_t idx = 0;
        while (idx < next.size() && (next[idx] == ' ' || next[idx] == '\t')) {
            ++idx;
        }

        std::string trimmed = next.substr(idx);

        std::size_t append_pos = cur.size();
        if (!trimmed.empty()) {
            bool cur_nonempty = !cur.empty();
            bool cur_tail_blank = cur_nonempty && (cur.back() == ' ' || cur.back() == '\t');
            if (cur_nonempty && !cur_tail_blank && trimmed[0] != ')') {
                cur.push_back(' ');
                append_pos = cur.size();
            }

            if (cur.size() == append_pos && cur_nonempty && !cur_tail_blank && trimmed[0] == ')') {
                append_pos = cur.size();
            }

            cur += trimmed;
            if (append_pos == cur.size() - trimmed.size() && append_pos != last_append_start) {}
        }

        buffer_.SetLine(row, cur);
        buffer_.EraseLine(row + 1);
        merged_len = cur.size();
        last_append_start = append_pos;
    }

    std::size_t final_len = buffer_.GetLineAt(row).size();
    std::size_t target_col = last_append_start;
    if (target_col >= final_len) {
        target_col = final_len == 0 ? 0 : final_len - 1;
    }
    
    window_.SetCursor(buffer_, Position{row, target_col}, false);
}


// ===== P3a =====

void Editor::WriteRegister(const std::string& text, bool linewise) {
    unnamed_register_.text_ = text;
    unnamed_register_.linewise_ = linewise;
    unnamed_register_.empty_ = text.empty();
}

std::string Editor::RegisterText(bool& linewise) const {
    linewise = unnamed_register_.linewise_;
    return unnamed_register_.text_;
}

Range Editor::ComputeMotionRange(const Motion& motion, std::size_t count, bool& ok) {
    ok = true;
    Position start = window_.GetCursor();
    Range r;
    r.start_ = start;

    Position saved_cursor = window_.GetCursor();
    std::size_t saved_curswant = window_.GetCurswant();

    window_.ApplyMotion(buffer_, motion, count);
    Position end = window_.GetCursor();

    window_.SetCursorKeepCurswant(buffer_, saved_cursor, false);
    window_.SetCurswant(saved_curswant);

    RangeType type = RangeType::CharacterwiseExclusive;
    switch (motion) {
        case Motion::Down:
        case Motion::Up:
        case Motion::GotoFirstLine:
        case Motion::GotoLastLine:
        case Motion::GotoLine:
        case Motion::PercentLine:
            type = RangeType::Linewise;
            break;
        case Motion::LineEnd:
        case Motion::MatchBracket:
            type = RangeType::CharacterwiseInclusive;
            break;
        default:
            type = RangeType::CharacterwiseExclusive;
            break;
    }

    r.type_ = type;
    if (end.row_ < start.row_ || (end.row_ == start.row_ && end.column_ < start.column_)) {
        std::swap(r.start_, end);
    }

    r.end_ = end;
    r.valid_ = true;
    return r;
}

void Editor::DoDeleteMotion(const EditorAction& action) {
    if (action.char_arg_ == 'd') {
        std::size_t cnt = action.count_;
        Position start = window_.GetCursor();
        std::size_t last_row = std::min(start.row_ + cnt - 1, buffer_.GetLineCount() - 1);
        std::size_t first_row = start.row_;
        std::string removed;
        for (std::size_t r = first_row; r <= last_row; ++r) {
            removed += buffer_.GetLineAt(r);
            if (r < last_row) {
                removed += '\n';
            }
        }

        WriteRegister(removed, true);
        for (std::size_t r = first_row; r <= last_row; ++r) {
            buffer_.EraseLine(first_row);
        }

        buffer_.EnsureNonEmpty();
        std::size_t target_row = std::min(first_row, buffer_.GetLineCount() - 1);
        const std::string& line = buffer_.GetLineAt(target_row);
        std::size_t col = 0;
        while (col < line.size() && line[col] == ' ') {
            ++col;
        }

        if (col >= line.size()) {
            col = line.empty() ? 0 : line.size() - 1;
        }

        window_.SetCursor(buffer_, Position{target_row, col}, false);
        return;
    }

    if (!action.motion_.has_value()) {
        return;
    }

    bool ok = false;
    Range r = ComputeMotionRange(*action.motion_, action.motion_count_, ok);
    if (!ok) {
        return;
    }

    if (r.type_ == RangeType::Linewise) {
        std::size_t r1 = r.start_.row_;
        std::size_t r2 = r.end_.row_;
        std::string removed;
        for (std::size_t row = r1; row <= r2; ++row) {
            removed += buffer_.GetLineAt(row);
            if (row < r2) {
                removed += '\n';
            }
        }

        WriteRegister(removed, true);
        for (std::size_t row = r1; row <= r2; ++row) {
            buffer_.EraseLine(r1);
        }

        buffer_.EnsureNonEmpty();
        std::size_t target_row = std::min(r1, buffer_.GetLineCount() - 1);
        const std::string& line = buffer_.GetLineAt(target_row);
        std::size_t col = 0;
        while (col < line.size() && line[col] == ' ') {
            ++col;
        }

        if (col >= line.size()) {
            col = line.empty() ? 0 : line.size() - 1;
        }

        window_.SetCursor(buffer_, Position{target_row, col}, false);
        return;
    }

    Position s = r.start_, e = r.end_;
    bool inclusive = (r.type_ == RangeType::CharacterwiseInclusive);
    if (!inclusive && s.row_ == e.row_ && s.column_ == e.column_) {
        return;
    }

    std::string removed;
    if (s.row_ == e.row_) {
        const std::string& line = buffer_.GetLineAt(s.row_);
        std::size_t end_col = e.column_ + (inclusive ? 1 : 0);
        if (end_col > line.size()) {
            end_col = line.size();
        }

        if (s.column_ <= end_col) {
            removed = line.substr(s.column_, end_col - s.column_);
        }

        buffer_.EraseRange(Position{s.row_, s.column_}, Position{s.row_, end_col});
    }
    else {
        removed += buffer_.GetLineAt(s.row_).substr(s.column_);
        removed += '\n';
        for (std::size_t row = s.row_ + 1; row < e.row_; ++row) {
            removed += buffer_.GetLineAt(row);
            removed += '\n';
        }

        std::size_t end_col = e.column_ + (inclusive ? 1 : 0);
        if (end_col > buffer_.GetLineAt(e.row_).size()) {
            end_col = buffer_.GetLineAt(e.row_).size();
        }

        removed += buffer_.GetLineAt(e.row_).substr(0, end_col);
        buffer_.EraseRange(Position{s.row_, s.column_}, Position{e.row_, end_col});
    }

    WriteRegister(removed, false);

    buffer_.EnsureNonEmpty();
    std::size_t row = std::min(s.row_, buffer_.GetLineCount() - 1);
    const std::string& line = buffer_.GetLineAt(row);
    std::size_t col = std::min(s.column_, line.empty() ? 0 : line.size() - 1);
    window_.SetCursor(buffer_, Position{row, col}, false);
}

void Editor::DoDeleteToEnd(std::size_t count) {
    Position start = window_.GetCursor();
    std::size_t last_row = std::min(start.row_ + count - 1, buffer_.GetLineCount() - 1);
    std::string removed;
    const std::string& first = buffer_.GetLineAt(start.row_);
    removed += first.substr(start.column_);
    if (last_row > start.row_) {
        removed += '\n';
        for (std::size_t r = start.row_ + 1; r <= last_row; ++r) {
            removed += buffer_.GetLineAt(r);
            if (r < last_row) {
                removed += '\n';
            }
        }
    }

    WriteRegister(removed, false);

    buffer_.EraseRange(Position{start.row_, start.column_}, Position{start.row_, first.size()});
    for (std::size_t r = start.row_ + 1; r <= last_row && start.row_ + 1 < buffer_.GetLineCount(); ++r) {
        buffer_.EraseLine(start.row_ + 1);
    }

    buffer_.EnsureNonEmpty();
    const std::string& line = buffer_.GetLineAt(start.row_);
    std::size_t col = (start.column_ >= line.size() && !line.empty()) ? line.size() - 1 : start.column_;
    if (line.empty()) {
        col = 0;
    }

    window_.SetCursor(buffer_, Position{start.row_, col}, false);
}

void Editor::DoChangeMotion(const EditorAction& action) {
    // cc / [count]cc：删除行，留空行，进入 Insert
    if (action.char_arg_ == 'c') {
        std::size_t cnt = action.count_;
        Position start = window_.GetCursor();
        std::size_t last_row = std::min(start.row_ + cnt - 1, buffer_.GetLineCount() - 1);
        std::size_t first_row = start.row_;
        std::string removed;
        for (std::size_t r = first_row; r <= last_row; ++r) {
            removed += buffer_.GetLineAt(r);
            if (r < last_row) {
                removed += '\n';
            }
        }

        WriteRegister(removed, true);
        // 删除这些行，但保留一行空行
        for (std::size_t r = first_row; r <= last_row; ++r) {
            buffer_.EraseLine(first_row);
        }

        buffer_.InsertLine(first_row, "");
        buffer_.EnsureNonEmpty();
        EnterInsert(Position{first_row, 0});
        return;
    }

    if (!action.motion_.has_value()) {
        return;
    }

    // cw / cW 特例：非空白上等价 ce / cE
    Motion motion = *action.motion_;
    std::size_t motion_count = action.motion_count_;
    if (motion == Motion::WordForward || motion == Motion::WORDForward) {
        Position cur = window_.GetCursor();
        const std::string& line = buffer_.GetLineAt(cur.row_);
        bool on_nonblank = cur.column_ < line.size() && line[cur.column_] != ' ' && line[cur.column_] != '\t';
        if (on_nonblank) {
            motion = (motion == Motion::WordForward) ? Motion::WordEnd : Motion::WORDEnd;
        }
    }

    bool ok = false;
    Range r = ComputeMotionRange(motion, motion_count, ok);
    if (!ok) {
        return;
    }

    if (r.type_ == RangeType::Linewise) {
        std::size_t r1 = r.start_.row_;
        std::size_t r2 = r.end_.row_;
        std::string removed;
        for (std::size_t row = r1; row <= r2; ++row) {
            removed += buffer_.GetLineAt(row);
            if (row < r2) {
                removed += '\n';
            }
        }

        WriteRegister(removed, true);
        for (std::size_t row = r1; row <= r2; ++row) {
            buffer_.EraseLine(r1);
        }

        buffer_.InsertLine(r1, "");
        EnterInsert(Position{r1, 0});
        return;
    }

    Position s = r.start_, e = r.end_;
    bool inclusive = (r.type_ == RangeType::CharacterwiseInclusive);
    // 空 exclusive 范围：不删，直接当前位置进入 Insert
    if (!inclusive && s.row_ == e.row_ && s.column_ == e.column_) {
        EnterInsert(s);
        return;
    }

    std::string removed;
    Position insert_pos = s;
    if (s.row_ == e.row_) {
        const std::string& line = buffer_.GetLineAt(s.row_);
        std::size_t end_col = e.column_ + (inclusive ? 1 : 0);
        if (end_col > line.size()) {
            end_col = line.size();
        }
        if (s.column_ <= end_col) {
            removed = line.substr(s.column_, end_col - s.column_);
        }

        buffer_.EraseRange(Position{s.row_, s.column_}, Position{s.row_, end_col});
    }
    else {
        removed += buffer_.GetLineAt(s.row_).substr(s.column_);
        removed += '\n';
        for (std::size_t row = s.row_ + 1; row < e.row_; ++row) {
            removed += buffer_.GetLineAt(row);
            removed += '\n';
        }

        std::size_t end_col = e.column_ + (inclusive ? 1 : 0);
        if (end_col > buffer_.GetLineAt(e.row_).size()) {
            end_col = buffer_.GetLineAt(e.row_).size();
        }

        removed += buffer_.GetLineAt(e.row_).substr(0, end_col);
        buffer_.EraseRange(Position{s.row_, s.column_}, Position{e.row_, end_col});
    }

    WriteRegister(removed, false);

    // 在 range 起点进入 Insert
    buffer_.EnsureNonEmpty();
    std::size_t row = std::min(insert_pos.row_, buffer_.GetLineCount() - 1);
    std::size_t col = std::min(insert_pos.column_, buffer_.GetLineAt(row).size());
    EnterInsert(Position{row, col});
}

void Editor::DoChangeToEnd(std::size_t count) {
    Position start = window_.GetCursor();
    std::size_t last_row = std::min(start.row_ + count - 1, buffer_.GetLineCount() - 1);
    std::string removed;
    const std::string& first = buffer_.GetLineAt(start.row_);
    removed += first.substr(start.column_);
    if (last_row > start.row_) {
        removed += '\n';
        for (std::size_t r = start.row_ + 1; r <= last_row; ++r) {
            removed += buffer_.GetLineAt(r);
            if (r < last_row) {
                removed += '\n';
            }
        }
    }

    WriteRegister(removed, false);

    buffer_.EraseRange(Position{start.row_, start.column_}, Position{start.row_, first.size()});
    for (std::size_t r = start.row_ + 1; r <= last_row && start.row_ + 1 < buffer_.GetLineCount(); ++r) {
        buffer_.EraseLine(start.row_ + 1);
    }
    
    buffer_.EnsureNonEmpty();
    std::size_t col = std::min(start.column_, buffer_.GetLineAt(start.row_).size());
    EnterInsert(Position{start.row_, col});
}

void Editor::DoYankMotion(const EditorAction& action) {
    if (!action.motion_.has_value()) {
        return;
    }
    bool ok = false;
    Position saved_cursor = window_.GetCursor();
    std::size_t saved_curswant = window_.GetCurswant();
    Range r = ComputeMotionRange(*action.motion_, action.motion_count_, ok);
    if (!ok) {
        return;
    }

    if (r.type_ == RangeType::Linewise) {
        std::size_t r1 = r.start_.row_;
        std::size_t r2 = r.end_.row_;
        std::string text;
        for (std::size_t row = r1; row <= r2; ++row) {
            text += buffer_.GetLineAt(row);
            if (row < r2) {
                text += '\n';
            }
        }
        WriteRegister(text, true);

        if (r.start_.row_ < saved_cursor.row_) {
            window_.SetCursor(buffer_, r.start_, false);
        }
        else {
            window_.SetCursor(buffer_, saved_cursor, false);
        }
        window_.SetCurswant(saved_curswant);
        return;
    }

    Position s = r.start_, e = r.end_;
    bool inclusive = (r.type_ == RangeType::CharacterwiseInclusive);
    std::string text;
    if (s.row_ == e.row_) {
        const std::string& line = buffer_.GetLineAt(s.row_);
        std::size_t end_col = e.column_ + (inclusive ? 1 : 0);
        if (end_col > line.size()) {
            end_col = line.size();
        }
        if (s.column_ <= end_col) {
            text = line.substr(s.column_, end_col - s.column_);
        }
    }
    else {
        text += buffer_.GetLineAt(s.row_).substr(s.column_);
        text += '\n';
        for (std::size_t row = s.row_ + 1; row < e.row_; ++row) {
            text += buffer_.GetLineAt(row);
            text += '\n';
        }
        std::size_t end_col = e.column_ + (inclusive ? 1 : 0);
        if (end_col > buffer_.GetLineAt(e.row_).size()) {
            end_col = buffer_.GetLineAt(e.row_).size();
        }

        text += buffer_.GetLineAt(e.row_).substr(0, end_col);
    }
    WriteRegister(text, false);
    window_.SetCursor(buffer_, s, false);
}

void Editor::DoYankLine(std::size_t count) {
    Position start = window_.GetCursor();
    std::size_t cnt = std::max<std::size_t>(1, count);
    std::size_t last_row = std::min(start.row_ + cnt - 1, buffer_.GetLineCount() - 1);
    std::string text;
    for (std::size_t row = start.row_; row <= last_row; ++row) {
        text += buffer_.GetLineAt(row);
        if (row < last_row) {
            text += '\n';
        }
    }
    WriteRegister(text, true);
}

void Editor::DoPut(std::size_t count, bool before) {
    if (unnamed_register_.empty_) {
        return;
    }
    std::size_t cnt = std::max<std::size_t>(1, count);
    std::string text = unnamed_register_.text_;
    bool linewise = unnamed_register_.linewise_;
    Position cur = window_.GetCursor();

    if (linewise) {
        std::string block;
        for (std::size_t i = 0; i < cnt; ++i) {
            if (i > 0) {
                block += '\n';
            }
            block += text;
        }

        std::vector<std::string> lines;
        std::size_t pos = 0;
        while (true) {
            auto nl = block.find('\n', pos);
            if (nl == std::string::npos) {
                lines.push_back(block.substr(pos));
                break;
            }
            lines.push_back(block.substr(pos, nl - pos));
            pos = nl + 1;
        }

        std::size_t insert_row = before ? cur.row_ : cur.row_ + 1;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            buffer_.InsertLine(insert_row + i, lines[i]);
        }

        std::size_t target_row = insert_row;
        const std::string& line = buffer_.GetLineAt(target_row);
        std::size_t col = 0;
        while (col < line.size() && line[col] == ' ') {
            ++col;
        }
        if (col >= line.size()) {
            col = line.empty() ? 0 : line.size() - 1;
        }

        window_.SetCursor(buffer_, Position{target_row, col}, false);
        return;
    }

    // characterwise
    std::string block;
    for (std::size_t i = 0; i < cnt; ++i) {
        block += text;
    }

    const std::string& line = buffer_.GetLineAt(cur.row_);
    std::size_t insert_col = before ? cur.column_ : (line.empty() ? 0 : cur.column_ + 1);
    if (insert_col > line.size()) {
        insert_col = line.size();
    }

    std::size_t row = cur.row_;
    std::size_t col = insert_col;
    std::size_t last_inserted_row = row;
    std::size_t last_inserted_col = col;
    for (char ch : block) {
        if (ch == '\n') {
            buffer_.SplitLine(row, col);
            ++row;
            col = 0;
        }
        else {
            buffer_.InsertCharacter(row, col, ch);
            ++col;
            last_inserted_row = row;
            last_inserted_col = col;
        }
    }

    std::size_t target_row = last_inserted_row;
    const std::string& tl = buffer_.GetLineAt(target_row);
    std::size_t target_col = (last_inserted_col > 0) ? last_inserted_col - 1 : 0;
    if (target_col >= tl.size()) {
        target_col = tl.empty() ? 0 : tl.size() - 1;
    }

    window_.SetCursor(buffer_, Position{target_row, target_col}, false);
    CommitModification(window_.GetCursor());
}

void Editor::ApplyIndentRows(std::size_t row_begin, std::size_t row_end, bool right) {
    if (row_begin > row_end) {
        std::swap(row_begin, row_end);
    }
    for (std::size_t r = row_begin; r <= row_end && r < buffer_.GetLineCount(); ++r) {
        std::string line = buffer_.GetLineAt(r);
        if (line.empty()) {
            continue;
        }

        std::size_t w = 0;
        while (w < line.size() && line[w] == ' ') {
            ++w;
        }
        
        std::string rest = line.substr(w);
        std::size_t new_w = right ? (w + 4) : (w >= 4 ? w - 4 : 0);
        std::string newline(new_w, ' ');
        newline += rest;
        buffer_.SetLine(r, newline);
    }

    std::size_t r = row_begin;
    const std::string& line = buffer_.GetLineAt(r);
    std::size_t col = 0;
    while (col < line.size() && line[col] == ' ') {
        ++col;
    }
    if (col >= line.size()) {
        col = line.empty() ? 0 : line.size() - 1;
    }

    window_.SetCursor(buffer_, Position{r, col}, false);
}

void Editor::DoIndentLine(std::size_t count, bool right) {
    Position p = window_.GetCursor();
    std::size_t cnt = std::max<std::size_t>(1, count);
    std::size_t last_row = std::min(p.row_ + cnt - 1, buffer_.GetLineCount() - 1);
    ApplyIndentRows(p.row_, last_row, right);
}

void Editor::DoIndentMotion(const EditorAction& action, bool right) {
    if (!action.motion_.has_value()) {
        return;
    }
    bool ok = false;
    Range r = ComputeMotionRange(*action.motion_, action.motion_count_, ok);
    if (!ok) {
        return;
    }

    std::size_t r1 = r.start_.row_;
    std::size_t r2 = r.end_.row_;

    if (r.type_ == RangeType::CharacterwiseExclusive &&
        r.end_.row_ > r.start_.row_ && r.end_.column_ == 0) {
        if (r2 == 0) {
            return;
        }
        --r2;
    }

    if (r.type_ != RangeType::Linewise &&
        r.start_.row_ == r.end_.row_ && r.start_.column_ == r.end_.column_) {
        return;
    }

    if (r1 > r2) {
        return;
    }
    ApplyIndentRows(r1, r2, right);
    CommitModification(window_.GetCursor());
}

void Editor::DoSetRegister(char reg) {
    if (reg >= 'a' && reg <= 'z') {
        active_register_ = reg;
    }
    else {
        active_register_ = 0;
    }
}

void Editor::DoStartRecord(char reg) {
    if (reg < 'a' || reg > 'z') {
        return;
    }
    recording_ = true;
    recording_register_ = reg;
    current_record_.clear();
}

void Editor::DoStopRecord() {
    if (!recording_) {
        return;
    }

    recording_ = false;
    if (recording_register_ >= 'a' && recording_register_ <= 'z') {
        macros_[recording_register_ - 'a'] = current_record_;
        last_recorded_register_ = recording_register_;
    }
    current_record_.clear();
    recording_register_ = 0;
}

void Editor::DoExecuteMacro(char reg, std::size_t count) {
    if (reg < 'a' || reg > 'z') {
        return;
    }
    if (macro_depth_ > 64) {
        return;
    }
    std::vector<KeyEvent> seq = macros_[reg - 'a'];
    if (seq.empty()) {
        return;
    }

    std::size_t cnt = std::max<std::size_t>(1, count);
    ++macro_depth_;
    bool prev_replay = in_macro_replay_;
    in_macro_replay_ = true;

    for (std::size_t i = 0; i < cnt; ++i) {
        for (KeyEvent key : seq) {
            ProcessKey(key);
            if (!running_) {
                break;
            }
        }
        if (!running_) {
            break;
        }
    }
    in_macro_replay_ = prev_replay;
    --macro_depth_;
}


// ===== undo/redo =====

std::vector<std::string> Editor::CurrentLines() const {
    std::vector<std::string> v;
    v.reserve(buffer_.GetLineCount());
    for (std::size_t r = 0; r < buffer_.GetLineCount(); ++r) {
        v.push_back(buffer_.GetLineAt(r));
    }
    return v;
}

void Editor::ApplyLines(const std::vector<std::string>& lines) {
    std::size_t n = buffer_.GetLineCount();
    std::size_t m = lines.size();
    for (std::size_t r = 0; r < std::min(n, m); ++r) {
        buffer_.SetLine(r, lines[r]);
    }
    if (m > n) {
        for (std::size_t r = n; r < m; ++r) {
            buffer_.InsertLine(r, lines[r]);
        }
    }
    else if (n > m) {
        for (std::size_t r = n; r > m; --r) {
            buffer_.EraseLine(r - 1);
        }
    }
    buffer_.EnsureNonEmpty();
}

void Editor::SnapshotBeforeModification(Position restore_cursor) {
    if (applying_history_) {
        return;
    }
    pending_before_lines_ = CurrentLines();
    pending_before_cursor_ = window_.GetCursor();
    pending_restore_cursor_ = restore_cursor;
    pending_modification_ = true;
}

void Editor::CommitModification(Position restore_cursor) {
    if (applying_history_ || !pending_modification_) {
        return;
    }
    pending_modification_ = false;
    auto after = CurrentLines();
    if (after == pending_before_lines_) {
        return;
    }

    UndoNode node;
    node.lines_before = pending_before_lines_;
    node.lines_after = after;
    node.cursor_before = pending_restore_cursor_;
    node.cursor_after = restore_cursor;
    node.valid_ = true;

    if (undo_index_ < undo_stack_.size()) {
        undo_stack_.resize(undo_index_);
    }

    undo_stack_.push_back(std::move(node));
    if (undo_stack_.size() > 10000) {
        undo_stack_.erase(undo_stack_.begin());
    }
    undo_index_ = undo_stack_.size();
    buffer_.SetModified(true);
}

void Editor::DoUndo(std::size_t count) {
    applying_history_ = true;
    std::size_t n = std::min(count, undo_index_);
    for (std::size_t i = 0; i < n; ++i) {
        --undo_index_;
        const UndoNode& node = undo_stack_[undo_index_];
        ApplyLines(node.lines_before);
        window_.SetCursor(buffer_, node.cursor_before, false);
    }

    if (n == 0) {
        Position cur = window_.GetCursor();
        const std::string& line = buffer_.GetLineAt(cur.row_);
        window_.SetCurswant(BufferColumnToRenderColumn(line, cur.column_));
    }
    applying_history_ = false;
}

void Editor::DoRedo(std::size_t count) {
    applying_history_ = true;
    std::size_t avail = undo_stack_.size() - undo_index_;
    std::size_t n = std::min(count, avail);
    for (std::size_t i = 0; i < n; ++i) {
        const UndoNode& node = undo_stack_[undo_index_];
        ApplyLines(node.lines_after);
        window_.SetCursor(buffer_, node.cursor_after, false);
        ++undo_index_;
    }

    if (n == 0) {
        Position cur = window_.GetCursor();
        const std::string& line = buffer_.GetLineAt(cur.row_);
        window_.SetCurswant(BufferColumnToRenderColumn(line, cur.column_));
    }
    applying_history_ = false;
}

void Editor::DoUndoLine() {
    if (!line_snapshot_.valid_) {
        Position cur = window_.GetCursor();
        const std::string& line = buffer_.GetLineAt(cur.row_);
        window_.SetCurswant(BufferColumnToRenderColumn(line, cur.column_));
        return;
    }

    applying_history_ = true;
    std::size_t row = line_snapshot_.row_;
    if (row >= buffer_.GetLineCount()) {
        applying_history_ = false;
        return;
    }

    Position cur = window_.GetCursor();
    LineSnapshot new_snap;
    new_snap.valid_ = true;
    new_snap.row_ = row;
    new_snap.content_ = buffer_.GetLineAt(row);
    new_snap.col_ = (cur.row_ == row) ? cur.column_ : line_snapshot_.col_;

    std::vector<std::string> before = CurrentLines();
    std::vector<std::string> after = before;
    after[row] = line_snapshot_.content_;

    buffer_.SetLine(row, line_snapshot_.content_);

    UndoNode node;
    node.lines_before = before;
    node.lines_after = after;
    node.cursor_before = cur;
    node.cursor_after = cur;
    node.valid_ = true;
    if (undo_index_ < undo_stack_.size()) {
        undo_stack_.resize(undo_index_);
    }

    undo_stack_.push_back(std::move(node));
    undo_index_ = undo_stack_.size();

    line_snapshot_ = new_snap;

    std::size_t col = line_snapshot_.col_;
    const std::string& tl = buffer_.GetLineAt(row);
    if (col >= tl.size()) {
        col = tl.empty() ? 0 : tl.size() - 1;
    }
    window_.SetCursor(buffer_, Position{row, col}, false);
    window_.SetCurswant(BufferColumnToRenderColumn(tl, col));
    applying_history_ = false;
}

// ===== Repeat =====

void Editor::RecordRepeat(const EditorAction& action) {
    if (applying_history_) {
        return;
    }
    switch (action.kind_) {
        case ActionKind::DeleteChar:
        case ActionKind::DeleteCharBackward:
        case ActionKind::ReplaceChar:
        case ActionKind::ToggleCase:
        case ActionKind::JoinLines:
        case ActionKind::Delete:
        case ActionKind::DeleteToEnd:
        case ActionKind::Change:
        case ActionKind::ChangeToEnd:
        case ActionKind::Yank:
        case ActionKind::YankLine:
        case ActionKind::Put:
        case ActionKind::PutBefore:
        case ActionKind::Indent:
        case ActionKind::Outdent:
        case ActionKind::IndentLine:
        case ActionKind::OutdentLine:
            repeat_record_.valid_ = true;
            repeat_record_.kind_ = action.kind_;
            repeat_record_.motion_ = action.motion_;
            repeat_record_.count_ = action.count_;
            repeat_record_.char_arg_ = action.char_arg_;
            break;

        default:
            break;
    }
}

void Editor::DoRepeat(std::size_t count) {
    if (!repeat_record_.valid_) {
        return;
    }

    EditorAction a;
    a.kind_ = repeat_record_.kind_;
    a.motion_ = repeat_record_.motion_;
    a.count_ = repeat_record_.count_ * count;
    if (a.count_ > COUNT_MAX) {
        a.count_ = COUNT_MAX;
    }

    a.has_count_ = true;
    a.char_arg_ = repeat_record_.char_arg_;
    a.motion_count_ = repeat_record_.count_ * count;
    Execute(a);
}


// Visual
void Editor::EnterVisualMode(bool linewise, std::size_t count) {
    if (mode_ == Mode::Visual || mode_ == Mode::VisualLine) {
        if ((mode_ == Mode::Visual && !linewise) || (mode_ == Mode::VisualLine && linewise)) {
            LeaveVisualMode();
        }
        else {
            mode_ = linewise ? Mode::VisualLine : Mode::Visual; visual_linewise_ = linewise;
        }
        return;
    }

    visual_anchor_ = window_.GetCursor();
    visual_linewise_ = linewise;
    mode_ = linewise ? Mode::VisualLine : Mode::Visual;

    if (count > 1) {
        if (linewise) {
            window_.ApplyMotion(buffer_, Motion::Down, count - 1);
        }
        else {
            window_.ApplyMotion(buffer_, Motion::Right, count - 1);
        }
    }
}

void Editor::LeaveVisualMode() {
    mode_ = Mode::Normal; visual_linewise_ = false;
}

Range Editor::GetVisualRange() {
    Position s = visual_anchor_, e = window_.GetCursor();
    if (e.row_ < s.row_ || (e.row_ == s.row_ && e.column_ < s.column_)) {
        std::swap(s, e);
    }

    Range r;
    r.start_ = s;
    r.end_ = e;

    if (visual_linewise_) {
        r.type_ = RangeType::Linewise;
    }
    else {
        r.type_ = RangeType::CharacterwiseInclusive;
    }

    r.valid_ = true;
    return r;
}

void Editor::VisualDelete() {
    Range r = GetVisualRange();
    Position start = window_.GetCursor();
    SnapshotBeforeModification(r.start_);

    if (r.type_ == RangeType::Linewise) {
        std::string removed;

        for (std::size_t row = r.start_.row_; row <= r.end_.row_; ++row) {
            removed += buffer_.GetLineAt(row);
            if (row < r.end_.row_) {
                removed += '\n';
            }
        }

        WriteRegister(removed, true);
        for (std::size_t row = r.start_.row_; row <= r.end_.row_; ++row) {
            buffer_.EraseLine(r.start_.row_);
        }

        buffer_.EnsureNonEmpty();
        window_.SetCursor(buffer_, Position{std::min(r.start_.row_, buffer_.GetLineCount() - 1), 0}, false);
    }
    else {
        std::string removed;
        if (r.start_.row_ == r.end_.row_) {
            const std::string& line = buffer_.GetLineAt(r.start_.row_);
            std::size_t end_col = std::min(r.end_.column_ + 1, line.size());
            if (r.start_.column_ <= end_col) {
                removed = line.substr(r.start_.column_, end_col - r.start_.column_);
            }
            buffer_.EraseRange(Position{r.start_.row_, r.start_.column_}, Position{r.start_.row_, end_col});
        }
        else {
            removed += buffer_.GetLineAt(r.start_.row_).substr(r.start_.column_);
            removed += '\n';
            for (std::size_t row = r.start_.row_ + 1; row < r.end_.row_; ++row) {
                removed += buffer_.GetLineAt(row);
                removed += '\n';
            }

            std::size_t end_col = std::min(r.end_.column_ + 1, buffer_.GetLineAt(r.end_.row_).size());
            removed += buffer_.GetLineAt(r.end_.row_).substr(0, end_col);
            buffer_.EraseRange(Position{r.start_.row_, r.start_.column_}, Position{r.end_.row_, end_col});
        }

        WriteRegister(removed, false);
        buffer_.EnsureNonEmpty();
        std::size_t row = std::min(r.start_.row_, buffer_.GetLineCount() - 1);
        const std::string& line = buffer_.GetLineAt(row);
        std::size_t col = std::min(r.start_.column_, line.empty() ? 0 : line.size() - 1);
        window_.SetCursor(buffer_, Position{row, col}, false);
    }

    LeaveVisualMode();
    CommitModification(window_.GetCursor());
}

void Editor::VisualChange() {
    Range r = GetVisualRange();
    SnapshotBeforeModification(r.start_);

    if (r.type_ == RangeType::Linewise) {
        std::string removed;
        for (std::size_t row = r.start_.row_; row <= r.end_.row_; ++row) {
            removed += buffer_.GetLineAt(row);
            if (row < r.end_.row_) {
                removed += '\n';
            }
        }

        WriteRegister(removed, true);
        for (std::size_t row = r.start_.row_; row <= r.end_.row_; ++row) {
            buffer_.EraseLine(r.start_.row_);
        }

        buffer_.InsertLine(r.start_.row_, "");
        LeaveVisualMode();
        EnterInsert(Position{r.start_.row_, 0});
    }
    else {
        std::string removed;
        if (r.start_.row_ == r.end_.row_) {
            const std::string& line = buffer_.GetLineAt(r.start_.row_);
            std::size_t end_col = std::min(r.end_.column_ + 1, line.size());
            if (r.start_.column_ <= end_col) {
                removed = line.substr(r.start_.column_, end_col - r.start_.column_);
            }

            buffer_.EraseRange(Position{r.start_.row_, r.start_.column_}, Position{r.start_.row_, end_col});
        }
        else {
            removed += buffer_.GetLineAt(r.start_.row_).substr(r.start_.column_);
            removed += '\n';
            for (std::size_t row = r.start_.row_ + 1; row < r.end_.row_; ++row) { 
                removed += buffer_.GetLineAt(row);
                removed += '\n';
            }

            std::size_t end_col = std::min(r.end_.column_ + 1, buffer_.GetLineAt(r.end_.row_).size());
            removed += buffer_.GetLineAt(r.end_.row_).substr(0, end_col);
            buffer_.EraseRange(Position{r.start_.row_, r.start_.column_}, Position{r.end_.row_, end_col});
        }

        WriteRegister(removed, false);
        buffer_.EnsureNonEmpty();
        std::size_t row = std::min(r.start_.row_, buffer_.GetLineCount() - 1);
        std::size_t col = std::min(r.start_.column_, buffer_.GetLineAt(row).size());
        LeaveVisualMode();
        EnterInsert(Position{row, col});
    }
}

void Editor::VisualYank() {
    Range r = GetVisualRange();
    std::string text;
    bool linewise = (r.type_ == RangeType::Linewise);
    if (linewise) {
        for (std::size_t row = r.start_.row_; row <= r.end_.row_; ++row) {
            text += buffer_.GetLineAt(row);
            if (row < r.end_.row_) {
                text += '\n';
            }
        }
    }
    else if (r.start_.row_ == r.end_.row_) {
        const std::string& line = buffer_.GetLineAt(r.start_.row_);
        std::size_t end_col = std::min(r.end_.column_ + 1, line.size());
        if (r.start_.column_ <= end_col) {
            text = line.substr(r.start_.column_, end_col - r.start_.column_);
        }
    }
    else {
        text += buffer_.GetLineAt(r.start_.row_).substr(r.start_.column_); text += '\n';
        for (std::size_t row = r.start_.row_ + 1; row < r.end_.row_; ++row) {
            text += buffer_.GetLineAt(row);
            text += '\n';
        }

        std::size_t end_col = std::min(r.end_.column_ + 1, buffer_.GetLineAt(r.end_.row_).size());
        text += buffer_.GetLineAt(r.end_.row_).substr(0, end_col);
    }

    WriteRegister(text, linewise);
    window_.SetCursor(buffer_, r.start_, false);
    LeaveVisualMode();
}

void Editor::VisualToggleCase() {
    Range r = GetVisualRange();
    SnapshotBeforeModification(r.start_);
    if (r.type_ == RangeType::Linewise) {
        for (std::size_t row = r.start_.row_; row <= r.end_.row_; ++row) {
            std::string line = buffer_.GetLineAt(row);
            for (char& c : line) {
                if (c >= 'a' && c <= 'z') {
                    c = static_cast<char>(c - 'a' + 'A');
                }
                else if (c >= 'A' && c <= 'Z') {
                    c = static_cast<char>(c - 'A' + 'a');
                }
            }
            buffer_.SetLine(row, line);
        }
    }
    else {
        for (std::size_t row = r.start_.row_; row <= r.end_.row_; ++row) {
            std::string line = buffer_.GetLineAt(row);
            std::size_t c1 = (row == r.start_.row_) ? r.start_.column_ : 0;
            std::size_t c2 = (row == r.end_.row_) ? std::min(r.end_.column_ + 1, line.size()) : line.size();
            for (std::size_t c = c1; c < c2; ++c) {
                char& ch = line[c];
                if (ch >= 'a' && ch <= 'z') {
                    ch = static_cast<char>(ch - 'a' + 'A');
                }
                else if (ch >= 'A' && ch <= 'Z') {
                    ch = static_cast<char>(ch - 'A' + 'a');
                }
            }
            buffer_.SetLine(row, line);
        }
    }
    LeaveVisualMode();
    CommitModification(window_.GetCursor());
}

void Editor::VisualIndent(bool right) {
    Range r = GetVisualRange();
    SnapshotBeforeModification(r.start_);
    ApplyIndentRows(r.start_.row_, r.end_.row_, right);
    LeaveVisualMode();
    CommitModification(window_.GetCursor());
}

// 文本对象
Range Editor::ComputeTextObjectRange(char kind, char delim, std::size_t count, bool& ok) {
    ok = false;
    Position cur = window_.GetCursor();
    const std::string& line = buffer_.GetLineAt(cur.row_);
    (void)count;

    auto is_blank = [](char c) { return c == ' ' || c == '\t'; };

    if (delim == 'w' || delim == 'W') {
        bool big = (delim == 'W');
        auto is_word = [big](char c) {
            return big ? !(c == ' ' || c == '\t') : (std::isalnum(static_cast<unsigned char>(c)) || c == '_');
        };
        if (line.empty()) {
            return {};
    }
        std::size_t s = cur.column_, e = cur.column_;
        if (is_blank(line[s])) {
            while (s > 0 && is_blank(line[s - 1])) {
                --s;
            }
            while (e + 1 < line.size() && is_blank(line[e + 1])) {
                ++e;
            }

            if (kind == 'i') {
                s = std::min(s + 1, line.size() - 1);
                e = std::max(s, e);
            }
        }
        else {
            char ch = line[s];
            auto same = [&](char c) {
                return big ? !is_blank(c) : ((is_word(c) == is_word(ch)) && !is_blank(c));
            };

            while (s > 0 && same(line[s - 1])) {--s;}
            while (e + 1 < line.size() && same(line[e + 1])) {++e;}
            if (kind == 'a') {
                while (e + 1 < line.size() && is_blank(line[e + 1])) {++e;}
                if (s > 0 && is_blank(line[s - 1]) && e == cur.column_) {
                    while (s > 0 && is_blank(line[s - 1])) {--s;}
                }
            }
        }

        Range r;
        r.start_ = Position{cur.row_, s};
        r.end_ = Position{cur.row_, e};
        r.type_ = RangeType::CharacterwiseInclusive;
        r.valid_ = true;
        ok = true;
        return r;
    }

    // 括号类：把 lambda 换成普通辅助块
    auto try_pair = [&](char open, char close, Range& out) -> bool {
        std::size_t s = std::string::npos;
        for (std::size_t i = cur.column_ + 1; i-- > 0; ) {
            if (line[i] == open) {
                s = i;
                break;
            }
            if (i == 0) {break;}
        }

        if (s == std::string::npos) {return false;}
        int depth = 0;
        std::size_t e = std::string::npos;
        for (std::size_t i = s; i < line.size(); ++i) {
            if (line[i] == open) {++depth;}
            else if (line[i] == close) {
                --depth;
                if (depth == 0) {
                    e = i;
                    break;
                }
            }
        }

        if (e == std::string::npos) {
            return false;
        }
        if (kind == 'i') {
            if (e <= s + 1) {
                return false;
            }

            out.start_ = Position{cur.row_, s + 1};
            out.end_ = Position{cur.row_, e - 1};
        }
        else {
            out.start_ = Position{cur.row_, s};
            out.end_ = Position{cur.row_, e};
        }

        out.type_ = RangeType::CharacterwiseInclusive;
        out.valid_ = true;
        return true;
    };

    Range r;
    if (delim == '(' || delim == ')' || delim == 'b') {
        if (try_pair('(', ')', r)) { ok = true; return r; }
    }
    if (delim == '[' || delim == ']') {
        if (try_pair('[', ']', r)) { ok = true; return r; }
    }
    if (delim == '{' || delim == '}' || delim == 'B') {
        if (try_pair('{', '}', r)) { ok = true; return r; }
    }
    if (delim == '<' || delim == '>') {
        if (try_pair('<', '>', r)) { ok = true; return r; }
    }
    if (delim == '"' || delim == '\'' || delim == '`') {
        std::size_t s = std::string::npos, e = std::string::npos;
        for (std::size_t i = 0; i < line.size(); ++i) {
            if (line[i] == delim) {
                if (s == std::string::npos) {s = i;}
                else { e = i; break; }
            }
        }

        if (s != std::string::npos && e != std::string::npos && s < e) {
            if (kind == 'i') {
                if (e > s + 1) {
                    r.start_ = Position{cur.row_, s + 1};
                    r.end_ = Position{cur.row_, e - 1};
                }
                else {
                    return {};
                }
            }
            else {
                r.start_ = Position{cur.row_, s};
                r.end_ = Position{cur.row_, e};
            }

            r.type_ = RangeType::CharacterwiseInclusive;
            r.valid_ = true;
            ok = true;
            return r;
        }
    }
    return {};
}

// Visual key handling
void Editor::HandleVisualKey(KeyEvent key) {
    if (key.code_ == KeyCode::Escape) { LeaveVisualMode(); return; }

    if (pending_visual_textobj_) {
        pending_visual_textobj_ = false;
        if (key.code_ == KeyCode::Character) {
            bool ok = false;
            Range r = ComputeTextObjectRange(pending_visual_textobj_kind_, key.value_, 1, ok);
            if (ok && r.valid_) {
                window_.SetCursor(buffer_, r.end_, false);
                visual_anchor_ = r.start_;

                if (visual_anchor_.row_ > r.end_.row_ || (visual_anchor_.row_ == r.end_.row_ && visual_anchor_.column_ > r.end_.column_)) {
                    visual_anchor_ = r.end_;
                    window_.SetCursor(buffer_, r.start_, false);
                }
            }
        }
        return;
    }

    if (key.code_ == KeyCode::Character) {
        char c = key.value_;
        if (c == 'd') { VisualDelete(); return; }
        if (c == 'c') { VisualChange(); return; }
        if (c == 'y') { VisualYank(); return; }
        if (c == '~') { VisualToggleCase(); return; }
        if (c == '>') { VisualIndent(true); return; }
        if (c == '<') { VisualIndent(false); return; }
        if (c == 'v') {
            if (mode_ == Mode::Visual) {
                LeaveVisualMode();
            }
            else {
                mode_ = Mode::Visual;
                visual_linewise_ = false;
            }
            return;
        }

        if (c == 'V') {
            if (mode_ == Mode::VisualLine) {
                LeaveVisualMode();
            }
            else {
                mode_ = Mode::VisualLine;
                visual_linewise_ = true;
            }
            return;
        }
        if (c == 'i' || c == 'a') {
            pending_visual_textobj_ = true;
            pending_visual_textobj_kind_ = c;
            return;
        }
    }
    
    EditorAction action = normal_parser_.Feed(key);
    if (action.kind_ == ActionKind::Move && action.motion_.has_value()) {
        window_.ApplyMotion(buffer_, *action.motion_, action.count_);
    }
}

// file commands
void Editor::ExecuteEdit(const std::string& arg, bool force) {
    if (arg.empty()) {
        if (!force && buffer_.IsModified()) {
            message_ = "E37: No write since last change (add ! to override)";
            return;
        }

        if (buffer_.GetPath().empty()) {
            message_ = "E32: No file name";
            return;
        }
        try {
            Buffer nb(buffer_.GetPath());
            buffer_ = std::move(nb);
        }
        catch (const std::exception& e) {
            message_ = e.what();
        }
        return;
    }
    if (!force && buffer_.IsModified()) {
        message_ = "E37: No write since last change (add ! to override)";
        return;
    }
    try {
        Buffer nb(std::filesystem::path{arg});
        buffer_ = std::move(nb);
        window_.SetCursor(buffer_, Position{0, 0}, false);
        window_.SetTop(0);
    }
    catch (const std::exception& e) {
        message_ = e.what();
    }
}

} // namespace sjtu
