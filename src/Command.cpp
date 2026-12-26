#include "Command.hpp"

namespace sjtu {

EditorAction NormalModeParser::Feed(KeyEvent key) {
    //根据传入的key生成Action,在Basic部分中你应该直接调用GenerateMotion
    if (key.code_ == KeyCode::Escape) {
        count_buf_.clear();
        collecting_count_ = false;
        return {};
    }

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
    return {ActionKind::Move, motion};
}

EditorAction NormalModeParser::GenerateCommand(ActionKind kind) {
    return {kind, std::nullopt};
}

} // namespace sjtu
