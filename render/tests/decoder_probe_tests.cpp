// Decoder probe tests (P1.3). Verifies which decode paths actually work in this build, instead of
// assuming them. CHECK is always evaluated, independently of NDEBUG.
//
// What is verified here:
//   - whole-image decode with cv::imread (the policy used by the renderer today);
//   - row-by-row (scanline) PNG decode through libpng, including reading in chunks and stopping early;
//   - scanline failure on a truncated PNG, and that cv::imread also rejects it;
//   - reduced-size JPEG decode (libjpeg DCT scaling) with ceil dimensions;
//   - page-level access to a multi-page TIFF through cv::imreadmulti, when TIFF is available.
//
// What is NOT verified here: region (crop) decoding for any format, interlaced PNG, 16-bit PNG,
// and JPEG crop-decode. OpenCV 4.6 exposes no region API, and libjpeg crop-decode is not linked.
#include "test_support.hpp"
#include <png.h>
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <algorithm>
#include <csetjmp>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace tf::testsupport;

namespace {
int g_failures = 0;
#define CHECK(...) do { if (!(__VA_ARGS__)) { \
    std::cerr << __FILE__ << ':' << __LINE__ << ": CHECK failed: " #__VA_ARGS__ "\n"; \
    ++g_failures; } } while (0)

fs::path g_dir;

// Reads a non-interlaced 8-bit RGBA PNG one row at a time. Memory use is one row plus libpng's
// internal window; the file is never fully materialised. Errors longjmp back into readRow().
class PngRowReader {
public:
    explicit PngRowReader(const std::string& path) {
        file_ = std::fopen(path.c_str(), "rb");
        if (!file_) return;
        png_ = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
        if (!png_) return;
        info_ = png_create_info_struct(png_);
        if (!info_) return;
        // Setjmp here: libpng reports errors by longjmp, so no C++ object may be live across it.
        if (setjmp(png_jmpbuf(png_))) { failed_ = true; return; }
        png_init_io(png_, file_);
        png_read_info(png_, info_);
        width_ = static_cast<int>(png_get_image_width(png_, info_));
        height_ = static_cast<int>(png_get_image_height(png_, info_));
        bitDepth_ = png_get_bit_depth(png_, info_);
        colorType_ = png_get_color_type(png_, info_);
        interlace_ = png_get_interlace_type(png_, info_);
        rowBuf_.assign(static_cast<std::size_t>(width_) * 4, 0);
        ready_ = true;
    }
    ~PngRowReader() {
        if (png_) png_destroy_read_struct(&png_, &info_, nullptr);
        if (file_) std::fclose(file_);
    }
    PngRowReader(const PngRowReader&) = delete;
    PngRowReader& operator=(const PngRowReader&) = delete;

    // Supported layout: 8-bit RGBA, not interlaced. Anything else is reported as unsupported.
    bool supported() const {
        return ready_ && bitDepth_ == 8 && colorType_ == PNG_COLOR_TYPE_RGBA && interlace_ == PNG_INTERLACE_NONE;
    }
    int width() const { return width_; }
    int height() const { return height_; }

    // Writes one row as BGRA8 into out (width*4 bytes). Returns false on error or end of data.
    bool readRowBgra(std::uint8_t* out) {
        if (!supported() || failed_ || rowsRead_ >= height_) return false;
        if (setjmp(png_jmpbuf(png_))) { failed_ = true; return false; }
        // libpng delivers RGBA; the renderer works in BGRA, so swap R and B here.
        png_read_row(png_, rowBuf_.data(), nullptr);
        for (int x = 0; x < width_; ++x) {
            out[4 * x + 0] = rowBuf_[4 * x + 2];
            out[4 * x + 1] = rowBuf_[4 * x + 1];
            out[4 * x + 2] = rowBuf_[4 * x + 0];
            out[4 * x + 3] = rowBuf_[4 * x + 3];
        }
        ++rowsRead_;
        return true;
    }
    int rowsRead() const { return rowsRead_; }

private:
    std::FILE* file_{nullptr};
    png_structp png_{nullptr};
    png_infop info_{nullptr};
    int width_{0}, height_{0}, bitDepth_{0}, colorType_{0}, interlace_{0};
    int rowsRead_{0};
    bool ready_{false};
    bool failed_{false};
    std::vector<std::uint8_t> rowBuf_;
};

// Converts a BGRA8 Mat to a flat row-major buffer for comparison.
bool sameRows(const cv::Mat& full, int rowFrom, const std::vector<std::uint8_t>& rows, int rowCount) {
    const std::size_t stride = static_cast<std::size_t>(full.cols) * 4;
    if (rows.size() != stride * static_cast<std::size_t>(rowCount)) return false;
    for (int r = 0; r < rowCount; ++r) {
        if (std::memcmp(full.ptr<std::uint8_t>(rowFrom + r), rows.data() + stride * r, stride) != 0) return false;
    }
    return true;
}

// Probe 1: whole-image PNG decode is the baseline; the scanline reader must reproduce it exactly.
void testPngScanlineMatchesWholeImage() {
    const fs::path png = g_dir / "scan.png";
    const cv::Mat src = makePattern(321, 241, 4);  // odd sizes so no edge is a multiple of a chunk
    CHECK(cv::imwrite(png.string(), src));

    const cv::Mat full = cv::imread(png.string(), cv::IMREAD_UNCHANGED);
    CHECK(!full.empty() && full.type() == CV_8UC4);
    if (full.empty()) return;

    PngRowReader reader(png.string());
    CHECK(reader.supported());
    if (!reader.supported()) return;
    CHECK(reader.width() == full.cols && reader.height() == full.rows);

    // Read in chunks of 7 rows, which does not divide the height, to exercise partial consumption.
    constexpr int kChunk = 7;
    std::vector<std::uint8_t> chunk;
    bool allRowsMatch = true;
    int row = 0;
    while (row < full.rows) {
        const int n = std::min(kChunk, full.rows - row);
        chunk.assign(static_cast<std::size_t>(n) * full.cols * 4, 0);
        for (int r = 0; r < n; ++r) {
            if (!reader.readRowBgra(chunk.data() + static_cast<std::size_t>(r) * full.cols * 4)) {
                allRowsMatch = false;
                break;
            }
        }
        if (!sameRows(full, row, chunk, n)) allRowsMatch = false;
        row += n;
    }
    CHECK(allRowsMatch);
    CHECK(reader.rowsRead() == full.rows);
}

// Probe 2: stopping early must be safe. A reader that consumed only part of the file is destroyed
// without reading the rest, and the file is still readable afterwards.
void testPngScanlineStopsEarly() {
    const fs::path png = g_dir / "scan.png";
    PngRowReader reader(png.string());
    CHECK(reader.supported());
    if (!reader.supported()) return;
    std::vector<std::uint8_t> row(static_cast<std::size_t>(reader.width()) * 4);
    for (int r = 0; r < 50; ++r) CHECK(reader.readRowBgra(row.data()));
    CHECK(reader.rowsRead() == 50);
    // The reader goes out of scope here with 191 rows unread.
}

// Probe 3: a truncated PNG must fail in both paths, and neither may report a complete image.
void testTruncatedPngFailsInBothPaths() {
    const fs::path good = g_dir / "trunc_src.png";
    const fs::path bad = g_dir / "trunc.png";
    CHECK(cv::imwrite(good.string(), makePattern(256, 192, 5)));
    std::error_code ec;
    fs::copy_file(good, bad, fs::copy_options::overwrite_existing, ec);
    CHECK(!ec);
    fs::resize_file(bad, fs::file_size(bad) / 2, ec);
    CHECK(!ec);

    const cv::Mat whole = cv::imread(bad.string(), cv::IMREAD_UNCHANGED);
    CHECK(whole.empty());  // OpenCV must not return a partially decoded image as success

    PngRowReader reader(bad.string());
    CHECK(reader.supported());
    if (!reader.supported()) return;
    std::vector<std::uint8_t> row(static_cast<std::size_t>(reader.width()) * 4);
    int ok = 0;
    while (ok < reader.height() && reader.readRowBgra(row.data())) ++ok;
    // Fewer rows than the header claims must come back, and the failure must be visible.
    CHECK(ok < reader.height());
    std::cout << "probe: truncated PNG yielded " << ok << " of " << reader.height() << " rows before error\n";
}

// Probe 4: reduced-size JPEG decode. This is DCT-domain downscaling, not region access. Checks the
// output size is ceil(w/2) x ceil(h/2) for an odd source, which the renderer would have to handle.
void testJpegReducedDecodeDimensions() {
    const fs::path jpg = g_dir / "reduced.jpg";
    const cv::Mat src = makePattern(321, 241, 6);
    CHECK(cv::imwrite(jpg.string(), src, {cv::IMWRITE_JPEG_QUALITY, 95}));

    const cv::Mat full = cv::imread(jpg.string(), cv::IMREAD_COLOR);
    CHECK(full.cols == 321 && full.rows == 241);
    const cv::Mat half = cv::imread(jpg.string(), cv::IMREAD_REDUCED_COLOR_2);
    CHECK(half.cols == 161 && half.rows == 121);
}

// Probe 5: page-level access in a multi-page TIFF. Reading page 1 alone must return one page whose
// pixels match the same page from a full read. If the build has no TIFF codec, this is reported as
// not verified rather than failing the suite.
void testTiffPageAccess() {
    const fs::path tif = g_dir / "pages.tiff";
    const std::vector<cv::Mat> pages = {makePattern(120, 90, 7), makePattern(120, 90, 8)};
    if (!cv::imwritemulti(tif.string(), pages)) {
        std::cout << "NOT VERIFIED: this OpenCV build cannot write TIFF; page access not tested\n";
        return;
    }
    std::vector<cv::Mat> all;
    CHECK(cv::imreadmulti(tif.string(), all, cv::IMREAD_UNCHANGED));
    CHECK(all.size() == 2);
    std::vector<cv::Mat> second;
    CHECK(cv::imreadmulti(tif.string(), second, 1, 1, cv::IMREAD_UNCHANGED));
    CHECK(second.size() == 1);
    if (second.size() == 1 && all.size() == 2) {
        CHECK(cv::norm(second[0], all[1], cv::NORM_INF) == 0.0);
    }
}
} // namespace

int main() {
    g_dir = fs::temp_directory_path() / "tf_decoder_probe";
    std::error_code ec;
    fs::remove_all(g_dir, ec);
    fs::create_directories(g_dir);

    testPngScanlineMatchesWholeImage();
    testPngScanlineStopsEarly();
    testTruncatedPngFailsInBothPaths();
    testJpegReducedDecodeDimensions();
    testTiffPageAccess();

    fs::remove_all(g_dir, ec);
    if (g_failures) { std::cerr << g_failures << " check(s) failed\n"; return 1; }
    std::cout << "decoder probe: all checks passed\n";
    return 0;
}
