/*
Types.hpp
这里放各模块共用的简单类型
注意字符下标和显示列不是一回事,一个Tab在Buffer中只有一个字符,在屏幕上可能占多列.
*/
#ifndef MINIVIM_TYPES_HPP
#define MINIVIM_TYPES_HPP

#include <cstddef>
#include <string>

namespace sjtu {

constexpr std::size_t COUNT_MAX = 1000000;

struct Position {
    //Buffer中的行号和字符下标;插入模式的column_可以等于该行长度
    size_t row_{0};
    size_t column_{0};
};

struct ScreenSize {
    //终端的总行数和总列数,包括底部用于显示命令或提示的那一行
    size_t rows_{0};
    size_t columns_{0};
};

struct Viewport {
    //top_是顶部可见的Buffer行号,left_是左侧可见的显示列
    //rows_和columns_是正文区域的高度和宽度,不包含底部提示行
    size_t top_{0};
    size_t left_{0};
    size_t rows_{1};
    size_t columns_{1};
};

//分别表示普通模式、插入模式和冒号命令行模式
enum class Mode {
    Normal,
    Insert,
    CommandLine,
    Visual,
    VisualLine,
};

//Basic中支持的四个移动方向,可以由hjkl等按键生成
enum class Motion {
    // Basic
    Left, Down, Up, Right,
    // 行内
    LineBegin,          // 0
    LineFirstNonBlank,  // ^
    LineEnd,            // $
    // 行跳转
    GotoFirstLine,      // gg
    GotoLastLine,       // G
    GotoLine,           // [count]gg / [count]G
    // 单词
    WordForward, WordBackward, WordEnd, WordEndBackward,
    WORDForward, WORDBackward, WORDEnd, WORDEndBackward,
    // 括号/百分比
    MatchBracket, PercentLine,
    // 标记
    GotoMark,
    // 搜索
    SearchNext, SearchPrev,
};

enum class RangeType {
    CharacterwiseInclusive,
    CharacterwiseExclusive,
    Linewise,
};

struct Range {
    Position start_{};
    Position end_{};
    RangeType type_{RangeType::CharacterwiseExclusive};
    bool valid_{false};
};

struct RegisterContent {
    std::string text_;
    bool linewise_{false};
    bool empty_{true};
};

// 行号选项
struct DisplayOptions {
    bool number_{false};
    bool relativenumber_{false};
};

} // namespace sjtu

#endif // MINIVIM_TYPES_HPP
