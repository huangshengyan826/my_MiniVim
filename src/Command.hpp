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

enum class ActionKind {
    None,
    Move,
    InsertBefore,
    InsertAfter,
    EnterCommandLine,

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

    // 文本对象标识，用两个字符表示
    char textobj_kind_{0}; // 'i' or 'a'
    char textobj_delim_{0}; // 'w','W','s','p','(',')','[',']','{','}','<','>','"','\'','`'
};


class NormalModeParser {
//这个类用来处理用户按键的输入,对于Basic部分,每传入一个key你都可以让它生成一个完整的EditorAction(因为我们目前只支持单按键指令)
//在Advanced部分你很可能需要给已有接口添加多按键的逻辑/添加新的接口
public:
//把用户传入的新的key喂给parser,从parser生成当前的EditorAction,稍后转给Editor执行
    EditorAction Feed(KeyEvent key);
    void ResetPending();
    // 是否有正在等待后续按键的命令
    bool HasPending() const;
    void SetVisualMode(bool visual) { visual_mode_ = visual; }

private:
//两个辅助函数,从motion/actionkind直接生成对应editoraction,只对某些简单的情形生效.比如h,我们可以根据motion直接得到editoraction为{ActionKind::Move, Motion::h};
//这两个接口相当局限,在Advanced中你完全可以不管这两个接口,自己创建更方便的函数来辅助Feed函数
    EditorAction GenerateMotion(Motion motion);
    EditorAction GenerateCommand(ActionKind kind);

    std::string count_buf_;
    bool collecting_count_{false};

    // pending 状态
    bool pending_g_{false}; // 已输入 g，等待 g / e / E
    std::size_t g_count_{1};
    bool g_explicit_{false};

    bool pending_mark_set_{false};  // 已输入 m，等待 {a-z}
    bool pending_mark_goto_{false}; // 已输入 ' 或 `，等待 {a-z}

    bool pending_replace_{false}; // r 等待一个字符
    std::size_t pending_replace_count_{1};
    bool pending_replace_explicit_{false};

    // 正在等待 motion / textobject / 第二个 operator 的 operator
    ActionKind pending_operator_{ActionKind::None};
    std::size_t operator_count_{1};
    bool operator_explicit_{false};

    // operator 后的 i/a，等待文字对象种类
    bool pending_textobj_{false};
    char pending_textobj_kind_{0};
    std::size_t pending_textobj_count_{1};
    bool pending_textobj_explicit_{false};

    bool pending_register_{false};
    bool pending_record_{false};
    bool pending_macro_{false};
    std::size_t pending_macro_count_{1};
    bool pending_macro_explicit_{false};
    bool pending_z_{false};

    bool visual_mode_{false};
};

} // namespace sjtu

#endif // MINIVIM_COMMAND_HPP
