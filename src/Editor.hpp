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

struct RepeatRecord {
    bool valid_{false};
    EditorAction action_{};
    bool has_insert_{false};
    std::vector<KeyEvent> insert_keys_;
    char register_{0};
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
    void StartInsertSession(const EditorAction& entry_action, Position restore_cursor, std::size_t target_row, std::size_t insert_count);
    void FinishInsertSession();
    void UpdateLineSnapshot(std::size_t row);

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
    void AdjustMarksOnLinesInserted(std::size_t row, std::size_t count);
    void AdjustMarksOnLinesRemoved(std::size_t row, std::size_t count);
    RegisterContent* ActiveRegister();
    const RegisterContent* ActiveRegister() const;
    void StartMacroRecordingIfNeeded(KeyEvent key);
    void FinishKeyProcess();

    void SnapshotBeforeModification(Position restore_cursor,
                                    std::size_t target_row = static_cast<std::size_t>(-1));
    void CommitModification(Position restore_cursor);
    void DoUndo(std::size_t count);
    void DoRedo(std::size_t count);
    void DoUndoLine();
    std::vector<std::string> CurrentLines() const;
    void ApplyLines(const std::vector<std::string>& lines);

    void RecordRepeat(const EditorAction& action);
    void DoRepeat(std::size_t count, bool explicit_count);

    // Visual
    void HandleVisualKey(KeyEvent key);
    void EnterVisualMode(bool linewise, std::size_t count, bool explicit_count);
    void LeaveVisualMode();
    void RememberVisualSelection();
    Range GetVisualRange();
    void VisualDelete();
    void VisualChange();
    void VisualYank();
    void VisualToggleCase();
    void VisualIndent(bool right);

    // 文本对象
    Range ComputeTextObjectRange(char kind, char delim, std::size_t count, bool& ok);

    // 文件操作辅助
    bool IsModified() const { return buffer_.IsModified(); }
    void ExecuteEdit(const std::string& arg, bool force);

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
    std::string search_pattern_;
    std::string last_search_pattern_;
    bool last_search_forward_{true};
    bool has_last_search_{false};
    std::map<char, Position> marks_;


    bool insert_session_modified_{false};
    bool insert_session_active_{false};
    EditorAction insert_entry_action_{};
    std::size_t insert_replay_count_{1};
    bool insert_replay_in_progress_{false};
    char insert_register_{0};
    std::vector<KeyEvent> insert_session_keys_;


    RegisterContent unnamed_register_;


    std::array<RegisterContent, 26> named_registers_{};
    std::array<std::vector<KeyEvent>, 26> macros_{};
    char active_register_{0};
    bool recording_{false};
    char recording_register_{0};
    std::vector<KeyEvent> current_record_;
    char last_recorded_register_{0};
    int macro_depth_{0};
    bool in_macro_replay_{false};


    std::vector<UndoNode> undo_stack_;
    std::size_t undo_index_{0};
    std::vector<std::string> pending_before_lines_;
    Position pending_before_cursor_{};
    bool pending_modification_{false};
    bool pending_effective_{false};
    Position pending_restore_cursor_{};
    std::size_t pending_target_row_{0};
    std::string pending_target_content_;
    std::size_t pending_target_col_{0};
    bool pending_target_valid_{false};
    LineSnapshot line_snapshot_;
    bool applying_history_{false};
    bool repeat_replay_{false};
    bool last_modification_committed_{false};


    RepeatRecord repeat_record_;


    Position visual_anchor_{};
    bool visual_linewise_{false};
    Mode visual_previous_mode_{Mode::Normal};
    bool last_visual_valid_{false};
    bool last_visual_linewise_{false};
    std::size_t last_visual_size_{1};
    bool visual_area_remembered_{false};


    DisplayOptions display_;

    bool pending_visual_textobj_{false};
    char pending_visual_textobj_kind_{0};
};

} // namespace sjtu

#endif // MINIVIM_EDITOR_HPP
