#include "Command.hpp"

namespace sjtu {

namespace {

std::size_t SaturateMultiply(std::size_t a, std::size_t b) {
    if (a == 0 || b == 0) {
        return 0;
    }
    if (a > COUNT_MAX / b) {
        return COUNT_MAX;
    }
    std::size_t value = a * b;
    return value > COUNT_MAX ? COUNT_MAX : value;
}

bool IsTextObjectDelimiter(char value) {
    switch (value) {
        case 'w':
        case 'W':
        case 's':
        case 'p':
        case '(':
        case ')':
        case 'b':
        case '[':
        case ']':
        case '{':
        case '}':
        case 'B':
        case '<':
        case '>':
        case '"':
        case '\'':
        case '`':
            return true;
        default:
            return false;
    }
}

bool IsTextObjectModifier(char value) {
    return value == 'i' || value == 'a';
}

} // namespace

void NormalModeParser::ResetPending() {
    count_buf_.clear();
    collecting_count_ = false;

    pending_g_ = false;
    g_count_ = 1;
    g_explicit_ = false;
    pending_mark_set_ = false;
    pending_mark_goto_ = false;

    pending_replace_ = false;
    pending_replace_count_ = 1;
    pending_replace_explicit_ = false;

    pending_operator_ = ActionKind::None;
    operator_count_ = 1;
    operator_explicit_ = false;

    pending_textobj_ = false;
    pending_textobj_kind_ = 0;
    pending_textobj_count_ = 1;
    pending_textobj_explicit_ = false;

    pending_register_ = false;
    pending_record_ = false;
    pending_macro_ = false;
    pending_macro_count_ = 1;
    pending_macro_explicit_ = false;
    pending_z_ = false;
}

bool NormalModeParser::HasPending() const {
    return collecting_count_ || !count_buf_.empty() || pending_g_ ||
           pending_mark_set_ || pending_mark_goto_ || pending_replace_ ||
           pending_operator_ != ActionKind::None || pending_textobj_ ||
           pending_register_ || pending_record_ || pending_macro_ || pending_z_;
}

EditorAction NormalModeParser::Feed(KeyEvent key) {
    auto command = [](ActionKind kind) {
        EditorAction action;
        action.kind_ = kind;
        return action;
    };
    auto motionAction = [](Motion motion) {
        EditorAction action;
        action.kind_ = ActionKind::Move;
        action.motion_ = motion;
        return action;
    };
    auto finishOperator = [this](Motion motion, std::size_t motion_count, bool motion_explicit) {
        EditorAction action;
        action.kind_ = pending_operator_;
        action.motion_ = motion;
        action.operator_count_ = operator_count_;
        action.motion_count_ = std::min(motion_count, COUNT_MAX);
        action.count_ = SaturateMultiply(operator_count_, action.motion_count_);
        action.is_explicit_count_ = operator_explicit_ || motion_explicit;
        action.has_count_ = action.is_explicit_count_;
        if (action.kind_ == ActionKind::Change) {
            if (motion == Motion::WordForward) {
                action.char_arg_ = 'w';
            }
            else if (motion == Motion::WORDForward) {
                action.char_arg_ = 'W';
            }
        }
        pending_operator_ = ActionKind::None;
        operator_count_ = 1;
        operator_explicit_ = false;
        return action;
    };

    // 先处理“下一个键就是参数”的 pending 状态
    if (pending_replace_) {
        pending_replace_ = false;
        std::size_t replace_count = pending_replace_count_;
        bool replace_explicit = pending_replace_explicit_;
        pending_replace_count_ = 1;
        pending_replace_explicit_ = false;
        if (key.code_ == KeyCode::Character && key.value_ >= 0x20 && key.value_ < 0x7F) {
            EditorAction action;
            action.kind_ = ActionKind::ReplaceChar;
            action.char_arg_ = key.value_;
            action.count_ = replace_count;
            action.has_count_ = replace_explicit;
            action.is_explicit_count_ = replace_explicit;
            return action;
        }
        return {};
    }

    if (pending_register_) {
        pending_register_ = false;
        if (key.code_ == KeyCode::Character && key.value_ >= 'a' && key.value_ <= 'z') {
            EditorAction action;
            action.kind_ = ActionKind::SetRegister;
            action.char_arg_ = key.value_;
            return action;
        }
        return {};
    }

    if (pending_record_) {
        pending_record_ = false;
        if (key.code_ == KeyCode::Character && key.value_ >= 'a' && key.value_ <= 'z') {
            EditorAction action;
            action.kind_ = ActionKind::StartRecord;
            action.char_arg_ = key.value_;
            return action;
        }
        return {};
    }

    if (pending_macro_) {
        pending_macro_ = false;
        std::size_t macro_count = pending_macro_count_;
        bool macro_explicit = pending_macro_explicit_;
        pending_macro_count_ = 1;
        pending_macro_explicit_ = false;
        if (key.code_ == KeyCode::Character && key.value_ >= 'a' && key.value_ <= 'z') {
            EditorAction action;
            action.kind_ = ActionKind::ExecuteMacro;
            action.char_arg_ = key.value_;
            action.count_ = macro_count;
            action.has_count_ = macro_explicit;
            action.is_explicit_count_ = macro_explicit;
            return action;
        }
        return {};
    }

    if (pending_mark_set_) {
        pending_mark_set_ = false;
        if (key.code_ == KeyCode::Character && key.value_ >= 'a' && key.value_ <= 'z') {
            EditorAction action;
            action.kind_ = ActionKind::SetMark;
            action.char_arg_ = key.value_;
            return action;
        }
        return {};
    }

    if (pending_mark_goto_) {
        pending_mark_goto_ = false;
        if (key.code_ == KeyCode::Character && key.value_ >= 'a' && key.value_ <= 'z') {
            EditorAction action;
            action.kind_ = ActionKind::GotoMark;
            action.char_arg_ = key.value_;
            return action;
        }
        return {};
    }

    if (pending_z_) {
        pending_z_ = false;
        if (key.code_ == KeyCode::Character) {
            if (key.value_ == 't') {
                return command(ActionKind::ScrollTop);
            }
            if (key.value_ == 'z') {
                return command(ActionKind::ScrollCenter);
            }
            if (key.value_ == 'b') {
                return command(ActionKind::ScrollBottom);
            }
        }
        return {};
    }

    if (pending_textobj_) {
        pending_textobj_ = false;
        char kind = pending_textobj_kind_;
        std::size_t object_count = pending_textobj_count_;
        bool object_explicit = pending_textobj_explicit_;
        pending_textobj_kind_ = 0;
        pending_textobj_count_ = 1;
        pending_textobj_explicit_ = false;

        if (key.code_ != KeyCode::Character || !IsTextObjectDelimiter(key.value_)) {
            pending_operator_ = ActionKind::None;
            operator_count_ = 1;
            operator_explicit_ = false;
            return {};
        }

        if (pending_operator_ != ActionKind::None) {
            EditorAction action;
            action.kind_ = pending_operator_;
            action.textobj_kind_ = kind;
            action.textobj_delim_ = key.value_;
            action.operator_count_ = operator_count_;
            action.motion_count_ = 1;
            action.count_ = SaturateMultiply(operator_count_, object_count);
            action.is_explicit_count_ = operator_explicit_ || object_explicit;
            action.has_count_ = action.is_explicit_count_;
            pending_operator_ = ActionKind::None;
            operator_count_ = 1;
            operator_explicit_ = false;
            return action;
        }

        if (visual_mode_) {
            EditorAction action;
            action.kind_ = ActionKind::TextObject;
            action.textobj_kind_ = kind;
            action.textobj_delim_ = key.value_;
            action.count_ = object_count;
            action.is_explicit_count_ = object_explicit;
            action.has_count_ = object_explicit;
            return action;
        }
        return {};
    }

    if (pending_g_) {
        pending_g_ = false;
        std::size_t g_count = g_count_;
        bool g_explicit = g_explicit_;
        g_count_ = 1;
        g_explicit_ = false;
        if (key.code_ != KeyCode::Character) {
            if (pending_operator_ != ActionKind::None) {
                pending_operator_ = ActionKind::None;
                operator_count_ = 1;
                operator_explicit_ = false;
            }
            return {};
        }

        Motion motion = Motion::Left;
        bool is_motion = true;
        if (key.value_ == 'g') {
            motion = g_explicit ? Motion::GotoLine : Motion::GotoFirstLine;
        }
        else if (key.value_ == 'e') {
            motion = Motion::WordEndBackward;
        }
        else if (key.value_ == 'E') {
            motion = Motion::WORDEndBackward;
        }
        else {
            is_motion = false;
        }

        if (!is_motion) {
            if (pending_operator_ != ActionKind::None) {
                pending_operator_ = ActionKind::None;
                operator_count_ = 1;
                operator_explicit_ = false;
            }
            return {};
        }

        if (pending_operator_ != ActionKind::None) {
            return finishOperator(motion, g_count, g_explicit);
        }
        EditorAction action = motionAction(motion);
        action.count_ = g_count;
        action.has_count_ = g_explicit;
        action.is_explicit_count_ = g_explicit;
        return action;
    }

    // 数字前缀
    if (key.code_ == KeyCode::Character) {
        if (key.value_ >= '1' && key.value_ <= '9') {
            count_buf_.push_back(key.value_);
            collecting_count_ = true;
            return {};
        }
        if (key.value_ == '0' && collecting_count_) {
            count_buf_.push_back('0');
            return {};
        }
    }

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

    // 可视模式下的 operator / 文字对象 / 模式切换
    if (visual_mode_ && key.code_ == KeyCode::Character) {
        char value = key.value_;
        ActionKind visual_kind = ActionKind::None;
        if (value == 'd') visual_kind = ActionKind::VisualDelete;
        else if (value == 'c') {
            visual_kind = ActionKind::VisualChange;
        }
        else if (value == 'y') {
            visual_kind = ActionKind::VisualYank;
        }
        else if (value == '~') {
            visual_kind = ActionKind::VisualToggleCase;
        }
        else if (value == '>') {
            visual_kind = ActionKind::VisualIndent;
        }
        else if (value == '<') {
            visual_kind = ActionKind::VisualOutdent;
        }

        if (visual_kind != ActionKind::None) {
            EditorAction action = command(visual_kind);
            action.count_ = count;
            action.has_count_ = explicit_count;
            action.is_explicit_count_ = explicit_count;
            return action;
        }
        if (IsTextObjectModifier(value)) {
            pending_textobj_ = true;
            pending_textobj_kind_ = value;
            pending_textobj_count_ = count;
            pending_textobj_explicit_ = explicit_count;
            return {};
        }
        if (value == 'v' || value == 'V') {
            EditorAction action = command(value == 'v' ? ActionKind::EnterVisual : ActionKind::EnterVisualLine);
            action.count_ = count;
            action.has_count_ = explicit_count;
            action.is_explicit_count_ = explicit_count;
            return action;
        }
    }

    // operator pending: motion / textobject / doubled operator
    if (pending_operator_ != ActionKind::None) {
        if (key.code_ != KeyCode::Character) {
            pending_operator_ = ActionKind::None;
            operator_count_ = 1;
            operator_explicit_ = false;
            return {};
        }
        char value = key.value_;
        if (IsTextObjectModifier(value)) {
            pending_textobj_ = true;
            pending_textobj_kind_ = value;
            pending_textobj_count_ = explicit_count ? count : 1;
            pending_textobj_explicit_ = explicit_count;
            return {};
        }
        if (value == 'g') {
            pending_g_ = true;
            g_count_ = explicit_count ? count : 1;
            g_explicit_ = explicit_count;
            return {};
        }

        ActionKind op = pending_operator_;
        bool doubled = (op == ActionKind::Delete && value == 'd') ||
                       (op == ActionKind::Change && value == 'c') ||
                       (op == ActionKind::Yank && value == 'y') ||
                       (op == ActionKind::Indent && value == '>') ||
                       (op == ActionKind::Outdent && value == '<');
        if (doubled) {
            EditorAction action;
            if (op == ActionKind::Delete) {
                action.kind_ = ActionKind::Delete;
                action.char_arg_ = 'd';
            }
            else if (op == ActionKind::Change) {
                action.kind_ = ActionKind::Change;
                action.char_arg_ = 'c';
            }
            else if (op == ActionKind::Yank) {
                action.kind_ = ActionKind::YankLine;
            }
            else if (op == ActionKind::Indent) {
                action.kind_ = ActionKind::IndentLine;
            }
            else {
                action.kind_ = ActionKind::OutdentLine;
            }
            std::size_t second_count = explicit_count ? count : 1;
            action.operator_count_ = operator_count_;
            action.motion_count_ = second_count;
            action.count_ = SaturateMultiply(operator_count_, second_count);
            action.is_explicit_count_ = operator_explicit_ || explicit_count;
            action.has_count_ = action.is_explicit_count_;
            pending_operator_ = ActionKind::None;
            operator_count_ = 1;
            operator_explicit_ = false;
            return action;
        }

        std::size_t motion_count = explicit_count ? count : 1;
        Motion motion = Motion::Left;
        bool is_motion = true;
        switch (value) {
            case 'h': motion = Motion::Left; break;
            case 'j': motion = Motion::Down; break;
            case 'k': motion = Motion::Up; break;
            case 'l': motion = Motion::Right; break;
            case '0': motion = Motion::LineBegin; break;
            case '^': motion = Motion::LineFirstNonBlank; motion_count = 1; break;
            case '$': motion = Motion::LineEnd; break;
            case 'G': motion = explicit_count ? Motion::GotoLine : Motion::GotoLastLine; break;
            case '%': motion = explicit_count ? Motion::PercentLine : Motion::MatchBracket; break;
            case 'w': motion = Motion::WordForward; break;
            case 'b': motion = Motion::WordBackward; break;
            case 'e': motion = Motion::WordEnd; break;
            case 'W': motion = Motion::WORDForward; break;
            case 'B': motion = Motion::WORDBackward; break;
            case 'E': motion = Motion::WORDEnd; break;
            case 'n': motion = Motion::SearchNext; break;
            case 'N': motion = Motion::SearchPrev; break;
            default: is_motion = false; break;
        }
        if (!is_motion) {
            pending_operator_ = ActionKind::None;
            operator_count_ = 1;
            operator_explicit_ = false;
            return {};
        }
        return finishOperator(motion, motion_count, explicit_count);
    }

    if (key.code_ == KeyCode::Character) {
        char value = key.value_;
        EditorAction action;
        switch (value) {
            case '\x12': action = command(ActionKind::Redo); break;             // <C-r>
            case '\x05': action = command(ActionKind::ScrollLinesDown); break;  // <C-e>
            case '\x19': action = command(ActionKind::ScrollLinesUp); break;    // <C-y>
            case '\x04': action = command(ActionKind::ScrollHalfDown); break;   // <C-d>
            case '\x15': action = command(ActionKind::ScrollHalfUp); break;     // <C-u>

            case 'h': action = motionAction(Motion::Left); break;
            case 'l': action = motionAction(Motion::Right); break;
            case 'j': action = motionAction(Motion::Down); break;
            case 'k': action = motionAction(Motion::Up); break;

            case '0': action = motionAction(Motion::LineBegin); break;
            case '^': action = motionAction(Motion::LineFirstNonBlank); break;
            case '$': action = motionAction(Motion::LineEnd); break;
            case 'G':
                if (explicit_count) {
                    action = motionAction(Motion::GotoLine);
                }
                else {
                    action = motionAction(Motion::GotoLastLine);
                }
                break;
            case 'g':
                pending_g_ = true;
                g_count_ = explicit_count ? count : 1;
                g_explicit_ = explicit_count;
                return {};
            case 'w': action = motionAction(Motion::WordForward); break;
            case 'b': action = motionAction(Motion::WordBackward); break;
            case 'e': action = motionAction(Motion::WordEnd); break;
            case 'W': action = motionAction(Motion::WORDForward); break;
            case 'B': action = motionAction(Motion::WORDBackward); break;
            case 'E': action = motionAction(Motion::WORDEnd); break;
            case '%':
                action = motionAction(explicit_count ? Motion::PercentLine : Motion::MatchBracket);
                break;
            case 'm':
                pending_mark_set_ = true;
                return {};
            case '\'':
            case '`':
                pending_mark_goto_ = true;
                return {};
            case '/':
            case '?':
                action = command(ActionKind::StartSearch);
                action.search_forward_ = (value == '/');
                break;
            case 'n': action = motionAction(Motion::SearchNext); break;
            case 'N': action = motionAction(Motion::SearchPrev); break;

            case 'i': action = command(ActionKind::InsertBefore); break;
            case 'a': action = command(ActionKind::InsertAfter); break;
            case 'I': action = command(ActionKind::InsertLineBegin); break;
            case 'A': action = command(ActionKind::InsertLineEnd); break;
            case 'o': action = command(ActionKind::OpenLineBelow); break;
            case 'O': action = command(ActionKind::OpenLineAbove); break;
            case ':': action = command(ActionKind::EnterCommandLine); break;

            case 'x': action = command(ActionKind::DeleteChar); break;
            case 'X': action = command(ActionKind::DeleteCharBackward); break;
            case '~': action = command(ActionKind::ToggleCase); break;
            case 'J': action = command(ActionKind::JoinLines); break;
            case 'D': action = command(ActionKind::DeleteToEnd); break;
            case 'C': action = command(ActionKind::ChangeToEnd); break;
            case 'Y': action = command(ActionKind::YankLine); break;
            case 'p': action = command(ActionKind::Put); break;
            case 'P': action = command(ActionKind::PutBefore); break;

            case 'u': action = command(ActionKind::Undo); break;
            case 'U': action = command(ActionKind::UndoLine); break;
            case '.': action = command(ActionKind::Repeat); break;

            case 'v': action = command(ActionKind::EnterVisual); break;
            case 'V': action = command(ActionKind::EnterVisualLine); break;

            case 'd': {
                pending_operator_ = ActionKind::Delete;
                operator_count_ = count;
                operator_explicit_ = explicit_count;
                return {};
            }
            case 'c': {
                pending_operator_ = ActionKind::Change;
                operator_count_ = count;
                operator_explicit_ = explicit_count;
                return {};
            }
            case 'y': {
                pending_operator_ = ActionKind::Yank;
                operator_count_ = count;
                operator_explicit_ = explicit_count;
                return {};
            }
            case '>': {
                pending_operator_ = ActionKind::Indent;
                operator_count_ = count;
                operator_explicit_ = explicit_count;
                return {};
            }
            case '<': {
                pending_operator_ = ActionKind::Outdent;
                operator_count_ = count;
                operator_explicit_ = explicit_count;
                return {};
            }
            case 'r':
                pending_replace_ = true;
                pending_replace_count_ = count;
                pending_replace_explicit_ = explicit_count;
                return {};
            case '"': pending_register_ = true; return {};
            case 'q': pending_record_ = true; return {};
            case '@':
                pending_macro_ = true;
                pending_macro_count_ = count;
                pending_macro_explicit_ = explicit_count;
                return {};
            case 'z': pending_z_ = true; return {};

            default: return {};
        }

        action.count_ = count;
        action.has_count_ = explicit_count;
        action.is_explicit_count_ = explicit_count;
        return action;
    }

    return {};
}

EditorAction NormalModeParser::GenerateMotion(Motion motion) {
    EditorAction action;
    action.kind_ = ActionKind::Move;
    action.motion_ = motion;
    return action;
}

EditorAction NormalModeParser::GenerateCommand(ActionKind kind) {
    EditorAction action;
    action.kind_ = kind;
    return action;
}

} // namespace sjtu
