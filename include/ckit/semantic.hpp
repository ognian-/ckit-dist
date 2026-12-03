#pragma once

#include <ckit/grammar.hpp>

namespace ckit::semantic {

using node_id = size_t;
inline constexpr node_id no_node = ~node_id{0};
inline constexpr uint8_t no_slot = 255;
inline constexpr size_t max_children = 3, max_depth = 256,
                        max_steps = 1048576;

enum class result_kind : uint8_t { literal, copy, truth, native, reject, native_literal, native_sequence };
enum class sequence_phase : uint8_t { begin, element, end };
struct result_recipe {
  result_kind kind{result_kind::literal};
  uint8_t slot{no_slot};
  uint16_t action{grammar::no_native};
  // literal uses value directly; native_literal uses it only after its native
  // callback matches, discarding the callback's scalar output. native_sequence
  // uses it as the initial accumulator for the authored fold action.
  uint64_t value{};
  // Only reject uses this field; no_match is an authored rejection, invalid
  // is a malformed/unsupported primitive observation. Neither calls a leaf.
  grammar::status rejection{grammar::status::no_match};
};
struct continuation {
  uint8_t child_mask{};
  result_recipe result{};
};
struct node_recipe {
  uint8_t prefix_mask{};
  // ONE input fact: words0..2 contain the completed prefix slot values.
  // Predicates may mention only slots present in prefix_mask.
  // clause.native_action indexes tails; copy/emit/narrow are forbidden.
  grammar::clause const* routes{};
  size_t route_count{};
  continuation const* tails{};
  size_t tail_count{};
};
struct description {
  // ONE input fact supplied by read(). clause.native_action indexes recipes.
  // Clause tables, recipe/tail counts retain the existing16-alternative bound;
  // consumer enum coverage is not limited to16 (authored role bindings may
  // supply the observed primitive role instead of a raw language enum).
  grammar::clause const* routes{};
  size_t route_count{};
  node_recipe const* recipes{};
  size_t recipe_count{};
};
struct node_view {
  fact_value facts{};
  node_id children[max_children]{no_node,no_node,no_node};
  size_t sequence_count{};
};
struct bindings {
  // Pure current-invocation observations. Leaves expose checked data or one
  // compiled primitive; no callback may recurse or choose/traverse children.
  grammar::status (*read)(void*,node_id,node_view&) noexcept{};
  // Optional requested-edge check, e.g. a consumer's child<parent invariant.
  // Unrequested edges are never checked or dereferenced by this engine.
  grammar::status (*edge)(void*,node_id,uint8_t,node_id) noexcept{};
  grammar::status (*reduce)(void*,uint16_t,node_id,uint64_t const* values,
                            uint8_t visited_mask,uint64_t&) noexcept{};
  void* user{};
  size_t action_count{};
  // Requested sequence observations are ordinal data lookups, not traversal.
  // The engine checks every returned ID and applies edge(...,no_slot,child).
  grammar::status (*sequence_child)(void*,node_id,size_t ordinal,node_id& child) noexcept{};
  grammar::status (*sequence_fold)(void*,uint16_t action,sequence_phase,
      node_id parent,size_t ordinal,uint64_t child_value,uint64_t& accumulator) noexcept{};
  size_t sequence_action_count{};
};
struct workspace {
  // Both arrays have at least count entries and cannot overlap each other,
  // output or budget; output cannot alias budget either. Only the
  // first node_count entries are used. No cache survives an execute() call.
  uint64_t* values{};
  uint8_t* states{};
  size_t count{};
};
struct budget {
  size_t maximum_steps{65536}, maximum_depth{max_depth};
  size_t steps{}, depth{};
};
struct outcome {
  grammar::status status{grammar::status::invalid};
  node_id node{no_node}; // Actual rejected/blocked/faulted node; none at preflight.
};

// Preflight EVERY selector, recipe, tail/result, binding and scratch extent
// before callbacks or scratch mutation. Children run in ascending slot order:
// prefix first, authored continuation selection, then its disjoint child mask.
// copy/truth require a visited slot. Missing selector routes are invalid;
// explicit reject preserves its authored no_match/invalid status. read/edge/
// reduce may return matched, blocked, invalid or native_error; all other callback
// statuses are invalid. A native error can retain consumer-owned fault details.
// native_literal has the same callback, status and result-step contract as
// native, but a match returns the authored literal instead of the native value.
// native_sequence requires zero prefix/tail fixed-child masks, no_slot, the
// default rejection and a valid sequence action/callback pair. Its result step
// charges begin(ordinal0,value0), then each requested ordinal charges one edge/
// observation, visits that child through the same memo/depth/work domain, and
// charges an element fold with the completed value. End(ordinal=count,value0)
// costs one step. Begin/end run for empty sequences. Repeated children are legal;
// sequence count is not bounded by node_count, but every requested ID is. No
// sequence-sized scratch is used. Ordinary results ignore sequence_count.
// Sequence callbacks share the ordinary callback-status contract and cannot
// choose or traverse children. Observation/edge/fold errors identify the parent;
// a failed child retains its own outcome. Only a matched fold result is memoized.
//
// Dense opaque IDs are bounded by node_count; the engine has no language/AST
// knowledge. Fresh memo/active state deduplicates DAG nodes and detects cycles
// only through requested edges. sizeof-like boundaries can remain opaque.
// Large observation scratch retires before recursion. Native call depth and
// budget.depth are bounded; active depth is restored on every return.
//
// Charge one step per node entry (including memo hits), selector, requested
// edge, continuation selector and result. Work persists on failure/across calls;
// no child or second pass renews it. maximum_steps<=max_steps, depth1..max_depth,
// and entry depth0 are required. A zero work allowance exhausts before callbacks.
// Output changes ONLY on matched; scratch and native private effects are not
// rolled back. Full validation/shape passes precede any demanded value pass in
// consumers whose diagnostic policy requires that ordering.
outcome execute(description const&,bindings const&,size_t node_count,node_id root,
                workspace,budget&,uint64_t& output) noexcept;

} // namespace ckit::semantic
