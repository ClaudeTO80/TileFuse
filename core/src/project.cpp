#include "tilefuse/types.hpp"
// Reserved for versioned project validation and serialization.
namespace tf { static_assert(sizeof(LayoutType) == sizeof(std::uint8_t), "Stable enum storage expected"); }
