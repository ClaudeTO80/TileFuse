#pragma once
#include "panorama/types.hpp"
#include <string>
#include <string_view>

namespace pf {

struct ProjectIoResult {
    bool success{false};
    PanoramaProject project{};
    std::string diagnostic;
};

// Stable, versioned JSON representation. No third-party JSON dependency.
std::string serializeProject(const PanoramaProject& project);
ProjectIoResult deserializeProject(std::string_view json);

} // namespace pf
