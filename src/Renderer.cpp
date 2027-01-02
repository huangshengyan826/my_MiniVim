#include "Renderer.hpp"
#include "TextLayout.hpp"

#include <algorithm>
#include <utility>

namespace sjtu {

//我们在Render中保留了所有需要用到控制序列的部分逻辑,你不应该修改它们.
//啥是控制序列?它们是嵌入在文本流中的“指令”,告诉终端执行特定操作(比如移动光标、改变文字颜色、清屏或清除行内容).
namespace {

void AppendClearedLine(std::string& frame, std::string_view contents, std::size_t width, bool newline) {
    //追加不超过width列的显示内容,再用ESC[K清除这一行余下的旧内容
    //需要换行时同时输出回车和换行,因为raw模式关闭了终端的自动输出转换
    //你在生成帧的时候生成每一行都应该调用这个函数
    frame.append(contents.substr(0, width));
    frame += "\x1b[K";
    if (newline) {
        frame += "\r\n";
    }
}

std::string CursorSequence(std::size_t row, std::size_t column) {
    //生成定位光标的ANSI转义序列,这里接收的行列都从1开始
    return "\x1b[" + std::to_string(row) + ';' + std::to_string(column) + 'H';
}

bool PositionLess(const Position& a, const Position& b) {
    return a.row_ < b.row_ || (a.row_ == b.row_ && a.column_ < b.column_);
}

}

std::string Renderer::Render(const Buffer& buffer, const Window& window, const RenderState& state) const {
    auto& viewport = window.GetViewport();
    std::size_t total_width = std::max<std::size_t>(viewport.columns_, 1);
    Position cursor = window.GetCursor();
    std::size_t cursor_row = cursor.row_;
    std::size_t number_width = ComputeNumberWidth(buffer, viewport, state.display_, cursor_row);
    if (number_width > total_width) {
        number_width = total_width;
    }
    std::size_t text_width = total_width - number_width;

    bool visual = state.visual_active_;
    Position visual_start = state.visual_anchor_;
    Position visual_end = state.visual_cursor_;
    if (visual && PositionLess(visual_end, visual_start)) {
        std::swap(visual_start, visual_end);
    }
    bool visual_linewise = state.visual_linewise_;

    std::string frame;
    frame.reserve((viewport.rows_ + 1) * (total_width + 8));
    frame += "\x1b[?25l";
    frame += "\x1b[H";

    for (std::size_t screen_row = 0; screen_row < viewport.rows_; ++screen_row) {
        std::size_t buffer_row = screen_row + viewport.top_;
        bool text_row = buffer_row < buffer.GetLineCount();

        std::string content;
        if (number_width > 0) {
            if (text_row) {
                content = FormatLineNumber(buffer_row, cursor_row, state.display_, number_width);
            }
            else {
                content.assign(number_width, ' ');
            }
        }

        if (!text_row) {
            content += "~";
            AppendClearedLine(frame, content, total_width, true);
            continue;
        }

        const std::string& line = buffer.GetLineAt(buffer_row);
        bool selected_row = false;
        std::size_t sel_begin = 0;
        std::size_t sel_end = 0;
        if (visual) {
            if (visual_linewise) {
                if (buffer_row >= visual_start.row_ && buffer_row <= visual_end.row_) {
                    selected_row = true;
                    sel_begin = 0;
                    sel_end = line.size();
                }
            }
            else if (buffer_row >= visual_start.row_ && buffer_row <= visual_end.row_) {
                selected_row = true;
                sel_begin = (buffer_row == visual_start.row_) ? visual_start.column_ : 0;
                if (buffer_row == visual_end.row_) {
                    sel_end = std::min(line.size(), visual_end.column_ + 1);
                }
                else {
                    sel_end = line.size();
                }
                if (sel_begin > sel_end) {
                    sel_begin = sel_end;
                }
            }
        }

        std::string body;
        std::size_t cur_column = 0;
        bool reverse = false;
        bool has_escape = false;
        if (text_width > 0) {
            for (std::size_t i = 0; i < line.size() && cur_column < viewport.left_ + text_width; ++i) {
                std::size_t next_column = NextScreenColumn(cur_column, line[i]);
                std::size_t l = std::max(cur_column, viewport.left_);
                std::size_t h = std::min(next_column, viewport.left_ + text_width);
                if (l < h) {
                    bool selected = selected_row && i >= sel_begin && i < sel_end;
                    if (selected != reverse) {
                        body += selected ? "\x1b[7m" : "\x1b[27m";
                        has_escape = true;
                        reverse = selected;
                    }
                    if (line[i] == '\t') {
                        body.append(h - l, ' ');
                    }
                    else {
                        body.push_back(line[i]);
                    }
                }
                cur_column = next_column;
            }
        }
        if (reverse) {
            body += "\x1b[27m";
            has_escape = true;
        }

        content += body;
        if (has_escape) {
            AppendClearedLine(frame, content, content.size(), true);
        }
        else {
            AppendClearedLine(frame, content, total_width, true);
        }
    }

    std::string bottom;
    if (state.mode_ == Mode::CommandLine) {
        bottom = ":" + state.command_;
    }
    else if (state.search_input_) {
        bottom = std::string(state.search_forward_ ? "/" : "?") + state.search_pattern_;
    }
    else if (!state.message_.empty()) {
        bottom = state.message_;
    }
    else if (state.mode_ == Mode::Insert) {
        bottom = "-- INSERT --";
    }
    else if (state.mode_ == Mode::Visual) {
        bottom = "-- VISUAL --";
    }
    else if (state.mode_ == Mode::VisualLine) {
        bottom = "-- VISUAL LINE --";
    }
    AppendClearedLine(frame, bottom, total_width, false);

    std::size_t cursor_screen_row = 0;
    std::size_t cursor_screen_column = 0;
    if (state.mode_ == Mode::CommandLine) {
        cursor_screen_row = viewport.rows_;
        cursor_screen_column = state.command_.size() + 1;
    }
    else if (state.search_input_) {
        cursor_screen_row = viewport.rows_;
        cursor_screen_column = state.search_pattern_.size() + 1;
    }
    else {
        cursor_screen_row = cursor.row_ >= viewport.top_ ? cursor.row_ - viewport.top_ : 0;
        if (cursor.row_ < buffer.GetLineCount()) {
            const std::string& line = buffer.GetLineAt(cursor.row_);
            std::size_t display_column = BufferColumnToRenderColumn(line, cursor.column_);
            std::size_t offset = display_column >= viewport.left_ ? display_column - viewport.left_ : 0;
            cursor_screen_column = number_width + offset;
        }
        if (cursor_screen_column >= total_width) {
            cursor_screen_column = total_width - 1;
        }
    }

    frame += CursorSequence(cursor_screen_row + 1, cursor_screen_column + 1);
    frame += "\x1b[?25h";
    return frame;
}

std::string Renderer::ExpandForDisplay(std::string_view line) {
    std::string expanded;
    std::size_t current_column = 0;

    for (char c : line) {
        if (c == '\t') {
            std::size_t spaces = tabStop - (current_column % tabStop);
            expanded.append(spaces, ' ');
            current_column += spaces;
        }
        else {
            expanded.push_back(c);
            current_column++;
        }
    }
    return expanded;
}

std::size_t Renderer::ComputeNumberWidth(const Buffer& buffer, const Viewport& viewport, const DisplayOptions& opts, std::size_t cursor_row) {
    if (!opts.number_ && !opts.relativenumber_) {
        return 0;
    }

    std::size_t min_width = 4;
    std::size_t digits = 1;
    if (opts.number_) {
        std::size_t last = buffer.GetLineCount();
        digits = std::to_string(last).size();
    }
    if (opts.relativenumber_) {
        std::size_t h = std::max<std::size_t>(1, viewport.rows_);
        std::size_t rel_digits = std::to_string(h).size();
        if (rel_digits > digits) {
            digits = rel_digits;
        }
    }

    (void)cursor_row;
    return std::max(min_width, digits + 1);
}

std::string Renderer::FormatLineNumber(std::size_t row, std::size_t cursor_row, const DisplayOptions& opts, std::size_t width) {
    if (!opts.number_ && !opts.relativenumber_) {
        return "";
    }

    std::string text;
    bool left_align = false;
    bool is_cur = (row == cursor_row);
    if (opts.number_ && opts.relativenumber_) {
        if (is_cur) {
            text = std::to_string(row + 1);
            left_align = true;
        }
        else {
            long rel = static_cast<long>(row) - static_cast<long>(cursor_row);
            if (rel < 0) {rel = -rel;}
            text = std::to_string(rel);
        }
    }
    else if (opts.number_) {
        text = std::to_string(row + 1);
    }
    else {
        long rel = static_cast<long>(row) - static_cast<long>(cursor_row);
        if (rel < 0) {rel = -rel;}
        text = std::to_string(rel);
    }

    std::size_t field = width > 0 ? width - 1 : 0;
    std::string out(field, ' ');
    if (text.size() >= field) {
        // 正常情况下 ComputeNumberWidth 已保证能放下；这里做保护，避免越界
        out = text.substr(0, field);
    }
    else if (left_align) {
        out.replace(0, text.size(), text);
    }
    else {
        out.replace(field - text.size(), text.size(), text);
    }
    return out + ' ';
}

} // namespace sjtu
