/*
Command.hpp
用来将NormalMode下的用户输入转化成Editor可以看懂的EditorAction
*/
#ifndef MINIVIM_COMMAND_HPP
#define MINIVIM_COMMAND_HPP

#include <optional>
#include <string>
#include <cstddef>

#include "Key.hpp"
#include "Types.hpp"


namespace sjtu {

//ActionKind是给NormalMode的用户命令的简单枚举类
enum class ActionKind {
    //这些是Basic部分需要的ActionKind,None是占位符,Move表示包括hjkl在内的移动,后面分别对应i,a,:
    None,
    Move,
    InsertBefore,
    InsertAfter,
    EnterCommandLine,
    //在Advanced部分中你很可能需要添加别的ActionKind
    SetMark,
    GotoMark,
    StartSearch,

    InsertLineBegin,      // I
    InsertLineEnd,        // A
    OpenLineBelow,        // o
    OpenLineAbove,        // O
    DeleteChar,           // x
    DeleteCharBackward,   // X
    ReplaceChar,          // r{char}
    ToggleCase,           // ~
    JoinLines,            // J

    Delete,        // d / dd
    DeleteToEnd,   // D

    Change,
    ChangeToEnd,

    Yank,
    YankLine,
    Put,
    PutBefore,

    Indent,
    Outdent,
    IndentLine,
    OutdentLine,

    SetRegister,   // "x 之后记录下次寄存器名
    StartRecord,   // q{reg}
    StopRecord,    // q（录制中）
    ExecuteMacro,  // @{reg}
    ExecuteLastMacro, // Q

    Undo,
    Redo,
    UndoLine,

    Repeat,

    EnterVisual,
    EnterVisualLine,
    VisualDelete,
    VisualChange,
    VisualYank,
    VisualToggleCase,
    VisualIndent,
    VisualOutdent,

    TextObject,

    ScrollTop,
    ScrollCenter,
    ScrollBottom,
    ScrollLinesUp,
    ScrollLinesDown,
    ScrollHalfUp,
    ScrollHalfDown,
};

//EditorAction是在NormalMode下我们的Editor真正收到的指令,在Editor中会根据传入的Action的不同让各模块做出对应的处理
struct EditorAction {
    ActionKind kind_{ActionKind::None};
    std::optional<Motion> motion_{};//当kind_ = Move时,motion_才有意义,在Basic中表示移动方向(Motion的定义你可以右键跳转查看)
    //EditorAction和ActionKind分层设计是为了可扩展性,Basic部分的命令都是单个按键,但在Advanced部分中你会遇到多按键命令的情况,
    //这时候就会遇到按键的pending,比如dw,你可以先构造一个EditorAction存储kind_=Delete,等用户输入motion后令motion=w.
    //在Advanced部分中你很可能需要添加新的字段,比如std::optional<Count> count_{};
    std::size_t count_{1};
    bool has_count_{false};
    char char_arg_{0};

    bool is_explicit_count_{false};
    std::string search_arg_{};   // / ? 的输入串
    bool search_forward_{true};

    std::size_t operator_count_{1};   // operator 前的 count
    std::size_t motion_count_{1};     // motion 前的 count（解析后）

    // P8: 文本对象标识，用两个字符表示
    char textobj_kind_{0}; // 'i' or 'a'
    char textobj_delim_{0}; // 'w','W','s','p','(',')','[',']','{','}','<','>','"','\'','`'
};


class NormalModeParser {
//这个类用来处理用户按键的输入,对于Basic部分,每传入一个key你都可以让它生成一个完整的EditorAction(因为我们目前只支持单按键指令)
//在Advanced部分你很可能需要给已有接口添加多按键的逻辑/添加新的接口
public:
//把用户传入的新的key喂给parser,从parser生成当前的EditorAction,稍后转给Editor执行
//这是核心接口,适合扩展和沿用
    EditorAction Feed(KeyEvent key);
    void ResetPending();

private:
//两个辅助函数,从motion/actionkind直接生成对应editoraction,只对某些简单的情形生效.比如h,我们可以根据motion直接得到editoraction为{ActionKind::Move, Motion::h};
//这两个接口相当局限,在Advanced中你完全可以不管这两个接口,自己创建更方便的函数来辅助Feed函数
    EditorAction GenerateMotion(Motion motion);
    EditorAction GenerateCommand(ActionKind kind);

    std::string count_buf_;
    bool collecting_count_{false};

    // pending 状态
    bool pending_g_{false}; // 已输入 g，等待 g / e / E
    bool pending_mark_set_{false};  // 已输入 m，等待 {a-z}
    bool pending_mark_goto_{false}; // 已输入 '，等待 {a-z}
    bool pending_percent_{false};   // 已输入数字 + %（由 count 触发）

    bool pending_replace_{false}; // r 等待一个字符
    std::size_t pending_replace_count_{1};

    bool pending_delete_{false};
    std::size_t pending_delete_count_{1};

    bool pending_change_{false};
    std::size_t pending_change_count_{1};

    bool pending_yank_{false};
    std::size_t pending_yank_count_{1};

    bool pending_indent_{false};
    bool pending_outdent_{false};
    std::size_t pending_indent_count_{1};
    std::size_t pending_outdent_count_{1};

    bool pending_register_{false};
    bool pending_record_{false};
    bool pending_macro_{false};
    std::size_t pending_macro_count_{1};

    bool pending_visual_operator_{false};
    ActionKind pending_visual_kind_{ActionKind::None};
    bool pending_textobj_{false};
    char pending_textobj_kind_{0};

    bool pending_z_{false};
};

} // namespace sjtu

#endif // MINIVIM_COMMAND_HPP
