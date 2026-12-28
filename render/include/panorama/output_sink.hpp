#pragma once
#include <cstdint>
#include <string>

namespace pf {

// Receives finished pixel rows in top-to-bottom order. Implementations must not
// require the whole image in memory. Pixels are 8-bit RGBA, width * 4 bytes per row.
class OutputSink {
public:
    virtual ~OutputSink() = default;
    // Prepares the destination for a width x height image. Returns false on failure (see lastError()).
    virtual bool begin(int width, int height) = 0;
    // Appends rowCount rows starting at the next unwritten row.
    virtual bool writeRows(const std::uint8_t* rgba, int rowCount) = 0;
    // Completes the output. The destination becomes visible only if this returns true.
    virtual bool finish() = 0;
    // Releases resources and removes any incomplete output. Safe to call after failure or in any state.
    virtual void abort() noexcept = 0;
    virtual std::string lastError() const = 0;
};

} // namespace pf
