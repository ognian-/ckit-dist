#include <ckit/core.hpp>
#include <ckit/inspection.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Independently authored public-interface kernel fixtures. Explicitly injected
// selection inputs below are kernel test inputs, never C semantic evidence.
namespace {
[[noreturn]] void failed(char const* expression, int line) noexcept {
  fprintf(stderr, "c344_prepared_input:%d: %s\n", line, expression);
  abort();
}
#define CHECK(x) do { if (!(x)) failed(#x, __LINE__); } while (false)

constexpr uint64_t syntax_key = 34401, semantic_key = 34402;
constexpr uint64_t selection_input = 34403, selection_fact = 34404;
constexpr uint64_t syntax_rule_key = 34411, semantic_rule_key = 34412;
constexpr uint64_t selection_rule_key = 34413;

ckit::fact_value number(uint64_t n) noexcept {
  ckit::fact_value value{}; value.words[0] = n; return value;
}
ckit::options options() noexcept {
  ckit::options out{};
  out.mode = ckit::coarse_mode::c_units;
  out.prepared_input = true;
  out.initial_candidates = 7;
  out.budget.source_bytes = 512;
  out.budget.tokens = 64;
  out.budget.regions = 24;
  out.budget.facts = 128;
  out.budget.rules = 3;
  out.budget.memory_bytes = 4 * 1024 * 1024;
  return out;
}

// This is a table builder, not a lexer: each token spelling and kind is
// explicitly authored by its caller. Gaps are intentionally not interpreted.
struct snapshot {
  ckit::token tokens[64]{};
  ckit::span directives[8]{};
  size_t count{}, directive_count{}, cursor{};
  char const* source{};
  explicit snapshot(char const* text) noexcept : source{text} {}
  void add(ckit::token_kind kind, char const* spelling) noexcept {
    CHECK(count < 64);
    char const* found = strstr(source + cursor, spelling);
    CHECK(found != nullptr);
    size_t begin = size_t(found - source), end = begin + strlen(spelling);
    CHECK(begin >= cursor && end > begin);
    tokens[count++] = {kind, {begin, end}};
    cursor = end;
  }
  void line(size_t begin, size_t end) noexcept {
    CHECK(directive_count < 8); directives[directive_count++] = {begin, end};
  }
  ckit::lexical_input input() const noexcept {
    return {tokens, count, false, directives, directive_count};
  }
};
void ordinary(snapshot& s, char const* name) noexcept {
  s.add(ckit::token_kind::identifier, name);
  s.add(ckit::token_kind::punctuation, ";");
  s.add(ckit::token_kind::newline, "\n");
}
void directive(snapshot& s, char const* word, char const* value) noexcept {
  size_t begin = s.cursor;
  s.add(ckit::token_kind::punctuation, "#");
  begin = s.tokens[s.count - 1].source.begin;
  s.add(ckit::token_kind::identifier, word);
  s.add(ckit::token_kind::integer, value);
  s.add(ckit::token_kind::newline, "\n");
  s.line(begin, s.cursor);
}

struct calls { uint64_t syntax[128]{}, semantic[128]{}; };
void syntax(ckit::context& c, ckit::delta& d, void* opaque) noexcept {
  auto& seen = *static_cast<calls*>(opaque);
  CHECK(c.subject().handle.slot < 128);
  ++seen.syntax[c.subject().handle.slot];
  CHECK(d.emit(syntax_key, number(c.token_count()), ckit::fact_domain::syntax));
  d.narrow(3); d.complete();
}
void semantic(ckit::context& c, ckit::delta& d, void* opaque) noexcept {
  auto& seen = *static_cast<calls*>(opaque);
  CHECK(c.subject().handle.slot < 128);
  ++seen.semantic[c.subject().handle.slot];
  ckit::fact_value support{};
  if (!c.require(c.subject().handle, syntax_key, support)) { d.block(); return; }
  CHECK(d.emit(semantic_key, support)); d.narrow(1); d.complete();
}
void select(ckit::context& c, ckit::delta& d, void*) noexcept {
  ckit::fact_value choice{};
  if (!c.require({}, selection_input, choice)) { d.block(); return; }
  CHECK(d.emit(selection_fact, choice));
  d.carve_source(choice.words[0] != 0); d.complete();
}
void install(ckit::graph& g, calls& seen) noexcept {
  CHECK(g.valid());
  uint32_t kinds = ~ckit::kind_mask(ckit::region_kind::source_chunk);
  CHECK(g.add_rule({syntax_rule_key, syntax, &seen, kinds}) == ckit::result::ok);
  CHECK(g.add_rule({semantic_rule_key, semantic, &seen, kinds}) == ckit::result::ok);
}
void settle(ckit::graph& g, size_t workers) noexcept {
  for (unsigned i = 0; i < 16; ++i) {
    auto report = g.run(workers);
    CHECK(report.status == ckit::result::ok);
    if (!report.topology_changed) return;
  }
  CHECK(false);
}
ckit::region_handle first(ckit::graph const& g, char const* spelling) noexcept {
  for (size_t i = 0; i < g.region_count(); ++i) {
    auto r = g.region(i);
    if (r.kind != ckit::region_kind::source_chunk && r.token_count &&
        ckit::equal(g.token_text(g.region_token(r.handle, 0)),
                    ckit::literal(spelling))) return r.handle;
  }
  failed("authored source owner exists", __LINE__);
}
void expect_token(ckit::graph const& g, ckit::region_handle owner, size_t index,
                  ckit::token_kind kind, char const* spelling) noexcept {
  CHECK(index < g.inspect(owner).token_count);
  auto token = g.region_token(owner, index);
  CHECK(token.kind == kind);
  CHECK(ckit::equal(g.token_text(token), ckit::literal(spelling)));
}

struct graph_rows {
  ckit::region_handle owner{};
  bool region{}, syntax_fact{}, semantic_fact{}, dependency{}, syntax_work{}, semantic_work{};
  ckit::region_view current_owner{};
  ckit::inspection_work current_syntax_work{}, current_semantic_work{};
  ckit::inspection_fact current_syntax_fact{};
  ckit::inspection_dependency current_dependency{};
};
bool region_row(void* p, ckit::inspection_region const& row) noexcept {
  auto& out = *static_cast<graph_rows*>(p);
  if (row.region.handle == out.owner) { out.region = true; out.current_owner = row.region; }
  return true;
}
bool work_row(void* p, ckit::inspection_work const& row) noexcept {
  auto& out = *static_cast<graph_rows*>(p);
  if (row.identity.kind != ckit::inspection_work_kind::ordinary ||
      row.identity.owner != out.owner) return true;
  if (row.identity.rule_key == syntax_rule_key || row.identity.rule_key == semantic_rule_key) {
    CHECK(row.state == ckit::availability::complete);
    CHECK(row.issued_ticket == row.committed_ticket);
    CHECK(!row.queued && !row.dirty);
  }
  if (row.identity.rule_key == syntax_rule_key) { out.syntax_work = true; out.current_syntax_work = row; }
  if (row.identity.rule_key == semantic_rule_key) { out.semantic_work = true; out.current_semantic_work = row; }
  return true;
}
bool fact_row(void* p, ckit::inspection_fact const& row) noexcept {
  auto& out = *static_cast<graph_rows*>(p);
  if (row.space != ckit::inspection_namespace::region || row.owner != out.owner)
    return true;
  if (row.key == syntax_key || row.key == semantic_key) {
    CHECK(row.owner_alive && row.current.present && row.has_producer);
    CHECK(row.producer.kind == ckit::inspection_work_kind::ordinary);
    CHECK(row.producer.owner == out.owner);
    if (row.key == syntax_key) {
      CHECK(row.current.domain == ckit::fact_domain::syntax);
      CHECK(row.producer.rule_key == syntax_rule_key); out.syntax_fact = true; out.current_syntax_fact = row;
    } else {
      CHECK(row.current.domain == ckit::fact_domain::semantic);
      CHECK(row.producer.rule_key == semantic_rule_key); out.semantic_fact = true;
    }
  }
  return true;
}
bool dependency_row(void* p, ckit::inspection_dependency const& row) noexcept {
  auto& out = *static_cast<graph_rows*>(p);
  if (row.reader.kind == ckit::inspection_work_kind::ordinary &&
      row.reader.owner == out.owner && row.reader.rule_key == semantic_rule_key &&
      row.space == ckit::inspection_namespace::region && row.owner == out.owner &&
      row.key == syntax_key) {
    CHECK(row.owner_alive && row.current.present);
    out.dependency = true; out.current_dependency = row;
  }
  return true;
}
void actual_graph(ckit::graph const& g, ckit::region_handle owner) noexcept {
  graph_rows rows{}; rows.owner = owner;
  ckit::inspection_sink sink{};
  sink.user = &rows; sink.region = region_row; sink.work = work_row;
  sink.fact = fact_row; sink.dependency = dependency_row;
  auto report = g.inspect_live(sink, {});
  CHECK(report.status == ckit::inspection_status::complete);
  CHECK(report.source_revision == g.source_revision());
  CHECK(report.records == report.regions + report.grammarlets + report.work +
        report.facts + report.dependencies + report.projection_dependencies);
  CHECK(rows.region && rows.syntax_fact && rows.semantic_fact && rows.dependency);
  CHECK(rows.syntax_work && rows.semantic_work);
  CHECK(rows.current_syntax_work.owner_content == rows.current_owner.content_version);
  CHECK(rows.current_semantic_work.owner_content == rows.current_owner.content_version);
  auto producer = rows.current_syntax_fact.producer;
  auto work = rows.current_syntax_work.identity;
  CHECK(producer.kind == work.kind && producer.owner == work.owner && producer.nested == work.nested &&
        producer.rule_index == work.rule_index && producer.rule_key == work.rule_key);
  auto reader = rows.current_dependency.reader;
  auto semantic = rows.current_semantic_work.identity;
  CHECK(reader.kind == semantic.kind && reader.owner == semantic.owner && reader.nested == semantic.nested &&
        reader.rule_index == semantic.rule_index && reader.rule_key == semantic.rule_key);
  CHECK(rows.current_dependency.current.version == rows.current_syntax_fact.current.version &&
        rows.current_dependency.current.domain == rows.current_syntax_fact.current.domain &&
        rows.current_dependency.current.value == rows.current_syntax_fact.current.value);
}

void ownership_noop_and_changed_contract(size_t workers) noexcept {
  constexpr char text[] = "#take 4\nleft;\nright;\n";
  snapshot s{text}; directive(s, "take", "4"); ordinary(s, "left"); ordinary(s, "right");
  auto* borrowed_text = static_cast<char*>(malloc(sizeof text));
  auto* borrowed_tokens = static_cast<ckit::token*>(malloc(sizeof s.tokens));
  auto* borrowed_lines = static_cast<ckit::span*>(malloc(sizeof s.directives));
  CHECK(borrowed_text && borrowed_tokens && borrowed_lines);
  memcpy(borrowed_text, text, sizeof text); memcpy(borrowed_tokens, s.tokens, sizeof s.tokens);
  memcpy(borrowed_lines, s.directives, sizeof s.directives);
  ckit::lexical_input borrow{borrowed_tokens, s.count, false, borrowed_lines, s.directive_count};
  calls seen{}; ckit::graph g{options()}; install(g, seen);
  CHECK(g.set_source({borrowed_text, sizeof text - 1}, borrow) == ckit::result::ok);
  memset(borrowed_text, '?', sizeof text); memset(borrowed_tokens, 0, sizeof s.tokens);
  memset(borrowed_lines, 0, sizeof s.directives);
  free(borrowed_text); free(borrowed_tokens); free(borrowed_lines);
  CHECK(ckit::equal(g.source(), ckit::literal(text)));
  auto right = first(g, "right"), pp = first(g, "#");
  CHECK(g.inspect(pp).kind == ckit::region_kind::directive);
  CHECK(g.inspect(pp).source.begin == s.directives[0].begin);
  CHECK(g.inspect(pp).source.end >= s.tokens[2].source.end &&
        g.inspect(pp).source.end <= s.directives[0].end);
  expect_token(g, pp, 0, ckit::token_kind::punctuation, "#");
  expect_token(g, pp, 1, ckit::token_kind::identifier, "take");
  expect_token(g, pp, 2, ckit::token_kind::integer, "4");
  char const* names[]{"left", "right"};
  for (char const* name : names) {
    auto owner = first(g, name);
    expect_token(g, owner, 0, ckit::token_kind::identifier, name);
    expect_token(g, owner, 1, ckit::token_kind::punctuation, ";");
  }
  settle(g, workers); actual_graph(g, right);
  CHECK(g.fact(right, semantic_key).value.words[0] == 2);
  auto revision = g.source_revision(), topology = g.topology_revision();
  auto right_view = g.inspect(right);
  auto right_fact = g.fact(right, semantic_key);
  auto total_calls = g.counters().rule_calls;
  CHECK(g.set_source(ckit::literal(text), s.input()) == ckit::result::ok);
  CHECK(g.source_revision() == revision && g.topology_revision() == topology);
  settle(g, workers);
  CHECK(g.counters().rule_calls == total_calls);
  CHECK(g.inspect(right).content_version == right_view.content_version);
  CHECK(g.fact(right, semantic_key).version == right_fact.version);

  // Same bytes with a different valid token kind is a changed lexical contract.
  // The kernel is language-neutral, so a quoted kind on this authored range is
  // deliberately legal input even though it would not be a C lexer result.
  s.tokens[s.count - 3].kind = ckit::token_kind::quoted;
  CHECK(g.set_source(ckit::literal(text), s.input()) == ckit::result::ok);
  CHECK(g.source_revision() > revision);
  CHECK(!g.contains(right) || g.inspect(right).content_version != right_view.content_version);
  CHECK(!g.fact(right, semantic_key).present);
  settle(g, workers);
  auto changed = first(g, "right");
  CHECK(g.region_token(changed, 0).kind == ckit::token_kind::quoted);
  actual_graph(g, changed);
}

void mapped_unaffected_reuse(size_t workers) noexcept {
  constexpr char before[] = "left;\nright;\n";
  constexpr char after[] = "longer;\nright;\n";
  snapshot old{before}; ordinary(old, "left"); ordinary(old, "right");
  snapshot next{after}; ordinary(next, "longer"); ordinary(next, "right");
  calls seen{}; ckit::graph g{options()}; install(g, seen);
  CHECK(g.set_source(ckit::literal(before), old.input()) == ckit::result::ok);
  settle(g, workers); auto left = first(g, "left"), right = first(g, "right");
  auto owner = g.inspect(right); auto fact = g.fact(right, semantic_key);
  auto syntax_calls = seen.syntax[right.slot], semantic_calls = seen.semantic[right.slot];
  CHECK(g.replace(0, 4, ckit::literal("longer"), next.input()) == ckit::result::ok);
  CHECK(!g.contains(left) && g.contains(right));
  CHECK(g.inspect(right).source.begin == owner.source.begin + 2);
  CHECK(g.inspect(right).source.end == owner.source.end + 2);
  CHECK(g.inspect(right).content_version == owner.content_version);
  CHECK(g.fact(right, semantic_key).version == fact.version);
  CHECK(ckit::equal(g.bytes(right), ckit::literal("right;")));
  settle(g, workers);
  CHECK(seen.syntax[right.slot] == syntax_calls && seen.semantic[right.slot] == semantic_calls);
  actual_graph(g, right);
}

struct retained {
  ckit::region_handle owner{}; ckit::region_view view{}; ckit::fact_view fact{};
  uint64_t revision{}, topology{}, calls{};
};
retained retain(ckit::graph const& g) noexcept {
  retained out{}; out.owner = first(g, "keep"); out.view = g.inspect(out.owner);
  out.fact = g.fact(out.owner, semantic_key); out.revision = g.source_revision();
  out.topology = g.topology_revision(); out.calls = g.counters().rule_calls; return out;
}
void unchanged(ckit::graph const& g, retained const& old) noexcept {
  CHECK(ckit::equal(g.source(), ckit::literal("keep;\n")));
  CHECK(g.source_revision() == old.revision && g.topology_revision() == old.topology);
  CHECK(g.contains(old.owner) && g.inspect(old.owner).content_version == old.view.content_version);
  CHECK(g.fact(old.owner, semantic_key).present && g.fact(old.owner, semantic_key).version == old.fact.version);
  CHECK(g.counters().rule_calls == old.calls);
}
void refused(ckit::graph& g, char const* text, size_t size,
             ckit::lexical_input const& input, retained const& old) noexcept {
  auto result = g.set_source({text, size}, input);
  CHECK(result == ckit::result::invalid_argument || result == ckit::result::exhausted);
  unchanged(g, old);
}

void validation_and_rollback(size_t workers) noexcept {
  constexpr char baseline[] = "keep;\n";
  constexpr char candidate[] = "#alpha 12\n#beta 34\nkeep;\n";
  snapshot base{baseline}; ordinary(base, "keep");
  snapshot valid{candidate}; directive(valid, "alpha", "12");
  directive(valid, "beta", "34"); ordinary(valid, "keep");
  calls seen{}; ckit::graph g{options()}; install(g, seen);
  CHECK(g.set_source(ckit::literal(baseline), base.input()) == ckit::result::ok);
  settle(g, workers); auto old = retain(g);
  auto input = valid.input(); input.tokens = nullptr;
  refused(g, candidate, sizeof candidate - 1, input, old);
  input = valid.input(); input.token_count = 65;
  refused(g, candidate, sizeof candidate - 1, input, old);
  input = valid.input(); input.directive_lines = nullptr;
  refused(g, candidate, sizeof candidate - 1, input, old);
  input = valid.input(); input.directive_line_count = 65;
  refused(g, candidate, sizeof candidate - 1, input, old);
  input = valid.input(); refused(g, nullptr, sizeof candidate - 1, input, old);
  refused(g, candidate, __SIZE_MAX__, input, old);
  ckit::token saved = valid.tokens[1];
  valid.tokens[1].kind = static_cast<ckit::token_kind>(255);
  refused(g, candidate, sizeof candidate - 1, valid.input(), old); valid.tokens[1] = saved;
  valid.tokens[1].source.end = valid.tokens[1].source.begin;
  refused(g, candidate, sizeof candidate - 1, valid.input(), old); valid.tokens[1] = saved;
  valid.tokens[1].source = {7, 6};
  refused(g, candidate, sizeof candidate - 1, valid.input(), old); valid.tokens[1] = saved;
  valid.tokens[1].source.end = sizeof candidate;
  refused(g, candidate, sizeof candidate - 1, valid.input(), old); valid.tokens[1] = saved;
  valid.tokens[1].source.begin = 0;
  refused(g, candidate, sizeof candidate - 1, valid.input(), old); valid.tokens[1] = saved;
  auto first_token = valid.tokens[0]; valid.tokens[0] = valid.tokens[1]; valid.tokens[1] = first_token;
  refused(g, candidate, sizeof candidate - 1, valid.input(), old);
  valid.tokens[1] = saved; valid.tokens[0] = first_token;

  ckit::span first_line = valid.directives[0], second_line = valid.directives[1];
  const ckit::span invalid_lines[]{
    {first_line.begin, first_line.begin}, {first_line.end, first_line.begin},
    {0, sizeof candidate}, {1, first_line.end}, {0, 3}
  };
  for (auto line : invalid_lines) {
    valid.directives[0] = line;
    refused(g, candidate, sizeof candidate - 1, valid.input(), old);
  }
  valid.directives[0] = first_line;
  valid.directives[1] = first_line; // two otherwise valid extents overlap
  refused(g, candidate, sizeof candidate - 1, valid.input(), old);
  valid.directives[0] = second_line; valid.directives[1] = first_line;
  refused(g, candidate, sizeof candidate - 1, valid.input(), old);
  valid.directives[0] = first_line; valid.directives[1] = second_line;
  // Valid whole-token start on alpha still lacks the literal marker token.
  valid.directives[0].begin = valid.tokens[1].source.begin;
  refused(g, candidate, sizeof candidate - 1, valid.input(), old);
  valid.directives[0] = first_line;

  CHECK(g.replace(sizeof baseline, 0, {}, base.input()) == ckit::result::invalid_argument);
  unchanged(g, old);
  CHECK(g.replace(1, sizeof baseline, {}, base.input()) == ckit::result::invalid_argument);
  unchanged(g, old);
  auto bad_insert = g.replace(0, 0, {nullptr, 1}, base.input());
  CHECK(bad_insert == ckit::result::invalid_argument); unchanged(g, old);
  auto huge_insert = g.replace(0, 0, {candidate, __SIZE_MAX__}, base.input());
  CHECK(huge_insert == ckit::result::invalid_argument || huge_insert == ckit::result::exhausted);
  unchanged(g, old); actual_graph(g, old.owner);

  auto disabled = options(); disabled.prepared_input = false;
  ckit::graph raw_only{disabled}; CHECK(raw_only.valid());
  auto empty_revision = raw_only.source_revision();
  CHECK(raw_only.set_source(ckit::literal(baseline), base.input()) != ckit::result::ok);
  CHECK(raw_only.source_revision() == empty_revision && raw_only.region_count() == 0);
}

ckit::result whole_frame(ckit::text_view text, ckit::token const*, size_t,
                        ckit::span* out, size_t capacity, size_t& used, void*) noexcept {
  used = 0; if (!text.size) return ckit::result::ok;
  if (!capacity) return ckit::result::exhausted;
  out[0] = {0, text.size}; used = 1; return ckit::result::ok;
}
ckit::result split_directive(ckit::text_view text, ckit::token const*, size_t,
                            ckit::span* out, size_t capacity, size_t& used, void*) noexcept {
  used = 0;
  if (!text.size || text.data[0] != '#') return ckit::result::ok;
  if (!capacity) return ckit::result::exhausted;
  out[0] = {0, 6}; used = 1; return ckit::result::ok;
}
ckit::result no_frames(ckit::text_view, ckit::token const*, size_t,
                      ckit::span*, size_t, size_t& used, void*) noexcept {
  used = 0; return ckit::result::ok;
}
void retained_extents_and_frame_fences(size_t workers) noexcept {
  constexpr char text[] = "#take 3/*\n*/tail;\nkeep;\n";
  snapshot s{text}; s.add(ckit::token_kind::punctuation, "#");
  s.add(ckit::token_kind::identifier, "take"); s.add(ckit::token_kind::integer, "3");
  s.add(ckit::token_kind::identifier, "tail"); s.add(ckit::token_kind::punctuation, ";");
  s.add(ckit::token_kind::newline, "\n"); s.line(0, s.cursor); ordinary(s, "keep");
  ckit::span expected_directive = s.directives[0];
  size_t expected_tail_end = s.tokens[4].source.end;
  auto plan = options(); plan.frame_source = whole_frame;
  calls seen{}; ckit::graph g{plan}; install(g, seen);
  CHECK(g.add_rule({selection_rule_key, select, nullptr,
        ckit::kind_mask(ckit::region_kind::source_chunk)}) == ckit::result::ok);
  CHECK(g.set_source(ckit::literal(text), s.input()) == ckit::result::ok);
  CHECK(g.region_count() == 1 && g.region(0).kind == ckit::region_kind::source_chunk);
  auto parent = g.region(0).handle;
  memset(s.tokens, 0, sizeof s.tokens); memset(s.directives, 0, sizeof s.directives);
  settle(g, workers);
  CHECK(!g.source_visibility(parent).present && g.inspect(parent).state == ckit::availability::blocked);
  CHECK(g.publish_fact({}, selection_input, number(1)) == ckit::result::ok);
  settle(g, workers);
  auto pp = first(g, "#"), keep = first(g, "keep");
  CHECK(g.inspect(pp).parent == parent && g.inspect(keep).parent == parent);
  CHECK(g.inspect(pp).kind == ckit::region_kind::directive);
  CHECK(g.inspect(pp).source.begin == expected_directive.begin &&
        g.inspect(pp).source.end >= expected_tail_end &&
        g.inspect(pp).source.end <= expected_directive.end);
  bool tail = false;
  for (size_t i = 0; i < g.inspect(pp).token_count; ++i)
    if (ckit::equal(g.token_text(g.region_token(pp, i)), ckit::literal("tail"))) tail = true;
  CHECK(tail && g.source_visibility(parent).child_count == 2);
  actual_graph(g, pp); actual_graph(g, keep);
  CHECK(g.publish_fact({}, selection_input, number(0)) == ckit::result::ok);
  settle(g, workers);
  CHECK(!g.contains(pp) && !g.contains(keep));
  CHECK(g.source_visibility(parent).present && !g.source_visibility(parent).selected);
  CHECK(g.publish_fact({}, selection_input, number(1)) == ckit::result::ok);
  settle(g, workers);
  auto selected_again = g.inspect(first(g, "#")).source;
  CHECK(selected_again.begin == expected_directive.begin &&
        selected_again.end >= expected_tail_end && selected_again.end <= expected_directive.end);

  plan = options(); plan.frame_source = split_directive;
  calls fence_calls{}; ckit::graph fence{plan}; install(fence, fence_calls);
  snapshot base{"keep;\n"}; ordinary(base, "keep");
  CHECK(fence.set_source(ckit::literal("keep;\n"), base.input()) == ckit::result::ok);
  settle(fence, workers); auto old = retain(fence);
  constexpr char candidate[] = "#alpha 12\nkeep;\n";
  snapshot split{candidate}; directive(split, "alpha", "12"); ordinary(split, "keep");
  refused(fence, candidate, sizeof candidate - 1, split.input(), old);
}

void raw_api_and_framer_regression(size_t workers) noexcept {
  auto plan = options(); plan.frame_source = no_frames;
  calls seen{}; ckit::graph g{plan}; install(g, seen);
  CHECK(g.set_source(ckit::literal("raw;\n")) == ckit::result::ok);
  settle(g, workers); auto raw = first(g, "raw");
  CHECK(g.inspect(raw).kind == ckit::region_kind::declaration);
  CHECK(ckit::equal(g.token_text(g.region_token(raw, 0)), ckit::literal("raw")));
  actual_graph(g, raw);
  CHECK(g.replace(0, 3, ckit::literal("plain")) == ckit::result::ok);
  settle(g, workers); CHECK(!g.contains(raw)); actual_graph(g, first(g, "plain"));
  CHECK(g.append(ckit::literal("last;\n")) == ckit::result::ok);
  settle(g, workers); actual_graph(g, first(g, "last"));
}
} // namespace

int main() {
  constexpr size_t workers[]{1, 4};
  for (size_t n : workers) {
    ownership_noop_and_changed_contract(n);
    mapped_unaffected_reuse(n);
    validation_and_rollback(n);
    retained_extents_and_frame_fences(n);
    raw_api_and_framer_regression(n);
  }
  puts("C344 prepared input: ownership, lexical contracts, mapping, fences, rollback and raw regressions");
}
