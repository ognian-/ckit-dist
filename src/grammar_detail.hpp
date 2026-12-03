#pragma once

#include <ckit/grammar.hpp>

namespace ckit::grammar::detail {
// Shared preflight leaves, compiled with the pure engine in ckit_core.
bool valid_token_kind(ckit::token_kind) noexcept;
bool valid_text(text_view) noexcept;
bool syntax_valid(syntax_description const&, terminal_bindings const&,bool group_bound) noexcept;
bool clauses_valid(clause const*, size_t count, size_t input_count) noexcept;
} // namespace ckit::grammar::detail
