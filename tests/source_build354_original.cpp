#include <ckit/core.hpp>

#include <stdio.h>
#include <string.h>

namespace {
int failures;
void check(bool condition, const char* label) {
  if (!condition) { fprintf(stderr, "core-source354: %s\n", label); ++failures; }
}

bool same_bytes(ckit::text_view actual, const void* expected, size_t size) {
  return actual.size == size && (!size || !memcmp(actual.data, expected, size));
}

struct source_snapshot {
  const char* address{};
  char bytes[256]{};
  size_t size{};
  uint64_t revision{}, topology{};
  explicit source_snapshot(ckit::graph const& graph) {
    const auto input = graph.source();
    address = input.data;
    size = input.size;
    if (size <= sizeof bytes && size) memcpy(bytes, input.data, size);
    revision = graph.source_revision();
    topology = graph.topology_revision();
  }
  bool preserved(ckit::graph const& graph) const {
    const auto input = graph.source();
    return size <= sizeof bytes && input.data == address &&
        same_bytes(input, bytes, size) && graph.source_revision() == revision &&
        graph.topology_revision() == topology;
  }
};

ckit::options bounded_options(size_t bytes) {
  ckit::options options;
  options.budget.source_bytes = bytes;
  options.budget.regions = 16;
  options.budget.tokens = 128;
  options.budget.facts = 32;
  options.budget.rules = 2;
  return options;
}

void binary_copy_and_borrowed_insertions() {
  ckit::graph graph(bounded_options(64));
  check(graph.valid(), "bounded graph construction");
  char input[] = {'A', 0, 'B', ';', '\n', 'C', ';', '\n'};
  const char expected_initial[] = {'A', 0, 'B', ';', '\n', 'C', ';', '\n'};
  check(graph.set_source({input, sizeof input}) == ckit::result::ok, "binary source admitted at explicit length");
  memset(input, 0x5c, sizeof input);
  check(same_bytes(graph.source(), expected_initial, sizeof expected_initial), "source owns exact input including bytes after NUL");

  const auto old = graph.source();
  const auto old_revision = graph.source_revision();
  const char expected_alias[] = {'A', 0, 'B', ';', '\n', 0, 'B', ';', ';', '\n'};
  check(graph.replace(5, 1, {old.data + 1, 3}) == ckit::result::ok, "insertion may borrow the current source bank");
  check(same_bytes(graph.source(), expected_alias, sizeof expected_alias), "prefix/borrowed insertion/suffix form exact binary result");
  check(graph.source_revision() > old_revision, "admitted changed source advances revision");

  const char insertion[] = {char(0x67), 0, char(0x8e), ';'};
  const char insertion_before[] = {char(0x67), 0, char(0x8e), ';'};
  const char expected_append[] = {'A', 0, 'B', ';', '\n', 0, 'B', ';', ';', '\n', char(0x67), 0, char(0x8e), ';'};
  check(graph.append({insertion, sizeof insertion}) == ckit::result::ok, "binary append with no forced terminator");
  check(same_bytes(graph.source(), expected_append, sizeof expected_append), "append preserves exact payload length and all bytes");
  check(!memcmp(insertion, insertion_before, sizeof insertion), "borrowed input remains immutable");

  const auto current = graph.source();
  check(graph.replace(0, current.size, {}) == ckit::result::ok, "erase to empty source");
  check(graph.source().size == 0, "empty edit has zero payload");
  check(graph.set_source({nullptr, 0}) == ckit::result::ok, "null empty source remains supported");
}

constexpr uint64_t input_key = 0x354001;
constexpr uint64_t output_key = 0x354002;
void mark_source(ckit::context& context, ckit::delta& delta, void*) noexcept {
  ckit::fact_value value;
  value.words[0] = context.bytes().size;
  (void)delta.emit(output_key, value);
}

ckit::region_handle containing(ckit::graph const& graph, const char* word) {
  const size_t length = strlen(word);
  for (size_t i = 0; i < graph.region_count(); ++i) {
    const auto view = graph.region(i);
    const auto bytes = graph.bytes(view.handle);
    for (size_t j = 0; j + length <= bytes.size; ++j) {
      if (!memcmp(bytes.data + j, word, length)) return view.handle;
    }
  }
  return {};
}

void refusal_preserves_owned_source_and_prepared_work() {
  ckit::graph graph(bounded_options(32));
  uint32_t rule_index{};
  check(graph.add_rule({0x354, mark_source, nullptr}, &rule_index) == ckit::result::ok, "register public source observer");
  constexpr char input[] = "alpha;\nbeta;\n";
  check(graph.set_source({input, sizeof input - 1}) == ckit::result::ok, "two independent source owners");
  const auto first = containing(graph, "alpha");
  const auto sibling = containing(graph, "beta");
  check(bool(first) && bool(sibling) && first != sibling, "identify owners from public source bytes");
  ckit::fact_value value;
  value.words[0] = 91;
  check(graph.publish_fact(first, input_key, value) == ckit::result::ok, "current first-owner input");
  check(graph.publish_fact(sibling, input_key, value) == ckit::result::ok, "current sibling input");
  ckit::delta prepared;
  check(graph.prepare(rule_index, first, prepared) == ckit::result::ok, "prepare current owned-source work");
  const source_snapshot before(graph);
  const auto first_view = graph.inspect(first);
  const auto sibling_view = graph.inspect(sibling);

  check(graph.replace(before.size + 1, 0, {"x", 1}) != ckit::result::ok, "out-of-range edit refused");
  check(before.preserved(graph), "bad begin preserves old address/bytes/revisions");
  check(graph.replace(1, before.size, {}) != ckit::result::ok, "oversized erased interval refused");
  check(before.preserved(graph), "bad erased extent preserves source");
  check(graph.replace(1, 0, {nullptr, 1}) != ckit::result::ok, "null positive insertion refused");
  check(before.preserved(graph), "null insertion preserves source");
  check(graph.replace(0, 0, {"x", ~size_t{0}}) != ckit::result::ok, "unrepresentable candidate length refused before reading");
  check(before.preserved(graph), "arithmetic refusal preserves source");
  const char too_large[33]{};
  check(graph.replace(0, 0, {too_large, sizeof too_large}) == ckit::result::exhausted, "consumer source budget is explicit");
  check(before.preserved(graph), "budget refusal preserves source");
  check(graph.contains(first) && graph.contains(sibling), "refusal retires no existing owner");
  check(graph.inspect(first).content_version == first_view.content_version &&
        graph.inspect(sibling).content_version == sibling_view.content_version, "refusal preserves owner content support");
  check(graph.fact(first, input_key).present && graph.fact(sibling, input_key).present, "refusal preserves existing owned facts");
  check(graph.commit(prepared) == ckit::result::ok, "refused candidate does not stale already prepared work");
  check(graph.fact(first, output_key).present, "prepared source work remains publishable");

  ckit::delta displaced;
  check(graph.prepare(rule_index, first, displaced) == ckit::result::ok, "prepare work before actual displacement");
  check(graph.replace(0, 5, {"omega", 5}) == ckit::result::ok, "admit a real changed-owner edit");
  constexpr char expected[] = "omega;\nbeta;\n";
  check(same_bytes(graph.source(), expected, sizeof expected - 1), "admitted replacement is exact");
  check(!graph.contains(first) && !graph.fact(first, output_key).present, "changed raw source owner and its old fact retire");
  check(graph.commit(displaced) != ckit::result::ok, "old prepared work cannot publish after actual source retirement");
  check(graph.contains(sibling) && graph.fact(sibling, input_key).present, "unchanged disjoint sibling retains its own support");
}

void exact_capacity_and_late_lexical_refusal() {
  {
    ckit::graph graph(bounded_options(16));
    const char exact[16] = {'a',';','\n','b',';','\n',' ',' ',' ',' ',' ',' ',' ',' ',' ',' '};
    check(graph.set_source({exact, sizeof exact}) == ckit::result::ok, "full source-byte budget accepts exact payload");
    const source_snapshot full(graph);
    check(graph.append({"x", 1}) == ckit::result::exhausted, "one byte past budget refuses");
    check(full.preserved(graph), "full-budget append refusal preserves exact source");
    check(graph.replace(0, 1, {"z", 1}) == ckit::result::ok, "equal-size edit at full budget needs no spare payload byte");
    check(graph.source().size == sizeof exact && graph.source().data[0] == 'z', "full-budget edit exact length");
  }
  auto options = bounded_options(64);
  options.prepared_input = true;
  ckit::graph graph(options);
  constexpr char input[] = "one;\ntwo;\n";
  const ckit::token tokens[] = {
    {ckit::token_kind::identifier, {0, 3}}, {ckit::token_kind::punctuation, {3, 4}},
    {ckit::token_kind::newline, {4, 5}}, {ckit::token_kind::identifier, {5, 8}},
    {ckit::token_kind::punctuation, {8, 9}}, {ckit::token_kind::newline, {9, 10}}
  };
  const ckit::lexical_input lexical{tokens, 6, false, nullptr, 0};
  check(graph.set_source({input, sizeof input - 1}, lexical) == ckit::result::ok, "public complete lexical snapshot");
  const source_snapshot before(graph);
  ckit::token late_bad[6];
  memcpy(late_bad, tokens, sizeof tokens);
  late_bad[5].source.end = sizeof input;
  const ckit::lexical_input bad_snapshot{late_bad, 6, false, nullptr, 0};
  check(graph.replace(0, 3, {"new", 3}, bad_snapshot) != ckit::result::ok, "late lexical endpoint refusal after valid replacement fragments");
  check(before.preserved(graph), "late lexical refusal cannot publish assembled candidate bytes");
  const ckit::span lines[] = {{0, 4}, {8, 11}};
  const ckit::lexical_input bad_directives{tokens, 6, false, lines, 2};
  check(graph.replace(0, 3, {"new", 3}, bad_directives) != ckit::result::ok, "late directive metadata refusal");
  check(before.preserved(graph), "late directive refusal preserves old ownership and revisions");
  check(graph.replace(0, 3, {"new", 3}, lexical) == ckit::result::ok, "same candidate accepted with valid complete metadata");
  constexpr char expected[] = "new;\ntwo;\n";
  check(same_bytes(graph.source(), expected, sizeof expected - 1), "accepted prepared replacement exact bytes");
}
} // namespace

int main() {
  binary_copy_and_borrowed_insertions();
  refusal_preserves_owned_source_and_prepared_work();
  exact_capacity_and_late_lexical_refusal();
  return failures ? 1 : 0;
}
