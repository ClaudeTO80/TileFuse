#include "tilefuse/memory_budget.hpp"
#include <limits>

namespace tf {
namespace {

constexpr std::uint64_t kBgraBytes = 4;          // BGRA8 pixel
constexpr std::uint64_t kFloatRgbaBytes = 16;    // CV_32FC4 pixel
constexpr std::uint64_t kMax = std::numeric_limits<std::uint64_t>::max();

// Saturating arithmetic: an overflowing estimate becomes "too large" instead of wrapping to a small value.
std::uint64_t satMul(std::uint64_t a, std::uint64_t b) {
    if (a != 0 && b > kMax / a) return kMax;
    return a * b;
}

std::uint64_t satAdd(std::uint64_t a, std::uint64_t b) {
    return (a > kMax - b) ? kMax : a + b;
}

} // namespace

std::uint64_t tileFixedBytes(std::uint64_t processingArea, std::uint64_t outputArea) {
    // Accumulator + warped layer (both float RGBA over the processing rectangle), then the
    // un-premultiply stage: channel planes and merged float copy plus the BGRA8 result.
    const std::uint64_t accumAndWarp = satMul(processingArea, 2 * kFloatRgbaBytes);
    const std::uint64_t unpremultiply = satMul(outputArea, 2 * kFloatRgbaBytes + kBgraBytes);
    return satAdd(accumAndWarp, unpremultiply);
}

std::uint64_t layerRegionBytes(std::uint64_t regionArea) {
    // BGRA8 clone (4) + float copy (16) + split planes (16) + merged float copy (16).
    return satMul(regionArea, kBgraBytes + 3 * kFloatRgbaBytes);
}

MemoryPlan planTiledMemory(const MemoryBudget& budget, int outW, int bandHeight,
                           std::uint64_t maxProcessingArea, std::uint64_t maxOutputArea,
                           std::uint64_t maxSourceBgraBytes) {
    MemoryPlan plan;
    plan.sinkBytes = budget.sinkReserveBytes;
    plan.decodeBytes = satMul(2, maxSourceBgraBytes);  // raw decode buffer plus BGRA copy (at most 2x BGRA)
    plan.tileBytes = budget.perTileBytes;

    const std::uint64_t tileNeed = tileFixedBytes(maxProcessingArea, maxOutputArea);
    if (tileNeed > budget.perTileBytes) {
        plan.diagnostic = "Tile working memory of " + std::to_string(tileNeed) +
                          " bytes exceeds the per-tile budget of " + std::to_string(budget.perTileBytes) +
                          " bytes; reduce the tile size or raise perTileBytes";
        return plan;
    }

    // Band and its RGBA copy are alive together during the row-band conversion.
    plan.bandBytes = satMul(satMul(2, static_cast<std::uint64_t>(outW > 0 ? outW : 0)),
                            satMul(static_cast<std::uint64_t>(bandHeight > 0 ? bandHeight : 0), kBgraBytes));

    const std::uint64_t fixed = satAdd(satAdd(plan.sinkBytes, plan.bandBytes),
                                       satAdd(plan.decodeBytes, plan.tileBytes));
    if (fixed > budget.totalBytes) {
        plan.diagnostic = "Memory budget of " + std::to_string(budget.totalBytes) +
                          " bytes is below the fixed needs of " + std::to_string(fixed) +
                          " bytes (encoder, output band, decoder and tile)";
        return plan;
    }

    const std::uint64_t cache = budget.totalBytes - fixed;
    if (cache < maxSourceBgraBytes) {
        plan.diagnostic = "Source cache of " + std::to_string(cache) +
                          " bytes cannot hold the largest decoded source of " +
                          std::to_string(maxSourceBgraBytes) + " bytes; raise the memory budget";
        return plan;
    }

    plan.sourceCacheBytes = cache;
    plan.feasible = true;
    plan.diagnostic = "Memory plan within budget";
    return plan;
}

} // namespace tf
