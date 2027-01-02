/*
Editor.hpp
Editor负责协调各个模块,保存当前模式,并根据输入调用Buffer和Window完成编辑.
你可以沿着Run -> ProcessKey -> 各模式的处理函数阅读程序,再看RefreshScreen如何把结果显示出来.
*/
#ifndef MINIVIM_EDITOR_HPP
#define MINIVIM_EDITOR_HPP

#include <filesystem>
#include <string>
#include <map>
#include <vector>
#include <array>

#include "Buffer.hpp"
#include "Command.hpp"
#include "Renderer.hpp"
#include "Terminal.hpp"
#include "Types.hpp"
#include "Window.hpp"


namespace sjtu {

// 历史节点
struct UndoNode {
    std::vector<std::string> lines_before;
    std::vector<std::string> lines_after;
    Position cursor_before{};
    Position cursor_after{};
    bool valid_{false};
};

// 行快照
struct LineSnapshot {
    bool valid_{false};
    std::size_t row_{0};
    std::string content_;
    std::size_t col_{0};
};


class Editor {

public:
    explicit Editor(const std::filesystem::path& path = {});

    //编辑器的主循环,直到用户要求退出
    void Run();
    bool IsRunning() const noexcept;

private:
    //屏幕刷新,生成新的一帧,在Run循环中第一个调用
    void RefreshScreen();

    //总执行逻辑,根据Key和Mode分发给下属函数来处理
    void ProcessKey(KeyEvent key);

    //ProcessKey的下属函数之一,Editor对NormalMode下的Action的执行,这个action是从parser传进来的
    void Execute(const EditorAction& action);

    //ProcessKey的下属函数之一,Editor在InsertMode下对于KeyEvent的处理逻辑
    //FAQ:为啥InsertMode和CommandMode的处理直接属于Editor.hpp/cpp,而NormalMode则分出去一个单独的文件(Command.hpp/cpp)?
    //NormalMode的命令解析部分比较复杂所以我们单独解析,而这两部分逻辑需要Editor直接统筹全局其他模块且比较简明
    void EnterInsert(Position position);
    void LeaveInsert();
    void HandleInsert(KeyEvent key);

    //ProcessKey的下属函数之一,Editor在CommandMode下对于KeyEvent的处理逻辑
    void HandleCommandLine(KeyEvent key);
    void ExecuteCommandLine();
    void LeaveCommandLine();

    bool SaveBuffer(const std::filesystem::path& path = {});
    
    void HandleSearchInput(KeyEvent key);
    void DoSearch(const std::string& pattern, bool forward, std::size_t count);

    void DoDeleteChar(std::size_t count);
    void DoDeleteCharBackward(std::size_t count);
    void DoReplaceChar(char ch, std::size_t count);
    void DoToggleCase(std::size_t count);
    void DoJoinLines(std::size_t count);
    void OpenLine(bool below);

    void WriteRegister(const std::string& text, bool linewise);
    std::string RegisterText(bool& linewise) const;
    Range ComputeMotionRange(const Motion& motion, std::size_t count, bool& ok);
    void DoDeleteMotion(const EditorAction& action);
    void DoDeleteToEnd(std::size_t count);

    void DoChangeMotion(const EditorAction& action);
    void DoChangeToEnd(std::size_t count);

    void DoYankMotion(const EditorAction& action);
    void DoYankLine(std::size_t count);
    void DoPut(std::size_t count, bool before);

    void DoIndentMotion(const EditorAction& action, bool right);
    void DoIndentLine(std::size_t count, bool right);
    void ApplyIndentRows(std::size_t row_begin, std::size_t row_end, bool right);

    void DoSetRegister(char reg);
    void DoStartRecord(char reg);
    void DoStopRecord();
    void DoExecuteMacro(char reg, std::size_t count);
    RegisterContent* ActiveRegister();
    void StartMacroRecordingIfNeeded(KeyEvent key);
    void FinishKeyProcess();

    void SnapshotBeforeModification(Position restore_cursor);
    void CommitModification(Position restore_cursor);
    void DoUndo(std::size_t count);
    void DoRedo(std::size_t count);
    void DoUndoLine();
    std::vector<std::string> CurrentLines() const;
    void ApplyLines(const std::vector<std::string>& lines);

    Buffer buffer_; //文件的实际内容
    Terminal terminal_; //读取按键,向终端输出,管理终端设置
    Window window_; //光标和当前可见区域
    Renderer renderer_; //根据内容和状态生成要输出的画面
    NormalModeParser normal_parser_; //把Normal模式的按键转换成EditorAction

    Mode mode_{Mode::Normal}; //当前编辑模式
    std::string command_; //命令行模式下已经输入的内容,不含开头的冒号
    std::string message_; //底部的提示或错误信息
    bool running_{true}; //设为false后结束主循环
    
    bool in_search_input_{false};
    bool search_forward_{true};
    std::string search_pattern_;       // 当前输入
    std::string last_search_pattern_;  // 上次提交的
    bool last_search_forward_{true};
    bool has_last_search_{false};
    std::map<char, Position> marks_;   // a-z 局部标记

    bool insert_session_modified_{false};   // 本次 Insert session 是否实际改了文本
    bool insert_session_active_{false};
    std::size_t insert_repeat_count_{1};    // 当前 Insert 的 count
    bool insert_from_count_{false};

    RegisterContent unnamed_register_;

    std::array<RegisterContent, 26> named_registers_{};
    std::array<std::vector<KeyEvent>, 26> macros_{};
    char active_register_{0}; // 0 表示 unnamed；'a'-'z' 指定寄存器
    bool recording_{false};
    char recording_register_{0};
    std::vector<KeyEvent> current_record_;
    char last_recorded_register_{0};
    int macro_depth_{0};
    bool in_macro_replay_{false};

    std::vector<UndoNode> undo_stack_;
    std::size_t undo_index_{0};      // 已应用的修改数（redo 栈 = [undo_index_, size)）
    std::vector<std::string> pending_before_lines_;
    Position pending_before_cursor_{};
    bool pending_modification_{false};
    Position pending_restore_cursor_{};
    LineSnapshot line_snapshot_;
    bool applying_history_{false};
};

} // namespace sjtu

#endif // MINIVIM_EDITOR_HPP
