#pragma once

#include <ckit/core.hpp>

namespace ckit::framing_detail {
enum class token_event : uint8_t { newline = 1, semicolon, hash, close_brace, other };
struct token_observation {
  token_event event{token_event::other};
  // Exact whole-token delimiter meaning; zero denotes a non-delimiter.
  char delimiter{};
};
// Primitive lexer/walker observations, not preselected language-policy results.
struct observations {
  coarse_mode mode{coarse_mode::commands};
  token_event event{token_event::other};
  bool started{}, directive{}, had_brace{}, custom_frames{};
  bool physical_line_crossed{}, structural_error{}, unfinished{};
  int parentheses{}, brackets{}, braces{};
  // Within the current carve range, ignoring newline tokens only. Comments
  // are already absent from the token stream; quoted punctuation is distinct.
  bool next_significant_is_semicolon{};
};
enum class start_action : uint8_t { skip, ordinary, directive };
struct eof_decision { bool incomplete{}, physical_end{}; };

// Borrow one current token. Tables and execution stay in framing.cpp; all
// outputs remain unchanged on false. Negative delimiter counts are meaningful.
// C-only alternate spellings have no framing meaning in command mode. The
// event-only compatibility view uses C-unit event meanings, without delimiters.
bool classify_token(token_kind, text_view, token_event&) noexcept;
bool classify_token(token_kind, text_view, token_observation&,
                    coarse_mode = coarse_mode::c_units) noexcept;
bool flush_before(observations const&, bool&) noexcept;
bool start(observations const&, start_action&) noexcept;
bool classify_region(observations const&, region_kind&) noexcept;
bool boundary_after(observations const&, bool&) noexcept;
bool finish_eof(observations const&, eof_decision&) noexcept;
} // namespace ckit::framing_detail
