#include <ckit/grammar.hpp>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

[[noreturn]] void failed(char const* expression, int line) noexcept {
  fprintf(stderr, "test_grammar:%d: %s\n", line, expression);
  abort();
}

#define REQUIRE(expression) \
  do { if (!(expression)) failed(#expression, __LINE__); } while (false)

namespace grammar = ckit::grammar;

struct fixture_tokens {
  grammar::token_view const* tokens{};
  size_t count{};
};

grammar::token_view token_at(void const* opaque, size_t index) noexcept {
  auto const& fixture = *static_cast<fixture_tokens const*>(opaque);
  REQUIRE(index < fixture.count);
  return fixture.tokens[index];
}

grammar::token_stream stream(fixture_tokens const& fixture) noexcept {
  return {&fixture, fixture.count, token_at};
}

grammar::token_view token(ckit::token_kind kind, char const* spelling) noexcept {
  return {kind, ckit::literal(spelling)};
}

grammar::atom literal(char const* spelling, uint8_t capture = 255) noexcept {
  grammar::atom atom{};
  atom.kind = grammar::atom_kind::literal;
  atom.literal = ckit::literal(spelling);
  atom.capture = capture;
  return atom;
}

grammar::atom kind(ckit::token_kind value, uint8_t capture = 255) noexcept {
  grammar::atom atom{};
  atom.kind = grammar::atom_kind::token_kind;
  atom.token = value;
  atom.capture = capture;
  return atom;
}

grammar::atom remainder(uint8_t capture = 255) noexcept {
  grammar::atom atom{};
  atom.kind = grammar::atom_kind::remainder;
  atom.capture = capture;
  return atom;
}

bool same_matches(grammar::syntax_matches const& lhs,
                  grammar::syntax_matches const& rhs) noexcept {
  if (lhs.count != rhs.count) return false;
  for (size_t i = 0; i < 16; ++i) {
    auto const& a = lhs.matches[i];
    auto const& b = rhs.matches[i];
    if (a.id != b.id || a.candidates != b.candidates ||
        a.consumed != b.consumed) return false;
    for (size_t j = 0; j < 8; ++j) {
      if (a.captures[j].begin != b.captures[j].begin ||
          a.captures[j].end != b.captures[j].end ||
          a.captures[j].present != b.captures[j].present) return false;
    }
  }
  return true;
}

grammar::syntax_matches sentinel_matches() noexcept {
  grammar::syntax_matches value{};
  value.count = 7;
  for (size_t i = 0; i < 16; ++i) {
    value.matches[i].id = uint32_t(100 + i);
    value.matches[i].candidates = 200 + i;
    value.matches[i].consumed = 300 + i;
    for (size_t j = 0; j < 8; ++j)
      value.matches[i].captures[j] = {400 + i + j, 500 + i + j, true};
  }
  return value;
}

void require_capture(grammar::syntax_match const& match, size_t slot,
                     size_t begin, size_t end) noexcept {
  REQUIRE(match.captures[slot].present);
  REQUIRE(match.captures[slot].begin == begin);
  REQUIRE(match.captures[slot].end == end);
}

void test_syntax_descriptions_drive_composition() noexcept {
  grammar::token_view tokens[]{
      token(ckit::token_kind::identifier, "const"),
      token(ckit::token_kind::identifier, "answer"),
      token(ckit::token_kind::punctuation, "="),
      token(ckit::token_kind::integer, "42"),
      token(ckit::token_kind::punctuation, ";")};
  fixture_tokens fixture{tokens, 5};
  grammar::atom failed_atoms[]{literal("const"), kind(ckit::token_kind::identifier, 7),
                                literal(":"), remainder(6)};
  grammar::atom accepted_atoms[]{literal("const"), kind(ckit::token_kind::identifier, 0),
                                  literal("="), kind(ckit::token_kind::integer, 1),
                                  literal(";")};
  grammar::production productions[]{
      {101, 1, failed_atoms, 4}, {102, 2, accepted_atoms, 5}};
  grammar::syntax_description description{productions, 2, true};
  grammar::syntax_matches result{};
  REQUIRE(grammar::match(description, stream(fixture), 0, 5, result) ==
          grammar::status::matched);
  REQUIRE(result.count == 1);
  REQUIRE(result.matches[0].id == 102 && result.matches[0].candidates == 2);
  REQUIRE(result.matches[0].consumed == 5);
  require_capture(result.matches[0], 0, 1, 2);
  require_capture(result.matches[0], 1, 3, 4);
  REQUIRE(!result.matches[0].captures[7].present);
  REQUIRE(!result.matches[0].captures[6].present);

  // Only grammar data changes: the same input is no longer recognized.
  accepted_atoms[2] = literal(":");
  REQUIRE(grammar::match(description, stream(fixture), 0, 5, result) ==
          grammar::status::no_match);
  REQUIRE(result.count == 0);
  accepted_atoms[2] = literal("=");
  // A second independently authored alternative keeps BOTH interpretations.
  productions[0] = {103, 4, accepted_atoms, 5};
  REQUIRE(grammar::match(description, stream(fixture), 0, 5, result) ==
          grammar::status::matched);
  REQUIRE(result.count == 2);
  REQUIRE(result.matches[0].id == 103 && result.matches[0].candidates == 4);
  REQUIRE(result.matches[1].id == 102 && result.matches[1].candidates == 2);
  require_capture(result.matches[1], 1, 3, 4);

  // Composition, capture and whole-match policy are all described, not parsed
  // by a fixture callback. Ranges remain absolute in the supplied token stream.
  grammar::atom tail_atoms[]{literal("="), remainder(2)};
  grammar::production tail{104, 8, tail_atoms, 2};
  description = {&tail, 1, true};
  REQUIRE(grammar::match(description, stream(fixture), 2, 5, result) ==
          grammar::status::matched);
  REQUIRE(result.matches[0].consumed == 5);
  require_capture(result.matches[0], 2, 3, 5);
  tail.count = 1;
  description.whole = false;
  REQUIRE(grammar::match(description, stream(fixture), 2, 5, result) ==
          grammar::status::matched);
  REQUIRE(result.matches[0].consumed == 3);
  description.whole = true;
  REQUIRE(grammar::match(description, stream(fixture), 2, 5, result) ==
          grammar::status::no_match);

  grammar::atom lookahead = kind(ckit::token_kind::identifier);
  lookahead.lookahead = true;
  grammar::atom head_atoms[]{lookahead, literal("const", 3)};
  grammar::production head{105, 16, head_atoms, 2};
  description = {&head, 1, false};
  REQUIRE(grammar::match(description, stream(fixture), 0, 5, result) ==
          grammar::status::matched);
  REQUIRE(result.matches[0].consumed == 1);
  require_capture(result.matches[0], 3, 0, 1);
  description = {productions, 2, true};
  REQUIRE(grammar::match(description, stream(fixture), 0, 3, result) ==
          grammar::status::need_input);
  REQUIRE(result.count == 0);
  puts("grammar: authored sequences, alternatives, rollback, captures and lookahead");
}

struct terminal_fixture {
  size_t calls{};
  bool accept{true};
};

bool terminal(void const* opaque, uint16_t id,
              grammar::token_stream const& input, size_t index) noexcept {
  auto& fixture = *static_cast<terminal_fixture*>(const_cast<void*>(opaque));
  ++fixture.calls;
  REQUIRE(id == 0 && index < input.count);
  return fixture.accept && input.at(input.user, index).kind == ckit::token_kind::integer;
}

void test_syntax_preflight_and_limits() noexcept {
  grammar::token_view tokens[]{token(ckit::token_kind::integer, "7")};
  fixture_tokens fixture{tokens, 1};
  terminal_fixture native{};
  grammar::terminal_bindings bindings{terminal, &native, 1};
  grammar::atom atom{};
  atom.kind = grammar::atom_kind::native_terminal;
  atom.terminal = 0;
  atom.capture = 0;
  grammar::production production{1, 1, &atom, 1};
  grammar::syntax_description description{&production, 1, true};
  auto result = sentinel_matches();
  auto saved = result;
  REQUIRE(grammar::match(description, stream(fixture), 0, 1, result, bindings) ==
          grammar::status::matched);
  REQUIRE(result.count == 1 && native.calls == 1);
  require_capture(result.matches[0], 0, 0, 1);
  native.accept = false;
  REQUIRE(grammar::match(description, stream(fixture), 0, 1, result, bindings) ==
          grammar::status::no_match);
  native.accept = true;

  auto invalid = [&]() noexcept {
    result = saved;
    auto calls = native.calls;
    REQUIRE(grammar::match(description, stream(fixture), 0, 1, result, bindings) ==
            grammar::status::invalid);
    REQUIRE(same_matches(result, saved));
    REQUIRE(native.calls == calls);
  };
  atom.capture = 8;
  invalid();
  atom.capture = 0;
  atom.terminal = 1;
  invalid();
  atom.terminal = 0;
  atom.kind = static_cast<grammar::atom_kind>(255);
  invalid();
  atom.kind = grammar::atom_kind::native_terminal;
  production.atoms = nullptr;
  invalid();
  production.atoms = &atom;

  // Even a malformed late alternative is preflighted before the first pure
  // native predicate or successful prefix can affect caller-visible output.
  grammar::atom duplicate_atoms[]{kind(ckit::token_kind::integer, 2),
                                    literal("7", 2)};
  grammar::production alternatives[]{production, {2, 2, duplicate_atoms, 2}};
  description = {alternatives, 2, false};
  invalid();
  duplicate_atoms[1].capture = 3;
  duplicate_atoms[1].kind = grammar::atom_kind::remainder;
  duplicate_atoms[1].lookahead = true;
  invalid();
  description = {&production, 1, true};
  result = saved;
  REQUIRE(grammar::match(description, stream(fixture), 0, 1, result, bindings, 0) ==
          grammar::status::exhausted);
  REQUIRE(same_matches(result, saved));

  // An exact allowed alternative count succeeds; one over is rejected without
  // traversing the input or changing any publicly observable result fields.
  grammar::production many[17]{};
  for (size_t i = 0; i < 17; ++i) many[i] = {uint32_t(10 + i), 1, &atom, 1};
  description = {many, 16, true};
  REQUIRE(grammar::match(description, stream(fixture), 0, 1, result, bindings) ==
          grammar::status::matched);
  REQUIRE(result.count == 16);
  description.count = 17;
  invalid();

  grammar::atom atom_limit[65]{};
  for (size_t i = 0; i < 65; ++i) {
    atom_limit[i] = literal("7");
    atom_limit[i].lookahead = i < 63;
  }
  grammar::production full{60, 1, atom_limit, 64};
  description = {&full, 1, true};
  REQUIRE(grammar::match(description, stream(fixture), 0, 1, result, bindings, 64) ==
          grammar::status::matched);
  REQUIRE(result.count == 1 && result.matches[0].consumed == 1);
  full.count = 65;
  invalid();

  // Even after one alternative succeeds, exhaustion in a later alternative
  // must discard the entire staged result rather than publish its prefix.
  grammar::production two[]{production, production};
  description = {two, 2, true};
  result = saved;
  REQUIRE(grammar::match(description, stream(fixture), 0, 1, result, bindings, 1) ==
          grammar::status::exhausted);
  REQUIRE(same_matches(result, saved));

  description = {&production, 1, true};
  result = saved;
  REQUIRE(grammar::match(description, stream(fixture), 1, 0, result, bindings) ==
          grammar::status::invalid);
  REQUIRE(same_matches(result, saved));
  REQUIRE(grammar::match(description, stream(fixture), 0, 2, result, bindings) ==
          grammar::status::invalid);
  REQUIRE(same_matches(result, saved));
  puts("grammar: pure native terminals, whole-description preflight and exact limits");
}

constexpr uint64_t syntax_ready = 7101, classification = 7102,
                   selected = 7103, stable_result = 7104, dynamic_input = 7105;

ckit::fact_value value(uint64_t number) noexcept {
  ckit::fact_value result{};
  result.words[0] = number;
  return result;
}

ckit::region_handle find_region(ckit::graph const& graph,
                               char const* first) noexcept {
  for (size_t i = 0; i < graph.region_count(); ++i) {
    auto region = graph.region(i);
    if (region.token_count && ckit::equal(
        graph.token_text(graph.region_token(region.handle, 0)), ckit::literal(first)))
      return region.handle;
  }
  failed("expected fixture region", __LINE__);
}

grammar::token_view raw_token_at(void const* opaque, size_t index) noexcept {
  auto const& context = *static_cast<ckit::context const*>(opaque);
  auto current = context.token_at(index);
  return {current.kind, context.text(current)};
}

void syntax_rule(ckit::context& context, ckit::delta& delta, void*) noexcept {
  grammar::atom atoms[]{kind(ckit::token_kind::identifier, 0), literal("("),
                         kind(ckit::token_kind::identifier, 1), literal(")"),
                         literal(";")};
  grammar::production alternative{1, 3, atoms, 5};
  grammar::syntax_description description{&alternative, 1, true};
  grammar::token_stream input{&context, context.token_count(), raw_token_at};
  grammar::syntax_matches matches{};
  REQUIRE(grammar::match(description, input, 0, input.count, matches) ==
          grammar::status::matched);
  REQUIRE(matches.count == 1);
  require_capture(matches.matches[0], 1, 2, 3);
  REQUIRE(delta.emit(syntax_ready, value(matches.matches[0].candidates),
                     ckit::fact_domain::syntax));
  delta.narrow(matches.matches[0].candidates);
  REQUIRE(delta.narrow_grammarlet(1, matches.matches[0].candidates));
}

struct semantic_fixture {
  grammar::semantic_description description{};
  grammar::input_binding inputs[8]{};
  bool subject_input[8]{};
  grammar::semantic_target target{grammar::target_kind::raw, 1, {}};
  grammar::native_action action{};
  size_t native_action_count{};
  grammar::status results[32]{};
  size_t calls[32]{};
  size_t native_calls{};
  size_t prefill_outputs{};
  bool native_blocks{}, native_errors{}, native_reads{};
  bool use_effective{};
  uint64_t effective_spelling[32]{};
};

struct effective_input {
  ckit::graph const* graph{};
  ckit::effective_handle handle{};
};

grammar::token_view effective_token_at(void const* opaque, size_t index) noexcept {
  auto const& input = *static_cast<effective_input const*>(opaque);
  auto current = input.graph->effective_token_at(input.handle, index);
  return {current.kind, input.graph->effective_text(input.handle, index)};
}

grammar::native_result native_action(ckit::context& context, void* opaque,
    uint16_t action, ckit::fact_value const* inputs, size_t count,
    ckit::fact_value& output, ckit::diagnostic& diagnostic) noexcept {
  auto& fixture = *static_cast<semantic_fixture*>(opaque);
  ++fixture.native_calls;
  REQUIRE(action == 0 && count != 0 && inputs != nullptr);
  if (fixture.native_reads) {
    auto dynamic = context.read({}, dynamic_input);
    if (!dynamic.present) return grammar::native_result::blocked;
    output.words[1] = dynamic.value.words[0];
  }
  if (fixture.native_blocks) return grammar::native_result::blocked;
  if (fixture.native_errors) {
    memcpy(diagnostic.message, "native fixture failure", 23);
    return grammar::native_result::error;
  }
  output.words[0] += 100;
  return grammar::native_result::ready;
}

void semantic_rule(ckit::context& context, ckit::delta& delta,
                   void* opaque) noexcept {
  auto& fixture = *static_cast<semantic_fixture*>(opaque);
  auto slot = context.subject().handle.slot;
  REQUIRE(slot < 32);
  ++fixture.calls[slot];
  if (ckit::equal(context.text(context.token_at(0)), ckit::literal("stable"))) {
    ckit::fact_value ready{};
    if (!context.require(context.subject().handle, syntax_ready, ready)) {
      delta.block();
      return;
    }
    REQUIRE(delta.emit(stable_result, value(77)));
    return;
  }
  grammar::input_binding inputs[8]{};
  for (size_t i = 0; i < 8; ++i) {
    inputs[i] = fixture.inputs[i];
    if (fixture.subject_input[i]) inputs[i].owner = context.subject().handle;
  }
  grammar::semantic_bindings bindings{};
  bindings.inputs = inputs;
  bindings.count = fixture.description.input_count;
  bindings.target = fixture.target;
  if (fixture.use_effective) {
    auto effective = context.effective();
    if (!effective.present) {
      fixture.results[slot] = grammar::status::blocked;
      delta.block();
      return;
    }
    effective_input effective_tokens{&context.owner(), effective.handle};
    grammar::token_stream stream{&effective_tokens, effective.token_count, effective_token_at};
    grammar::atom atoms[]{literal("use"), literal("("),
                           kind(ckit::token_kind::identifier, 0), literal(")"), literal(";")};
    grammar::production production{1, 3, atoms, 5};
    grammar::syntax_matches matches{};
    REQUIRE(grammar::match({&production, 1, true}, stream, 0, stream.count, matches) ==
            grammar::status::matched);
    require_capture(matches.matches[0], 0, 2, 3);
    fixture.effective_spelling[slot] = ckit::key(
        context.owner().effective_text(effective.handle, matches.matches[0].captures[0].begin));
    bindings.target = {grammar::target_kind::effective, 0,
        context.owner().effective_grammarlet(effective.handle, 1).handle};
  }
  bindings.action = fixture.action;
  bindings.user = &fixture;
  bindings.native_action_count = fixture.native_action_count;
  for (size_t i = 0; i < fixture.prefill_outputs; ++i)
    REQUIRE(delta.emit(8000 + i, value(80 + i)));
  fixture.results[slot] = grammar::apply(fixture.description, bindings, context, delta);
}

ckit::options fixture_options() noexcept {
  ckit::options options{};
  options.initial_candidates = 3;
  options.budget.source_bytes = 4096;
  options.budget.regions = 16;
  options.budget.tokens = 256;
  options.budget.facts = 128;
  options.budget.rules = 4;
  return options;
}

void install(ckit::graph& graph, semantic_fixture& fixture,
             uint32_t& syntax_index, uint32_t& semantic_index) noexcept {
  REQUIRE(graph.valid());
  REQUIRE(graph.add_rule({7201, syntax_rule, nullptr}, &syntax_index) ==
          ckit::result::ok);
  REQUIRE(graph.add_rule({7202, semantic_rule, &fixture}, &semantic_index) ==
          ckit::result::ok);
}

void commit_prepared(ckit::graph& graph, uint32_t rule,
                     ckit::region_handle owner) noexcept {
  ckit::delta prepared;
  REQUIRE(graph.prepare(rule, owner, prepared) == ckit::result::ok);
  REQUIRE(graph.commit(prepared) == ckit::result::ok);
}

void configure(semantic_fixture& fixture,
               grammar::requirement const* requirements, size_t input_count,
               grammar::clause const* clauses, size_t clause_count) noexcept {
  fixture.description = {requirements, input_count, clauses, clause_count,
                         selected, ckit::fact_domain::semantic};
  fixture.subject_input[0] = true;
}

void require_choice(ckit::graph const& graph, ckit::region_handle owner,
                    uint64_t candidates, bool present, uint64_t expected = 0) noexcept {
  REQUIRE(graph.grammarlet(owner, 1).candidates == candidates);
  auto fact = graph.fact(owner, selected);
  REQUIRE(fact.present == present);
  if (present) {
    REQUIRE(fact.domain == ckit::fact_domain::semantic);
    REQUIRE(fact.value.words[0] == expected);
  }
}

void test_pure_clause_selection_observations() noexcept {
  ckit::fact_value observed{};
  grammar::input_view inputs[]{{&observed, true, true}, {nullptr, false, false}};
  grammar::predicate odd{0, 0, 1, 1}, zero{0, 0, ~uint64_t{0}, 0};
  grammar::clause clauses[3]{};
  clauses[0].predicates = &odd; clauses[0].count = 1;
  clauses[0].native_action = 123; clauses[0].emit = clauses[0].narrow = true;
  clauses[1].predicates = &zero; clauses[1].count = 1;
  size_t selected_clause = 91;
  const auto choose = [&](size_t count, grammar::status expected, size_t index = 91) noexcept {
    selected_clause = 91;
    REQUIRE(grammar::select_clause(clauses, count, inputs, 2, selected_clause) == expected);
    REQUIRE(selected_clause == index);
  };
  // A completed zero is an observation, not missing support. Action and
  // publication payloads are inert in this graph-free selector.
  choose(3, grammar::status::matched, 1);
  observed.words[0] = 3;
  choose(3, grammar::status::matched, 0);
  clauses[1].count = 0; // Two matches: authored order wins.
  choose(3, grammar::status::matched, 0);
  odd.value = 0;
  choose(3, grammar::status::matched, 1);
  clauses[1].count = 1;
  choose(2, grammar::status::no_match);

  // ALL enabled observations are prerequisites, even if no selected clause
  // refers to the missing one and an unconditional clause would match.
  inputs[1].enabled = true;
  choose(3, grammar::status::blocked);
  inputs[1] = {nullptr, false, true};
  choose(3, grammar::status::matched, 2);
  grammar::predicate disabled_zero{1, 0, ~uint64_t{0}, 0};
  clauses[0].predicates = &disabled_zero;
  choose(1, grammar::status::no_match);
  clauses[0].count = 0; clauses[0].copy_input = 1;
  choose(1, grammar::status::no_match);
  clauses[0].copy_input = grammar::no_input;
  choose(1, grammar::status::matched, 0);
  REQUIRE(observed.words[0] == 3); // Borrowed values were never modified.

  grammar::clause unconditional{};
  REQUIRE(grammar::select_clause(&unconditional, 1, nullptr, 0, selected_clause) ==
          grammar::status::matched);
  REQUIRE(selected_clause == 0);
  puts("grammar: pure ordered selection, completed zero, missing and disabled observations");
}

void test_pure_clause_selection_preflight_and_limits() noexcept {
  ckit::fact_value values[9]{};
  grammar::input_view inputs[9]{};
  grammar::predicate predicates[9]{};
  for (size_t i = 0; i < 9; ++i) {
    values[i].words[15] = 4;
    inputs[i] = {values + i, true, true};
    predicates[i] = {uint8_t(i), 15, 4, 4};
  }
  grammar::predicate miss{0, 0, 1, 1};
  grammar::clause clauses[17]{};
  for (size_t i = 0; i < 15; ++i) {
    clauses[i].predicates = &miss; clauses[i].count = 1;
  }
  clauses[15].predicates = predicates; clauses[15].count = 8;
  clauses[15].copy_input = 7;
  size_t selected_clause = 92;
  REQUIRE(grammar::select_clause(clauses, 16, inputs, 8, selected_clause) == grammar::status::matched);
  REQUIRE(selected_clause == 15); // Exact 8-input/16-clause/8-predicate dimensions.
  const auto invalid = [&](grammar::clause const* table, size_t count,
                           grammar::input_view const* observations, size_t input_count) noexcept {
    selected_clause = 92;
    REQUIRE(grammar::select_clause(table, count, observations, input_count, selected_clause) ==
            grammar::status::invalid);
    REQUIRE(selected_clause == 92);
  };
  invalid(clauses, 17, inputs, 8);
  invalid(clauses, 16, inputs, 9);
  invalid(nullptr, 16, inputs, 8);
  invalid(clauses, 0, inputs, 8);
  invalid(clauses, 16, nullptr, 8);
  clauses[15].count = 9; invalid(clauses, 16, inputs, 8); clauses[15].count = 8;
  clauses[15].copy_input = 8; invalid(clauses, 16, inputs, 8); clauses[15].copy_input = 7;
  clauses[15].predicates = nullptr; invalid(clauses, 16, inputs, 8); clauses[15].predicates = predicates;
  predicates[7].input = 8; invalid(clauses, 16, inputs, 8); predicates[7].input = 7;
  predicates[7].word = 16; invalid(clauses, 16, inputs, 8); predicates[7].word = 15;
  predicates[7].value = 8; invalid(clauses, 16, inputs, 8); predicates[7].value = 4;
  inputs[7].value = nullptr; invalid(clauses, 16, inputs, 8); inputs[7].value = values + 7;

  // A malformed LATER clause wins over both an earlier match and an enabled
  // missing prerequisite. Validation cannot stop at the first satisfied rule.
  clauses[0].count = 0;
  inputs[0] = {nullptr, true, false};
  predicates[7].word = 16;
  invalid(clauses, 16, inputs, 8);
  predicates[7].word = 15;
  selected_clause = 92;
  REQUIRE(grammar::select_clause(clauses, 16, inputs, 8, selected_clause) == grammar::status::blocked);
  REQUIRE(selected_clause == 92);
  puts("grammar: pure whole-table preflight precedes pending support and preserves exact limits");
}

void test_pure_selection_and_live_apply_agree() noexcept {
  grammar::requirement requirements[]{{syntax_ready}, {classification}};
  grammar::predicate positive{1, 0, 1, 1}, negative{1, 0, ~uint64_t{0}, 0};
  grammar::clause clauses[3]{};
  for (size_t i = 0; i < 3; ++i) {
    clauses[i].predicates = i == 2 ? &negative : &positive;
    clauses[i].count = 1; clauses[i].native_action = 0;
    clauses[i].literal = value(11 * (i + 1));
    clauses[i].emit = clauses[i].narrow = true;
    clauses[i].candidates = i == 2 ? 2 : 1;
  }
  semantic_fixture fixture{};
  configure(fixture, requirements, 2, clauses, 3);
  fixture.action = native_action; fixture.native_action_count = 1;
  ckit::graph graph{fixture_options()};
  uint32_t syntax_index{}, semantic_index{};
  install(graph, fixture, syntax_index, semantic_index);
  REQUIRE(graph.set_source(ckit::literal("use (T);")) == ckit::result::ok);
  const auto use = find_region(graph, "use");
  ckit::fact_value syntax = value(3), observed{};
  grammar::input_view inputs[]{{&syntax, true, true}, {nullptr, true, false}};
  size_t selected_clause = 93;
  REQUIRE(grammar::select_clause(clauses, 3, inputs, 2, selected_clause) == grammar::status::blocked);
  REQUIRE(selected_clause == 93);
  commit_prepared(graph, syntax_index, use);
  negative.word = 16; // Late malformed geometry precedes the missing live input.
  REQUIRE(grammar::select_clause(clauses, 3, inputs, 2, selected_clause) == grammar::status::invalid);
  REQUIRE(selected_clause == 93);
  commit_prepared(graph, semantic_index, use);
  REQUIRE(fixture.results[use.slot] == grammar::status::invalid && fixture.native_calls == 0);
  require_choice(graph, use, 3, false);
  negative.word = 0;
  commit_prepared(graph, semantic_index, use);
  REQUIRE(fixture.results[use.slot] == grammar::status::blocked && fixture.native_calls == 0);
  require_choice(graph, use, 3, false);
  inputs[1] = {&observed, true, true};
  REQUIRE(grammar::select_clause(clauses, 3, inputs, 2, selected_clause) == grammar::status::matched);
  REQUIRE(selected_clause == 2);
  REQUIRE(graph.publish_fact({}, classification, observed) == ckit::result::ok);
  REQUIRE(graph.run(1).status == ckit::result::ok);
  REQUIRE(fixture.results[use.slot] == grammar::status::matched && fixture.native_calls == 1);
  require_choice(graph, use, 2, true, 133);

  observed.words[0] = 1;
  REQUIRE(grammar::select_clause(clauses, 3, inputs, 2, selected_clause) == grammar::status::matched);
  REQUIRE(selected_clause == 0);
  REQUIRE(graph.publish_fact({}, classification, observed) == ckit::result::ok);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(fixture.results[use.slot] == grammar::status::matched && fixture.native_calls == 2);
  require_choice(graph, use, 1, true, 111); // First matching clause, one native call.
  puts("grammar: pure selector and dependency-driven apply agree for pending, zero and overlapping rules");
}

uint64_t semantic_dependencies_edits_and_reuse(size_t workers) noexcept {
  // These are explicitly toy KERNEL inputs, not a claim to implement C type
  // production. The C consumer separately proves real source-point lookups.
  grammar::requirement requirements[]{{syntax_ready, false}, {classification, false}};
  grammar::predicate positive{1, 0, 1, 1}, negative{1, 0, 1, 0};
  grammar::clause clauses[2]{};
  clauses[0].predicates = &positive;
  clauses[0].count = 1;
  clauses[0].literal = value(11);
  clauses[0].narrow = clauses[0].emit = true;
  clauses[0].candidates = 1;
  clauses[1].predicates = &negative;
  clauses[1].count = 1;
  clauses[1].literal = value(22);
  clauses[1].narrow = clauses[1].emit = true;
  clauses[1].candidates = 2;
  semantic_fixture fixture{};
  configure(fixture, requirements, 2, clauses, 2);
  ckit::graph graph{fixture_options()};
  uint32_t syntax_index{}, semantic_index{};
  install(graph, fixture, syntax_index, semantic_index);
  REQUIRE(graph.set_source(ckit::literal("stable (N);\nuse (T);\n")) == ckit::result::ok);
  auto use = find_region(graph, "use"), stable = find_region(graph, "stable");
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  REQUIRE(fixture.results[use.slot] == grammar::status::blocked);
  REQUIRE(graph.inspect(use).state == ckit::availability::blocked);
  require_choice(graph, use, 3, false);
  auto stable_version = graph.fact(stable, stable_result).version;
  auto stable_content = graph.inspect(stable).content_version;
  auto stable_calls = fixture.calls[stable.slot];
  REQUIRE(graph.fact(stable, stable_result).present);

  // Unknown is blocked, but present zero selects a completed negative. An
  // absence observation wakes on publication; it is not an implicit false.
  REQUIRE(graph.publish_fact({}, classification, value(0)) == ckit::result::ok);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  REQUIRE(fixture.results[use.slot] == grammar::status::matched);
  require_choice(graph, use, 2, true, 22);
  ckit::delta negative_prepared;
  REQUIRE(graph.prepare(semantic_index, use, negative_prepared) == ckit::result::ok);
  REQUIRE(graph.publish_fact({}, classification, value(1)) == ckit::result::ok);
  require_choice(graph, use, 3, false);
  REQUIRE(graph.commit(negative_prepared) == ckit::result::stale);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  require_choice(graph, use, 1, true, 11);
  ckit::delta positive_prepared;
  REQUIRE(graph.prepare(semantic_index, use, positive_prepared) == ckit::result::ok);
  REQUIRE(graph.erase_fact({}, classification) == ckit::result::ok);
  REQUIRE(graph.commit(positive_prepared) == ckit::result::stale);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  require_choice(graph, use, 3, false);
  REQUIRE(fixture.results[use.slot] == grammar::status::blocked);
  REQUIRE(graph.publish_fact({}, classification, value(0)) == ckit::result::ok);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  require_choice(graph, use, 2, true, 22);

  // Change ONLY the independently authored semantic action literal. Explicit
  // invalidation represents adopting a revised grammar/rule set, without
  // changing syntax data or any native parser/semantic handler.
  clauses[1].literal = value(23);
  REQUIRE(graph.invalidate(use) == ckit::result::ok);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  require_choice(graph, use, 2, true, 23);

  // A source edit rejects a prepared result. The unrelated owner's identity,
  // content, fact version and actual callback count remain exactly reusable.
  ckit::delta source_prepared;
  REQUIRE(graph.prepare(semantic_index, use, source_prepared) == ckit::result::ok);
  auto spelling = graph.region_token(use, 2).source;
  REQUIRE(graph.replace(spelling.begin, spelling.end - spelling.begin,
                        ckit::literal("U")) == ckit::result::ok);
  REQUIRE(graph.commit(source_prepared) == ckit::result::stale);
  auto edited = find_region(graph, "use");
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  require_choice(graph, edited, 2, true, 23);
  REQUIRE(graph.contains(stable));
  REQUIRE(graph.inspect(stable).content_version == stable_content);
  REQUIRE(graph.fact(stable, stable_result).version == stable_version);
  REQUIRE(fixture.calls[stable.slot] == stable_calls);
  auto calls = graph.counters().rule_calls;
  auto version = graph.fact(edited, selected).version;
  REQUIRE(graph.publish_fact({}, classification, value(0)) == ckit::result::ok);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  REQUIRE(graph.counters().rule_calls == calls);
  REQUIRE(graph.fact(edited, selected).version == version);

  // Compare the edited graph with an independent fresh serial graph.
  semantic_fixture fresh_fixture{};
  configure(fresh_fixture, requirements, 2, clauses, 2);
  ckit::graph fresh{fixture_options()};
  uint32_t fresh_syntax{}, fresh_semantic{};
  install(fresh, fresh_fixture, fresh_syntax, fresh_semantic);
  REQUIRE(fresh.publish_fact({}, classification, value(0)) == ckit::result::ok);
  REQUIRE(fresh.set_source(graph.source()) == ckit::result::ok);
  REQUIRE(fresh.run(1).status == ckit::result::ok);
  auto fresh_use = find_region(fresh, "use");
  REQUIRE(fresh.fact(fresh_use, selected).value == graph.fact(edited, selected).value);
  REQUIRE(fresh.grammarlet(fresh_use, 1).candidates == graph.grammarlet(edited, 1).candidates);
  return graph.fact(edited, selected).value.words[0] ^
         graph.grammarlet(edited, 1).candidates ^ ckit::key(graph.source());
}

void test_semantic_dependencies_and_reuse() noexcept {
  REQUIRE(semantic_dependencies_edits_and_reuse(1) ==
          semantic_dependencies_edits_and_reuse(4));
  puts("grammar: independent semantics, pending/negative dependencies, stale edits and P1/P4 reuse");
}

void test_semantic_native_and_staged_actions() noexcept {
  grammar::requirement requirements[]{{syntax_ready, false}, {classification, false},
                                      {dynamic_input, false}};
  grammar::clause clause{};
  clause.literal = value(9);
  clause.native_action = 0;
  clause.emit = clause.narrow = true;
  clause.candidates = 1;
  semantic_fixture fixture{};
  configure(fixture, requirements, 3, &clause, 1);
  fixture.action = native_action;
  fixture.native_action_count = 1;
  ckit::graph graph{fixture_options()};
  uint32_t syntax_index{}, semantic_index{};
  install(graph, fixture, syntax_index, semantic_index);
  REQUIRE(graph.set_source(ckit::literal("use (T);")) == ckit::result::ok);
  auto use = find_region(graph, "use");
  REQUIRE(graph.publish_fact({}, classification, value(1)) == ckit::result::ok);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(fixture.results[use.slot] == grammar::status::blocked);
  REQUIRE(fixture.native_calls == 0);
  require_choice(graph, use, 3, false);
  REQUIRE(graph.publish_fact({}, dynamic_input, value(6)) == ckit::result::ok);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  require_choice(graph, use, 1, true, 109);
  REQUIRE(fixture.native_calls == 1);

  // A leaf may capture extra context dependencies, but cannot receive a delta
  // or publish a prefix. Its pending/error result leaves all helper actions out.
  fixture.description.input_count = 2;
  fixture.native_reads = true;
  REQUIRE(graph.erase_fact({}, dynamic_input) == ckit::result::ok);
  REQUIRE(graph.invalidate(use) == ckit::result::ok);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(fixture.results[use.slot] == grammar::status::blocked);
  require_choice(graph, use, 3, false);
  REQUIRE(graph.publish_fact({}, dynamic_input, value(17)) == ckit::result::ok);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  require_choice(graph, use, 1, true, 109);
  REQUIRE(graph.fact(use, selected).value.words[1] == 17);
  ckit::delta prepared;
  REQUIRE(graph.prepare(semantic_index, use, prepared) == ckit::result::ok);
  REQUIRE(graph.publish_fact({}, dynamic_input, value(18)) == ckit::result::ok);
  REQUIRE(graph.commit(prepared) == ckit::result::stale);
  REQUIRE(graph.run(1).status == ckit::result::ok);
  REQUIRE(graph.fact(use, selected).value.words[1] == 18);

  fixture.native_blocks = true;
  REQUIRE(graph.invalidate(use) == ckit::result::ok);
  REQUIRE(graph.run(1).status == ckit::result::ok);
  REQUIRE(fixture.results[use.slot] == grammar::status::blocked);
  require_choice(graph, use, 3, false);
  fixture.native_blocks = false;
  fixture.native_errors = true;
  REQUIRE(graph.invalidate(use) == ckit::result::ok);
  REQUIRE(graph.run(1).status == ckit::result::ok);
  REQUIRE(fixture.results[use.slot] == grammar::status::native_error);
  require_choice(graph, use, 3, false);
  REQUIRE(graph.inspect(use).state == ckit::availability::error);
  REQUIRE(strcmp(graph.region_diagnostic(use).message, "native fixture failure") == 0);

  // Exhaust the caller's output slots BEFORE the helper. Staging must preserve
  // all eight existing outputs and not poison the delta with overflow or apply
  // the selected candidate mask. The core must still accept that prior prefix.
  fixture.native_errors = false;
  fixture.prefill_outputs = ckit::delta::max_outputs;
  REQUIRE(graph.invalidate(use) == ckit::result::ok);
  commit_prepared(graph, syntax_index, use);
  commit_prepared(graph, semantic_index, use);
  REQUIRE(fixture.results[use.slot] == grammar::status::exhausted);
  require_choice(graph, use, 3, false);
  for (size_t i = 0; i < ckit::delta::max_outputs; ++i) {
    auto prior = graph.fact(use, 8000 + i);
    REQUIRE(prior.present && prior.value.words[0] == 80 + i);
  }
  puts("grammar: all-prerequisite staging, native dependency reads and atomic output exhaustion");
}

void test_semantic_whole_table_preflight_and_optional_inputs() noexcept {
  grammar::requirement requirements[9]{};
  requirements[0] = {syntax_ready, false};
  for (size_t i = 1; i < 9; ++i) requirements[i] = {7300 + i, false};
  grammar::predicate predicates[9]{};
  for (auto& predicate : predicates) predicate = {1, 0, 1, 1};
  grammar::clause clauses[17]{};
  clauses[0].predicates = predicates;
  clauses[0].count = 1;
  clauses[0].literal = value(55);
  clauses[0].emit = clauses[0].narrow = true;
  clauses[0].candidates = 1;
  semantic_fixture fixture{};
  configure(fixture, requirements, 2, clauses, 1);
  fixture.action = native_action;
  fixture.native_action_count = 1;
  ckit::graph graph{fixture_options()};
  uint32_t syntax_index{}, semantic_index{};
  install(graph, fixture, syntax_index, semantic_index);
  REQUIRE(graph.set_source(ckit::literal("use (T);")) == ckit::result::ok);
  auto use = find_region(graph, "use");
  for (size_t i = 1; i < 9; ++i)
    REQUIRE(graph.publish_fact({}, requirements[i].key, value(1)) == ckit::result::ok);
  commit_prepared(graph, syntax_index, use);
  auto invalid = [&]() noexcept {
    auto native_calls = fixture.native_calls;
    commit_prepared(graph, semantic_index, use);
    REQUIRE(fixture.results[use.slot] == grammar::status::invalid);
    require_choice(graph, use, 3, false);
    REQUIRE(fixture.native_calls == native_calls);
  };

  // A malformed SECOND clause must be rejected before the first matching
  // clause can emit or narrow, even though it would never be selected.
  clauses[1] = clauses[0];
  grammar::predicate bad{2, 0, 1, 1};
  clauses[1].predicates = &bad;
  fixture.description.count = 2;
  invalid();
  bad = {1, 16, 1, 1};
  invalid();
  bad = {1, 0, 1, 2};
  invalid();
  clauses[1].predicates = nullptr;
  invalid();
  clauses[1].count = 0;
  clauses[1].copy_input = 2;
  invalid();
  clauses[1].copy_input = grammar::no_input;
  clauses[1].native_action = 1;
  invalid();
  clauses[1].native_action = grammar::no_native;
  clauses[1].predicates = predicates;
  clauses[1].count = 9;
  invalid();
  fixture.description.count = 1;
  fixture.description.output_domain = static_cast<ckit::fact_domain>(255);
  invalid();
  fixture.description.output_domain = ckit::fact_domain::semantic;
  fixture.inputs[1].enabled = false;
  invalid();
  fixture.inputs[1].enabled = true;
  fixture.target.kind = grammar::target_kind::none;
  invalid();
  fixture.target = {grammar::target_kind::raw, 99, {}};
  invalid();
  fixture.target = {grammar::target_kind::raw, 1, {}};
  fixture.description.input_count = 9;
  invalid();
  fixture.description.input_count = 2;
  fixture.description.requirements = nullptr;
  invalid();
  fixture.description.requirements = requirements;

  // Exact supported dimensions remain useful, not merely rejection controls.
  // The first fifteen clauses do not match; the sixteenth copies input seven.
  grammar::predicate not_selected{1, 0, 1, 0};
  for (size_t i = 0; i < 15; ++i) {
    clauses[i] = {};
    clauses[i].predicates = &not_selected;
    clauses[i].count = 1;
  }
  clauses[15] = {};
  clauses[15].predicates = predicates;
  clauses[15].count = 8;
  clauses[15].copy_input = 7;
  clauses[15].emit = true;
  fixture.description.input_count = 8;
  fixture.description.count = 16;
  commit_prepared(graph, semantic_index, use);
  REQUIRE(fixture.results[use.slot] == grammar::status::matched);
  require_choice(graph, use, 3, true, 1);
  REQUIRE(graph.invalidate(use) == ckit::result::ok);
  commit_prepared(graph, syntax_index, use);
  fixture.description.count = 17;
  invalid();

  // Optional absent SOURCE owners are explicitly disabled. A disabled input
  // cannot accidentally satisfy a zero predicate or be copied as a negative.
  requirements[1].optional_owner = true;
  fixture.inputs[1].enabled = false;
  fixture.description.input_count = 2;
  fixture.description.count = 1;
  fixture.inputs[1].owner = use;
  invalid();
  fixture.inputs[1].owner = {};
  clauses[0] = {};
  clauses[0].predicates = &not_selected;
  clauses[0].count = 1;
  clauses[0].emit = true;
  commit_prepared(graph, semantic_index, use);
  REQUIRE(fixture.results[use.slot] == grammar::status::no_match);
  require_choice(graph, use, 3, false);
  clauses[0].count = 0;
  clauses[0].copy_input = 1;
  commit_prepared(graph, semantic_index, use);
  REQUIRE(fixture.results[use.slot] == grammar::status::no_match);
  require_choice(graph, use, 3, false);
  clauses[1] = {};
  clauses[1].literal = value(99);
  clauses[1].emit = true;
  fixture.description.count = 2;
  commit_prepared(graph, semantic_index, use);
  REQUIRE(fixture.results[use.slot] == grammar::status::matched);
  require_choice(graph, use, 3, true, 99);
  puts("grammar: whole semantic table preflight, exact limits, copying and explicit optional owners");
}

constexpr uint64_t projection_source = 7401, projection_ready = 7402;
struct projection_fixture { ckit::effective_token staging[32][5]{}; };

void project_rule(ckit::context& context, ckit::delta& delta, void* opaque) noexcept {
  auto name = context.text(context.token_at(0));
  if (ckit::equal(name, ckit::literal("definition"))) {
    REQUIRE(delta.emit(projection_source, value(1)));
    return;
  }
  if (!ckit::equal(name, ckit::literal("use"))) return;
  auto provider = find_region(context.owner(), "definition");
  ckit::fact_value ready{};
  if (!context.require(provider, projection_source, ready)) {
    delta.block();
    return;
  }
  auto& fixture = *static_cast<projection_fixture*>(opaque);
  auto subject = context.subject();
  REQUIRE(subject.handle.slot < 32 && context.token_count() == 5);
  auto& staged = fixture.staging[subject.handle.slot];
  for (size_t i = 0; i < 5; ++i) {
    auto raw = context.token_at(i);
    ckit::span use{raw.source.begin - subject.source.begin,
                    raw.source.end - subject.source.begin};
    staged[i] = {raw.kind, use, {subject.handle, use}};
  }
  auto source = context.owner().inspect(provider).source;
  auto original = context.owner().region_token(provider, 2);
  staged[2].spelling = {provider, {original.source.begin - source.begin,
                                  original.source.end - source.begin}};
  delta.project(staged, 5);
  REQUIRE(delta.emit(projection_ready, value(3), ckit::fact_domain::syntax));
}

uint64_t effective_grammar_roundtrip(size_t workers) noexcept {
  grammar::requirement requirements[]{{projection_ready, false}, {classification, false}};
  grammar::clause clause{};
  clause.copy_input = 1;
  clause.narrow = clause.emit = true;
  clause.candidates = 1;
  semantic_fixture fixture{};
  configure(fixture, requirements, 2, &clause, 1);
  fixture.use_effective = true;
  projection_fixture projection{};
  auto options = fixture_options();
  options.budget.effective_tokens_per_region = 8;
  ckit::graph graph{options};
  uint32_t syntax_index{}, semantic_index{};
  install(graph, fixture, syntax_index, semantic_index);
  REQUIRE(graph.add_rule({7403, project_rule, &projection}) == ckit::result::ok);
  REQUIRE(graph.set_source(ckit::literal("definition (T);\nuse (X);\nstable (N);\n")) ==
          ckit::result::ok);
  auto use = find_region(graph, "use"), stable = find_region(graph, "stable");
  REQUIRE(graph.publish_fact({}, classification, value(12)) == ckit::result::ok);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  auto effective = graph.effective(use);
  REQUIRE(effective.present && effective.token_count == 5);
  REQUIRE(fixture.effective_spelling[use.slot] == ckit::key(ckit::literal("T")));
  REQUIRE(ckit::equal(graph.token_text(graph.region_token(use, 2)), ckit::literal("X")));
  REQUIRE(graph.effective_grammarlet(effective.handle, 1).candidates == 1);
  REQUIRE(graph.grammarlet(use, 1).candidates == 3);
  REQUIRE(graph.fact(use, selected).value.words[0] == 12);
  auto stable_fact = graph.fact(stable, stable_result).version;
  auto stable_calls = fixture.calls[stable.slot];
  ckit::delta old;
  REQUIRE(graph.prepare(semantic_index, use, old) == ckit::result::ok);
  auto provider = find_region(graph, "definition");
  auto original = graph.region_token(provider, 2).source;
  REQUIRE(graph.replace(original.begin, original.end - original.begin, ckit::literal("U")) ==
          ckit::result::ok);
  REQUIRE(graph.contains(use));
  REQUIRE(!graph.contains(effective.handle));
  REQUIRE(!graph.effective(use).present && !graph.fact(use, selected).present);
  REQUIRE(graph.commit(old) == ckit::result::stale);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  auto replacement = graph.effective(use);
  REQUIRE(replacement.present && replacement.handle != effective.handle);
  REQUIRE(fixture.effective_spelling[use.slot] == ckit::key(ckit::literal("U")));
  REQUIRE(graph.effective_grammarlet(replacement.handle, 1).candidates == 1);
  REQUIRE(graph.fact(use, selected).value.words[0] == 12);
  REQUIRE(graph.fact(stable, stable_result).version == stable_fact);
  REQUIRE(fixture.calls[stable.slot] == stable_calls);
  REQUIRE(ckit::equal(graph.token_text(graph.region_token(use, 2)), ckit::literal("X")));
  return fixture.effective_spelling[use.slot] ^ graph.fact(use, selected).value.words[0];
}

void test_effective_stream_identity_and_invalidation() noexcept {
  REQUIRE(effective_grammar_roundtrip(1) == effective_grammar_roundtrip(4));
  puts("grammar: raw/effective spelling, versioned targets and projection-edit invalidation at P1/P4");
}

// These controls do not implement another precedence parser. The callback only
// reads one decimal operand (or explicitly delegates parentheses), and the
// expected reduction sequences below are small, manually specified trees.
struct binary_trace {
  uint16_t action{};
  uint32_t syntax{};
  grammar::token_range range{};
  uint64_t lhs{}, rhs{}, result{};
};

struct binary_fixture {
  grammar::token_view const* tokens{};
  size_t count{}, token_calls{}, operand_calls{}, reduce_calls{}, guard_calls{}, terminal_calls{};
  binary_trace traces[128]{};
  grammar::binary_syntax_description const* syntax{};
  grammar::binary_semantic_description const* semantics{};
  grammar::binary_budget* budget{};
  grammar::status operand_result{grammar::status::matched};
  grammar::status reduction_result{grammar::status::matched};
  int bad_progress{};
  bool reject_guard{}, parentheses{};
};

grammar::token_view binary_token(void const* opaque, size_t index) noexcept {
  auto& fixture = *static_cast<binary_fixture*>(const_cast<void*>(opaque));
  REQUIRE(index < fixture.count);
  ++fixture.token_calls;
  return fixture.tokens[index];
}

grammar::token_stream binary_stream(binary_fixture& fixture) noexcept {
  return {&fixture, fixture.count, binary_token};
}

grammar::binary_callbacks binary_callbacks(binary_fixture&) noexcept;

grammar::status binary_operand(void* opaque, grammar::token_stream const& input,
                               size_t& cursor, size_t end, uint64_t& output) noexcept {
  auto& fixture = *static_cast<binary_fixture*>(opaque);
  ++fixture.operand_calls;
  REQUIRE(input.count == end); // The engine fences callbacks at the parse end.
  output = 999999; // Failed callback writes must not leak to the caller result.
  if (fixture.operand_result != grammar::status::matched) return fixture.operand_result;
  if (fixture.bad_progress) {
    if (fixture.bad_progress == 1) return grammar::status::matched;
    if (fixture.bad_progress == 2) cursor = end + 1;
    if (fixture.bad_progress == 3) --cursor;
    return grammar::status::matched;
  }
  if (cursor == end) return grammar::status::need_input;
  auto const current = input.at(input.user, cursor);
  if (fixture.parentheses && ckit::equal(current.text, ckit::literal("("))) {
    ++cursor;
    auto const result = grammar::parse_binary(*fixture.syntax, *fixture.semantics,
        input, cursor, end, output, binary_callbacks(fixture), *fixture.budget);
    if (result != grammar::status::matched) return result;
    if (cursor == end || !ckit::equal(input.at(input.user, cursor).text, ckit::literal(")")))
      return grammar::status::need_input;
    ++cursor;
    return grammar::status::matched;
  }
  if (current.kind != ckit::token_kind::integer || current.text.size != 1 ||
      current.text.data[0] < '0' || current.text.data[0] > '9')
    return grammar::status::no_match;
  output = uint64_t(current.text.data[0] - '0');
  ++cursor;
  return grammar::status::matched;
}

grammar::status binary_reduce(void* opaque, uint16_t action, uint32_t syntax,
    grammar::token_range range, uint64_t lhs, uint64_t rhs, uint64_t& output) noexcept {
  auto& fixture = *static_cast<binary_fixture*>(opaque);
  REQUIRE(fixture.reduce_calls < 128);
  switch (action) {
    case 0: output = lhs + rhs; break;
    case 1: output = lhs - rhs; break;
    case 2: output = lhs * rhs; break;
    case 3: output = lhs << rhs; break;
    default: output = 1000 + action; break;
  }
  fixture.traces[fixture.reduce_calls++] = {action, syntax, range, lhs, rhs, output};
  return fixture.reduction_result;
}

bool binary_guard(void* opaque, grammar::token_stream const&, size_t, size_t) noexcept {
  auto& fixture = *static_cast<binary_fixture*>(opaque);
  ++fixture.guard_calls;
  return !fixture.reject_guard;
}

bool binary_terminal(void const* opaque, uint16_t id,
                     grammar::token_stream const& input, size_t index) noexcept {
  auto& fixture = *static_cast<binary_fixture*>(const_cast<void*>(opaque));
  REQUIRE(id == 0 && index < input.count);
  ++fixture.terminal_calls;
  // Model a lexical adjacency/group check without making a grouping decision.
  return index + 1 < input.count && input.at(input.user, index + 1).kind != ckit::token_kind::newline;
}

grammar::binary_callbacks binary_callbacks(binary_fixture& fixture) noexcept {
  return {binary_operand, binary_reduce, binary_guard,
          {binary_terminal, &fixture, 1}, &fixture, 64};
}

void require_trace(binary_fixture const& fixture, size_t index, uint16_t action,
                   uint32_t syntax, size_t begin, size_t end,
                   uint64_t lhs, uint64_t rhs, uint64_t result) noexcept {
  REQUIRE(index < fixture.reduce_calls);
  auto const& trace = fixture.traces[index];
  REQUIRE(trace.action == action && trace.syntax == syntax);
  REQUIRE(trace.range.begin == begin && trace.range.end == end && trace.range.present);
  REQUIRE(trace.lhs == lhs && trace.rhs == rhs && trace.result == result);
}

void test_binary_tables_drive_grouping_and_semantics() noexcept {
  grammar::atom atoms[]{literal("+"), literal("*"), literal("-")};
  grammar::binary_operator operators[]{
      {10, atoms, 1, 10, grammar::associativity::left},
      {20, atoms + 1, 1, 20, grammar::associativity::left},
      {30, atoms + 2, 1, 10, grammar::associativity::left}};
  grammar::binary_semantic_binding bindings[]{{10, 0}, {20, 2}, {30, 1}};
  grammar::binary_syntax_description syntax{operators, 3};
  grammar::binary_semantic_description semantics{bindings, 3};
  grammar::token_view tokens[]{token(ckit::token_kind::integer, "2"),
      token(ckit::token_kind::punctuation, "+"), token(ckit::token_kind::integer, "3"),
      token(ckit::token_kind::punctuation, "*"), token(ckit::token_kind::integer, "4")};
  binary_fixture fixture{tokens, 5};
  grammar::binary_budget budget{};
  size_t cursor{};
  uint64_t output{700};
  auto parse = [&]() noexcept {
    return grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor,
        fixture.count, output, binary_callbacks(fixture), budget);
  };
  REQUIRE(parse() == grammar::status::matched);
  REQUIRE(cursor == 5 && output == 14 && fixture.reduce_calls == 2);
  require_trace(fixture, 0, 2, 20, 3, 4, 3, 4, 12);
  require_trace(fixture, 1, 0, 10, 1, 2, 2, 12, 14);

  // Change only syntax table precedence, leaving tokens and native code alone.
  operators[0].precedence = 30;
  fixture = {tokens, 5}; budget = {}; cursor = 0; output = 700;
  REQUIRE(parse() == grammar::status::matched);
  REQUIRE(output == 20 && fixture.reduce_calls == 2);
  require_trace(fixture, 0, 0, 10, 1, 2, 2, 3, 5);
  require_trace(fixture, 1, 2, 20, 3, 4, 5, 4, 20);

  tokens[0] = token(ckit::token_kind::integer, "9");
  tokens[1] = tokens[3] = token(ckit::token_kind::punctuation, "-");
  tokens[2] = token(ckit::token_kind::integer, "4");
  tokens[4] = token(ckit::token_kind::integer, "2");
  fixture = {tokens, 5}; budget = {}; cursor = 0;
  REQUIRE(parse() == grammar::status::matched && output == 3);
  require_trace(fixture, 0, 1, 30, 1, 2, 9, 4, 5);
  require_trace(fixture, 1, 1, 30, 3, 4, 5, 2, 3);
  // The same reduction handler now gets a different manually expected tree.
  operators[2].association = grammar::associativity::right;
  fixture = {tokens, 5}; budget = {}; cursor = 0;
  REQUIRE(parse() == grammar::status::matched && output == 7);
  require_trace(fixture, 0, 1, 30, 3, 4, 4, 2, 2);
  require_trace(fixture, 1, 1, 30, 1, 2, 9, 2, 7);

  // Change ONLY the separate semantic binding: '+' now selects multiplication.
  tokens[0] = token(ckit::token_kind::integer, "2");
  tokens[1] = token(ckit::token_kind::punctuation, "+");
  tokens[2] = token(ckit::token_kind::integer, "3");
  bindings[0].native_action = 2;
  fixture = {tokens, 3}; budget = {}; cursor = 0;
  REQUIRE(parse() == grammar::status::matched && cursor == 3 && output == 6);
  REQUIRE(fixture.reduce_calls == 1);
  require_trace(fixture, 0, 2, 10, 1, 2, 2, 3, 6);
  REQUIRE(budget.depth == 0 && budget.steps > 0);
  puts("grammar: binary syntax precedence/associativity and independent semantic bindings drive manual trees");
}

void test_binary_longest_lexical_match_and_ranges() noexcept {
  grammar::atom plus[]{literal("+")}, less[]{literal("<")}, shift[]{literal("<"), literal("<")};
  grammar::binary_operator operators[]{
      {1, plus, 1, 20, grammar::associativity::left},
      {2, less, 1, 40, grammar::associativity::left},
      {3, shift, 2, 10, grammar::associativity::left}};
  grammar::binary_semantic_binding bindings[]{{1, 0}, {2, 40}, {3, 3}};
  grammar::binary_syntax_description syntax{operators, 3};
  grammar::binary_semantic_description semantics{bindings, 3};
  grammar::token_view tokens[]{token(ckit::token_kind::punctuation, "["),
      token(ckit::token_kind::integer, "2"), token(ckit::token_kind::punctuation, "+"),
      token(ckit::token_kind::integer, "3"), token(ckit::token_kind::punctuation, "<"),
      token(ckit::token_kind::punctuation, "<"), token(ckit::token_kind::integer, "1"),
      token(ckit::token_kind::punctuation, ";"), token(ckit::token_kind::integer, "9")};
  binary_fixture fixture{tokens, 9};
  grammar::binary_budget budget{};
  size_t cursor{1}; uint64_t output{700};
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 8,
      output, binary_callbacks(fixture), budget) == grammar::status::matched);
  REQUIRE(cursor == 7 && output == 10 && fixture.reduce_calls == 2);
  // The low-precedence '<<' stops the '+' RHS; high-precedence '<' is NEVER used.
  require_trace(fixture, 0, 0, 1, 2, 3, 2, 3, 5);
  require_trace(fixture, 1, 3, 3, 4, 6, 5, 1, 10);

  // Equal lexical width ties are authored-order, not semantic ID or precedence.
  operators[2] = {3, less, 1, 50, grammar::associativity::right};
  tokens[5] = token(ckit::token_kind::integer, "1");
  fixture = {tokens, 6}; cursor = 3; output = 700; budget = {};
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 6,
      output, binary_callbacks(fixture), budget) == grammar::status::matched);
  REQUIRE(cursor == 6 && output == 1040 && fixture.reduce_calls == 1);
  require_trace(fixture, 0, 40, 2, 4, 5, 3, 1, 1040);

  // A pure native lexical predicate distinguishes adjacent from separated
  // punctuation. A newline models the rejected adjacency/group boundary.
  grammar::atom guarded[]{literal("<"), literal("<")};
  grammar::atom guard{}; guard.kind = grammar::atom_kind::native_terminal;
  guard.lookahead = true; guard.terminal = 0;
  grammar::atom adjacent[]{guard, guarded[0], guarded[1]};
  operators[0] = {1, adjacent, 3, 10, grammar::associativity::left};
  syntax.count = semantics.count = 1; bindings[0].native_action = 3;
  grammar::token_view pair[]{token(ckit::token_kind::integer, "2"),
      token(ckit::token_kind::punctuation, "<"), token(ckit::token_kind::punctuation, "<"),
      token(ckit::token_kind::integer, "1")};
  fixture = {pair, 4}; cursor = 0; budget = {};
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 4,
      output, binary_callbacks(fixture), budget) == grammar::status::matched);
  REQUIRE(output == 4 && cursor == 4 && fixture.terminal_calls > 0);
  pair[2].kind = ckit::token_kind::newline;
  fixture = {pair, 4}; cursor = 0; budget = {};
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 4,
      output, binary_callbacks(fixture), budget) == grammar::status::matched);
  REQUIRE(cursor == 1 && output == 2 && fixture.reduce_calls == 0);

  fixture = {pair, 4}; fixture.reject_guard = true;
  cursor = 0; output = 700; budget = {};
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 4,
      output, binary_callbacks(fixture), budget) == grammar::status::native_error);
  REQUIRE(cursor == 0 && output == 700 && fixture.operand_calls == 1 && fixture.reduce_calls == 0);
  REQUIRE(fixture.guard_calls == 1); // Callback observation is intentionally not rolled back.

  // A viable two-token operator prefix runs out at the supplied fence, even
  // though the underlying fixture has another token beyond that fence.
  operators[0] = {1, shift, 2, 10, grammar::associativity::left};
  pair[2] = token(ckit::token_kind::punctuation, "<");
  fixture = {pair, 4}; cursor = 0; output = 700; budget = {};
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 2,
      output, binary_callbacks(fixture), budget) == grammar::status::need_input);
  REQUIRE(cursor == 0 && output == 700 && fixture.operand_calls == 1 && fixture.reduce_calls == 0);
  puts("grammar: longest lexeme before precedence, ties, lexical guards and absolute fenced ranges");
}

void test_binary_sixteen_operator_catalogue() noexcept {
  // Spellings and expected binding IDs are enumerated, not derived by another
  // parser. Reversed semantic-table order also checks that IDs, not positions,
  // connect the independently authored syntax and semantic descriptions.
  char const* spellings[16][2]{
      {"*", nullptr}, {"/", nullptr}, {"%", nullptr}, {"+", nullptr}, {"-", nullptr},
      {"<", "<"}, {">", ">"}, {"<", nullptr}, {"<", "="}, {">", nullptr},
      {">", "="}, {"=", "="}, {"!", "="}, {"&", nullptr}, {"^", nullptr}, {"|", nullptr}};
  grammar::atom atoms[32]{};
  grammar::binary_operator operators[16]{};
  grammar::binary_semantic_binding bindings[16]{};
  size_t count{};
  for (size_t i = 0; i < 16; ++i) {
    auto const begin = count;
    atoms[count++] = literal(spellings[i][0]);
    if (spellings[i][1]) atoms[count++] = literal(spellings[i][1]);
    operators[i] = {uint32_t(100 + i), atoms + begin, count - begin,
                    uint16_t(10 + i), grammar::associativity::left};
    bindings[15 - i] = {uint32_t(100 + i), uint16_t(8 + i)};
  }
  grammar::binary_syntax_description syntax{operators, 16};
  grammar::binary_semantic_description semantics{bindings, 16};
  for (size_t i = 0; i < 16; ++i) {
    grammar::token_view tokens[4]{token(ckit::token_kind::integer, "6"),
        token(ckit::token_kind::punctuation, spellings[i][0])};
    auto const width = spellings[i][1] ? size_t{2} : size_t{1};
    if (width == 2) tokens[2] = token(ckit::token_kind::punctuation, spellings[i][1]);
    tokens[width + 1] = token(ckit::token_kind::integer, "2");
    binary_fixture fixture{tokens, width + 2};
    grammar::binary_budget budget{};
    size_t cursor{}; uint64_t output{700};
    REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor,
        fixture.count, output, binary_callbacks(fixture), budget) == grammar::status::matched);
    REQUIRE(cursor == fixture.count && output == 1008 + i && fixture.reduce_calls == 1);
    require_trace(fixture, 0, uint16_t(8 + i), uint32_t(100 + i), 1, width + 1,
                  6, 2, 1008 + i);
  }
  puts("grammar: all sixteen operator spellings and independently reordered semantic bindings");
}

void test_binary_operator_bound_is_independent_of_operand_alternatives() noexcept {
  REQUIRE(grammar::max_binary_operators==32&&grammar::max_alternatives==16);
  char spellings[33][4]{};grammar::atom atoms[33]{};
  grammar::binary_operator operators[33]{};grammar::binary_semantic_binding bindings[33]{};
  for(size_t i=0;i<33;++i){REQUIRE(snprintf(spellings[i],sizeof spellings[i],"o%02u",unsigned(i))==3);
    atoms[i]=literal(spellings[i]);operators[i]={uint32_t(100+i),atoms+i,1,1,grammar::associativity::left};
    bindings[i]={uint32_t(100+i),uint16_t(8+i)};}
  // Reverse all admitted semantic entries; the final lexical operator still
  // selects its described action rather than the binding-array position.
  for(size_t i=0;i<16;++i){const auto tmp=bindings[i];bindings[i]=bindings[31-i];bindings[31-i]=tmp;}
  grammar::binary_syntax_description syntax{operators,32};grammar::binary_semantic_description semantics{bindings,32};
  for(size_t i=0;i<32;++i){grammar::token_view tokens[]{token(ckit::token_kind::integer,"2"),
      token(ckit::token_kind::identifier,spellings[i]),token(ckit::token_kind::integer,"3")};
    binary_fixture f{tokens,3};grammar::binary_budget budget{};size_t cursor{};uint64_t output=777;
    REQUIRE(grammar::parse_binary(syntax,semantics,binary_stream(f),cursor,3,output,binary_callbacks(f),budget)==grammar::status::matched&&cursor==3&&output==1008+i);
    REQUIRE(f.operand_calls==2&&f.reduce_calls==1&&!budget.depth);require_trace(f,0,uint16_t(8+i),uint32_t(100+i),1,2,2,3,1008+i);}
  grammar::token_view tokens[]{token(ckit::token_kind::integer,"2")};binary_fixture f{tokens,1};
  grammar::binary_budget budget{};size_t cursor{};uint64_t output=777;syntax.count=semantics.count=33;
  REQUIRE(grammar::parse_binary(syntax,semantics,binary_stream(f),cursor,1,output,binary_callbacks(f),budget)==grammar::status::invalid&&cursor==0&&output==777&&!budget.steps&&!budget.depth&&!f.token_calls&&!f.operand_calls&&!f.reduce_calls&&!f.guard_calls&&!f.terminal_calls);
  // All33 operators have one atom, so the unchanged64-atom cap cannot explain
  // the rejection. Operand composition retains its separate16-head limit.
  syntax.count=semantics.count=32;grammar::atom integer{};integer.kind=grammar::atom_kind::token_kind;integer.token=ckit::token_kind::integer;
  grammar::production heads[17]{};grammar::operand_binding leaves[17]{};
  for(size_t i=0;i<17;++i){heads[i]={uint32_t(i+1),uint64_t{1}<<i,&integer,1};
    leaves[i]={grammar::operand_phase::primary,uint32_t(i+1),grammar::operand_form::atom,grammar::no_native,0,nullptr};}
  grammar::clause route{};route.native_action=15;
  grammar::operand_syntax_description operands{{nullptr,0,false},{heads,16,false}};
  grammar::operand_semantic_description meanings{&route,1,leaves,16};grammar::expression_callbacks callbacks{};
  callbacks.leaf=[](void* opaque,uint16_t action,uint32_t id,grammar::token_range head,uint64_t before,uint64_t child,uint64_t& value) noexcept {
    auto& observed=*static_cast<binary_fixture*>(opaque);REQUIRE(!action&&id==16&&head.present&&!head.begin&&head.end==1&&!before&&!child);
    ++observed.operand_calls;value=2;return grammar::status::matched;};
  callbacks.reduce=binary_reduce;callbacks.user=&f;callbacks.leaf_action_count=1;callbacks.binary_action_count=64;
  f={tokens,1};budget={};cursor=0;output=777;
  REQUIRE(grammar::parse_expression(syntax,semantics,operands,meanings,binary_stream(f),cursor,1,output,callbacks,budget)==grammar::status::matched&&cursor==1&&output==2&&f.operand_calls==1&&!f.reduce_calls&&!budget.depth);
  operands.primaries.count=meanings.binding_count=17;route.native_action=16;f={tokens,1};budget={};cursor=0;output=777;
  REQUIRE(grammar::parse_expression(syntax,semantics,operands,meanings,binary_stream(f),cursor,1,output,callbacks,budget)==grammar::status::invalid&&!cursor&&output==777&&!budget.steps&&!budget.depth&&!f.token_calls&&!f.operand_calls&&!f.reduce_calls);
  puts("grammar: all32 operators independently routed,33 rejected before reads; operand16 admitted/17 rejected with binary32");
}

void test_binary_preflight_limits_and_callback_contracts() noexcept {
  grammar::token_view tokens[]{token(ckit::token_kind::integer, "2"),
      token(ckit::token_kind::punctuation, "+"), token(ckit::token_kind::integer, "3")};
  grammar::atom atoms[65]{};
  grammar::binary_operator operators[17]{};
  grammar::binary_semantic_binding bindings[17]{};
  for (size_t i = 0; i < 65; ++i) { atoms[i] = literal("+"); atoms[i].lookahead = i % 4 != 3; }
  for (size_t i = 0; i < 17; ++i) {
    operators[i] = {uint32_t(i), atoms + (i % 16) * 4, 4, 10, grammar::associativity::left};
    bindings[i] = {uint32_t(i), 0};
  }
  grammar::binary_syntax_description syntax{operators, 16};
  grammar::binary_semantic_description semantics{bindings, 16};
  binary_fixture fixture{tokens, 3};
  grammar::binary_budget budget{};
  size_t cursor{}; uint64_t output{700};
  auto parse = [&]() noexcept {
    return grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 3,
        output, binary_callbacks(fixture), budget);
  };
  REQUIRE(parse() == grammar::status::matched && cursor == 3 && output == 5);
  REQUIRE(fixture.reduce_calls == 1); // Exact16 operators/64 atoms, tie chooses ID0.
  require_trace(fixture, 0, 0, 0, 1, 2, 2, 3, 5);
  auto invalid = [&]() noexcept {
    fixture = {tokens, 3}; budget = {}; cursor = 0; output = 700;
    REQUIRE(parse() == grammar::status::invalid);
    REQUIRE(cursor == 0 && output == 700 && budget.depth == 0 && budget.steps == 0);
    REQUIRE(fixture.token_calls == 0 && fixture.operand_calls == 0 && fixture.reduce_calls == 0);
    REQUIRE(fixture.guard_calls == 0 && fixture.terminal_calls == 0);
  };
  syntax.count = semantics.count = 17; invalid(); // 17*4 atoms exceeds64, even with binary32.
  syntax.count = semantics.count = 16;
  operators[15].count = 5; invalid(); operators[15].count = 4;
  operators[15].id = operators[0].id; invalid(); operators[15].id = 15;
  operators[15].precedence = 0; invalid(); operators[15].precedence = 10;
  operators[15].association = static_cast<grammar::associativity>(255); invalid();
  operators[15].association = grammar::associativity::left;
  operators[15].atoms = nullptr; invalid(); operators[15].atoms = atoms + 60;
  atoms[63].kind = grammar::atom_kind::remainder; invalid(); atoms[63] = literal("+");
  atoms[63].lookahead = true; invalid(); atoms[63].lookahead = false;
  atoms[63].kind = static_cast<grammar::atom_kind>(255); invalid(); atoms[63] = literal("+");
  atoms[63].capture = 0; invalid(); atoms[63] = literal("+");
  atoms[63].token = static_cast<ckit::token_kind>(255); invalid(); atoms[63] = literal("+");
  atoms[63].literal = {nullptr, 1}; invalid(); atoms[63] = literal("+");
  atoms[63].kind = grammar::atom_kind::native_terminal; atoms[63].terminal = 1;
  invalid(); atoms[63] = literal("+");
  bindings[15].operator_id = 900; invalid(); bindings[15].operator_id = 15;
  bindings[15].operator_id = 0; invalid(); bindings[15].operator_id = 15;
  bindings[15].native_action = 64; invalid(); bindings[15].native_action = 0;
  bindings[15].native_action = grammar::no_native; invalid(); bindings[15].native_action = 0;
  semantics.count = 15; invalid(); semantics.count = 16;
  semantics.bindings = nullptr; invalid(); semantics.bindings = bindings;
  syntax.operators = nullptr; invalid(); syntax.operators = operators;
  syntax.count = semantics.count = 0; invalid(); syntax.count = semantics.count = 16;

  // A tiny grammar makes exact work accounting auditable without reproducing
  // the driver's expression algorithm: one frame and one operand callback.
  syntax.count = semantics.count = 1;
  operators[0] = {0, atoms, 1, 10, grammar::associativity::left};
  atoms[0].lookahead = false;
  fixture = {tokens, 1}; cursor = 0; output = 700; budget = {};
  budget.maximum_steps = 2;
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 1,
      output, binary_callbacks(fixture), budget) == grammar::status::matched);
  REQUIRE(cursor == 1 && output == 2 && budget.steps == 2 && budget.depth == 0);
  fixture = {tokens, 1}; cursor = 0; output = 700; budget = {};
  budget.depth = 5; budget.maximum_depth = 6; budget.steps = 3;
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 1,
      output, binary_callbacks(fixture), budget) == grammar::status::matched);
  REQUIRE(cursor == 1 && output == 2 && budget.steps == 5 && budget.depth == 5);
  fixture = {tokens, 1}; cursor = 0; output = 700; budget = {};
  budget.maximum_steps = 1;
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 1,
      output, binary_callbacks(fixture), budget) == grammar::status::exhausted);
  REQUIRE(cursor == 0 && output == 700 && fixture.operand_calls == 0 && budget.steps == 1);
  fixture = {tokens, 1}; cursor = 0; output = 700; budget = {};
  budget.maximum_steps = 0;
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 1,
      output, binary_callbacks(fixture), budget) == grammar::status::exhausted);
  REQUIRE(cursor == 0 && output == 700 && fixture.operand_calls == 0 && budget.steps == 0);
  fixture = {tokens, 3}; cursor = 0; output = 700; budget = {};
  budget.maximum_steps = 1048577;
  REQUIRE(parse() == grammar::status::invalid && fixture.operand_calls == 0 && output == 700);
  budget = {}; budget.maximum_depth = 257;
  REQUIRE(parse() == grammar::status::invalid && fixture.operand_calls == 0 && output == 700);
  budget = {}; budget.maximum_steps = 1; budget.steps = 2;
  REQUIRE(parse() == grammar::status::invalid && fixture.operand_calls == 0 && output == 700);
  budget = {}; budget.maximum_depth = 1; budget.depth = 2;
  REQUIRE(parse() == grammar::status::invalid && fixture.operand_calls == 0 && output == 700);

  // Failures preserve scalar/cursor but deliberately retain callback traces.
  grammar::status statuses[]{grammar::status::blocked, grammar::status::need_input,
      grammar::status::no_match, grammar::status::native_error, grammar::status::exhausted};
  for (auto status : statuses) {
    fixture = {tokens, 3}; fixture.operand_result = status;
    cursor = 0; output = 700; budget = {};
    REQUIRE(parse() == status);
    REQUIRE(cursor == 0 && output == 700 && fixture.operand_calls == 1 && budget.depth == 0);
    fixture = {tokens, 3}; fixture.reduction_result = status;
    cursor = 0; output = 700; budget = {};
    REQUIRE(parse() == status);
    REQUIRE(cursor == 0 && output == 700 && fixture.operand_calls == 2 && fixture.reduce_calls == 1);
    REQUIRE(budget.depth == 0 && budget.steps > 0);
  }
  for (int mode = 1; mode <= 3; ++mode) {
    fixture = {tokens, 3}; fixture.bad_progress = mode;
    cursor = 0; output = 700; budget = {};
    REQUIRE(parse() == grammar::status::invalid);
    REQUIRE(cursor == 0 && output == 700 && fixture.operand_calls == 1 && budget.depth == 0);
  }
  fixture = {tokens, 3}; fixture.operand_result = static_cast<grammar::status>(255);
  cursor = 0; output = 700; budget = {};
  REQUIRE(parse() == grammar::status::invalid && output == 700 && cursor == 0);
  fixture = {tokens, 3}; fixture.reduction_result = static_cast<grammar::status>(255);
  cursor = 0; output = 700; budget = {};
  REQUIRE(parse() == grammar::status::invalid && fixture.reduce_calls == 1 && output == 700 && cursor == 0);
  fixture = {tokens, 3}; cursor = 4; output = 700; budget = {};
  REQUIRE(parse() == grammar::status::invalid && cursor == 4 && output == 700);
  REQUIRE(fixture.operand_calls == 0 && fixture.token_calls == 0);
  fixture = {tokens, 3}; cursor = 0; output = 700; budget = {};
  auto callbacks = binary_callbacks(fixture); callbacks.operand = nullptr;
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 3,
      output, callbacks, budget) == grammar::status::invalid);
  REQUIRE(fixture.operand_calls == 0 && fixture.token_calls == 0);
  callbacks = binary_callbacks(fixture); callbacks.reduce = nullptr;
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 3,
      output, callbacks, budget) == grammar::status::invalid);
  auto input = binary_stream(fixture); input.at = nullptr;
  REQUIRE(grammar::parse_binary(syntax, semantics, input, cursor, 3,
      output, binary_callbacks(fixture), budget) == grammar::status::invalid);
  REQUIRE(fixture.operand_calls == 0 && fixture.token_calls == 0 && output == 700);
  fixture = {tokens, 3}; cursor = 0; output = 700; budget = {};
  tokens[1].kind = static_cast<ckit::token_kind>(255);
  REQUIRE(parse() == grammar::status::invalid && cursor == 0 && output == 700);
  REQUIRE(fixture.operand_calls == 1 && fixture.reduce_calls == 0 && budget.depth == 0);
  tokens[1].kind = ckit::token_kind::punctuation;
  puts("grammar: complete binary preflight, exact operator/atom/work bounds, failure staging and callback progress");
}

void test_binary_shared_parenthesis_budget() noexcept {
  grammar::atom plus = literal("+");
  grammar::binary_operator op{7, &plus, 1, 10, grammar::associativity::left};
  grammar::binary_semantic_binding binding{7, 0};
  grammar::binary_syntax_description syntax{&op, 1};
  grammar::binary_semantic_description semantics{&binding, 1};
  grammar::token_view tokens[]{token(ckit::token_kind::punctuation, "("),
      token(ckit::token_kind::integer, "2"), token(ckit::token_kind::punctuation, ")")};
  binary_fixture fixture{tokens, 3};
  grammar::binary_budget budget{};
  auto prepare = [&]() noexcept {
    fixture = {tokens, 3}; fixture.parentheses = true;
    fixture.syntax = &syntax; fixture.semantics = &semantics; fixture.budget = &budget;
    budget = {};
  };
  prepare(); budget.maximum_depth = 2;
  size_t cursor{}; uint64_t output{700};
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 3,
      output, binary_callbacks(fixture), budget) == grammar::status::matched);
  REQUIRE(cursor == 3 && output == 2 && fixture.operand_calls == 2 && budget.depth == 0);
  auto const used = budget.steps;
  REQUIRE(used > 2);
  prepare(); budget.maximum_depth = 1; cursor = 0; output = 700;
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 3,
      output, binary_callbacks(fixture), budget) == grammar::status::exhausted);
  REQUIRE(cursor == 0 && output == 700 && fixture.operand_calls == 1 && budget.depth == 0);
  prepare(); budget.maximum_steps = used; cursor = 0; output = 700;
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 3,
      output, binary_callbacks(fixture), budget) == grammar::status::matched);
  REQUIRE(budget.steps == used && output == 2);
  prepare(); budget.maximum_steps = used - 1; cursor = 0; output = 700;
  REQUIRE(grammar::parse_binary(syntax, semantics, binary_stream(fixture), cursor, 3,
      output, binary_callbacks(fixture), budget) == grammar::status::exhausted);
  REQUIRE(cursor == 0 && output == 700 && budget.depth == 0 && budget.steps == used - 1);
  puts("grammar: parenthesis callback reentry shares exact work/depth budget and restores active depth");
}

// A kernel integration, not a third consumer language: described captures feed
// a separate semantic clause, whose staged leaf uses the SAME binary engine.
// The source terminator is framing; native callbacks neither choose grouping
// nor parse an already selected syntax alternative behind the descriptions.
constexpr uint64_t integrated_syntax = 7501, integrated_enabled = 7502,
                   integrated_result = 7503, integrated_stable = 7504;

struct integrated_fixture {
  grammar::syntax_description syntax{};
  grammar::semantic_description semantics{};
  grammar::binary_syntax_description binary_syntax{};
  grammar::binary_semantic_description binary_semantics{};
  grammar::status syntax_status[32]{}, semantic_status[32]{};
  size_t calls[32]{}, native_calls[32]{};
  bool native_error{};
};

grammar::status integrated_operand(void* opaque, grammar::token_stream const& input,
    size_t& cursor, size_t end, uint64_t& output) noexcept {
  auto& context = *static_cast<ckit::context*>(opaque);
  if (cursor == end) return grammar::status::need_input;
  auto current = input.at(input.user, cursor);
  if (current.kind == ckit::token_kind::identifier) {
    auto support = context.read({}, ckit::key(current.text));
    if (!support.present) return grammar::status::blocked;
    output = support.value.words[0] != 0;
  } else if (current.kind == ckit::token_kind::integer &&
             (ckit::equal(current.text, ckit::literal("0")) ||
              ckit::equal(current.text, ckit::literal("1")))) {
    output = current.text.data[0] == '1';
  } else return grammar::status::no_match;
  ++cursor;
  return grammar::status::matched;
}

grammar::status integrated_reduce(void*, uint16_t action, uint32_t,
    grammar::token_range, uint64_t lhs, uint64_t rhs, uint64_t& output) noexcept {
  REQUIRE(action < 2);
  output = action == 0 ? bool(lhs || rhs) : bool(lhs && rhs);
  return grammar::status::matched;
}

grammar::native_result integrated_leaf(ckit::context& context, void* opaque,
    uint16_t action, ckit::fact_value const* inputs, size_t count,
    ckit::fact_value& output, ckit::diagnostic& diagnostic) noexcept {
  auto& fixture = *static_cast<integrated_fixture*>(opaque);
  REQUIRE(action == 0 && count == 2);
  ++fixture.native_calls[context.subject().handle.slot];
  auto const& captures = inputs[0];
  REQUIRE(captures.words[1] == captures.words[0] + 1);
  output.words[1] = ckit::key(context.text(context.token_at(captures.words[0])));
  if (fixture.native_error) {
    output.words[0] = 999; // An unpublished staged value, not a partial output.
    strcpy(diagnostic.message, "integrated leaf rejected");
    return grammar::native_result::error;
  }
  grammar::token_stream input{&context, context.token_count(), raw_token_at};
  grammar::binary_callbacks callbacks{integrated_operand, integrated_reduce,
      nullptr, {}, &context, 2};
  grammar::binary_budget budget{};
  size_t cursor = captures.words[2];
  auto result = grammar::parse_binary(fixture.binary_syntax, fixture.binary_semantics,
      input, cursor, captures.words[3], output.words[0], callbacks, budget);
  if (result == grammar::status::blocked) return grammar::native_result::blocked;
  REQUIRE(result == grammar::status::matched && cursor == captures.words[3]);
  return grammar::native_result::ready;
}

void integrated_syntax_rule(ckit::context& context, ckit::delta& delta,
                            void* opaque) noexcept {
  if (ckit::equal(context.text(context.token_at(0)), ckit::literal("stable"))) {
    REQUIRE(delta.emit(integrated_stable, value(88)));
    return;
  }
  auto& fixture = *static_cast<integrated_fixture*>(opaque);
  auto slot = context.subject().handle.slot;
  REQUIRE(slot < 32 && context.token_count() > 1);
  REQUIRE(ckit::equal(context.text(context.token_at(context.token_count() - 1)),
                       ckit::literal(";")));
  grammar::token_stream input{&context, context.token_count() - 1, raw_token_at};
  grammar::syntax_matches matches{};
  fixture.syntax_status[slot] = grammar::match(fixture.syntax, input, 0,
                                               input.count, matches);
  if (fixture.syntax_status[slot] != grammar::status::matched) {
    delta.fail("integrated syntax rejected");
    return;
  }
  REQUIRE(matches.count == 1);
  auto const& match = matches.matches[0];
  REQUIRE(match.captures[0].present && match.captures[1].present);
  ckit::fact_value captures{};
  captures.words[0] = match.captures[0].begin;
  captures.words[1] = match.captures[0].end;
  captures.words[2] = match.captures[1].begin;
  captures.words[3] = match.captures[1].end;
  REQUIRE(delta.emit(integrated_syntax, captures, ckit::fact_domain::syntax));
}

void integrated_semantic_rule(ckit::context& context, ckit::delta& delta,
                              void* opaque) noexcept {
  auto& fixture = *static_cast<integrated_fixture*>(opaque);
  auto slot = context.subject().handle.slot;
  REQUIRE(slot < 32);
  ++fixture.calls[slot];
  if (ckit::equal(context.text(context.token_at(0)), ckit::literal("stable"))) return;
  grammar::input_binding inputs[]{{context.subject().handle, true}, {{}, true}};
  grammar::semantic_bindings bindings{inputs, 2,
      {grammar::target_kind::subject, 0, {}}, integrated_leaf, &fixture, 1};
  fixture.semantic_status[slot] = grammar::apply(fixture.semantics, bindings, context, delta);
}

uint64_t integrated_grammar_roundtrip(size_t workers) noexcept {
  grammar::atom header[]{literal("permit"), literal("("),
      kind(ckit::token_kind::identifier, 0), literal(")"), literal("="), remainder(1)};
  grammar::production production{101, 3, header, 6};
  grammar::requirement requirements[]{{integrated_syntax, false},
                                      {integrated_enabled, false}};
  grammar::predicate positive{1, 0, 1, 1}, negative{1, 0, 1, 0};
  grammar::clause clauses[2]{};
  clauses[0].predicates = &positive; clauses[0].count = 1;
  clauses[0].native_action = 0;
  clauses[0].emit = clauses[0].narrow = true; clauses[0].candidates = 1;
  clauses[1].predicates = &negative; clauses[1].count = 1;
  clauses[1].literal = value(22);
  clauses[1].emit = clauses[1].narrow = true; clauses[1].candidates = 2;
  grammar::atom spelling[]{literal("|"), literal("|"), literal("&"), literal("&")};
  grammar::binary_operator operators[]{
      {10, spelling, 2, 10, grammar::associativity::left},
      {20, spelling + 2, 2, 20, grammar::associativity::left}};
  grammar::binary_semantic_binding reductions[]{{10, 0}, {20, 1}};
  integrated_fixture fixture{};
  fixture.syntax = {&production, 1, true};
  fixture.semantics = {requirements, 2, clauses, 2, integrated_result};
  fixture.binary_syntax = {operators, 2};
  fixture.binary_semantics = {reductions, 2};
  ckit::graph graph{fixture_options()};
  uint32_t semantic_index{};
  REQUIRE(graph.add_rule({7510, integrated_syntax_rule, &fixture}) == ckit::result::ok);
  REQUIRE(graph.add_rule({7511, integrated_semantic_rule, &fixture}, &semantic_index) ==
          ckit::result::ok);
  REQUIRE(graph.set_source(ckit::literal("stable (N);\npermit (gate) = 1 || A && B;\n")) ==
          ckit::result::ok);
  auto owner = find_region(graph, "permit"), stable = find_region(graph, "stable");
  auto run = [&]() noexcept { REQUIRE(graph.run(workers).status == ckit::result::ok); };
  auto publish = [&](uint64_t key, uint64_t number) noexcept {
    REQUIRE(graph.publish_fact({}, key, value(number)) == ckit::result::ok);
  };
  auto check = [&](uint64_t expected, uint64_t candidates) noexcept {
    auto result = graph.fact(owner, integrated_result);
    REQUIRE(result.present && result.value.words[0] == expected);
    REQUIRE(graph.inspect(owner).candidates == candidates);
  };
  run();
  REQUIRE(fixture.semantic_status[owner.slot] == grammar::status::blocked);
  REQUIRE(fixture.native_calls[owner.slot] == 0);
  auto stable_version = graph.fact(stable, integrated_stable).version;
  auto stable_content = graph.inspect(stable).content_version;
  auto stable_calls = fixture.calls[stable.slot];
  publish(integrated_enabled, 0); run(); check(22, 2);
  REQUIRE(fixture.native_calls[owner.slot] == 0);
  ckit::delta negative_work;
  REQUIRE(graph.prepare(semantic_index, owner, negative_work) == ckit::result::ok);
  publish(integrated_enabled, 1);
  REQUIRE(graph.commit(negative_work) == ckit::result::stale);
  run();
  publish(ckit::key(ckit::literal("A")), 1); run();
  REQUIRE(fixture.semantic_status[owner.slot] == grammar::status::blocked);
  REQUIRE(!graph.fact(owner, integrated_result).present);
  REQUIRE(graph.inspect(owner).candidates == 3);
  // No evaluation shortcut: unknown B is still required for true || A && B.
  auto const key_b = ckit::key(ckit::literal("B"));
  publish(key_b, 0); run(); check(1, 1);
  REQUIRE(graph.fact(owner, integrated_result).value.words[1] ==
          ckit::key(ckit::literal("gate")));
  ckit::delta positive_work;
  REQUIRE(graph.prepare(semantic_index, owner, positive_work) == ckit::result::ok);
  REQUIRE(graph.erase_fact({}, key_b) == ckit::result::ok);
  REQUIRE(graph.commit(positive_work) == ckit::result::stale);
  run();
  REQUIRE(!graph.fact(owner, integrated_result).present);
  publish(key_b, 0); run(); check(1, 1);

  // SAME tokens/callbacks: independent syntax and semantic data change results.
  operators[0].precedence = 30;
  REQUIRE(graph.invalidate(owner) == ckit::result::ok); run(); check(0, 1);
  operators[0].precedence = 10;
  reductions[0].native_action = 1;
  REQUIRE(graph.invalidate(owner) == ckit::result::ok); run(); check(0, 1);
  reductions[0].native_action = 0;
  fixture.native_error = true;
  REQUIRE(graph.invalidate(owner) == ckit::result::ok); run();
  REQUIRE(fixture.semantic_status[owner.slot] == grammar::status::native_error);
  REQUIRE(!graph.fact(owner, integrated_result).present);
  REQUIRE(graph.inspect(owner).candidates == 3);
  REQUIRE(strcmp(graph.region_diagnostic(owner).message, "integrated leaf rejected") == 0);
  fixture.native_error = false;
  publish(integrated_enabled, 0); run(); check(22, 2);
  clauses[1].literal = value(23);
  REQUIRE(graph.invalidate(owner) == ckit::result::ok); run(); check(23, 2);
  header[0] = literal("allow");
  REQUIRE(graph.invalidate(owner) == ckit::result::ok); run();
  REQUIRE(fixture.syntax_status[owner.slot] == grammar::status::no_match);
  REQUIRE(!graph.fact(owner, integrated_result).present);
  header[0] = literal("permit");
  REQUIRE(graph.invalidate(owner) == ckit::result::ok); run(); check(23, 2);

  ckit::delta source_work;
  REQUIRE(graph.prepare(semantic_index, owner, source_work) == ckit::result::ok);
  auto last_operand = graph.region_token(owner, graph.inspect(owner).token_count - 2).source;
  REQUIRE(graph.replace(last_operand.begin, last_operand.end - last_operand.begin,
                          ckit::literal("C")) == ckit::result::ok);
  REQUIRE(graph.commit(source_work) == ckit::result::stale);
  owner = find_region(graph, "permit");
  publish(integrated_enabled, 1); run();
  REQUIRE(!graph.fact(owner, integrated_result).present);
  publish(ckit::key(ckit::literal("C")), 0); run(); check(1, 1);
  auto calls = graph.counters().rule_calls;
  auto version = graph.fact(owner, integrated_result).version;
  publish(key_b, 1); run(); // Old spelling B no longer supports this owner.
  publish(ckit::key(ckit::literal("C")), 0); run(); // Exact no-op publication.
  REQUIRE(graph.counters().rule_calls == calls);
  REQUIRE(graph.fact(owner, integrated_result).version == version);
  REQUIRE(graph.contains(stable));
  REQUIRE(graph.inspect(stable).content_version == stable_content);
  REQUIRE(graph.fact(stable, integrated_stable).version == stable_version);
  REQUIRE(fixture.calls[stable.slot] == stable_calls);
  return graph.fact(owner, integrated_result).value.words[0] ^
         graph.fact(owner, integrated_result).value.words[1] ^ ckit::key(graph.source());
}

void test_integrated_grammar_live_graph() noexcept {
  REQUIRE(integrated_grammar_roundtrip(1) == integrated_grammar_roundtrip(4));
  puts("grammar: integrated described captures/clauses/binary evaluation, late facts, stale work and P1/P4 reuse");
}

// Consumer-local recursive prefix adoption needs no new shared controller.
// Match scratch belongs to a returning helper; recipes independently describe
// seed-before-operand and combine-after-operand behavior, not syntax spellings.
constexpr uint64_t prefix_syntax = 7601, prefix_enabled = 7602,
                   prefix_result = 7603, prefix_stable = 7604;
enum class prefix_combine : uint8_t { identity, subtract, bit_xor, equal };
struct prefix_recipe { bool seeded{}; uint64_t seed{}; prefix_combine combine{}; };
struct prefix_binding { uint32_t syntax_id{}; size_t recipe{}; };
struct prefix_fixture {
  grammar::syntax_description syntax{};
  grammar::semantic_description semantics{};
  prefix_recipe const* recipes{};
  prefix_binding const* bindings{};
  size_t binding_count{};
  grammar::status status[32]{};
  size_t calls[32]{}, leaves{}, scratch_active{}, prefix_depth{}, maximum_depth{};
  uint32_t trace[64]{};
  size_t trace_count{};
};
struct prefix_head { grammar::status status{}; uint32_t id{}; size_t end{}; };

prefix_head match_prefix(prefix_fixture& fixture, grammar::token_stream const& input,
                         size_t begin, size_t end) noexcept {
  struct lifetime {
    prefix_fixture& fixture;
    explicit lifetime(prefix_fixture& value) noexcept : fixture(value) {
      REQUIRE(fixture.scratch_active++ == 0);
    }
    ~lifetime() { REQUIRE(fixture.scratch_active-- == 1); }
  } active{fixture};
  grammar::syntax_matches matches{};
  const auto status = grammar::match(fixture.syntax, input, begin, end, matches);
  if (status != grammar::status::matched) return {status, 0, begin};
  REQUIRE(matches.count == 1 && matches.matches[0].consumed == begin + 1);
  return {status, matches.matches[0].id, matches.matches[0].consumed};
}

void prefix_trace(prefix_fixture& fixture, uint32_t event) noexcept {
  REQUIRE(fixture.scratch_active == 0 && fixture.trace_count < 64);
  fixture.trace[fixture.trace_count++] = event;
}
struct prefix_evaluation {
  prefix_fixture& fixture;
  ckit::context& context;
  grammar::binary_syntax_description binary_syntax{};
  grammar::binary_semantic_description binary_semantics{};
  grammar::binary_budget budget{};
};
grammar::status prefix_operand(void*, grammar::token_stream const&, size_t&,
                               size_t, uint64_t&) noexcept;
grammar::status prefix_reduce(void* opaque, uint16_t action, uint32_t,
    grammar::token_range, uint64_t lhs, uint64_t rhs, uint64_t& output) noexcept {
  auto& evaluation = *static_cast<prefix_evaluation*>(opaque);
  REQUIRE(action == 0);
  prefix_trace(evaluation.fixture, 35);
  output = lhs + rhs; // Unsigned fixture arithmetic, not a C execution model.
  return grammar::status::matched;
}
grammar::status prefix_binary(prefix_evaluation& evaluation,
    grammar::token_stream const& input, size_t& cursor, size_t end,
    uint64_t& output) noexcept {
  const grammar::binary_callbacks callbacks{prefix_operand, prefix_reduce,
      nullptr, {}, &evaluation, 1};
  return grammar::parse_binary(evaluation.binary_syntax, evaluation.binary_semantics,
      input, cursor, end, output, callbacks, evaluation.budget);
}
grammar::status prefix_operand(void* opaque, grammar::token_stream const& input,
    size_t& cursor, size_t end, uint64_t& output) noexcept {
  auto& evaluation = *static_cast<prefix_evaluation*>(opaque);
  auto& fixture = evaluation.fixture;
  REQUIRE(fixture.scratch_active == 0 && fixture.prefix_depth < 16);
  struct depth_guard {
    prefix_fixture& fixture;
    explicit depth_guard(prefix_fixture& value) noexcept : fixture(value) {
      ++fixture.prefix_depth;
      if (fixture.maximum_depth < fixture.prefix_depth)
        fixture.maximum_depth = fixture.prefix_depth;
    }
    ~depth_guard() { --fixture.prefix_depth; }
  } depth{fixture};
  if (cursor == end) return grammar::status::need_input;
  const auto head = match_prefix(fixture, input, cursor, end);
  REQUIRE(fixture.scratch_active == 0); // The large matches buffer has returned.
  if (head.status == grammar::status::matched) {
    size_t binding{};
    while (binding < fixture.binding_count && fixture.bindings[binding].syntax_id != head.id)
      ++binding;
    REQUIRE(binding < fixture.binding_count && fixture.bindings[binding].recipe < 4);
    const auto recipe = fixture.recipes[fixture.bindings[binding].recipe];
    if (recipe.seeded) prefix_trace(fixture, recipe.seed ? 11 : 10);
    cursor = head.end;
    uint64_t operand{};
    auto status = prefix_operand(opaque, input, cursor, end, operand);
    if (status != grammar::status::matched) return status;
    prefix_trace(fixture, 31 + uint32_t(recipe.combine));
    switch (recipe.combine) {
      case prefix_combine::identity: output = operand; break;
      case prefix_combine::subtract: output = recipe.seed - operand; break;
      case prefix_combine::bit_xor: output = recipe.seed ^ operand; break;
      case prefix_combine::equal: output = recipe.seed == operand; break;
    }
    return grammar::status::matched;
  }
  if (head.status != grammar::status::no_match) return head.status;
  const auto token = input.at(input.user, cursor);
  if (ckit::equal(token.text, ckit::literal("("))) {
    ++cursor;
    auto status = prefix_binary(evaluation, input, cursor, end, output);
    if (status != grammar::status::matched) return status;
    if (cursor == end || !ckit::equal(input.at(input.user, cursor).text, ckit::literal(")")))
      return grammar::status::native_error;
    ++cursor;
    return grammar::status::matched;
  }
  if (token.kind != ckit::token_kind::identifier) return grammar::status::no_match;
  auto support = evaluation.context.read({}, ckit::key(token.text));
  if (!support.present) return grammar::status::blocked;
  prefix_trace(fixture, 20);
  output = support.value.words[0];
  ++cursor;
  return grammar::status::matched;
}
grammar::native_result prefix_leaf(ckit::context& context, void* opaque, uint16_t action,
    ckit::fact_value const* inputs, size_t count, ckit::fact_value& output,
    ckit::diagnostic& diagnostic) noexcept {
  auto& fixture = *static_cast<prefix_fixture*>(opaque);
  REQUIRE(action == 0 && count == 2);
  ++fixture.leaves; fixture.trace_count = fixture.maximum_depth = 0;
  grammar::atom plus[]{literal("+")};
  grammar::binary_operator operation{201, plus, 1, 1, grammar::associativity::left};
  grammar::binary_semantic_binding addition{201, 0};
  prefix_evaluation evaluation{fixture, context, {&operation, 1}, {&addition, 1}};
  grammar::token_stream input{&context, context.token_count(), raw_token_at};
  size_t cursor = inputs[0].words[0];
  const auto end = inputs[0].words[1];
  const auto status = prefix_binary(evaluation, input, cursor, end, output.words[0]);
  REQUIRE(fixture.scratch_active == 0 && fixture.prefix_depth == 0);
  if (status == grammar::status::blocked) return grammar::native_result::blocked;
  if (status != grammar::status::matched || cursor != end) {
    strcpy(diagnostic.message, "recursive prefix expression rejected");
    return grammar::native_result::error;
  }
  return grammar::native_result::ready;
}
void prefix_syntax_rule(ckit::context& context, ckit::delta& delta, void*) noexcept {
  if (ckit::equal(context.text(context.token_at(0)), ckit::literal("stable"))) {
    REQUIRE(delta.emit(prefix_stable, value(99))); return;
  }
  grammar::atom atoms[]{literal("prefix"), literal("="), remainder(0)};
  grammar::production production{1, 3, atoms, 3};
  grammar::token_stream input{&context, context.token_count() - 1, raw_token_at};
  grammar::syntax_matches matches{};
  REQUIRE(grammar::match({&production, 1, true}, input, 0, input.count, matches) ==
          grammar::status::matched);
  const auto range = matches.matches[0].captures[0];
  ckit::fact_value captured{}; captured.words[0] = range.begin; captured.words[1] = range.end;
  REQUIRE(delta.emit(prefix_syntax, captured, ckit::fact_domain::syntax));
}
void prefix_semantic_rule(ckit::context& context, ckit::delta& delta, void* opaque) noexcept {
  auto& fixture = *static_cast<prefix_fixture*>(opaque);
  const auto slot = context.subject().handle.slot;
  REQUIRE(slot < 32); ++fixture.calls[slot];
  if (ckit::equal(context.text(context.token_at(0)), ckit::literal("stable"))) return;
  grammar::input_binding inputs[]{{context.subject().handle, true}, {{}, true}};
  grammar::semantic_bindings bindings{inputs, 2, {grammar::target_kind::subject, 0, {}},
                                      prefix_leaf, &fixture, 1};
  fixture.status[slot] = grammar::apply(fixture.semantics, bindings, context, delta);
}

uint64_t prefix_grammar_roundtrip(size_t workers) noexcept {
  grammar::atom spellings[]{literal("+"), literal("-"), literal("~"), literal("!")};
  grammar::production productions[]{{101, 0, spellings, 1}, {102, 0, spellings + 1, 1},
      {103, 0, spellings + 2, 1}, {104, 0, spellings + 3, 1}};
  prefix_recipe recipes[]{{false, 0, prefix_combine::identity},
      {true, 0, prefix_combine::subtract}, {true, __UINT64_MAX__, prefix_combine::bit_xor},
      {true, 0, prefix_combine::equal}};
  prefix_binding bindings[]{{101, 0}, {102, 1}, {103, 2}, {104, 3}};
  grammar::requirement requirements[]{{prefix_syntax, false}, {prefix_enabled, false}};
  grammar::predicate positive{1, 0, 1, 1}, negative{1, 0, 1, 0};
  grammar::clause clauses[2]{};
  clauses[0].predicates = &positive; clauses[0].count = 1; clauses[0].native_action = 0;
  clauses[0].emit = clauses[0].narrow = true; clauses[0].candidates = 1;
  clauses[1].predicates = &negative; clauses[1].count = 1; clauses[1].literal = value(44);
  clauses[1].emit = clauses[1].narrow = true; clauses[1].candidates = 2;
  prefix_fixture fixture{};
  fixture.syntax = {productions, 4, false};
  fixture.semantics = {requirements, 2, clauses, 2, prefix_result};
  fixture.recipes = recipes; fixture.bindings = bindings; fixture.binding_count = 4;
  ckit::graph graph{fixture_options()}; uint32_t semantic_index{};
  REQUIRE(graph.add_rule({7610, prefix_syntax_rule}) == ckit::result::ok);
  REQUIRE(graph.add_rule({7611, prefix_semantic_rule, &fixture}, &semantic_index) == ckit::result::ok);
  REQUIRE(graph.set_source(ckit::literal("stable (N);\nprefix = +-~A + !B;\n")) == ckit::result::ok);
  auto owner = find_region(graph, "prefix"), stable = find_region(graph, "stable");
  auto run = [&]() noexcept { REQUIRE(graph.run(workers).status == ckit::result::ok); };
  auto publish = [&](uint64_t key, uint64_t number) noexcept {
    REQUIRE(graph.publish_fact({}, key, value(number)) == ckit::result::ok);
  };
  auto check = [&](uint64_t expected, uint64_t candidates) noexcept {
    const auto result = graph.fact(owner, prefix_result);
    REQUIRE(result.present && result.value.words[0] == expected);
    REQUIRE(graph.inspect(owner).candidates == candidates);
  };
  run(); REQUIRE(fixture.status[owner.slot] == grammar::status::blocked && fixture.leaves == 0);
  auto stable_version = graph.fact(stable, prefix_stable).version;
  auto stable_content = graph.inspect(stable).content_version;
  auto stable_calls = fixture.calls[stable.slot];
  publish(prefix_enabled, 0); run(); check(44, 2); REQUIRE(fixture.leaves == 0);
  ckit::delta negative_work;
  REQUIRE(graph.prepare(semantic_index, owner, negative_work) == ckit::result::ok);
  publish(prefix_enabled, 1); REQUIRE(graph.commit(negative_work) == ckit::result::stale); run();
  publish(ckit::key(ckit::literal("A")), 5); run();
  REQUIRE(fixture.status[owner.slot] == grammar::status::blocked);
  REQUIRE(!graph.fact(owner, prefix_result).present && graph.inspect(owner).candidates == 3);
  const auto key_b = ckit::key(ckit::literal("B")); publish(key_b, 0); run(); check(7, 1);
  // Zero, all-ones, A, XOR, subtraction, identity, zero, B, equality, addition.
  const uint32_t expected[]{10, 11, 20, 33, 32, 31, 10, 20, 34, 35};
  REQUIRE(fixture.trace_count == 10 && fixture.maximum_depth == 4);
  for (size_t i = 0; i < 10; ++i) REQUIRE(fixture.trace[i] == expected[i]);
  ckit::delta positive_work;
  REQUIRE(graph.prepare(semantic_index, owner, positive_work) == ckit::result::ok);
  REQUIRE(graph.erase_fact({}, key_b) == ckit::result::ok);
  REQUIRE(graph.commit(positive_work) == ckit::result::stale); run();
  REQUIRE(!graph.fact(owner, prefix_result).present);
  publish(key_b, 0); run(); check(7, 1);

  spellings[0] = literal("?"); // Syntax data only: existing '+' is no longer a prefix.
  REQUIRE(graph.invalidate(owner) == ckit::result::ok); run();
  REQUIRE(fixture.status[owner.slot] == grammar::status::native_error);
  REQUIRE(!graph.fact(owner, prefix_result).present && graph.inspect(owner).candidates == 3);
  spellings[0] = literal("+");
  bindings[1].recipe = 0; // Semantic binding only: '-' now uses the identity recipe.
  REQUIRE(graph.invalidate(owner) == ckit::result::ok); run(); check(__UINT64_MAX__ - 4, 1);
  bindings[1].recipe = 1;
  recipes[2].seed = 0; // Recipe data only: XOR zero instead of XOR all-ones.
  REQUIRE(graph.invalidate(owner) == ckit::result::ok); run(); check(__UINT64_MAX__ - 3, 1);
  recipes[2].seed = __UINT64_MAX__;
  REQUIRE(graph.invalidate(owner) == ckit::result::ok); run(); check(7, 1);
  ckit::delta source_work;
  REQUIRE(graph.prepare(semantic_index, owner, source_work) == ckit::result::ok);
  auto last = graph.region_token(owner, graph.inspect(owner).token_count - 2).source;
  REQUIRE(graph.replace(last.begin, last.end - last.begin, ckit::literal("C")) == ckit::result::ok);
  REQUIRE(graph.commit(source_work) == ckit::result::stale);
  owner = find_region(graph, "prefix"); run(); REQUIRE(!graph.fact(owner, prefix_result).present);
  const auto key_c = ckit::key(ckit::literal("C")); publish(key_c, 1); run(); check(6, 1);
  const auto region = graph.inspect(owner);
  REQUIRE(graph.replace(region.source.begin, region.source.end - region.source.begin,
                          ckit::literal("prefix = +-(~A + !C);")) == ckit::result::ok);
  owner = find_region(graph, "prefix"); run(); check(6, 1);
  const uint32_t grouped[]{10, 11, 20, 33, 10, 20, 34, 35, 32, 31};
  REQUIRE(fixture.trace_count == 10);
  for (size_t i = 0; i < 10; ++i) REQUIRE(fixture.trace[i] == grouped[i]);
  const auto calls = graph.counters().rule_calls, version = graph.fact(owner, prefix_result).version;
  publish(key_b, 1); run(); publish(key_c, 1); run();
  REQUIRE(graph.counters().rule_calls == calls && graph.fact(owner, prefix_result).version == version);
  REQUIRE(graph.contains(stable) && graph.inspect(stable).content_version == stable_content);
  REQUIRE(graph.fact(stable, prefix_stable).version == stable_version && fixture.calls[stable.slot] == stable_calls);
  return graph.fact(owner, prefix_result).value.words[0] ^ ckit::key(graph.source());
}
void test_recursive_prefix_grammar_live_graph() noexcept {
  REQUIRE(prefix_grammar_roundtrip(1) == prefix_grammar_roundtrip(4));
  puts("grammar: recursive prefix matches and independent seed/combine recipes, captured support, edits and P1/P4 reuse");
}

// The syntax matcher retains both group-start and cast-header interpretations.
// A separately authored semantic description, not match order or a lexical
// predicate, selects the native route only after committed type-like support.
constexpr uint64_t operand_syntax = 7701, operand_type = 7702,
                   operand_result = 7703, operand_stable = 7704;
enum operand_id : uint32_t { operand_number = 301, operand_name, operand_group, operand_cast };
struct operand_options {
  grammar::status status{};
  uint64_t candidates{};
  size_t number{}, name{}, group{}, cast{};
};
struct operand_fixture {
  grammar::syntax_description syntax{};
  grammar::semantic_description semantics{};
  grammar::status status[32]{};
  size_t calls[32]{}, leaves{}, scratch_active{}, depth{}, maximum_depth{};
};
operand_options match_operand(operand_fixture& fixture, grammar::token_stream const& input,
                               size_t begin, size_t end) noexcept {
  struct lifetime {
    operand_fixture& fixture;
    explicit lifetime(operand_fixture& value) noexcept : fixture(value) {
      REQUIRE(fixture.scratch_active++ == 0);
    }
    ~lifetime() { REQUIRE(fixture.scratch_active-- == 1); }
  } active{fixture};
  grammar::syntax_matches matches{};
  operand_options result{};
  result.status = grammar::match(fixture.syntax, input, begin, end, matches);
  if (result.status != grammar::status::matched) return result;
  for (size_t i = 0; i < matches.count; ++i) {
    const auto match = matches.matches[i];
    result.candidates |= match.candidates;
    switch (match.id) {
      case operand_number: result.number = match.consumed; break;
      case operand_name: result.name = match.consumed; break;
      case operand_group: result.group = match.consumed; break;
      case operand_cast: result.cast = match.consumed; break;
      default: failed("known operand syntax ID", __LINE__);
    }
  }
  return result; // Only compact scalar options survive this helper's frame.
}
size_t match_operand_plus(grammar::token_stream const& input, size_t begin,
                          size_t end) noexcept {
  grammar::atom plus[]{literal("+")}; grammar::production sign{1, 0, plus, 1};
  grammar::syntax_matches matches{};
  REQUIRE(grammar::match({&sign, 1, false}, input, begin, end, matches) == grammar::status::matched);
  return matches.matches[0].consumed;
}
struct operand_evaluation {
  operand_fixture& fixture;
  ckit::context& context;
  uint16_t first_recipe{}; // 0=group, 1=cast; supplied by semantic data.
  bool first{true};
  grammar::binary_syntax_description binary_syntax{};
  grammar::binary_semantic_description binary_semantics{};
  grammar::binary_budget budget{};
};
grammar::status operand_parse(void*, grammar::token_stream const&, size_t&,
                              size_t, uint64_t&) noexcept;
grammar::status operand_add(void*, uint16_t action, uint32_t, grammar::token_range,
                            uint64_t lhs, uint64_t rhs, uint64_t& output) noexcept {
  REQUIRE(action == 0); output = lhs + rhs; return grammar::status::matched;
}
grammar::status operand_binary(operand_evaluation& evaluation,
    grammar::token_stream const& input, size_t& cursor, size_t end,
    uint64_t& output) noexcept {
  const grammar::binary_callbacks callbacks{operand_parse, operand_add,
      nullptr, {}, &evaluation, 1};
  return grammar::parse_binary(evaluation.binary_syntax, evaluation.binary_semantics,
      input, cursor, end, output, callbacks, evaluation.budget);
}
grammar::status operand_parse(void* opaque, grammar::token_stream const& input,
    size_t& cursor, size_t end, uint64_t& output) noexcept {
  auto& evaluation = *static_cast<operand_evaluation*>(opaque);
  auto& fixture = evaluation.fixture;
  REQUIRE(fixture.scratch_active == 0 && fixture.depth < 8);
  struct depth_guard {
    operand_fixture& fixture;
    explicit depth_guard(operand_fixture& value) noexcept : fixture(value) {
      ++fixture.depth;
      if (fixture.maximum_depth < fixture.depth) fixture.maximum_depth = fixture.depth;
    }
    ~depth_guard() { --fixture.depth; }
  } depth{fixture};
  if (cursor == end) return grammar::status::need_input;
  const auto options = match_operand(fixture, input, cursor, end);
  REQUIRE(fixture.scratch_active == 0);
  if (options.status != grammar::status::matched) return options.status;
  const bool first = evaluation.first; evaluation.first = false;
  if (first) {
    REQUIRE(options.candidates == 3 && options.group == cursor + 1 && options.cast == cursor + 3);
    if (evaluation.first_recipe == 1) {
      cursor = options.cast;
      // The fixture's cast operand has a separately described unary-plus head;
      // its implementation recurses only AFTER that helper's scratch returns.
      cursor = match_operand_plus(input, cursor, end);
      return operand_parse(opaque, input, cursor, end, output);
    }
    REQUIRE(evaluation.first_recipe == 0);
  }
  if (options.group) {
    cursor = options.group;
    auto result = operand_binary(evaluation, input, cursor, end, output);
    if (result != grammar::status::matched) return result;
    if (cursor == end || !ckit::equal(input.at(input.user, cursor).text, ckit::literal(")")))
      return grammar::status::native_error;
    ++cursor;
    return grammar::status::matched;
  }
  const auto token = input.at(input.user, cursor);
  if (options.number) {
    REQUIRE(token.text.size == 1 && token.text.data[0] >= '0' && token.text.data[0] <= '9');
    output = uint64_t(token.text.data[0] - '0'); cursor = options.number;
    return grammar::status::matched;
  }
  REQUIRE(options.name);
  const auto support = evaluation.context.read({}, ckit::key(token.text));
  if (!support.present) return grammar::status::blocked;
  output = support.value.words[0]; cursor = options.name;
  return grammar::status::matched;
}
grammar::native_result operand_leaf(ckit::context& context, void* opaque, uint16_t action,
    ckit::fact_value const* inputs, size_t count, ckit::fact_value& output,
    ckit::diagnostic&) noexcept {
  auto& fixture = *static_cast<operand_fixture*>(opaque);
  REQUIRE(action < 2 && count == 2); ++fixture.leaves; fixture.maximum_depth = 0;
  grammar::atom plus[]{literal("+")};
  grammar::binary_operator operation{401, plus, 1, 1, grammar::associativity::left};
  grammar::binary_semantic_binding addition{401, 0};
  operand_evaluation evaluation{fixture, context, action, true, {&operation, 1}, {&addition, 1}};
  grammar::token_stream input{&context, context.token_count(), raw_token_at};
  size_t cursor = inputs[0].words[0];
  const auto end = inputs[0].words[1];
  const auto status = operand_binary(evaluation, input, cursor, end, output.words[0]);
  REQUIRE(fixture.scratch_active == 0 && fixture.depth == 0);
  if (status == grammar::status::blocked) return grammar::native_result::blocked;
  REQUIRE(status == grammar::status::matched && cursor == end && fixture.maximum_depth == 2);
  output.words[1] = action;
  return grammar::native_result::ready;
}
void operand_syntax_rule(ckit::context& context, ckit::delta& delta, void* opaque) noexcept {
  if (ckit::equal(context.text(context.token_at(0)), ckit::literal("stable"))) {
    REQUIRE(delta.emit(operand_stable, value(66))); return;
  }
  auto& fixture = *static_cast<operand_fixture*>(opaque);
  grammar::atom atoms[]{literal("choose"), literal("="), remainder(0)};
  grammar::production head{1, 0, atoms, 3};
  grammar::token_stream input{&context, context.token_count() - 1, raw_token_at};
  grammar::syntax_matches matches{};
  REQUIRE(grammar::match({&head, 1, true}, input, 0, input.count, matches) == grammar::status::matched);
  const auto range = matches.matches[0].captures[0];
  const auto options = match_operand(fixture, input, range.begin, range.end);
  REQUIRE(options.status == grammar::status::matched);
  ckit::fact_value captured{};
  captured.words[0] = range.begin; captured.words[1] = range.end; captured.words[2] = options.candidates;
  REQUIRE(delta.emit(operand_syntax, captured, ckit::fact_domain::syntax));
}
void operand_semantic_rule(ckit::context& context, ckit::delta& delta, void* opaque) noexcept {
  auto& fixture = *static_cast<operand_fixture*>(opaque);
  const auto slot = context.subject().handle.slot; REQUIRE(slot < 32); ++fixture.calls[slot];
  if (ckit::equal(context.text(context.token_at(0)), ckit::literal("stable"))) return;
  grammar::input_binding inputs[]{{context.subject().handle, true}, {{}, true}};
  grammar::semantic_bindings bindings{inputs, 2, {grammar::target_kind::subject, 0, {}}, operand_leaf, &fixture, 2};
  fixture.status[slot] = grammar::apply(fixture.semantics, bindings, context, delta);
}
uint64_t competing_operand_roundtrip(size_t workers) noexcept {
  grammar::atom number[]{kind(ckit::token_kind::integer)}, name[]{kind(ckit::token_kind::identifier)};
  grammar::atom group[]{literal("(")}, cast[]{literal("("), kind(ckit::token_kind::identifier), literal(")")};
  // Group deliberately precedes cast: authored order is NOT semantic selection.
  grammar::production productions[]{{operand_number, 4, number, 1}, {operand_name, 8, name, 1},
      {operand_group, 1, group, 1}, {operand_cast, 2, cast, 3}};
  grammar::requirement requirements[]{{operand_syntax, false}, {operand_type, false}};
  grammar::predicate positive[]{{0, 2, 3, 3}, {1, 0, 1, 1}}, negative[]{{0, 2, 3, 3}, {1, 0, 1, 0}};
  grammar::clause clauses[2]{};
  clauses[0].predicates = positive; clauses[0].count = 2; clauses[0].native_action = 1;
  clauses[0].emit = clauses[0].narrow = true; clauses[0].candidates = 2;
  clauses[1].predicates = negative; clauses[1].count = 2; clauses[1].native_action = 0;
  clauses[1].emit = clauses[1].narrow = true; clauses[1].candidates = 1;
  operand_fixture fixture{}; fixture.syntax = {productions, 4, false};
  fixture.semantics = {requirements, 2, clauses, 2, operand_result};
  ckit::graph graph{fixture_options()}; uint32_t semantic_index{};
  REQUIRE(graph.add_rule({7710, operand_syntax_rule, &fixture}) == ckit::result::ok);
  REQUIRE(graph.add_rule({7711, operand_semantic_rule, &fixture}, &semantic_index) == ckit::result::ok);
  REQUIRE(graph.set_source(ckit::literal("stable (N);\nchoose = (T) + N;\n")) == ckit::result::ok);
  auto owner = find_region(graph, "choose"), stable = find_region(graph, "stable");
  auto run = [&]() noexcept { REQUIRE(graph.run(workers).status == ckit::result::ok); };
  auto publish = [&](uint64_t key, uint64_t number) noexcept {
    REQUIRE(graph.publish_fact({}, key, value(number)) == ckit::result::ok);
  };
  auto check = [&](uint64_t expected, uint64_t route) noexcept {
    const auto result = graph.fact(owner, operand_result);
    REQUIRE(result.present && result.value.words[0] == expected && result.value.words[1] == route);
    REQUIRE(graph.inspect(owner).candidates == (route ? 2 : 1));
  };
  run(); REQUIRE(fixture.status[owner.slot] == grammar::status::blocked && fixture.leaves == 0);
  REQUIRE(graph.fact(owner, operand_syntax).value.words[2] == 3);
  const auto stable_version = graph.fact(stable, operand_stable).version;
  const auto stable_content = graph.inspect(stable).content_version, stable_calls = fixture.calls[stable.slot];
  publish(operand_type, 0); run(); REQUIRE(!graph.fact(owner, operand_result).present);
  const auto key_t = ckit::key(ckit::literal("T")), key_n = ckit::key(ckit::literal("N"));
  publish(key_t, 11); run(); REQUIRE(fixture.status[owner.slot] == grammar::status::blocked);
  REQUIRE(!graph.fact(owner, operand_result).present && graph.inspect(owner).candidates == 3);
  publish(key_n, 7); run(); check(18, 0); // Grouped value T plus N.
  ckit::delta negative_work;
  REQUIRE(graph.prepare(semantic_index, owner, negative_work) == ckit::result::ok);
  publish(operand_type, 1); REQUIRE(graph.commit(negative_work) == ckit::result::stale); run(); check(7, 1);
  cast[2] = literal("]"); // Syntax table only: retain group, remove cast alternative.
  REQUIRE(graph.invalidate(owner) == ckit::result::ok); run();
  REQUIRE(graph.fact(owner, operand_syntax).value.words[2] == 1);
  REQUIRE(fixture.status[owner.slot] == grammar::status::no_match);
  REQUIRE(!graph.fact(owner, operand_result).present && graph.inspect(owner).candidates == 3);
  cast[2] = literal(")");
  clauses[0].native_action = 0; // Binding data only: SAME positive fact now runs group recipe.
  REQUIRE(graph.invalidate(owner) == ckit::result::ok); run();
  const auto rebound = graph.fact(owner, operand_result);
  REQUIRE(rebound.present && rebound.value.words[0] == 18 && rebound.value.words[1] == 0);
  REQUIRE(graph.inspect(owner).candidates == 2); // Narrowing is independently described.
  clauses[0].native_action = 1;
  REQUIRE(graph.invalidate(owner) == ckit::result::ok); run(); check(7, 1);
  auto calls = graph.counters().rule_calls;
  publish(key_t, 99); run(); REQUIRE(graph.counters().rule_calls == calls); // Unselected group has NO T-value read.
  ckit::delta positive_work;
  REQUIRE(graph.prepare(semantic_index, owner, positive_work) == ckit::result::ok);
  REQUIRE(graph.erase_fact({}, operand_type) == ckit::result::ok);
  REQUIRE(graph.commit(positive_work) == ckit::result::stale); run();
  REQUIRE(fixture.status[owner.slot] == grammar::status::blocked && !graph.fact(owner, operand_result).present);
  publish(operand_type, 0); run(); check(106, 0);
  ckit::delta source_work;
  REQUIRE(graph.prepare(semantic_index, owner, source_work) == ckit::result::ok);
  auto last = graph.region_token(owner, graph.inspect(owner).token_count - 2).source;
  REQUIRE(graph.replace(last.begin, last.end - last.begin, ckit::literal("M")) == ckit::result::ok);
  REQUIRE(graph.commit(source_work) == ckit::result::stale);
  owner = find_region(graph, "choose"); run(); REQUIRE(!graph.fact(owner, operand_result).present);
  const auto key_m = ckit::key(ckit::literal("M")); publish(key_m, 3); run(); check(102, 0);
  last = graph.region_token(owner, graph.inspect(owner).token_count - 2).source;
  REQUIRE(graph.replace(last.begin, last.end - last.begin, ckit::literal("5")) == ckit::result::ok);
  owner = find_region(graph, "choose"); run(); check(104, 0); // Exercise described numeric atom too.
  calls = graph.counters().rule_calls; const auto version = graph.fact(owner, operand_result).version;
  publish(key_n, 9); run(); publish(key_m, 4); run(); publish(key_t, 99); run();
  REQUIRE(graph.counters().rule_calls == calls && graph.fact(owner, operand_result).version == version);
  REQUIRE(graph.contains(stable) && graph.inspect(stable).content_version == stable_content);
  REQUIRE(graph.fact(stable, operand_stable).version == stable_version && fixture.calls[stable.slot] == stable_calls);
  return graph.fact(owner, operand_result).value.words[0] ^ ckit::key(graph.source());
}
void test_competing_operand_grammar_live_graph() noexcept {
  REQUIRE(competing_operand_roundtrip(1) == competing_operand_roundtrip(4));
  puts("grammar: competing primary syntax and committed fact-selected semantic recipes, stale edits and P1/P4 reuse");
}

}  // namespace

int main() {
  test_syntax_descriptions_drive_composition();
  test_syntax_preflight_and_limits();
  test_pure_clause_selection_observations();
  test_pure_clause_selection_preflight_and_limits();
  test_pure_selection_and_live_apply_agree();
  test_semantic_dependencies_and_reuse();
  test_semantic_native_and_staged_actions();
  test_semantic_whole_table_preflight_and_optional_inputs();
  test_effective_stream_identity_and_invalidation();
  test_binary_tables_drive_grouping_and_semantics();
  test_binary_longest_lexical_match_and_ranges();
  test_binary_sixteen_operator_catalogue();
  test_binary_operator_bound_is_independent_of_operand_alternatives();
  test_binary_preflight_limits_and_callback_contracts();
  test_binary_shared_parenthesis_budget();
  test_integrated_grammar_live_graph();
  test_recursive_prefix_grammar_live_graph();
  test_competing_operand_grammar_live_graph();
  return 0;
}
