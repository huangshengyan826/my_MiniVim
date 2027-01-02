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

bool IsSpaceOrTab(char value) { return value == ' ' || value == '\t'; }

bool IsWordCharacter(char value) {
    unsigned char ch = static_cast<unsigned char>(value);
    return std::isalnum(ch) || value == '_';
}

std::size_t FirstNonBlank(const std::string& line) {
    std::size_t i = 0;
    while (i < line.size() && IsSpaceOrTab(line[i])) {
        ++i;
    }
    return i;
}


std::string SerializeKeys(const std::vector<KeyEvent>& keys) {
    std::string text;
    for (const KeyEvent& key : keys) {
        switch (key.code_) {
            case KeyCode::Character:
                if (key.value_ != 0) {
                    text.push_back(key.value_);
                }
                break;
            case KeyCode::Escape:
                text.push_back('\x1b');
                break;
            case KeyCode::Enter:
                text.push_back('\n');
                break;
            case KeyCode::Backspace:
                text.push_back('\x7f');
                break;
            case KeyCode::Delete:
                text.push_back('\x01');
                break;
            default:
                break;
        }
    }
    return text;
}

void ParseKeys(const std::string& text, std::vector<KeyEvent>& keys) {
    keys.clear();
    for (char value : text) {
        switch (value) {
            case '\x1b':
                keys.push_back(KeyEvent{KeyCode::Escape, 0});
                break;
            case '\n':
            case '\r':
                keys.push_back(KeyEvent{KeyCode::Enter, 0});
                break;
            case '\x7f':
            case '\b':
                keys.push_back(KeyEvent{KeyCode::Backspace, 0});
                break;
            case '\x01':
                keys.push_back(KeyEvent{KeyCode::Delete, 0});
                break;
            default:
                keys.push_back(KeyEvent::Character(value));
                break;
        }
    }
}

std::size_t SaturateEditorMultiply(std::size_t a, std::size_t b) {
    if (a == 0 || b == 0) return 0;
    if (a > COUNT_MAX / b) return COUNT_MAX;
    std::size_t value = a * b;
    return value > COUNT_MAX ? COUNT_MAX : value;
}


Position AdvanceCharacters(const Buffer& buffer, Position position, std::size_t steps) {
    for (std::size_t step = 0; step < steps; ++step) {
        const std::string& line = buffer.GetLineAt(position.row_);
        if (position.column_ + 1 < line.size()) {
            ++position.column_;
        }
        else if (position.row_ + 1 < buffer.GetLineCount()) {
            ++position.row_;
            position.column_ = 0;
        }
        else {
            position.column_ = line.empty() ? 0 : line.size() - 1;
            break;
        }
    }
    return position;
}

std::size_t CountSelectedCharacters(const Buffer& buffer, Position start, Position end) {
    if (end.row_ < start.row_ ||
        (end.row_ == start.row_ && end.column_ < start.column_)) {
        std::swap(start, end);
    }
    std::size_t total = 0;
    for (std::size_t row = start.row_; row <= end.row_; ++row) {
        const std::string& line = buffer.GetLineAt(row);
        std::size_t begin = (row == start.row_) ? start.column_ : 0;
        std::size_t finish = (row == end.row_) ? std::min(line.size(), end.column_ + 1) : line.size();
        if (begin < finish) {
            total += finish - begin;
        }
    }
    return total;
}

} // namespace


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
    if (display_.number_ || display_.relativenumber_) {
        window_.SetNumberWidth(Renderer::ComputeNumberWidth(buffer_, window_.GetViewport(), display_, window_.GetCursor().row_));
    }
    else {
        window_.SetNumberWidth(0);
    }
    window_.EnsureCursorVisible(buffer_);

    RenderState state;
    state.mode_ = mode_;
    state.command_ = command_;
    state.message_ = message_;
    state.search_input_ = in_search_input_;
    state.search_forward_ = search_forward_;
    state.search_pattern_ = search_pattern_;
    state.visual_active_ = (mode_ == Mode::Visual || mode_ == Mode::VisualLine);
    state.visual_anchor_ = visual_anchor_;
    state.visual_cursor_ = window_.GetCursor();
    state.visual_linewise_ = (mode_ == Mode::VisualLine) || visual_linewise_;
    state.display_ = display_;

    terminal_.WriteOutput(renderer_.Render(buffer_,window_,state));
}


// ===== ProcessKey / Execute =====

void Editor::ProcessKey(KeyEvent key) {
    if(key.IsControl('q')) {
        running_ = false;
        return;
    }

    // 录制宏时，Normal 模式下单独的 q 表示停止录制
    if (recording_ && mode_ == Mode::Normal && !in_search_input_ &&
        key.IsCharacter('q') && !normal_parser_.HasPending()) {
        DoStopRecord();
        return;
    }

    // 宏录制按键序列本身，包括搜索/命令行/插入模式中输入的按键
    if (recording_ && !in_macro_replay_ && !repeat_replay_) {
        current_record_.push_back(key);
    }

    if (in_search_input_) {
        HandleSearchInput(key);
        return;
    }

    if ((mode_ == Mode::Visual || mode_ == Mode::VisualLine) &&
        key.code_ == KeyCode::Escape) {
        LeaveVisualMode();
        return;
    }

    switch (mode_) {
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
    last_modification_committed_ = false;
    EditorAction action = normal_parser_.Feed(key);
    Execute(action);
    if (action.kind_ != ActionKind::None && action.kind_ != ActionKind::SetRegister) {
        active_register_ = 0;
    }
    if (mode_ == Mode::Visual || mode_ == Mode::VisualLine) {
        // 继续留在可视模式时，下一轮按键同样要经过 parser（visual_mode_ 已打开）
        return;
    }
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
        case ActionKind::InsertBefore: {
            Position p = window_.GetCursor();
            std::size_t count = action.has_count_ ? std::max<std::size_t>(1, action.count_) : 1;
            StartInsertSession(action, p, p.row_, count);
            EnterInsert(p);
            return;
        }
        case ActionKind::InsertAfter: {
            Position position = window_.GetCursor();
            const std::string& line = buffer_.GetLineAt(position.row_);
            if (!line.empty()) {
                position.column_++;
            }
            std::size_t count = action.has_count_ ? std::max<std::size_t>(1, action.count_) : 1;
            StartInsertSession(action, position, position.row_, count);
            EnterInsert(position);
            return;
        }
        case ActionKind::EnterCommandLine:
            if (mode_ == Mode::Visual || mode_ == Mode::VisualLine) {
                LeaveVisualMode();
            }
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
            while (col < line.size() && IsSpaceOrTab(line[col])) ++col;
            if (col >= line.size()) {col = 0;}
            Position position{p.row_, col};
            std::size_t count = action.has_count_ ? std::max<std::size_t>(1, action.count_) : 1;
            StartInsertSession(action, position, position.row_, count);
            EnterInsert(position);
            return;
        }
        case ActionKind::InsertLineEnd: { // A
            Position p = window_.GetCursor();
            std::size_t len = buffer_.GetLineAt(p.row_).size();
            Position position{p.row_, len};
            std::size_t count = action.has_count_ ? std::max<std::size_t>(1, action.count_) : 1;
            StartInsertSession(action, position, position.row_, count);
            EnterInsert(position);
            return;
        }
        case ActionKind::OpenLineBelow:
        case ActionKind::OpenLineAbove: {
            bool below = action.kind_ == ActionKind::OpenLineBelow;
            Position p = window_.GetCursor();
            std::size_t insert_row = below ? p.row_ + 1 : p.row_;
            std::size_t count = action.has_count_ ? std::max<std::size_t>(1, action.count_) : 1;
            StartInsertSession(action, p, insert_row, count);
            buffer_.InsertLine(insert_row, "");
            AdjustMarksOnLinesInserted(insert_row, 1);
            line_snapshot_.valid_ = true;
            line_snapshot_.row_ = insert_row;
            line_snapshot_.content_.clear();
            line_snapshot_.col_ = 0;
            EnterInsert(Position{insert_row, 0});
            return;
        }
        case ActionKind::DeleteChar:
            DoDeleteChar(action.count_);
            if (last_modification_committed_ && !repeat_replay_) {
                RecordRepeat(action);
            }
            return;
        case ActionKind::DeleteCharBackward:
            DoDeleteCharBackward(action.count_);
            if (last_modification_committed_ && !repeat_replay_) {
                RecordRepeat(action);
            }
            return;
        case ActionKind::ReplaceChar:
            DoReplaceChar(action.char_arg_, action.count_);
            if (last_modification_committed_ && !repeat_replay_) {
                RecordRepeat(action);
            }
            return;
        case ActionKind::ToggleCase:
            DoToggleCase(action.count_);
            if (last_modification_committed_ && !repeat_replay_) {
                RecordRepeat(action);
            }
            return;
        case ActionKind::JoinLines:
            DoJoinLines(action.count_);
            if (last_modification_committed_ && !repeat_replay_) {
                RecordRepeat(action);
            }
            return;

        case ActionKind::Delete:
            DoDeleteMotion(action);
            if (last_modification_committed_ && !repeat_replay_) {
                RecordRepeat(action);
            }
            return;
        case ActionKind::DeleteToEnd:
            DoDeleteToEnd(action.count_);
            if (last_modification_committed_ && !repeat_replay_) {
                RecordRepeat(action);
            }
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
            if (last_modification_committed_ && !repeat_replay_) {
                RecordRepeat(action);
            }
            return;
        case ActionKind::PutBefore:
            DoPut(action.count_, true);
            if (last_modification_committed_ && !repeat_replay_) {
                RecordRepeat(action);
            }
            return;

        case ActionKind::Indent:
            DoIndentMotion(action, true);
            if (last_modification_committed_ && !repeat_replay_) {
                RecordRepeat(action);
            }
            return;
        case ActionKind::Outdent:
            DoIndentMotion(action, false);
            if (last_modification_committed_ && !repeat_replay_) {
                RecordRepeat(action);
            }
            return;
        case ActionKind::IndentLine:
            DoIndentLine(action.count_, true);
            if (last_modification_committed_ && !repeat_replay_) {
                RecordRepeat(action);
            }
            return;
        case ActionKind::OutdentLine:
            DoIndentLine(action.count_, false);
            if (last_modification_committed_ && !repeat_replay_) {
                RecordRepeat(action);
            }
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
            DoRepeat(action.count_, action.has_count_);
            return;

        case ActionKind::EnterVisual:
            EnterVisualMode(false, action.count_, action.has_count_);
            return;
        case ActionKind::EnterVisualLine:
            EnterVisualMode(true, action.count_, action.has_count_);
            return;

        case ActionKind::VisualDelete:
            VisualDelete();
            return;
        case ActionKind::VisualChange:
            VisualChange();
            return;
        case ActionKind::VisualYank:
            VisualYank();
            return;
        case ActionKind::VisualToggleCase:
            VisualToggleCase();
            return;
        case ActionKind::VisualIndent:
            VisualIndent(true);
            return;
        case ActionKind::VisualOutdent:
            VisualIndent(false);
            return;

        case ActionKind::TextObject: {
            bool ok = false;
            Range r = ComputeTextObjectRange(action.textobj_kind_, action.textobj_delim_, action.count_, ok);
            if (ok && r.valid_ && (mode_ == Mode::Visual || mode_ == Mode::VisualLine)) {
                visual_anchor_ = r.start_;
                if (r.type_ == RangeType::Linewise) {
                    mode_ = Mode::VisualLine;
                    visual_linewise_ = true;
                }
                else {
                    mode_ = Mode::Visual;
                    visual_linewise_ = false;
                }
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
    Position cursor = window_.GetCursor();

    if (key.code_ != KeyCode::Escape && !insert_replay_in_progress_) {
        insert_session_keys_.push_back(key);
    }

    auto mark_effective = [this]() {
        insert_session_modified_ = true;
        if (pending_modification_) {
            pending_effective_ = true;
        }
    };

    if (key.code_ == KeyCode::Escape) {
        LeaveInsert();
        return;
    }
    else if (key.code_ == KeyCode::Enter) {
        buffer_.SplitLine(cursor.row_, cursor.column_);
        AdjustMarksOnLinesInserted(cursor.row_ + 1, 1);
        window_.SetCursor(buffer_, Position{cursor.row_ + 1, 0}, true);
        mark_effective();
        return;
    }
    else if (key.code_ == KeyCode::Backspace) {
        if (cursor.column_ > 0) {
            buffer_.EraseCharacter(cursor.row_, cursor.column_ - 1);
            window_.SetCursor(buffer_, Position{cursor.row_, cursor.column_ - 1}, true);
            mark_effective();
        }
        else if (cursor.row_ > 0) {
            std::size_t prev_len = buffer_.GetLineAt(cursor.row_ - 1).size();
            buffer_.JoinLine(cursor.row_ - 1);
            AdjustMarksOnLinesRemoved(cursor.row_, 1);
            window_.SetCursor(buffer_, Position{cursor.row_ - 1, prev_len}, true);
            mark_effective();
        }
    }
    else if (key.code_ == KeyCode::Delete) {
        // <Del>：删当前字符，或在行末删换行合并下一行
        const std::string& line = buffer_.GetLineAt(cursor.row_);
        if (cursor.column_ < line.size()) {
            buffer_.EraseCharacter(cursor.row_, cursor.column_);
            window_.SetCursor(buffer_, cursor, true);
            mark_effective();
        }
        else if (cursor.row_ + 1 < buffer_.GetLineCount()) {
            buffer_.JoinLine(cursor.row_);
            AdjustMarksOnLinesRemoved(cursor.row_ + 1, 1);
            window_.SetCursor(buffer_, cursor, true);
            mark_effective();
        }
        return;
    }
    else if (key.code_ == KeyCode::Character) {
        if (key.value_ == '\t') {
            buffer_.InsertCharacter(cursor.row_, cursor.column_, '\t');
            window_.SetCursor(buffer_, Position{cursor.row_, cursor.column_ + 1}, true);
            mark_effective();
        }
        else if (IsPrintable(key.value_)) {
            buffer_.InsertCharacter(cursor.row_, cursor.column_, key.value_);
            window_.SetCursor(buffer_, Position{cursor.row_, cursor.column_ + 1}, true);
            mark_effective();
        }
        return;
    }
}

void Editor::StartInsertSession(const EditorAction& entry_action, Position restore_cursor,
                                std::size_t target_row, std::size_t insert_count) {
    SnapshotBeforeModification(restore_cursor, target_row);
    insert_entry_action_ = entry_action;
    insert_replay_count_ = std::max<std::size_t>(1, insert_count);
    insert_session_keys_.clear();
    insert_session_active_ = true;
    insert_session_modified_ = false;
    insert_register_ = active_register_;
}

void Editor::EnterInsert(Position position) {
    mode_ = Mode::Insert;
    message_.clear();
    insert_session_active_ = true;
    window_.SetCursor(buffer_, position, true);
}

void Editor::LeaveInsert() {
    // [count]i/a/I/A/o/O：在第一次插入结束后，从当前位置继续回放 count-1 次
    if (insert_session_active_ && insert_replay_count_ > 1) {
        std::size_t saved_top = window_.GetViewport().top_;
        std::size_t saved_left = window_.GetViewport().left_;
        insert_replay_in_progress_ = true;
        for (std::size_t repeat = 1; repeat < insert_replay_count_; ++repeat) {
            if (insert_entry_action_.kind_ == ActionKind::OpenLineBelow) {
                Position p = window_.GetCursor();
                buffer_.InsertLine(p.row_ + 1, "");
                AdjustMarksOnLinesInserted(p.row_ + 1, 1);
                window_.SetCursor(buffer_, Position{p.row_ + 1, 0}, true);
                insert_session_modified_ = true;
                if (pending_modification_) {
                    pending_effective_ = true;
                }
            }
            else if (insert_entry_action_.kind_ == ActionKind::OpenLineAbove) {
                Position p = window_.GetCursor();
                buffer_.InsertLine(p.row_, "");
                AdjustMarksOnLinesInserted(p.row_, 1);
                window_.SetCursor(buffer_, Position{p.row_, 0}, true);
                insert_session_modified_ = true;
                if (pending_modification_) {
                    pending_effective_ = true;
                }
            }

            for (const KeyEvent& replay_key : insert_session_keys_) {
                HandleInsert(replay_key);
            }
        }
        insert_replay_in_progress_ = false;

        window_.SetTop(saved_top);
        window_.SetLeft(saved_left);
        window_.EnsureCursorVisible(buffer_);
    }

    mode_ = Mode::Normal;
    Position cursor_position = window_.GetCursor();
    if (cursor_position.column_ > 0) {
        cursor_position.column_--;
    }

    window_.SetCursor(buffer_, cursor_position, false);
    insert_session_active_ = false;
    CommitModification(window_.GetCursor());

    if (insert_session_modified_ && !repeat_replay_) {
        repeat_record_.valid_ = true;
        repeat_record_.action_ = insert_entry_action_;
        repeat_record_.has_insert_ = true;
        repeat_record_.insert_keys_ = insert_session_keys_;
        repeat_record_.register_ = insert_register_;
    }
    insert_session_keys_.clear();
}


// ===== CommandLine =====

void Editor::HandleCommandLine(KeyEvent key) {
    //命令内容保存在command_中,不修改Buffer
    //Escape取消命令,Enter执行命令,Backspace/Delete删除末尾字符,可打印字符追加到末尾
    //空命令不再删除字符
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

    bool force = false;
    if (!name.empty() && name.back() == '!') {
        force = true;
        name.pop_back();
    }

    const bool isWrite = name == "w" || name == "wr" || name == "wri" ||
                         name == "writ" || name == "write";
    const bool isQuit = name == "q" || name == "qu" || name == "qui" ||
                        name == "quit";
    const bool isEdit = name == "e" || name == "ed" || name == "edi" ||
                        name == "edit";
    const bool isWq = name == "wq";

    if (name == "set") {
        std::vector<std::string> tokens;
        std::size_t pos = 0;
        while (pos < arg.size()) {
            while (pos < arg.size() && IsSpaceOrTab(arg[pos])) {++pos;}
            if (pos >= arg.size()) {break;}
            std::size_t end = pos;
            while (end < arg.size() && !IsSpaceOrTab(arg[end])) {++end;}
            tokens.push_back(arg.substr(pos, end - pos));
            pos = end;
        }

        bool number = display_.number_;
        bool relativenumber = display_.relativenumber_;
        bool valid = !tokens.empty();
        for (const std::string& token : tokens) {
            if (token == "nu" || token == "number") {
                number = true;
            }
            else if (token == "nonu" || token == "nonumber") {
                number = false;
            }
            else if (token == "rnu" || token == "relativenumber") {
                relativenumber = true;
            }
            else if (token == "nornu" || token == "norelativenumber") {
                relativenumber = false;
            }
            else {
                valid = false;
                break;
            }
        }
        if (valid) {
            display_.number_ = number;
            display_.relativenumber_ = relativenumber;
        }
        else {
            message_ = "Unknown command: " + command;
        }
        return;
    }

    if (isWrite) {
        SaveBuffer(arg.empty() ? std::filesystem::path{} : std::filesystem::path{arg});
        return;
    }
    else if (isWq) {
        if (SaveBuffer(arg.empty() ? std::filesystem::path{} : std::filesystem::path{arg})) {
            running_ = false;
        }
        return;
    }
    else if (isQuit) {
        if (!force && buffer_.IsModified()) {
            message_ = "E37: No write since last change (add ! to override)";
            return;
        }
        running_ = false;
        return;
    }
    else if (isEdit) {
        ExecuteEdit(arg, force);
        return;
    }
    else {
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
            // :w [file] 在 Buffer 原本没有文件名时才把 file 设为当前文件名
            buffer_.SaveAs(path, buffer_.GetPath().empty());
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
    if (line.empty() || p.column_ >= line.size()) {
        return;
    }

    std::size_t del = std::min(std::max<std::size_t>(1, count), line.size() - p.column_);
    if (del == 0) {
        return;
    }
    std::string removed = line.substr(p.column_, del);
    SnapshotBeforeModification(p, p.row_);
    for (std::size_t i = 0; i < del; ++i) {
        buffer_.EraseCharacter(p.row_, p.column_);
    }
    WriteRegister(removed, false);

    const std::string& nl = buffer_.GetLineAt(p.row_);
    Position target = p;
    if (nl.empty()) {
        target.column_ = 0;
    }
    else if (p.column_ >= nl.size()) {
        target.column_ = nl.size() - 1;
    }
    window_.SetCursor(buffer_, target, false);
    CommitModification(window_.GetCursor());
}

void Editor::DoDeleteCharBackward(std::size_t count) {
    Position p = window_.GetCursor();
    if (p.column_ == 0) {
        return;
    }

    const std::string& line = buffer_.GetLineAt(p.row_);
    std::size_t del = std::min(std::max<std::size_t>(1, count), p.column_);
    if (del == 0) {
        return;
    }
    Position restore{p.row_, p.column_ - del};
    std::string removed = line.substr(p.column_ - del, del);
    SnapshotBeforeModification(restore, p.row_);
    for (std::size_t i = 0; i < del; ++i) {
        buffer_.EraseCharacter(p.row_, p.column_ - 1 - i);
    }
    WriteRegister(removed, false);

    window_.SetCursor(buffer_, Position{p.row_, p.column_ - del}, false);
    CommitModification(window_.GetCursor());
}

void Editor::DoReplaceChar(char ch, std::size_t count) {
    Position p = window_.GetCursor();
    const std::string& line = buffer_.GetLineAt(p.row_);
    if (line.empty() || count == 0 || p.column_ >= line.size() ||
        count > line.size() - p.column_) {
        return;
    }

    std::string newline = line;
    for (std::size_t i = 0; i < count; ++i) {
        newline[p.column_ + i] = ch;
    }

    SnapshotBeforeModification(p, p.row_);
    pending_effective_ = true;
    buffer_.SetLine(p.row_, newline);
    window_.SetCursor(buffer_, Position{p.row_, p.column_ + count - 1}, false);
    CommitModification(window_.GetCursor());
}

void Editor::DoToggleCase(std::size_t count) {
    Position p = window_.GetCursor();
    std::string line = buffer_.GetLineAt(p.row_);
    if (line.empty()) {
        return;
    }

    if (p.column_ >= line.size()) {
        return;
    }
    std::size_t n = std::min(std::max<std::size_t>(1, count), line.size() - p.column_);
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
        SnapshotBeforeModification(p, p.row_);
        buffer_.SetLine(p.row_, line);
    }

    std::size_t target = p.column_ + n;
    if (target >= line.size()) {
        target = line.size() - 1;
    }
    
    window_.SetCursor(buffer_, Position{p.row_, target}, false);
    if (changed) {
        CommitModification(window_.GetCursor());
    }
}

void Editor::DoJoinLines(std::size_t count) {
    std::size_t join_count = std::max<std::size_t>(2, count);
    Position p = window_.GetCursor();
    if (p.row_ + 1 >= buffer_.GetLineCount()) {
        return;
    }

    std::size_t merges = std::min<std::size_t>(join_count - 1, buffer_.GetLineCount() - p.row_ - 1);
    if (merges == 0) {
        return;
    }

    SnapshotBeforeModification(p, p.row_);
    std::string result = buffer_.GetLineAt(p.row_);
    std::size_t last_append_start = result.size();
    for (std::size_t k = 1; k <= merges; ++k) {
        const std::string& next = buffer_.GetLineAt(p.row_ + k);
        std::size_t idx = 0;
        while (idx < next.size() && IsSpaceOrTab(next[idx])) {
            ++idx;
        }
        std::string trimmed = next.substr(idx);
        std::size_t append_pos = result.size();
        if (!trimmed.empty()) {
            bool result_nonempty = !result.empty();
            bool result_tail_blank = result_nonempty && IsSpaceOrTab(result.back());
            if (result_nonempty && !result_tail_blank && trimmed[0] != ')') {
                result.push_back(' ');
            }
            result += trimmed;
        }
        last_append_start = append_pos;
    }

    buffer_.SetLine(p.row_, result);
    AdjustMarksOnLinesRemoved(p.row_ + 1, merges);
    for (std::size_t k = 0; k < merges; ++k) {
        buffer_.EraseLine(p.row_ + 1);
    }

    std::size_t target_col = last_append_start;
    if (result.empty()) {
        target_col = 0;
    }
    else if (target_col >= result.size()) {
        target_col = result.size() - 1;
    }
    window_.SetCursor(buffer_, Position{p.row_, target_col}, false);
    CommitModification(window_.GetCursor());
}


// ===== P3a =====

RegisterContent* Editor::ActiveRegister() {
    if (active_register_ >= 'a' && active_register_ <= 'z') {
        return &named_registers_[active_register_ - 'a'];
    }
    return &unnamed_register_;
}

const RegisterContent* Editor::ActiveRegister() const {
    if (active_register_ >= 'a' && active_register_ <= 'z') {
        return &named_registers_[active_register_ - 'a'];
    }
    return &unnamed_register_;
}

void Editor::WriteRegister(const std::string& text, bool linewise) {
    RegisterContent content;
    content.text_ = text;
    content.linewise_ = linewise;
    content.empty_ = text.empty() && !linewise;

    unnamed_register_ = content;
    if (active_register_ >= 'a' && active_register_ <= 'z') {
        named_registers_[active_register_ - 'a'] = content;
    }
}

std::string Editor::RegisterText(bool& linewise) const {
    const RegisterContent* reg = ActiveRegister();
    linewise = reg->linewise_;
    return reg->text_;
}

Range Editor::ComputeMotionRange(const Motion& motion, std::size_t count, bool& ok) {
    ok = true;
    Position start = window_.GetCursor();
    Range r;
    r.start_ = start;

    Position saved_cursor = window_.GetCursor();
    std::size_t saved_curswant = window_.GetCurswant();
    std::size_t saved_top = window_.GetViewport().top_;
    std::size_t saved_left = window_.GetViewport().left_;

    bool moved = window_.ApplyMotion(buffer_, motion, count);
    Position end = window_.GetCursor();

    window_.SetTop(saved_top);
    window_.SetLeft(saved_left);
    window_.SetCursorKeepCurswant(buffer_, saved_cursor, false);
    window_.SetCurswant(saved_curswant);

    if (!moved) {
        ok = false;
        return r;
    }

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

    if ((motion == Motion::WordForward || motion == Motion::WORDForward) &&
        end.row_ > start.row_) {
        const std::string& start_line = buffer_.GetLineAt(start.row_);
        end = Position{start.row_, start_line.empty() ? 0 : start_line.size() - 1};
        type = RangeType::CharacterwiseInclusive;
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
    Position start = window_.GetCursor();

    if (action.char_arg_ == 'd') {
        std::size_t cnt = std::max<std::size_t>(1, action.count_);
        std::size_t last_row = std::min(start.row_ + cnt - 1, buffer_.GetLineCount() - 1);
        std::size_t first_row = start.row_;
        std::string removed;
        for (std::size_t r = first_row; r <= last_row; ++r) {
            removed += buffer_.GetLineAt(r);
            if (r < last_row) {
                removed += '\n';
            }
        }

        Position restore{first_row, start.column_};
        SnapshotBeforeModification(restore, first_row);
        WriteRegister(removed, true);
        for (std::size_t r = first_row; r <= last_row; ++r) {
            buffer_.EraseLine(first_row);
        }
        AdjustMarksOnLinesRemoved(first_row, last_row - first_row + 1);

        buffer_.EnsureNonEmpty();
        std::size_t target_row = std::min(first_row, buffer_.GetLineCount() - 1);
        const std::string& line = buffer_.GetLineAt(target_row);
        std::size_t col = FirstNonBlank(line);
        if (col >= line.size()) {
            col = line.empty() ? 0 : line.size() - 1;
        }

        window_.SetCursor(buffer_, Position{target_row, col}, false);
        CommitModification(window_.GetCursor());
        return;
    }

    Range r;
    if (action.textobj_delim_ != 0) {
        bool text_ok = false;
        r = ComputeTextObjectRange(action.textobj_kind_, action.textobj_delim_, action.count_, text_ok);
        if (!text_ok || !r.valid_) {
            return;
        }
    }
    else {
        if (!action.motion_.has_value()) {
            return;
        }

        Motion motion = *action.motion_;
        std::size_t count = action.count_;
        if (motion == Motion::MatchBracket && action.is_explicit_count_) {
            motion = Motion::PercentLine;
        }
        if ((motion == Motion::GotoFirstLine || motion == Motion::GotoLastLine) &&
            action.is_explicit_count_) {
            motion = Motion::GotoLine;
        }

        bool ok = false;
        r = ComputeMotionRange(motion, count, ok);
        if (!ok) {
            return;
        }
    }

    if (r.type_ == RangeType::Linewise) {
        std::size_t r1 = r.start_.row_;
        std::size_t r2 = r.end_.row_;
        Position restore{r1, (r1 == start.row_) ? start.column_ : 0};
        std::string removed;
        for (std::size_t row = r1; row <= r2; ++row) {
            removed += buffer_.GetLineAt(row);
            if (row < r2) {
                removed += '\n';
            }
        }

        SnapshotBeforeModification(restore, r1);
        WriteRegister(removed, true);
        for (std::size_t row = r1; row <= r2; ++row) {
            buffer_.EraseLine(r1);
        }
        AdjustMarksOnLinesRemoved(r1, r2 - r1 + 1);

        buffer_.EnsureNonEmpty();
        std::size_t target_row = std::min(r1, buffer_.GetLineCount() - 1);
        const std::string& line = buffer_.GetLineAt(target_row);
        std::size_t col = FirstNonBlank(line);
        if (col >= line.size()) {
            col = line.empty() ? 0 : line.size() - 1;
        }

        window_.SetCursor(buffer_, Position{target_row, col}, false);
        CommitModification(window_.GetCursor());
        return;
    }

    Position s = r.start_, e = r.end_;
    bool inclusive = (r.type_ == RangeType::CharacterwiseInclusive);
    if (!inclusive && s.row_ == e.row_ && s.column_ == e.column_) {
        return;
    }

    // 跨行的 characterwise 删除在满足条件时转成 linewise
    if (s.row_ < e.row_) {
        const std::string& first_line = buffer_.GetLineAt(s.row_);
        const std::string& last_line = buffer_.GetLineAt(e.row_);
        bool before_blank = true;
        for (std::size_t i = 0; i < s.column_ && i < first_line.size(); ++i) {
            if (!IsSpaceOrTab(first_line[i])) {
                before_blank = false;
                break;
            }
        }
        std::size_t after_col = e.column_ + (inclusive ? 1 : 0);
        bool after_blank = true;
        for (std::size_t i = after_col; i < last_line.size(); ++i) {
            if (!IsSpaceOrTab(last_line[i])) {
                after_blank = false;
                break;
            }
        }
        if (before_blank && after_blank) {
            std::size_t first_row = s.row_;
            std::size_t last_row = e.row_;
            Position restore{first_row, (first_row == start.row_) ? start.column_ : 0};
            std::string removed;
            for (std::size_t row = first_row; row <= last_row; ++row) {
                removed += buffer_.GetLineAt(row);
                if (row < last_row) {
                    removed += '\n';
                }
            }
            SnapshotBeforeModification(restore, first_row);
            WriteRegister(removed, true);
            for (std::size_t row = first_row; row <= last_row; ++row) {
                buffer_.EraseLine(first_row);
            }
            AdjustMarksOnLinesRemoved(first_row, last_row - first_row + 1);
            buffer_.EnsureNonEmpty();
            std::size_t target_row = std::min(first_row, buffer_.GetLineCount() - 1);
            const std::string& line = buffer_.GetLineAt(target_row);
            std::size_t col = FirstNonBlank(line);
            if (col >= line.size()) {
                col = line.empty() ? 0 : line.size() - 1;
            }
            window_.SetCursor(buffer_, Position{target_row, col}, false);
            CommitModification(window_.GetCursor());
            return;
        }
    }

    Position restore = s;
    SnapshotBeforeModification(restore, s.row_);
    if (s.row_ < e.row_) {
        AdjustMarksOnLinesRemoved(s.row_ + 1, e.row_ - s.row_);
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
    CommitModification(window_.GetCursor());
}

void Editor::DoDeleteToEnd(std::size_t count) {
    Position start = window_.GetCursor();
    std::size_t cnt = std::max<std::size_t>(1, count);
    std::size_t last_row = std::min(start.row_ + cnt - 1, buffer_.GetLineCount() - 1);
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

    if (removed.empty() && last_row == start.row_) {
        return;
    }

    SnapshotBeforeModification(start, start.row_);
    WriteRegister(removed, false);

    buffer_.EraseRange(Position{start.row_, start.column_}, Position{start.row_, first.size()});
    for (std::size_t r = start.row_ + 1; r <= last_row && start.row_ + 1 < buffer_.GetLineCount(); ++r) {
        buffer_.EraseLine(start.row_ + 1);
    }
    if (last_row > start.row_) {
        AdjustMarksOnLinesRemoved(start.row_ + 1, last_row - start.row_);
    }

    buffer_.EnsureNonEmpty();
    const std::string& line = buffer_.GetLineAt(start.row_);
    std::size_t col = (start.column_ >= line.size() && !line.empty()) ? line.size() - 1 : start.column_;
    if (line.empty()) {
        col = 0;
    }

    window_.SetCursor(buffer_, Position{start.row_, col}, false);
    CommitModification(window_.GetCursor());
}

void Editor::DoChangeMotion(const EditorAction& action) {
    // cc / [count]cc：删除行，留空行，进入 Insert
    if (action.char_arg_ == 'c') {
        std::size_t cnt = std::max<std::size_t>(1, action.count_);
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

        Position restore{first_row, 0};
        StartInsertSession(action, restore, first_row, 1);
        WriteRegister(removed, true);
        // 删除这些行，但保留一行空行
        for (std::size_t r = first_row; r <= last_row; ++r) {
            buffer_.EraseLine(first_row);
        }
        AdjustMarksOnLinesRemoved(first_row, last_row - first_row + 1);

        buffer_.InsertLine(first_row, "");
        AdjustMarksOnLinesInserted(first_row, 1);
        buffer_.EnsureNonEmpty();
        EnterInsert(Position{first_row, 0});
        return;
    }

    Range r;
    if (action.textobj_delim_ != 0) {
        bool text_ok = false;
        r = ComputeTextObjectRange(action.textobj_kind_, action.textobj_delim_, action.count_, text_ok);
        if (!text_ok || !r.valid_) {
            return;
        }
    }
    else {
        if (!action.motion_.has_value()) {
            return;
        }

        // cw / cW 特例：非空白上等价 ce / cE
        Motion motion = *action.motion_;
        std::size_t motion_count = action.count_;
        if (motion == Motion::WordForward || motion == Motion::WORDForward) {
            Position cur = window_.GetCursor();
            const std::string& line = buffer_.GetLineAt(cur.row_);
            bool on_nonblank = cur.column_ < line.size() && line[cur.column_] != ' ' && line[cur.column_] != '\t';
            if (on_nonblank) {
                motion = (motion == Motion::WordForward) ? Motion::WordEnd : Motion::WORDEnd;
            }
        }

        if (motion == Motion::MatchBracket && action.is_explicit_count_) {
            motion = Motion::PercentLine;
        }
        if ((motion == Motion::GotoFirstLine || motion == Motion::GotoLastLine) &&
            action.is_explicit_count_) {
            motion = Motion::GotoLine;
        }

        bool ok = false;
        r = ComputeMotionRange(motion, motion_count, ok);
        if (!ok) {
            return;
        }
    }

    if (r.type_ == RangeType::Linewise) {
        std::size_t r1 = r.start_.row_;
        std::size_t r2 = r.end_.row_;
        Position restore{r1, 0};
        StartInsertSession(action, restore, r1, 1);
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
        AdjustMarksOnLinesRemoved(r1, r2 - r1 + 1);

        buffer_.InsertLine(r1, "");
        AdjustMarksOnLinesInserted(r1, 1);
        EnterInsert(Position{r1, 0});
        return;
    }

    Position s = r.start_, e = r.end_;
    bool inclusive = (r.type_ == RangeType::CharacterwiseInclusive);
    // 空 exclusive 范围：不删，直接当前位置进入 Insert
    if (!inclusive && s.row_ == e.row_ && s.column_ == e.column_) {
        StartInsertSession(action, s, s.row_, 1);
        EnterInsert(s);
        return;
    }

    StartInsertSession(action, s, s.row_, 1);
    if (s.row_ < e.row_) {
        AdjustMarksOnLinesRemoved(s.row_ + 1, e.row_ - s.row_);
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
    std::size_t cnt = std::max<std::size_t>(1, count);
    std::size_t last_row = std::min(start.row_ + cnt - 1, buffer_.GetLineCount() - 1);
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

    EditorAction entry;
    entry.kind_ = ActionKind::ChangeToEnd;
    entry.count_ = cnt;
    entry.has_count_ = true;
    StartInsertSession(entry, start, start.row_, 1);
    if (!removed.empty() || last_row > start.row_) {
        WriteRegister(removed, false);
    }
    buffer_.EraseRange(Position{start.row_, start.column_}, Position{start.row_, first.size()});
    for (std::size_t r = start.row_ + 1; r <= last_row && start.row_ + 1 < buffer_.GetLineCount(); ++r) {
        buffer_.EraseLine(start.row_ + 1);
    }
    if (last_row > start.row_) {
        AdjustMarksOnLinesRemoved(start.row_ + 1, last_row - start.row_);
    }
    
    buffer_.EnsureNonEmpty();
    std::size_t col = std::min(start.column_, buffer_.GetLineAt(start.row_).size());
    EnterInsert(Position{start.row_, col});
}

void Editor::DoYankMotion(const EditorAction& action) {
    Position saved_cursor = window_.GetCursor();
    std::size_t saved_curswant = window_.GetCurswant();
    Range r;
    if (action.textobj_delim_ != 0) {
        bool text_ok = false;
        r = ComputeTextObjectRange(action.textobj_kind_, action.textobj_delim_,
                                   action.count_, text_ok);
        if (!text_ok || !r.valid_) {
            return;
        }
    }
    else {
        if (!action.motion_.has_value()) {
            return;
        }
        bool ok = false;
        Motion motion = *action.motion_;
        if (motion == Motion::MatchBracket && action.is_explicit_count_) {
            motion = Motion::PercentLine;
        }
        if ((motion == Motion::GotoFirstLine || motion == Motion::GotoLastLine) &&
            action.is_explicit_count_) {
            motion = Motion::GotoLine;
        }
        r = ComputeMotionRange(motion, action.count_, ok);
        if (!ok) {
            return;
        }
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
            window_.SetCurswant(saved_curswant);
        }
        return;
    }

    Position s = r.start_, e = r.end_;
    bool inclusive = (r.type_ == RangeType::CharacterwiseInclusive);
    if (!inclusive && s.row_ == e.row_ && s.column_ == e.column_) {
        return;
    }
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
    if (text.empty()) {
        return;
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
    const RegisterContent* reg = ActiveRegister();
    if (reg == nullptr || reg->empty_) {
        return;
    }
    std::size_t cnt = std::max<std::size_t>(1, count);
    std::string text = reg->text_;
    bool linewise = reg->linewise_;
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

        SnapshotBeforeModification(cur, cur.row_);
        std::size_t insert_row = before ? cur.row_ : cur.row_ + 1;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            buffer_.InsertLine(insert_row + i, lines[i]);
        }
        AdjustMarksOnLinesInserted(insert_row, lines.size());

        std::size_t target_row = insert_row;
        const std::string& line = buffer_.GetLineAt(target_row);
        std::size_t col = FirstNonBlank(line);
        if (col >= line.size()) {
            col = line.empty() ? 0 : line.size() - 1;
        }

        window_.SetCursor(buffer_, Position{target_row, col}, false);
        CommitModification(window_.GetCursor());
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

    SnapshotBeforeModification(cur, cur.row_);
    std::size_t row = cur.row_;
    std::size_t col = insert_col;
    std::size_t last_inserted_row = row;
    std::size_t last_inserted_col = col;
    for (char ch : block) {
        if (ch == '\n') {
            buffer_.SplitLine(row, col);
            AdjustMarksOnLinesInserted(row + 1, 1);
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
        if (newline != line) {
            buffer_.SetLine(r, newline);
        }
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
    SnapshotBeforeModification(Position{p.row_, 0}, p.row_);
    ApplyIndentRows(p.row_, last_row, right);
    CommitModification(window_.GetCursor());
}

void Editor::DoIndentMotion(const EditorAction& action, bool right) {
    Range r;
    if (action.textobj_delim_ != 0) {
        bool text_ok = false;
        r = ComputeTextObjectRange(action.textobj_kind_, action.textobj_delim_, action.count_, text_ok);
        if (!text_ok || !r.valid_) {
            return;
        }
    }
    else {
        if (!action.motion_.has_value()) {
            return;
        }
        Motion motion = *action.motion_;
        if (motion == Motion::MatchBracket && action.is_explicit_count_) {
            motion = Motion::PercentLine;
        }
        if ((motion == Motion::GotoFirstLine || motion == Motion::GotoLastLine) &&
            action.is_explicit_count_) {
            motion = Motion::GotoLine;
        }
        bool ok = false;
        r = ComputeMotionRange(motion, action.count_, ok);
        if (!ok) {
            return;
        }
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

    if (r.type_ == RangeType::CharacterwiseExclusive &&
        r.start_.row_ == r.end_.row_ && r.start_.column_ == r.end_.column_) {
        return;
    }

    if (r1 > r2) {
        return;
    }
    SnapshotBeforeModification(Position{r1, 0}, r1);
    ApplyIndentRows(r1, r2, right);
    CommitModification(window_.GetCursor());
}

void Editor::AdjustMarksOnLinesInserted(std::size_t row, std::size_t count) {
    if (count == 0) return;
    for (auto& entry : marks_) {
        if (entry.second.row_ >= row) {
            entry.second.row_ += count;
        }
    }
}

void Editor::AdjustMarksOnLinesRemoved(std::size_t row, std::size_t count) {
    if (count == 0) return;
    for (auto it = marks_.begin(); it != marks_.end();) {
        if (it->second.row_ >= row && it->second.row_ < row + count) {
            it = marks_.erase(it);
        }
        else {
            if (it->second.row_ >= row + count) {
                it->second.row_ -= count;
            }
            ++it;
        }
    }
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
        RegisterContent& reg = named_registers_[recording_register_ - 'a'];
        reg.text_ = SerializeKeys(current_record_);
        reg.linewise_ = false;
        reg.empty_ = reg.text_.empty();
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
    std::vector<KeyEvent> seq;
    ParseKeys(named_registers_[reg - 'a'].text_, seq);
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

void Editor::UpdateLineSnapshot(std::size_t row) {
    if (!line_snapshot_.valid_ || line_snapshot_.row_ != row) {
        line_snapshot_.valid_ = true;
        line_snapshot_.row_ = row;
        if (row < buffer_.GetLineCount()) {
            line_snapshot_.content_ = buffer_.GetLineAt(row);
            Position cur = window_.GetCursor();
            line_snapshot_.col_ = (cur.row_ == row) ? cur.column_ : 0;
        }
        else {
            line_snapshot_.content_.clear();
            line_snapshot_.col_ = 0;
        }
    }
}

void Editor::SnapshotBeforeModification(Position restore_cursor, std::size_t target_row) {
    if (applying_history_) {
        return;
    }
    pending_before_lines_ = CurrentLines();
    pending_before_cursor_ = window_.GetCursor();
    pending_restore_cursor_ = restore_cursor;
    pending_modification_ = true;
    pending_effective_ = false;
    if (target_row == static_cast<std::size_t>(-1)) {
        target_row = restore_cursor.row_;
    }
    pending_target_row_ = target_row;
    if (target_row < buffer_.GetLineCount()) {
        pending_target_content_ = buffer_.GetLineAt(target_row);
        Position cur = window_.GetCursor();
        pending_target_col_ = (cur.row_ == target_row) ? cur.column_ : 0;
    }
    else {
        pending_target_content_.clear();
        pending_target_col_ = 0;
    }
    pending_target_valid_ = true;
}

void Editor::CommitModification(Position restore_cursor) {
    (void)restore_cursor;
    if (applying_history_ || !pending_modification_) {
        return;
    }
    pending_modification_ = false;
    auto after = CurrentLines();
    bool effective = pending_effective_ || after != pending_before_lines_;
    pending_effective_ = false;
    if (!effective) {
        pending_before_lines_.clear();
        pending_target_valid_ = false;
        return;
    }

    if (pending_target_valid_ &&
        (!line_snapshot_.valid_ || line_snapshot_.row_ != pending_target_row_)) {
        line_snapshot_.valid_ = true;
        line_snapshot_.row_ = pending_target_row_;
        line_snapshot_.content_ = pending_target_content_;
        line_snapshot_.col_ = pending_target_col_;
    }
    pending_target_valid_ = false;

    UndoNode node;
    node.lines_before = std::move(pending_before_lines_);
    node.lines_after = after;
    node.cursor_before = pending_restore_cursor_;
    node.cursor_after = pending_restore_cursor_;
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
    last_modification_committed_ = true;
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
        Position cur = window_.GetCursor();
        const std::string& line = buffer_.GetLineAt(cur.row_);
        window_.SetCurswant(BufferColumnToRenderColumn(line, cur.column_));
        applying_history_ = false;
        return;
    }

    Position cur = window_.GetCursor();
    std::size_t restore_col = line_snapshot_.col_;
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

    std::size_t col = restore_col;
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
    if (applying_history_ || repeat_replay_) {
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
        case ActionKind::Put:
        case ActionKind::PutBefore:
        case ActionKind::Indent:
        case ActionKind::Outdent:
        case ActionKind::IndentLine:
        case ActionKind::OutdentLine:
            repeat_record_.valid_ = true;
            repeat_record_.action_ = action;
            repeat_record_.has_insert_ = false;
            repeat_record_.insert_keys_.clear();
            repeat_record_.register_ = active_register_;
            break;

        default:
            break;
    }
}

void Editor::DoRepeat(std::size_t count, bool explicit_count) {
    if (!repeat_record_.valid_) {
        return;
    }

    EditorAction a = repeat_record_.action_;
    std::size_t effective = explicit_count ? std::max<std::size_t>(1, count)
                                           : std::max<std::size_t>(1, a.count_);
    a.count_ = effective;
    if (explicit_count) {
        a.has_count_ = true;
        a.is_explicit_count_ = true;
        if (a.motion_.has_value()) {
            a.motion_count_ = effective;
            a.operator_count_ = 1;
        }
        else if (a.kind_ == ActionKind::Delete || a.kind_ == ActionKind::Change ||
                 a.kind_ == ActionKind::Indent || a.kind_ == ActionKind::Outdent) {
            a.operator_count_ = 1;
        }
    }

    char saved_register = active_register_;
    active_register_ = repeat_record_.register_;
    repeat_replay_ = true;
    Execute(a);
    if (repeat_record_.has_insert_ && mode_ == Mode::Insert) {
        for (const KeyEvent& key : repeat_record_.insert_keys_) {
            ProcessKey(key);
        }
        ProcessKey(KeyEvent{KeyCode::Escape, 0});
    }
    repeat_replay_ = false;
    active_register_ = saved_register;

    if (explicit_count) {
        repeat_record_.action_.count_ = effective;
        repeat_record_.action_.has_count_ = true;
        if (repeat_record_.action_.motion_.has_value()) {
            repeat_record_.action_.motion_count_ = effective;
            repeat_record_.action_.operator_count_ = 1;
        }
    }
}


// Visual
void Editor::RememberVisualSelection() {
    if (mode_ != Mode::Visual && mode_ != Mode::VisualLine) {
        return;
    }
    Range range = GetVisualRange();
    if (!range.valid_) {
        return;
    }
    last_visual_valid_ = true;
    last_visual_linewise_ = (mode_ == Mode::VisualLine) ||
                            (range.type_ == RangeType::Linewise);
    if (last_visual_linewise_) {
        last_visual_size_ = range.end_.row_ - range.start_.row_ + 1;
    }
    else {
        std::size_t chars = CountSelectedCharacters(buffer_, range.start_, range.end_);
        last_visual_size_ = std::max<std::size_t>(1, chars);
    }
    visual_area_remembered_ = true;
}

void Editor::EnterVisualMode(bool linewise, std::size_t count, bool explicit_count) {
    if (mode_ == Mode::Visual || mode_ == Mode::VisualLine) {
        if ((mode_ == Mode::Visual && !linewise) || (mode_ == Mode::VisualLine && linewise)) {
            LeaveVisualMode();
        }
        else {
            mode_ = linewise ? Mode::VisualLine : Mode::Visual; visual_linewise_ = linewise;
            normal_parser_.SetVisualMode(true);
            normal_parser_.ResetPending();
        }
        return;
    }

    bool use_linewise = linewise;
    std::size_t total = explicit_count ? std::max<std::size_t>(1, count) : 1;
    if (explicit_count && last_visual_valid_) {
        use_linewise = last_visual_linewise_;
        total = SaturateEditorMultiply(last_visual_size_, total);
        total = std::max<std::size_t>(1, total);
    }

    Position anchor = window_.GetCursor();
    visual_anchor_ = anchor;
    visual_linewise_ = use_linewise;
    mode_ = use_linewise ? Mode::VisualLine : Mode::Visual;
    visual_area_remembered_ = false;
    normal_parser_.SetVisualMode(true);
    normal_parser_.ResetPending();

    if (explicit_count) {
        if (use_linewise) {
            std::size_t last_row = buffer_.GetLineCount() - 1;
            std::size_t rows_to_move = total > 0 ? total - 1 : 0;
            std::size_t target_row = anchor.row_;
            if (rows_to_move > last_row - anchor.row_) {
                target_row = last_row;
            }
            else {
                target_row = anchor.row_ + rows_to_move;
            }
            window_.SetCursor(buffer_, Position{target_row, anchor.column_}, false);
        }
        else {
            Position end = AdvanceCharacters(buffer_, anchor, total > 0 ? total - 1 : 0);
            window_.SetCursor(buffer_, end, false);
        }
    }
}

void Editor::LeaveVisualMode() {
    if ((mode_ == Mode::Visual || mode_ == Mode::VisualLine) && !visual_area_remembered_) {
        RememberVisualSelection();
    }
    mode_ = Mode::Normal;
    visual_linewise_ = false;
    visual_area_remembered_ = false;
    normal_parser_.SetVisualMode(false);
    normal_parser_.ResetPending();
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
    if (!visual_area_remembered_) {
        RememberVisualSelection();
    }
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
        AdjustMarksOnLinesRemoved(r.start_.row_, r.end_.row_ - r.start_.row_ + 1);

        buffer_.EnsureNonEmpty();
        window_.SetCursor(buffer_, Position{std::min(r.start_.row_, buffer_.GetLineCount() - 1), 0}, false);
    }
    else {
        if (r.start_.row_ < r.end_.row_) {
            AdjustMarksOnLinesRemoved(r.start_.row_ + 1, r.end_.row_ - r.start_.row_);
        }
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
    if (!visual_area_remembered_) {
        RememberVisualSelection();
    }
    EditorAction entry;
    entry.kind_ = ActionKind::VisualChange;
    entry.count_ = 1;
    StartInsertSession(entry, r.start_, r.start_.row_, 1);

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
        AdjustMarksOnLinesRemoved(r.start_.row_, r.end_.row_ - r.start_.row_ + 1);

        buffer_.InsertLine(r.start_.row_, "");
        AdjustMarksOnLinesInserted(r.start_.row_, 1);
        LeaveVisualMode();
        EnterInsert(Position{r.start_.row_, 0});
    }
    else {
        if (r.start_.row_ < r.end_.row_) {
            AdjustMarksOnLinesRemoved(r.start_.row_ + 1, r.end_.row_ - r.start_.row_);
        }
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

        if (!removed.empty()) {
            WriteRegister(removed, false);
        }
        buffer_.EnsureNonEmpty();
        std::size_t row = std::min(r.start_.row_, buffer_.GetLineCount() - 1);
        std::size_t col = std::min(r.start_.column_, buffer_.GetLineAt(row).size());
        LeaveVisualMode();
        EnterInsert(Position{row, col});
    }
}

void Editor::VisualYank() {
    Range r = GetVisualRange();
    if (!visual_area_remembered_) RememberVisualSelection();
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

    if (linewise || !text.empty()) {
        WriteRegister(text, linewise);
    }
    window_.SetCursor(buffer_, r.start_, false);
    LeaveVisualMode();
}

void Editor::VisualToggleCase() {
    Range r = GetVisualRange();
    if (!visual_area_remembered_) RememberVisualSelection();
    SnapshotBeforeModification(r.start_);
    if (r.type_ == RangeType::Linewise) {
        for (std::size_t row = r.start_.row_; row <= r.end_.row_; ++row) {
            std::string original = buffer_.GetLineAt(row);
            std::string line = original;
            for (char& c : line) {
                if (c >= 'a' && c <= 'z') {
                    c = static_cast<char>(c - 'a' + 'A');
                }
                else if (c >= 'A' && c <= 'Z') {
                    c = static_cast<char>(c - 'A' + 'a');
                }
            }
            if (line != original) {
                buffer_.SetLine(row, line);
            }
        }
    }
    else {
        for (std::size_t row = r.start_.row_; row <= r.end_.row_; ++row) {
            std::string original = buffer_.GetLineAt(row);
            std::string line = original;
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
            if (line != original) {
                buffer_.SetLine(row, line);
            }
        }
    }
    LeaveVisualMode();
    CommitModification(window_.GetCursor());
}

void Editor::VisualIndent(bool right) {
    Range r = GetVisualRange();
    if (!visual_area_remembered_) {
        RememberVisualSelection();
    }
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
        auto is_blank = [](char c) { return c == ' ' || c == '\t'; };
        auto same_class = [&](char a, char b) {
            if (is_blank(a) || is_blank(b)) {return false;}
            if (big) {return true;}
            return IsWordCharacter(a) == IsWordCharacter(b);
        };
        auto word_run_at = [&](Position p, Position& run_start, Position& run_end) -> bool {
            if (p.row_ >= buffer_.GetLineCount()) {return false;}
            const std::string& l = buffer_.GetLineAt(p.row_);
            if (p.column_ >= l.size() || is_blank(l[p.column_])) {return false;}
            char ref = l[p.column_];
            std::size_t s = p.column_;
            std::size_t e = p.column_;
            while (s > 0 && same_class(l[s - 1], ref)) {--s;}
            while (e + 1 < l.size() && same_class(l[e + 1], ref)) {++e;}
            run_start = Position{p.row_, s};
            run_end = Position{p.row_, e};
            return true;
        };
        auto next_word_after = [&](Position after, Position& start, Position& end) -> bool {
            for (std::size_t r = after.row_; r < buffer_.GetLineCount(); ++r) {
                const std::string& l = buffer_.GetLineAt(r);
                std::size_t c0 = (r == after.row_) ? after.column_ + 1 : 0;
                for (std::size_t c = c0; c < l.size(); ++c) {
                    if (!is_blank(l[c])) {
                        return word_run_at(Position{r, c}, start, end);
                    }
                }
            }
            return false;
        };
        auto previous_word_before = [&](Position before, Position& start, Position& end) -> bool {
            for (std::size_t r = before.row_ + 1; r-- > 0;) {
                const std::string& l = buffer_.GetLineAt(r);
                std::size_t c0 = (r == before.row_) ? before.column_ : l.size();
                for (std::size_t c = c0; c-- > 0;) {
                    if (!is_blank(l[c])) {
                        return word_run_at(Position{r, c}, start, end);
                    }
                }
            }
            return false;
        };

        const std::string& line = buffer_.GetLineAt(cur.row_);
        if (line.empty()) {
            return {};
        }
        bool on_blank = is_blank(line[cur.column_]);
        bool have_range = false;
        Position range_start{};
        Position range_end{};
        std::size_t obj_count = std::max<std::size_t>(1, count);

        if (!on_blank) {
            word_run_at(cur, range_start, range_end);
            for (std::size_t i = 1; i < obj_count; ++i) {
                Position ns{};
                Position ne{};
                if (!next_word_after(range_end, ns, ne)) {break;}
                range_end = ne;
            }
            if (kind == 'a') {
                const std::string& end_line = buffer_.GetLineAt(range_end.row_);
                std::size_t e = range_end.column_;
                while (e + 1 < end_line.size() && is_blank(end_line[e + 1])) {++e;}
                if (e > range_end.column_) {
                    range_end.column_ = e;
                }
                else {
                    const std::string& start_line = buffer_.GetLineAt(range_start.row_);
                    std::size_t s = range_start.column_;
                    while (s > 0 && is_blank(start_line[s - 1])) {--s;}
                    range_start.column_ = s;
                }
            }
            have_range = true;
        }
        else {
            std::size_t ws = cur.column_;
            std::size_t we = cur.column_;
            while (ws > 0 && is_blank(line[ws - 1])) {--ws;}
            while (we + 1 < line.size() && is_blank(line[we + 1])) {++we;}
            if (kind == 'i') {
                range_start = Position{cur.row_, ws};
                range_end = Position{cur.row_, we};
                for (std::size_t i = 1; i < obj_count; ++i) {
                    Position ns{};
                    Position ne{};
                    if (!next_word_after(range_end, ns, ne)) {break;}
                    range_end = ne;
                }
                have_range = true;
            }
            else {
                Position ns{};
                Position ne{};
                if (next_word_after(Position{cur.row_, we}, ns, ne)) {
                    range_start = Position{cur.row_, ws};
                    range_end = ne;
                    for (std::size_t i = 1; i < obj_count; ++i) {
                        Position ns2{};
                        Position ne2{};
                        if (!next_word_after(range_end, ns2, ne2)) {break;}
                        range_end = ne2;
                    }
                    have_range = true;
                }
                else {
                    Position ps{};
                    Position pe{};
                    if (previous_word_before(Position{cur.row_, ws}, ps, pe)) {
                        range_start = ps;
                        for (std::size_t i = 1; i < obj_count; ++i) {
                            Position ps2{};
                            Position pe2{};
                            if (!previous_word_before(range_start, ps2, pe2)) {break;}
                            range_start = ps2;
                        }
                        range_end = Position{cur.row_, we};
                        have_range = true;
                    }
                }
            }
        }

        if (!have_range) {
            return {};
        }
        Range r;
        r.start_ = range_start;
        r.end_ = range_end;
        r.type_ = RangeType::CharacterwiseInclusive;
        r.valid_ = true;
        ok = true;
        return r;
    }

    // bracket-like objects
    char open = 0;
    char close = 0;
    if (delim == '(' || delim == ')' || delim == 'b') {
        open = '('; close = ')';
    }
    else if (delim == '[' || delim == ']') {
        open = '['; close = ']';
    }
    else if (delim == '{' || delim == '}' || delim == 'B') {
        open = '{'; close = '}';
    }
    else if (delim == '<' || delim == '>') {
        open = '<'; close = '>';
    }

    if (open != 0) {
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
        auto find_unmatched_open_before = [&](Position pos, bool inclusive,
                                              Position& found) -> bool {
            int depth = 0;
            for (std::size_t r = pos.row_ + 1; r-- > 0;) {
                const std::string& l = buffer_.GetLineAt(r);
                std::vector<bool> flags = outside(l);
                std::size_t start = (r == pos.row_) ? (inclusive ? pos.column_ + 1 : pos.column_) : l.size();
                for (std::size_t c = start; c-- > 0;) {
                    if (!flags[c]) {continue;}
                    char ch = l[c];
                    if (ch == close) {
                        ++depth;
                    }
                    else if (ch == open) {
                        if (depth > 0) {
                            --depth;
                        }
                        else {
                            found = Position{r, c};
                            return true;
                        }
                    }
                }
            }
            return false;
        };
        auto find_next_open = [&](Position pos, Position& found) -> bool {
            for (std::size_t r = pos.row_; r < buffer_.GetLineCount(); ++r) {
                const std::string& l = buffer_.GetLineAt(r);
                std::vector<bool> flags = outside(l);
                std::size_t start = (r == pos.row_) ? pos.column_ : 0;
                for (std::size_t c = start; c < l.size(); ++c) {
                    if (!flags[c]) {continue;}
                    if (l[c] == open) {
                        found = Position{r, c};
                        return true;
                    }
                }
            }
            return false;
        };
        auto find_match = [&](Position open_pos, Position& close_pos) -> bool {
            int depth = 0;
            for (std::size_t r = open_pos.row_; r < buffer_.GetLineCount(); ++r) {
                const std::string& l = buffer_.GetLineAt(r);
                std::vector<bool> flags = outside(l);
                std::size_t start = (r == open_pos.row_) ? open_pos.column_ : 0;
                for (std::size_t c = start; c < l.size(); ++c) {
                    if (!flags[c]) {continue;}
                    char ch = l[c];
                    if (ch == open) {
                        ++depth;
                    }
                    else if (ch == close) {
                        --depth;
                        if (depth == 0) {
                            close_pos = Position{r, c};
                            return true;
                        }
                    }
                }
            }
            return false;
        };

        const std::string& current_line = buffer_.GetLineAt(cur.row_);
        std::vector<bool> current_flags = outside(current_line);
        bool inclusive = true;
        if (cur.column_ < current_line.size() && current_flags[cur.column_] &&
            current_line[cur.column_] == close) {
            inclusive = false;
        }

        Position open_pos{};
        bool found_open = find_unmatched_open_before(cur, inclusive, open_pos);
        if (!found_open) {
            found_open = find_next_open(cur, open_pos);
        }
        if (!found_open) {
            return {};
        }

        std::size_t layers = std::max<std::size_t>(1, count);
        for (std::size_t level = 1; level < layers; ++level) {
            Position outer{};
            if (!find_unmatched_open_before(open_pos, false, outer)) {
                return {};
            }
            open_pos = outer;
        }

        Position close_pos{};
        if (!find_match(open_pos, close_pos)) {
            return {};
        }

        Range r;
        if (kind == 'i') {
            if (open_pos.row_ == close_pos.row_ &&
                close_pos.column_ == open_pos.column_ + 1) {
                return {};
            }
            Position inner_start{open_pos.row_, open_pos.column_ + 1};
            Position inner_end{};
            if (close_pos.column_ > 0) {
                inner_end = Position{close_pos.row_, close_pos.column_ - 1};
            }
            else if (close_pos.row_ > 0) {
                const std::string& prev_line = buffer_.GetLineAt(close_pos.row_ - 1);
                inner_end = Position{close_pos.row_ - 1, prev_line.empty() ? 0 : prev_line.size() - 1};
            }
            else {
                return {};
            }
            r.start_ = inner_start;
            r.end_ = inner_end;
        }
        else {
            r.start_ = open_pos;
            r.end_ = close_pos;
        }
        r.type_ = RangeType::CharacterwiseInclusive;
        r.valid_ = true;
        ok = true;
        return r;
    }

    if (delim == '"' || delim == '\'' || delim == '`') {
        const std::string& line = buffer_.GetLineAt(cur.row_);
        auto escaped = [&](std::size_t index) {
            std::size_t slashes = 0;
            std::size_t i = index;
            while (i > 0 && line[i - 1] == '\\') {
                ++slashes;
                --i;
            }
            return (slashes % 2) != 0;
        };
        std::vector<std::size_t> quotes;
        for (std::size_t i = 0; i < line.size(); ++i) {
            if (line[i] == delim && !escaped(i)) {
                quotes.push_back(i);
            }
        }
        if (quotes.size() < 2) {
            return {};
        }

        std::size_t left = std::string::npos;
        std::size_t right = std::string::npos;
        bool cursor_on_quote = false;
        for (std::size_t q : quotes) {
            if (q == cur.column_) {
                cursor_on_quote = true;
                break;
            }
        }
        if (cursor_on_quote) {
            for (std::size_t p = 0; p + 1 < quotes.size(); p += 2) {
                if (cur.column_ == quotes[p] || cur.column_ == quotes[p + 1]) {
                    left = quotes[p];
                    right = quotes[p + 1];
                    break;
                }
            }
            if (left == std::string::npos) {
                return {};
            }
        }
        else {
            for (std::size_t q : quotes) {
                if (q < cur.column_) {
                    left = q;
                }
            }
            for (std::size_t q : quotes) {
                if (q > cur.column_) {
                    right = q;
                    break;
                }
            }
            if (left == std::string::npos || right == std::string::npos) {
                bool chosen = false;
                for (std::size_t p = 0; p + 1 < quotes.size(); p += 2) {
                    if (quotes[p] > cur.column_) {
                        left = quotes[p];
                        right = quotes[p + 1];
                        chosen = true;
                        break;
                    }
                }
                if (!chosen) {
                    for (std::size_t p = 0; p + 1 < quotes.size(); p += 2) {
                        if (quotes[p + 1] < cur.column_) {
                            left = quotes[p];
                            right = quotes[p + 1];
                        }
                    }
                }
                if (left == std::string::npos || right == std::string::npos) {
                    return {};
                }
            }
        }

        Range r;
        if (kind == 'i') {
            if (right <= left + 1) {
                return {};
            }
            r.start_ = Position{cur.row_, left + 1};
            r.end_ = Position{cur.row_, right - 1};
        }
        else {
            r.start_ = Position{cur.row_, left};
            r.end_ = Position{cur.row_, right};
        }
        r.type_ = RangeType::CharacterwiseInclusive;
        r.valid_ = true;
        ok = true;
        return r;
    }

    if (delim == 'p') {
        auto is_blank_line = [](const std::string& line) {
            for (char c : line) {
                if (!IsSpaceOrTab(c)) {
                    return false;
                }
            }
            return true;
        };
        const std::size_t line_count = buffer_.GetLineCount();
        std::size_t first = cur.row_;
        std::size_t last = cur.row_;
        bool cursor_on_blank = is_blank_line(buffer_.GetLineAt(cur.row_));
        std::size_t paragraphs = std::max<std::size_t>(1, count);

        auto extend_to_next_nonblank = [&](std::size_t from, std::size_t& start, std::size_t& end) -> bool {
            std::size_t r = from;
            while (r < line_count && is_blank_line(buffer_.GetLineAt(r))) {++r;}
            if (r >= line_count) {return false;}
            start = r;
            end = r;
            while (end + 1 < line_count && !is_blank_line(buffer_.GetLineAt(end + 1))) {
                ++end;
            }
            return true;
        };

        if (!cursor_on_blank) {
            while (first > 0 && !is_blank_line(buffer_.GetLineAt(first - 1))) {--first;}
            while (last + 1 < line_count && !is_blank_line(buffer_.GetLineAt(last + 1))) {++last;}
        }
        else {
            while (first > 0 && is_blank_line(buffer_.GetLineAt(first - 1))) {--first;}
            while (last + 1 < line_count && is_blank_line(buffer_.GetLineAt(last + 1))) {++last;}

            if (kind == 'a') {
                std::size_t next_start = 0;
                std::size_t next_end = 0;
                if (extend_to_next_nonblank(last + 1, next_start, next_end)) {
                    last = next_end;
                }
                else {
                    // no following paragraph: try to include the previous one
                    std::size_t r = first;
                    while (r > 0 && is_blank_line(buffer_.GetLineAt(r - 1))) {--r;}
                    if (r > 0) {
                        std::size_t prev_end = r - 1;
                        std::size_t prev_start = prev_end;
                        while (prev_start > 0 &&
                               !is_blank_line(buffer_.GetLineAt(prev_start - 1))) {
                            --prev_start;
                        }
                        first = prev_start;
                    }
                }
            }
        }

        if (paragraphs > 1) {
            std::size_t have = 1;
            std::size_t search_from = last + 1;
            while (have < paragraphs) {
                std::size_t next_start = 0;
                std::size_t next_end = 0;
                if (!extend_to_next_nonblank(search_from, next_start, next_end)) {
                    break;
                }
                last = next_end;
                search_from = last + 1;
                ++have;
            }
        }

        if (kind == 'a') {
            std::size_t blanks_end = last + 1;
            while (blanks_end < line_count &&
                   is_blank_line(buffer_.GetLineAt(blanks_end))) {
                ++blanks_end;
            }
            if (blanks_end > last + 1) {
                last = blanks_end - 1;
            }
            else {
                std::size_t lead_start = first;
                while (lead_start > 0 && is_blank_line(buffer_.GetLineAt(lead_start - 1))) {
                    --lead_start;
                }
                first = lead_start;
            }
        }

        Range r;
        r.start_ = Position{first, 0};
        const std::string& last_line = buffer_.GetLineAt(last);
        r.end_ = Position{last, last_line.empty() ? 0 : last_line.size() - 1};
        r.type_ = RangeType::Linewise;
        r.valid_ = true;
        ok = true;
        return r;
    }

    return {};
}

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
            window_.SetTop(0);
            window_.SetLeft(0);
            window_.SetCursor(buffer_, Position{0, 0}, false);
            window_.SetCurswant(0);
            undo_stack_.clear();
            undo_index_ = 0;
            line_snapshot_ = LineSnapshot{};
            marks_.clear();
            normal_parser_.ResetPending();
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
        window_.SetLeft(0);
        window_.SetCurswant(0);
        undo_stack_.clear();
        undo_index_ = 0;
        line_snapshot_ = LineSnapshot{};
        marks_.clear();
        normal_parser_.ResetPending();
    }
    catch (const std::exception& e) {
        message_ = e.what();
    }
}

} // namespace sjtu
