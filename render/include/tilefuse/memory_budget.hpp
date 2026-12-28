#pragma once
#include <cstdint>
#include <string>

namespace tf {

/**
 * @brief Byte budget for every buffer the tiled renderer holds at the same time.
 *
 * The fixed parts (encoder, output band, decode transient, per-tile working set) are reserved
 * up front. The decoded-source cache receives whatever remains. Because the reservations are
 * worst-case bounds, the sum of all live allocations never exceeds totalBytes.
 */
struct MemoryBudget {
    /// Hard cap for the whole tiled render.
    std::uint64_t totalBytes{512ull * 1024 * 1024};
    /// Cap for the temporaries of one tile (float accumulators, warped layer, source region).
    std::uint64_t perTileBytes{128ull * 1024 * 1024};
    /// Allowance for the output encoder (libpng state, zlib window, row buffers).
    std::uint64_t sinkReserveBytes{16ull * 1024 * 1024};
};

/**
 * @brief Upper bounds, in bytes, of one render planned against a MemoryBudget.
 *
 * Invariant when feasible: sinkBytes + bandBytes + decodeBytes + tileBytes + sourceCacheBytes == totalBytes,
 * because the cache takes the remainder.
 */
struct MemoryPlan {
    bool feasible{false};
    std::string diagnostic;
    std::uint64_t sinkBytes{0};        ///< encoder reservation
    std::uint64_t bandBytes{0};        ///< two BGRA8 band buffers (band and its RGBA copy)
    std::uint64_t decodeBytes{0};      ///< transient of one decode (raw image and BGRA copy)
    std::uint64_t tileBytes{0};        ///< per-tile reservation
    std::uint64_t sourceCacheBytes{0}; ///< retained decoded sources
};

/// Worst-case float temporaries of one tile: accumulator and warped layer over the processing
/// rectangle, plus the un-premultiply stage over the output rectangle.
std::uint64_t tileFixedBytes(std::uint64_t processingArea, std::uint64_t outputArea);

/// Worst-case temporaries for one layer over its source region: BGRA8 clone, float copy and split planes.
std::uint64_t layerRegionBytes(std::uint64_t regionArea);

/**
 * @brief Plans a tiled render. Does not allocate.
 * @param budget          Budget supplied by the caller.
 * @param outW            Output width in pixels.
 * @param bandHeight      Height of one output row band (the tile height).
 * @param maxProcessingArea Largest processing rectangle of any tile, in pixels.
 * @param maxOutputArea   Largest output rectangle of any tile, in pixels.
 * @param maxSourceBgraBytes Largest decoded source, as BGRA8 bytes.
 */
MemoryPlan planTiledMemory(const MemoryBudget& budget, int outW, int bandHeight,
                           std::uint64_t maxProcessingArea, std::uint64_t maxOutputArea,
                           std::uint64_t maxSourceBgraBytes);

} // namespace tf
