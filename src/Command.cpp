#include "Command.hpp"

namespace sjtu {

void NormalModeParser::ResetPending() {
    count_buf_.clear();
    collecting_count_ = false;
    pending_g_ = false;
    pending_mark_set_ = false;
    pending_mark_goto_ = false;
    pending_percent_ = false;
    pending_replace_ = false;
    pending_delete_ = false;
    pending_change_ = false;
    pending_yank_ = false;
    pending_indent_ = false;
    pending_outdent_ = false;
    pending_register_ = false;
    pending_record_ = false;
    pending_macro_ = false;

    pending_visual_operator_ = false;
    pending_textobj_ = false;
    pending_z_ = false;
}

EditorAction NormalModeParser::Feed(KeyEvent key) {
    // 数字前缀
    if (key.code_ == KeyCode::Character && key.value_ >= '1' && key.value_ <= '9') {
        count_buf_.push_back(key.value_);
        collecting_count_ = true;
        return {};
    }
    if (key.code_ == KeyCode::Character && key.value_ == '0' && collecting_count_) {
        count_buf_.push_back('0');
        return {};
    }

    // 先解析本轮的 count（若正在收集）
    std::size_t count = 1;
    bool explicit_count = false;
    if (collecting_count_) {
        explicit_count = true;
        count = 0;
        for (char c : count_buf_) {
            std::size_t digit = static_cast<std::size_t>(c - '0');
            if (count > (COUNT_MAX - digit) / 10) {
                count = COUNT_MAX;
            }
            else {
                count = count * 10 + digit;
            }
        }
        count_buf_.clear();
        collecting_count_ = false;
    }

    // pending replace
    if (pending_replace_) {
        pending_replace_ = false;
        std::size_t c = pending_replace_count_;
        pending_replace_count_ = 1;
        if (key.code_ == KeyCode::Character && key.value_ >= 0x20 && key.value_ < 0x7F) {
            EditorAction a = GenerateCommand(ActionKind::ReplaceChar);
            a.char_arg_ = key.value_;
            a.count_ = c;
            a.has_count_ = true;
            return a;
        }
        return {};
    }

    // pending delete
    if (pending_delete_) {
        std::size_t op_count = pending_delete_count_;
        pending_delete_ = false;
        pending_delete_count_ = 1;
        if (key.code_ == KeyCode::Character && key.value_ == 'd') {
            EditorAction a = GenerateCommand(ActionKind::Delete);
            std::size_t combined = op_count;
            if (explicit_count) {
                if (op_count > COUNT_MAX / count) {
                    combined = COUNT_MAX;
                }
                else {
                    combined = op_count * count;
                }
            }
            a.count_ = combined;
            a.has_count_ = true;
            a.char_arg_ = 'd';
            return a;
        }

        EditorAction m = Feed(key);
        if (m.kind_ == ActionKind::Move && m.motion_.has_value()) {
            EditorAction a = GenerateCommand(ActionKind::Delete);
            a.motion_ = m.motion_;
            a.operator_count_ = op_count;
            a.motion_count_ = m.count_;
            if (m.has_count_ && op_count > COUNT_MAX / m.count_) {
                a.count_ = COUNT_MAX;
            }
            else {
                a.count_ = op_count * m.count_;
            }

            a.has_count_ = true;
            return a;
        }
        return {};
    }

    // pending change
    if (pending_change_) {
        std::size_t op_count = pending_change_count_;
        pending_change_ = false;
        pending_change_count_ = 1;
        if (key.code_ == KeyCode::Character && key.value_ == 'c') {
            EditorAction a = GenerateCommand(ActionKind::Change);
            std::size_t combined = op_count;
            if (explicit_count) {
                if (op_count > COUNT_MAX / count) {
                    combined = COUNT_MAX;
                }
                else {
                    combined = op_count * count;
                }
            }
            a.count_ = combined;
            a.has_count_ = true;
            a.char_arg_ = 'c';
            return a;
        }

        EditorAction m = Feed(key);
        if (m.kind_ == ActionKind::Move && m.motion_.has_value()) {
            EditorAction a = GenerateCommand(ActionKind::Change);
            a.motion_ = m.motion_;
            a.operator_count_ = op_count;
            a.motion_count_ = m.count_;
            if (m.has_count_ && op_count > COUNT_MAX / m.count_) {
                a.count_ = COUNT_MAX;
            }
            else {
                a.count_ = op_count * m.count_;
            }

            a.has_count_ = true;
            // cw / cW 特例：非空白字符上等价 ce / cE
            if ((m.motion_ == Motion::WordForward || m.motion_ == Motion::WORDForward)) {
                Position cur = Position{};
                a.char_arg_ = (m.motion_ == Motion::WordForward) ? 'w' : 'W';
            }
            return a;
        }
        return {};
    }

    // pending yank
    if (pending_yank_) {
        std::size_t op_count = pending_yank_count_;
        pending_yank_ = false;
        pending_yank_count_ = 1;
        if (key.code_ == KeyCode::Character && key.value_ == 'y') {
            EditorAction a = GenerateCommand(ActionKind::YankLine);
            std::size_t combined = op_count;
            if (explicit_count) {
                if (op_count > COUNT_MAX / count) {
                    combined = COUNT_MAX;
                }
                else {
                    combined = op_count * count;
                }
            }
            a.count_ = combined;
            a.has_count_ = true;
            return a;
        }

        EditorAction m = Feed(key);
        if (m.kind_ == ActionKind::Move && m.motion_.has_value()) {
            EditorAction a = GenerateCommand(ActionKind::Yank);
            a.motion_ = m.motion_;
            a.operator_count_ = op_count;
            a.motion_count_ = m.count_;
            if (m.has_count_ && op_count > COUNT_MAX / m.count_) {
                a.count_ = COUNT_MAX;
            }
            else {
                a.count_ = op_count * m.count_;
            }
            a.has_count_ = true;
            return a;
        }
        return {};
    }

    // pending indent
    if (pending_indent_) {
        std::size_t op_count = pending_indent_count_;
        pending_indent_ = false;
        pending_indent_count_ = 1;
        if (key.code_ == KeyCode::Character && key.value_ == '>') {
            EditorAction a = GenerateCommand(ActionKind::IndentLine);
            std::size_t combined = op_count;

            if (explicit_count) {
                if (op_count > COUNT_MAX / count) {
                    combined = COUNT_MAX;
                }
                else {
                    combined = op_count * count;
                }
            }
            a.count_ = combined;
            a.has_count_ = true;
            return a;
        }
        EditorAction m = Feed(key);
        if (m.kind_ == ActionKind::Move && m.motion_.has_value()) {
            EditorAction a = GenerateCommand(ActionKind::Indent);
            a.motion_ = m.motion_;
            a.operator_count_ = op_count;
            a.motion_count_ = m.count_;
            if (m.has_count_ && op_count > COUNT_MAX / m.count_) {
                a.count_ = COUNT_MAX;
            }
            else {
                a.count_ = op_count * m.count_;
            }
            a.has_count_ = true;
            return a;
        }
        return {};
    }

    // pending outdent
    if (pending_outdent_) {
        std::size_t op_count = pending_outdent_count_;
        pending_outdent_ = false;
        pending_outdent_count_ = 1;
        if (key.code_ == KeyCode::Character && key.value_ == '<') {
            EditorAction a = GenerateCommand(ActionKind::OutdentLine);
            std::size_t combined = op_count;
            if (explicit_count) {
                if (op_count > COUNT_MAX / count) {
                    combined = COUNT_MAX;
                }
                else {
                    combined = op_count * count;
                }
            }
            a.count_ = combined;
            a.has_count_ = true;
            return a;
        }
        EditorAction m = Feed(key);
        if (m.kind_ == ActionKind::Move && m.motion_.has_value()) {
            EditorAction a = GenerateCommand(ActionKind::Outdent);
            a.motion_ = m.motion_;
            a.operator_count_ = op_count;
            a.motion_count_ = m.count_;
            if (m.has_count_ && op_count > COUNT_MAX / m.count_) {
                a.count_ = COUNT_MAX;
            }
            else {
                a.count_ = op_count * m.count_;
            }
            a.has_count_ = true;
            return a;
        }
        return {};
    }

    // pending g
    if (pending_g_) {
        pending_g_ = false;
        if (key.code_ == KeyCode::Character) {
            EditorAction a;
            if (key.value_ == 'g') {
                if (explicit_count) {
                    a = GenerateMotion(Motion::GotoLine);
                    a.count_ = count; a.has_count_ = true;
                }
                else {
                    a = GenerateMotion(Motion::GotoFirstLine);
                }
                return a;
            }
            if (key.value_ == 'e') {
                a = GenerateMotion(Motion::WordEndBackward);
                a.count_ = count; a.has_count_ = explicit_count;
                return a;
            }
            if (key.value_ == 'E') {
                a = GenerateMotion(Motion::WORDEndBackward);
                a.count_ = count; a.has_count_ = explicit_count;
                return a;
            }
        }
        return {};
    }

    // pending mark set: m{a-z}
    if (pending_mark_set_) {
        pending_mark_set_ = false;
        if (key.code_ == KeyCode::Character && key.value_ >= 'a' && key.value_ <= 'z') {
            EditorAction a;
            a.kind_ = ActionKind::SetMark;
            a.char_arg_ = key.value_;
            return a;
        }
        return {};
    }

    // pending mark goto: '{a-z}
    if (pending_mark_goto_) {
        pending_mark_goto_ = false;
        if (key.code_ == KeyCode::Character && key.value_ >= 'a' && key.value_ <= 'z') {
            EditorAction a;
            a.kind_ = ActionKind::GotoMark;
            a.char_arg_ = key.value_;
            return a;
        }
        return {};
    }

    // pending text object
    if (pending_textobj_) {
        pending_textobj_ = false;
        if (key.code_ == KeyCode::Character) {
            EditorAction a = GenerateCommand(ActionKind::TextObject);
            a.textobj_kind_ = pending_textobj_kind_;
            a.textobj_delim_ = key.value_;
            a.count_ = count; a.has_count_ = explicit_count;
            return a;
        }
        return {};
    }

    // pending visual operator (d/c/y/~/< >)
    if (pending_visual_operator_) {
        pending_visual_operator_ = false;
        if (key.code_ == KeyCode::Character) {
            if (key.value_ == 'i' || key.value_ == 'a') {
                pending_textobj_ = true; pending_textobj_kind_ = key.value_;
                return {};
            }
        }
        return {};
    }

    if (key.code_ == KeyCode::Character) {
        auto value = key.value_;
        EditorAction a;
        switch (value) {
            case 'h': a = GenerateMotion(Motion::Left); break;
            case 'l': a = GenerateMotion(Motion::Right); break;
            case 'j': a = GenerateMotion(Motion::Down); break;
            case 'k': a = GenerateMotion(Motion::Up); break;
            case 'i': a = GenerateCommand(ActionKind::InsertBefore); break;
            case 'a': a = GenerateCommand(ActionKind::InsertAfter); break;
            case ':': a = GenerateCommand(ActionKind::EnterCommandLine); break;
            case '0': a = GenerateMotion(Motion::LineBegin); break;
            case '^': a = GenerateMotion(Motion::LineFirstNonBlank); break;
            case '$': a = GenerateMotion(Motion::LineEnd); break;
            case 'G':
                if (explicit_count) {
                    a = GenerateMotion(Motion::GotoLine); a.count_ = count; a.has_count_ = true;
                }
                else {
                    a = GenerateMotion(Motion::GotoLastLine);
                }
                return a;
            case 'w': a = GenerateMotion(Motion::WordForward); break;
            case 'b': a = GenerateMotion(Motion::WordBackward); break;
            case 'e': a = GenerateMotion(Motion::WordEnd); break;
            case 'W': a = GenerateMotion(Motion::WORDForward); break;
            case 'B': a = GenerateMotion(Motion::WORDBackward); break;
            case 'E': a = GenerateMotion(Motion::WORDEnd); break;
            case '%':
                if (explicit_count) {
                    a = GenerateMotion(Motion::PercentLine); a.count_ = count; a.has_count_ = true;
                    return a;
                }
                a = GenerateMotion(Motion::MatchBracket);
                return a;
            case 'g': pending_g_ = true; return {};
            case 'm': pending_mark_set_ = true; return {};
            case '\'': pending_mark_goto_ = true; return {};
            case '/': {
                a = GenerateCommand(ActionKind::StartSearch);
                a.search_forward_ = true;
                return a;
            }
            case '?': {
                a = GenerateCommand(ActionKind::StartSearch);
                a.search_forward_ = false;
                return a;
            }
            case 'n': a = GenerateMotion(Motion::SearchNext); break;
            case 'N': a = GenerateMotion(Motion::SearchPrev); break;

            case 'I': a = GenerateCommand(ActionKind::InsertLineBegin); break;
            case 'A': a = GenerateCommand(ActionKind::InsertLineEnd); break;
            case 'o': a = GenerateCommand(ActionKind::OpenLineBelow); break;
            case 'O': a = GenerateCommand(ActionKind::OpenLineAbove); break;
            case 'x': a = GenerateCommand(ActionKind::DeleteChar); break;
            case 'X': a = GenerateCommand(ActionKind::DeleteCharBackward); break;
            case '~': a = GenerateCommand(ActionKind::ToggleCase); break;
            case 'J': a = GenerateCommand(ActionKind::JoinLines); break;
            case 'r': {
                pending_replace_ = true;
                pending_replace_count_ = count;
                collecting_count_ = false;
                count_buf_.clear();
                return {};
            }

            case 'd': {
                pending_delete_ = true;
                pending_delete_count_ = count;
                collecting_count_ = false;
                count_buf_.clear();
                return {};
            }
            case 'D': a = GenerateCommand(ActionKind::DeleteToEnd); break;

            case 'c': {
                pending_change_ = true;
                pending_change_count_ = count;
                collecting_count_ = false;
                count_buf_.clear();
                return {};
            }
            case 'C': a = GenerateCommand(ActionKind::ChangeToEnd); break;

            case 'y': {
                pending_yank_ = true;
                pending_yank_count_ = count;
                collecting_count_ = false;
                count_buf_.clear();
                return {};
            }
            case 'Y':
                a = GenerateCommand(ActionKind::YankLine);
                a.count_ = count;
                a.has_count_ = true;
                return a;
            case 'p':
                a = GenerateCommand(ActionKind::Put);
                a.count_ = count;
                a.has_count_ = explicit_count;
                return a;
            case 'P':
                a = GenerateCommand(ActionKind::PutBefore);
                a.count_ = count;
                a.has_count_ = explicit_count;
                return a;

            case '>': {
                pending_indent_ = true;
                pending_indent_count_ = count;
                collecting_count_ = false;
                count_buf_.clear();
                return {};
            }
            case '<': {
                pending_outdent_ = true;
                pending_outdent_count_ = count;
                collecting_count_ = false;
                count_buf_.clear();
                return {};
            }

            case '"': pending_register_ = true; return {};
            case 'q': pending_record_ = true; return {};
            case '@': {
                pending_macro_ = true;
                pending_macro_count_ = count;
                collecting_count_ = false;
                count_buf_.clear();
                return {};
            }
            case 'Q':
                a = GenerateCommand(ActionKind::ExecuteLastMacro);
                a.count_ = count;
                a.has_count_ = explicit_count;
                return a;

            case 'u':
                a = GenerateCommand(ActionKind::Undo);
                a.count_ = count;
                a.has_count_ = explicit_count;
                return a;
            case 'U':
                a = GenerateCommand(ActionKind::UndoLine);
                a.count_ = count;
                a.has_count_ = explicit_count;
                return a;
            
            case '.':
                a = GenerateCommand(ActionKind::Repeat);
                a.count_ = count;
                a.has_count_ = explicit_count;
                return a;

            case 'v':
                a = GenerateCommand(ActionKind::EnterVisual);
                a.count_ = count;
                a.has_count_ = explicit_count;
                return a;
            case 'V':
                a = GenerateCommand(ActionKind::EnterVisualLine);
                a.count_ = count;
                a.has_count_ = explicit_count;
                return a;

            default: return {};
        }
        a.count_ = count;
        a.has_count_ = explicit_count;
        return a;
    }

    //switch (key.code_) {
    //case KeyCode::ArrowLeft:
        //return GenerateMotion(Motion::Left);
    //case KeyCode::ArrowRight:
        //return GenerateMotion(Motion::Right);
    //case KeyCode::ArrowUp:
        //return GenerateMotion(Motion::Up);
    //case KeyCode::ArrowDown:
        //return GenerateMotion(Motion::Down);
    //default:
        //return {};
    //}
    //虽然不要求这些按键,但是我们给你的Terminal.hpp可以处理这些你键盘上的特殊按键并把他们放在了keycode里
    //在Vim中,它们对应着hjkl.

    return {};
}


EditorAction NormalModeParser::GenerateMotion(Motion motion) {
    EditorAction a;
    a.kind_ = ActionKind::Move;
    a.motion_ = motion;
    return a;
}

EditorAction NormalModeParser::GenerateCommand(ActionKind kind) {
    EditorAction a;
    a.kind_ = kind;
    return a;
}

} // namespace sjtu
