#include "Renderer.hpp"
#include "TextLayout.hpp"

#include <algorithm>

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

}

std::string Renderer::Render(const Buffer& buffer, const Window& window, const RenderState& state) const {
    //1. 隐藏光标并回到屏幕左上角,开始拼接新的一帧(一帧就是一个长string)
    //2. 按视口逐行取Buffer内容,展开Tab后再横向截取;超出文件的行显示~
    //3. 绘制底部一行,优先显示命令行,其次是提示信息,最后是Insert模式标记
    //4. 根据当前模式计算光标的屏幕位置,追加定位序列并重新显示光标
    //你应该区分我们的Cursor光标(它代表当前用户在修改文件的哪个位置)和终端显示的白色亮条,白色亮条在屏幕中的位置是由光标位置和视口位置计算的
    auto& viewport = window.GetViewport();
    auto width = std::max<std::size_t>(viewport.columns_, 1);

    std::string frame;
    frame.reserve((viewport.rows_ + 1) * (width + 8));
    frame += "\x1b[?25l";
    frame += "\x1b[H";

    for (std::size_t screen_row = 0; screen_row < viewport.rows_; ++screen_row) {
        std::size_t buffer_row = screen_row + viewport.top_;
        std::string visible_part;
        
        visible_part.reserve(width);
        
        if(buffer_row < buffer.GetLineCount()){
            const std::string& line = buffer.GetLineAt(buffer_row);
            std::size_t cur_column = 0;
            
            for(char ch : line){
                std::size_t next_column = NextScreenColumn(cur_column, ch);
                std::size_t l = std::max(cur_column, viewport.left_);
                std::size_t h = std::min(next_column, viewport.left_ + width);
                
                if(l < h){
                    if(ch=='\t'){
                        visible_part.append(h - l, ' ');
                    }
                    else{
                        visible_part.push_back(ch);
                    }
                }
                cur_column = next_column;
                if(cur_column >= viewport.left_ + width){
                    break;
                }
            }
        }
        else{
            visible_part = "~";
        }

            AppendClearedLine(frame,visible_part,width,true);
        
    }

    std::string bottom;
    if(state.mode_ == Mode::CommandLine){
        bottom = ":" + state.command_;
    }
    else if (!state.message_.empty()){
        bottom = state.message_;
    }
    else if (state.mode_ == Mode::Insert){
        bottom = "-- INSERT --";
    }
    AppendClearedLine(frame, bottom, width, false);
    //这里是提示3中的部分
    //我们只会在CommandMode的时候检查一下底部的命令内容,在NormalMode不会看底部,所以message你可以随意写

    std::size_t cursor_row{0};
    std::size_t cursor_column{0};

    if (state.mode_==Mode::CommandLine){
        cursor_row = viewport.rows_;
        cursor_column = state.command_.length() + 1;
    }
    else{
        Position cursor = window.GetCursor();
        cursor_row = (cursor.row_ >= viewport.top_) ? cursor.row_ -viewport.top_ : 0;
        
        if(cursor.row_ < buffer.GetLineCount()){
            const std::string &line = buffer.GetLineAt(cursor.row_);
            std::size_t display_column = BufferColumnToRenderColumn(line, cursor.column_);
            cursor_column = (display_column >= viewport.left_) ? display_column - viewport.left_ : 0;  
        }
    }

    frame += CursorSequence(cursor_row + 1, cursor_column + 1);
    frame += "\x1b[?25h";
    return frame;
}

std::string Renderer::ExpandForDisplay(std::string_view line) {
    std::string expanded;
    std::size_t current_column = 0;

    for (char c : line){
        if (c == '\t'){
            std::size_t spaces = tabStop - (current_column % tabStop);
            expanded.append(spaces,' ');
            current_column += spaces;
        }
        else{
            expanded.push_back(c);
            current_column++;
        }
    }
    return expanded;
    //从左到右扫描buffer中一整行的实际内容,并扩展到render应该输出的视图
    //你应该在Render中调用这个函数,并把函数返回的结果按照视口剪切用于Render的某些行
    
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
        std::size_t h = viewport.rows_;
        std::size_t rel_digits = std::to_string(h).size();
        if (rel_digits > digits) {
            digits = rel_digits;
        }
    }

    (void)cursor_row;
    std::size_t w = std::max(min_width, digits + 1);
    return w;
}

std::string Renderer::FormatLineNumber(std::size_t row, std::size_t cursor_row, const DisplayOptions& opts, std::size_t width) {
    if (!opts.number_ && !opts.relativenumber_) {
        return "";
    }

    std::string text;
    bool is_cur = (row == cursor_row);
    if (opts.number_ && opts.relativenumber_) {
        if (is_cur) {
            text = std::to_string(row + 1);
  
            if (text.size() + 1 < width) {
                text.append(width - 1 - text.size(), ' ');
            }
            else {
                text += ' ';
            }
        }
        else {
            long rel = static_cast<long>(row) - static_cast<long>(cursor_row);
            if (rel < 0) {
                rel = -rel;
            }

            text = std::to_string(rel);
            if (text.size() + 1 < width) {
                text.insert(0, width - 1 - text.size(), ' ');
            }

            text += ' ';
        }
        return text;
    }

    if (opts.number_) {
        text = std::to_string(row + 1);
    }
    else {
        long rel = static_cast<long>(row) - static_cast<long>(cursor_row);
        if (rel < 0) {
            rel = -rel;
        }

        text = std::to_string(rel);
    }

    std::string out(width, ' ');
    if (text.size() + 1 <= width) {
        out.replace(width - 1 - text.size(), text.size(), text);
    }
    else {
        out = text + ' ';
    }
    
    return out;
}

} // namespace sjtu
