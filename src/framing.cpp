#include "framing.hpp"
#include <ckit/grammar.hpp>

namespace ckit::framing_detail {
namespace {
namespace g = ckit::grammar;

constexpr g::atom punctuation{g::atom_kind::token_kind, {}, token_kind::punctuation,
                               0, g::no_capture, true};
constexpr g::atom lexical_atoms[]{
  {g::atom_kind::token_kind, {}, token_kind::newline},
  punctuation, {g::atom_kind::literal, {";", 1}},
  punctuation, {g::atom_kind::literal, {"#", 1}},
  punctuation, {g::atom_kind::literal, {"%:", 2}},
  punctuation, {g::atom_kind::literal, {"}", 1}},
  punctuation, {g::atom_kind::literal, {"%>", 2}},
  punctuation, {g::atom_kind::literal, {"(", 1}},
  punctuation, {g::atom_kind::literal, {")", 1}},
  punctuation, {g::atom_kind::literal, {"[", 1}},
  punctuation, {g::atom_kind::literal, {"<:", 2}},
  punctuation, {g::atom_kind::literal, {"]", 1}},
  punctuation, {g::atom_kind::literal, {":>", 2}},
  punctuation, {g::atom_kind::literal, {"{", 1}},
  punctuation, {g::atom_kind::literal, {"<%", 2}},
  {g::atom_kind::remainder}
};
constexpr g::production lexical_productions[]{
  {1, 0, lexical_atoms, 1},
  {2, 0, lexical_atoms + 1, 2}, {3, 0, lexical_atoms + 3, 2},
  {4, 0, lexical_atoms + 5, 2}, {5, 0, lexical_atoms + 7, 2},
  {6, 0, lexical_atoms + 9, 2}, {7, 0, lexical_atoms + 11, 2},
  {8, 0, lexical_atoms + 13, 2}, {9, 0, lexical_atoms + 15, 2},
  {10, 0, lexical_atoms + 17, 2}, {11, 0, lexical_atoms + 19, 2},
  {12, 0, lexical_atoms + 21, 2}, {13, 0, lexical_atoms + 23, 2},
  {14, 0, lexical_atoms + 25, 2}, {15, 0, lexical_atoms + 27, 1}
};
struct lexical_meaning {token_event event;char delimiter{};bool c_only{};};
constexpr lexical_meaning lexical_meanings[]{
  {token_event::newline}, {token_event::semicolon},
  {token_event::hash}, {token_event::hash, 0, true},
  {token_event::close_brace, '}'}, {token_event::close_brace, '}', true},
  {token_event::other, '('}, {token_event::other, ')'},
  {token_event::other, '['}, {token_event::other, '[', true},
  {token_event::other, ']'}, {token_event::other, ']', true},
  {token_event::other, '{'}, {token_event::other, '{', true}, {token_event::other}
};
constexpr size_t lexical_count=sizeof(lexical_productions)/sizeof(*lexical_productions);
static_assert(lexical_count==sizeof(lexical_meanings)/sizeof(*lexical_meanings));
static_assert(lexical_count<=g::max_alternatives&&
              sizeof(lexical_atoms)/sizeof(*lexical_atoms)<=g::max_atoms);
constexpr g::syntax_description lexical{lexical_productions, lexical_count, true};
g::token_view current_token(void const* user, size_t) noexcept {
  return *static_cast<g::token_view const*>(user);
}

constexpr uint64_t commands = 1, c_units = 2, started = 4, directive = 8,
  had_brace = 16, custom_frames = 32, crossed_line = 64, structural_error = 128,
  unfinished = 256, paren_ready = 512, square_ready = 1024, brace_ready = 2048,
  next_semicolon = 4096;
constexpr g::predicate flags(uint64_t mask, uint64_t value) noexcept {
  return {0, 0, mask, value};
}
constexpr g::predicate event(token_event value) noexcept {
  return {0, 1, ~uint64_t{0}, uint64_t(value)};
}
constexpr g::clause rule(g::predicate const* predicates, size_t count,
                         uint16_t action) noexcept {
  return {predicates, count, action};
}
// Meaning is independently authored over primitive lexical/mechanical inputs.
// These are not callbacks containing the former mode-specific ladders.
constexpr g::predicate flush_inputs[]{
  flags(started | directive | custom_frames | crossed_line,
        started | directive | custom_frames | crossed_line)
};
constexpr g::clause flush_rules[]{rule(flush_inputs, 1, 1), rule(nullptr, 0, 0)};
constexpr g::predicate start_newline[]{event(token_event::newline)};
constexpr g::predicate start_semicolon[]{flags(commands, commands), event(token_event::semicolon)};
constexpr g::predicate start_hash[]{flags(c_units, c_units), event(token_event::hash)};
constexpr g::clause start_rules[]{
  rule(start_newline, 1, uint16_t(start_action::skip)),
  rule(start_semicolon, 2, uint16_t(start_action::skip)),
  rule(start_hash, 2, uint16_t(start_action::directive)),
  rule(nullptr, 0, uint16_t(start_action::ordinary))
};
constexpr g::predicate kind_directive[]{flags(c_units | directive, c_units | directive)};
constexpr g::predicate kind_block[]{flags(c_units | directive | had_brace, c_units | had_brace)};
constexpr g::predicate kind_declaration[]{flags(c_units, c_units)};
constexpr g::clause kind_rules[]{
  rule(kind_directive, 1, uint16_t(region_kind::directive)),
  rule(kind_block, 1, uint16_t(region_kind::block)),
  rule(kind_declaration, 1, uint16_t(region_kind::declaration)),
  rule(nullptr, 0, uint16_t(region_kind::command))
};
constexpr g::predicate command_newline_error[]{
  flags(commands | structural_error, commands | structural_error), event(token_event::newline)};
constexpr g::predicate command_newline_ready[]{
  flags(commands | paren_ready | square_ready | brace_ready,
        commands | paren_ready | square_ready | brace_ready), event(token_event::newline)};
constexpr g::predicate command_semicolon_error[]{
  flags(commands | structural_error, commands | structural_error), event(token_event::semicolon)};
constexpr g::predicate command_semicolon_ready[]{
  flags(commands | paren_ready | square_ready | brace_ready,
        commands | paren_ready | square_ready | brace_ready), event(token_event::semicolon)};
constexpr g::predicate directive_newline[]{
  flags(commands | directive, directive), event(token_event::newline)};
constexpr g::predicate unit_semicolon_error[]{
  flags(commands | directive | brace_ready | structural_error, brace_ready | structural_error),
  event(token_event::semicolon)};
constexpr g::predicate unit_semicolon_ready[]{
  flags(commands | directive | paren_ready | square_ready | brace_ready,
        paren_ready | square_ready | brace_ready), event(token_event::semicolon)};
constexpr g::predicate unit_close_error[]{
  flags(commands | directive | had_brace | brace_ready | structural_error,
        had_brace | brace_ready | structural_error), event(token_event::close_brace)};
constexpr g::predicate unit_close_ready[]{
  flags(commands | directive | had_brace | paren_ready | square_ready | brace_ready | next_semicolon,
        had_brace | paren_ready | square_ready | brace_ready), event(token_event::close_brace)};
constexpr g::clause boundary_rules[]{
  rule(command_newline_error, 2, 1), rule(command_newline_ready, 2, 1),
  rule(command_semicolon_error, 2, 1), rule(command_semicolon_ready, 2, 1),
  rule(directive_newline, 2, 1), rule(unit_semicolon_error, 2, 1),
  rule(unit_semicolon_ready, 2, 1), rule(unit_close_error, 2, 1),
  rule(unit_close_ready, 2, 1), rule(nullptr, 0, 0)
};
constexpr g::predicate eof_command[]{flags(commands, commands)};
constexpr g::predicate eof_unit[]{flags(commands | directive, 0)};
constexpr g::predicate eof_lexical[]{flags(unfinished, unfinished)};
constexpr g::predicate eof_paren[]{flags(paren_ready, 0)};
constexpr g::predicate eof_square[]{flags(square_ready, 0)};
constexpr g::predicate eof_brace[]{flags(brace_ready, 0)};
constexpr g::clause eof_rules[]{
  rule(eof_command, 1, 1), rule(eof_unit, 1, 1), rule(eof_lexical, 1, 1),
  rule(eof_paren, 1, 1), rule(eof_square, 1, 1), rule(eof_brace, 1, 1), rule(nullptr, 0, 0)
};
constexpr g::predicate eof_physical[]{flags(directive | custom_frames, directive | custom_frames)};
constexpr g::clause eof_extent_rules[]{rule(eof_physical, 1, 1), rule(nullptr, 0, 0)};

ckit::fact_value observe(observations const& state) noexcept {
  ckit::fact_value value{};
  // Individual comparisons expose primitive state, not composed policy answers.
  value.words[0] = (state.mode == coarse_mode::commands ? commands : 0) |
    (state.mode == coarse_mode::c_units ? c_units : 0) |
    (state.started ? started : 0) | (state.directive ? directive : 0) |
    (state.had_brace ? had_brace : 0) | (state.custom_frames ? custom_frames : 0) |
    (state.physical_line_crossed ? crossed_line : 0) |
    (state.structural_error ? structural_error : 0) | (state.unfinished ? unfinished : 0) |
    (state.parentheses <= 0 ? paren_ready : 0) |
    (state.brackets <= 0 ? square_ready : 0) | (state.braces <= 0 ? brace_ready : 0) |
    (state.next_significant_is_semicolon ? next_semicolon : 0);
  value.words[1] = uint64_t(state.event);
  return value;
}
bool choose(g::clause const* rules, size_t count, observations const& state,
             uint16_t& action) noexcept {
  const auto value = observe(state);
  const g::input_view input{&value, true, true};
  size_t selected{};
  if (g::select_clause(rules, count, &input, 1, selected) != g::status::matched) return false;
  action = rules[selected].native_action; return true;
}
} // namespace

bool classify_token(token_kind kind, text_view text, token_observation& out,coarse_mode mode) noexcept {
  const g::token_view token{kind, text};
  const g::token_stream input{&token, 1, current_token};
  g::syntax_matches matches{};
  if (g::match(lexical, input, 0, 1, matches) != g::status::matched || !matches.count ||
      matches.matches[0].consumed != 1 || !matches.matches[0].id ||
      matches.matches[0].id > lexical_count) return false;
  // The shared matcher returns ALL matches; lexical priority is authored above.
  const auto selected=lexical_meanings[matches.matches[0].id-1];
  out=selected.c_only&&mode!=coarse_mode::c_units?token_observation{}:
    token_observation{selected.event,selected.delimiter};return true;
}
bool classify_token(token_kind kind, text_view text, token_event& out) noexcept {
  token_observation observed{};
  if(!classify_token(kind,text,observed))return false;
  out=observed.event;return true;
}
bool flush_before(observations const& state, bool& out) noexcept {
  uint16_t action{}; if (!choose(flush_rules, 2, state, action) || action > 1) return false;
  out = action != 0; return true;
}
bool start(observations const& state, start_action& out) noexcept {
  uint16_t action{}; if (!choose(start_rules, 4, state, action) || action > uint16_t(start_action::directive)) return false;
  out = start_action(action); return true;
}
bool classify_region(observations const& state, region_kind& out) noexcept {
  uint16_t action{}; if (!choose(kind_rules, 4, state, action) || action > uint16_t(region_kind::block)) return false;
  out = region_kind(action); return true;
}
bool boundary_after(observations const& state, bool& out) noexcept {
  uint16_t action{}; if (!choose(boundary_rules, 10, state, action) || action > 1) return false;
  out = action != 0; return true;
}
bool finish_eof(observations const& state, eof_decision& out) noexcept {
  uint16_t incomplete{}, physical{};
  if (!choose(eof_rules, 7, state, incomplete) || !choose(eof_extent_rules, 2, state, physical) ||
      incomplete > 1 || physical > 1) return false;
  out = {incomplete != 0, physical != 0}; return true;
}
} // namespace ckit::framing_detail
