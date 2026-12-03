#include <ckit/grammar.hpp>
#include <stdio.h>
#include <stdlib.h>

namespace {
namespace g = ckit::grammar;
char const* active = "initial";
[[noreturn]] void failed(char const* text, int line) noexcept {
  fprintf(stderr, "test_grammar_families:%d [%s]: %s\n", line, active, text); abort();
}
#define CHECK(x) do { if (!(x)) failed(#x, __LINE__); } while (false)
g::atom literal(char const* text, uint8_t capture = g::no_capture) noexcept {
  g::atom out{}; out.kind = g::atom_kind::literal;
  out.literal = ckit::literal(text); out.capture = capture; return out;
}
g::atom family(uint16_t index, uint8_t capture = g::no_capture, bool lookahead = false) noexcept {
  g::atom out{}; out.kind = g::atom_kind::family; out.terminal = index;
  out.capture = capture; out.lookahead = lookahead; return out;
}
g::atom terminal() noexcept { g::atom out{}; out.kind = g::atom_kind::native_terminal; return out; }
g::token_view token(char const* text) noexcept { return {ckit::token_kind::identifier, ckit::literal(text)}; }
struct input {
  g::token_view const* tokens{}; size_t count{}; mutable size_t reads{}, calls{};
  size_t first{}, end{};
};
g::token_view at(void const* opaque, size_t index) noexcept {
  auto const& f = *static_cast<input const*>(opaque);
  CHECK(index < f.count && index >= f.first && index < f.end); ++f.reads; return f.tokens[index];
}
g::token_stream stream(input const& f) noexcept { return {&f, f.count, at}; }
bool test_terminal(void const* opaque, uint16_t id, g::token_stream const& s, size_t index) noexcept {
  auto const& f = *static_cast<input const*>(opaque); ++f.calls;
  CHECK(id == 0 && index >= f.first && index < f.end);
  return ckit::equal(s.at(s.user, index).text, ckit::literal("X"));
}
g::terminal_bindings bindings(input const& f, g::syntax_description const* table, size_t count) noexcept {
  g::terminal_bindings out{test_terminal, &f, 1}; out.families = table; out.family_count = count; return out;
}
bool same(g::syntax_matches const& a, g::syntax_matches const& b) noexcept {
  if (a.count != b.count) return false;
  for (size_t i = 0; i < g::max_alternatives; ++i) {
    auto const& x = a.matches[i]; auto const& y = b.matches[i];
    if (x.id != y.id || x.candidates != y.candidates || x.consumed != y.consumed) return false;
    for (size_t j = 0; j < g::max_captures; ++j)
      if (x.captures[j].begin != y.captures[j].begin || x.captures[j].end != y.captures[j].end ||
          x.captures[j].present != y.captures[j].present) return false;
  }
  return true;
}
g::syntax_matches sentinel() noexcept {
  g::syntax_matches out{}; out.count = 7;
  for (size_t i = 0; i < g::max_alternatives; ++i) {
    out.matches[i].id = uint32_t(100 + i); out.matches[i].candidates = 200 + i;
    out.matches[i].consumed = 300 + i;
    for (size_t j = 0; j < g::max_captures; ++j)
      out.matches[i].captures[j] = {400 + i + j, 500 + i + j, true};
  }
  return out;
}
void capture(g::syntax_match const& m, size_t slot, size_t first, size_t end) noexcept {
  CHECK(m.captures[slot].present && m.captures[slot].begin == first && m.captures[slot].end == end);
}
void empty(g::syntax_matches const& out) noexcept { CHECK(same(out, {})); }

void alternatives_and_capture_scope() noexcept {
  active = "child alternatives, suffix backtracking and capture scope";
  g::token_view tokens[]{token("outside"), token("A"), token("B"), token("C"), token(";"), token("outside")};
  input f{tokens, 6, 0, 0, 1, 5};
  g::atom long_atoms[]{literal("A", 0), literal("B", 6), literal("C", 7)};
  g::atom short_atoms[]{literal("A", 0), literal("B", 7)};
  g::production children[]{{100, 128, long_atoms, 3}, {101, 256, short_atoms, 2}};
  g::syntax_description table[]{{children, 2, false}};
  g::atom outer[]{family(0, 0), literal("C", 2), literal(";", 1)};
  g::production p{500, 8, outer, 3}; g::syntax_description description{&p, 1, true};
  auto b = bindings(f, table, 1); auto out = sentinel();
  CHECK(g::match(description, stream(f), 1, 5, out, b) == g::status::matched);
  CHECK(out.count == 1 && out.matches[0].id == 500 && out.matches[0].candidates == 8 && out.matches[0].consumed == 5);
  capture(out.matches[0], 0, 1, 3); capture(out.matches[0], 2, 3, 4); capture(out.matches[0], 1, 4, 5);
  CHECK(!out.matches[0].captures[6].present && !out.matches[0].captures[7].present);
  p.count = 1; description.whole = false;
  CHECK(g::match(description, stream(f), 1, 5, out, b) == g::status::matched);
  CHECK(out.count == 2 && out.matches[0].consumed == 4 && out.matches[1].consumed == 3);
  for (size_t i = 0; i < 2; ++i) {
    CHECK(out.matches[i].id == 500 && out.matches[i].candidates == 8);
    capture(out.matches[i], 0, 1, i ? 3 : 4); CHECK(!out.matches[i].captures[7].present);
  }
  active = "family lookahead captures the entire child without consuming";
  g::atom look[]{family(0, 3, true), literal("A", 0), literal("B", 1)};
  p = {501, 16, look, 3}; description.whole = true;
  CHECK(g::match(description, stream(f), 1, 3, out, b) == g::status::matched);
  CHECK(out.count == 1 && out.matches[0].consumed == 3);
  capture(out.matches[0], 3, 1, 3); capture(out.matches[0], 0, 1, 2); capture(out.matches[0], 1, 2, 3);
  CHECK(!out.matches[0].captures[7].present);
  puts("grammar families: shorter/longer child successes, scoped captures and full-range lookahead");
}

void cartesian_order_and_reuse() noexcept {
  active = "Cartesian alternatives retain outer authored order";
  g::token_view tokens[]{token("A"), token("B"), token("C")}; input f{tokens, 3, 0, 0, 0, 3};
  g::atom a[]{literal("A")}, ab[]{literal("A"), literal("B")}, bc[]{literal("B"), literal("C")}, c[]{literal("C")};
  g::production left[]{{10, 1024, a, 1}, {11, 2048, ab, 2}, {12, 4096, a, 1}};
  g::production right[]{{20, 8192, bc, 2}, {21, 16384, c, 1}};
  g::syntax_description table[]{{left, 3, false}, {right, 2, false}};
  g::atom atoms[]{family(0, 0), family(1, 1)}; g::production outer[]{{70, 1, atoms, 2}, {71, 2, atoms, 2}};
  auto b = bindings(f, table, 2); g::syntax_matches out{};
  CHECK(g::match({outer, 2, true}, stream(f), 0, 3, out, b) == g::status::matched); CHECK(out.count == 6);
  for (size_t i = 0; i < 6; ++i) {
    CHECK(out.matches[i].id == 70 + i / 3 && out.matches[i].candidates == (uint64_t{1} << (i / 3)));
    CHECK(out.matches[i].consumed == 3); const size_t boundary = i % 3 == 1 ? 2 : 1;
    capture(out.matches[i], 0, 0, boundary); capture(out.matches[i], 1, boundary, 3);
  }
  active = "local table indices, nested diamonds and repeated invocation";
  g::token_view xs[]{token("X"), token("X")}; input xf{xs, 2, 0, 0, 0, 2};
  g::atom x = literal("X", 7), through_two = family(2, 0), through_zero = family(0, 1);
  g::production nested[]{{1, 4, &through_two, 1}, {2, 8, &through_zero, 1}, {3, 16, &x, 1}};
  g::syntax_description diamond[]{{nested, 1, false}, {nested + 1, 1, false}, {nested + 2, 1, false}};
  g::atom twice[]{family(1, 2), family(0, 3)}; g::production root{90, 32, twice, 2}; b = bindings(xf, diamond, 3);
  CHECK(g::match({&root, 1, true}, stream(xf), 0, 2, out, b) == g::status::matched);
  CHECK(out.count == 1 && out.matches[0].id == 90 && out.matches[0].candidates == 32);
  capture(out.matches[0], 2, 0, 1); capture(out.matches[0], 3, 1, 2);
  CHECK(!out.matches[0].captures[0].present && !out.matches[0].captures[1].present && !out.matches[0].captures[7].present);
  g::atom y = literal("Y"); nested[2].atoms = &y; out = sentinel();
  CHECK(g::match({&root, 1, true}, stream(xf), 0, 2, out, b) == g::status::no_match); empty(out);
  puts("grammar families: Cartesian order, nested/reused local DAGs and no child metadata leakage");
}
void prefix_and_runtime_staging() noexcept {
  active = "finite prefix and whole-root behavior";
  g::token_view tokens[]{token("A"), token("B"), token("!")}; input f{tokens, 3, 0, 0, 0, 3};
  g::atom child[]{literal("A"), literal("B")}; g::production cp{1, 64, child, 2};
  g::syntax_description table[]{{&cp, 1, false}};
  g::atom root_atoms[]{family(0, 0), literal("!")}; g::production p{2, 128, root_atoms, 2};
  auto b = bindings(f, table, 1); auto out = sentinel();
  for (size_t end = 0; end < 3; ++end) {
    CHECK(g::match({&p, 1, true}, stream(f), 0, end, out, b) == g::status::need_input); empty(out);
  }
  CHECK(g::match({&p, 1, true}, stream(f), 0, 3, out, b) == g::status::matched); p.count = 1;
  CHECK(g::match({&p, 1, false}, stream(f), 0, 3, out, b) == g::status::matched);
  CHECK(out.matches[0].consumed == 2); capture(out.matches[0], 0, 0, 2);
  CHECK(g::match({&p, 1, true}, stream(f), 0, 3, out, b) == g::status::no_match); empty(out);
  tokens[1] = token("C");
  CHECK(g::match({&p, 1, false}, stream(f), 0, 3, out, b) == g::status::no_match); empty(out);
  tokens[1] = token("B");
  g::atom a = literal("A"); g::production two[]{p, {3, 256, &a, 1}};
  CHECK(g::match({two, 2, false}, stream(f), 0, 1, out, b) == g::status::matched);
  CHECK(out.count == 1 && out.matches[0].id == 3); // Completed alternative beats an incomplete child.
  active = "invalid token or text in a late child discards earlier successes";
  two[0] = {3, 256, &a, 1}; two[1] = p; const auto saved = sentinel();
  for (unsigned problem = 0; problem < 2; ++problem) {
    tokens[1] = problem ? g::token_view{ckit::token_kind::identifier, {nullptr, 1}}
                        : g::token_view{static_cast<ckit::token_kind>(255), {}};
    out = saved;
    CHECK(g::match({two, 2, false}, stream(f), 0, 3, out, b) == g::status::invalid); CHECK(same(out, saved));
  }
  tokens[1] = token("B"); out = saved;
  CHECK(g::match({&p, 1, false}, stream(f), 2, 1, out, b) == g::status::invalid); CHECK(same(out, saved));
  CHECK(g::match({&p, 1, false}, stream(f), 0, 4, out, b) == g::status::invalid); CHECK(same(out, saved));
  puts("grammar families: finite prefixes, root whole checks, canonical empties and late-invalid rollback");
}
void table_preflight() noexcept {
  active = "whole-table malformed/cyclic preflight before input/native callbacks";
  g::token_view tokens[]{token("X"), token("X")}; input f{tokens, 2, 0, 0, 0, 2};
  g::atom own[]{terminal(), family(0)}; g::production root{1, 1, own, 2};
  g::syntax_description description{&root, 1, true};
  g::atom x = literal("X"), unused[]{literal("X", 0), literal("X", 1)};
  g::production child{2, 2, &x, 1}, late{3, 4, unused, 2};
  g::syntax_description table[]{{&child, 1, false}, {&late, 1, false}};
  auto b = bindings(f, table, 2); const auto saved = sentinel(); auto out = saved;
  CHECK(g::match(description, stream(f), 0, 2, out, b) == g::status::matched && f.calls == 1);
  auto invalid = [&]() noexcept {
    out = saved; const auto reads = f.reads, calls = f.calls;
    CHECK(g::match(description, stream(f), 0, 2, out, b) == g::status::invalid);
    CHECK(same(out, saved) && reads == f.reads && calls == f.calls);
  };
  b.families = nullptr; invalid(); b.families = table;
  b.family_count = 17; invalid(); b.family_count = 2;
  b.family_count = 0; invalid(); b.family_count = 2;
  own[1].terminal = 2; invalid(); own[1].terminal = 0;
  table[1].whole = true; invalid(); table[1].whole = false;
  table[1].alternatives = nullptr; invalid(); table[1].alternatives = &late;
  table[1].count = 0; invalid(); table[1].count = 17; invalid(); table[1].count = 1;
  late.atoms = nullptr; invalid(); late.atoms = unused;
  late.count = 0; invalid(); late.count = 65; invalid(); late.count = 2;
  unused[1].capture = 0; invalid(); unused[1].capture = 8; invalid(); unused[1].capture = 1;
  unused[1].kind = static_cast<g::atom_kind>(255); invalid();
  unused[1].kind = g::atom_kind::remainder; invalid();
  unused[1] = literal("X", 1); unused[0].kind = g::atom_kind::remainder; invalid();
  unused[0] = literal("X", 0); unused[1].literal = {nullptr, 1}; invalid();
  unused[1] = literal(""); invalid(); unused[1] = literal("X", 1);
  unused[1].token = static_cast<ckit::token_kind>(255); invalid(); unused[1] = literal("X", 1);
  unused[1] = terminal(); unused[1].terminal = 1; invalid();
  unused[1].terminal = 0; b.test = nullptr; invalid(); b.test = test_terminal;
  unused[1] = family(2); invalid(); unused[1] = literal("X", 1);
  unused[0].lookahead = unused[1].lookahead = true; invalid();
  unused[0].lookahead = unused[1].lookahead = false;
  unused[0] = family(0, g::no_capture, true); unused[1].lookahead = true; invalid();
  unused[0] = family(1); unused[1] = literal("X"); invalid(); // Unused self-cycle.
  x = family(1); unused[0] = family(0); invalid(); // Mutual cycle despite consuming suffix.
  x = literal("X"); unused[0] = literal("X", 0); unused[1] = literal("X", 1);
  CHECK(g::match(description, stream(f), 0, 2, out, b) == g::status::matched);
  puts("grammar families: unused malformed entries, finite progress and self/mutual cycles preflighted");
}
void budgets_and_counts() noexcept {
  active = "64 atoms per description, shared steps and no global graph-atom cap";
  g::token_view tokens[]{token("X"), token("X"), token("X")}; input f{tokens, 3, 0, 0, 0, 3};
  g::atom child_atoms[65]{}, root_atoms[65]{};
  for (size_t i = 0; i < 65; ++i) {
    child_atoms[i] = root_atoms[i] = literal("X");
    child_atoms[i].lookahead = root_atoms[i].lookahead = i < 63;
  }
  root_atoms[63] = family(0); g::production child{10, 16, child_atoms, 64};
  g::syntax_description table[]{{&child, 1, false}};
  g::production root{20, 32, root_atoms, 64}; auto b = bindings(f, table, 1);
  const auto saved = sentinel(); auto out = saved;
  CHECK(g::match({&root, 1, true}, stream(f), 0, 1, out, b, 128) == g::status::matched);
  CHECK(out.count == 1 && out.matches[0].consumed == 1); out = saved;
  CHECK(g::match({&root, 1, true}, stream(f), 0, 1, out, b, 127) == g::status::exhausted); CHECK(same(out, saved));
  const auto before = f.reads; root.count = 65;
  CHECK(g::match({&root, 1, true}, stream(f), 0, 1, out, b) == g::status::invalid);
  CHECK(same(out, saved) && f.reads == before); root.count = 64; child.count = 65;
  CHECK(g::match({&root, 1, true}, stream(f), 0, 1, out, b) == g::status::invalid);
  CHECK(same(out, saved) && f.reads == before); child.count = 64;
  CHECK(g::match({&root, 1, true}, stream(f), 0, 1, out, b, 257) == g::status::invalid);
  CHECK(same(out, saved) && f.reads == before);
  CHECK(g::match({&root, 1, true}, stream(f), 0, 1, out, b, 0) == g::status::exhausted);
  CHECK(same(out, saved) && f.reads == before);
  // 61 lookahead atoms + 3 family atoms + 3 * 64 child atoms = exactly 256.
  root_atoms[61] = root_atoms[62] = root_atoms[63] = family(0);
  CHECK(g::match({&root, 1, true}, stream(f), 0, 3, out, b, 256) == g::status::matched);
  CHECK(out.count == 1 && out.matches[0].consumed == 3); out = saved;
  CHECK(g::match({&root, 1, true}, stream(f), 0, 3, out, b, 255) == g::status::exhausted); CHECK(same(out, saved));

  active = "16 local families and acyclic depth, without child step resets";
  g::atom links[16]{}; g::production chain[16]{}; g::syntax_description families[16]{};
  for (size_t i = 0; i < 16; ++i) {
    links[i] = i == 15 ? literal("X") : family(uint16_t(i + 1));
    chain[i] = {uint32_t(100 + i), 0, links + i, 1}; families[i] = {chain + i, 1, false};
  }
  auto entry = family(0); root = {1, 1, &entry, 1}; b = bindings(f, families, 16);
  CHECK(g::match({&root, 1, true}, stream(f), 0, 1, out, b, 17) == g::status::matched); out = saved;
  CHECK(g::match({&root, 1, true}, stream(f), 0, 1, out, b, 16) == g::status::exhausted); CHECK(same(out, saved));
  b.family_count = 17;
  CHECK(g::match({&root, 1, true}, stream(f), 0, 1, out, b) == g::status::invalid); CHECK(same(out, saved));
  active = "16 root results and late output/step exhaustion retain the entire sentinel";
  g::atom x = literal("X"); g::production children[16]{};
  for (size_t i = 0; i < 16; ++i) children[i] = {uint32_t(i + 1), uint64_t{1} << i, &x, 1};
  g::syntax_description many_table[]{{children, 16, false}}; b = bindings(f, many_table, 1);
  g::production roots[]{{80, 128, &entry, 1}, {81, 256, &entry, 1}};
  CHECK(g::match({roots, 1, true}, stream(f), 0, 1, out, b) == g::status::matched); CHECK(out.count == 16);
  for (size_t i = 0; i < 16; ++i)
    CHECK(out.matches[i].id == 80 && out.matches[i].candidates == 128 && out.matches[i].consumed == 1);
  out = saved;
  CHECK(g::match({roots, 2, true}, stream(f), 0, 1, out, b) == g::status::exhausted); CHECK(same(out, saved));
  roots[0] = {82, 512, &x, 1};
  CHECK(g::match({roots, 2, false}, stream(f), 0, 1, out, b, 2) == g::status::exhausted); CHECK(same(out, saved));
  puts("grammar families: per-description64, local-table16, cumulative256 and staged result16 boundaries");
}
void intermediate_paths_are_not_root_results() noexcept {
  active = "20 child paths rejected by outer suffix do not consume root result slots";
  g::token_view tokens[]{token("X"), token("Y"), token("?")}; input f{tokens, 3, 0, 0, 0, 3};
  g::atom x = literal("X"), y = literal("Y"); g::production xs[5]{}, ys[4]{};
  for (size_t i = 0; i < 5; ++i) xs[i] = {uint32_t(i), 1, &x, 1};
  for (size_t i = 0; i < 4; ++i) ys[i] = {uint32_t(i + 5), 2, &y, 1};
  g::atom pair[]{family(0), family(1)}; g::production pairs{10, 4, pair, 2};
  g::syntax_description table[]{{xs, 5, false}, {ys, 4, false}, {&pairs, 1, false}};
  g::atom outer[]{family(2, 0), literal("!")}; g::production root{11, 8, outer, 2};
  auto b = bindings(f, table, 3); auto out = sentinel();
  CHECK(g::match({&root, 1, true}, stream(f), 0, 3, out, b) == g::status::no_match); empty(out);
  CHECK(g::match({&root, 1, true}, stream(f), 0, 2, out, b) == g::status::need_input); empty(out);
  outer[1] = literal("?"); const auto saved = sentinel(); out = saved;
  CHECK(g::match({&root, 1, true}, stream(f), 0, 3, out, b) == g::status::exhausted); CHECK(same(out, saved));
  puts("grammar families: over16 intermediate paths remain available for suffix filtering");
}

struct engine_calls { size_t operands{}, leaves{}, reductions{}, guards{}; };
g::status operand(void* opaque, g::token_stream const&, size_t& cursor, size_t, uint64_t& value) noexcept {
  ++static_cast<engine_calls*>(opaque)->operands; ++cursor; value = 7; return g::status::matched;
}
g::status reduce(void* opaque, uint16_t, uint32_t, g::token_range, uint64_t a, uint64_t b, uint64_t& out) noexcept {
  ++static_cast<engine_calls*>(opaque)->reductions; out = a + b; return g::status::matched;
}
bool guard(void* opaque, g::token_stream const&, size_t, size_t) noexcept {
  ++static_cast<engine_calls*>(opaque)->guards; return true;
}
g::status leaf(void* opaque, uint16_t action, uint32_t id, g::token_range head,
               uint64_t, uint64_t, uint64_t& out) noexcept {
  ++static_cast<engine_calls*>(opaque)->leaves;
  CHECK(action == 0 && id == 1 && head.present && head.begin == 0 && head.end == 1);
  out = 42; return g::status::matched;
}
void engine_boundaries() noexcept {
  active = "custom binary probe rejects family spelling before every callback";
  g::token_view tokens[]{token("X")}; input f{tokens, 1, 0, 0, 0, 1};
  auto x = literal("X"), plus = literal("+"), sub = family(0);
  g::production cp{5, 1, &x, 1}; g::syntax_description table[]{{&cp, 1, false}};
  auto terminals = bindings(f, table, 1); engine_calls calls{};
  g::binary_operator operators[]{{10, &plus, 1, 1, g::associativity::left}, {11, &sub, 1, 1, g::associativity::left}};
  g::binary_semantic_binding meanings[]{{10, 0}, {11, 0}};
  g::binary_callbacks callbacks{operand, reduce, guard, terminals, &calls, 1};
  size_t cursor{}; uint64_t value = 999; g::binary_budget budget{};
  CHECK(g::parse_binary({operators, 2}, {meanings, 2}, stream(f), cursor, 1, value, callbacks, budget) == g::status::invalid);
  CHECK(cursor == 0 && value == 999 && budget.steps == 0 && budget.depth == 0 &&
        !calls.operands && !calls.reductions && !calls.guards && !f.reads && !f.calls);

  active = "operand direct-root64 remains separate from a reused child64";
  g::atom child_atoms[64]{}, primary_atoms[64]{};
  for (size_t i = 0; i < 64; ++i) {
    child_atoms[i] = primary_atoms[i] = literal("X");
    child_atoms[i].lookahead = i != 63; primary_atoms[i].lookahead = true;
  }
  cp = {5, 1, child_atoms, 64}; primary_atoms[62] = family(0);
  auto prefix_atom = literal("@");
  g::production primary{1, 1, primary_atoms, 63}, prefix{2, 2, &prefix_atom, 1};
  g::operand_syntax_description syntax{{&prefix, 1, false}, {&primary, 1, false}};
  g::operand_binding binding[]{{g::operand_phase::primary, 1, g::operand_form::atom, g::no_native, 0},
                               {g::operand_phase::prefix, 2, g::operand_form::prefix, g::no_native, 1}};
  g::predicate primary_test{0, 0, 1, 1}, prefix_test{0, 0, 2, 2}; g::clause routes[2]{};
  routes[0].predicates = &primary_test; routes[0].count = 1; routes[0].native_action = 0;
  routes[1].predicates = &prefix_test; routes[1].count = 1; routes[1].native_action = 1;
  g::operand_semantic_description semantics{routes, 2, binding, 2};
  g::expression_callbacks expression{}; expression.leaf = leaf; expression.reduce = reduce;
  expression.terminals = terminals; expression.user = &calls;
  expression.leaf_action_count = 2; expression.binary_action_count = 1;
  budget = {}; cursor = 0; value = 999;
  CHECK(g::parse_expression({operators, 1}, {meanings, 1}, syntax, semantics, stream(f), cursor, 1,
                            value, expression, budget) == g::status::matched);
  CHECK(cursor == 1 && value == 42 && calls.leaves == 1 && !calls.reductions && budget.depth == 0);
  primary_atoms[62] = literal("X"); primary_atoms[62].lookahead = true;
  primary_atoms[63] = family(0); primary.count = 64; // Plus the prefix atom = 65 direct atoms.
  const auto reads = f.reads, natives = f.calls, leaves = calls.leaves;
  budget = {}; cursor = 0; value = 999;
  CHECK(g::parse_expression({operators, 1}, {meanings, 1}, syntax, semantics, stream(f), cursor, 1,
                            value, expression, budget) == g::status::invalid);
  CHECK(cursor == 0 && value == 999 && budget.steps == 0 && budget.depth == 0 &&
        f.reads == reads && f.calls == natives && calls.leaves == leaves);
  puts("grammar families: binary rejection and unchanged operand direct-root64 geometry");
}
} // namespace

int main() {
  alternatives_and_capture_scope(); cartesian_order_and_reuse(); prefix_and_runtime_staging();
  table_preflight(); budgets_and_counts(); intermediate_paths_are_not_root_results(); engine_boundaries();
  puts("grammar families: PASS");
}
