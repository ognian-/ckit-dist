#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <ckit/core.hpp>

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

[[noreturn]] void failed(char const* expression, int line) noexcept {
  fprintf(stderr, "test_core:%d: %s\n", line, expression);
  abort();
}

#define REQUIRE(expression) \
  do { if (!(expression)) failed(#expression, __LINE__); } while (false)

constexpr uint64_t syntax_ready = 11;
constexpr uint64_t binding_input = 12;
constexpr uint64_t scope_complete_input = 13;
constexpr uint64_t evaluated = 14;
constexpr uint64_t syntax_alternatives = 3;
constexpr uint64_t selected_alternative = 1;

ckit::fact_value number(uint64_t n) noexcept {
  ckit::fact_value value{};
  value.words[0] = n;
  return value;
}

ckit::options command_options() noexcept {
  ckit::options options{};
  options.initial_candidates = 7;
  return options;
}

bool first_is(ckit::context& context, char const* name) noexcept {
  return context.token_count() != 0 &&
      ckit::equal(context.text(context.token_at(0)), ckit::literal(name));
}

struct fixture_counts {
  uint64_t syntax{};
  uint64_t hold{};
  uint64_t ready{};
};

void increment(uint64_t& value) noexcept {
  __atomic_fetch_add(&value, uint64_t{1}, __ATOMIC_RELAXED);
}

// These are intentionally small KERNEL fixtures. Their binding and scope-closed
// inputs below are injected explicitly; they are not a C or larch3 frontend.
void syntax_rule(ckit::context& context, ckit::delta& delta,
                 void* opaque) noexcept {
  auto& counts = *static_cast<fixture_counts*>(opaque);
  increment(counts.syntax);
  if (context.token_count() == 0) {
    delta.fail("expected a fixture token");
    return;
  }
  delta.narrow(syntax_alternatives);
  REQUIRE(delta.emit(syntax_ready, number(1), ckit::fact_domain::syntax));
  delta.complete();
}

void semantic_rule(ckit::context& context, ckit::delta& delta,
                   void* opaque) noexcept {
  auto& counts = *static_cast<fixture_counts*>(opaque);
  bool hold = first_is(context, "hold");
  if (hold) increment(counts.hold);
  else increment(counts.ready);
  if (!context.read(syntax_ready).present) {
    delta.block();
    return;
  }
  if (hold) {
    auto binding = context.read({}, binding_input);
    if (!binding.present) {
      auto closed = context.read({}, scope_complete_input);
      if (!closed.present || closed.value.words[0] == 0) {
        delta.block();
      } else {
        auto token = context.token_at(0);
        delta.fail("fixture lookup absent after producer completion",
                   token.source);
      }
      return;
    }
    REQUIRE(delta.emit(evaluated, binding.value));
  } else {
    REQUIRE(delta.emit(evaluated, number(7)));
  }
  delta.narrow(selected_alternative);
  delta.complete();
}

void install_fixture(ckit::graph& graph, fixture_counts& counts,
                     uint32_t* syntax_index = nullptr,
                     uint32_t* semantic_index = nullptr) noexcept {
  REQUIRE(graph.add_rule({101, syntax_rule, &counts}, syntax_index) ==
          ckit::result::ok);
  REQUIRE(graph.add_rule({102, semantic_rule, &counts}, semantic_index) ==
          ckit::result::ok);
}

ckit::region_handle find_region(ckit::graph const& graph,
                                char const* first) noexcept {
  for (size_t i = 0; i < graph.region_count(); ++i) {
    auto region = graph.region(i);
    if (region.token_count &&
        ckit::equal(graph.token_text(graph.region_token(region.handle, 0)),
                    ckit::literal(first))) return region.handle;
  }
  failed("fixture region found", __LINE__);
}

void require_value(ckit::graph const& graph, ckit::region_handle owner,
                    uint64_t value) noexcept {
  auto fact = graph.fact(owner, evaluated);
  REQUIRE(fact.present);
  REQUIRE(fact.domain == ckit::fact_domain::semantic);
  REQUIRE(fact.value.words[0] == value);
}

void test_independent_progress_wakeup_and_noop() noexcept {
  fixture_counts counts{};
  ckit::graph graph{command_options()};
  REQUIRE(graph.valid());
  install_fixture(graph, counts);
  REQUIRE(graph.set_source(ckit::literal("hold;\nready;\n")) ==
          ckit::result::ok);
  REQUIRE(graph.region_count() == 2);
  auto hold = find_region(graph, "hold");
  auto ready = find_region(graph, "ready");
  REQUIRE(graph.inspect(hold).candidates == 7);

  auto initial = graph.run(4);
  REQUIRE(initial.status == ckit::result::ok);
  REQUIRE(graph.inspect(hold).state == ckit::availability::blocked);
  REQUIRE(graph.inspect(hold).candidates == syntax_alternatives);
  REQUIRE(!graph.fact(hold, evaluated).present);
  REQUIRE(graph.inspect(ready).state == ckit::availability::complete);
  REQUIRE(graph.inspect(ready).candidates == selected_alternative);
  require_value(graph, ready, 7);
  REQUIRE(graph.fact(ready, syntax_ready).domain == ckit::fact_domain::syntax);
  auto ready_calls = counts.ready;
  auto ready_version = graph.fact(ready, evaluated).version;
  auto ready_content = graph.inspect(ready).content_version;
  auto ready_handle = graph.inspect(ready).handle;

  // The absent read was recorded: an explicitly injected prerequisite wakes
  // the waiting region, not the independent already-complete region.
  REQUIRE(graph.publish_fact({}, binding_input, number(42)) == ckit::result::ok);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  require_value(graph, hold, 42);
  REQUIRE(graph.inspect(hold).state == ckit::availability::complete);
  REQUIRE(graph.inspect(hold).candidates == selected_alternative);
  REQUIRE(counts.ready == ready_calls);
  REQUIRE(graph.inspect(ready).handle == ready_handle);
  REQUIRE(graph.inspect(ready).content_version == ready_content);
  REQUIRE(graph.fact(ready, evaluated).version == ready_version);

  auto calls = graph.counters().rule_calls;
  auto input_version = graph.fact({}, binding_input).version;
  REQUIRE(graph.publish_fact({}, binding_input, number(42)) == ckit::result::ok);
  REQUIRE(graph.run(1).status == ckit::result::ok);
  REQUIRE(graph.counters().rule_calls == calls);
  REQUIRE(graph.fact({}, binding_input).version == input_version);

  // Changing a fact retires dependent output immediately, before recomputation.
  auto previous_result = graph.fact(hold, evaluated).version;
  REQUIRE(graph.publish_fact({}, binding_input, number(43)) == ckit::result::ok);
  REQUIRE(!graph.fact(hold, evaluated).present);
  REQUIRE(graph.fact(ready, evaluated).present);
  REQUIRE(graph.run(1).status == ckit::result::ok);
  require_value(graph, hold, 43);
  REQUIRE(graph.fact(hold, evaluated).version != previous_result);
  REQUIRE(counts.ready == ready_calls);
  printf("kernel: independent progress, dependency wakeup and no-op reuse\n");
}

void test_pending_and_completed_negative_are_distinct() noexcept {
  fixture_counts counts{};
  ckit::graph graph{command_options()};
  install_fixture(graph, counts);
  REQUIRE(graph.set_source(ckit::literal("hold;")) == ckit::result::ok);
  auto hold = find_region(graph, "hold");
  REQUIRE(graph.run().status == ckit::result::ok);
  REQUIRE(graph.inspect(hold).state == ckit::availability::blocked);
  REQUIRE(graph.region_diagnostic(hold).message[0] == '\0');

  REQUIRE(graph.publish_fact({}, scope_complete_input, number(0)) ==
          ckit::result::ok);
  REQUIRE(graph.run().status == ckit::result::ok);
  REQUIRE(graph.inspect(hold).state == ckit::availability::blocked);
  REQUIRE(graph.region_diagnostic(hold).message[0] == '\0');

  REQUIRE(graph.publish_fact({}, scope_complete_input, number(1)) ==
          ckit::result::ok);
  auto negative = graph.run();
  REQUIRE(negative.status == ckit::result::ok);
  REQUIRE(graph.inspect(hold).state == ckit::availability::error);
  auto diagnostic = graph.region_diagnostic(hold);
  REQUIRE(strstr(diagnostic.message, "producer completion") != nullptr);
  REQUIRE(diagnostic.source.begin == 0);
  REQUIRE(diagnostic.source.end == 4);
  REQUIRE(!graph.fact(hold, evaluated).present);

  // The diagnostic itself depended on absence and must be retired on arrival.
  REQUIRE(graph.publish_fact({}, binding_input, number(9)) == ckit::result::ok);
  REQUIRE(graph.region_diagnostic(hold).message[0] == '\0');
  REQUIRE(graph.run().status == ckit::result::ok);
  REQUIRE(graph.inspect(hold).state == ckit::availability::complete);
  require_value(graph, hold, 9);
  printf("kernel: pending lookup versus explicit completed absence\n");
}

void test_prepare_versions_duplicate_and_deduplication() noexcept {
  fixture_counts counts{};
  ckit::graph graph{command_options()};
  uint32_t syntax_index{}, semantic_index{};
  install_fixture(graph, counts, &syntax_index, &semantic_index);
  REQUIRE(graph.set_source(ckit::literal("hold;\nready;")) ==
          ckit::result::ok);
  REQUIRE(graph.run().status == ckit::result::ok);
  auto hold = find_region(graph, "hold");
  auto ready = find_region(graph, "ready");

  // An absent read has a version too: the formerly-blocked prepared result is
  // stale if its prerequisite appears before publication.
  ckit::delta missing;
  REQUIRE(graph.prepare(semantic_index, hold, missing) == ckit::result::ok);
  REQUIRE(missing.state() == ckit::availability::blocked);
  REQUIRE(graph.publish_fact({}, binding_input, number(42)) == ckit::result::ok);
  REQUIRE(graph.commit(missing) == ckit::result::stale);
  REQUIRE(graph.run().status == ckit::result::ok);
  require_value(graph, hold, 42);

  ckit::delta observed;
  REQUIRE(graph.prepare(semantic_index, hold, observed) == ckit::result::ok);
  auto stale_before = graph.counters().stale_rejected;
  REQUIRE(graph.publish_fact({}, binding_input, number(43)) == ckit::result::ok);
  REQUIRE(graph.commit(observed) == ckit::result::stale);
  REQUIRE(graph.counters().stale_rejected == stale_before + 1);
  REQUIRE(!graph.fact(hold, evaluated).present);
  REQUIRE(graph.run().status == ckit::result::ok);
  require_value(graph, hold, 43);

  ckit::delta duplicate;
  REQUIRE(graph.prepare(semantic_index, ready, duplicate) == ckit::result::ok);
  REQUIRE(graph.commit(duplicate) == ckit::result::ok);
  auto duplicates = graph.counters().duplicate_rejected;
  REQUIRE(graph.commit(duplicate) == ckit::result::duplicate);
  REQUIRE(graph.counters().duplicate_rejected == duplicates + 1);

  // Multiple notifications of one scheduled (rule, subject) have one effect.
  REQUIRE(graph.run().status == ckit::result::ok);
  auto calls = graph.counters().rule_calls;
  auto deduplicated = graph.counters().queue_deduplicated;
  REQUIRE(graph.enqueue(semantic_index, ready) == ckit::result::ok);
  REQUIRE(graph.enqueue(semantic_index, ready) == ckit::result::ok);
  REQUIRE(graph.enqueue(semantic_index, ready) == ckit::result::ok);
  REQUIRE(graph.run().status == ckit::result::ok);
  REQUIRE(graph.counters().rule_calls == calls + 1);
  REQUIRE(graph.counters().queue_deduplicated >= deduplicated + 2);

  // Reapplying a coarser rule cannot broaden candidates or wake consumers when
  // it republishes the identical syntax fact within unchanged inputs.
  auto semantic_calls = counts.ready;
  REQUIRE(graph.enqueue(syntax_index, ready) == ckit::result::ok);
  REQUIRE(graph.run().status == ckit::result::ok);
  REQUIRE(graph.inspect(ready).candidates == selected_alternative);
  REQUIRE(counts.ready == semantic_calls);

  ckit::delta edited;
  REQUIRE(graph.prepare(syntax_index, ready, edited) == ckit::result::ok);
  auto old = graph.inspect(ready);
  auto revision = graph.source_revision();
  REQUIRE(graph.replace(old.source.begin, old.source.end - old.source.begin,
                        ckit::literal("changed;")) == ckit::result::ok);
  REQUIRE(graph.source_revision() > revision);
  REQUIRE(!graph.contains(ready));
  REQUIRE(graph.commit(edited) == ckit::result::stale);
  REQUIRE(graph.fact(ready, evaluated).present == false);
  auto changed = find_region(graph, "changed");
  REQUIRE(changed != ready);
  REQUIRE(graph.contains(hold));
  REQUIRE(graph.run().status == ckit::result::ok);
  require_value(graph, changed, 7);
  printf("kernel: fact/source versions, stale publication and deduplicated work\n");
}

void test_local_edit_and_mapped_sibling_reuse() noexcept {
  fixture_counts counts{};
  ckit::graph graph{command_options()};
  uint32_t semantic_index{};
  install_fixture(graph, counts, nullptr, &semantic_index);
  REQUIRE(graph.set_source(ckit::literal("ready;\nother;\nthird;\n")) ==
          ckit::result::ok);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  auto ready = find_region(graph, "ready");
  auto other = find_region(graph, "other");
  auto third = find_region(graph, "third");
  auto other_view = graph.inspect(other);
  auto third_view = graph.inspect(third);
  auto other_fact = graph.fact(other, evaluated);
  auto third_fact = graph.fact(third, evaluated);
  ckit::delta unaffected_prepared;
  REQUIRE(graph.prepare(semantic_index, third, unaffected_prepared) ==
          ckit::result::ok);
  auto before = graph.counters();
  auto ready_view = graph.inspect(ready);
  REQUIRE(graph.replace(ready_view.source.begin,
                        ready_view.source.end - ready_view.source.begin,
                        ckit::literal("longer_ready;")) == ckit::result::ok);
  REQUIRE(!graph.contains(ready));
  REQUIRE(graph.contains(other));
  REQUIRE(graph.contains(third));
  REQUIRE(graph.inspect(other).content_version == other_view.content_version);
  REQUIRE(graph.inspect(third).content_version == third_view.content_version);
  REQUIRE(graph.inspect(other).source.begin > other_view.source.begin);
  REQUIRE(graph.fact(other, evaluated).version == other_fact.version);
  REQUIRE(graph.fact(third, evaluated).version == third_fact.version);
  require_value(graph, other, 7);
  require_value(graph, third, 7);
  // Whole-source revision changed, but neither this subject nor any observed
  // fact changed. Rejecting it solely for the global revision would be wrong.
  REQUIRE(graph.commit(unaffected_prepared) == ckit::result::ok);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  auto after = graph.counters();
  auto incremental_calls = after.rule_calls - before.rule_calls;
  REQUIRE(incremental_calls > 0);
  REQUIRE(after.reused_regions >= before.reused_regions + 2);

  fixture_counts fresh_counts{};
  ckit::graph fresh{command_options()};
  install_fixture(fresh, fresh_counts);
  REQUIRE(fresh.set_source(graph.source()) == ckit::result::ok);
  REQUIRE(fresh.run(4).status == ckit::result::ok);
  REQUIRE(incremental_calls < fresh.counters().rule_calls);
  printf("kernel: local edit reused two mapped siblings (%llu versus %llu calls)\n",
         static_cast<unsigned long long>(incremental_calls),
         static_cast<unsigned long long>(fresh.counters().rule_calls));
}

void test_append_need_input_and_lexical_spans() noexcept {
  fixture_counts counts{};
  ckit::graph graph{command_options()};
  install_fixture(graph, counts);
  REQUIRE(graph.set_source(ckit::literal("ready;\nload \"part")) ==
          ckit::result::ok);
  auto ready = find_region(graph, "ready");
  auto load = find_region(graph, "load");
  REQUIRE(graph.inspect(load).state == ckit::availability::need_input);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  require_value(graph, ready, 7);
  REQUIRE(!graph.fact(load, evaluated).present);
  auto stable_fact = graph.fact(ready, evaluated);
  auto stable_view = graph.inspect(ready);
  REQUIRE(graph.append(ckit::literal(" two\";\n")) == ckit::result::ok);
  REQUIRE(graph.contains(ready));
  REQUIRE(graph.inspect(ready).content_version == stable_view.content_version);
  REQUIRE(graph.fact(ready, evaluated).version == stable_fact.version);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  auto completed = find_region(graph, "load");
  REQUIRE(graph.inspect(completed).state == ckit::availability::complete);
  REQUIRE(graph.inspect(completed).token_count >= 2);
  auto quoted = graph.region_token(completed, 1);
  REQUIRE(quoted.kind == ckit::token_kind::quoted);
  REQUIRE(ckit::equal(graph.token_text(quoted), ckit::literal("\"part two\"")));
  REQUIRE(graph.line_at(quoted.source.begin) == 2);
  REQUIRE(graph.inspect(ready).handle == ready);
  printf("kernel: incremental append, NeedInput and retained lexical spans\n");
}

void test_unfinished_comment_is_live_incomplete_input() noexcept {
  fixture_counts counts{};
  ckit::graph graph{command_options()};
  install_fixture(graph, counts);
  REQUIRE(graph.set_source(ckit::literal("/*")) == ckit::result::ok);
  REQUIRE(graph.region_count() == 1);
  REQUIRE(graph.region(0).state == ckit::availability::need_input);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(graph.counters().rule_calls == 0);
  REQUIRE(graph.append(ckit::literal("*/\n")) == ckit::result::ok);
  REQUIRE(graph.region_count() == 0);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(graph.counters().rule_calls == 0);

  REQUIRE(graph.set_source(ckit::literal("ready;\n/*")) == ckit::result::ok);
  REQUIRE(graph.region_count() == 2);
  REQUIRE(graph.region(1).state == ckit::availability::need_input);
  auto ready = find_region(graph, "ready");
  REQUIRE(graph.run(4).status == ckit::result::ok);
  require_value(graph, ready, 7);
  auto ready_version = graph.fact(ready, evaluated).version;
  auto calls = graph.counters().rule_calls;
  REQUIRE(graph.append(ckit::literal("*/\n")) == ckit::result::ok);
  REQUIRE(graph.region_count() == 1);
  REQUIRE(graph.contains(ready));
  REQUIRE(graph.fact(ready, evaluated).version == ready_version);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(graph.counters().rule_calls == calls);
  puts("kernel: unfinished comments request input without dispatching effects");
}

void require_delimiter_error(ckit::coarse_mode mode, char const* source,
                              char const* offending) noexcept {
  auto options = command_options();
  options.mode = mode;
  fixture_counts counts{};
  ckit::graph graph{options};
  install_fixture(graph, counts);
  auto text = ckit::literal(source);
  REQUIRE(graph.set_source(text) == ckit::result::ok);
  REQUIRE(graph.region_count() >= 1);
  REQUIRE(graph.region(0).state == ckit::availability::error);
  auto diagnostic = graph.region_diagnostic(graph.region(0).handle);
  REQUIRE(diagnostic.message[0] != '\0');
  REQUIRE(strstr(diagnostic.message, "delimiter") != nullptr);
  auto token = strstr(source, offending);
  REQUIRE(token != nullptr);
  REQUIRE(diagnostic.source.begin == static_cast<size_t>(token - source));
  REQUIRE(diagnostic.source.end == diagnostic.source.begin + 1);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(graph.region(0).state == ckit::availability::error);
  // A known-invalid prefix is not merely an incomplete command, and a coarse
  // error must not be overwritten by a permissive language fixture callback.
  REQUIRE(graph.counters().rule_calls == 0);
  REQUIRE(!graph.fact(graph.region(0).handle, evaluated).present);
}

void require_delimiter_prefix_resumes(ckit::coarse_mode mode,
                                       char const* prefix,
                                       char const* suffix) noexcept {
  auto options = command_options();
  options.mode = mode;
  fixture_counts counts{};
  ckit::graph graph{options};
  install_fixture(graph, counts);
  REQUIRE(graph.set_source(ckit::literal(prefix)) == ckit::result::ok);
  REQUIRE(graph.region_count() == 1);
  REQUIRE(graph.region(0).state == ckit::availability::need_input);
  REQUIRE(graph.region_diagnostic(graph.region(0).handle).message[0] == '\0');
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(graph.counters().rule_calls == 0);
  REQUIRE(graph.append(ckit::literal(suffix)) == ckit::result::ok);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(graph.region_count() == 1);
  REQUIRE(graph.region(0).state == ckit::availability::complete);
  REQUIRE(graph.counters().rule_calls > 0);
  require_value(graph, graph.region(0).handle, 7);
}

void test_mismatched_delimiters_are_errors_not_incomplete() noexcept {
  require_delimiter_error(ckit::coarse_mode::commands,
                            "load(a,\"x\"]\n", "]");
  require_delimiter_error(ckit::coarse_mode::commands, "[)\n", ")");
  require_delimiter_error(ckit::coarse_mode::commands, ")\n", ")");
  require_delimiter_error(ckit::coarse_mode::c_units,
                            "int f(void] { return 1; }\n", "]");
  require_delimiter_error(ckit::coarse_mode::c_units,
                            "int f(void) { return (1]; }\n", "]");
  // These use intentionally permissive kernel fixture rules after closure;
  // they prove coarse readiness, not the syntax/semantics of either consumer.
  require_delimiter_prefix_resumes(ckit::coarse_mode::commands,
                                     "load(a,\"x\"\n", ");\n");
  require_delimiter_prefix_resumes(ckit::coarse_mode::c_units,
                                     "int f(void) { return 1;\n", "}\n");
  puts("kernel: mismatched delimiters are invalid; open prefixes can resume");
}

void nested_refinement_rule(ckit::context& context, ckit::delta& delta,
                             void*) noexcept {
  auto owner = context.subject().handle;
  auto count = context.owner().grammarlet_count(owner);
  REQUIRE(count >= 2);
  REQUIRE(delta.narrow_grammarlet(0, 3));
  for (size_t i = 1; i < count; ++i) {
    auto grammarlet = context.owner().grammarlet(owner, i);
    uint64_t mask = grammarlet.kind == ckit::grammarlet_kind::parentheses ? 3 :
                    grammarlet.kind == ckit::grammarlet_kind::brackets ? 5 : 6;
    REQUIRE(delta.narrow_grammarlet(static_cast<uint32_t>(i), mask));
  }
  if (first_is(context, "hold") && !context.read({}, binding_input).present) {
    delta.block();
    return;
  }
  REQUIRE(delta.narrow_grammarlet(0, 1));
  for (size_t i = 1; i < count; ++i)
    if (context.owner().grammarlet(owner, i).kind == ckit::grammarlet_kind::braces)
      REQUIRE(delta.narrow_grammarlet(static_cast<uint32_t>(i), 2));
  REQUIRE(delta.emit(evaluated, number(7)));
  delta.complete();
}

void require_nested_shape(ckit::graph const& graph,
                           ckit::region_handle owner,
                           bool refined) noexcept {
  REQUIRE(graph.grammarlet_count(owner) == 4);
  auto root = graph.grammarlet(owner, 0);
  REQUIRE(!root.parent);
  REQUIRE(root.kind == ckit::grammarlet_kind::region);
  REQUIRE(root.candidates == (refined ? 1 : 3));
  ckit::grammarlet_kind kinds[] = {ckit::grammarlet_kind::region,
      ckit::grammarlet_kind::parentheses, ckit::grammarlet_kind::brackets,
      ckit::grammarlet_kind::braces};
  uint64_t masks[] = {uint64_t(refined ? 1 : 3), 3, 5,
                      uint64_t(refined ? 2 : 6)};
  for (size_t i = 0; i < 4; ++i) {
    auto node = graph.grammarlet(owner, i);
    REQUIRE(node.handle.owner == owner);
    REQUIRE(node.handle.index == i);
    REQUIRE(node.kind == kinds[i]);
    REQUIRE(node.closed);
    REQUIRE(node.candidates == masks[i]);
    REQUIRE(node.first_token + node.token_count <= graph.inspect(owner).token_count);
    if (i > 0) {
      auto parent = graph.grammarlet(owner, i - 1);
      REQUIRE(node.parent == parent.handle);
      REQUIRE(node.source.begin >= parent.source.begin);
      REQUIRE(node.source.end <= parent.source.end);
    }
  }
}

void test_nested_grammarlet_graph_and_candidate_refinement() noexcept {
  auto options = command_options();
  ckit::graph serial{options}, parallel{options};
  REQUIRE(serial.add_rule({601, nested_refinement_rule, nullptr}) ==
          ckit::result::ok);
  REQUIRE(parallel.add_rule({601, nested_refinement_rule, nullptr}) ==
          ckit::result::ok);
  auto source = ckit::literal("hold (a[{}]);\nready (b[{}]);\n");
  REQUIRE(serial.set_source(source) == ckit::result::ok);
  REQUIRE(parallel.set_source(source) == ckit::result::ok);
  REQUIRE(serial.run(1).status == ckit::result::ok);
  REQUIRE(parallel.run(4).status == ckit::result::ok);
  auto a_hold = find_region(serial, "hold");
  auto b_hold = find_region(parallel, "hold");
  auto a_ready = find_region(serial, "ready");
  auto b_ready = find_region(parallel, "ready");
  require_nested_shape(serial, a_hold, false);
  require_nested_shape(parallel, b_hold, false);
  require_nested_shape(serial, a_ready, true);
  require_nested_shape(parallel, b_ready, true);
  REQUIRE(serial.inspect(a_hold).state == ckit::availability::blocked);
  REQUIRE(parallel.inspect(b_hold).state == ckit::availability::blocked);
  auto ready_fact = parallel.fact(b_ready, evaluated);
  REQUIRE(serial.publish_fact({}, binding_input, number(1)) == ckit::result::ok);
  REQUIRE(parallel.publish_fact({}, binding_input, number(1)) == ckit::result::ok);
  REQUIRE(serial.run(1).status == ckit::result::ok);
  REQUIRE(parallel.run(4).status == ckit::result::ok);
  require_nested_shape(serial, a_hold, true);
  require_nested_shape(parallel, b_hold, true);
  REQUIRE(parallel.fact(b_ready, evaluated).version == ready_fact.version);

  // Rebuilding the containment table after editing another region must retain
  // this owner's nested identities and masks, not only its flat root result.
  auto a_edited = serial.inspect(a_hold);
  auto b_edited = parallel.inspect(b_hold);
  REQUIRE(serial.replace(a_edited.source.begin,
                          a_edited.source.end - a_edited.source.begin,
                          ckit::literal("ready (a);")) == ckit::result::ok);
  REQUIRE(parallel.replace(b_edited.source.begin,
                            b_edited.source.end - b_edited.source.begin,
                            ckit::literal("ready (a);")) == ckit::result::ok);
  REQUIRE(serial.contains(a_ready));
  REQUIRE(parallel.contains(b_ready));
  require_nested_shape(serial, a_ready, true);
  require_nested_shape(parallel, b_ready, true);
  REQUIRE(parallel.fact(b_ready, evaluated).version == ready_fact.version);
  REQUIRE(serial.run(1).status == ckit::result::ok);
  REQUIRE(parallel.run(4).status == ckit::result::ok);
  puts("kernel: nested grammarlet containment and dependency-refined candidates");
}

void coarse_rule(ckit::context& context, ckit::delta& delta,
                 void*) noexcept {
  delta.narrow(selected_alternative);
  REQUIRE(delta.emit(evaluated, number(context.token_count())));
  delta.complete();
}

void test_structural_delimiter_repair() noexcept {
  ckit::options options{};
  options.mode = ckit::coarse_mode::c_units;
  options.initial_candidates = 7;
  ckit::graph graph{options};
  REQUIRE(graph.add_rule({301, coarse_rule, nullptr}) == ckit::result::ok);
  REQUIRE(graph.set_source(ckit::literal(
      "int stable(void) { return 7; }\nint edited(void) { return 1; }\n")) ==
          ckit::result::ok);
  REQUIRE(graph.region_count() == 2);
  auto stable = graph.region(0).handle;
  auto edited = graph.region(1).handle;
  REQUIRE(graph.run(4).status == ckit::result::ok);
  auto stable_view = graph.inspect(stable);
  auto stable_fact = graph.fact(stable, evaluated);
  auto changed_view = graph.inspect(edited);
  size_t closing = changed_view.source.end;
  while (closing > changed_view.source.begin &&
         graph.source().data[closing - 1] != '}') --closing;
  REQUIRE(closing > changed_view.source.begin);
  --closing;

  // This is a kernel structural-token fixture, not a claim that the tiny C
  // consumer supports a general delimiter-producing macro preprocessor.
  REQUIRE(graph.replace(closing, 1, ckit::literal("")) == ckit::result::ok);
  REQUIRE(graph.contains(stable));
  REQUIRE(graph.fact(stable, evaluated).version == stable_fact.version);
  REQUIRE(graph.inspect(stable).content_version == stable_view.content_version);
  REQUIRE(!graph.contains(edited));
  REQUIRE(graph.region_count() == 2);
  auto unfinished = graph.region(1).handle;
  REQUIRE(graph.inspect(unfinished).state == ckit::availability::need_input);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(!graph.fact(unfinished, evaluated).present);

  REQUIRE(graph.replace(closing, 0, ckit::literal("}")) == ckit::result::ok);
  REQUIRE(graph.region_count() == 2);
  REQUIRE(graph.contains(stable));
  REQUIRE(graph.fact(stable, evaluated).version == stable_fact.version);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  auto repaired = graph.region(1);
  REQUIRE(repaired.state == ckit::availability::complete);
  REQUIRE(graph.fact(repaired.handle, evaluated).present);
  REQUIRE(repaired.token_count == changed_view.token_count);
  REQUIRE(graph.inspect(stable).content_version == stable_view.content_version);
  printf("kernel: structural delimiter repair retained unaffected grammarlet\n");
}

void test_explicit_invalidation_preserves_handle_not_facts() noexcept {
  fixture_counts counts{};
  ckit::graph graph{command_options()};
  install_fixture(graph, counts);
  REQUIRE(graph.set_source(ckit::literal("ready;")) == ckit::result::ok);
  REQUIRE(graph.run().status == ckit::result::ok);
  auto handle = find_region(graph, "ready");
  auto view = graph.inspect(handle);
  auto revision = graph.source_revision();
  auto fact = graph.fact(handle, evaluated);
  REQUIRE(graph.invalidate(handle) == ckit::result::ok);
  REQUIRE(graph.contains(handle));
  REQUIRE(graph.inspect(handle).handle.generation == handle.generation);
  REQUIRE(graph.source_revision() == revision);
  REQUIRE(graph.inspect(handle).content_version > view.content_version);
  REQUIRE(graph.inspect(handle).candidates == 7);
  REQUIRE(!graph.fact(handle, evaluated).present);
  REQUIRE(graph.run().status == ckit::result::ok);
  require_value(graph, handle, 7);
  REQUIRE(graph.fact(handle, evaluated).version != fact.version);
  printf("kernel: source revisions, owner generations and fact versions differ\n");
}

void test_missing_fact_aba_rejects_stale_preparation() noexcept {
  fixture_counts counts{};
  ckit::graph graph{command_options()};
  uint32_t semantic_index{};
  install_fixture(graph, counts, nullptr, &semantic_index);
  REQUIRE(graph.set_source(ckit::literal("hold;")) == ckit::result::ok);
  REQUIRE(graph.run().status == ckit::result::ok);
  auto owner = find_region(graph, "hold");
  REQUIRE(!graph.fact({}, binding_input).present);
  ckit::delta absent_before;
  REQUIRE(graph.prepare(semantic_index, owner, absent_before) == ckit::result::ok);
  REQUIRE(absent_before.state() == ckit::availability::blocked);
  REQUIRE(graph.publish_fact({}, binding_input, number(42)) == ckit::result::ok);
  REQUIRE(graph.erase_fact({}, binding_input) == ckit::result::ok);
  REQUIRE(!graph.fact({}, binding_input).present);
  REQUIRE(graph.commit(absent_before) == ckit::result::stale);
  REQUIRE(graph.run().status == ckit::result::ok);
  REQUIRE(graph.inspect(owner).state == ckit::availability::blocked);
  REQUIRE(!graph.fact(owner, evaluated).present);
  puts("kernel: absence/presence/absence retains version history for stale checks");
}

void overflowing_reads(ckit::context& context, ckit::delta& delta,
                       void*) noexcept {
  for (size_t i = 0; i <= ckit::delta::max_reads; ++i)
    (void)context.read({}, 1000 + i);
  REQUIRE(delta.emit(evaluated, number(123)));
  delta.complete();
}

void test_dependency_capture_limit_does_not_partially_publish() noexcept {
  ckit::graph graph;
  uint32_t index{};
  REQUIRE(graph.add_rule({401, overflowing_reads, nullptr}, &index) ==
          ckit::result::ok);
  REQUIRE(graph.set_source(ckit::literal("ready;")) == ckit::result::ok);
  auto owner = graph.region(0).handle;
  ckit::delta over_budget;
  auto prepared = graph.prepare(index, owner, over_budget);
  REQUIRE(prepared == ckit::result::ok || prepared == ckit::result::exhausted);
  if (prepared == ckit::result::ok)
    REQUIRE(graph.commit(over_budget) == ckit::result::exhausted);
  REQUIRE(!graph.fact(owner, evaluated).present);
  puts("kernel: dependency capture overflow cannot publish partial work");
}

struct remote_fixture {
  ckit::region_handle provider{};
  uint64_t reader_calls{};
};

void remote_reader_rule(ckit::context& context, ckit::delta& delta,
                        void* opaque) noexcept {
  auto& fixture = *static_cast<remote_fixture*>(opaque);
  if (!first_is(context, "reader")) {
    delta.complete();
    return;
  }
  increment(fixture.reader_calls);
  auto absent = context.read(fixture.provider, 900);
  if (!context.owner().contains(fixture.provider)) {
    delta.fail("fixture provider owner was retired", context.token_at(0).source);
    return;
  }
  REQUIRE(!absent.present);
  // A partial fact about a live provider, not a completed negative lookup.
  REQUIRE(delta.emit(evaluated, number(1)));
  delta.block();
}

void test_retiring_owner_invalidates_even_its_absent_reads() noexcept {
  remote_fixture fixture{};
  ckit::graph graph;
  REQUIRE(graph.add_rule({402, remote_reader_rule, &fixture}) ==
          ckit::result::ok);
  REQUIRE(graph.set_source(ckit::literal("provider;\nreader;\n")) ==
          ckit::result::ok);
  fixture.provider = find_region(graph, "provider");
  auto reader = find_region(graph, "reader");
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(graph.inspect(reader).state == ckit::availability::blocked);
  require_value(graph, reader, 1);
  auto calls = fixture.reader_calls;
  auto old_provider = graph.inspect(fixture.provider);
  REQUIRE(graph.replace(old_provider.source.begin,
                        old_provider.source.end - old_provider.source.begin,
                        ckit::literal("replacement;")) == ckit::result::ok);
  REQUIRE(!graph.contains(fixture.provider));
  REQUIRE(graph.contains(reader));
  REQUIRE(!graph.fact(reader, evaluated).present);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(fixture.reader_calls > calls);
  REQUIRE(graph.inspect(reader).state == ckit::availability::error);
  REQUIRE(strstr(graph.region_diagnostic(reader).message, "retired") != nullptr);
  puts("kernel: owner retirement invalidates readers of absent facts");
}

void test_limits_and_rejected_mutations() noexcept {
  ckit::options tiny{};
  tiny.budget.memory_bytes = 1;
  {
    ckit::graph rejected{tiny};
    REQUIRE(!rejected.valid());
    REQUIRE(rejected.set_source(ckit::literal("ready;")) != ckit::result::ok);
  }

  auto options = command_options();
  options.budget.source_bytes = 32;
  options.budget.regions = 2;
  options.budget.tokens = 16;
  fixture_counts counts{};
  ckit::graph graph{options};
  REQUIRE(graph.valid());
  install_fixture(graph, counts);
  REQUIRE(graph.set_source(ckit::literal("ready;")) == ckit::result::ok);
  REQUIRE(graph.run().status == ckit::result::ok);
  auto owner = find_region(graph, "ready");
  auto source_revision = graph.source_revision();
  REQUIRE(graph.append(ckit::literal(
      "this replacement cannot fit into the caller source budget;")) ==
          ckit::result::exhausted);
  REQUIRE(graph.contains(owner));
  REQUIRE(graph.source_revision() == source_revision);
  REQUIRE(ckit::equal(graph.source(), ckit::literal("ready;")));
  require_value(graph, owner, 7);
  REQUIRE(graph.append(ckit::literal("\none;\ntwo;")) ==
          ckit::result::exhausted);
  REQUIRE(graph.contains(owner));
  REQUIRE(graph.source_revision() == source_revision);
  REQUIRE(ckit::equal(graph.source(), ckit::literal("ready;")));
  require_value(graph, owner, 7);
  REQUIRE(graph.replace(100, 0, ckit::literal("x")) ==
          ckit::result::invalid_argument);
  REQUIRE(graph.replace(0, 100, ckit::literal("x")) ==
          ckit::result::invalid_argument);
  REQUIRE(graph.contains(owner));
  REQUIRE(graph.source_revision() == source_revision);
  auto counters = graph.counters();
  REQUIRE(counters.live_bytes > 0);
  REQUIRE(counters.peak_bytes >= counters.live_bytes);
  REQUIRE(counters.reserved_bytes <= options.budget.memory_bytes);
  REQUIRE(counters.live_facts >= 2);
  printf("kernel: explicit ownership limits and rejected-mutation preservation\n");
}

void test_serial_parallel_normalized_equivalence() noexcept {
  fixture_counts serial_counts{}, parallel_counts{};
  auto options = command_options();
  ckit::graph serial{options}, parallel{options};
  install_fixture(serial, serial_counts);
  install_fixture(parallel, parallel_counts);
  auto source = ckit::literal("ready;\nother;\nhold;\nthird;\n");
  REQUIRE(serial.set_source(source) == ckit::result::ok);
  REQUIRE(parallel.set_source(source) == ckit::result::ok);
  REQUIRE(serial.run(1).status == ckit::result::ok);
  REQUIRE(parallel.run(4).status == ckit::result::ok);
  REQUIRE(serial.publish_fact({}, binding_input, number(42)) == ckit::result::ok);
  REQUIRE(parallel.publish_fact({}, binding_input, number(42)) == ckit::result::ok);
  REQUIRE(serial.run(1).status == ckit::result::ok);
  REQUIRE(parallel.run(4).status == ckit::result::ok);
  REQUIRE(serial.region_count() == parallel.region_count());
  for (size_t i = 0; i < serial.region_count(); ++i) {
    auto a = serial.region(i);
    auto b = parallel.region(i);
    REQUIRE(a.state == b.state);
    REQUIRE(a.candidates == b.candidates);
    REQUIRE(a.kind == b.kind);
    REQUIRE(a.token_count == b.token_count);
    REQUIRE(ckit::equal(serial.bytes(a.handle), parallel.bytes(b.handle)));
    auto a_syntax = serial.fact(a.handle, syntax_ready);
    auto b_syntax = parallel.fact(b.handle, syntax_ready);
    auto a_value = serial.fact(a.handle, evaluated);
    auto b_value = parallel.fact(b.handle, evaluated);
    REQUIRE(a_syntax.present == b_syntax.present);
    REQUIRE(a_syntax.domain == b_syntax.domain);
    REQUIRE(a_syntax.value == b_syntax.value);
    REQUIRE(a_value.present == b_value.present);
    REQUIRE(a_value.domain == b_value.domain);
    REQUIRE(a_value.value == b_value.value);
    auto a_diag = serial.region_diagnostic(a.handle);
    auto b_diag = parallel.region_diagnostic(b.handle);
    REQUIRE(strcmp(a_diag.message, b_diag.message) == 0);
    REQUIRE(a_diag.source.begin == b_diag.source.begin);
    REQUIRE(a_diag.source.end == b_diag.source.end);
    REQUIRE(a_diag.origin.begin == b_diag.origin.begin);
    REQUIRE(a_diag.origin.end == b_diag.origin.end);
  }

  // Compare a real error as well, rather than claiming diagnostic equivalence
  // merely because two successful graphs both have empty diagnostic strings.
  REQUIRE(serial.erase_fact({}, binding_input) == ckit::result::ok);
  REQUIRE(parallel.erase_fact({}, binding_input) == ckit::result::ok);
  REQUIRE(serial.publish_fact({}, scope_complete_input, number(1)) ==
          ckit::result::ok);
  REQUIRE(parallel.publish_fact({}, scope_complete_input, number(1)) ==
          ckit::result::ok);
  REQUIRE(serial.run(1).status == ckit::result::ok);
  REQUIRE(parallel.run(4).status == ckit::result::ok);
  auto a_hold = find_region(serial, "hold");
  auto b_hold = find_region(parallel, "hold");
  REQUIRE(serial.inspect(a_hold).state == ckit::availability::error);
  REQUIRE(parallel.inspect(b_hold).state == ckit::availability::error);
  REQUIRE(!serial.fact(a_hold, evaluated).present);
  REQUIRE(!parallel.fact(b_hold, evaluated).present);
  auto a_error = serial.region_diagnostic(a_hold);
  auto b_error = parallel.region_diagnostic(b_hold);
  REQUIRE(a_error.message[0] != '\0');
  REQUIRE(strcmp(a_error.message, b_error.message) == 0);
  REQUIRE(a_error.source.begin == b_error.source.begin);
  REQUIRE(a_error.source.end == b_error.source.end);
  printf("kernel: normalized one/four-worker syntax/semantic equivalence\n");
}

// This is a deliberately tiny SOURCE-DRIVEN KERNEL fixture, not C parsing or
// C type/scope semantics. Its toy commands are `provider typename NAME;`,
// `provider ordinary NAME;`, `relay NAME INPUT;`, `reader (NAME);` and
// `stable (literal);`. The source-derived provider publishes closure and, only
// for `typename`, a named fact. A reader waits for closure before selecting
// either nested alternative.
constexpr uint64_t toy_closed = 0x74790001, toy_selected = 0x74790002;
constexpr uint64_t toy_inner_binding = 0x74790003, toy_exited_binding = 0x74790004,
                   toy_inside_choice = 0x74790005, toy_after_choice = 0x74790006;
constexpr uint64_t toy_type_candidate = 1, toy_value_candidate = 2;

uint64_t toy_name_key(ckit::text_view name) noexcept {
  return ckit::key(name) ^ 0x747970656e616d65ULL;
}

struct toy_source_counts {
  uint64_t provider{}, reader{}, stable{}, pending{}, positive{}, negative{};
  uint64_t relay{}, relay_pending{}, relay_positive{}, relay_negative{};
  uint64_t scope{}, scope_pending{}, scope_fine{}, scope_stable_fine{};
};

ckit::region_handle toy_producer_before(ckit::context& context,
                                        ckit::text_view name) noexcept {
  // Fixed-topology toy source lookup, not a C scope implementation. A new
  // provider inserted before an existing reader would additionally need
  // consumer-owned topology invalidation; the tests only edit classification.
  ckit::region_handle found{};
  for (size_t i = 0; i < context.owner().region_count(); ++i) {
    auto region = context.owner().region(i);
    if (region.handle == context.subject().handle) break;
    if (region.token_count < 3) continue;
    auto first = context.owner().token_text(
        context.owner().region_token(region.handle, 0));
    size_t declared = ckit::equal(first, ckit::literal("provider")) ? 2 :
                      ckit::equal(first, ckit::literal("relay")) ? 1 : 0;
    if (declared && ckit::equal(name, context.owner().token_text(
          context.owner().region_token(region.handle, declared))))
      found = region.handle;
  }
  return found;
}

void toy_source_rule(ckit::context& context, ckit::delta& delta,
                     void* opaque) noexcept {
  auto& counts = *static_cast<toy_source_counts*>(opaque);
  if (first_is(context, "provider")) {
    increment(counts.provider);
    REQUIRE(context.token_count() == 4);
    auto classification = context.text(context.token_at(1));
    auto name = context.text(context.token_at(2));
    bool is_type = ckit::equal(classification, ckit::literal("typename"));
    REQUIRE(is_type || ckit::equal(classification, ckit::literal("ordinary")));
    REQUIRE(context.token_at(2).kind == ckit::token_kind::identifier);
    REQUIRE(delta.emit(toy_closed, number(1)));
    if (is_type) REQUIRE(delta.emit(toy_name_key(name), number(1)));
    delta.complete();
    return;
  }

  if (first_is(context, "relay")) {
    increment(counts.relay);
    REQUIRE(context.token_count() == 4);
    REQUIRE(context.token_at(1).kind == ckit::token_kind::identifier);
    REQUIRE(context.token_at(2).kind == ckit::token_kind::identifier);
    auto input = context.text(context.token_at(2));
    auto producer = toy_producer_before(context, input);
    REQUIRE(producer);
    auto type = context.read(producer, toy_name_key(input));
    auto closure = context.read(producer, toy_closed);
    if (!closure.present || closure.value.words[0] != 1) {
      increment(counts.relay_pending);
      delta.block();
      return;
    }
    // The toy relay propagates a completed classification, including a valid
    // negative. This is intentionally NOT C's invalid-typedef producer rule.
    increment(type.present ? counts.relay_positive : counts.relay_negative);
    REQUIRE(delta.emit(toy_closed, number(1)));
    if (type.present)
      REQUIRE(delta.emit(toy_name_key(context.text(context.token_at(1))), number(1)));
    delta.complete();
    return;
  }

  if (first_is(context, "scope")) {
    increment(counts.scope);
    // Actual toy source: scope { ordinary T; use (T); } after (T);
    // This is one coarse owner with real nested delimiter nodes, not a claim
    // of separately scheduled/cached block owners or implemented C semantics.
    REQUIRE(context.token_count() == 16);
    const auto owner = context.subject().handle;
    REQUIRE(context.owner().grammarlet_count(owner) == 4);
    auto brace = context.owner().grammarlet(owner, 1);
    auto inside = context.owner().grammarlet(owner, 2);
    auto after = context.owner().grammarlet(owner, 3);
    REQUIRE(brace.kind == ckit::grammarlet_kind::braces && brace.closed);
    REQUIRE(inside.kind == ckit::grammarlet_kind::parentheses &&
            inside.parent == brace.handle && inside.closed);
    REQUIRE(after.kind == ckit::grammarlet_kind::parentheses &&
            after.parent.index == 0 && after.closed &&
            after.source.begin >= brace.source.end);
    auto classification = context.text(context.token_at(2));
    auto name = context.text(context.token_at(3));
    REQUIRE(ckit::equal(name, context.text(context.token_at(7))) &&
            ckit::equal(name, context.text(context.token_at(13))));
    auto inner = ckit::equal(classification, ckit::literal("typename")) ?
        toy_type_candidate : toy_value_candidate;
    REQUIRE(inner == toy_type_candidate ||
            ckit::equal(classification, ckit::literal("ordinary")));
    // An ordinary shadow is a PRESENT binding; it must not fall through to
    // an outer type merely because an inner type-name fact would be absent.
    REQUIRE(delta.emit(toy_inner_binding, number(inner)));
    auto outer = toy_producer_before(context, name);
    REQUIRE(outer);
    auto type = context.read(outer, toy_name_key(name));
    auto closure = context.read(outer, toy_closed);
    if (!closure.present || closure.value.words[0] != 1) {
      increment(counts.scope_pending);
      delta.block();
      return;
    }
    // The source-closed brace restores the observed outer binding. No test
    // coordinator injects a scope-exit or name-classification fact.
    REQUIRE(delta.emit(toy_exited_binding,
        number(type.present ? toy_type_candidate : toy_value_candidate)));
    delta.complete();
    return;
  }

  auto subject = context.subject();
  REQUIRE(context.token_count() == 5);
  REQUIRE(context.owner().grammarlet_count(subject.handle) == 2);
  REQUIRE(context.owner().grammarlet(subject.handle, 1).kind ==
          ckit::grammarlet_kind::parentheses);
  REQUIRE(delta.narrow_grammarlet(1,
      toy_type_candidate | toy_value_candidate));
  if (first_is(context, "stable")) {
    increment(counts.stable);
    delta.narrow(toy_value_candidate);
    REQUIRE(delta.narrow_grammarlet(1, toy_value_candidate));
    REQUIRE(delta.emit(toy_selected, number(7)));
    delta.complete();
    return;
  }

  REQUIRE(first_is(context, "reader"));
  increment(counts.reader);
  auto name = context.text(context.token_at(2));
  auto provider = toy_producer_before(context, name);
  REQUIRE(provider);
  auto type = context.read(provider, toy_name_key(name));
  auto closure = context.read(provider, toy_closed);
  if (!closure.present || closure.value.words[0] != 1) {
    increment(counts.pending);
    delta.block();
    return;
  }
  auto choice = type.present ? toy_type_candidate : toy_value_candidate;
  increment(type.present ? counts.positive : counts.negative);
  delta.narrow(choice);
  REQUIRE(delta.narrow_grammarlet(1, choice));
  REQUIRE(delta.emit(toy_selected, number(choice)));
  delta.complete();
}

void toy_scope_fine_rule(ckit::context& context, ckit::delta& delta,
                         void* opaque) noexcept {
  auto& counts = *static_cast<toy_source_counts*>(opaque);
  if (!first_is(context, "scope")) {
    if (first_is(context, "stable")) increment(counts.scope_stable_fine);
    delta.complete();
    return;
  }
  increment(counts.scope_fine);
  auto inner = context.read(toy_inner_binding);
  if (!inner.present) { delta.block(); return; }
  REQUIRE(delta.narrow_grammarlet(2, inner.value.words[0]));
  REQUIRE(delta.emit(toy_inside_choice, inner.value, ckit::fact_domain::syntax));
  auto exited = context.read(toy_exited_binding);
  if (!exited.present) { delta.block(); return; }
  REQUIRE(delta.narrow_grammarlet(3, exited.value.words[0]));
  REQUIRE(delta.emit(toy_after_choice, exited.value, ckit::fact_domain::syntax));
  delta.complete();
}

void require_toy_reader(ckit::graph const& graph, ckit::region_handle reader,
                        uint64_t choice) noexcept {
  REQUIRE(graph.contains(reader));
  REQUIRE(graph.inspect(reader).candidates == choice);
  REQUIRE(graph.grammarlet(reader, 1).candidates == choice);
  auto selected = graph.fact(reader, toy_selected);
  REQUIRE(selected.present == (choice != (toy_type_candidate | toy_value_candidate)));
  if (selected.present) REQUIRE(selected.value.words[0] == choice);
}

void require_toy_equivalence(ckit::graph const& serial,
                              ckit::graph const& parallel) noexcept {
  REQUIRE(serial.region_count() == parallel.region_count());
  for (size_t i = 0; i < serial.region_count(); ++i) {
    auto a = serial.region(i), b = parallel.region(i);
    REQUIRE(a.kind == b.kind && a.state == b.state &&
            a.candidates == b.candidates && a.token_count == b.token_count);
    REQUIRE(ckit::equal(serial.bytes(a.handle), parallel.bytes(b.handle)));
    REQUIRE(serial.grammarlet_count(a.handle) == parallel.grammarlet_count(b.handle));
    for (size_t g = 0; g < serial.grammarlet_count(a.handle); ++g) {
      auto x = serial.grammarlet(a.handle, g), y = parallel.grammarlet(b.handle, g);
      REQUIRE(x.kind == y.kind && x.candidates == y.candidates &&
              x.closed == y.closed && x.first_token == y.first_token &&
              x.token_count == y.token_count && x.parent.index == y.parent.index);
      REQUIRE(x.source.begin - a.source.begin == y.source.begin - b.source.begin);
      REQUIRE(x.source.end - a.source.begin == y.source.end - b.source.begin);
    }
    uint64_t keys[] = {toy_closed, toy_selected, toy_inner_binding,
                       toy_exited_binding, toy_inside_choice, toy_after_choice,
                       toy_name_key(ckit::literal("T")),
                       toy_name_key(ckit::literal("A")),
                       toy_name_key(ckit::literal("B"))};
    for (auto key : keys) {
      auto x = serial.fact(a.handle, key), y = parallel.fact(b.handle, key);
      REQUIRE(x.present == y.present);
      if (x.present) REQUIRE(x.domain == y.domain && x.value == y.value);
    }
    auto x = serial.region_diagnostic(a.handle), y = parallel.region_diagnostic(b.handle);
    REQUIRE(strcmp(x.message, y.message) == 0);
    REQUIRE(x.source.begin == y.source.begin && x.source.end == y.source.end);
  }
}

void test_source_produced_closure_nested_choices_and_edit_rejection() noexcept {
  auto options = command_options();
  options.initial_candidates = toy_type_candidate | toy_value_candidate;
  ckit::graph serial{options}, parallel{options};
  ckit::graph* graphs[] = {&serial, &parallel};
  toy_source_counts counts[2]{};
  uint32_t rules[2]{};
  ckit::region_handle readers[2]{}, stable[2]{};
  uint64_t stable_versions[2]{}, stable_content[2]{}, stable_calls[2]{};
  auto source = ckit::literal(
      "stable (literal);\nprovider typename T;\nreader (T);\n");
  constexpr uint64_t alternatives = toy_type_candidate | toy_value_candidate;
  for (size_t i = 0; i < 2; ++i) {
    auto& graph = *graphs[i];
    REQUIRE(graph.add_rule({701, toy_source_rule, &counts[i]}, &rules[i]) ==
            ckit::result::ok);
    REQUIRE(graph.set_source(source) == ckit::result::ok);
    readers[i] = find_region(graph, "reader");
    stable[i] = find_region(graph, "stable");

    // Prepare the actual registered reader before its real source producer.
    // No semantic fact is injected by this fixture or test coordinator.
    ckit::delta waiting;
    REQUIRE(graph.prepare(rules[i], readers[i], waiting) == ckit::result::ok);
    REQUIRE(waiting.state() == ckit::availability::blocked);
    REQUIRE(graph.commit(waiting) == ckit::result::ok);
    require_toy_reader(graph, readers[i], alternatives);
    REQUIRE(graph.inspect(readers[i]).state == ckit::availability::blocked);
    REQUIRE(!graph.fact(find_region(graph, "provider"), toy_closed).present);

    // The independent sibling completes even while the lookup is pending.
    ckit::delta independent;
    REQUIRE(graph.prepare(rules[i], stable[i], independent) == ckit::result::ok);
    REQUIRE(graph.commit(independent) == ckit::result::ok);
    stable_versions[i] = graph.fact(stable[i], toy_selected).version;
    stable_content[i] = graph.inspect(stable[i]).content_version;
    stable_calls[i] = counts[i].stable;
  }
  require_toy_equivalence(serial, parallel);
  for (size_t i = 0; i < 2; ++i) {
    auto& graph = *graphs[i];
    REQUIRE(graph.run(i == 0 ? 1 : 4).status == ckit::result::ok);
    require_toy_reader(graph, readers[i], toy_type_candidate);
    REQUIRE(counts[i].pending == 1 && counts[i].positive == 1);
    REQUIRE(counts[i].negative == 0);
  }
  require_toy_equivalence(serial, parallel);

  // Each edit changes only provider classification. The reader's own source,
  // handle and content version remain intact while dependency choices reset.
  for (size_t pass = 0; pass < 2; ++pass) {
    for (size_t i = 0; i < 2; ++i) {
      auto& graph = *graphs[i];
      ckit::delta old_choice;
      REQUIRE(graph.prepare(rules[i], readers[i], old_choice) == ckit::result::ok);
      REQUIRE(old_choice.state() == ckit::availability::complete);
      auto before = graph.inspect(readers[i]);
      auto old_provider = find_region(graph, "provider");
      auto classification = graph.region_token(old_provider, 1).source;
      REQUIRE(graph.replace(classification.begin,
              classification.end - classification.begin,
              pass == 0 ? ckit::literal("ordinary") : ckit::literal("typename")) ==
              ckit::result::ok);
      REQUIRE(!graph.contains(old_provider));
      REQUIRE(graph.inspect(readers[i]).handle == before.handle);
      REQUIRE(graph.inspect(readers[i]).content_version == before.content_version);
      require_toy_reader(graph, readers[i], alternatives);
      auto rejected = graph.counters().stale_rejected;
      REQUIRE(graph.commit(old_choice) == ckit::result::stale);
      REQUIRE(graph.counters().stale_rejected == rejected + 1);
      REQUIRE(graph.contains(stable[i]));
      REQUIRE(graph.inspect(stable[i]).content_version == stable_content[i]);
      REQUIRE(graph.fact(stable[i], toy_selected).version == stable_versions[i]);
      REQUIRE(graph.grammarlet(stable[i], 1).candidates == toy_value_candidate);
      REQUIRE(counts[i].stable == stable_calls[i]);
    }
    require_toy_equivalence(serial, parallel);
    for (size_t i = 0; i < 2; ++i) {
      auto& graph = *graphs[i];
      REQUIRE(graph.run(i == 0 ? 1 : 4).status == ckit::result::ok);
      require_toy_reader(graph, readers[i],
          pass == 0 ? toy_value_candidate : toy_type_candidate);
      REQUIRE(graph.inspect(readers[i]).state == ckit::availability::complete);
      auto provider = find_region(graph, "provider");
      REQUIRE(graph.fact(provider, toy_closed).present);
      REQUIRE(graph.fact(provider, toy_name_key(ckit::literal("T"))).present ==
              (pass != 0));
      REQUIRE(graph.fact(stable[i], toy_selected).version == stable_versions[i]);
      REQUIRE(counts[i].stable == stable_calls[i]);
    }
    require_toy_equivalence(serial, parallel);
  }
  for (size_t i = 0; i < 2; ++i) {
    auto& graph = *graphs[i];
    REQUIRE(counts[i].positive > 0 && counts[i].negative > 0 && counts[i].pending > 0);
    // Joined batches may additionally reject a newly blocked reader prepared
    // alongside its producer; both deliberately staged old choices must fail.
    REQUIRE(graph.counters().stale_rejected >= 2);
    auto calls = graph.counters().rule_calls;
    REQUIRE(graph.run(i == 0 ? 1 : 4).status == ckit::result::ok);
    REQUIRE(graph.counters().rule_calls == calls);
  }
  REQUIRE(counts[0].provider == counts[1].provider &&
          counts[0].reader == counts[1].reader &&
          counts[0].stable == counts[1].stable &&
          counts[0].pending == counts[1].pending &&
          counts[0].positive == counts[1].positive &&
          counts[0].negative == counts[1].negative);
  puts("kernel: toy source closure, nested choices, edit restoration and stale positive/negative rejection at P1/P4");
}

void test_source_relay_transitive_retirement_and_recovery() noexcept {
  // One extra producer hop is the regression: changing A must withdraw both
  // unchanged B's derived facts and the unchanged reader's nested conclusion.
  // This remains a toy classification graph, NOT source-to-C alias coverage.
  auto options = command_options();
  constexpr uint64_t alternatives = toy_type_candidate | toy_value_candidate;
  options.initial_candidates = alternatives;
  ckit::graph serial{options}, parallel{options};
  ckit::graph* graphs[] = {&serial, &parallel};
  toy_source_counts counts[2]{};
  uint32_t rules[2]{};
  ckit::region_handle relays[2]{}, readers[2]{}, stable[2]{};
  uint64_t relay_content[2]{}, reader_content[2]{}, stable_content[2]{},
           stable_versions[2]{}, stable_calls[2]{};
  auto source = ckit::literal(
      "stable (literal);\nprovider typename A;\nrelay B A;\nreader (B);\n");
  for (size_t i = 0; i < 2; ++i) {
    auto& graph = *graphs[i];
    REQUIRE(graph.add_rule({702, toy_source_rule, &counts[i]}, &rules[i]) ==
            ckit::result::ok);
    REQUIRE(graph.set_source(source) == ckit::result::ok);
    relays[i] = find_region(graph, "relay");
    readers[i] = find_region(graph, "reader");
    stable[i] = find_region(graph, "stable");
    relay_content[i] = graph.inspect(relays[i]).content_version;
    reader_content[i] = graph.inspect(readers[i]).content_version;
    ckit::region_handle dependent_owners[]{relays[i], readers[i]};
    for (auto owner : dependent_owners) {
      ckit::delta waiting;
      REQUIRE(graph.prepare(rules[i], owner, waiting) == ckit::result::ok);
      REQUIRE(waiting.state() == ckit::availability::blocked);
      REQUIRE(graph.commit(waiting) == ckit::result::ok);
    }
    require_toy_reader(graph, readers[i], alternatives);
    REQUIRE(!graph.fact(relays[i], toy_closed).present);
    REQUIRE(counts[i].negative == 0 && counts[i].relay_negative == 0);

    ckit::delta independent;
    REQUIRE(graph.prepare(rules[i], stable[i], independent) == ckit::result::ok);
    REQUIRE(graph.commit(independent) == ckit::result::ok);
    stable_content[i] = graph.inspect(stable[i]).content_version;
    stable_versions[i] = graph.fact(stable[i], toy_selected).version;
    stable_calls[i] = counts[i].stable;
  }
  require_toy_equivalence(serial, parallel);
  for (size_t i = 0; i < 2; ++i) {
    auto& graph = *graphs[i];
    REQUIRE(graph.run(i == 0 ? 1 : 4).status == ckit::result::ok);
    REQUIRE(graph.fact(relays[i], toy_closed).present);
    REQUIRE(graph.fact(relays[i], toy_name_key(ckit::literal("B"))).present);
    require_toy_reader(graph, readers[i], toy_type_candidate);
    REQUIRE(counts[i].relay_pending && counts[i].pending);
    REQUIRE(counts[i].relay_positive && counts[i].positive);
  }
  require_toy_equivalence(serial, parallel);

  for (size_t pass = 0; pass < 2; ++pass) {
    for (size_t i = 0; i < 2; ++i) {
      auto& graph = *graphs[i];
      ckit::delta old_relay, old_reader;
      REQUIRE(graph.prepare(rules[i], relays[i], old_relay) == ckit::result::ok);
      REQUIRE(graph.prepare(rules[i], readers[i], old_reader) == ckit::result::ok);
      REQUIRE(old_relay.state() == ckit::availability::complete &&
              old_reader.state() == ckit::availability::complete);
      auto old_provider = find_region(graph, "provider");
      auto classification = graph.region_token(old_provider, 1).source;
      REQUIRE(graph.replace(classification.begin,
              classification.end - classification.begin,
              pass == 0 ? ckit::literal("ordinary") : ckit::literal("typename")) ==
              ckit::result::ok);
      REQUIRE(!graph.contains(old_provider));
      REQUIRE(graph.contains(relays[i]) && graph.contains(readers[i]));
      REQUIRE(graph.inspect(relays[i]).content_version == relay_content[i]);
      REQUIRE(graph.inspect(readers[i]).content_version == reader_content[i]);
      REQUIRE(!graph.fact(relays[i], toy_closed).present);
      REQUIRE(!graph.fact(relays[i], toy_name_key(ckit::literal("B"))).present);
      require_toy_reader(graph, readers[i], alternatives);
      auto rejected = graph.counters().stale_rejected;
      REQUIRE(graph.commit(old_relay) == ckit::result::stale);
      REQUIRE(graph.commit(old_reader) == ckit::result::stale);
      REQUIRE(graph.counters().stale_rejected == rejected + 2);

      // Absence in B while its source producer is being recomputed is pending,
      // not a completed negative, even after a previously successful result.
      auto negative = counts[i].negative;
      ckit::delta waiting;
      REQUIRE(graph.prepare(rules[i], readers[i], waiting) == ckit::result::ok);
      REQUIRE(waiting.state() == ckit::availability::blocked);
      REQUIRE(graph.commit(waiting) == ckit::result::ok);
      REQUIRE(counts[i].negative == negative);
      require_toy_reader(graph, readers[i], alternatives);
    }
    require_toy_equivalence(serial, parallel);
    for (size_t i = 0; i < 2; ++i) {
      auto& graph = *graphs[i];
      REQUIRE(graph.run(i == 0 ? 1 : 4).status == ckit::result::ok);
      REQUIRE(graph.fact(relays[i], toy_closed).present);
      REQUIRE(graph.fact(relays[i], toy_name_key(ckit::literal("B"))).present ==
              (pass != 0));
      require_toy_reader(graph, readers[i],
          pass == 0 ? toy_value_candidate : toy_type_candidate);
      REQUIRE(graph.contains(stable[i]));
      REQUIRE(graph.inspect(stable[i]).content_version == stable_content[i]);
      REQUIRE(graph.fact(stable[i], toy_selected).version == stable_versions[i]);
      REQUIRE(graph.grammarlet(stable[i], 1).candidates == toy_value_candidate);
      REQUIRE(counts[i].stable == stable_calls[i]);
    }
    require_toy_equivalence(serial, parallel);
  }
  for (size_t i = 0; i < 2; ++i) {
    auto& graph = *graphs[i];
    REQUIRE(counts[i].relay_negative && counts[i].negative);
    REQUIRE(graph.counters().stale_rejected >= 4);
    auto calls = graph.counters().rule_calls;
    REQUIRE(graph.run(i == 0 ? 1 : 4).status == ckit::result::ok);
    REQUIRE(graph.counters().rule_calls == calls);
  }
  REQUIRE(counts[0].provider == counts[1].provider &&
          counts[0].relay == counts[1].relay &&
          counts[0].reader == counts[1].reader &&
          counts[0].stable == counts[1].stable &&
          counts[0].pending == counts[1].pending &&
          counts[0].positive == counts[1].positive &&
          counts[0].negative == counts[1].negative &&
          counts[0].relay_pending == counts[1].relay_pending &&
          counts[0].relay_positive == counts[1].relay_positive &&
          counts[0].relay_negative == counts[1].relay_negative);
  puts("kernel: toy source A-to-B-to-reader transitive retirement, stale work and recovery at P1/P4");
}

void test_source_scope_shadow_exit_and_stale_choices() noexcept {
  // Toy source scope fidelity only. A present ordinary inner binding wins;
  // leaving the source-closed brace restores the independently produced outer
  // binding. Real C declaration points/semantics remain consumer obligations.
  auto options = command_options();
  constexpr uint64_t alternatives = toy_type_candidate | toy_value_candidate;
  options.initial_candidates = alternatives;
  ckit::graph serial{options}, parallel{options};
  ckit::graph* graphs[]{&serial, &parallel};
  toy_source_counts counts[2]{};
  uint32_t producer[2]{}, fine[2]{};
  ckit::region_handle scopes[2]{}, stable[2]{};
  uint64_t stable_content[2]{}, stable_version[2]{}, stable_calls[2]{},
           stable_fine_calls[2]{};
  auto source = ckit::literal(
      "stable (literal);\nprovider typename T;\n"
      "scope { ordinary T; use (T); } after (T);\n");
  auto choices = [&](size_t i, uint64_t inner, uint64_t after) noexcept {
    auto& graph = *graphs[i];
    REQUIRE(graph.grammarlet(scopes[i], 2).candidates == inner);
    REQUIRE(graph.grammarlet(scopes[i], 3).candidates == after);
    auto inside = graph.fact(scopes[i], toy_inside_choice);
    auto exited = graph.fact(scopes[i], toy_after_choice);
    REQUIRE(inside.present == (inner != alternatives));
    REQUIRE(exited.present == (after != alternatives));
    if (inside.present) REQUIRE(inside.value.words[0] == inner);
    if (exited.present) REQUIRE(exited.value.words[0] == after);
  };
  for (size_t i = 0; i < 2; ++i) {
    auto& graph = *graphs[i];
    REQUIRE(graph.add_rule({703, toy_source_rule, &counts[i]}, &producer[i]) ==
            ckit::result::ok);
    REQUIRE(graph.add_rule({704, toy_scope_fine_rule, &counts[i]}, &fine[i]) ==
            ckit::result::ok);
    REQUIRE(graph.set_source(source) == ckit::result::ok);
    scopes[i] = find_region(graph, "scope");
    stable[i] = find_region(graph, "stable");
    ckit::delta partial, waiting;
    REQUIRE(graph.prepare(producer[i], scopes[i], partial) == ckit::result::ok);
    REQUIRE(partial.state() == ckit::availability::blocked);
    REQUIRE(graph.commit(partial) == ckit::result::ok);
    REQUIRE(graph.fact(scopes[i], toy_inner_binding).present);
    REQUIRE(graph.fact(scopes[i], toy_inner_binding).value.words[0] == toy_value_candidate);
    REQUIRE(!graph.fact(scopes[i], toy_exited_binding).present);
    REQUIRE(graph.prepare(fine[i], scopes[i], waiting) == ckit::result::ok);
    REQUIRE(waiting.state() == ckit::availability::blocked);
    REQUIRE(graph.commit(waiting) == ckit::result::ok);
    choices(i, toy_value_candidate, alternatives);
    REQUIRE(graph.inspect(scopes[i]).state == ckit::availability::blocked);
    REQUIRE(graph.run(i == 0 ? 1 : 4).status == ckit::result::ok);
    choices(i, toy_value_candidate, toy_type_candidate);
    REQUIRE(graph.inspect(scopes[i]).state == ckit::availability::complete);
    stable_content[i] = graph.inspect(stable[i]).content_version;
    stable_version[i] = graph.fact(stable[i], toy_selected).version;
    stable_calls[i] = counts[i].stable;
    stable_fine_calls[i] = counts[i].scope_stable_fine;
  }
  require_toy_equivalence(serial, parallel);

  for (size_t pass = 0; pass < 4; ++pass) {
    for (size_t i = 0; i < 2; ++i) {
      auto& graph = *graphs[i];
      ckit::delta old_choice;
      REQUIRE(graph.prepare(fine[i], scopes[i], old_choice) == ckit::result::ok);
      REQUIRE(old_choice.state() == ckit::availability::complete);
      auto old_scope = graph.inspect(scopes[i]);
      auto outer = find_region(graph, "provider");
      auto outer_fact = graph.fact(outer, toy_name_key(ckit::literal("T")));
      // Outer context edits preserve the scope owner; source edits inside the
      // scope replace the whole coarse owner, not an independently cached block.
      auto token = graph.region_token(pass < 2 ? outer : scopes[i], pass < 2 ? 1 : 2);
      REQUIRE(graph.replace(token.source.begin, token.source.end - token.source.begin,
          pass == 0 || pass == 3 ? ckit::literal("ordinary") :
                                   ckit::literal("typename")) == ckit::result::ok);
      if (pass < 2) {
        REQUIRE(graph.contains(scopes[i]));
        REQUIRE(graph.inspect(scopes[i]).content_version == old_scope.content_version);
      } else {
        REQUIRE(!graph.contains(scopes[i]));
        scopes[i] = find_region(graph, "scope");
        REQUIRE(scopes[i] != old_scope.handle);
        REQUIRE(graph.fact(outer, toy_name_key(ckit::literal("T"))).version == outer_fact.version);
      }
      choices(i, alternatives, alternatives);
      auto rejected = graph.counters().stale_rejected;
      REQUIRE(graph.commit(old_choice) == ckit::result::stale);
      REQUIRE(graph.counters().stale_rejected == rejected + 1);
      REQUIRE(graph.run(i == 0 ? 1 : 4).status == ckit::result::ok);
      choices(i, pass == 2 ? toy_type_candidate : toy_value_candidate,
                 pass == 0 ? toy_value_candidate : toy_type_candidate);
      REQUIRE(graph.contains(stable[i]));
      REQUIRE(graph.inspect(stable[i]).content_version == stable_content[i]);
      REQUIRE(graph.fact(stable[i], toy_selected).version == stable_version[i]);
      REQUIRE(counts[i].stable == stable_calls[i] &&
              counts[i].scope_stable_fine == stable_fine_calls[i]);
    }
    require_toy_equivalence(serial, parallel);
  }
  for (size_t i = 0; i < 2; ++i) {
    auto& graph = *graphs[i];
    REQUIRE(counts[i].scope_pending && counts[i].scope_fine);
    REQUIRE(graph.counters().stale_rejected >= 4);
    auto calls = graph.counters().rule_calls;
    REQUIRE(graph.run(i == 0 ? 1 : 4).status == ckit::result::ok);
    REQUIRE(graph.counters().rule_calls == calls);
  }
  REQUIRE(counts[0].scope == counts[1].scope &&
          counts[0].scope_pending == counts[1].scope_pending &&
          counts[0].scope_fine == counts[1].scope_fine &&
          counts[0].scope_stable_fine == counts[1].scope_stable_fine);
  puts("kernel: toy ordinary shadow, source-closed exit restoration and stale nested choices at P1/P4");
}

void origin_rule(ckit::context& context, ckit::delta& delta,
                  void*) noexcept {
  REQUIRE(context.token_count() >= 2);
  delta.fail("fixture expanded token rejected", context.token_at(1).source,
             context.token_at(0).source);
}

void test_compact_diagnostic_origins() noexcept {
  ckit::graph graph;
  REQUIRE(graph.add_rule({501, origin_rule, nullptr}) == ckit::result::ok);
  REQUIRE(graph.set_source(ckit::literal("MACRO BAD;\n")) == ckit::result::ok);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(graph.region_count() == 1);
  auto region = graph.region(0);
  REQUIRE(region.state == ckit::availability::error);
  auto diagnostic = graph.region_diagnostic(region.handle);
  REQUIRE(diagnostic.source.begin == 6);
  REQUIRE(diagnostic.source.end == 9);
  REQUIRE(diagnostic.origin.begin == 0);
  REQUIRE(diagnostic.origin.end == 5);
  REQUIRE(strcmp(diagnostic.message, "fixture expanded token rejected") == 0);
  REQUIRE(graph.line_at(diagnostic.source.begin) == 1);
  auto before = graph.counters();
  auto content = region.content_version;
  auto prefix = ckit::literal("PREFIX OK;\n");
  REQUIRE(graph.replace(0, 0, prefix) == ckit::result::ok);
  REQUIRE(graph.contains(region.handle));
  REQUIRE(graph.inspect(region.handle).content_version == content);
  auto mapped = graph.region_diagnostic(region.handle);
  REQUIRE(mapped.source.begin == diagnostic.source.begin + prefix.size);
  REQUIRE(mapped.source.end == diagnostic.source.end + prefix.size);
  REQUIRE(mapped.origin.begin == diagnostic.origin.begin + prefix.size);
  REQUIRE(mapped.origin.end == diagnostic.origin.end + prefix.size);
  REQUIRE(graph.line_at(mapped.source.begin) == 2);
  REQUIRE(graph.run(4).status == ckit::result::ok);
  REQUIRE(graph.counters().rule_calls == before.rule_calls + 1);
  puts("kernel: compact diagnostic and injected expansion-origin spans");
}

// The twentieth group is a generic SOURCE-PRODUCED projection fixture, not a
// second C preprocessor. Its raw `use CHOICE` owner has no parentheses at all;
// spelling anchors into `provide` create two real generated nested nodes.
constexpr uint64_t projection_definition = 901;
constexpr uint64_t projection_role = 902;
constexpr uint64_t projection_ready = 903;
constexpr uint64_t projection_coarse = 904;
constexpr uint64_t projection_selected = 905;
constexpr uint64_t projection_stable = 906;
constexpr uint64_t projection_conflict = 907;

struct projection_fixture {
  ckit::effective_token staging[12][32]{};
  uint64_t producer_calls{}, project_calls{}, coarse_calls{}, fine_calls{};
  uint64_t stable_calls{}, stable_project_calls{};
  unsigned fault{};
  bool omit{}, untracked{};
};

ckit::options projection_options(size_t capacity = 16) noexcept {
  auto options = command_options();
  options.budget.source_bytes = 4096;
  options.budget.regions = 12;
  options.budget.tokens = 128;
  options.budget.facts = 96;
  options.budget.rules = 8;
  options.budget.memory_bytes = 2 * 1024 * 1024;
  options.budget.effective_tokens_per_region = capacity;
  return options;
}

ckit::source_anchor raw_anchor(ckit::graph const& graph,
                               ckit::region_handle owner,
                               size_t ordinal) noexcept {
  auto source = graph.inspect(owner).source;
  auto token = graph.region_token(owner, ordinal);
  REQUIRE(token.source.begin >= source.begin && token.source.end <= source.end);
  return {owner, {token.source.begin - source.begin, token.source.end - source.begin}};
}

void projection_source_rule(ckit::context& context, ckit::delta& delta,
                            void* opaque) noexcept {
  auto& fixture = *static_cast<projection_fixture*>(opaque);
  if (first_is(context, "provide")) {
    increment(fixture.producer_calls);
    if (ckit::equal(context.text(context.token_at(1)), ckit::literal("off"))) return;
    // Only source-derived content/count. The consumer captures this version
    // and anchors spellings to this raw owner, never to opaque fixture bytes.
    ckit::fact_value value = number(context.token_count() - 2);
    value.words[1] = ckit::key(context.bytes());
    REQUIRE(delta.emit(projection_definition, value, ckit::fact_domain::syntax));
  } else if (first_is(context, "role")) {
    REQUIRE(delta.emit(projection_role,
        number(ckit::equal(context.text(context.token_at(1)), ckit::literal("type")) ? 1 : 2)));
  } else if (first_is(context, "stable")) {
    increment(fixture.stable_calls);
    REQUIRE(delta.emit(projection_stable, number(7)));
  }
}

void projection_project_rule(ckit::context& context, ckit::delta& delta,
                             void* opaque) noexcept {
  auto& fixture = *static_cast<projection_fixture*>(opaque);
  bool stable = first_is(context, "stable");
  if (!stable && !first_is(context, "use")) return;
  if (stable) increment(fixture.stable_project_calls);
  else increment(fixture.project_calls);
  auto subject = context.subject().handle;
  REQUIRE(subject.slot < 12);
  if (!stable && fixture.omit) return;
  auto origin = stable ? subject : find_region(context.owner(), "provide");
  size_t count = 1;
  if (!stable) {
    auto definition = fixture.untracked ? context.owner().fact(origin, projection_definition) :
                                         context.read(origin, projection_definition);
    if (!definition.present) { delta.block(); return; }
    count = size_t(definition.value.words[0]);
  }
  REQUIRE(count <= 16);
  auto& tokens = fixture.staging[subject.slot];
  auto use = raw_anchor(context.owner(), subject, 1).source;
  for (size_t i = 0; i < count; ++i) {
    auto raw = context.owner().region_token(origin, i + 1);
    tokens[i] = {raw.kind, use, raw_anchor(context.owner(), origin, i + 1)};
  }
  if (!stable) {
    if (fixture.fault == 1) {
      for (size_t i = count; i < 17; ++i) tokens[i] = tokens[count - 1];
      count = 17;
    }
    if (fixture.fault == 2) tokens[0].spelling.owner = {};
    if (fixture.fault == 3) tokens[0].use.end = context.bytes().size + 1;
    if (fixture.fault == 4) tokens[0].spelling.source.end = tokens[0].spelling.source.begin;
    if (fixture.fault == 5) tokens[0].kind = static_cast<ckit::token_kind>(99);
    if (fixture.fault == 6) tokens[0].spelling = raw_anchor(context.owner(), origin, 4);
    if (fixture.fault == 7) REQUIRE(delta.emit(projection_conflict, number(1)));
    if (fixture.fault == 8) REQUIRE(delta.emit(9991, number(1)));
  }
  // This storage belongs to the fixture through prepare AND commit. The core
  // then owns a descriptor copy; the lifetime test poisons it only AFTER commit.
  delta.project(tokens, count);
  REQUIRE(delta.emit(projection_ready, number(1), ckit::fact_domain::syntax));
}

void projection_coarse_rule(ckit::context& context, ckit::delta& delta,
                            void* opaque) noexcept {
  if (!first_is(context, "use")) return;
  increment(static_cast<projection_fixture*>(opaque)->coarse_calls);
  auto projected = context.effective();
  if (!projected.present) { delta.block(); return; }
  for (size_t i = 0; i < projected.grammarlet_count; ++i) {
    auto node = context.owner().effective_grammarlet(projected.handle, i);
    REQUIRE(node.handle && node.closed);
    REQUIRE(delta.narrow_effective_grammarlet(node.handle, 3));
  }
  REQUIRE(delta.emit(projection_coarse, number(1), ckit::fact_domain::syntax));
}

void projection_fine_rule(ckit::context& context, ckit::delta& delta,
                          void* opaque) noexcept {
  if (!first_is(context, "use")) return;
  increment(static_cast<projection_fixture*>(opaque)->fine_calls);
  auto projected = context.effective();
  auto coarse = context.read(projection_coarse);
  auto role_owner = find_region(context.owner(), "role");
  auto role = context.read(role_owner, projection_role);
  if (!projected.present || !coarse.present || !role.present) { delta.block(); return; }
  for (size_t i = 0; i < projected.grammarlet_count; ++i) {
    auto node = context.owner().effective_grammarlet(projected.handle, i);
    REQUIRE(delta.narrow_effective_grammarlet(node.handle, role.value.words[0]));
  }
  REQUIRE(delta.emit(projection_selected, role.value));
}

void install_projection_fixture(ckit::graph& graph, projection_fixture& fixture,
                                 uint32_t indices[4]) noexcept {
  REQUIRE(graph.add_rule({901, projection_source_rule, &fixture}, indices) == ckit::result::ok);
  REQUIRE(graph.add_rule({902, projection_project_rule, &fixture}, indices + 1) == ckit::result::ok);
  REQUIRE(graph.add_rule({903, projection_coarse_rule, &fixture}, indices + 2) == ckit::result::ok);
  REQUIRE(graph.add_rule({904, projection_fine_rule, &fixture}, indices + 3) == ckit::result::ok);
}

void projection_commit(ckit::graph& graph, uint32_t rule,
                        ckit::region_handle subject) noexcept {
  ckit::delta prepared;
  REQUIRE(graph.prepare(rule, subject, prepared) == ckit::result::ok);
  REQUIRE(graph.commit(prepared) == ckit::result::ok);
}

void require_projection_shape(ckit::graph const& graph,
                               ckit::region_handle subject,
                               uint64_t candidates) noexcept {
  auto view = graph.effective(subject);
  REQUIRE(view.present && graph.contains(view.handle));
  REQUIRE(view.token_count == 9 && view.grammarlet_count == 3);
  // Distinct generated nodes share exactly the SAME invocation span.
  char const* expected[] = {"(", "(", "T", ")", ")", "-", "2", "*", "3"};
  auto use = raw_anchor(graph, subject, 1).source;
  for (size_t i = 0; i < 9; ++i) {
    auto token = graph.effective_token_at(view.handle, i);
    REQUIRE(token.use.begin == use.begin && token.use.end == use.end);
    REQUIRE(ckit::equal(graph.effective_text(view.handle, i), ckit::literal(expected[i])));
    REQUIRE(graph.contains(token.spelling.owner));
  }
  for (size_t i = 0; i < 3; ++i) {
    auto node = graph.effective_grammarlet(view.handle, i);
    REQUIRE(node.handle.projection == view.handle && node.handle.index == i);
    REQUIRE(node.closed && node.candidates == candidates);
    REQUIRE(node.kind == (i ? ckit::grammarlet_kind::parentheses : ckit::grammarlet_kind::region));
    REQUIRE(node.first_token == (i ? i - 1 : 0) && node.token_count == (i == 0 ? 9 : i == 1 ? 5 : 3));
    if (!i) REQUIRE(!node.parent);
    else REQUIRE(node.parent == graph.effective_grammarlet(view.handle, i - 1).handle);
  }
  REQUIRE(!graph.effective_token_at(view.handle, 9).spelling.owner);
  REQUIRE(graph.effective_text(view.handle, 9).size == 0);
  REQUIRE(!graph.effective_grammarlet(view.handle, 3).handle);
  REQUIRE(graph.inspect(subject).token_count == 3 && graph.grammarlet_count(subject) == 1);
}

uint64_t effective_progress_edits_and_reuse(size_t workers) noexcept {
  projection_fixture fixture{};
  ckit::graph graph{projection_options()};
  uint32_t rules[4]{};
  install_projection_fixture(graph, fixture, rules);
  auto source = ckit::literal("provide ((T))-2*3;\nrole type;\nuse CHOICE;\nstable 7;\n");
  REQUIRE(graph.valid() && graph.set_source(source) == ckit::result::ok);
  auto provider = find_region(graph, "provide"), role = find_region(graph, "role");
  auto subject = find_region(graph, "use"), stable = find_region(graph, "stable");
  auto raw = graph.region_token(subject, 1);
  auto raw_grammar = graph.grammarlet(subject, 0);
  auto revision = graph.source_revision();
  // Missing projection and source-produced prerequisites are genuinely blocked.
  projection_commit(graph, rules[2], subject);
  projection_commit(graph, rules[3], subject);
  REQUIRE(!graph.effective(subject).present && !graph.fact(subject, projection_selected).present);
  projection_commit(graph, rules[0], provider);
  projection_commit(graph, rules[1], subject);
  auto first = graph.effective(subject).handle;
  require_projection_shape(graph, subject, 7);
  memset(fixture.staging[subject.slot], 0xff, sizeof(fixture.staging[subject.slot]));
  require_projection_shape(graph, subject, 7); // owned descriptor copy
  projection_commit(graph, rules[2], subject);
  require_projection_shape(graph, subject, 3);
  REQUIRE(!graph.fact(subject, projection_selected).present);
  projection_commit(graph, rules[0], role);
  projection_commit(graph, rules[3], subject);
  require_projection_shape(graph, subject, 1);
  REQUIRE(graph.fact(subject, projection_selected).value.words[0] == 1);
  REQUIRE(graph.effective(subject).handle == first && graph.source_revision() == revision);
  REQUIRE(ckit::equal(graph.source(), source));
  auto after = graph.region_token(subject, 1);
  REQUIRE(after.kind == raw.kind && after.source.begin == raw.source.begin && after.source.end == raw.source.end);
  REQUIRE(graph.grammarlet(subject, 0).handle == raw_grammar.handle && graph.grammarlet_count(subject) == 1);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  auto stable_projection = graph.effective(stable).handle;
  auto stable_fact = graph.fact(stable, projection_stable);
  auto stable_content = graph.inspect(stable).content_version;
  auto stable_calls = fixture.stable_calls, stable_projects = fixture.stable_project_calls;
  REQUIRE(stable_projection && stable_fact.present);

  auto selected = graph.fact(subject, projection_selected);
  auto coarse_calls = fixture.coarse_calls, fine_calls = fixture.fine_calls;
  REQUIRE(graph.enqueue(rules[1], subject) == ckit::result::ok);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  REQUIRE(graph.effective(subject).handle == first && graph.fact(subject, projection_selected).version == selected.version);
  REQUIRE(fixture.coarse_calls == coarse_calls && fixture.fine_calls == fine_calls);
  require_projection_shape(graph, subject, 1);

  ckit::delta stale_fine;
  REQUIRE(graph.prepare(rules[3], subject, stale_fine) == ckit::result::ok);
  auto role_token = graph.region_token(role, 1);
  REQUIRE(graph.replace(role_token.source.begin, role_token.source.end - role_token.source.begin,
                        ckit::literal("value")) == ckit::result::ok);
  REQUIRE(graph.contains(subject) && graph.effective(subject).handle == first);
  REQUIRE(!graph.fact(subject, projection_selected).present);
  require_projection_shape(graph, subject, 3); // only semantic reader's mask reset
  REQUIRE(graph.commit(stale_fine) == ckit::result::stale);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  require_projection_shape(graph, subject, 2);
  REQUIRE(graph.fact(subject, projection_selected).value.words[0] == 2);

  // Matched owners shift without changing relative spelling/use descriptors.
  // A prepared PROJECT is nevertheless stale on ANY revision before borrowing.
  ckit::delta stale_project;
  REQUIRE(graph.prepare(rules[1], subject, stale_project) == ckit::result::ok);
  auto prefix = ckit::literal("pad;\n");
  auto old_provider = graph.inspect(provider).source;
  auto old_subject = graph.inspect(subject).source;
  REQUIRE(graph.replace(0, 0, prefix) == ckit::result::ok);
  REQUIRE(graph.commit(stale_project) == ckit::result::stale);
  REQUIRE(graph.effective(subject).handle == first);
  REQUIRE(graph.inspect(provider).source.begin == old_provider.begin + prefix.size);
  REQUIRE(graph.inspect(subject).source.begin == old_subject.begin + prefix.size);
  require_projection_shape(graph, subject, 2);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  REQUIRE(graph.effective(stable).handle == stable_projection);
  REQUIRE(graph.inspect(stable).content_version == stable_content);
  REQUIRE(graph.fact(stable, projection_stable).version == stable_fact.version);
  REQUIRE(fixture.stable_calls == stable_calls && fixture.stable_project_calls == stable_projects);

  // A source edit replaces only its raw definition owner; its unchanged reader
  // loses projection and semantics BEFORE any producer callback reruns.
  auto definition_token = graph.region_token(provider, 3);
  REQUIRE(ckit::equal(graph.token_text(definition_token), ckit::literal("T")));
  auto old_node = graph.effective_grammarlet(first, 2).handle;
  ckit::delta old_choice;
  REQUIRE(graph.prepare(rules[3], subject, old_choice) == ckit::result::ok);
  REQUIRE(graph.replace(definition_token.source.begin, 1, ckit::literal("U")) == ckit::result::ok);
  REQUIRE(!graph.contains(provider) && graph.contains(subject));
  REQUIRE(!graph.effective(subject).present && !graph.contains(first));
  REQUIRE(!graph.effective_grammarlet(old_node.projection, old_node.index).handle);
  REQUIRE(!graph.fact(subject, projection_selected).present);
  REQUIRE(graph.commit(old_choice) == ckit::result::stale);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  auto replacement = graph.effective(subject);
  REQUIRE(replacement.present && replacement.handle != first && replacement.grammarlet_count == 3);
  REQUIRE(ckit::equal(graph.effective_text(replacement.handle, 2), ckit::literal("U")));
  REQUIRE(graph.effective_grammarlet(replacement.handle, 2).candidates == 2);
  REQUIRE(graph.effective(stable).handle == stable_projection && graph.fact(stable, projection_stable).version == stable_fact.version);
  REQUIRE(fixture.stable_calls == stable_calls && fixture.stable_project_calls == stable_projects);
  auto calls = graph.counters().rule_calls;
  REQUIRE(graph.run(workers).status == ckit::result::ok && graph.counters().rule_calls == calls);
  uint64_t signature = ckit::key(graph.source());
  for (size_t i = 0; i < replacement.token_count; ++i)
    signature = (signature ^ ckit::key(graph.effective_text(replacement.handle, i))) * 1099511628211ull;
  for (size_t i = 0; i < replacement.grammarlet_count; ++i) {
    auto node = graph.effective_grammarlet(replacement.handle, i);
    signature = (signature ^ node.candidates ^ node.first_token ^ node.token_count) * 1099511628211ull;
  }
  return signature ^ graph.fact(subject, projection_selected).value.words[0];
}

void effective_tombstones_and_anchor_invalidation(size_t workers) noexcept {
  projection_fixture fixture{};
  ckit::graph graph{projection_options()};
  uint32_t rules[4]{};
  install_projection_fixture(graph, fixture, rules);
  REQUIRE(graph.set_source(ckit::literal("provide ((T))-2*3; role type; use CHOICE; stable 7;")) == ckit::result::ok);
  auto subject = find_region(graph, "use"), provider = find_region(graph, "provide");
  auto initial = graph.effective(subject);
  REQUIRE(!initial.present);
  ckit::delta absent;
  REQUIRE(graph.prepare(rules[2], subject, absent) == ckit::result::ok);
  REQUIRE(absent.state() == ckit::availability::blocked);
  auto content = graph.inspect(subject).content_version;
  projection_commit(graph, rules[0], provider);
  projection_commit(graph, rules[1], subject);
  auto present = graph.effective(subject);
  REQUIRE(present.present && present.handle.version > initial.handle.version);
  fixture.omit = true;
  projection_commit(graph, rules[1], subject);
  auto omitted = graph.effective(subject);
  REQUIRE(!omitted.present && omitted.handle.version > present.handle.version);
  REQUIRE(graph.inspect(subject).content_version == content);
  // Absent->present->absent is NOT an ABA: no second prepare of this rule has
  // superseded the old ticket, and it captured no ordinary facts whatsoever.
  REQUIRE(graph.commit(absent) == ckit::result::stale);
  REQUIRE(!graph.contains(present.handle));
  projection_commit(graph, rules[2], subject);
  fixture.omit = false;
  projection_commit(graph, rules[1], subject);
  REQUIRE(graph.effective(subject).handle.version > omitted.handle.version);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  require_projection_shape(graph, subject, 1);

  // Deliberately remove the ordinary fact dependency from this KERNEL control.
  // Raw-anchor ownership alone must still retire the artifact and its readers.
  fixture.untracked = true;
  projection_commit(graph, rules[1], subject);
  auto old = graph.effective(subject).handle;
  auto stable = find_region(graph, "stable");
  auto stable_projection = graph.effective(stable).handle;
  auto stable_fact = graph.fact(stable, projection_stable);
  auto stable_calls = fixture.stable_calls, stable_projects = fixture.stable_project_calls;
  auto revision = graph.source_revision();
  REQUIRE(graph.invalidate(provider) == ckit::result::ok);
  REQUIRE(graph.source_revision() == revision && graph.contains(provider));
  REQUIRE(!graph.effective(subject).present && !graph.contains(old));
  REQUIRE(!graph.fact(subject, projection_selected).present);
  REQUIRE(graph.effective(stable).handle == stable_projection);
  // The anchor-only control has established retirement. Recovery must restore
  // ordinary absence observation: a deliberately untracked missing fact is
  // not a subscription and cannot promise a later wakeup.
  fixture.untracked = false;
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  require_projection_shape(graph, subject, 1);
  REQUIRE(graph.effective(subject).handle != old);
  fixture.untracked = true;
  projection_commit(graph, rules[1], subject);
  old = graph.effective(subject).handle;
  auto token = graph.region_token(provider, 3);
  REQUIRE(graph.replace(token.source.begin, 1, ckit::literal("U")) == ckit::result::ok);
  REQUIRE(!graph.contains(provider) && !graph.contains(old) && !graph.effective(subject).present);
  fixture.untracked = false;
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  auto restored = graph.effective(subject);
  REQUIRE(restored.present && restored.handle != old);
  REQUIRE(ckit::equal(graph.effective_text(restored.handle, 2), ckit::literal("U")));
  REQUIRE(graph.effective_grammarlet(restored.handle, 2).candidates == 1);
  REQUIRE(graph.effective(stable).handle == stable_projection && graph.fact(stable, projection_stable).version == stable_fact.version);
  REQUIRE(fixture.stable_calls == stable_calls && fixture.stable_project_calls == stable_projects);
  // Explicitly invalidating the projected owner preserves raw owner generation
  // but retires every effective version and its semantic products.
  REQUIRE(graph.invalidate(subject) == ckit::result::ok);
  REQUIRE(graph.contains(subject) && !graph.contains(restored.handle) && !graph.effective(subject).present);
  REQUIRE(!graph.fact(subject, projection_selected).present);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  REQUIRE(graph.effective(subject).present && graph.effective(subject).handle != restored.handle);
  fixture.untracked = false;
  projection_commit(graph, rules[1], subject); // restore ordinary source dependency
  provider = find_region(graph, "provide");
  auto source_region = graph.inspect(provider).source;
  REQUIRE(graph.replace(source_region.begin, source_region.end - source_region.begin,
                        ckit::literal("provide off;")) == ckit::result::ok);
  REQUIRE(!graph.effective(subject).present && graph.run(workers).status == ckit::result::ok);
  REQUIRE(!graph.effective(subject).present && graph.inspect(subject).state == ckit::availability::blocked);
  provider = find_region(graph, "provide");
  source_region = graph.inspect(provider).source;
  REQUIRE(graph.replace(source_region.begin, source_region.end - source_region.begin,
                        ckit::literal("provide ((T))-2*3;")) == ckit::result::ok);
  REQUIRE(graph.run(workers).status == ckit::result::ok);
  require_projection_shape(graph, subject, 1);
  REQUIRE(graph.effective(stable).handle == stable_projection && graph.fact(stable, projection_stable).version == stable_fact.version);
}

void projection_only_rule(ckit::context& context, ckit::delta& delta,
                           void* opaque) noexcept {
  if (!first_is(context, "use")) return;
  auto& fixture = *static_cast<projection_fixture*>(opaque);
  delta.project(fixture.staging[context.subject().handle.slot], 9);
}
struct forced_projection_node {
  ckit::effective_grammarlet_handle node{};
  projection_fixture* fixture{};
  bool mix_project{};
};
void forced_projection_narrow_rule(ckit::context& context, ckit::delta& delta,
                                    void* opaque) noexcept {
  auto& forced = *static_cast<forced_projection_node*>(opaque);
  (void)context.effective();
  (void)delta.narrow_effective_grammarlet(forced.node, 0);
  if (forced.mix_project) delta.project(forced.fixture->staging[context.subject().handle.slot], 9);
  REQUIRE(delta.emit(9993, number(1)));
}
void projection_twenty_four_reads_rule(ckit::context& context, ckit::delta& delta,
                                       void*) noexcept {
  auto effective = context.effective();
  for (uint64_t i = 0; i < ckit::delta::max_reads; ++i) (void)context.read({}, 2000 + i);
  REQUIRE(delta.emit(9992, number(effective.present ? effective.token_count : 0)));
}

void effective_atomic_failures_and_limits() noexcept {
  for (unsigned fault = 1; fault <= 8; ++fault) {
    projection_fixture fixture{};
    ckit::graph graph{projection_options()};
    uint32_t rules[4]{};
    install_projection_fixture(graph, fixture, rules);
    auto source = ckit::literal("provide ((T))-2*3; role type; use CHOICE; stable 7;");
    REQUIRE(graph.set_source(source) == ckit::result::ok && graph.run(4).status == ckit::result::ok);
    auto subject = find_region(graph, "use");
    if (fault == 7) REQUIRE(graph.publish_fact(subject, projection_conflict, number(99)) == ckit::result::ok);
    if (fault == 8) {
      // Fill every remaining FACT slot; valid projection data must not publish
      // when a later ordinary output cannot fit the SAME transaction.
      uint64_t key = 3000;
      while (graph.publish_fact({}, key++, number(1)) == ckit::result::ok) {}
    }
    auto handle = graph.effective(subject).handle;
    auto ready = graph.fact(subject, projection_ready), selected = graph.fact(subject, projection_selected);
    auto before = graph.counters();
    fixture.fault = fault;
    ckit::delta prepared;
    REQUIRE(graph.prepare(rules[1], subject, prepared) == ckit::result::ok);
    REQUIRE(graph.commit(prepared) == ((fault == 1 || fault == 8) ? ckit::result::exhausted : ckit::result::invalid_argument));
    REQUIRE(graph.effective(subject).handle == handle);
    REQUIRE(graph.fact(subject, projection_ready).version == ready.version && graph.fact(subject, projection_selected).version == selected.version);
    REQUIRE(graph.counters().committed == before.committed && graph.counters().live_facts == before.live_facts);
    REQUIRE(!graph.fact(subject, 9991).present && ckit::equal(graph.source(), source));
    require_projection_shape(graph, subject, 1);
    fixture.fault = 0;
    projection_commit(graph, rules[1], subject);
    REQUIRE(graph.effective(subject).handle == handle);
  }
  {
    projection_fixture fixture{};
    fixture.untracked = true; // isolate the implicit spelling-owner observation
    ckit::graph graph{projection_options()};
    uint32_t rules[4]{};
    install_projection_fixture(graph, fixture, rules);
    REQUIRE(graph.set_source(ckit::literal("provide ((T))-2*3; role type; use CHOICE;")) == ckit::result::ok);
    auto subject = find_region(graph, "use"), provider = find_region(graph, "provide");
    projection_commit(graph, rules[0], provider);
    ckit::delta old_anchor;
    REQUIRE(graph.prepare(rules[1], subject, old_anchor) == ckit::result::ok);
    auto revision = graph.source_revision(), content = graph.inspect(subject).content_version;
    REQUIRE(graph.invalidate(provider) == ckit::result::ok);
    REQUIRE(graph.source_revision() == revision && graph.inspect(subject).content_version == content);
    REQUIRE(graph.commit(old_anchor) == ckit::result::stale);
    REQUIRE(!graph.effective(subject).present && !graph.fact(subject, projection_ready).present);
  }
  {
    projection_fixture fixture{};
    ckit::graph graph{projection_options()};
    uint32_t rules[4]{};
    install_projection_fixture(graph, fixture, rules);
    REQUIRE(graph.set_source(ckit::literal("provide ((T))-2*3; role type; use CHOICE; stable 7;")) == ckit::result::ok);
    REQUIRE(graph.run(1).status == ckit::result::ok);
    auto subject = find_region(graph, "use");
    auto old = graph.effective(subject).handle;
    auto selected = graph.fact(subject, projection_selected);
    uint32_t conflict{};
    REQUIRE(graph.add_rule({905, projection_only_rule, &fixture}, &conflict) == ckit::result::ok);
    ckit::delta other_producer;
    REQUIRE(graph.prepare(conflict, subject, other_producer) == ckit::result::ok);
    REQUIRE(graph.commit(other_producer) == ckit::result::invalid_argument);
    REQUIRE(graph.effective(subject).handle == old && graph.fact(subject, projection_selected).version == selected.version);

    forced_projection_node forced{graph.effective_grammarlet(old, 2).handle, &fixture};
    uint32_t narrowing{};
    REQUIRE(graph.add_rule({906, forced_projection_narrow_rule, &forced}, &narrowing) == ckit::result::ok);
    forced.node.index = 99;
    ckit::delta bad_ordinal;
    REQUIRE(graph.prepare(narrowing, subject, bad_ordinal) == ckit::result::ok);
    REQUIRE(graph.commit(bad_ordinal) == ckit::result::invalid_argument);
    REQUIRE(!graph.fact(subject, 9993).present && graph.effective(subject).handle == old);
    forced.node = graph.effective_grammarlet(old, 2).handle;
    forced.mix_project = true;
    ckit::delta mixed;
    REQUIRE(graph.prepare(narrowing, subject, mixed) == ckit::result::ok);
    REQUIRE(graph.commit(mixed) == ckit::result::invalid_argument);
    REQUIRE(!graph.fact(subject, 9993).present && graph.effective_grammarlet(old, 2).candidates == 1);
    forced.mix_project = false;
    auto stable = find_region(graph, "stable");
    forced.node = graph.effective_grammarlet(graph.effective(stable).handle, 0).handle;
    ckit::delta wrong_owner;
    REQUIRE(graph.prepare(narrowing, subject, wrong_owner) == ckit::result::ok);
    REQUIRE(graph.commit(wrong_owner) == ckit::result::invalid_argument);
    REQUIRE(!graph.fact(subject, 9993).present);
    // Projection reads do not consume one of the24 fact-read entries.
    uint32_t full_reads{};
    REQUIRE(graph.add_rule({907, projection_twenty_four_reads_rule, nullptr}, &full_reads) == ckit::result::ok);
    projection_commit(graph, full_reads, subject);
    REQUIRE(graph.fact(subject, 9992).present && graph.fact(subject, 9992).value.words[0] == 9);

    // A valid old ordinal cannot target a recreated projection at the same raw
    // owner; this rule's callback is not prepared again until AFTER replacement.
    forced.node = graph.effective_grammarlet(old, 2).handle;
    fixture.omit = true;
    projection_commit(graph, rules[1], subject);
    fixture.omit = false;
    projection_commit(graph, rules[1], subject);
    auto current = graph.effective(subject).handle;
    REQUIRE(current != old);
    ckit::delta old_version;
    REQUIRE(graph.prepare(narrowing, subject, old_version) == ckit::result::ok);
    REQUIRE(graph.commit(old_version) == ckit::result::stale);
    REQUIRE(!graph.fact(subject, 9993).present && graph.effective(subject).handle == current);
    REQUIRE(!graph.contains(old) && !graph.effective_token_at(old, 0).spelling.owner && graph.effective_text(old, 0).size == 0);
  }
  {
    projection_fixture fixture{};
    auto options = projection_options(0);
    ckit::graph disabled{options};
    uint32_t rules[4]{};
    install_projection_fixture(disabled, fixture, rules);
    REQUIRE(disabled.set_source(ckit::literal("provide ((T))-2*3; role type; use CHOICE;")) == ckit::result::ok);
    auto provider = find_region(disabled, "provide"), subject = find_region(disabled, "use");
    projection_commit(disabled, rules[0], provider);
    ckit::delta rejected;
    REQUIRE(disabled.prepare(rules[1], subject, rejected) == ckit::result::ok);
    auto before = disabled.counters();
    REQUIRE(disabled.commit(rejected) == ckit::result::exhausted);
    REQUIRE(!disabled.effective(subject).present && !disabled.fact(subject, projection_ready).present);
    REQUIRE(disabled.counters().committed == before.committed && disabled.counters().live_facts == before.live_facts);
    ckit::graph enabled{projection_options()};
    REQUIRE(enabled.valid() && enabled.counters().live_bytes > disabled.counters().live_bytes);
    auto tiny = projection_options(); tiny.budget.memory_bytes = 1;
    ckit::graph no_memory{tiny};
    REQUIRE(!no_memory.valid() && no_memory.set_source(ckit::literal("use CHOICE;")) != ckit::result::ok);
    auto overflow = projection_options(__SIZE_MAX__);
    ckit::graph invalid{overflow};
    REQUIRE(!invalid.valid());
  }
}

void test_effective_token_artifacts_and_generated_grammarlets() noexcept {
  REQUIRE(effective_progress_edits_and_reuse(1) == effective_progress_edits_and_reuse(4));
  effective_tombstones_and_anchor_invalidation(1);
  effective_tombstones_and_anchor_invalidation(4);
  effective_atomic_failures_and_limits();
  puts("kernel: owned effective tokens, generated containment, source dependencies, atomic publication and P1/P4");
}

// Group21 is a generic source-produced gate, NOT C conditional preprocessing.
// The framer finds physical comment fences but never decides which arm is live.
// Arm spans start INSIDE each marker's block comment: whole-source tokens have
// already consumed its trailing */; relexing a fragment would invent tokens.
constexpr uint64_t visibility_header = 1101, visibility_gate = 1102;
constexpr uint64_t visibility_closed = 1103, visibility_child = 1104;
constexpr uint64_t visibility_observed = 1105, visibility_stable = 1106;
constexpr uint64_t visibility_rejected = 1107;
struct visibility_fixture {
  ckit::effective_token staging[24][16]{};
  uint64_t remapped_topology{}, child_calls{}, prefix_calls{}, frames{};
  unsigned frame_fault{};
};

size_t visibility_find(ckit::text_view text, char const* word) noexcept {
  const size_t size = strlen(word);
  for (size_t i = 0; i <= text.size && size <= text.size - i; ++i)
    if (!memcmp(text.data + i, word, size)) return i;
  return __SIZE_MAX__;
}
ckit::result visibility_frame(ckit::text_view text, ckit::token const* tokens,
                              size_t count, ckit::span* output, size_t capacity,
                              size_t& used, void* opaque) noexcept {
  auto& fixture = *static_cast<visibility_fixture*>(opaque);
  ++fixture.frames; used = 0;
  const auto left = visibility_find(text, "/*L*/");
  const auto right = visibility_find(text, "/*R*/");
  const auto end = visibility_find(text, "/*E*/");
  if (left == __SIZE_MAX__ && right == __SIZE_MAX__ && end == __SIZE_MAX__)
    return ckit::result::ok;
  if (left == __SIZE_MAX__ || right == __SIZE_MAX__ || end == __SIZE_MAX__ ||
      left >= right || right >= end) return ckit::result::invalid_argument;
  // Authoritative lexical descriptors retain absolute ORIGINAL source spans.
  for (size_t i = 0; i < count; ++i)
    REQUIRE(tokens[i].source.begin < tokens[i].source.end && tokens[i].source.end <= text.size);
  if (capacity < 2) return ckit::result::exhausted;
  output[0] = {left + 3, right}; output[1] = {right + 3, end}; used = 2;
  switch (fixture.frame_fault) {
    case 1: used = capacity + 1; break;
    case 2: output[0].end = text.size + 1; break;
    case 3: output[0].begin = output[0].end + 1; break;
    case 4: { auto old = output[0]; output[0] = output[1]; output[1] = old; break; }
    case 5: output[0].end = output[1].begin + 1; break;
    case 6: output[0].begin = visibility_find(text, "left") + 1; break;
    case 7: return ckit::result::invalid_argument;
    default: break;
  }
  return ckit::result::ok;
}
ckit::options visibility_options(visibility_fixture& fixture) noexcept {
  auto options = command_options(); options.mode = ckit::coarse_mode::c_units;
  options.budget.source_bytes = 4096; options.budget.tokens = 256;
  options.budget.regions = 24; options.budget.facts = 192;
  options.budget.memory_bytes = 4 * 1024 * 1024;
  options.budget.effective_tokens_per_region = 16;
  options.frame_source = visibility_frame; options.frame_user = &fixture;
  return options;
}
void visibility_remap(ckit::graph const& graph, visibility_fixture& fixture) noexcept {
  fixture.remapped_topology = graph.topology_revision();
}
void visibility_callback(ckit::context const& context, visibility_fixture const& fixture) noexcept {
  // A topology-yield lets the coordinator remap before ANY fresh callback.
  REQUIRE(context.owner().topology_revision() == fixture.remapped_topology);
}
ckit::region_handle visibility_parent(ckit::graph const& graph, size_t ordinal) noexcept {
  for (size_t i = 0; i < graph.region_count(); ++i) {
    auto owner = graph.region(i);
    if (owner.kind == ckit::region_kind::source_chunk && ordinal-- == 0) return owner.handle;
  }
  failed("source chunk exists", __LINE__);
}
size_t visibility_arm(ckit::graph const& graph, ckit::region_handle subject) noexcept {
  for (size_t i = 0; i < 2; ++i) if (visibility_parent(graph, i) == subject) return i;
  failed("source chunk has physical source order", __LINE__);
}
ckit::region_handle visibility_find_child(ckit::graph const& graph, char const* name) noexcept {
  for (size_t i = 0; i < graph.region_count(); ++i) {
    auto child = graph.region(i);
    if (child.parent && child.token_count &&
        ckit::equal(graph.token_text(graph.region_token(child.handle, 0)), ckit::literal(name))) return child.handle;
  }
  failed("selected child exists", __LINE__);
}
void visibility_syntax_rule(ckit::context& context, ckit::delta& delta, void* opaque) noexcept {
  auto& fixture = *static_cast<visibility_fixture*>(opaque); visibility_callback(context, fixture);
  if (first_is(context, "gate")) {
    REQUIRE(context.token_count() == 3);
    auto word = context.text(context.token_at(1));
    const uint64_t state = ckit::equal(word, ckit::literal("on")) ? 1 :
                           ckit::equal(word, ckit::literal("off")) ? 0 : 2;
    REQUIRE(ckit::equal(word, ckit::literal("on")) ||
            ckit::equal(word, ckit::literal("off")) || ckit::equal(word, ckit::literal("pending")));
    REQUIRE(delta.emit(visibility_header, number(state), ckit::fact_domain::syntax));
  } else if (first_is(context, "prefix") || first_is(context, "suffix")) {
    if (first_is(context, "prefix")) increment(fixture.prefix_calls);
    REQUIRE(delta.emit(visibility_stable, number(7)));
  }
}
void visibility_gate_rule(ckit::context& context, ckit::delta& delta, void* opaque) noexcept {
  visibility_callback(context, *static_cast<visibility_fixture*>(opaque));
  if (!first_is(context, "gate")) return;
  ckit::fact_value header{};
  if (!context.require(context.subject().handle, visibility_header, header)) return;
  if (header.words[0] == 2) { delta.block(); return; }
  // Fact PRESENCE is explicit producer completion; value0 is completed absence.
  REQUIRE(delta.emit(visibility_gate, header));
}
void visibility_selector_rule(ckit::context& context, ckit::delta& delta, void* opaque) noexcept {
  visibility_callback(context, *static_cast<visibility_fixture*>(opaque));
  ckit::fact_value gate{};
  if (!context.require(find_region(context.owner(), "gate"), visibility_gate, gate)) return;
  const auto arm = visibility_arm(context.owner(), context.subject().handle);
  auto selected = number(arm == (gate.words[0] ? 0 : 1));
  selected.words[1] = arm;
  REQUIRE(delta.emit(visibility_closed, selected));
  delta.carve_source(selected.words[0] != 0);
}
void visibility_child_rule(ckit::context& context, ckit::delta& delta, void* opaque) noexcept {
  auto& fixture = *static_cast<visibility_fixture*>(opaque); visibility_callback(context, fixture);
  auto parent = context.subject().parent;
  if (!parent) return;
  ckit::fact_value closed{};
  if (!context.require(parent, visibility_closed, closed)) return;
  REQUIRE(closed.words[0] == 1); increment(fixture.child_calls);
  const bool left = first_is(context, "left");
  REQUIRE(left || first_is(context, "right"));
  REQUIRE(context.subject().handle.slot < 24 && context.token_count() <= 16);
  const auto source = context.subject().source;
  auto& staging = fixture.staging[context.subject().handle.slot];
  for (size_t i = 0; i < context.token_count(); ++i) {
    auto token = context.token_at(i);
    REQUIRE(token.source.begin >= source.begin && token.source.end <= source.end);
    auto relative = ckit::span{token.source.begin - source.begin, token.source.end - source.begin};
    staging[i] = {token.kind, relative, {context.subject().handle, relative}};
  }
  delta.project(staging, context.token_count()); delta.narrow(3);
  for (size_t i = 1; i < context.owner().grammarlet_count(context.subject().handle); ++i)
    REQUIRE(delta.narrow_grammarlet(uint32_t(i), 3));
  REQUIRE(delta.emit(visibility_child, number(left ? 41 : 42)));
}
void visibility_observer_rule(ckit::context& context, ckit::delta& delta, void* opaque) noexcept {
  visibility_callback(context, *static_cast<visibility_fixture*>(opaque));
  if (!first_is(context, "watch")) return;
  ckit::fact_value closed[2]{};
  // Raw inspection captures NOTHING. Both source-produced closure facts are
  // mandatory even when currently no child exists (including negative ABA).
  for (size_t i = 0; i < 2; ++i)
    if (!context.require(visibility_parent(context.owner(), i), visibility_closed, closed[i])) return;
  auto value = number(0);
  for (size_t i = 0; i < context.owner().region_count(); ++i) {
    auto child = context.owner().region(i);
    if (!child.parent) continue;
    ckit::fact_value observed{};
    if (!context.require(child.handle, visibility_child, observed)) return;
    value.words[0] += observed.words[0]; ++value.words[1];
  }
  REQUIRE(delta.emit(visibility_observed, value));
}
void install_visibility(ckit::graph& graph, visibility_fixture& fixture, uint32_t rules[5]) noexcept {
  const auto ordinary = ~ckit::kind_mask(ckit::region_kind::source_chunk);
  REQUIRE(graph.add_rule({1101, visibility_syntax_rule, &fixture, ordinary}, rules) == ckit::result::ok);
  REQUIRE(graph.add_rule({1102, visibility_gate_rule, &fixture, ordinary}, rules + 1) == ckit::result::ok);
  REQUIRE(graph.add_rule({1103, visibility_selector_rule, &fixture, ckit::kind_mask(ckit::region_kind::source_chunk)}, rules + 2) == ckit::result::ok);
  REQUIRE(graph.add_rule({1104, visibility_child_rule, &fixture, ordinary}, rules + 3) == ckit::result::ok);
  REQUIRE(graph.add_rule({1105, visibility_observer_rule, &fixture, ordinary}, rules + 4) == ckit::result::ok);
}
ckit::run_report visibility_run(ckit::graph& graph, visibility_fixture& fixture, size_t workers) noexcept {
  for (size_t i = 0; i < 64; ++i) {
    visibility_remap(graph, fixture); const auto before = graph.topology_revision();
    auto report = graph.run(workers); REQUIRE(report.status == ckit::result::ok);
    if (!report.topology_changed) return report;
    REQUIRE(graph.topology_revision() != before);
  }
  failed("finite fixture settles after topology remaps", __LINE__);
}
void visibility_commit(ckit::graph& graph, visibility_fixture& fixture,
                        uint32_t rule, ckit::region_handle subject) noexcept {
  visibility_remap(graph, fixture); ckit::delta delta;
  REQUIRE(graph.prepare(rule, subject, delta) == ckit::result::ok);
  REQUIRE(graph.commit(delta) == ckit::result::ok);
}
constexpr char visibility_source[] =
  "gate on;\nprefix;\n/*L*/ left(1);\n/*R*/ ) ] } {\n/*E*/ watch;\nsuffix;\n";
constexpr char visibility_both[] =
  "gate on;\nprefix;\n/*L*/ left(1);\n/*R*/ right(2);\n/*E*/ watch;\nsuffix;\n";

void visibility_progress_lifetimes_and_reuse(size_t workers) noexcept {
  visibility_fixture fixture{}; ckit::graph graph{visibility_options(fixture)};
  uint32_t rules[5]{}; install_visibility(graph, fixture, rules);
  char input[sizeof visibility_source]{}; memcpy(input, visibility_source, sizeof input);
  REQUIRE(graph.set_source({input, sizeof input - 1}) == ckit::result::ok);
  memset(input, '?', sizeof input);
  REQUIRE(ckit::equal(graph.source(), ckit::literal(visibility_source)) && graph.region_count() == 6);
  auto gate = find_region(graph, "gate"), prefix = find_region(graph, "prefix");
  auto left = visibility_parent(graph, 0), right = visibility_parent(graph, 1);
  REQUIRE(graph.grammarlet_count(left) == 1 && graph.grammarlet_count(right) == 1);
  REQUIRE(graph.inspect(right).state != ckit::availability::error);
  visibility_commit(graph, fixture, rules[2], left);
  REQUIRE(graph.inspect(left).state == ckit::availability::blocked);
  REQUIRE(!graph.source_visibility(left).present && !graph.fact(left, visibility_closed).present);
  visibility_commit(graph, fixture, rules[0], prefix);
  REQUIRE(graph.fact(prefix, visibility_stable).present); // no whole-source barrier
  visibility_run(graph, fixture, workers);
  auto child = visibility_find_child(graph, "left"), watch = find_region(graph, "watch");
  auto child_view = graph.inspect(child); auto projected = graph.effective(child).handle;
  REQUIRE(child_view.parent == left && graph.source_visibility(left).present && graph.source_visibility(left).selected);
  REQUIRE(graph.source_visibility(left).child_count == 1 && graph.source_visibility(right).present && !graph.source_visibility(right).selected);
  REQUIRE(graph.fact(watch, visibility_observed).value.words[0] == 41 && graph.inspect(child).candidates == 3);
  REQUIRE(projected && graph.effective(child).token_count == 5);
  for (size_t i = 0; i < graph.inspect(child).token_count; ++i) {
    auto token = graph.region_token(child, i);
    REQUIRE(token.source.begin >= child_view.source.begin && token.source.end <= child_view.source.end);
    REQUIRE(ckit::equal(graph.token_text(token), graph.effective_text(projected, i)));
  }
  REQUIRE(graph.line_at(child_view.source.begin) == 3);
  memset(fixture.staging, 0xee, sizeof fixture.staging);
  REQUIRE(ckit::equal(graph.effective_text(projected, 0), ckit::literal("left")));
  auto stable_version = graph.fact(prefix, visibility_stable).version;
  auto child_fact = graph.fact(child, visibility_child).version;
  auto calls = fixture.child_calls, prefix_calls = fixture.prefix_calls;
  auto parent_content = graph.inspect(left).content_version;
  auto visibility = graph.source_visibility(left);
  visibility_remap(graph, fixture); ckit::delta any_revision;
  REQUIRE(graph.prepare(rules[2], left, any_revision) == ckit::result::ok);
  REQUIRE(graph.replace(0, 0, ckit::literal("/* mapped */")) == ckit::result::ok);
  REQUIRE(graph.inspect(left).content_version == parent_content && graph.contains(child));
  REQUIRE(graph.commit(any_revision) == ckit::result::stale);
  visibility_commit(graph, fixture, rules[2], left); // identical selection is a no-op
  visibility_run(graph, fixture, workers);
  REQUIRE(graph.source_visibility(left).version == visibility.version);
  REQUIRE(graph.effective(child).handle == projected && graph.fact(child, visibility_child).version == child_fact);
  REQUIRE(graph.fact(prefix, visibility_stable).version == stable_version && fixture.child_calls == calls && fixture.prefix_calls == prefix_calls);

  visibility_remap(graph, fixture); ckit::delta old_child, old_choice;
  REQUIRE(graph.prepare(rules[3], child, old_child) == ckit::result::ok);
  REQUIRE(graph.prepare(rules[2], left, old_choice) == ckit::result::ok);
  const auto topology = graph.topology_revision();
  REQUIRE(graph.invalidate(gate) == ckit::result::ok);
  REQUIRE(graph.topology_revision() != topology && !graph.contains(child) && !graph.contains(projected));
  REQUIRE(!graph.source_visibility(left).present && graph.source_visibility(left).version != visibility.version);
  REQUIRE(!graph.fact(left, visibility_closed).present && !graph.fact(watch, visibility_observed).present);
  REQUIRE(graph.fact(prefix, visibility_stable).version == stable_version);
  memset(fixture.staging, 0xee, sizeof fixture.staging);
  REQUIRE(graph.commit(old_child) == ckit::result::stale && graph.commit(old_choice) == ckit::result::stale);
  visibility_run(graph, fixture, workers);
  auto replacement = visibility_find_child(graph, "left");
  REQUIRE(replacement != child && !graph.contains(child) && graph.fact(watch, visibility_observed).value.words[0] == 41);
}

void visibility_flip_pending_empty_and_diagnostics(size_t workers) noexcept {
  visibility_fixture fixture{}; ckit::graph graph{visibility_options(fixture)};
  uint32_t rules[5]{}; install_visibility(graph, fixture, rules);
  REQUIRE(graph.set_source(ckit::literal(visibility_both)) == ckit::result::ok);
  visibility_run(graph, fixture, workers); auto watch = find_region(graph, "watch");
  auto old = visibility_find_child(graph, "left"); auto prefix = find_region(graph, "prefix");
  const auto stable = graph.fact(prefix, visibility_stable).version;
  REQUIRE(graph.replace(strlen("gate "), 2, ckit::literal("off")) == ckit::result::ok);
  REQUIRE(!graph.contains(old) && !graph.fact(watch, visibility_observed).present);
  visibility_run(graph, fixture, workers); auto right = visibility_find_child(graph, "right");
  REQUIRE(graph.inspect(right).parent == visibility_parent(graph, 1));
  REQUIRE(graph.fact(watch, visibility_observed).value.words[0] == 42);
  REQUIRE(graph.fact(prefix, visibility_stable).version == stable);
  REQUIRE(graph.replace(strlen("gate "), 3, ckit::literal("pending")) == ckit::result::ok);
  REQUIRE(!graph.contains(right)); visibility_run(graph, fixture, workers);
  REQUIRE(!graph.fact(watch, visibility_observed).present);
  REQUIRE(graph.inspect(visibility_parent(graph, 0)).state == ckit::availability::blocked);
  REQUIRE(graph.region_diagnostic(visibility_parent(graph, 0)).message[0] == '\0');
  REQUIRE(graph.replace(strlen("gate "), 7, ckit::literal("on")) == ckit::result::ok);
  visibility_run(graph, fixture, workers);
  REQUIRE(graph.fact(watch, visibility_observed).value.words[0] == 41);
  visibility_fixture other{}; ckit::graph fresh{visibility_options(other)};
  uint32_t other_rules[5]{}; install_visibility(fresh, other, other_rules);
  REQUIRE(fresh.set_source(graph.source()) == ckit::result::ok); visibility_run(fresh, other, 1);
  REQUIRE(fresh.region_count() == graph.region_count());
  for (size_t i = 0; i < graph.region_count(); ++i) {
    auto a = graph.region(i), b = fresh.region(i);
    REQUIRE(a.kind == b.kind && a.state == b.state && a.candidates == b.candidates && a.token_count == b.token_count);
    REQUIRE(a.source.begin == b.source.begin && a.source.end == b.source.end && bool(a.parent) == bool(b.parent));
    REQUIRE(ckit::equal(graph.bytes(a.handle), fresh.bytes(b.handle)));
  }

  REQUIRE(graph.set_source(ckit::literal("gate on;\nprefix;\n/*L*/\n/*R*/ right(2);\n/*E*/ watch;\nsuffix;")) == ckit::result::ok);
  visibility_run(graph, fixture, workers); auto empty = graph.source_visibility(visibility_parent(graph, 0));
  auto hidden = graph.source_visibility(visibility_parent(graph, 1));
  REQUIRE(empty.present && empty.selected && empty.child_count == 0);
  REQUIRE(hidden.present && !hidden.selected && hidden.child_count == 0);
  watch = find_region(graph, "watch"); REQUIRE(graph.fact(watch, visibility_observed).present && graph.fact(watch, visibility_observed).value.words[0] == 0);
  visibility_remap(graph, fixture); ckit::delta old_negative;
  REQUIRE(graph.prepare(rules[4], watch, old_negative) == ckit::result::ok);
  REQUIRE(graph.invalidate(visibility_parent(graph, 0)) == ckit::result::ok);
  REQUIRE(!graph.fact(watch, visibility_observed).present && graph.commit(old_negative) == ckit::result::stale);
  visibility_run(graph, fixture, workers); REQUIRE(graph.fact(watch, visibility_observed).present);

  const char malformed[] = "gate off;\nprefix;\n/*L*/ left(1);\n/*R*/ ) ] } {\n/*E*/ watch;\nsuffix;";
  REQUIRE(graph.set_source(ckit::literal(malformed)) == ckit::result::ok);
  auto report = visibility_run(graph, fixture, workers); REQUIRE(report.errors != 0);
  bool origin{};
  for (size_t i = 0; i < graph.region_count(); ++i) {
    auto region = graph.region(i); if (region.state != ckit::availability::error) continue;
    auto error = graph.region_diagnostic(region.handle);
    REQUIRE(error.source.begin == size_t(strstr(malformed, ") ]") - malformed));
    REQUIRE(error.source.end == error.source.begin + 1 && graph.line_at(error.source.begin) == 4);
    origin = true; break;
  }
  REQUIRE(origin);
}

void visibility_bad_producer(ckit::context& context, ckit::delta& delta, void*) noexcept {
  delta.carve_source(true); REQUIRE(delta.emit(visibility_rejected, number(context.token_count())));
}
void visibility_conflicting_producer(ckit::context& context, ckit::delta& delta, void*) noexcept {
  ckit::fact_value gate{};
  if (!context.require(find_region(context.owner(), "gate"), visibility_gate, gate)) return;
  REQUIRE(delta.emit(visibility_closed, number(9)));
}
void visibility_atomic_bounds_and_defaults() noexcept {
  visibility_fixture fixture{}; auto options = visibility_options(fixture);
  ckit::graph graph{options}; uint32_t rules[5]{}; install_visibility(graph, fixture, rules);
  REQUIRE(graph.set_source(ckit::literal(visibility_both)) == ckit::result::ok); visibility_run(graph, fixture, 1);
  auto child = visibility_find_child(graph, "left"), watch = find_region(graph, "watch");
  auto old = graph.fact(watch, visibility_observed); auto source = graph.source();
  char owned[sizeof visibility_both]{}; memcpy(owned, source.data, source.size);
  auto revision = graph.source_revision(), topology = graph.topology_revision();
  for (fixture.frame_fault = 1; fixture.frame_fault <= 7; ++fixture.frame_fault) {
    REQUIRE(graph.append(ckit::literal(" ")) != ckit::result::ok);
    REQUIRE(ckit::equal(graph.source(), {owned, source.size}) && graph.source_revision() == revision);
    REQUIRE(graph.topology_revision() == topology && graph.contains(child));
    REQUIRE(graph.fact(watch, visibility_observed).version == old.version);
  }
  fixture.frame_fault = 0;
  REQUIRE(graph.set_source(ckit::literal("gate on; prefix { /*L*/ left; /*R*/ right; /*E*/ }")) != ckit::result::ok);
  REQUIRE(graph.contains(child) && graph.source_revision() == revision);

  uint32_t bad_rule{}; REQUIRE(graph.add_rule({1106, visibility_bad_producer, nullptr}, &bad_rule) == ckit::result::ok);
  ckit::delta bad; REQUIRE(graph.prepare(bad_rule, find_region(graph, "prefix"), bad) == ckit::result::ok);
  REQUIRE(graph.commit(bad) == ckit::result::invalid_argument && !graph.fact(find_region(graph, "prefix"), visibility_rejected).present);
  for (unsigned constraint = 0; constraint < 2; ++constraint) {
    visibility_fixture limited{}; auto small = visibility_options(limited);
    if (!constraint) small.budget.regions = 6; else small.budget.facts = 2;
    ckit::graph tiny{small}; uint32_t indices[5]{}; install_visibility(tiny, limited, indices);
    REQUIRE(tiny.set_source(ckit::literal(visibility_both)) == ckit::result::ok);
    auto gate = find_region(tiny, "gate"), parent = visibility_parent(tiny, 0);
    visibility_commit(tiny, limited, indices[0], gate); visibility_commit(tiny, limited, indices[1], gate);
    visibility_remap(tiny, limited); ckit::delta selected;
    REQUIRE(tiny.prepare(indices[2], parent, selected) == ckit::result::ok);
    auto before = tiny.counters(); REQUIRE(tiny.commit(selected) == ckit::result::exhausted);
    REQUIRE(tiny.region_count() == 6 && !tiny.source_visibility(parent).present && !tiny.fact(parent, visibility_closed).present);
    REQUIRE(tiny.counters().committed == before.committed && tiny.counters().live_facts == before.live_facts);
  }
  // A fact-key conflict must fail the WHOLE visibility transaction, including
  // child publication, even though child-carve capacity itself is sufficient.
  visibility_fixture collision{}; ckit::graph conflicting{visibility_options(collision)};
  uint32_t collision_rules[5]{}, competitor{}; install_visibility(conflicting, collision, collision_rules);
  REQUIRE(conflicting.add_rule({1107, visibility_conflicting_producer, nullptr,
          ckit::kind_mask(ckit::region_kind::source_chunk)}, &competitor) == ckit::result::ok);
  REQUIRE(conflicting.set_source(ckit::literal(visibility_both)) == ckit::result::ok);
  auto collision_gate = find_region(conflicting, "gate"), collision_parent = visibility_parent(conflicting, 0);
  visibility_commit(conflicting, collision, collision_rules[0], collision_gate);
  visibility_commit(conflicting, collision, collision_rules[1], collision_gate);
  visibility_commit(conflicting, collision, competitor, collision_parent);
  const auto prior_fact = conflicting.fact(collision_parent, visibility_closed);
  visibility_remap(conflicting, collision); ckit::delta conflicting_choice;
  REQUIRE(conflicting.prepare(collision_rules[2], collision_parent, conflicting_choice) == ckit::result::ok);
  const auto prior_counters = conflicting.counters();
  REQUIRE(conflicting.commit(conflicting_choice) == ckit::result::invalid_argument);
  REQUIRE(conflicting.region_count() == 6 && !conflicting.source_visibility(collision_parent).present);
  REQUIRE(conflicting.fact(collision_parent, visibility_closed).version == prior_fact.version &&
          conflicting.fact(collision_parent, visibility_closed).value.words[0] == 9);
  REQUIRE(conflicting.counters().committed == prior_counters.committed &&
          conflicting.counters().live_facts == prior_counters.live_facts);
  visibility_fixture raw{}; auto legacy = visibility_options(raw); legacy.frame_source = nullptr;
  ckit::graph disabled{legacy}; REQUIRE(disabled.set_source(ckit::literal(visibility_source)) == ckit::result::ok);
  REQUIRE(disabled.run(1).errors != 0 && raw.frames == 0);
  for (size_t i = 0; i < disabled.region_count(); ++i) {
    REQUIRE(disabled.region(i).kind != ckit::region_kind::source_chunk && !disabled.region(i).parent);
  }
  REQUIRE(graph.counters().live_bytes > disabled.counters().live_bytes);
  visibility_fixture bounded{}; auto cap = visibility_options(bounded); cap.budget.tokens = 8;
  ckit::graph token_cap{cap}; REQUIRE(token_cap.set_source(ckit::literal(visibility_source)) == ckit::result::exhausted);
  REQUIRE(token_cap.source().size == 0 && token_cap.region_count() == 0);
  cap = visibility_options(bounded); cap.budget.source_bytes = sizeof visibility_source - 2;
  ckit::graph source_cap{cap}; REQUIRE(source_cap.set_source(ckit::literal(visibility_source)) == ckit::result::exhausted);
  REQUIRE(source_cap.source().size == 0 && source_cap.region_count() == 0);
  cap = visibility_options(bounded); cap.budget.memory_bytes = 1;
  ckit::graph no_memory{cap}; REQUIRE(!no_memory.valid());
}

void visibility_cumulative_topology_work_limit() noexcept {
  constexpr char source[] = "gate on; /*L*/ left; /*R*/ right; /*E*/";
  visibility_fixture measured{}; ckit::graph calibration{visibility_options(measured)};
  uint32_t indices[5]{}; install_visibility(calibration, measured, indices);
  REQUIRE(calibration.set_source(ckit::literal(source)) == ckit::result::ok);
  visibility_remap(calibration, measured); auto first = calibration.run(1);
  REQUIRE(first.status == ckit::result::ok && first.topology_changed && first.calls != 0);
  // Observe this fixture's first safe yield, not a predicted scheduler formula.
  visibility_fixture fixture{}; auto options = visibility_options(fixture);
  options.budget.work_steps = first.calls;
  ckit::graph limited{options}; uint32_t rules[5]{}; install_visibility(limited, fixture, rules);
  REQUIRE(limited.set_source(ckit::literal(source)) == ckit::result::ok);
  visibility_remap(limited, fixture); auto initial = limited.run(1);
  REQUIRE(initial.status == ckit::result::ok && initial.topology_changed);
  const auto calls = limited.counters().rule_calls;
  visibility_remap(limited, fixture); auto resumed = limited.run(1);
  REQUIRE(resumed.status == ckit::result::work_limit && limited.counters().rule_calls == calls);
}

void test_source_anchored_visibility_before_child_carving() noexcept {
  visibility_progress_lifetimes_and_reuse(1); visibility_progress_lifetimes_and_reuse(4);
  visibility_flip_pending_empty_and_diagnostics(1); visibility_flip_pending_empty_and_diagnostics(4);
  visibility_atomic_bounds_and_defaults(); visibility_cumulative_topology_work_limit();
  puts("kernel: source-anchored opaque arms, source-produced closure, pre-carving visibility, immediate child retirement, atomic bounds, P1/P4 and cumulative topology work limit");
}

// Native-stack capacity is deliberately OUTSIDE the graph arena. Each owner
// writes its own observation; joined publication precedes coordinator checks.
struct stack_observation {
  bool joined_worker{};
  int query_error{};
  size_t bytes{};
};
struct stack_fixture {
  pthread_t coordinator{};
  uint64_t calls{}, joined_callbacks{};
  stack_observation observations[4]{};
};
ckit::options stack_options(size_t bytes) noexcept {
  auto options = command_options();
  options.budget.source_bytes = 128;
  options.budget.regions = 4;
  options.budget.tokens = 32;
  options.budget.facts = 16;
  options.budget.rules = 1;
  options.budget.work_steps = 4;
  options.budget.memory_bytes = 1024 * 1024;
  options.worker_stack_bytes = bytes;
  return options;
}
void stack_rule(ckit::context& context, ckit::delta& delta, void* opaque) noexcept {
  auto& fixture = *static_cast<stack_fixture*>(opaque);
  const auto slot = context.subject().handle.slot;
  REQUIRE(slot < 4);
  increment(fixture.calls);
  auto& observed = fixture.observations[slot];
  observed.joined_worker = !pthread_equal(pthread_self(), fixture.coordinator);
  if (observed.joined_worker) {
    increment(fixture.joined_callbacks);
#if defined(__linux__)
    pthread_attr_t attributes;
    observed.query_error = pthread_getattr_np(pthread_self(), &attributes);
    if (!observed.query_error) {
      observed.query_error = pthread_attr_getstacksize(&attributes, &observed.bytes);
      const auto destroyed = pthread_attr_destroy(&attributes);
      if (!observed.query_error) observed.query_error = destroyed;
    }
#endif
  }
  REQUIRE(delta.emit(evaluated, number(7 + slot)));
  delta.narrow(selected_alternative);
  delta.complete();
}
bool same_statistics(const ckit::statistics& a, const ckit::statistics& b) noexcept {
  return a.source_revision == b.source_revision && a.rule_calls == b.rule_calls &&
    a.committed == b.committed && a.blocked == b.blocked && a.stale_rejected == b.stale_rejected &&
    a.duplicate_rejected == b.duplicate_rejected && a.queue_deduplicated == b.queue_deduplicated &&
    a.invalidated_regions == b.invalidated_regions && a.reused_regions == b.reused_regions &&
    a.lexed_bytes == b.lexed_bytes && a.live_facts == b.live_facts && a.live_bytes == b.live_bytes &&
    a.peak_bytes == b.peak_bytes && a.reserved_bytes == b.reserved_bytes && a.owner_bytes == b.owner_bytes;
}
void worker_stack_case(size_t bytes, size_t workers, ckit::statistics& normalized,
                       bool first) noexcept {
  stack_fixture fixture{.coordinator = pthread_self()};
  ckit::graph graph{stack_options(bytes)};
  REQUIRE(graph.valid());
  REQUIRE(graph.add_rule({7001, stack_rule, &fixture}) == ckit::result::ok);
  REQUIRE(graph.set_source(ckit::literal("one;two;three;four;")) == ckit::result::ok);
  REQUIRE(graph.region_count() == 4);
  const auto report = graph.run(workers);
  REQUIRE(report.status == ckit::result::ok && report.calls == 4 && report.rounds == 1 &&
          !report.blocked && !report.errors && !report.topology_changed);
  REQUIRE(fixture.calls == 4 && fixture.joined_callbacks == (workers == 4 ? 3u : 0u));
  uint64_t versions[4]{};
  for (size_t i = 0; i < 4; ++i) {
    const auto owner = graph.region(i).handle;
    const auto fact = graph.fact(owner, evaluated);
    REQUIRE(fact.present && fact.value == number(7 + owner.slot));
    REQUIRE(graph.inspect(owner).state == ckit::availability::complete &&
            graph.inspect(owner).candidates == selected_alternative);
    versions[i] = fact.version;
    const auto& observed = fixture.observations[owner.slot];
    if (observed.joined_worker) {
#if defined(__linux__)
      REQUIRE(!observed.query_error && observed.bytes != 0);
      // A native stack cache may supply MORE capacity than requested. Neither
      // quantity claims total mapping/guard/TLS/RSS or coordinator ownership.
      if (bytes) REQUIRE(observed.bytes >= bytes);
#endif
    } else {
      REQUIRE(!observed.bytes); // The coordinator keeps its caller-owned stack.
    }
  }
  const auto counters = graph.counters();
  REQUIRE(counters.rule_calls == 4 && counters.committed == 4 && counters.live_facts == 4);
  if (first) normalized = counters;
  else REQUIRE(same_statistics(counters, normalized));
  const auto noop = graph.run(workers);
  REQUIRE(noop.status == ckit::result::ok && !noop.calls && !noop.rounds && fixture.calls == 4 &&
          same_statistics(graph.counters(), counters));
  for (size_t i = 0; i < 4; ++i)
    REQUIRE(graph.fact(graph.region(i).handle, evaluated).version == versions[i]);
}
void invalid_worker_stack_before_work() noexcept {
  stack_fixture fixture{.coordinator = pthread_self()};
  ckit::graph graph{stack_options(1)};
  REQUIRE(graph.valid());
  uint32_t rule{};
  REQUIRE(graph.add_rule({7002, stack_rule, &fixture}, &rule) == ckit::result::ok);
  REQUIRE(graph.set_source(ckit::literal("one;two;three;four;")) == ckit::result::ok);
  ckit::delta prepared[4];
  ckit::region_handle owners[4]{};
  for (size_t i = 0; i < 4; ++i) {
    owners[i] = graph.region(i).handle;
    REQUIRE(graph.prepare(rule, owners[i], prepared[i]) == ckit::result::ok);
    REQUIRE(graph.enqueue(rule, owners[i]) == ckit::result::ok);
  }
  const auto before = graph.counters();
  REQUIRE(fixture.calls == 4 && !fixture.joined_callbacks && !before.live_facts);
  const size_t workers[]{1, 4};
  for (auto count : workers) {
    const auto rejected = graph.run(count);
    REQUIRE(rejected.status == ckit::result::invalid_argument && !rejected.calls && !rejected.rounds &&
            !rejected.topology_changed && fixture.calls == 4 && same_statistics(before, graph.counters()));
    for (auto owner : owners) REQUIRE(!graph.fact(owner, evaluated).present);
  }
  // A premature run dequeue would make these fresh queues, not duplicates.
  for (auto owner : owners) REQUIRE(graph.enqueue(rule, owner) == ckit::result::ok);
  REQUIRE(graph.counters().queue_deduplicated == before.queue_deduplicated + 4);
  // A premature ticket issue would stale these already-prepared transactions.
  for (size_t i = 0; i < 4; ++i) {
    REQUIRE(graph.commit(prepared[i]) == ckit::result::ok);
    require_value(graph, owners[i], 7 + owners[i].slot);
  }
  REQUIRE(fixture.calls == 4 && graph.valid());
  ckit::graph empty{stack_options(1)};
  REQUIRE(empty.valid());
  const auto empty_before = empty.counters();
  REQUIRE(empty.run(4).status == ckit::result::invalid_argument &&
          same_statistics(empty_before, empty.counters()));
}
void test_explicit_native_worker_stack_planning() noexcept {
  REQUIRE(ckit::options{}.worker_stack_bytes == 0);
  ckit::statistics normalized{};
  worker_stack_case(1024 * 1024, 4, normalized, true);
  worker_stack_case(1024 * 1024, 1, normalized, false);
  worker_stack_case(0, 4, normalized, false);
  worker_stack_case(0, 1, normalized, false);
  invalid_worker_stack_before_work();
  for (size_t workers = 1; workers <= 4; workers += 3) {
    stack_fixture fixture{.coordinator = pthread_self()};
    auto options = stack_options(1024 * 1024);
    options.budget.work_steps = 3;
    ckit::graph limited{options};
    REQUIRE(limited.add_rule({7003, stack_rule, &fixture}) == ckit::result::ok);
    REQUIRE(limited.set_source(ckit::literal("one;two;three;four;")) == ckit::result::ok);
    const auto before = limited.counters();
    const auto report = limited.run(workers);
    REQUIRE(report.status == ckit::result::work_limit && !report.calls && !report.rounds &&
            !fixture.calls && same_statistics(before, limited.counters()));
    ckit::graph empty{stack_options(1024 * 1024)};
    const auto noop = empty.run(workers);
    REQUIRE(noop.status == ckit::result::ok && !noop.calls && !noop.rounds);
  }
  puts("kernel: planned actual joined-worker stack, default/P1/P4 equivalence, preflight tickets/queues and arena counts");
}

}  // namespace

int main() {
  test_explicit_native_worker_stack_planning();
  test_independent_progress_wakeup_and_noop();
  test_pending_and_completed_negative_are_distinct();
  test_prepare_versions_duplicate_and_deduplication();
  test_local_edit_and_mapped_sibling_reuse();
  test_append_need_input_and_lexical_spans();
  test_unfinished_comment_is_live_incomplete_input();
  test_mismatched_delimiters_are_errors_not_incomplete();
  test_nested_grammarlet_graph_and_candidate_refinement();
  test_structural_delimiter_repair();
  test_explicit_invalidation_preserves_handle_not_facts();
  test_missing_fact_aba_rejects_stale_preparation();
  test_dependency_capture_limit_does_not_partially_publish();
  test_retiring_owner_invalidates_even_its_absent_reads();
  test_limits_and_rejected_mutations();
  test_serial_parallel_normalized_equivalence();
  test_source_produced_closure_nested_choices_and_edit_rejection();
  test_source_relay_transitive_retirement_and_recovery();
  test_source_scope_shadow_exit_and_stale_choices();
  test_compact_diagnostic_origins();
  test_effective_token_artifacts_and_generated_grammarlets();
  test_source_anchored_visibility_before_child_carving();
  puts("PASS: ckit live core");
  return 0;
}
