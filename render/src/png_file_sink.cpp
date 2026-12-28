#include "tilefuse/png_file_sink.hpp"
#include <png.h>
#include <cerrno>
#include <csetjmp>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace tf {

PngFileSink::PngFileSink(std::string path) : path_(std::move(path)), partialPath_(path_ + ".partial") {}

PngFileSink::~PngFileSink() { abort(); }

void PngFileSink::releaseEncoder() noexcept {
    if (png_) png_destroy_write_struct(&png_, &info_);
    png_ = nullptr;
    info_ = nullptr;
    if (file_) std::fclose(file_);
    file_ = nullptr;
}

bool PngFileSink::begin(int width, int height) {
    if (open_) { error_ = "PngFileSink::begin called twice"; return false; }
    if (width <= 0 || height <= 0) { error_ = "PNG dimensions must be positive"; return false; }
    file_ = std::fopen(partialPath_.c_str(), "wb");
    if (!file_) {
        error_ = "Cannot create output file " + partialPath_ + ": " + std::strerror(errno);
        return false;
    }
    png_ = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    info_ = png_ ? png_create_info_struct(png_) : nullptr;
    if (!png_ || !info_) { error_ = "libpng initialisation failed"; releaseEncoder(); return false; }
    if (setjmp(png_jmpbuf(png_))) {
        error_ = "libpng error while writing PNG header";
        releaseEncoder();
        std::error_code ec; std::filesystem::remove(partialPath_, ec);
        return false;
    }
    png_init_io(png_, file_);
    png_set_IHDR(png_, info_, static_cast<png_uint_32>(width), static_cast<png_uint_32>(height), 8,
                 PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png_, info_);
    width_ = width;
    height_ = height;
    rowsWritten_ = 0;
    open_ = true;
    return true;
}

bool PngFileSink::writeRows(const std::uint8_t* rgba, int rowCount) {
    if (!open_) { error_ = "writeRows before begin"; return false; }
    if (rowCount <= 0 || rowsWritten_ + rowCount > height_) { error_ = "Row count exceeds the declared height"; return false; }
    if (!rgba) { error_ = "Null row buffer"; return false; }
    const std::size_t rowBytes = static_cast<std::size_t>(width_) * 4;
    if (setjmp(png_jmpbuf(png_))) {
        error_ = "libpng error while writing pixel rows (disk full or I/O error?)";
        open_ = false;
        releaseEncoder();
        std::error_code ec; std::filesystem::remove(partialPath_, ec);
        return false;
    }
    for (int r = 0; r < rowCount; ++r) {
        png_write_row(png_, const_cast<png_bytep>(rgba + static_cast<std::size_t>(r) * rowBytes));
    }
    rowsWritten_ += rowCount;
    return true;
}

bool PngFileSink::finish() {
    if (!open_) { error_ = "finish before begin"; return false; }
    if (rowsWritten_ != height_) { error_ = "Incomplete output: " + std::to_string(rowsWritten_) + " of " + std::to_string(height_) + " rows"; abort(); return false; }
    if (setjmp(png_jmpbuf(png_))) {
        error_ = "libpng error while finalising PNG";
        abort();
        return false;
    }
    png_write_end(png_, nullptr);
    png_destroy_write_struct(&png_, &info_);
    png_ = nullptr;
    info_ = nullptr;
    const bool closed = std::fclose(file_) == 0;
    file_ = nullptr;
    open_ = false;
    if (!closed) { error_ = "Failed to flush output file (disk full?)"; std::error_code ec; std::filesystem::remove(partialPath_, ec); return false; }
    std::error_code ec;
    std::filesystem::rename(partialPath_, path_, ec);  // atomic replace on POSIX; fails on Windows if path_ exists
    if (ec) { error_ = "Cannot move output into place: " + ec.message(); std::filesystem::remove(partialPath_, ec); return false; }
    return true;
}

void PngFileSink::abort() noexcept {
    const bool hadWork = open_ || file_ || png_;
    open_ = false;
    releaseEncoder();
    if (hadWork) {
        std::error_code ec;
        std::filesystem::remove(partialPath_, ec);
    }
}

} // namespace tf
