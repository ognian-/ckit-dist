#pragma once
#include <ckit/core.hpp>

namespace ckit::effective_input_detail {
// Pure bounded geometry. The caller validates captured graph support before
// touching these producer-owned borrows. No allocation or language policy.
result preflight(effective_units_input const&, limits const&,
                 uint32_t* scratch, size_t scratch_capacity) noexcept;
}
