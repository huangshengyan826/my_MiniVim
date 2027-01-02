/*
Window.hpp
Window保存光标位置和正文的可见区域,根据Buffer的行数和行长限制移动范围.
移动只改变光标和视口,文件内容的修改由Buffer完成.
*/
#ifndef MINIVIM_WINDOW_HPP
#define MINIVIM_WINDOW_HPP

#include "Buffer.hpp"
#include "Types.hpp"
#include <limits>


namespace sjtu {

class Window {

public:
    static constexpr std::size_t CURSWANT_MAX = static_cast<std::size_t>(-1);

    void Resize(ScreenSize terminal_size);
    bool ApplyMotion(const Buffer& buffer, Motion motion);
    bool ApplyMotion(const Buffer& buffer, Motion motion, std::size_t count);
    void EnsureCursorVisible(const Buffer& buffer);
    void SetNumberWidth(std::size_t width) { number_width_ = width; }

    //allow_line_end为true时允许停在最后一个字符之后,供插入模式使用
    void SetCursor(const Buffer& buffer, Position position, bool allow_line_end);
    const Position& GetCursor() const ;
    const Viewport& GetViewport() const ;

    std::size_t GetCurswant() const { return desired_column_; }
    void SetCurswant(std::size_t col) { desired_column_ = col; }
    void SetTop(std::size_t top) { viewport_.top_ = top; }
    void SetLeft(std::size_t left) { viewport_.left_ = left; }

    // P1: 设置光标并显式指定 curswant 策略
    void SetCursorKeepCurswant(const Buffer& buffer, Position position, bool allow_line_end);

    // 窗口滚动
    void ScrollLines(const Buffer& buffer, long delta);      // <C-e>/<C-y>
    void ScrollHalfScreen(const Buffer& buffer, long delta); // <C-d>/<C-u>
    void AlignTop(const Buffer& buffer);                     // zt
    void AlignCenter(const Buffer& buffer);                  // zz
    void AlignBottom(const Buffer& buffer);                  // zb

private:
    void MoveLeft(const Buffer& buffer, size_t count);
    void MoveRight(const Buffer& buffer, size_t count);
    void MoveUp(const Buffer& buffer, size_t count);
    void MoveDown(const Buffer& buffer, size_t count);

    Position cursor_{}; //Buffer中的光标位置
    Viewport viewport_{}; //正文可见区域及其滚动偏移
    std::size_t number_width_{0}; //行号栏宽度,正文可见宽度要从窗口宽度中扣除
    size_t desired_column_{0}; //上下移动时希望保持的显示列,经过短行时也保留这个目标

    void MoveLineBegin(const Buffer& buffer);
    void MoveLineFirstNonBlank(const Buffer& buffer);
    bool MoveLineEnd(const Buffer& buffer, std::size_t count);
    void MoveGotoLine(const Buffer& buffer, std::size_t line_number);
    void MoveWord(const Buffer& buffer, std::size_t count, bool big_word, bool backward, bool dummy);
    void MoveWordEnd(const Buffer& buffer, std::size_t count, bool big_word);
    void MoveWordEndBackward(const Buffer& buffer, std::size_t count, bool big_word);
    bool MoveMatchBracket(const Buffer& buffer);
    bool MovePercentLine(const Buffer& buffer, std::size_t count);
};

} // namespace sjtu

#endif // MINIVIM_WINDOW_HPP
