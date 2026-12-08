// binary_file.cpp - see binary_file.h
#include "binary_file.h"

#include <filesystem>
#include <system_error>

namespace csoarc {

namespace fs = std::filesystem;

bool BinaryFile::Open(const std::string& path) {
    std::lock_guard<std::mutex> lk(lock_);
    const fs::path p = fs::u8path(path);
    std::error_code ec;
    const auto size = fs::file_size(p, ec);
    if (ec) return open_ = false;
    stream_.open(p, std::ios::in | std::ios::binary);
    if (!stream_.is_open()) return open_ = false;
    size_ = static_cast<uint64_t>(size);
    return open_ = true;
}

size_t BinaryFile::ReadAt(uint64_t offset, void* dst, size_t n) {
    std::lock_guard<std::mutex> lk(lock_);
    if (!open_ || n == 0 || offset >= size_) return 0;
    stream_.clear();
    stream_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!stream_) return 0;
    stream_.read(static_cast<char*>(dst), static_cast<std::streamsize>(n));
    return static_cast<size_t>(stream_.gcount());
}

std::string FileNameOf(const std::string& utf8Path) {
    return fs::u8path(utf8Path).filename().u8string();
}

}  // namespace csoarc
