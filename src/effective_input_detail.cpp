#include "effective_input_detail.hpp"

namespace ckit::effective_input_detail {
namespace {
bool range(span s, size_t size, bool empty = false) noexcept {
  return s.begin <= s.end && s.end <= size && (empty || s.begin < s.end);
}
bool support(fact_reference const& value) noexcept {
  return value.version && !(value.owner && value.nested);
}
}
result preflight(effective_units_input const& input, limits const& budget,
                 uint32_t* scratch, size_t scratch_capacity) noexcept {
  if (!budget.effective_source_slots || !budget.effective_source_bytes ||
      !budget.effective_tokens_per_region) return result::invalid_argument;
  if (input.source_count > budget.effective_source_slots ||
      input.unit_count >= budget.regions) return result::exhausted;
  if ((input.source_count && !input.sources) || (input.unit_count && !input.units))
    return result::invalid_argument;
  size_t total_bytes{};
  for (size_t i = 0; i < input.source_count; ++i) {
    auto const& source = input.sources[i];
    if (!support(source.support) || (source.bytes.size && !source.bytes.data))
      return result::invalid_argument;
    if (source.bytes.size > budget.effective_source_bytes - total_bytes)
      return result::exhausted;
    total_bytes += source.bytes.size;
    for (size_t j = 0; j < i; ++j)
      if (input.sources[j].identity == source.identity &&
          input.sources[j].revision == source.revision) return result::invalid_argument;
  }
  for (size_t i = 0; i < input.unit_count; ++i) {
    auto const& unit = input.units[i];
    if (!support(unit.support) || unsigned(unit.kind) > unsigned(region_kind::source_chunk) ||
        (unit.token_count && !unit.tokens) ||
        (unit.generated_bytes.size && !unit.generated_bytes.data) ||
        !unit.grammarlet_count || !unit.grammarlets)
      return result::invalid_argument;
    if (unit.token_count > budget.effective_tokens_per_region ||
        unit.generated_bytes.size > budget.effective_spelling_bytes_per_region ||
        unit.grammarlet_count > unit.token_count + 1 ||
        unit.grammarlet_count > scratch_capacity) return result::exhausted;
    if (!unit.token_count && (unit.byte_extent || unit.generated_bytes.size))
      return result::invalid_argument;
    for (size_t j = 0; j < i; ++j)
      if (input.units[j].identity == unit.identity) return result::invalid_argument;
    for (size_t j = 0; j < unit.token_count; ++j) {
      auto const& token = unit.tokens[j];
      if (unsigned(token.kind) > unsigned(token_kind::newline) ||
          !range(token.use, unit.byte_extent) ||
          (j && unit.tokens[j - 1].use.end > token.use.begin)) return result::invalid_argument;
      size_t spelling_size{};
      if (token.source_index != __UINT32_MAX__) {
        if (token.source_index >= input.source_count || token.generated.begin || token.generated.end ||
            !range(token.spelling, input.sources[token.source_index].bytes.size))
          return result::invalid_argument;
        spelling_size = token.spelling.end - token.spelling.begin;
      } else {
        if (token.spelling.begin || token.spelling.end ||
            !range(token.generated, unit.generated_bytes.size)) return result::invalid_argument;
        spelling_size = token.generated.end - token.generated.begin;
      }
      if (token.use.end - token.use.begin != spelling_size) return result::invalid_argument;
    }
    auto const& root = unit.grammarlets[0];
    if (root.parent != __UINT32_MAX__ || root.kind != grammarlet_kind::region ||
        root.first_token || root.token_count != unit.token_count) return result::invalid_argument;
    scratch[0] = 0;
    for (size_t j = 1; j < unit.grammarlet_count; ++j) {
      auto const& node = unit.grammarlets[j];
      if (node.parent >= j || unsigned(node.kind) > unsigned(grammarlet_kind::braces))
        return result::invalid_argument;
      auto const& parent = unit.grammarlets[node.parent];
      if (!node.token_count || node.first_token < parent.first_token ||
          node.first_token > parent.first_token + parent.token_count ||
          node.token_count > parent.first_token + parent.token_count - node.first_token ||
          node.first_token < scratch[node.parent]) return result::invalid_argument;
      scratch[node.parent] = node.first_token + node.token_count;
      scratch[j] = node.first_token;
    }
  }
  return result::ok;
}
}
