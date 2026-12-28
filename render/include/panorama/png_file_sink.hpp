#pragma once
#include "panorama/output_sink.hpp"
#include <cstdio>
#include <string>

struct png_struct_def;
struct png_info_def;

namespace pf {

// Writes an 8-bit RGBA PNG one row at a time through libpng.
// Data goes to "<path>.partial" and is renamed to <path> only in finish(),
// so an interrupted export never leaves a truncated file under the final name.
class PngFileSink final : public OutputSink {
public:
    explicit PngFileSink(std::string path);
    ~PngFileSink() override;
    PngFileSink(const PngFileSink&) = delete;
    PngFileSink& operator=(const PngFileSink&) = delete;

    bool begin(int width, int height) override;
    bool writeRows(const std::uint8_t* rgba, int rowCount) override;
    bool finish() override;
    void abort() noexcept override;
    std::string lastError() const override { return error_; }

private:
    void releaseEncoder() noexcept;

    std::string path_;
    std::string partialPath_;
    std::FILE* file_{nullptr};
    png_struct_def* png_{nullptr};
    png_info_def* info_{nullptr};
    int width_{0};
    int height_{0};
    int rowsWritten_{0};
    bool open_{false};
    std::string error_;
};

} // namespace pf
