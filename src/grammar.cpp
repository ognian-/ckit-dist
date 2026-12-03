#include "grammar_detail.hpp"

namespace ckit::grammar {
namespace {

using detail::valid_token_kind;
using detail::valid_text;
using detail::syntax_valid;
using detail::clauses_valid;

bool target_valid(semantic_target const& target, context const& context) noexcept {
  auto const owner = context.subject().handle;
  auto const& graph = context.owner();
  switch (target.kind) {
    case target_kind::none: return true;
    case target_kind::subject: return bool(owner) && graph.contains(owner);
    case target_kind::raw:
      return target.raw_index < graph.grammarlet_count(owner);
    case target_kind::effective:
      return target.effective && target.effective.projection.owner == owner &&
        graph.contains(target.effective.projection) &&
        graph.effective_grammarlet(target.effective.projection,
                                  target.effective.index).handle == target.effective;
  }
  return false;
}


bool semantic_valid(semantic_description const& description,
                    semantic_bindings const& bindings,
                    context const& context) noexcept {
  if (description.input_count > max_inputs ||
      description.input_count != bindings.count ||
      (description.input_count && (!description.requirements || !bindings.inputs)) ||
      unsigned(description.output_domain) > unsigned(fact_domain::semantic) ||
      !target_valid(bindings.target, context)) return false;
  for (size_t i = 0; i < description.input_count; ++i) {
    auto const& binding = bindings.inputs[i];
    if (binding.owner && binding.nested) return false;
    if (!binding.enabled &&
        (!description.requirements[i].optional_owner || binding.owner || binding.nested)) return false;
    // Binding geometry needs a live provider, not current fact authority.
    // inspect() preserves the lifetime of quarantined nested work; require()
    // below must capture its declared wait before refusing unavailable input.
    if (binding.enabled && binding.nested &&
        context.owner().inspect(binding.nested).handle != binding.nested)
      return false;
    if (binding.enabled && binding.owner && !context.owner().contains(binding.owner))
      return false;
  }
  if (!clauses_valid(description.clauses, description.count, description.input_count))
    return false;
  for (size_t i = 0; i < description.count; ++i) {
    auto const& clause = description.clauses[i];
    if ((clause.native_action != no_native &&
         (!bindings.action || clause.native_action >= bindings.native_action_count)) ||
        (clause.narrow && (bindings.target.kind == target_kind::none ||
                          context.nested_subject().handle))) return false;
  }
  return true;
}

bool binary_valid(binary_syntax_description const& syntax,
                  binary_semantic_description const& semantics,
                  binary_callbacks const& callbacks,bool group_bound) noexcept {
  if (!syntax.count)
    return !syntax.operators && !semantics.bindings && !semantics.count && callbacks.operand;
  if (!syntax.operators || !syntax.count || syntax.count > max_binary_operators ||
      !semantics.bindings || semantics.count != syntax.count ||
      !callbacks.operand || !callbacks.reduce) return false;
  size_t atoms{};
  for (size_t i = 0; i < syntax.count; ++i) {
    auto const& op = syntax.operators[i];
    if (!op.precedence || unsigned(op.association) > unsigned(associativity::right) ||
        op.count > max_atoms - atoms) return false;
    atoms += op.count;
    production const production{op.id, 0, op.atoms, op.count};
    if (!syntax_valid({&production, 1, false}, callbacks.terminals,group_bound)) return false;
    bool consumes{};
    for (size_t j = 0; j < op.count; ++j) {
      auto const& atom = op.atoms[j];
      if (atom.kind == atom_kind::remainder || atom.kind == atom_kind::family ||
          atom.kind == atom_kind::closed_group ||
          atom.capture != no_capture) return false;
      consumes |= !atom.lookahead;
    }
    if (!consumes) return false;
    for (size_t j = 0; j < i; ++j)
      if (syntax.operators[j].id == op.id) return false;
    size_t bindings{};
    for (size_t j = 0; j < semantics.count; ++j)
      if (semantics.bindings[j].operator_id == op.id) ++bindings;
    if (bindings != 1) return false;
  }
  for (size_t i = 0; i < semantics.count; ++i)
    if (semantics.bindings[i].native_action == no_native ||
        semantics.bindings[i].native_action >= callbacks.native_action_count) return false;
  return true;
}

struct binary_state {
  binary_syntax_description const& syntax;
  binary_semantic_description const& semantics;
  binary_callbacks const& callbacks;
  token_stream stream;
  binary_budget& budget;
  size_t end;

  bool charge() noexcept {
    if (budget.steps == budget.maximum_steps) return false;
    ++budget.steps;
    return true;
  }
  // No capture array is needed for an operator: only its token range survives
  // the lexical probe. Keep the large alternative-match result off recursion.
  status probe(size_t first, size_t& selected, size_t& finish) noexcept {
    if (callbacks.lexical_guard &&
        !callbacks.lexical_guard(callbacks.user, stream, first, end))
      return status::native_error;
    bool found{}, incomplete{};
    for (size_t i = 0; i < syntax.count; ++i) {
      auto const& op = syntax.operators[i];
      size_t cursor = first;
      bool accepted = true;
      for (size_t j = 0; j < op.count; ++j) {
        if (!charge()) return status::exhausted;
        if (cursor == end) { incomplete = true; accepted = false; break; }
        auto const& atom = op.atoms[j];
        auto const token = stream.at(stream.user, cursor);
        if (!valid_token_kind(token.kind) || !valid_text(token.text)) return status::invalid;
        bool recognized{};
        switch (atom.kind) {
          case atom_kind::literal: recognized = equal(token.text, atom.literal); break;
          case atom_kind::token_kind: recognized = token.kind == atom.token; break;
          case atom_kind::native_terminal:
            recognized = callbacks.terminals.test(callbacks.terminals.user,
                                                  atom.terminal, stream, cursor);
            break;
          case atom_kind::remainder: case atom_kind::family: case atom_kind::closed_group:
            return status::invalid; // preflight excludes them
        }
        if (!recognized) { accepted = false; break; }
        if (!atom.lookahead) ++cursor;
      }
      if (accepted && (!found || cursor > finish)) {
        selected = i;
        finish = cursor;
        found = true;
      }
    }
    return found ? status::matched : incomplete ? status::need_input : status::no_match;
  }
};

struct binary_frame {
  binary_budget& budget;
  ~binary_frame() { --budget.depth; }
};

bool valid_status(status value) noexcept {
  return unsigned(value) <= unsigned(status::native_error);
}

status binary_expression(binary_state& state, size_t& cursor, uint32_t minimum,
                         uint64_t& output) noexcept {
  if (state.budget.depth == state.budget.maximum_depth || !state.charge())
    return status::exhausted;
  ++state.budget.depth;
  binary_frame frame{state.budget};
  if (!state.charge()) return status::exhausted;
  const size_t first = cursor;
  uint64_t value{};
  auto result = state.callbacks.operand(state.callbacks.user, state.stream, cursor,
                                         state.end, value);
  if (!valid_status(result) || cursor < first || cursor > state.end ||
      (result == status::matched && cursor == first)) return status::invalid;
  if (result != status::matched) return result;
  while (cursor < state.end) {
    size_t selected{}, finish{};
    result = state.probe(cursor, selected, finish);
    if (result == status::no_match) break;
    if (result != status::matched) return result;
    auto const& op = state.syntax.operators[selected];
    // Lexical selection is complete BEFORE the binding-power decision.
    if (op.precedence < minimum) break;
    token_range const operation{cursor, finish, true};
    cursor = finish;
    uint64_t right{};
    const uint32_t next = uint32_t(op.precedence) +
      (op.association == associativity::left ? 1 : 0);
    result = binary_expression(state, cursor, next, right);
    if (result != status::matched) return result;
    uint16_t action = no_native;
    for (size_t i = 0; i < state.semantics.count; ++i)
      if (state.semantics.bindings[i].operator_id == op.id)
        action = state.semantics.bindings[i].native_action;
    if (!state.charge()) return status::exhausted;
    uint64_t reduced{};
    result = state.callbacks.reduce(state.callbacks.user, action, op.id, operation,
                                     value, right, reduced);
    if (!valid_status(result)) return status::invalid;
    if (result != status::matched) return result;
    value = reduced;
  }
  output = value;
  return status::matched;
}

} // namespace



status apply(semantic_description const& description,
             semantic_bindings const& bindings, context& context,
             delta& output) noexcept {
  if (!semantic_valid(description, bindings, context)) return status::invalid;
  fact_value values[max_inputs]{};
  input_view inputs[max_inputs]{};
  for (size_t i = 0; i < description.input_count; ++i) {
    auto const& binding = bindings.inputs[i];
    const bool present = binding.enabled && (binding.nested ?
      context.require(binding.nested, description.requirements[i].key, values[i]) :
      context.require(binding.owner, description.requirements[i].key, values[i]));
    inputs[i] = {&values[i], binding.enabled, present};
  }
  size_t selected{};
  const auto selection = select_clause(description.clauses, description.count,
                                       inputs, description.input_count, selected);
  if (selection == status::blocked) { output.block(); return status::blocked; }
  if (selection != status::matched) return selection;
  auto const& clause = description.clauses[selected];
  fact_value value = clause.copy_input == no_input ? clause.literal : values[clause.copy_input];
  if (clause.native_action != no_native) {
    diagnostic diagnostic{};
    auto const result = bindings.action(context, bindings.user, clause.native_action,
                                        values, description.input_count, value, diagnostic);
    if (result == native_result::blocked) { output.block(); return status::blocked; }
    if (result == native_result::error) {
      diagnostic.message[sizeof(diagnostic.message) - 1] = 0;
      output.fail(diagnostic.message[0] ? diagnostic.message : "grammar native action failed",
                  diagnostic.source, diagnostic.origin);
      return status::native_error;
    }
    if (result != native_result::ready) return status::invalid;
  }
  // Reads above belong to the original callback context. Copy AFTER the leaf
  // so its dynamic dependencies are retained, then stage all helper actions.
  // A late action-capacity failure cannot leak a partial emit or narrowing.
  delta staged = output;
  if (clause.emit && !staged.emit(description.output_key, value, description.output_domain))
    return status::exhausted;
  if (clause.narrow) {
    bool narrowed = true;
    switch (bindings.target.kind) {
      case target_kind::subject: staged.narrow(clause.candidates); break;
      case target_kind::raw:
        narrowed = staged.narrow_grammarlet(bindings.target.raw_index, clause.candidates);
        break;
      case target_kind::effective:
        narrowed = staged.narrow_effective_grammarlet(bindings.target.effective, clause.candidates);
        break;
      case target_kind::none: return status::invalid; // whole-table preflight excludes it
    }
    if (!narrowed) return status::exhausted;
  }
  output = staged;
  return status::matched;
}

status parse_binary(binary_syntax_description const& syntax,
                    binary_semantic_description const& semantics,
                    token_stream const& stream, size_t& cursor, size_t end,
                    uint64_t& value, binary_callbacks const& callbacks,
                    binary_budget& budget) noexcept {
  if (cursor > end || end > stream.count || (stream.count && !stream.at) ||
      budget.maximum_steps > max_binary_steps || budget.maximum_depth > max_binary_depth ||
      budget.steps > budget.maximum_steps || budget.depth > budget.maximum_depth ||
      !binary_valid(syntax, semantics, callbacks,bool(stream.group))) return status::invalid;
  auto fenced = stream;
  fenced.count = end;
  binary_state state{syntax, semantics, callbacks, fenced, budget, end};
  size_t next = cursor;
  uint64_t staged{};
  auto const result = binary_expression(state, next, 1, staged);
  if (result == status::matched) { cursor = next; value = staged; }
  return result;
}

char const* status_name(status value) noexcept {
  switch (value) {
    case status::matched: return "matched";
    case status::no_match: return "no_match";
    case status::need_input: return "need_input";
    case status::blocked: return "blocked";
    case status::invalid: return "invalid";
    case status::exhausted: return "exhausted";
    case status::native_error: return "native_error";
  }
  return "unknown";
}

} // namespace ckit::grammar
