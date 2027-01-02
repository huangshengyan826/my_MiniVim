#include <fstream>

#include "Buffer.hpp"

namespace sjtu {

Buffer::Buffer(const std::filesystem::path& path){
    path_ = path;
    is_modified_ = false;

    if (path_.empty()){
        lines_.push_back("");
        return;
    }

    // 文件不存在时按 Vim 的方式新建空缓冲区并记住文件名
    if (!std::filesystem::exists(path_)) {
        lines_.push_back("");
        return;
    }

    std::ifstream file(path);
    if(!file){
        throw std::runtime_error("Failed to open: " + path.string());
    }
    std::string line;

    while(std::getline(file, line)){
        lines_.push_back(std::move(line));
        line.clear();
    }
    if(file.bad()){
        throw std::runtime_error("Failed to read:" + path.string());
    }
    if(lines_.empty()){
        lines_.push_back("");
    }
    //从path指向的文件构造Buffer,你需要打开文件并且把文件内容填充进Buffer,并正确初始化一些状态.
    //注意path可能为空的边界情况
}

Buffer::Buffer(std::vector<std::string> lines, std::filesystem::path path) {
    lines_ = lines;
    path_ = path;
    if (lines_.empty()){
        lines_.push_back("");
    }
    is_modified_ = false;
}

std::size_t Buffer::GetLineCount() const {
    //返回文件行数
    return lines_.size();
}

const std::string& Buffer::GetLineAt(std::size_t row) const {
    //返回第row行的内容
    return lines_[row];
}


std::string Buffer::GetDisplayName() const {
    //返回文件名,若是新文件,返回"[No Name]"
    if (path_.empty()){
        return "[No Name]";
    }
    return path_.filename().string();
}

bool Buffer::IsModified() const {
    //返回文件和上次保存比起来是否被修改过
    return is_modified_;
}

void Buffer::InsertCharacter(std::size_t row, std::size_t column, char value) {
    //在第row行第col列插入一个value, 注意越界检查
    if (row<lines_.size() && column<=lines_[row].length()){
        lines_[row].insert(lines_[row].begin() + static_cast<std::ptrdiff_t>(column), value);
        is_modified_ = true;
    }
    else{
        return;
    }
}

void Buffer::EraseCharacter(std::size_t row, std::size_t column) {
   //在第row行第col列删除一个value
   if (row<lines_.size() && column<lines_[row].length()){
        lines_[row].erase(lines_[row].begin() + static_cast<ptrdiff_t>(column));
        is_modified_ = true;
    }
    else{
        return;
    }
}

void Buffer::SplitLine(std::size_t row, std::size_t column) {
    //在第row行第col列分割
    if (row<lines_.size() && column<=lines_[row].length()){
        std::string& line = lines_[row];
        std::string tail = line.substr(column);
        line.erase(column);
        lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(row) + 1, std::move(tail));
        
        is_modified_ = true;
    }
    else{
        return;
    }
}

void Buffer::JoinLine(std::size_t row) {
   //把第row + 1行合并进第row行
    if (row + 1 < lines_.size()){
        std::string line = lines_[row + 1];
        lines_.erase(lines_.begin() + static_cast<ptrdiff_t>(row) + 1);
        lines_[row].append(line);

        is_modified_ = true;
    }
    else{
        return;
    }
}

void Buffer::Save() {
   //把文件内容保存, 直接调用WriteTo方法
   if (path_.empty()){
    throw std::runtime_error("No file name.");
   }
   WriteTo(path_);

   is_modified_ = false;
}

void Buffer::SaveAs(const std::filesystem::path& path, bool update_name) {
    if(path.empty()) {
        throw std::runtime_error("No file name.");
    }
    WriteTo(path);
    if (update_name) {
        path_ = path;
    }

    is_modified_ = false;
}


void Buffer::WriteTo(const std::filesystem::path& path) const {
   //实际将缓冲区中的内容写入path指向的文件中
   std::ofstream file(path);

   if(!file) {
        throw std::runtime_error("Failed to open: " + path.string());
    }
    if (!(lines_.size() == 1 && lines_[0].empty())) {
        for(const auto &line : lines_) {
            file << line << '\n';
        }
    }
    file.flush();
    if (!file) {
        throw std::runtime_error("Failed to write: " + path.string());
    }
}

void Buffer::EnsureNonEmpty() {
    if (lines_.empty()) {
        lines_.push_back("");
    }
}

void Buffer::SetLine(std::size_t row, std::string content, bool mark_modified) {
    if (row >= lines_.size()) {return;}
    lines_[row] = std::move(content);
    if (mark_modified) {
        is_modified_ = true;
    }
}

void Buffer::InsertLine(std::size_t row, std::string content, bool mark_modified) {
    if (row > lines_.size()) {
        row = lines_.size();
    }
    lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(row), std::move(content));
    if (mark_modified) {
        is_modified_ = true;
    }
}

void Buffer::EraseLine(std::size_t row, bool mark_modified) {
    if (row >= lines_.size()) {return;}
    lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(row));
    EnsureNonEmpty();
    if (mark_modified) {
        is_modified_ = true;
    }
}

std::vector<std::string> Buffer::GetLines(std::size_t row_begin, std::size_t row_end) const {
    if (row_begin > lines_.size()) {
        row_begin = lines_.size();
    }
    if (row_end > lines_.size()) {
        row_end = lines_.size();
    }
    if (row_begin >= row_end) {return {};}
    return std::vector<std::string>(lines_.begin() + static_cast<std::ptrdiff_t>(row_begin), lines_.begin() + static_cast<std::ptrdiff_t>(row_end));
}

void Buffer::EraseRange(Position start, Position end) {
    if (start.row_ > end.row_) {
        std::swap(start, end);
    }

    if (start.row_ >= lines_.size() || end.row_ >= lines_.size()) {
        return;
    }

    if (start.row_ == end.row_) {
        auto& line = lines_[start.row_];
        if (start.column_ <= line.size() && end.column_ <= line.size() && start.column_ <= end.column_) {
            line.erase(start.column_, end.column_ - start.column_);
        }
    }

    else {
        std::string merged = lines_[start.row_].substr(0, start.column_);
        if (end.column_ < lines_[end.row_].size()) {
            merged += lines_[end.row_].substr(end.column_);
        }

        lines_[start.row_] = std::move(merged);
        lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(start.row_ + 1), lines_.begin() + static_cast<std::ptrdiff_t>(end.row_ + 1));
        EnsureNonEmpty();
    }
    
    is_modified_ = true;
}

} // namespace sjtu
