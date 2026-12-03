#include <ckit/core.hpp>
#include <ckit/effective_reader.hpp>
#include <ckit/inspection.hpp>
#include "framing.hpp"
#include "effective_input_detail.hpp"

#include <ogi/atomic.hpp>
#include <ogi/byte_build.hpp>
#include <ogi/fnv1a.hpp>
#include <ogi/interval.hpp>
#include <ogi/memory.hpp>
#include <ogi/new.hpp>
#include <ogi/pthread/thread.hpp>
#include <ogi/ranges.hpp>
#include <ogi/string_view.hpp>

namespace ckit {
namespace { uint64_t next_graph_incarnation{}; }

text_view literal(char const* p) noexcept { return {p, ogi::string_view{p}.size()}; }
bool equal(text_view a, text_view b) noexcept {
  return a.size == b.size &&
         (!a.size || (a.data && b.data &&
          ogi::string_view{a.data, a.size} == ogi::string_view{b.data, b.size}));
}
uint64_t key(text_view s) noexcept {
  // Preserve ckit's historical seed; only the byte-fold primitive is shared.
  return ogi::fnv1a_fold(uint64_t{1469598103934665603ull}, s.data, s.size);
}
bool operator==(fact_value const& a, fact_value const& b) noexcept {
  constexpr auto count = sizeof(a.words) / sizeof(*a.words);
  return ogi::equal(ogi::span<const uint64_t>{a.words, count},
                    ogi::span<const uint64_t>{b.words, count});
}
char const* result_name(result r) noexcept {
  switch (r) {
    case result::ok: return "ok";
    case result::invalid_argument: return "invalid_argument";
    case result::exhausted: return "exhausted";
    case result::invalid_handle: return "invalid_handle";
    case result::stale: return "stale";
    case result::duplicate: return "duplicate";
    case result::work_limit: return "work_limit";
  }
  return "unknown";
}
const char* inspection_status_name(inspection_status status) noexcept {
  switch(status) {
    case inspection_status::complete:return "complete";
    case inspection_status::invalid_graph:return "invalid_graph";
    case inspection_status::busy:return "busy";
    case inspection_status::record_limit:return "record_limit";
    case inspection_status::sink_stopped:return "sink_stopped";
  }
  return "unknown";
}

void delta::narrow(uint64_t mask) noexcept {
  if (nested_subject_) { invalid_ = true; return; }
  candidates_ &= mask;
}
bool delta::narrow_grammarlet(uint32_t index, uint64_t mask) noexcept {
  if (nested_subject_) { invalid_ = true; return false; }
  if (index == 0) { narrow(mask); return true; }
  for (size_t i = 0; i < nested_count_; ++i)
    if (nested_[i].index == index && !nested_[i].effective_version) {
      nested_[i].candidates &= mask; return true;
    }
  if (nested_count_ == max_outputs) { overflow_ = true; return false; }
  nested_[nested_count_++] = {index, mask};
  return true;
}
bool delta::emit(uint64_t k, fact_value const& v, fact_domain domain) noexcept {
  for (size_t i = 0; i < output_count_; ++i) {
    if (outputs_[i].key == k) {
      outputs_[i] = {k, domain, v};
      return true;
    }
  }
  if (output_count_ == max_outputs) { overflow_ = true; return false; }
  outputs_[output_count_++] = {k, domain, v};
  return true;
}
void delta::project(effective_token const* tokens, size_t count, text_view generated) noexcept {
  if (nested_subject_) { invalid_ = true; return; }
  project_ = true;
  projection_tokens_ = tokens;
  projection_count_ = count;
  projection_bytes_ = generated;
}
void delta::publish_effective_units(effective_units_input const& input) noexcept {
  if (nested_subject_) { invalid_ = true; return; }
  units_ = input;
  publish_units_ = true;
}
void delta::carve_source(bool selected) noexcept {
  if (nested_subject_) { invalid_ = true; return; }
  carve_ = true;
  selected_ = selected;
}
bool delta::narrow_effective_grammarlet(effective_grammarlet_handle h,
                                       uint64_t mask) noexcept {
  if (nested_subject_) { invalid_ = true; return false; }
  if (!h || h.projection.owner != subject_) { invalid_ = true; return false; }
  if (!effective_read_) {
    effective_read_ = true;
    effective_read_version_ = h.projection.version;
  }
  for (size_t i = 0; i < nested_count_; ++i)
    if (nested_[i].index == h.index && nested_[i].effective_version == h.projection.version) {
      nested_[i].candidates &= mask; return true;
    }
  if (nested_count_ == max_outputs) { overflow_ = true; return false; }
  nested_[nested_count_++] = {h.index, mask, h.projection.version};
  return true;
}
void delta::block() noexcept { state_ = availability::blocked; }
void delta::complete() noexcept { state_ = availability::complete; }
void delta::fail(char const* message, span where, span origin) noexcept {
  state_ = availability::error;
  diagnostic_.source = where;
  diagnostic_.origin = origin;
  if (!message) return;
  size_t n = ogi::string_view{message}.size();
  if (n >= sizeof(diagnostic_.message)) n = sizeof(diagnostic_.message) - 1;
  ogi::span<char>{diagnostic_.message, sizeof(diagnostic_.message)}.copy_from(
      ogi::span<const char>{message, n});
  diagnostic_.message[n] = '\0';
}

struct graph::impl {
  static constexpr size_t no_work = size_t(-1);
  struct region_record {
    region_handle handle{};
    span source{};
    region_kind kind{};
    size_t first_token{};
    size_t token_count{};
    size_t first_grammarlet{};
    size_t grammarlet_count{};
    uint64_t content_version{};
    bool active{};
    bool incomplete{};
    bool matched{};
    bool structural_error{};
    span structural_source{};
    bool effective_input{};
    bool input_pending{};
    bool support_pending{}, next_pending{};
    uint64_t pending_version{};
    uint64_t unit_identity{};
    size_t input_ordinal{}, byte_extent{};
    fact_reference input_support{};
  };
  struct coarse_record {
    span source{};
    region_kind kind{};
    size_t first_token{};
    size_t token_count{};
    bool incomplete{};
    uint32_t matched_slot{__UINT32_MAX__};
    bool structural_error{};
    span structural_source{};
  };
  struct fact_record {
    region_handle owner{};
    uint64_t key{};
    uint64_t version{};
    fact_domain domain{};
    bool nested_owner{};
    fact_value value{};
    size_t producer{no_work};
    bool occupied{};
    bool present{};
  };
  struct grammarlet_record {
    span source{};
    size_t first_token{};
    size_t token_count{};
    uint32_t parent{__UINT32_MAX__};
    grammarlet_kind kind{};
    bool closed{};
  };
  // Committed edges need only identity for later invalidation. The delta keeps
  // the captured version and owner-alive state through successful preflight.
  struct dependency_edge {
    region_handle owner{};
    uint64_t key{};
    bool nested_owner{};
    bool pending_input{};
  };
  struct work_record {
    uint64_t issued{};
    uint64_t committed{};
    uint64_t candidates{__UINT64_MAX__};
    size_t read_count{};
    dependency_edge reads[delta::max_reads]{};
    availability state{availability::pending};
    diagnostic diag{};
    bool queued{};
    bool dirty{};
    bool effective_read{};
    uint64_t effective_version{};
    bool input_pending{}, next_pending{};
    uint64_t pending_version{};
  };
  struct nested_record {
    nested_work_handle handle{};
    nested_binding binding{};
    nested_rule rule{};
    work_record work{};
    uint64_t owner_content{}, epoch{}, calls{};
    bool active{};
    nested_subject_kind subject_kind{nested_subject_kind::effective};
    raw_nested_binding raw{};
  };
  struct nested_publication {
    nested_work_handle handle{};
    uint64_t epoch{};
  };
  struct projection_record {
    uint64_t version{};
    size_t producer{no_work};
    uint32_t token_count{}, grammarlet_count{}, byte_count{};
    bool present{};
  };
  struct projected_grammarlet {
    uint32_t first_token{}, token_count{}, parent{__UINT32_MAX__};
    grammarlet_kind kind{};
  };
  struct visibility_record {
    uint64_t version{};
    size_t producer{no_work};
    bool present{}, selected{};
  };
  struct spelling_record {
    uint64_t identity{}, revision{};
    fact_reference support{};
    size_t offset{}, bytes{};
  };
  struct input_token_origin {
    uint32_t source_slot{__UINT32_MAX__};
    span spelling{};
    uint64_t origin{};
  };
  struct input_stream {
    region_handle owner{};
    size_t producer{no_work};
    uint64_t version{};
    bool present{}, current{}, complete{};
  };

  options config;
  ogi::mapped_region<32> backing;
  ogi::bump_allocator<32> arena;
  char* bytes{};
  char* next_bytes{};
  token* tokens{};
  token* next_tokens{};
  region_record* regions{};
  coarse_record* coarse{};
  uint32_t* order{};
  fact_record* facts{};
  rule* rules{};
  work_record* work{};
  size_t* ready{};
  delta* deltas{};
  nested_record* nested_work{};
  delta* extra_deltas{};
  nested_publication* nested_publications{};
  grammarlet_record* grammarlets{};
  uint64_t* nested_masks{};
  uint64_t* next_nested_masks{};
  uint32_t* nesting_stack{};
  projection_record* projections{};
  effective_token* effective_tokens{};
  char* effective_bytes{};
  projected_grammarlet* effective_nodes{};
  uint64_t* effective_masks{};
  spelling_record* spelling_sources{};
  char* spelling_bytes{};
  input_token_origin* input_origins{};
  uint32_t* source_slots{};
  uint32_t* unit_slots{};
  size_t spelling_count{}, spelling_used{};
  input_stream* streams{};
  bool pending_tracking{};
  // Optional framing/ownership metadata, absent on the legacy path. Neither
  // ordinary owner/work records nor every delta reserve a token payload.
  span* frames{};
  span* directive_lines{};
  span* next_directive_lines{};
  region_handle* parents{};
  region_handle* coarse_parents{};
  visibility_record* visibility{};
  size_t effective_stride{};
  size_t effective_byte_stride{};
  size_t effective_node_stride{};
  size_t grammarlet_capacity{};
  size_t source_size{};
  size_t token_size{};
  size_t directive_line_count{};
  size_t region_size{};
  size_t rule_size{};
  size_t work_capacity{};
  size_t ready_capacity{};
  size_t prepared_capacity{};
  uint64_t version_clock{};
  uint64_t topology_clock{};
  uint64_t incarnation{}, frontier_clock{1};
  size_t resumed_calls{};
  statistics stats{};
  bool okay{};
  bool processing_dirty{};
  bool running{}, callbacks_running{};
  bool prepared_source{}, source_unfinished{};

  explicit impl(options const& o) noexcept
      : config{o}, backing{o.budget.memory_bytes}, arena{backing.as_span()} {
    auto const& b = config.budget;
    if (b.source_bytes == 0 || b.regions == 0 || b.regions > __UINT32_MAX__ ||
        b.tokens == 0 || b.facts == 0 || b.rules == 0 || b.rules > __UINT32_MAX__ ||
        b.rules > __SIZE_MAX__ / b.regions || b.source_bytes > __UINT32_MAX__ ||
        b.tokens > __UINT32_MAX__ || b.facts > __UINT32_MAX__ || b.memory_bytes > __UINT32_MAX__ ||
        b.nested_work_items > __UINT32_MAX__ ||
        b.effective_source_slots > __UINT32_MAX__ || b.effective_source_bytes > __UINT32_MAX__ ||
        bool(b.effective_source_slots) != bool(b.effective_source_bytes) ||
        (b.effective_source_slots && !b.effective_tokens_per_region))
      return;
    work_capacity = b.regions * b.rules;
    if (work_capacity > __UINT32_MAX__) return;
    if (b.nested_work_items > __UINT32_MAX__ - work_capacity) return;
    ready_capacity = work_capacity + b.nested_work_items;
    const size_t maximum_batch = b.regions + b.nested_work_items;
    prepared_capacity = maximum_batch > work_capacity ? maximum_batch : work_capacity;
    incarnation = ogi::atomic_fetch_add(&next_graph_incarnation, uint64_t{1},
                                       ogi::memory_order::relaxed) + 1;
    if (!incarnation) return;
    if (b.tokens > __UINT32_MAX__ - b.regions) return;
    grammarlet_capacity = b.tokens + b.regions;
    if (grammarlet_capacity > __UINT32_MAX__ / b.rules) return;
    effective_stride = b.effective_tokens_per_region;
    effective_byte_stride = b.effective_spelling_bytes_per_region;
    if (effective_byte_stride && (!effective_stride ||
        effective_byte_stride > __UINT32_MAX__ / b.regions)) return;
    if (effective_stride) {
      if (effective_stride >= __UINT32_MAX__ ||
          effective_stride > __UINT32_MAX__ / b.regions) return;
      effective_node_stride = effective_stride + 1;
      if (effective_node_stride > __UINT32_MAX__ / b.regions ||
          effective_node_stride * b.regions > __UINT32_MAX__ / b.rules) return;
    }
    bytes = arena.alloc_array<char>(uint32_t(b.source_bytes));
    next_bytes = arena.alloc_array<char>(uint32_t(b.source_bytes));
    tokens = arena.alloc_array_zero<token>(uint32_t(b.tokens));
    next_tokens = arena.alloc_array_zero<token>(uint32_t(b.tokens));
    regions = arena.alloc_array_zero<region_record>(uint32_t(b.regions));
    coarse = arena.alloc_array_zero<coarse_record>(uint32_t(b.regions));
    order = arena.alloc_array_zero<uint32_t>(uint32_t(b.regions));
    facts = arena.alloc_array_zero<fact_record>(uint32_t(b.facts));
    rules = arena.alloc_array_zero<rule>(uint32_t(b.rules));
    work = arena.alloc_array_zero<work_record>(uint32_t(work_capacity));
    ready = arena.alloc_array_zero<size_t>(uint32_t(prepared_capacity));
    deltas = arena.alloc_array_zero<delta>(uint32_t(work_capacity));
    if (b.nested_work_items) {
      nested_work = arena.alloc_array_zero<nested_record>(uint32_t(b.nested_work_items));
      nested_publications = arena.alloc_array_zero<nested_publication>(uint32_t(prepared_capacity));
      if (prepared_capacity > work_capacity)
        extra_deltas = arena.alloc_array_zero<delta>(uint32_t(prepared_capacity - work_capacity));
    }
    grammarlets = arena.alloc_array_zero<grammarlet_record>(uint32_t(grammarlet_capacity));
    nested_masks = arena.alloc_array_zero<uint64_t>(uint32_t(grammarlet_capacity * b.rules));
    next_nested_masks = arena.alloc_array_zero<uint64_t>(uint32_t(grammarlet_capacity * b.rules));
    if (b.tokens == __UINT32_MAX__) return;
    const auto nesting_capacity = b.tokens > effective_stride ? b.tokens : effective_stride;
    nesting_stack = arena.alloc_array_zero<uint32_t>(uint32_t(nesting_capacity + 1));
    if (effective_stride) {
      projections = arena.alloc_array_zero<projection_record>(uint32_t(b.regions));
      effective_tokens = arena.alloc_array_zero<effective_token>(uint32_t(effective_stride * b.regions));
      effective_nodes = arena.alloc_array_zero<projected_grammarlet>(uint32_t(effective_node_stride * b.regions));
      effective_masks = arena.alloc_array_zero<uint64_t>(uint32_t(effective_node_stride * b.regions * b.rules));
      if (effective_byte_stride)
        effective_bytes = arena.alloc_array<char>(uint32_t(effective_byte_stride * b.regions));
    }
    if (b.effective_source_slots) {
      spelling_sources = arena.alloc_array_zero<spelling_record>(uint32_t(b.effective_source_slots));
      spelling_bytes = arena.alloc_array<char>(uint32_t(b.effective_source_bytes));
      input_origins = arena.alloc_array_zero<input_token_origin>(uint32_t(effective_stride * b.regions));
      source_slots = arena.alloc_array<uint32_t>(uint32_t(b.effective_source_slots));
      unit_slots = arena.alloc_array<uint32_t>(uint32_t(b.regions));
      streams = arena.alloc_array_zero<input_stream>(uint32_t(b.regions));
    }
    if (config.frame_source)
      frames = arena.alloc_array_zero<span>(uint32_t(b.regions));
    if (config.frame_source || b.effective_source_slots) {
      parents = arena.alloc_array<region_handle>(uint32_t(b.regions));
      coarse_parents = arena.alloc_array<region_handle>(uint32_t(b.regions));
      visibility = arena.alloc_array<visibility_record>(uint32_t(b.regions));
      if (parents && coarse_parents && visibility)
        for (size_t i = 0; i < b.regions; ++i) {
          parents[i] = {}; coarse_parents[i] = {}; visibility[i] = {};
        }
    }
    if (config.prepared_input) {
      directive_lines = arena.alloc_array<span>(uint32_t(b.tokens));
      next_directive_lines = arena.alloc_array<span>(uint32_t(b.tokens));
    }
    okay = bytes && next_bytes && tokens && next_tokens && regions && coarse &&
           order && facts && rules && work && ready && deltas && grammarlets &&
           nested_masks && next_nested_masks && nesting_stack &&
           (!b.nested_work_items || (nested_work && nested_publications &&
             (prepared_capacity == work_capacity || extra_deltas))) &&
           (!effective_stride || (projections && effective_tokens && effective_nodes && effective_masks)) &&
           (!effective_byte_stride || effective_bytes) &&
           (!config.frame_source || (frames && parents && coarse_parents && visibility)) &&
           (!b.effective_source_slots || (spelling_sources && spelling_bytes && input_origins &&
                                         source_slots && unit_slots && streams && parents && coarse_parents && visibility)) &&
           (!config.prepared_input || (directive_lines && next_directive_lines));
    stats.reserved_bytes = b.memory_bytes;
    stats.live_bytes = arena.used();
    stats.peak_bytes = stats.live_bytes;
  }

  bool contains(region_handle h) const noexcept {
    return h && h.slot < config.budget.regions && regions[h.slot].active &&
           regions[h.slot].handle == h;
  }
  static region_handle nested_owner(nested_record const& n) noexcept {
    return n.subject_kind == nested_subject_kind::raw ? n.raw.owner : n.binding.target.projection.owner;
  }
  static uint32_t nested_selector(nested_record const& n) noexcept {
    return n.subject_kind == nested_subject_kind::raw ? n.raw.selector : n.binding.selector;
  }
  static bool nested_before(nested_record const& a, nested_record const& b) noexcept {
    if (a.subject_kind != b.subject_kind) return unsigned(a.subject_kind) < unsigned(b.subject_kind);
    if (a.subject_kind == nested_subject_kind::effective && a.binding.target.index != b.binding.target.index)
      return a.binding.target.index < b.binding.target.index;
    if (nested_selector(a) != nested_selector(b)) return nested_selector(a) < nested_selector(b);
    if (a.subject_kind == nested_subject_kind::raw && a.raw.input_key != b.raw.input_key)
      return a.raw.input_key < b.raw.input_key;
    return a.rule.key < b.rule.key;
  }
  bool contains(nested_work_handle h) const noexcept {
    if (!h || h.slot >= config.budget.nested_work_items) return false;
    auto const& n = nested_work[h.slot];
    const auto target = n.binding.target;
    const auto owner = nested_owner(n);
    if (!n.active || n.handle != h || !contains(owner) ||
        regions[owner.slot].content_version != n.owner_content) return false;
    if (n.subject_kind == nested_subject_kind::raw) return true;
    return effective_stride && projections[owner.slot].present &&
      projections[target.projection.owner.slot].version == target.projection.version &&
      target.index < projections[target.projection.owner.slot].grammarlet_count;
  }
  work_record& task(size_t i) noexcept {
    return i < work_capacity ? work[i] : nested_work[i - work_capacity].work;
  }
  work_record const& task(size_t i) const noexcept {
    return const_cast<impl*>(this)->task(i);
  }
  delta& prepared(size_t i) noexcept {
    return i < work_capacity ? deltas[i] : extra_deltas[i - work_capacity];
  }
  uint32_t task_owner(size_t i) const noexcept {
    return i < work_capacity ? uint32_t(i / config.budget.rules) :
      nested_owner(nested_work[i - work_capacity]).slot;
  }
  static region_handle address(nested_work_handle h) noexcept {
    return {h.slot, h.generation};
  }
  size_t wi(uint32_t slot, uint32_t r) const noexcept {
    return size_t(slot) * config.budget.rules + r;
  }
  bool applies(uint32_t slot, uint32_t r) const noexcept {
    return regions[slot].active && (!regions[slot].incomplete ||
           (regions[slot].kind == region_kind::source_chunk && rules[r].open_source_chunk)) &&
           !regions[slot].structural_error &&
           (rules[r].kinds & kind_mask(regions[slot].kind)) != 0;
  }
  fact_record* find(region_handle h, uint64_t k, bool nested = false) noexcept {
    for (size_t i = 0; i < config.budget.facts; ++i)
      if (facts[i].occupied && facts[i].owner == h && facts[i].key == k &&
          facts[i].nested_owner == nested)
        return facts + i;
    return nullptr;
  }
  fact_record const* find(region_handle h, uint64_t k, bool nested = false) const noexcept {
    return const_cast<impl*>(this)->find(h, k, nested);
  }
  bool pending_region(uint32_t slot) const noexcept {
    for (size_t depth = 0; depth < config.budget.regions; ++depth) {
      if (regions[slot].input_pending || regions[slot].support_pending) return true;
      if (!parents || !parents[slot]) return false;
      const auto parent = parents[slot];
      if (!contains(parent)) return true;
      slot = parent.slot;
    }
    return true;
  }
  bool descendant(uint32_t slot, region_handle ancestor) const noexcept {
    if (!parents) return false;
    for (size_t depth = 0; depth < config.budget.regions; ++depth) {
      const auto parent = parents[slot];
      if (!parent) return false;
      if (parent == ancestor) return true;
      if (parent.slot >= config.budget.regions || regions[parent.slot].handle != parent) return false;
      slot = parent.slot;
    }
    return false;
  }
  void withdraw_stream(uint32_t slot) noexcept {
    if (!streams || !streams[slot].present) return;
    auto& stream = streams[slot];
    if (stream.current || stream.complete) stream.version = ++version_clock;
    stream.current = stream.complete = false;
  }
  // Every depth is quarantined before parent mutation can withdraw support.
  // Exact direct-child reconciliation resumes only that level, never its
  // independently published descendants or an earlier prepared ticket.
  void suspend_descendants(region_handle parent) noexcept {
    pending_tracking = true;
    withdraw_stream(parent.slot);
    for (size_t i = 0; i < config.budget.regions; ++i) {
      auto& child = regions[i];
      if (!child.active || !child.effective_input || !descendant(uint32_t(i), parent)) continue;
      if (!child.input_pending) {
        child.input_pending = true;
        child.pending_version = ++version_clock;
      }
      withdraw_stream(uint32_t(i));
    }
  }
  bool pending_owner(region_handle h, bool nested = false) const noexcept {
    if (nested) {
      if (!contains(nested_work_handle{h.slot,h.generation})) return false;
      h = nested_owner(nested_work[h.slot]);
    }
    return h && contains(h) && pending_region(h.slot);
  }
  bool pending_fact(region_handle h, uint64_t k, bool nested = false) const noexcept {
    if (pending_owner(h, nested)) return true;
    if (nested && contains(nested_work_handle{h.slot,h.generation}) &&
        nested_work[h.slot].work.input_pending) return true;
    auto const* f = find(h, k, nested);
    return f && f->present && f->producer < ready_capacity && task(f->producer).input_pending;
  }
  // Pending input is a reversible authority gate over the existing read graph,
  // not invalidation. Keep private facts, versions and caches intact. New reads
  // of a pending absence are progress reads and wake when that gate clears.
  void reconcile_pending() noexcept {
    if (!pending_tracking) return;
    auto live_work = [&](size_t i) noexcept {
      return i < work_capacity ? regions[task_owner(i)].active &&
        i % config.budget.rules < rule_size : contains(nested_work[i - work_capacity].handle);
    };
    for (size_t i = 0; i < config.budget.regions; ++i)
      regions[i].next_pending = regions[i].active && regions[i].input_pending;
    for (size_t i = 0; i < ready_capacity; ++i) task(i).next_pending = false;
    auto pending_read = [&](region_handle h, uint64_t k, bool nested) noexcept {
      auto source = h;
      if (nested) {
        const nested_work_handle handle{h.slot,h.generation};
        if (!contains(handle)) return false;
        source = nested_owner(nested_work[h.slot]);
        if (nested_work[h.slot].work.next_pending) return true;
      }
      if (source && contains(source) && regions[source.slot].next_pending) return true;
      auto const* f = find(h,k,nested);
      return f && f->present && f->producer < ready_capacity && task(f->producer).next_pending;
    };
    auto pending_support = [&](fact_reference const& ref) noexcept {
      return ref.version && pending_read(ref.nested ? address(ref.nested) : ref.owner,
                                        ref.key, bool(ref.nested));
    };
    bool changed = true;
    while (changed) {
      changed = false;
      for (size_t i = 0; i < config.budget.regions; ++i) {
        auto& r = regions[i];
        if (!r.active || !r.effective_input || r.next_pending) continue;
        const auto parent = parents[i];
        bool pending = parent && (!contains(parent) || regions[parent.slot].next_pending);
        pending |= pending_support(r.input_support);
        for (size_t j = 0; !pending && j < projections[i].token_count; ++j) {
          const auto source = input_origins[effective_token_base(uint32_t(i)) + j].source_slot;
          pending = source < spelling_count && pending_support(spelling_sources[source].support);
        }
        if (pending) { r.next_pending = true; changed = true; }
      }
      for (size_t i = 0; i < ready_capacity; ++i) {
        auto& w = task(i);
        if (w.next_pending || !live_work(i)) continue;
        const auto slot = task_owner(i);
        bool pending = regions[slot].next_pending;
        if (!pending && effective_stride && projections[slot].present &&
            (w.effective_read || (i >= work_capacity &&
             nested_work[i - work_capacity].subject_kind == nested_subject_kind::effective))) {
          const auto producer = projections[slot].producer;
          pending = producer < ready_capacity && task(producer).next_pending;
        }
        for (size_t j = 0; !pending && j < w.read_count; ++j) {
          auto const& read = w.reads[j];
          if (!read.pending_input) pending = pending_read(read.owner,read.key,read.nested_owner);
        }
        if (pending) { w.next_pending = true; changed = true; }
      }
    }
    bool tracking{};
    for (size_t i = 0; i < config.budget.regions; ++i) {
      auto& r = regions[i];
      const bool was_pending = r.input_pending || r.support_pending;
      r.support_pending = r.next_pending && !r.input_pending;
      tracking |= r.next_pending;
      if (!was_pending && r.next_pending) r.pending_version = ++version_clock;
    }
    for (size_t i = 0; i < ready_capacity; ++i) {
      auto& w = task(i);
      if (w.input_pending != w.next_pending) {
        if (w.next_pending) w.pending_version = ++version_clock;
        // A pre-suspension delta cannot become valid again after exact resume.
        ++w.issued; ++frontier_clock;
      }
      w.input_pending = w.next_pending;
      tracking |= w.input_pending;
    }
    for (size_t i = 0; i < ready_capacity; ++i) {
      auto& w = task(i);
      if (!live_work(i)) continue;
      for (size_t j = 0; j < w.read_count; ++j) {
        auto const& read = w.reads[j];
        tracking |= read.pending_input;
        if (read.pending_input && !pending_fact(read.owner,read.key,read.nested_owner)) {
          w.dirty = true; break;
        }
      }
    }
    pending_tracking = tracking;
  }
  fact_view observe(region_handle h, uint64_t k, bool nested = false) const noexcept {
    if (nested && !contains(nested_work_handle{h.slot,h.generation})) return {};
    const auto source = nested && contains(nested_work_handle{h.slot,h.generation}) ?
      nested_owner(nested_work[h.slot]) : h;
    if (source && contains(source) && pending_region(source.slot))
      return {false, fact_domain::semantic, regions[source.slot].pending_version, {}};
    if (nested && contains(nested_work_handle{h.slot,h.generation}) &&
        nested_work[h.slot].work.input_pending)
      return {false, fact_domain::semantic, nested_work[h.slot].work.pending_version, {}};
    auto* f = find(h, k, nested);
    if (!f) return {};
    if (f->present && f->producer < ready_capacity && task(f->producer).input_pending)
      return {false, f->domain, task(f->producer).pending_version, {}};
    return {f->present, f->domain, f->version, f->value};
  }
  bool reference_current(fact_reference const& ref) const noexcept {
    if (!ref.version || (ref.owner && ref.nested)) return false;
    const auto owner = ref.nested ? address(ref.nested) : ref.owner;
    if (ref.nested ? !contains(ref.nested) : (ref.owner && !contains(ref.owner))) return false;
    const auto source = ref.nested ? nested_owner(nested_work[ref.nested.slot]) : ref.owner;
    if (source && contains(source) && pending_region(source.slot)) return false;
    const auto* f = find(owner, ref.key, bool(ref.nested));
    if (!f || !f->present || f->version != ref.version) return false;
    if (f->producer == no_work) return true;
    if (f->producer >= ready_capacity || task(f->producer).dirty || task(f->producer).input_pending) return false;
    if (f->producer >= work_capacity)
      return contains(nested_work[f->producer - work_capacity].handle);
    return contains(regions[task_owner(f->producer)].handle);
  }
  bool input_current(uint32_t slot, bool allow_pending = false) const noexcept {
    auto const& r = regions[slot];
    if (!r.effective_input) return true;
    if (pending_region(slot) && !allow_pending) return false;
    if (!reference_current(r.input_support)) return false;
    auto const base = effective_token_base(slot);
    for (size_t i = 0; i < projections[slot].token_count; ++i) {
      auto const source = input_origins[base + i].source_slot;
      if (source != __UINT32_MAX__ &&
          (source >= spelling_count || !reference_current(spelling_sources[source].support))) return false;
    }
    return true;
  }
  bool available(region_handle owner) const noexcept {
    return contains(owner) && input_current(owner.slot);
  }
  void queue(size_t i) noexcept {
    if (i >= ready_capacity) return;
    if (i < work_capacity) {
      uint32_t slot = uint32_t(i / config.budget.rules);
      uint32_t r = uint32_t(i % config.budget.rules);
      if (r >= rule_size || !applies(slot, r)) return;
    } else if (!contains(nested_work[i - work_capacity].handle)) return;
    auto& w = task(i);
    if (w.queued) ++stats.queue_deduplicated;
    else ++frontier_clock;
    w.queued = true;
  }
  size_t effective_token_base(uint32_t slot) const noexcept {
    return size_t(slot) * effective_stride;
  }
  size_t effective_node_base(uint32_t slot) const noexcept {
    return size_t(slot) * effective_node_stride;
  }
  void effective_changed(uint32_t slot) noexcept {
    for (uint32_t r = 0; r < rule_size; ++r)
      if (work[wi(slot, r)].effective_read) work[wi(slot, r)].dirty = true;
    for (size_t i = 0; i < config.budget.nested_work_items; ++i)
      if (nested_work[i].active && nested_owner(nested_work[i]) == regions[slot].handle &&
          nested_work[i].work.effective_read) nested_work[i].work.dirty = true;
    drain_dirty();
  }
  void retire_nested_slot(uint32_t slot) noexcept {
    auto& n = nested_work[slot];
    if (!n.active) return;
    const auto owner = address(n.handle);
    n.active = false;
    n.work.queued = n.work.dirty = false;
    n.work.read_count = 0;
    n.work.effective_read = false;
    n.work.diag = {};
    n.work.state = availability::pending;
    ++n.work.issued;
    n.epoch = ++version_clock;
    ++frontier_clock;
    --stats.nested_work_live;
    ++stats.nested_retirements;
    // A captured missing key must also observe generation retirement.
    for (size_t i = 0; i < ready_capacity; ++i)
      for (size_t j = 0; j < task(i).read_count; ++j)
        if (task(i).reads[j].nested_owner && task(i).reads[j].owner == owner)
          task(i).dirty = true;
    for (size_t i = 0; i < config.budget.facts; ++i) {
      auto& f = facts[i];
      if (!f.occupied || !f.nested_owner || f.owner != owner) continue;
      if (f.present) {
        f.present = false;
        f.version = ++version_clock;
        --stats.live_facts;
        changed(owner, f.key, true);
      }
      f = {};
    }
    drain_dirty();
  }
  void retire_nested_owner(region_handle h, bool effective_only = false) noexcept {
    for (size_t i = 0; i < config.budget.nested_work_items; ++i)
      if (nested_work[i].active && nested_owner(nested_work[i]) == h &&
          (!effective_only || nested_work[i].subject_kind == nested_subject_kind::effective))
        retire_nested_slot(uint32_t(i));
  }
  void retire_projection(uint32_t slot) noexcept {
    if (!effective_stride || !projections[slot].present) return;
    retire_nested_owner(regions[slot].handle, true);
    auto& p = projections[slot];
    p.present = false;
    p.version = ++version_clock;
    p.producer = no_work;
    p.token_count = p.grammarlet_count = p.byte_count = 0;
    effective_changed(slot);
  }
  // Spelling is a source dependency even when no ordinary fact was read. A
  // mapped disjoint owner survives; retiring/invalidating it cannot leave a
  // descriptor borrowing its old generation or old source interpretation.
  void invalidate_spelling_owner(region_handle owner) noexcept {
    if (!effective_stride) return;
    for (size_t slot = 0; slot < config.budget.regions; ++slot) {
      const auto& p = projections[slot];
      if (!p.present) continue;
      for (size_t i = 0; i < p.token_count; ++i)
        if (effective_tokens[effective_token_base(uint32_t(slot)) + i].spelling.owner == owner) {
          if (p.producer < work_capacity) work[p.producer].dirty = true;
          break;
        }
    }
  }
  static bool same_token(effective_token const& a, effective_token const& b) noexcept {
    return a.kind == b.kind && a.use.begin == b.use.begin && a.use.end == b.use.end &&
           a.spelling.owner == b.spelling.owner &&
           a.spelling.source.begin == b.spelling.source.begin &&
           a.spelling.source.end == b.spelling.source.end &&
           a.generated.begin == b.generated.begin && a.generated.end == b.generated.end;
  }
  bool same_projection(uint32_t slot, delta const& d, size_t producer) const noexcept {
    auto const& p = projections[slot];
    if (!p.present || p.producer != producer || p.token_count != d.projection_count_ ||
        p.byte_count != d.projection_bytes_.size) return false;
    if (p.byte_count && !equal({effective_bytes + size_t(slot) * effective_byte_stride,
                                p.byte_count}, d.projection_bytes_)) return false;
    for (size_t i = 0; i < p.token_count; ++i)
      if (!same_token(effective_tokens[effective_token_base(slot) + i], d.projection_tokens_[i])) return false;
    return true;
  }
  char effective_punctuation(effective_token const& t, text_view generated) const noexcept {
    if (t.kind != token_kind::punctuation) return 0;
    if (t.generated.end) return generated.data[t.generated.begin];
    return bytes[regions[t.spelling.owner.slot].source.begin + t.spelling.source.begin];
  }
  result preflight_projection(delta const& d, size_t producer) noexcept {
    if (!effective_stride || d.projection_count_ > effective_stride ||
        d.projection_bytes_.size > effective_byte_stride) return result::exhausted;
    if ((d.projection_count_ && !d.projection_tokens_) ||
        (d.projection_bytes_.size && !d.projection_bytes_.data) ||
        d.state_ != availability::complete) return result::invalid_argument;
    const auto& p = projections[d.subject_.slot];
    if (p.present && p.producer != producer) return result::invalid_argument;
    const auto subject = regions[d.subject_.slot].source;
    size_t depth{};
    for (size_t i = 0; i < d.projection_count_; ++i) {
      const auto& t = d.projection_tokens_[i];
      if (unsigned(t.kind) > unsigned(token_kind::newline) ||
          t.use.begin > t.use.end || t.use.end > subject.end - subject.begin ||
          !contains(t.spelling.owner)) return result::invalid_argument;
      if (regions[t.spelling.owner.slot].effective_input) return result::invalid_argument;
      if (regions[t.spelling.owner.slot].content_version > d.captured_clock_)
        return result::stale;
      const auto source = regions[t.spelling.owner.slot].source;
      if (t.spelling.source.begin >= t.spelling.source.end ||
          t.spelling.source.end > source.end - source.begin) return result::invalid_argument;
      if (t.generated.begin > t.generated.end || t.generated.end > d.projection_bytes_.size ||
          (t.generated.begin == t.generated.end && t.generated.begin != 0))
        return result::invalid_argument;
      const auto spelling_size = t.generated.end ? t.generated.end - t.generated.begin :
                                 t.spelling.source.end - t.spelling.source.begin;
      if (t.kind == token_kind::punctuation &&
          spelling_size != 1) return result::invalid_argument;
      const char c = effective_punctuation(t, d.projection_bytes_);
      if (c == '(' || c == '[' || c == '{') nesting_stack[depth++] = uint32_t(c);
      else if (c == ')' || c == ']' || c == '}') {
        if (!depth) return result::invalid_argument;
        const char open = char(nesting_stack[--depth]);
        if (!((open == '(' && c == ')') || (open == '[' && c == ']') ||
              (open == '{' && c == '}'))) return result::invalid_argument;
      }
    }
    return depth ? result::invalid_argument : result::ok;
  }
  void install_projection(delta const& d, size_t producer) noexcept {
    const auto slot = d.subject_.slot;
    if (same_projection(slot, d, producer)) return;
    retire_nested_owner(regions[slot].handle, true);
    auto& p = projections[slot];
    const auto token_base = effective_token_base(slot), node_base = effective_node_base(slot);
    text_view generated{};
    if (d.projection_bytes_.size) {
      char* target = effective_bytes + size_t(slot) * effective_byte_stride;
      ogi::span<char>{target, effective_byte_stride}.copy_from(
          ogi::span<const char>{d.projection_bytes_.data, d.projection_bytes_.size});
      generated = {target, d.projection_bytes_.size};
    }
    for (size_t i = 0; i < d.projection_count_; ++i)
      effective_tokens[token_base + i] = d.projection_tokens_[i];
    effective_nodes[node_base] = {0, uint32_t(d.projection_count_), __UINT32_MAX__, grammarlet_kind::region};
    size_t used = 1, depth = 1;
    nesting_stack[0] = 0;
    for (size_t i = 0; i < d.projection_count_; ++i) {
      const char c = effective_punctuation(effective_tokens[token_base + i], generated);
      if (c == '(' || c == '[' || c == '{') {
        const auto kind = c == '(' ? grammarlet_kind::parentheses :
                          c == '[' ? grammarlet_kind::brackets : grammarlet_kind::braces;
        effective_nodes[node_base + used] = {uint32_t(i), 0, nesting_stack[depth - 1], kind};
        nesting_stack[depth++] = uint32_t(used++);
      } else if (c == ')' || c == ']' || c == '}') {
        auto& g = effective_nodes[node_base + nesting_stack[--depth]];
        g.token_count = uint32_t(i) - g.first_token + 1;
      }
    }
    for (size_t g = 0; g < used; ++g)
      for (size_t r = 0; r < config.budget.rules; ++r)
        effective_masks[(node_base + g) * config.budget.rules + r] = config.initial_candidates;
    p.present = true;
    p.producer = producer;
    p.version = ++version_clock;
    p.token_count = uint32_t(d.projection_count_);
    p.grammarlet_count = uint32_t(used);
    p.byte_count = uint32_t(d.projection_bytes_.size);
    effective_changed(slot);
  }
  static bool overlaps(char const* data, size_t size, char const* base, size_t capacity) noexcept {
    if (!size || !capacity) return false;
    const auto a = reinterpret_cast<uintptr_t>(data), b = reinterpret_cast<uintptr_t>(base);
    return a >= b ? a - b < capacity : b - a < size;
  }
  bool same_unit(uint32_t slot, effective_unit_input const& input) const noexcept {
    auto const& region = regions[slot];
    auto const& projection = projections[slot];
    if (!region.active || !region.effective_input || region.unit_identity != input.identity ||
        region.input_support != input.support || region.kind != input.kind ||
        region.byte_extent != input.byte_extent || projection.token_count != input.token_count ||
        projection.grammarlet_count != input.grammarlet_count ||
        projection.byte_count != input.generated_bytes.size ||
        !input_current(slot, input.retain_owner)) return false;
    if (input.generated_bytes.size &&
        !equal({effective_bytes + size_t(slot) * effective_byte_stride, projection.byte_count},
               input.generated_bytes)) return false;
    const auto base = effective_token_base(slot), nodes = effective_node_base(slot);
    for (size_t i = 0; i < input.token_count; ++i) {
      auto const& a = effective_tokens[base + i];
      auto const& b = input.tokens[i];
      auto const& origin = input_origins[base + i];
      const auto source = b.source_index == __UINT32_MAX__ ? __UINT32_MAX__ : source_slots[b.source_index];
      if (a.kind != b.kind || a.use.begin != b.use.begin || a.use.end != b.use.end ||
          a.generated.begin != b.generated.begin || a.generated.end != b.generated.end ||
          origin.source_slot != source || origin.spelling.begin != b.spelling.begin ||
          origin.spelling.end != b.spelling.end || origin.origin != b.origin) return false;
    }
    for (size_t i = 0; i < input.grammarlet_count; ++i) {
      auto const& a = effective_nodes[nodes + i];
      auto const& b = input.grammarlets[i];
      if (a.first_token != b.first_token || a.token_count != b.token_count ||
          a.parent != b.parent || a.kind != b.kind) return false;
    }
    return true;
  }
  result preflight_units(delta const& d, size_t producer) noexcept {
    if (!spelling_sources || !spelling_bytes || !input_origins ||
        (!regions[d.subject_.slot].effective_input &&
         regions[d.subject_.slot].kind != region_kind::source_chunk) ||
        d.state_ != availability::complete ||
        d.project_ || d.carve_ || d.nested_count_) return result::invalid_argument;
    if (visibility[d.subject_.slot].present ||
        (!regions[d.subject_.slot].effective_input && projections[d.subject_.slot].present))
      return result::invalid_argument;
    auto const& stream = streams[d.subject_.slot];
    if (stream.present && (stream.owner != d.subject_ || stream.producer != producer))
      return result::invalid_argument;
    auto const& input = d.units_;
    const auto capacity = config.budget.tokens > effective_stride ? config.budget.tokens : effective_stride;
    const auto geometry = effective_input_detail::preflight(input, config.budget, nesting_stack, capacity + 1);
    if (geometry != result::ok) return geometry;
    size_t new_sources{}, new_bytes{};
    for (size_t i = 0; i < input.source_count; ++i) {
      auto const& source = input.sources[i];
      if (!reference_current(source.support)) return result::stale;
      const auto fact_owner = source.support.nested ? address(source.support.nested) : source.support.owner;
      auto const* fact = find(fact_owner, source.support.key, bool(source.support.nested));
      if (fact && fact->producer == producer) return result::invalid_argument;
      if (overlaps(source.bytes.data, source.bytes.size, spelling_bytes, config.budget.effective_source_bytes))
        return result::invalid_argument;
      uint32_t slot = __UINT32_MAX__;
      for (size_t j = 0; j < spelling_count; ++j)
        if (spelling_sources[j].identity == source.identity && spelling_sources[j].revision == source.revision) {
          slot = uint32_t(j); break;
        }
      if (slot != __UINT32_MAX__) {
        auto const& old = spelling_sources[slot];
        if (old.bytes != source.bytes.size ||
            (old.bytes && !equal({spelling_bytes + old.offset, old.bytes}, source.bytes)))
          return result::invalid_argument;
        if (old.support != source.support && reference_current(old.support)) return result::invalid_argument;
      } else {
        if (new_sources >= config.budget.effective_source_slots - spelling_count ||
            source.bytes.size > config.budget.effective_source_bytes - spelling_used - new_bytes)
          return result::exhausted;
        slot = uint32_t(spelling_count + new_sources++);
        new_bytes += source.bytes.size;
      }
      source_slots[i] = slot;
    }
    for (size_t i = 0; i < input.unit_count; ++i) {
      auto const& unit = input.units[i];
      if (!reference_current(unit.support)) return result::stale;
      const auto fact_owner = unit.support.nested ? address(unit.support.nested) : unit.support.owner;
      auto const* fact = find(fact_owner, unit.support.key, bool(unit.support.nested));
      if (fact && fact->producer == producer) return result::invalid_argument;
      if (overlaps(unit.generated_bytes.data, unit.generated_bytes.size,
                   effective_bytes, effective_byte_stride * config.budget.regions) ||
          overlaps(unit.generated_bytes.data, unit.generated_bytes.size,
                   spelling_bytes, config.budget.effective_source_bytes)) return result::invalid_argument;
      unit_slots[i] = __UINT32_MAX__;
      for (size_t j = 0; j < config.budget.regions; ++j)
        if (regions[j].active && regions[j].effective_input && parents[j] == d.subject_ &&
            same_unit(uint32_t(j), unit)) { unit_slots[i] = uint32_t(j); break; }
      if (unit_slots[i] == __UINT32_MAX__ && unit.retain_owner && stream.present &&
          stream.owner == d.subject_ && stream.producer == producer)
        for (size_t j = 0; j < config.budget.regions; ++j)
          if (regions[j].active && regions[j].effective_input && parents[j] == d.subject_ &&
              regions[j].unit_identity == unit.identity && regions[j].kind == unit.kind) {
            unit_slots[i] = uint32_t(j); break;
          }
    }
    size_t available{}, needed{};
    for (size_t i = 0; i < config.budget.regions; ++i)
      if ((!regions[i].active || retired_by_units(uint32_t(i),d.subject_,input)) &&
          regions[i].handle.generation != __UINT32_MAX__) ++available;
    for (size_t i = 0; i < input.unit_count; ++i) needed += unit_slots[i] == __UINT32_MAX__;
    if (needed > available) return result::exhausted;
    return result::ok;
  }
  bool retained_unit(uint32_t slot, effective_units_input const& input) const noexcept {
    for (size_t i = 0; i < input.unit_count; ++i) if (unit_slots[i] == slot) return true;
    return false;
  }
  bool retiring_unit(uint32_t slot, effective_units_input const& input) const noexcept {
    if (retained_unit(slot,input)) return false;
    if (input.complete || !regions[slot].input_pending) return true;
    // A default-policy replacement of this identity must not coexist with the
    // old quarantined owner. Only actually omitted pending identities survive.
    for (size_t i = 0; i < input.unit_count; ++i)
      if (input.units[i].identity == regions[slot].unit_identity) return true;
    return false;
  }
  bool retired_by_units(uint32_t slot, region_handle parent,
                        effective_units_input const& input) const noexcept {
    if (!regions[slot].active || !parents) return false;
    for (size_t depth = 0; depth < config.budget.regions; ++depth) {
      const auto next = parents[slot];
      if (next == parent) return regions[slot].effective_input && retiring_unit(slot,input);
      if (!contains(next)) return false;
      slot = next.slot;
    }
    return false;
  }
  void resume_input(uint32_t slot) noexcept {
    auto& region = regions[slot];
    if (!region.input_pending) return;
    region.input_pending = false;
  }
  void install_units(delta const& d, size_t producer) noexcept {
    auto const& input = d.units_;
    bool topology{};
    for (size_t i = 0; i < config.budget.regions; ++i)
      if (regions[i].active && regions[i].effective_input && parents[i] == d.subject_ &&
          retiring_unit(uint32_t(i), input)) {
        retire_owner(uint32_t(i)); topology = true;
      }
    compact_order();
    for (size_t i = 0; i < config.budget.regions; ++i)
      if (regions[i].active) regions[i].matched = true;
    for (size_t i = 0; i < input.source_count; ++i) {
      auto const& source = input.sources[i];
      const auto slot = source_slots[i];
      if (slot == spelling_count) {
        spelling_sources[slot] = {source.identity, source.revision, source.support,
                                  spelling_used, source.bytes.size};
        if (source.bytes.size)
          ogi::span<char>{spelling_bytes + spelling_used,
                          config.budget.effective_source_bytes - spelling_used}.copy_from(
              ogi::span<const char>{source.bytes.data, source.bytes.size});
        spelling_used += source.bytes.size;
        stats.effective_source_copy_bytes += source.bytes.size;
        ++spelling_count;
      } else spelling_sources[slot].support = source.support;
    }
    stats.effective_source_resident = spelling_count;
    stats.effective_source_resident_bytes = spelling_used;
    for (size_t i = 0; i < input.unit_count; ++i) {
      auto const& unit = input.units[i];
      auto slot = unit_slots[i];
      if (slot != __UINT32_MAX__ && same_unit(slot, unit)) {
        resume_input(slot);
        topology |= regions[slot].input_ordinal != i;
        regions[slot].input_ordinal = i;
        continue;
      }
      const bool kept_owner = slot != __UINT32_MAX__;
      if (!kept_owner)
        for (size_t j = 0; j < config.budget.regions; ++j)
          if (!regions[j].active && regions[j].handle.generation != __UINT32_MAX__) {
            slot = uint32_t(j); break;
          }
      if (slot == __UINT32_MAX__) ogi::trap(); // Full region capacity preflight.
      coarse_record fresh{};
      fresh.source = {0, unit.byte_extent}; fresh.kind = unit.kind; fresh.token_count = unit.token_count;
      if (kept_owner) {
        suspend_descendants(regions[slot].handle);
        resume_input(slot);
        retire_nested_owner(regions[slot].handle);
        regions[slot].content_version = ++version_clock;
        invalidate_slot(slot);
        regions[slot].source = fresh.source;
        regions[slot].token_count = fresh.token_count;
      } else activate(slot, fresh, d.subject_);
      auto& region = regions[slot];
      region.effective_input = true;
      region.unit_identity = unit.identity;
      region.input_ordinal = i;
      region.byte_extent = unit.byte_extent;
      region.input_support = unit.support;
      const auto tokens_base = effective_token_base(slot), nodes_base = effective_node_base(slot);
      if (unit.generated_bytes.size)
        ogi::span<char>{effective_bytes + size_t(slot) * effective_byte_stride,
                        effective_byte_stride}.copy_from(
            ogi::span<const char>{unit.generated_bytes.data, unit.generated_bytes.size});
      for (size_t j = 0; j < unit.token_count; ++j) {
        auto const& token = unit.tokens[j];
        effective_tokens[tokens_base + j] = {token.kind, token.use, {}, token.generated};
        input_origins[tokens_base + j] = {
          token.source_index == __UINT32_MAX__ ? __UINT32_MAX__ : source_slots[token.source_index],
          token.spelling, token.origin};
      }
      for (size_t j = 0; j < unit.grammarlet_count; ++j) {
        auto const& node = unit.grammarlets[j];
        effective_nodes[nodes_base + j] = {node.first_token, node.token_count, node.parent, node.kind};
        for (size_t r = 0; r < config.budget.rules; ++r)
          effective_masks[(nodes_base + j) * config.budget.rules + r] = config.initial_candidates;
      }
      auto& projection = projections[slot];
      projection = {++version_clock, no_work, uint32_t(unit.token_count),
                    uint32_t(unit.grammarlet_count), uint32_t(unit.generated_bytes.size), true};
      stats.effective_input_token_copies += unit.token_count;
      stats.effective_input_generated_copy_bytes += unit.generated_bytes.size;
      if (!kept_owner) order[region_size++] = slot;
      topology = true;
    }
    streams[d.subject_.slot] = {d.subject_, producer, ++version_clock, true, true, input.complete};
    sort_order();
    if (topology) { build_containment(); ++topology_clock; }
  }
  size_t children(region_handle h) const noexcept {
    if (!parents) return 0;
    size_t n{};
    for (size_t i = 0; i < config.budget.regions; ++i)
      n += regions[i].active && parents[i] == h;
    return n;
  }
  void compact_order() noexcept {
    size_t n{};
    for (size_t i = 0; i < region_size; ++i)
      if (regions[order[i]].active) order[n++] = order[i];
    region_size = n;
  }
  void retire_one_owner(uint32_t slot) noexcept {
    auto& r = regions[slot];
    if (!r.active) return;
    const auto h = r.handle;
    if (r.effective_input) ++stats.effective_input_retirements;
    retire_nested_owner(h);
    r.active = false;
    ++stats.invalidated_regions;
    // Even an observed absent fact must become stale on owner retirement.
    for (size_t i = 0; i < ready_capacity; ++i)
      for (size_t j = 0; j < task(i).read_count; ++j)
        if (!task(i).reads[j].nested_owner && task(i).reads[j].owner == h)
          task(i).dirty = true;
    invalidate_spelling_owner(h);
    // Retirement is immediate even inside an enclosing publication transaction;
    // slot reuse must not inherit an old generation's projection/artifacts.
    retire_projection(slot);
    if (visibility && visibility[slot].present)
      visibility[slot] = {++version_clock, no_work, false, false};
    invalidate_slot(slot);
    for (size_t i = 0; i < config.budget.facts; ++i) {
      auto& f = facts[i];
      if (!f.occupied || f.nested_owner || f.owner != h) continue;
      if (f.present) { --stats.live_facts; changed(f.owner, f.key); }
      f = {};
    }
    if (streams) streams[slot] = {};
  }
  void retire_owner(uint32_t slot) noexcept {
    if (!regions[slot].active) return;
    const auto owner = regions[slot].handle;
    const bool draining = processing_dirty;
    processing_dirty = true;
    // Follow generation-qualified ancestry even after an ancestor's active bit
    // clears. No recursive stack or extra retirement scratch is required.
    for (size_t i = 0; i < config.budget.regions; ++i)
      if (regions[i].active && descendant(uint32_t(i),owner)) retire_one_owner(uint32_t(i));
    retire_one_owner(slot);
    release_unused_spelling();
    processing_dirty = draining;
    drain_dirty();
  }
  void release_unused_spelling() noexcept {
    for (size_t i = 0; i < config.budget.regions; ++i)
      if (regions[i].active && (regions[i].effective_input || (streams && streams[i].present))) return;
    spelling_count = spelling_used = 0;
    stats.effective_source_resident = stats.effective_source_resident_bytes = 0;
  }
  void retire_visibility(uint32_t slot) noexcept {
    if (!visibility || !visibility[slot].present) return;
    auto& v = visibility[slot];
    v.present = false;
    v.selected = false;
    v.producer = no_work;
    v.version = ++version_clock;
    const auto h = regions[slot].handle;
    bool removed{};
    for (size_t i = 0; i < config.budget.regions; ++i)
      if (regions[i].active && parents[i] == h) {
        removed = true;
        retire_owner(uint32_t(i));
      }
    if (removed) {
      compact_order();
      ++topology_clock;
    }
  }
  // Mark, then iteratively retire owned outputs. No recursion or allocation,
  // including cyclic dependency invalidation. Work stays deduplicated.
  void changed(region_handle owner, uint64_t k, bool nested = false) noexcept {
    for (size_t i = 0; i < ready_capacity; ++i) {
      auto& w = task(i);
      for (size_t n = 0; n < w.read_count; ++n) {
        if (w.reads[n].owner == owner && w.reads[n].key == k &&
            w.reads[n].nested_owner == nested) {
          w.dirty = true;
          break;
        }
      }
    }
    drain_dirty();
  }
  bool withdraw_stale_inputs() noexcept {
    if (!streams) return false;
    bool removed{};
    for (size_t i = 0; i < config.budget.regions; ++i)
      if (regions[i].active && regions[i].effective_input && !pending_region(uint32_t(i)) &&
          !input_current(uint32_t(i))) {
        if (contains(parents[i])) withdraw_stream(parents[i].slot);
        retire_owner(uint32_t(i));
        removed = true;
      }
    for (size_t i = 0; i < config.budget.regions; ++i)
      if (streams[i].present && (pending_region(uint32_t(i)) ||
          (streams[i].producer < ready_capacity && task(streams[i].producer).dirty)))
        withdraw_stream(uint32_t(i));
    if (removed) {
      compact_order();
      ++topology_clock;
    }
    return removed;
  }
  void drain_dirty() noexcept {
    if (processing_dirty) return;
    processing_dirty = true;
    bool more = true;
    while (more) {
      reconcile_pending();
      more = withdraw_stale_inputs();
      for (size_t i = 0; i < ready_capacity; ++i) {
        auto& w = task(i);
        if (!w.dirty) continue;
        if (i >= work_capacity && !nested_work[i - work_capacity].active) {
          w.dirty = false;
          continue;
        }
        more = true;
        w.dirty = false;
        ++w.issued;
        ++frontier_clock;
        w.state = availability::pending;
        w.candidates = config.initial_candidates;
        w.diag = {};
        const auto slot = task_owner(i);
        if (i >= work_capacity) nested_work[i - work_capacity].epoch = ++version_clock;
        // A joined visibility publication can rebuild containment before dirty
        // retired owners drain. Their old global ranges may now belong to a
        // different live owner; never reset masks through those stale ranges.
        if (i < work_capacity && regions[slot].active)
          for (size_t g = 0; g < regions[slot].grammarlet_count; ++g)
            nested_masks[(regions[slot].first_grammarlet + g) * config.budget.rules +
                         i % config.budget.rules] = config.initial_candidates;
        if (i < work_capacity && effective_stride && regions[slot].active) {
          for (size_t g = 0; g < projections[slot].grammarlet_count; ++g)
            effective_masks[(effective_node_base(uint32_t(slot)) + g) * config.budget.rules +
                            i % config.budget.rules] = config.initial_candidates;
        }
        // Remove dependency edges before propagating; this also cuts cycles.
        w.read_count = 0;
        w.effective_read = false;
        if (i < work_capacity && effective_stride && projections[slot].present && projections[slot].producer == i)
          retire_projection(uint32_t(slot));
        if (i < work_capacity && visibility && visibility[slot].present && visibility[slot].producer == i)
          retire_visibility(uint32_t(slot));
        for (size_t f = 0; f < config.budget.facts; ++f) {
          auto& rec = facts[f];
          if (rec.occupied && rec.present && rec.producer == i) {
            rec.present = false;
            rec.version = ++version_clock;
            --stats.live_facts;
            changed(rec.owner, rec.key, rec.nested_owner);
          }
        }
        queue(i);
      }
    }
    processing_dirty = false;
  }
  void invalidate_slot(uint32_t slot) noexcept {
    for (uint32_t r = 0; r < rule_size; ++r) work[wi(slot, r)].dirty = true;
    drain_dirty();
  }
  result put(region_handle owner, uint64_t k, fact_value const& value,
             fact_domain domain, size_t producer, bool nested = false) noexcept {
    fact_record* f = find(owner, k, nested);
    if (f && f->present && (f->producer != producer)) return result::invalid_argument;
    if (f && f->present && f->domain == domain && f->value == value) return result::ok;
    if (!f) {
      for (size_t i = 0; i < config.budget.facts; ++i) {
        if (!facts[i].occupied) { f = facts + i; break; }
      }
      if (!f) return result::exhausted;
      *f = {};
      f->occupied = true;
      f->owner = owner;
      f->nested_owner = nested;
      f->key = k;
    }
    if (!f->present) ++stats.live_facts;
    f->present = true;
    f->domain = domain;
    f->producer = producer;
    f->value = value;
    f->version = ++version_clock;
    changed(owner, k, nested);
    return result::ok;
  }
  availability state(uint32_t slot) const noexcept {
    if (pending_region(slot)) return availability::pending;
    if (regions[slot].structural_error) return availability::error;
    if (regions[slot].incomplete) return availability::need_input;
    availability out = availability::complete;
    for (uint32_t r = 0; r < rule_size; ++r) {
      if (!applies(slot, r)) continue;
      auto const& w = work[wi(slot, r)];
      if (w.input_pending) { out = availability::pending; continue; }
      if (w.state == availability::error) return availability::error;
      if (w.state == availability::pending || w.queued) out = availability::pending;
      else if (w.state == availability::blocked && out == availability::complete)
        out = availability::blocked;
    }
    for (size_t i = 0; i < config.budget.nested_work_items; ++i) {
      auto const& n = nested_work[i];
      if (!n.active || nested_owner(n) != regions[slot].handle) continue;
      if (n.work.input_pending) { out = availability::pending; continue; }
      if (n.work.state == availability::error) return availability::error;
      if (n.work.state == availability::pending || n.work.queued) out = availability::pending;
      else if (n.work.state == availability::blocked && out == availability::complete)
        out = availability::blocked;
    }
    return out;
  }
  uint64_t candidates(uint32_t slot) const noexcept {
    if (pending_region(slot)) return config.initial_candidates;
    uint64_t out = config.initial_candidates;
    for (uint32_t r = 0; r < rule_size; ++r)
      if (applies(slot, r) && !work[wi(slot,r)].input_pending) out &= work[wi(slot, r)].candidates;
    return out;
  }

  static bool alpha(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
  }
  static bool digit(char c) noexcept { return c >= '0' && c <= '9'; }
  bool lex(size_t count, size_t& nt, bool& unfinished) noexcept {
    nt = 0;
    unfinished = false;
    size_t p = 0;
    auto push = [&](token_kind k, size_t b, size_t e) {
      if (nt == config.budget.tokens) return false;
      next_tokens[nt++] = {k, {b, e}};
      return true;
    };
    while (p < count) {
      char c = next_bytes[p];
      if (c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f') { ++p; continue; }
      size_t b = p++;
      if (c == '\n') { if (!push(token_kind::newline, b, p)) return false; continue; }
      if (c == '/' && p < count && next_bytes[p] == '/') {
        while (p < count && next_bytes[p] != '\n') ++p;
        continue;
      }
      if (c == '/' && p < count && next_bytes[p] == '*') {
        ++p;
        while (p + 1 < count && !(next_bytes[p] == '*' && next_bytes[p + 1] == '/')) ++p;
        if (p + 1 >= count) {
          unfinished = true;
          p = count;
          if (!push(token_kind::punctuation, b, p)) return false;
        }
        else p += 2;
        continue;
      }
      if (alpha(c)) {
        while (p < count && (alpha(next_bytes[p]) || digit(next_bytes[p]))) ++p;
        if (!push(token_kind::identifier, b, p)) return false;
      } else if (digit(c)) {
        while (p < count && (alpha(next_bytes[p]) || digit(next_bytes[p]))) ++p;
        if (!push(token_kind::integer, b, p)) return false;
      } else if (c == '"' || c == '\'') {
        bool closed = false;
        while (p < count) {
          char q = next_bytes[p++];
          if (q == '\\' && p < count) { ++p; continue; }
          if (q == c) { closed = true; break; }
        }
        if (!closed) unfinished = true;
        if (!push(token_kind::quoted, b, p)) return false;
      } else if (!push(token_kind::punctuation, b, p)) return false;
    }
    return true;
  }

  result prepare_lexical(size_t count, lexical_input const& input) noexcept {
    if (!config.prepared_input || (input.token_count && !input.tokens) ||
        (input.directive_line_count && !input.directive_lines))
      return result::invalid_argument;
    if (input.token_count > config.budget.tokens ||
        input.directive_line_count > config.budget.tokens) return result::exhausted;
    for (size_t i = 0; i < input.token_count; ++i) {
      auto const& t = input.tokens[i];
      if (unsigned(t.kind) > unsigned(token_kind::newline) ||
          t.source.begin >= t.source.end || t.source.end > count ||
          (i && input.tokens[i - 1].source.end > t.source.begin))
        return result::invalid_argument;
    }
    size_t cursor{};
    for (size_t i = 0; i < input.directive_line_count; ++i) {
      auto const s = input.directive_lines[i];
      if (s.begin >= s.end || s.end > count ||
          (i && input.directive_lines[i - 1].end > s.begin))
        return result::invalid_argument;
      while (cursor < input.token_count && input.tokens[cursor].source.end <= s.begin) ++cursor;
      if (cursor == input.token_count || input.tokens[cursor].source.begin != s.begin)
        return result::invalid_argument;
      // The generic C-unit framer recognizes this marker; no directive names or
      // language-specific logical/physical line policy enters the kernel.
      auto const& marker = input.tokens[cursor];
      framing_detail::token_observation marker_token{};
      if (!framing_detail::classify_token(marker.kind,
            {next_bytes+s.begin,marker.source.end-s.begin},marker_token,config.mode)) return result::exhausted;
      if (marker.kind != token_kind::punctuation ||
          marker_token.event != framing_detail::token_event::hash) return result::invalid_argument;
      while (cursor < input.token_count && input.tokens[cursor].source.end <= s.end) ++cursor;
      if (cursor < input.token_count && input.tokens[cursor].source.begin < s.end)
        return result::invalid_argument;
    }
    if (input.token_count)
      ogi::span<token>{next_tokens, config.budget.tokens}.copy_from(
          ogi::span<const token>{input.tokens, input.token_count});
    if (input.directive_line_count)
      ogi::span<span>{next_directive_lines, config.budget.tokens}.copy_from(
          ogi::span<const span>{input.directive_lines, input.directive_line_count});
    return result::ok;
  }

  // These are coarse boundary policies, not either consumer's syntax parser.
  // All lexical text is retained; language refiners decide actual validity.
  result carve_range(char const* source, token const* input, size_t start,
                   size_t nt, size_t bytes_end, bool unfinished,
                   size_t& nr, bool prepared = false,
                   span const* lines = nullptr, size_t line_count = 0) noexcept {
    size_t begin = 0, first = 0;
    int paren = 0, square = 0, brace = 0;
    size_t nesting_depth = 0;
    bool started = false, directive = false, had_brace = false;
    size_t directive_end = bytes_end;
    bool structural_error = false;
    span structural_source{};
    size_t line_cursor{};
    auto observed = [&](framing_detail::token_event event = framing_detail::token_event::other,
                        bool crossed = false, bool next_semicolon = false) noexcept {
      return framing_detail::observations{config.mode, event, started, directive, had_brace,
        prepared || config.frame_source != nullptr, crossed, structural_error, unfinished, paren, square, brace,
        next_semicolon};
    };
    auto add = [&](size_t end, size_t last, bool incomplete) {
      if (!started) return true;
      if (nr == config.budget.regions) return false;
      region_kind kind{};
      if (!framing_detail::classify_region(observed(), kind)) return false;
      coarse[nr++] = {{begin, end}, kind, first, last - first, incomplete,
                      __UINT32_MAX__, structural_error, structural_source};
      started = false;
      directive = had_brace = false;
      paren = square = brace = 0;
      nesting_depth = 0;
      structural_error = false;
      structural_source = {};
      return true;
    };
    for (size_t i = start; i < nt; ++i) {
      token const& t = input[i];
      framing_detail::token_observation lexical{};
      if (!framing_detail::classify_token(t.kind,
            {source + t.source.begin, t.source.end - t.source.begin}, lexical,config.mode)) return result::exhausted;
      const auto event=lexical.event;const char c=lexical.delimiter;
      // Raw framing retains its physical-line compatibility contract. Prepared
      // input instead supplies the authoritative logical directive extent.
      bool flush{};
      if (!framing_detail::flush_before(observed(event, t.source.begin >= directive_end), flush)) return result::exhausted;
      if (flush && !add(directive_end, i, false)) return result::exhausted;
      if (!started) {
        framing_detail::start_action action{};
        if (!framing_detail::start(observed(event), action)) return result::exhausted;
        if (action == framing_detail::start_action::skip) continue;
        started = true;
        begin = t.source.begin;
        first = i;
        directive = action == framing_detail::start_action::directive;
        if (directive && prepared) {
          while (line_cursor < line_count && lines[line_cursor].begin < t.source.begin) ++line_cursor;
          if (line_cursor == line_count || lines[line_cursor].begin != t.source.begin ||
              lines[line_cursor].end > bytes_end) return result::invalid_argument;
          directive_end = lines[line_cursor].end;
        } else if (directive && config.frame_source) {
          directive_end = t.source.begin;
          while (directive_end < bytes_end && source[directive_end] != '\n') ++directive_end;
          if (directive_end < bytes_end) ++directive_end;
        }
      }
      bool punctuation = t.kind == token_kind::punctuation;
      if (punctuation && !directive) {
        if (c == '(' || c == '[' || c == '{') {
          nesting_stack[nesting_depth++] = uint32_t(c);
        } else if (c == ')' || c == ']' || c == '}') {
          bool matches = false;
          if (nesting_depth != 0) {
            const char open = char(nesting_stack[nesting_depth - 1]);
            matches = (open == '(' && c == ')') || (open == '[' && c == ']') ||
                      (open == '{' && c == '}');
          }
          if (matches) --nesting_depth;
          else if (!structural_error) {
            structural_error = true;
            structural_source = t.source;
          }
        }
        if (c == '(') ++paren;
        if (c == ')') --paren;
        if (c == '[') ++square;
        if (c == ']') --square;
        if (c == '{') { ++brace; had_brace = true; }
        if (c == '}') --brace;
      }
      bool next_semicolon{};
      if (event == framing_detail::token_event::close_brace) {
        size_t next = i + 1;
        while (next < nt && input[next].kind == token_kind::newline) ++next;
        if (next < nt) {
          auto const& after = input[next];
          framing_detail::token_event following{};
          if (!framing_detail::classify_token(after.kind,
                {source + after.source.begin, after.source.end - after.source.begin}, following)) return result::exhausted;
          next_semicolon = following == framing_detail::token_event::semicolon;
        }
      }
      bool boundary = false;
      // A supplied line extent also governs newline tokens retained from
      // comments or other producer-specific lexical handling.
      const auto boundary_event = prepared && directive && event == framing_detail::token_event::newline &&
        t.source.end < directive_end ? framing_detail::token_event::other : event;
      if (!framing_detail::boundary_after(observed(boundary_event, false, next_semicolon), boundary)) return result::exhausted;
      if (boundary && !add(t.source.end, i + 1, false)) return result::exhausted;
    }
    if (started) {
      framing_detail::eof_decision ending{};
      if (!framing_detail::finish_eof(observed(), ending)) return result::exhausted;
      const auto end = ending.physical_end ? directive_end : bytes_end;
      if (!add(end, nt, ending.incomplete)) return result::exhausted;
    }
    return result::ok;
  }

  result carve(size_t bytes_count, size_t nt, bool unfinished, size_t& nr,
               bool prepared = false, size_t line_count = 0) noexcept {
    nr = 0;
    if (!config.frame_source)
      return carve_range(next_bytes, next_tokens, 0, nt, bytes_count, unfinished, nr,
                         prepared, next_directive_lines, line_count);
    size_t count{};
    const auto framed = config.frame_source({next_bytes, bytes_count}, next_tokens, nt,
      frames, config.budget.regions, count, config.frame_user);
    if (framed != result::ok) return framed;
    if (count > config.budget.regions) return result::exhausted;
    // Full lexical preflight precedes any coarse/layout publication. Fences
    // may lie in whitespace or discarded comments, but never split a token or
    // a prepared directive extent that selected children must later consume.
    size_t cursor{}, line_cursor{};
    for (size_t i = 0; i < count; ++i) {
      auto const s = frames[i];
      if (s.begin > s.end || s.end > bytes_count ||
          (i && (frames[i - 1].end > s.begin ||
                 (frames[i - 1].begin == s.begin && frames[i - 1].end == s.end))))
        return result::invalid_argument;
      while (cursor < nt && next_tokens[cursor].source.end <= s.begin) ++cursor;
      if (cursor < nt && next_tokens[cursor].source.begin < s.begin)
        return result::invalid_argument;
      while (cursor < nt && next_tokens[cursor].source.end <= s.end) ++cursor;
      if (cursor < nt && next_tokens[cursor].source.begin < s.end)
        return result::invalid_argument;
      if (prepared) {
        while (line_cursor < line_count && next_directive_lines[line_cursor].end <= s.begin) ++line_cursor;
        if (line_cursor < line_count && next_directive_lines[line_cursor].begin < s.begin)
          return result::invalid_argument;
        while (line_cursor < line_count && next_directive_lines[line_cursor].end <= s.end) ++line_cursor;
        if (line_cursor < line_count && next_directive_lines[line_cursor].begin < s.end)
          return result::invalid_argument;
      }
    }
    size_t first{};
    for (size_t i = 0; i < count; ++i) {
      const auto s = frames[i];
      size_t before = first;
      while (before < nt && next_tokens[before].source.end <= s.begin) ++before;
      const auto prior = nr;
      const auto outside = carve_range(next_bytes, next_tokens, first, before, s.begin, false, nr,
                                       prepared, next_directive_lines, line_count);
      if (outside != result::ok) return outside;
      // A lexical arm cannot split an unfinished outside function/declaration.
      if (nr != prior && coarse[nr - 1].incomplete) return result::invalid_argument;
      size_t last = before;
      while (last < nt && next_tokens[last].source.end <= s.end) ++last;
      if (nr == config.budget.regions) return result::exhausted;
      coarse[nr++] = {s, region_kind::source_chunk, before, last - before,
        unfinished && last == nt && s.end == bytes_count};
      first = last;
    }
    const auto outside = carve_range(next_bytes, next_tokens, first, nt, bytes_count, unfinished, nr,
                                     prepared, next_directive_lines, line_count);
    if (outside != result::ok) return outside;
    for (size_t i = 0; i < nr; ++i) coarse_parents[i] = {};
    return result::ok;
  }

  bool same_visibility(delta const& d, size_t producer) const noexcept {
    if (!visibility) return false;
    auto const& v = visibility[d.subject_.slot];
    return v.present && v.producer == producer && v.selected == d.selected_;
  }
  result preflight_visibility(delta const& d, size_t producer, size_t& nr) noexcept {
    nr = 0;
    if (!visibility || regions[d.subject_.slot].kind != region_kind::source_chunk ||
        d.state_ != availability::complete || d.project_)
      return result::invalid_argument;
    auto const& v = visibility[d.subject_.slot];
    if (v.present && v.producer != producer) return result::invalid_argument;
    if (same_visibility(d, producer) || !d.selected_) return result::ok;
    auto const& r = regions[d.subject_.slot];
    const auto carved = carve_range(bytes, tokens, r.first_token, r.first_token + r.token_count,
                     r.source.end, r.incomplete, nr, prepared_source,
                     directive_lines, directive_line_count);
    if (carved != result::ok) return carved;
    size_t available = children(d.subject_);
    for (size_t i = 0; i < config.budget.regions; ++i) available += !regions[i].active;
    return nr <= available ? result::ok : result::exhausted;
  }
  void activate(uint32_t slot, coarse_record const& fresh, region_handle parent) noexcept {
    const uint32_t gen = regions[slot].handle.generation + 1;
    if (!gen) ogi::trap();
    regions[slot] = {};
    auto& r = regions[slot];
    r.handle = {slot, gen};
    r.content_version = ++version_clock;
    r.active = true;
    r.source = fresh.source;
    r.kind = fresh.kind;
    r.first_token = fresh.first_token;
    r.token_count = fresh.token_count;
    r.incomplete = fresh.incomplete;
    r.structural_error = fresh.structural_error;
    r.structural_source = fresh.structural_source;
    if (parents) { parents[slot] = parent; visibility[slot] = {}; }
    if (effective_stride) projections[slot] = {};
    if (streams) streams[slot] = {};
    for (uint32_t n = 0; n < rule_size; ++n) {
      auto& w = work[wi(slot, n)];
      const auto issued = w.issued + 1;
      w = {};
      w.issued = issued;
      w.candidates = config.initial_candidates;
      queue(wi(slot, n));
    }
  }
  void sort_order() noexcept {
    auto before = [&](uint32_t left, uint32_t right) noexcept {
      size_t left_depth{}, right_depth{};
      auto depth = [&](uint32_t slot) noexcept {
        size_t n{};
        while (parents && parents[slot] && n < config.budget.regions) {
          slot = parents[slot].slot; ++n;
        }
        return n;
      };
      left_depth = depth(left); right_depth = depth(right);
      auto a = left, b = right;
      while (left_depth > right_depth) { a = parents[a].slot; --left_depth; }
      while (right_depth > left_depth) { b = parents[b].slot; --right_depth; }
      if (a == b) return a == left && left != right;
      while (parents && parents[a] != parents[b]) {
        a = parents[a].slot; b = parents[b].slot;
      }
      auto const& x = regions[a]; auto const& y = regions[b];
      if (x.effective_input && y.effective_input) return x.input_ordinal < y.input_ordinal;
      if (x.source.begin != y.source.begin) return x.source.begin < y.source.begin;
      if (x.effective_input != y.effective_input) return !x.effective_input;
      return x.kind == region_kind::source_chunk && y.kind != region_kind::source_chunk;
    };
    for (size_t i = 1; i < region_size; ++i) {
      const auto slot = order[i];
      size_t j = i;
      while (j && before(slot,order[j-1])) {
        order[j] = order[j - 1];
        --j;
      }
      order[j] = slot;
    }
  }
  void install_visibility(delta const& d, size_t producer, size_t nr) noexcept {
    if (same_visibility(d, producer)) return;
    retire_visibility(d.subject_.slot);
    for (size_t i = 0; i < config.budget.regions; ++i)
      if (regions[i].active) regions[i].matched = true;
    for (size_t c = 0; c < nr; ++c) {
      uint32_t slot = __UINT32_MAX__;
      for (size_t i = 0; i < config.budget.regions; ++i)
        if (!regions[i].active) { slot = uint32_t(i); break; }
      if (slot == __UINT32_MAX__) ogi::trap(); // complete capacity preflight
      activate(slot, coarse[c], d.subject_);
      order[region_size++] = slot;
    }
    auto& v = visibility[d.subject_.slot];
    v = {++version_clock, producer, true, d.selected_};
    if (nr) {
      sort_order();
      build_containment();
      ++topology_clock;
    }
  }

  void build_containment() noexcept {
    size_t used = 0;
    for (size_t o = 0; o < region_size; ++o) {
      auto& r = regions[order[o]];
      if (r.effective_input) { r.first_grammarlet = r.grammarlet_count = 0; continue; }
      size_t old_first = r.first_grammarlet;
      size_t old_count = r.grammarlet_count;
      r.first_grammarlet = used;
      size_t root = used++;
      grammarlets[root] = {r.source, 0, r.token_count, __UINT32_MAX__,
                           grammarlet_kind::region, !r.incomplete && !r.structural_error};
      size_t depth = 0;
      nesting_stack[depth++] = 0;
      for (size_t t = 0; r.kind != region_kind::source_chunk && t < r.token_count; ++t) {
        auto const& tok = tokens[r.first_token + t];
        if (tok.kind != token_kind::punctuation) continue;
        framing_detail::token_observation lexical{};
        // The same bounded static grammar already admitted these exact raw
        // tokens during carving. A classification failure is an invariant
        // violation here, after preflight and before any external callback.
        if(!framing_detail::classify_token(tok.kind,
             {bytes+tok.source.begin,tok.source.end-tok.source.begin},lexical,config.mode)) ogi::trap();
        const char c=lexical.delimiter;
        if (c == '(' || c == '[' || c == '{') {
          size_t local = used - root;
          grammarlet_kind k = c == '(' ? grammarlet_kind::parentheses :
                              c == '[' ? grammarlet_kind::brackets : grammarlet_kind::braces;
          grammarlets[used++] = {{tok.source.begin, r.source.end}, t,
                                  r.token_count - t, nesting_stack[depth - 1], k, false};
          nesting_stack[depth++] = uint32_t(local);
        } else if ((c == ')' || c == ']' || c == '}') && depth > 1) {
          auto& g = grammarlets[root + nesting_stack[depth - 1]];
          bool matches = (c == ')' && g.kind == grammarlet_kind::parentheses) ||
                         (c == ']' && g.kind == grammarlet_kind::brackets) ||
                         (c == '}' && g.kind == grammarlet_kind::braces);
          if (matches) {
            g.source.end = tok.source.end;
            g.token_count = t - g.first_token + 1;
            g.closed = true;
            --depth;
          }
        }
      }
      r.grammarlet_count = used - root;
      for (size_t g = 0; g < r.grammarlet_count; ++g)
        for (size_t rule_i = 0; rule_i < config.budget.rules; ++rule_i) {
          uint64_t mask = config.initial_candidates;
          if (r.matched && g < old_count)
            mask = nested_masks[(old_first + g) * config.budget.rules + rule_i];
          next_nested_masks[(root + g) * config.budget.rules + rule_i] = mask;
        }
    }
    auto* old_masks = nested_masks;
    nested_masks = next_nested_masks;
    next_nested_masks = old_masks;
  }
};

graph::graph(options const& o) noexcept {
  // The tiny owner mapping contains only the compiled implementation object;
  // its explicitly budgeted libogi arena owns every graph record and buffer.
  if (o.budget.memory_bytes == 0 || o.budget.memory_bytes > __UINT32_MAX__) return;
  impl_mapping_bytes_ = (sizeof(impl) + 4095u) & ~size_t(4095u);
  void* mem = ogi::mmap<ogi::capi::trap_policy>(nullptr, impl_mapping_bytes_,
      {ogi::prot::read, ogi::prot::write}, {ogi::map_flag::private_, ogi::map_flag::anon}, -1, 0);
  p_ = new (mem) impl{o};
  p_->stats.owner_bytes = impl_mapping_bytes_;
}
graph::~graph() noexcept {
  if (!p_) return;
  p_->~impl();
  ogi::munmap<ogi::capi::ignore_policy>(p_, impl_mapping_bytes_);
}
bool graph::valid() const noexcept { return p_ && p_->okay; }

result graph::add_rule(rule const& r, uint32_t* index) noexcept {
  if (!valid() || p_->running || p_->callbacks_running || !r.apply) return result::invalid_argument;
  if (p_->rule_size == p_->config.budget.rules) return result::exhausted;
  for (size_t i = 0; i < p_->rule_size; ++i)
    if (p_->rules[i].key == r.key) return result::invalid_argument;
  uint32_t n = uint32_t(p_->rule_size++);
  p_->rules[n] = r;
  ++p_->frontier_clock;
  if (index) *index = n;
  for (size_t i = 0; i < p_->region_size; ++i) {
    auto slot = p_->order[i];
    auto& w = p_->work[p_->wi(slot, n)];
    w = {};
    w.candidates = p_->config.initial_candidates;
    p_->queue(p_->wi(slot, n));
  }
  return result::ok;
}
result graph::set_source(text_view text) noexcept {
  return replace(0, valid() ? p_->source_size : 0, text);
}
result graph::set_source(text_view text, lexical_input const& input) noexcept {
  return replace(0, valid() ? p_->source_size : 0, text, input);
}
result graph::update_source_chunk(region_handle owner, text_view text,
                                  lexical_input const& input) noexcept {
  if (!valid() || p_->running || p_->callbacks_running || (text.size && !text.data))
    return result::invalid_argument;
  if (!contains(owner)) return result::invalid_handle;
  auto& root = p_->regions[owner.slot];
  if (!p_->parents || root.effective_input || root.kind != region_kind::source_chunk || p_->parents[owner.slot] ||
      root.source.begin || root.source.end != p_->source_size) return result::invalid_argument;
  if ((p_->visibility && p_->visibility[owner.slot].present) ||
      (p_->effective_stride && p_->projections[owner.slot].present)) return result::invalid_argument;
  for (size_t i = 0; i < p_->region_size; ++i) {
    const auto slot = p_->order[i];
    if (slot != owner.slot && (!p_->regions[slot].effective_input || !p_->descendant(slot,owner)))
      return result::invalid_argument;
  }
  if (text.size > p_->config.budget.source_bytes) return result::exhausted;
  if (text.size)
    ogi::span<char>{p_->next_bytes, p_->config.budget.source_bytes}.copy_from(
        ogi::span<const char>{text.data, text.size});
  const auto checked = p_->prepare_lexical(text.size, input);
  if (checked != result::ok) return checked;
  if (equal({p_->bytes, p_->source_size}, text) &&
      p_->prepared_source && p_->source_unfinished == input.unfinished &&
      p_->token_size == input.token_count && p_->directive_line_count == input.directive_line_count) {
    bool same = true;
    for (size_t i = 0; same && i < input.token_count; ++i)
      same = p_->tokens[i].kind == p_->next_tokens[i].kind &&
        p_->tokens[i].source.begin == p_->next_tokens[i].source.begin &&
        p_->tokens[i].source.end == p_->next_tokens[i].source.end;
    for (size_t i = 0; same && i < input.directive_line_count; ++i)
      same = p_->directive_lines[i].begin == p_->next_directive_lines[i].begin &&
        p_->directive_lines[i].end == p_->next_directive_lines[i].end;
    if (same) return result::ok;
  }
  auto* bytes = p_->bytes; p_->bytes = p_->next_bytes; p_->next_bytes = bytes;
  auto* tokens = p_->tokens; p_->tokens = p_->next_tokens; p_->next_tokens = tokens;
  auto* lines = p_->directive_lines; p_->directive_lines = p_->next_directive_lines; p_->next_directive_lines = lines;
  p_->source_size = text.size; p_->token_size = input.token_count;
  p_->directive_line_count = input.directive_line_count;
  p_->prepared_source = true; p_->source_unfinished = input.unfinished;
  root.source = {0,text.size}; root.first_token = 0; root.token_count = input.token_count;
  root.incomplete = input.unfinished; root.content_version = ++p_->version_clock;
  // Geometry has fully passed. Quarantine before any raw support can withdraw;
  // C subsequently retires crossed owners and revalidates mapped closed input.
  p_->suspend_descendants(owner);
  p_->reconcile_pending();
  // Raw callbacks borrow the changed root; retire and rebind those tasks.
  // Independent coordinator-owned immutable source/unit facts survive.
  p_->retire_nested_owner(owner);
  p_->invalidate_slot(owner.slot);
  for (size_t i = 0; i < p_->ready_capacity; ++i) ++p_->task(i).issued;
  p_->build_containment(); ++p_->stats.source_revision; ++p_->topology_clock;
  ++p_->frontier_clock; p_->resumed_calls = 0; p_->stats.lexed_bytes += text.size;
  return result::ok;
}
result graph::suspend_effective_unit(region_handle parent, uint64_t identity) noexcept {
  if (!valid() || p_->running || p_->callbacks_running) return result::invalid_argument;
  if (!contains(parent) || !p_->streams || !p_->streams[parent.slot].present)
    return result::invalid_handle;
  for (size_t i = 0; i < p_->region_size; ++i) {
    auto& child = p_->regions[p_->order[i]];
    if (!child.effective_input || p_->parents[child.handle.slot] != parent || child.unit_identity != identity) continue;
    if (!child.input_pending) {
      p_->suspend_descendants(child.handle);
      child.input_pending = true; child.pending_version = ++p_->version_clock;
      ++p_->frontier_clock;
      p_->reconcile_pending();
    }
    p_->withdraw_stream(parent.slot);
    return result::ok;
  }
  return result::invalid_handle;
}
result graph::retire_effective_unit(region_handle parent, uint64_t identity) noexcept {
  if (!valid() || p_->running || p_->callbacks_running) return result::invalid_argument;
  if (!contains(parent) || !p_->streams || !p_->streams[parent.slot].present) return result::invalid_handle;
  for (size_t i = 0; i < p_->region_size; ++i) {
    const auto slot = p_->order[i];
    if (p_->regions[slot].effective_input && p_->parents[slot] == parent &&
        p_->regions[slot].unit_identity == identity) {
      p_->retire_owner(slot); p_->compact_order(); p_->drain_dirty();
      p_->withdraw_stream(parent.slot);
      ++p_->topology_clock; ++p_->frontier_clock;
      return result::ok;
    }
  }
  return result::invalid_handle;
}
result graph::append(text_view text) noexcept {
  return replace(valid() ? p_->source_size : 0, 0, text);
}

result graph::replace(size_t begin, size_t erased, text_view insert) noexcept {
  return replace_input(begin, erased, insert, nullptr);
}
result graph::replace(size_t begin, size_t erased, text_view insert,
                      lexical_input const& input) noexcept {
  return replace_input(begin, erased, insert, &input);
}
result graph::replace_input(size_t begin, size_t erased, text_view insert,
                            lexical_input const* input) noexcept {
  if (!valid() || p_->running || p_->callbacks_running || (insert.size && !insert.data) || begin > p_->source_size ||
      erased > p_->source_size - begin) return result::invalid_argument;
  size_t remain = p_->source_size - erased;
  if (insert.size > p_->config.budget.source_bytes - remain) return result::exhausted;
  // Copy before touching old source, supporting insertion borrowed from source().
  ogi::byte_splice_plan splice{};
  if (!ogi::try_plan_byte_splice({p_->bytes,p_->source_size},begin,erased,
                               {insert.data,insert.size},splice))
    return result::invalid_argument;
  const auto count = splice.size;
  const auto built = ogi::try_build_bytes(p_->next_bytes,p_->config.budget.source_bytes,splice.fragments,3);
  if (!built) return result::invalid_argument;
  const bool same_bytes = equal({p_->bytes, p_->source_size}, {p_->next_bytes, count});
  if (same_bytes && !input && !p_->prepared_source) return result::ok;
  size_t nt{}, nr{};
  bool unfinished{};
  const bool prepared = input != nullptr;
  const size_t line_count = input ? input->directive_line_count : 0;
  if (input) {
    const auto checked = p_->prepare_lexical(count, *input);
    if (checked != result::ok) return checked;
    nt = input->token_count;
    unfinished = input->unfinished;
  } else if (!p_->lex(count, nt, unfinished)) return result::exhausted;
  if (same_bytes && prepared == p_->prepared_source && unfinished == p_->source_unfinished &&
      nt == p_->token_size && line_count == p_->directive_line_count) {
    bool same = true;
    for (size_t i = 0; i < nt && same; ++i) {
      auto const& a = p_->tokens[i];
      auto const& b = p_->next_tokens[i];
      same = a.kind == b.kind && a.source.begin == b.source.begin && a.source.end == b.source.end;
    }
    for (size_t i = 0; i < line_count && same; ++i)
      same = p_->directive_lines[i].begin == p_->next_directive_lines[i].begin &&
             p_->directive_lines[i].end == p_->next_directive_lines[i].end;
    if (same) return result::ok;
  }
  const auto carved = p_->carve(count, nt, unfinished, nr, prepared, line_count);
  if (carved != result::ok) return carved;
  const auto roots = nr;

  // Even identical bytes can carry a changed prepared lexical contract. Such
  // changes replace the source identity rather than retaining stale artifacts.
  size_t inserted = insert.size;
  if (same_bytes || prepared != p_->prepared_source) {
    begin = 0;
    erased = p_->source_size;
    inserted = count;
  }

  auto mapped_span = [&](span old, span& mapped) noexcept {
    mapped = old;
    if (old.end <= begin) return true;
    if (old.begin < begin + erased) return false;
    mapped = {old.begin - erased + inserted, old.end - erased + inserted};
    return true;
  };
  auto same_lines = [&](span old, span fresh) noexcept {
    if (!prepared) return true;
    size_t a{}, b{};
    while (a < p_->directive_line_count && p_->directive_lines[a].end <= old.begin) ++a;
    while (b < line_count && p_->next_directive_lines[b].end <= fresh.begin) ++b;
    while (a < p_->directive_line_count && p_->directive_lines[a].begin < old.end) {
      if (b == line_count || p_->next_directive_lines[b].begin >= fresh.end) return false;
      span mapped{};
      if (!mapped_span(p_->directive_lines[a], mapped) ||
          mapped.begin != p_->next_directive_lines[b].begin ||
          mapped.end != p_->next_directive_lines[b].end) return false;
      ++a; ++b;
    }
    return b == line_count || p_->next_directive_lines[b].begin >= fresh.end;
  };

  for (size_t i = 0; i < p_->config.budget.regions; ++i) p_->regions[i].matched = false;
  // Match the explicit edit mapping, not text hashes (identical repeated regions
  // are distinct owners). A region crossing the edit is retired even if its
  // complete text happens to match another region.
  for (size_t c = 0; c < roots; ++c) {
    auto& fresh = p_->coarse[c];
    for (size_t old = 0; old < p_->region_size; ++old) {
      auto slot = p_->order[old];
      auto& r = p_->regions[slot];
      if ((p_->parents && p_->parents[slot]) || r.matched ||
          r.kind != fresh.kind || r.incomplete != fresh.incomplete ||
          r.structural_error != fresh.structural_error ||
          r.token_count != fresh.token_count) continue;
      span mapped = r.source;
      bool disjoint = false;
      if (r.source.end <= begin) disjoint = true;
      else if (r.source.begin >= begin + erased) {
        mapped.begin = r.source.begin - erased + inserted;
        mapped.end = r.source.end - erased + inserted;
        disjoint = true;
      }
      if (!disjoint || mapped.begin != fresh.source.begin || mapped.end != fresh.source.end)
        continue;
      size_t len = r.source.end - r.source.begin;
      if (len && !equal({p_->bytes + r.source.begin, len}, {p_->next_bytes + fresh.source.begin, len}))
        continue;
      bool same_tokens = true;
      for (size_t t = 0; t < r.token_count; ++t) {
        auto const& old_token = p_->tokens[r.first_token + t];
        auto const& next_token = p_->next_tokens[fresh.first_token + t];
        span token_span{};
        if (old_token.kind != next_token.kind || !mapped_span(old_token.source, token_span) ||
            token_span.begin != next_token.source.begin || token_span.end != next_token.source.end) {
          same_tokens = false; break;
        }
      }
      if (!same_tokens || !same_lines(r.source, fresh.source)) continue;
      fresh.matched_slot = slot;
      r.matched = true;
      break;
    }
  }
  // An unchanged mapped parent retains its actual children, identities and
  // masks. The initial lexical framing deliberately did not carve them again.
  if (p_->parents) for (size_t old = 0; old < p_->region_size; ++old) {
    const auto slot = p_->order[old];
    auto& r = p_->regions[slot];
    const auto parent = p_->parents[slot];
    if (!parent || !p_->contains(parent) || !p_->regions[parent.slot].matched) continue;
    if (nr == p_->config.budget.regions) {
      for (size_t i = 0; i < p_->config.budget.regions; ++i)
        p_->regions[i].matched = p_->regions[i].active;
      return result::exhausted;
    }
    if (r.effective_input) {
      p_->coarse[nr] = {r.source, r.kind, 0, r.token_count, false, slot, false, {}};
      p_->coarse_parents[nr++] = parent;
      r.matched = true;
      continue;
    }
    auto mapped = r.source;
    auto structural = r.structural_source;
    if (r.source.begin >= begin + erased && r.source.end > begin) {
      mapped.begin = mapped.begin - erased + inserted;
      mapped.end = mapped.end - erased + inserted;
      if (structural.end > structural.begin) {
        structural.begin = structural.begin - erased + inserted;
        structural.end = structural.end - erased + inserted;
      }
    }
    size_t first{};
    while (first < nt && p_->next_tokens[first].source.end <= mapped.begin) ++first;
    size_t last = first;
    while (last < nt && p_->next_tokens[last].source.end <= mapped.end) ++last;
    p_->coarse[nr] = {mapped, r.kind, first, last - first, r.incomplete,
                     slot, r.structural_error, structural};
    p_->coarse_parents[nr++] = parent;
    r.matched = true;
  }
  for (size_t i = 0; i < p_->config.budget.regions; ++i) {
    auto& r = p_->regions[i];
    if (!r.active || r.matched) continue;
    p_->retire_owner(uint32_t(i));
  }
  size_t installed{};
  for (size_t c = 0; c < nr; ++c) {
    auto const& fresh = p_->coarse[c];
    uint32_t slot = fresh.matched_slot;
    const auto parent = p_->coarse_parents ? p_->coarse_parents[c] : region_handle{};
    // A changed prefix can retire selected children during invalidation above.
    // Never resurrect them merely because their raw text mapped unchanged.
    if (parent && (!p_->contains(parent) || !p_->regions[slot].active || p_->parents[slot] != parent ||
        (!p_->regions[slot].effective_input && !p_->visibility[parent.slot].present))) continue;
    const bool is_new = slot == __UINT32_MAX__;
    if (is_new) {
      for (size_t i = 0; i < p_->config.budget.regions; ++i)
        if (!p_->regions[i].active) { slot = uint32_t(i); break; }
      if (slot == __UINT32_MAX__) return result::exhausted; // preflight nr guarantees room
      p_->activate(slot, fresh, parent);
    } else {
      // Core diagnostics are absolute; mapped unchanged owners retain facts
      // while their recorded locations move with the explicit source edit.
      auto map_span = [&](span s) noexcept {
        if (p_->regions[slot].effective_input) return s;
        if (s.begin == 0 && s.end == 0) return s;
        if (s.end <= begin) return s;
        if (s.begin >= begin + erased)
          return span{s.begin - erased + inserted, s.end - erased + inserted};
        return span{begin, begin + inserted};
      };
      for (uint32_t ri = 0; ri < p_->rule_size; ++ri) {
        auto& diag = p_->work[p_->wi(slot, ri)].diag;
        diag.source = map_span(diag.source);
        diag.origin = map_span(diag.origin);
      }
      for (size_t ni = 0; ni < p_->config.budget.nested_work_items; ++ni) {
        auto& nested = p_->nested_work[ni];
        if (!nested.active || impl::nested_owner(nested) != p_->regions[slot].handle) continue;
        nested.work.diag.source = map_span(nested.work.diag.source);
        nested.work.diag.origin = map_span(nested.work.diag.origin);
      }
      ++p_->stats.reused_regions;
    }
    auto& r = p_->regions[slot];
    r.active = true;
    r.source = fresh.source;
    r.kind = fresh.kind;
    r.first_token = fresh.first_token;
    r.token_count = fresh.token_count;
    r.incomplete = fresh.incomplete;
    r.structural_error = fresh.structural_error;
    r.structural_source = fresh.structural_source;
    p_->order[installed++] = slot;
  }
  auto* old_bytes = p_->bytes; p_->bytes = p_->next_bytes; p_->next_bytes = old_bytes;
  auto* old_tokens = p_->tokens; p_->tokens = p_->next_tokens; p_->next_tokens = old_tokens;
  auto* old_lines = p_->directive_lines;
  p_->directive_lines = p_->next_directive_lines;
  p_->next_directive_lines = old_lines;
  p_->source_size = count;
  p_->token_size = nt;
  p_->directive_line_count = line_count;
  p_->prepared_source = prepared;
  p_->source_unfinished = unfinished;
  p_->region_size = installed;
  p_->sort_order();
  p_->build_containment();
  ++p_->stats.source_revision;
  ++p_->topology_clock;
  p_->resumed_calls = 0;
  p_->stats.lexed_bytes += count;
  return result::ok;
}

text_view graph::source() const noexcept {
  return valid() ? text_view{p_->bytes, p_->source_size} : text_view{};
}
size_t graph::region_count() const noexcept { return valid() ? p_->region_size : 0; }
region_view graph::region(size_t i) const noexcept {
  if (!valid() || i >= p_->region_size) return {};
  return inspect(p_->regions[p_->order[i]].handle);
}
region_view graph::inspect(region_handle h) const noexcept {
  if (!valid() || !p_->contains(h) || (!p_->pending_region(h.slot) && !p_->input_current(h.slot))) return {};
  auto const& r = p_->regions[h.slot];
  return {h, r.source, r.kind, p_->state(h.slot), r.content_version,
          p_->candidates(h.slot), r.token_count,
          p_->parents ? p_->parents[h.slot] : region_handle{},
          r.effective_input ? input_domain::effective : input_domain::raw,
          r.unit_identity, r.input_ordinal};
}
bool graph::contains(region_handle h) const noexcept {
  return valid() && p_->contains(h);
}
source_visibility_view graph::source_visibility(region_handle h) const noexcept {
  if (!valid() || !p_->available(h) || !p_->visibility ||
      p_->regions[h.slot].kind != region_kind::source_chunk) return {};
  auto const& v = p_->visibility[h.slot];
  if (v.producer < p_->ready_capacity && p_->task(v.producer).input_pending)
    return {p_->task(v.producer).pending_version,false,false,0};
  return {v.version, v.present, v.selected, p_->children(h)};
}
uint64_t graph::topology_revision() const noexcept { return valid() ? p_->topology_clock : 0; }
text_view graph::bytes(region_handle h) const noexcept {
  if (!valid() || !p_->available(h) || p_->regions[h.slot].effective_input) return {};
  auto s = p_->regions[h.slot].source;
  return {p_->bytes + s.begin, s.end - s.begin};
}
token graph::region_token(region_handle h, size_t i) const noexcept {
  if (!valid() || !p_->available(h) || p_->regions[h.slot].effective_input || i >= p_->regions[h.slot].token_count) return {};
  return p_->tokens[p_->regions[h.slot].first_token + i];
}
text_view graph::token_text(token const& t) const noexcept {
  if (!valid() || t.source.begin > t.source.end || t.source.end > p_->source_size) return {};
  return {p_->bytes + t.source.begin, t.source.end - t.source.begin};
}
size_t graph::grammarlet_count(region_handle h) const noexcept {
  return valid() && p_->available(h) && !p_->regions[h.slot].effective_input ? p_->regions[h.slot].grammarlet_count : 0;
}
grammarlet_view graph::grammarlet(region_handle h, size_t index) const noexcept {
  if (!valid() || !p_->available(h) || index >= p_->regions[h.slot].grammarlet_count) return {};
  size_t global = p_->regions[h.slot].first_grammarlet + index;
  auto const& g = p_->grammarlets[global];
  uint64_t mask = p_->config.initial_candidates;
  if (index == 0) mask = p_->candidates(h.slot);
  else for (uint32_t r = 0; r < p_->rule_size; ++r)
    if (p_->applies(h.slot, r) && !p_->work[p_->wi(h.slot,r)].input_pending)
      mask &= p_->nested_masks[global * p_->config.budget.rules + r];
  grammarlet_handle parent = g.parent == __UINT32_MAX__ ? grammarlet_handle{} : grammarlet_handle{h, g.parent};
  return {{h, uint32_t(index)}, parent, g.kind, g.source,
           g.first_token, g.token_count, mask, g.closed};
}
effective_view graph::effective(region_handle h) const noexcept {
  if (!valid() || !p_->contains(h)) return {};
  if (p_->pending_region(h.slot))
    return {{h,p_->regions[h.slot].pending_version},false,0,0,0};
  if (!p_->input_current(h.slot)) return {};
  if (!p_->effective_stride) return {{h, 0}, false, 0, 0};
  const auto& projection = p_->projections[h.slot];
  if (projection.producer < p_->ready_capacity && p_->task(projection.producer).input_pending)
    return {{h,p_->task(projection.producer).pending_version},false,0,0,0};
  return {{h, projection.version}, projection.present,
          projection.token_count, projection.grammarlet_count,
          p_->regions[h.slot].effective_input ? p_->regions[h.slot].byte_extent :
            p_->regions[h.slot].source.end - p_->regions[h.slot].source.begin};
}
effective_stream_view graph::effective_stream(region_handle h) const noexcept {
  if (!valid() || !p_->available(h) || !p_->streams || !p_->streams[h.slot].present) return {};
  auto const& s = p_->streams[h.slot];
  const bool current = s.current && s.producer < p_->ready_capacity &&
    !p_->task(s.producer).dirty && !p_->task(s.producer).input_pending;
  size_t count{};
  for (size_t i = 0; i < p_->config.budget.regions; ++i)
    count += p_->regions[i].active && p_->regions[i].effective_input &&
             p_->parents[i] == h && p_->input_current(uint32_t(i));
  return {h, s.version, s.present, current, current && s.complete, count};
}
size_t graph::effective_unit_count(region_handle parent) const noexcept {
  return effective_stream(parent).unit_count;
}
region_view graph::effective_unit(region_handle parent, size_t ordinal) const noexcept {
  if (!valid() || !p_->available(parent) || !p_->streams || !p_->streams[parent.slot].present) return {};
  size_t current{};
  for (size_t i = 0; i < p_->region_size; ++i) {
    const auto slot = p_->order[i];
    if (p_->regions[slot].effective_input && p_->parents[slot] == parent &&
        p_->input_current(slot) && current++ == ordinal) return inspect(p_->regions[slot].handle);
  }
  return {};
}
fact_reference graph::effective_support(region_handle h) const noexcept {
  return valid() && p_->available(h) && p_->regions[h.slot].effective_input ? p_->regions[h.slot].input_support : fact_reference{};
}
bool graph::current(fact_reference const& ref) const noexcept {
  return valid() && p_->reference_current(ref);
}
bool graph::contains(effective_handle h) const noexcept {
  const auto view = effective(h.owner);
  return view.present && view.handle == h;
}
effective_token graph::effective_token_at(effective_handle h, size_t ordinal) const noexcept {
  if (!contains(h) || ordinal >= p_->projections[h.owner.slot].token_count) return {};
  return p_->effective_tokens[p_->effective_token_base(h.owner.slot) + ordinal];
}
text_view graph::effective_text(effective_handle h, size_t ordinal) const noexcept {
  const auto t = effective_token_at(h, ordinal);
  if (contains(h) && ordinal < p_->projections[h.owner.slot].token_count &&
      p_->regions[h.owner.slot].effective_input) {
    auto const& origin = p_->input_origins[p_->effective_token_base(h.owner.slot) + ordinal];
    if (origin.source_slot != __UINT32_MAX__) {
      if (origin.source_slot >= p_->spelling_count) return {};
      auto const& source = p_->spelling_sources[origin.source_slot];
      if (!p_->reference_current(source.support) || origin.spelling.begin >= origin.spelling.end ||
          origin.spelling.end > source.bytes) return {};
      return {p_->spelling_bytes + source.offset + origin.spelling.begin,
              origin.spelling.end - origin.spelling.begin};
    }
    auto const count = p_->projections[h.owner.slot].byte_count;
    if (t.generated.begin >= t.generated.end || t.generated.end > count) return {};
    return {p_->effective_bytes + size_t(h.owner.slot) * p_->effective_byte_stride + t.generated.begin,
            t.generated.end - t.generated.begin};
  }
  if (!valid() || !p_->available(t.spelling.owner)) return {};
  if (t.generated.end) {
    const auto count = p_->projections[h.owner.slot].byte_count;
    if (t.generated.begin >= t.generated.end || t.generated.end > count) return {};
    return {p_->effective_bytes + size_t(h.owner.slot) * p_->effective_byte_stride + t.generated.begin,
            t.generated.end - t.generated.begin};
  }
  const auto source = bytes(t.spelling.owner);
  if (t.spelling.source.begin >= t.spelling.source.end || t.spelling.source.end > source.size) return {};
  return {source.data + t.spelling.source.begin, t.spelling.source.end - t.spelling.source.begin};
}
effective_origin_view graph::effective_origin(effective_handle h, size_t ordinal) const noexcept {
  if (!contains(h) || !p_->regions[h.owner.slot].effective_input ||
      ordinal >= p_->projections[h.owner.slot].token_count) return {};
  auto const& token = p_->input_origins[p_->effective_token_base(h.owner.slot) + ordinal];
  if (token.source_slot == __UINT32_MAX__)
    return {false, 0, 0, {}, token.origin, p_->regions[h.owner.slot].input_support};
  if (token.source_slot >= p_->spelling_count) return {};
  auto const& source = p_->spelling_sources[token.source_slot];
  return {true, source.identity, source.revision, token.spelling, token.origin, source.support};
}
effective_grammarlet_view graph::effective_grammarlet(effective_handle h, size_t index) const noexcept {
  if (!contains(h) || index >= p_->projections[h.owner.slot].grammarlet_count) return {};
  const auto global = p_->effective_node_base(h.owner.slot) + index;
  const auto& node = p_->effective_nodes[global];
  uint64_t mask = p_->config.initial_candidates;
  for (uint32_t r = 0; r < p_->rule_size; ++r)
    if (p_->applies(h.owner.slot, r) && !p_->work[p_->wi(h.owner.slot,r)].input_pending)
      mask &= p_->effective_masks[global * p_->config.budget.rules + r];
  const auto parent = node.parent == __UINT32_MAX__ ? effective_grammarlet_handle{} :
                      effective_grammarlet_handle{h, node.parent};
  return {{h, uint32_t(index)}, parent, node.kind, node.first_token, node.token_count, mask, true};
}
effective_reader::effective_reader(graph const& owner, effective_view view, uint64_t identity,
                                   fact_reference support) noexcept
    : graph_{&owner}, view_{view}, unit_identity_{identity}, support_{support} {}
effective_reader::~effective_reader() noexcept = default;
effective_view effective_reader::view() const noexcept { return view_; }
input_domain effective_reader::input() const noexcept { return input_domain::effective; }
uint64_t effective_reader::unit_identity() const noexcept { return unit_identity_; }
fact_reference effective_reader::support() const noexcept { return support_; }
bool effective_reader::token_at(size_t ordinal, effective_token& token, text_view& text,
                                 effective_origin_view* origin) const noexcept {
  if (ordinal >= view_.token_count) return false;
  auto const& owner = *graph_->p_;
  const auto at = owner.effective_token_base(view_.handle.owner.slot) + ordinal;
  const auto next_token = owner.effective_tokens[at];
  auto const& source = owner.input_origins[at];
  text_view next_text{};
  effective_origin_view next_origin{};
  if (source.source_slot != __UINT32_MAX__) {
    if (source.source_slot >= owner.spelling_count) return false;
    auto const& backing = owner.spelling_sources[source.source_slot];
    if (source.spelling.begin >= source.spelling.end || source.spelling.end > backing.bytes)
      return false;
    next_text = {owner.spelling_bytes + backing.offset + source.spelling.begin,
                 source.spelling.end - source.spelling.begin};
    next_origin = {true, backing.identity, backing.revision, source.spelling,
                   source.origin, backing.support};
  } else {
    const auto bytes = owner.projections[view_.handle.owner.slot].byte_count;
    if (next_token.generated.begin >= next_token.generated.end || next_token.generated.end > bytes)
      return false;
    next_text = {owner.effective_bytes + size_t(view_.handle.owner.slot) * owner.effective_byte_stride +
                  next_token.generated.begin,
                 next_token.generated.end - next_token.generated.begin};
    next_origin = {false, 0, 0, {}, source.origin, support_};
  }
  token = next_token;
  text = next_text;
  if (origin) *origin = next_origin;
  return true;
}
bool effective_reader::grammarlet_at(size_t index, effective_grammarlet_view& out) const noexcept {
  if (index >= view_.grammarlet_count) return false;
  auto const& owner = *graph_->p_;
  const auto at = owner.effective_node_base(view_.handle.owner.slot) + index;
  auto const& node = owner.effective_nodes[at];
  uint64_t mask = owner.config.initial_candidates;
  for (uint32_t rule = 0; rule < owner.rule_size; ++rule)
    if (owner.applies(view_.handle.owner.slot, rule) &&
        !owner.work[owner.wi(view_.handle.owner.slot,rule)].input_pending)
      mask &= owner.effective_masks[at * owner.config.budget.rules + rule];
  const auto parent = node.parent == __UINT32_MAX__ ? effective_grammarlet_handle{} :
    effective_grammarlet_handle{view_.handle, node.parent};
  out = {{view_.handle, uint32_t(index)}, parent, node.kind, node.first_token, node.token_count, mask, true};
  return true;
}
result graph::visit_effective(effective_handle handle, effective_reader_visitor visitor,
                               void* user) const noexcept {
  if (!valid() || !visitor || p_->running || p_->callbacks_running) return result::invalid_argument;
  const auto view = effective(handle.owner);
  if (!view.present || view.handle != handle) return result::invalid_handle;
  auto const& owner = p_->regions[handle.owner.slot];
  if (!owner.effective_input) return result::invalid_argument;
  // Same joined callback boundary as inspect_live; no separate reader registry.
  struct callback_guard {
    impl& owner;
    explicit callback_guard(impl& value) noexcept : owner{value} { owner.callbacks_running = true; }
    ~callback_guard() { owner.callbacks_running = false; }
  } guard{*p_};
  const effective_reader reader{*this, view, owner.unit_identity, owner.input_support};
  visitor(user, reader);
  return result::ok;
}
fact_view graph::fact(region_handle owner, uint64_t k) const noexcept {
  if (!valid() || (owner && !p_->contains(owner))) return {};
  if (owner && !p_->pending_region(owner.slot) && !p_->input_current(owner.slot)) return {};
  return p_->observe(owner, k);
}
result graph::publish_fact(region_handle owner, uint64_t k, fact_value const& v,
                           fact_domain domain) noexcept {
  if (!valid() || p_->running || p_->callbacks_running) return result::invalid_argument;
  if (owner && !p_->available(owner)) return result::invalid_handle;
  return p_->put(owner, k, v, domain, impl::no_work);
}
result graph::erase_fact(region_handle owner, uint64_t k) noexcept {
  if (!valid() || p_->running || p_->callbacks_running) return result::invalid_argument;
  if (owner && !p_->available(owner)) return result::invalid_handle;
  auto* f = p_->find(owner, k);
  if (f && f->present) {
    f->present = false;
    f->version = ++p_->version_clock;
    --p_->stats.live_facts;
    p_->changed(owner, k);
  }
  return result::ok;
}
result graph::invalidate(region_handle h) noexcept {
  if (!valid() || p_->running || p_->callbacks_running) return result::invalid_argument;
  if (!p_->available(h)) return result::invalid_handle;
  p_->retire_nested_owner(h);
  if (p_->streams && p_->streams[h.slot].present) {
    for (size_t i = 0; i < p_->config.budget.regions; ++i)
      if (p_->regions[i].active && p_->parents[i] == h) p_->retire_owner(uint32_t(i));
    p_->compact_order();
    p_->streams[h.slot] = {};
    p_->release_unused_spelling();
    ++p_->topology_clock;
  }
  p_->regions[h.slot].content_version = ++p_->version_clock;
  ++p_->stats.invalidated_regions;
  p_->invalidate_spelling_owner(h);
  p_->invalidate_slot(h.slot);
  return result::ok;
}
result graph::enqueue(uint32_t ri, region_handle h) noexcept {
  if (!valid() || p_->running || p_->callbacks_running) return result::invalid_argument;
  if (!p_->available(h)) return result::invalid_handle;
  if (ri >= p_->rule_size) return result::invalid_argument;
  p_->queue(p_->wi(h.slot, ri));
  return result::ok;
}

result graph::refresh(uint32_t ri, region_handle h) noexcept {
  if (!valid() || p_->running || p_->callbacks_running) return result::invalid_argument;
  if (!p_->available(h)) return result::invalid_handle;
  if (ri >= p_->rule_size || !p_->applies(h.slot, ri)) return result::invalid_argument;
  p_->work[p_->wi(h.slot, ri)].dirty = true;
  p_->drain_dirty();
  return result::ok;
}

bool graph::contains_nested(nested_work_handle h) const noexcept {
  return valid() && p_->contains(h) &&
    !p_->nested_work[h.slot].work.input_pending &&
    p_->input_current(impl::nested_owner(p_->nested_work[h.slot]).slot);
}
nested_work_view graph::inspect_nested(nested_work_handle h) const noexcept {
  if (!valid() || !p_->contains(h)) return {};
  auto const& n = p_->nested_work[h.slot];
  return {h, impl::nested_owner(n), n.binding.target, impl::nested_selector(n),
          n.epoch, n.calls, n.work.issued, n.work.committed,
          n.work.queued || n.work.input_pending ? availability::pending : n.work.state, n.work.queued,
          n.subject_kind, n.raw.input_key};
}
fact_view graph::nested_fact(nested_work_handle h, uint64_t k) const noexcept {
  return valid() && p_->contains(h) ? p_->observe(impl::address(h), k, true) : fact_view{};
}
diagnostic graph::nested_diagnostic(nested_work_handle h) const noexcept {
  return contains(h) && p_->nested_work[h.slot].work.state == availability::error ?
    p_->nested_work[h.slot].work.diag : diagnostic{};
}
result graph::bind_nested(nested_rule const& rule, nested_binding const& binding,
                          nested_work_handle& out) noexcept {
  if (!valid() || p_->running || p_->callbacks_running || !rule.apply ||
      unsigned(rule.isolation) > unsigned(nested_isolation::private_staging))
    return result::invalid_argument;
  if (!contains(binding.target.projection) ||
      effective_grammarlet(binding.target.projection, binding.target.index).handle != binding.target)
    return result::invalid_handle;
  size_t vacant = p_->config.budget.nested_work_items;
  for (size_t i = 0; i < p_->config.budget.nested_work_items; ++i) {
    auto const& n = p_->nested_work[i];
    if (!n.active) {
      if (vacant == p_->config.budget.nested_work_items && n.handle.generation != __UINT32_MAX__)
        vacant = i;
      continue;
    }
    if (n.subject_kind != nested_subject_kind::effective ||
        n.binding.target != binding.target || n.binding.selector != binding.selector ||
        n.rule.key != rule.key) continue;
    if (n.rule.apply != rule.apply || n.rule.user != rule.user || n.rule.isolation != rule.isolation)
      return result::invalid_argument;
    out = n.handle;
    return result::ok;
  }
  if (vacant == p_->config.budget.nested_work_items) return result::exhausted;
  auto& n = p_->nested_work[vacant];
  const auto generation = n.handle.generation + 1;
  n = {};
  n.handle = {uint32_t(vacant), generation};
  n.binding = binding;
  n.rule = rule;
  n.owner_content = p_->regions[binding.target.projection.owner.slot].content_version;
  n.epoch = ++p_->version_clock;
  n.active = true;
  ++p_->stats.nested_work_live;
  if (p_->stats.nested_work_peak < p_->stats.nested_work_live)
    p_->stats.nested_work_peak = p_->stats.nested_work_live;
  p_->queue(p_->work_capacity + vacant);
  out = n.handle;
  return result::ok;
}
result graph::bind_raw_nested(nested_rule const& rule, raw_nested_binding const& binding,
                          nested_work_handle& out) noexcept {
  if (!valid() || p_->running || p_->callbacks_running || !rule.apply ||
      unsigned(rule.isolation) > unsigned(nested_isolation::private_staging))
    return result::invalid_argument;
  if (!p_->available(binding.owner) || p_->regions[binding.owner.slot].effective_input)
    return result::invalid_handle;
  size_t vacant = p_->config.budget.nested_work_items;
  for (size_t i = 0; i < p_->config.budget.nested_work_items; ++i) {
    auto const& n = p_->nested_work[i];
    if (!n.active) {
      if (vacant == p_->config.budget.nested_work_items && n.handle.generation != __UINT32_MAX__)
        vacant = i;
      continue;
    }
    if (n.subject_kind != nested_subject_kind::raw || n.raw.owner != binding.owner ||
        n.raw.input_key != binding.input_key || n.raw.selector != binding.selector || n.rule.key != rule.key)
      continue;
    if (n.rule.apply != rule.apply || n.rule.user != rule.user || n.rule.isolation != rule.isolation)
      return result::invalid_argument;
    out = n.handle;
    return result::ok;
  }
  if (vacant == p_->config.budget.nested_work_items) return result::exhausted;
  auto& n = p_->nested_work[vacant];
  const auto generation = n.handle.generation + 1;
  n = {};
  n.handle = {uint32_t(vacant), generation};
  n.subject_kind = nested_subject_kind::raw;
  n.raw = binding;
  n.rule = rule;
  n.owner_content = p_->regions[binding.owner.slot].content_version;
  n.epoch = ++p_->version_clock;
  n.active = true;
  ++p_->stats.nested_work_live;
  if (p_->stats.nested_work_peak < p_->stats.nested_work_live)
    p_->stats.nested_work_peak = p_->stats.nested_work_live;
  p_->queue(p_->work_capacity + vacant);
  out = n.handle;
  return result::ok;
}
result graph::enqueue(nested_work_handle h) noexcept {
  if (!valid() || p_->running || p_->callbacks_running) return result::invalid_argument;
  if (!contains(h)) return result::invalid_handle;
  p_->queue(p_->work_capacity + h.slot);
  return result::ok;
}
result graph::refresh(nested_work_handle h) noexcept {
  if (!valid() || p_->running || p_->callbacks_running) return result::invalid_argument;
  if (!contains(h)) return result::invalid_handle;
  p_->nested_work[h.slot].work.dirty = true;
  p_->drain_dirty();
  return result::ok;
}
result graph::retire(nested_work_handle h) noexcept {
  if (!valid() || p_->running || p_->callbacks_running) return result::invalid_argument;
  // Retirement releases a live callback lifetime even while its input is
  // quarantined. It neither consumes that input nor restores any authority.
  if (!p_->contains(h)) return result::invalid_handle;
  p_->retire_nested_slot(h.slot);
  return result::ok;
}
result graph::prepare(nested_work_handle h, nested_delta& out) noexcept {
  if (!valid() || p_->running || p_->callbacks_running) return result::invalid_argument;
  if (!contains(h)) return result::invalid_handle;
  if (p_->pending_owner(impl::nested_owner(p_->nested_work[h.slot]))) return result::invalid_argument;
  // Manual nested work shares the joined operation's allowance. Charge every
  // started callback, including an exhausted/invalid publication, only once.
  if (p_->resumed_calls >= p_->config.budget.work_steps) return result::work_limit;
  ++p_->resumed_calls;
  auto& n = p_->nested_work[h.slot];
  nested_delta staged;
  staged.subject_ = h;
  staged.epoch_ = n.epoch;
  auto& d = staged.value_;
  d.nested_subject_ = true;
  d.subject_ = impl::nested_owner(n);
  d.content_version_ = n.owner_content;
  d.source_revision_ = p_->stats.source_revision;
  d.captured_clock_ = p_->version_clock;
  d.subject_source_ = p_->regions[d.subject_.slot].source;
  d.ticket_ = ++n.work.issued;
  d.rule_ = __UINT32_MAX__;
  d.candidates_ = p_->config.initial_candidates;
  n.work.queued = false;
  ++n.calls;
  ++p_->frontier_clock;
  context ctx{*this, d, h};
  if (n.subject_kind == nested_subject_kind::raw) (void)ctx.read(n.raw.owner, n.raw.input_key);
  p_->callbacks_running = true;
  n.rule.apply(ctx, d, n.rule.user);
  p_->callbacks_running = false;
  ++p_->stats.rule_calls;
  ++p_->stats.nested_rule_calls;
  if (d.overflow_) return result::exhausted;
  out = staged;
  return result::ok;
}

result graph::commit_nested(nested_delta const& prepared) noexcept {
  if (!valid() || p_->callbacks_running) return result::invalid_argument;
  auto reject = [&]() { ++p_->stats.stale_rejected; return result::stale; };
  if (!contains(prepared.subject_)) return reject();
  auto& n = p_->nested_work[prepared.subject_.slot];
  auto& w = n.work;
  auto const& d = prepared.value_;
  if (d.ticket_ && d.ticket_ <= w.committed) {
    ++p_->stats.duplicate_rejected;
    return result::duplicate;
  }
  if (!d.nested_subject_ || !d.ticket_ || d.ticket_ != w.issued ||
      prepared.epoch_ != n.epoch || d.subject_ != impl::nested_owner(n) ||
      d.content_version_ != n.owner_content) return reject();
  if (d.overflow_) return result::exhausted;
  if (d.invalid_ || d.project_ || d.carve_ || d.publish_units_ || d.nested_count_ ||
      d.candidates_ != p_->config.initial_candidates) return result::invalid_argument;
  if (d.effective_read_ && d.effective_read_version_ != effective(d.subject_).handle.version)
    return reject();
  for (size_t i = 0; i < d.read_count_; ++i) {
    auto const& r = d.reads_[i];
    const bool alive = r.nested_owner ? contains(nested_work_handle{r.owner.slot,r.owner.generation}) :
      (!r.owner || contains(r.owner));
    if (alive != r.owner_alive || p_->observe(r.owner,r.key,r.nested_owner).version != r.version)
      return reject();
  }
  diagnostic diag = d.diagnostic_;
  if (d.state_ == availability::error && d.source_revision_ != p_->stats.source_revision) {
    auto const current = p_->regions[d.subject_.slot].source;
    span* locations[]{&diag.source, &diag.origin};
    for (auto* location : locations) {
      if (!location->begin && !location->end) continue;
      if (location->begin < d.subject_source_.begin || location->end > d.subject_source_.end) return reject();
      *location = {current.begin + location->begin - d.subject_source_.begin,
                   current.begin + location->end - d.subject_source_.begin};
    }
  }
  const auto owner = impl::address(prepared.subject_);
  const auto producer = p_->work_capacity + prepared.subject_.slot;
  size_t missing{}, vacant{};
  for (size_t i = 0; i < p_->config.budget.facts; ++i) vacant += !p_->facts[i].occupied;
  for (size_t i = 0; i < d.output_count_; ++i) {
    if (unsigned(d.outputs_[i].domain) > unsigned(fact_domain::semantic)) return result::invalid_argument;
    const auto* f = p_->find(owner,d.outputs_[i].key,true);
    if (!f) ++missing;
    else if (f->present && f->producer != producer) return result::invalid_argument;
  }
  if (missing > vacant) return result::exhausted;
  // Blocked progress facts are permitted; omitted completed artifacts retire in
  // the same transaction. No reader can observe half of this replacement.
  const bool draining = p_->processing_dirty;
  p_->processing_dirty = true;
  w.committed = d.ticket_;
  w.read_count = d.read_count_;
  for (size_t i = 0; i < d.read_count_; ++i) {
    auto const& observed = d.reads_[i];
    w.reads[i] = {observed.owner, observed.key, observed.nested_owner,
      p_->pending_fact(observed.owner, observed.key, observed.nested_owner)};
  }
  w.effective_read = d.effective_read_;
  w.effective_version = d.effective_read_version_;
  w.state = d.state_;
  w.diag = diag;
  for (size_t i = 0; i < p_->config.budget.facts; ++i) {
    auto& f = p_->facts[i];
    if (!f.occupied || !f.present || f.producer != producer) continue;
    bool retained{};
    for (size_t j = 0; j < d.output_count_; ++j) retained |= d.outputs_[j].key == f.key;
    if (!retained) {
      f.present = false; f.version = ++p_->version_clock; --p_->stats.live_facts;
      p_->changed(f.owner,f.key,true);
    }
  }
  for (size_t i = 0; i < d.output_count_; ++i) {
    auto const& o = d.outputs_[i];
    const auto published = p_->put(owner,o.key,o.value,o.domain,producer,true);
    if (published != result::ok) { p_->processing_dirty = draining; return published; }
  }
  ++p_->stats.committed;
  if (d.state_ == availability::blocked) ++p_->stats.blocked;
  ++p_->frontier_clock;
  p_->processing_dirty = draining;
  p_->drain_dirty();
  return result::ok;
}

result graph::prepare(uint32_t ri, region_handle h, delta& out) noexcept {
  if (!valid() || p_->running || p_->callbacks_running) return result::invalid_argument;
  if (!p_->available(h)) return result::invalid_handle;
  if (ri >= p_->rule_size || !p_->applies(h.slot, ri)) return result::invalid_argument;
  size_t wi = p_->wi(h.slot, ri);
  auto& w = p_->work[wi];
  if (w.input_pending) return result::invalid_handle;
  out = {};
  out.subject_ = h;
  out.content_version_ = p_->regions[h.slot].content_version;
  out.source_revision_ = p_->stats.source_revision;
  out.captured_clock_ = p_->version_clock;
  out.subject_source_ = p_->regions[h.slot].source;
  out.ticket_ = ++w.issued;
  ++p_->frontier_clock;
  out.rule_ = ri;
  out.candidates_ = w.candidates;
  w.queued = false;
  context ctx{*this, out};
  p_->callbacks_running = true;
  p_->rules[ri].apply(ctx, out, p_->rules[ri].user);
  p_->callbacks_running = false;
  ogi::atomic_fetch_add(&p_->stats.rule_calls, uint64_t{1}, ogi::memory_order::relaxed);
  return out.overflow_ ? result::exhausted : result::ok;
}

result graph::commit(delta const& d) noexcept {
  if (!valid() || p_->callbacks_running || d.nested_subject_) return result::invalid_argument;
  auto reject = [&]() { ++p_->stats.stale_rejected; return result::stale; };
  if (!p_->available(d.subject_) || d.rule_ >= p_->rule_size) return reject();
  size_t wi = p_->wi(d.subject_.slot, d.rule_);
  auto& w = p_->work[wi];
  if (w.input_pending) return reject();
  if (d.ticket_ != 0 && d.ticket_ <= w.committed) {
    ++p_->stats.duplicate_rejected;
    return result::duplicate;
  }
  if (d.ticket_ == 0 || d.ticket_ != w.issued ||
      d.content_version_ != p_->regions[d.subject_.slot].content_version) return reject();
  // Do this BEFORE touching a borrowed staging pointer. Even an unrelated edit
  // can retire/move a spelling owner or invalidate producer-owned staging.
  if ((d.project_ || d.carve_ || d.publish_units_) &&
      d.source_revision_ != p_->stats.source_revision) return reject();
  if (d.overflow_) return result::exhausted;
  if (d.invalid_) return result::invalid_argument;
  if (p_->regions[d.subject_.slot].effective_input && (d.project_ || d.carve_))
    return result::invalid_argument;
  diagnostic mapped_diag = d.diagnostic_;
  if (d.state_ == availability::error && d.source_revision_ != p_->stats.source_revision) {
    auto current = p_->regions[d.subject_.slot].source;
    auto map = [&](span& s) noexcept {
      if (s.begin == 0 && s.end == 0) return true;
      if (s.begin < d.subject_source_.begin || s.end > d.subject_source_.end) return false;
      s = {current.begin + s.begin - d.subject_source_.begin,
           current.begin + s.end - d.subject_source_.begin};
      return true;
    };
    // Subject-local spans can be mapped exactly. An external expansion origin
    // without a captured mapping is conservatively stale, never mislocated.
    if (!map(mapped_diag.source) || !map(mapped_diag.origin)) return reject();
  }
  const auto projection = effective(d.subject_);
  if (d.effective_read_ && projection.handle.version != d.effective_read_version_) return reject();
  for (size_t i = 0; i < d.nested_count_; ++i) {
    const auto& nested = d.nested_[i];
    if (nested.effective_version) {
      if (d.project_) return result::invalid_argument;
      if (!projection.present || nested.effective_version != projection.handle.version) return reject();
      if (nested.index >= projection.grammarlet_count) return result::invalid_argument;
    } else if (nested.index >= grammarlet_count(d.subject_)) return result::invalid_argument;
  }
  for (size_t i = 0; i < d.read_count_; ++i) {
    auto const& obs = d.reads_[i];
    bool owner_alive = obs.nested_owner ? contains(nested_work_handle{obs.owner.slot,obs.owner.generation}) :
      (!obs.owner || contains(obs.owner));
    if (owner_alive != obs.owner_alive ||
        p_->observe(obs.owner, obs.key, obs.nested_owner).version != obs.version)
      return reject();
  }
  size_t child_count{};
  if (d.carve_) {
    const auto checked = p_->preflight_visibility(d, wi, child_count);
    if (checked != result::ok) return checked;
  }
  if (d.publish_units_) {
    const auto checked = p_->preflight_units(d, wi);
    if (checked == result::stale) return reject();
    if (checked != result::ok) return checked;
  }
  // Preflight every key/slot before retiring or publishing any output.
  size_t missing = 0, vacant = 0;
  for (size_t i = 0; i < p_->config.budget.facts; ++i) {
    auto const& f = p_->facts[i];
    if (!f.occupied) ++vacant;
    else if (!f.nested_owner && d.carve_ && !p_->same_visibility(d, wi) && p_->contains(f.owner) &&
             p_->parents[f.owner.slot] == d.subject_) ++vacant;
    else if (d.publish_units_) {
      auto owner = f.owner;
      if (f.nested_owner) {
        const nested_work_handle nested{owner.slot,owner.generation};
        owner = p_->contains(nested) ? impl::nested_owner(p_->nested_work[nested.slot]) : region_handle{};
      }
      if (p_->contains(owner) && p_->retired_by_units(owner.slot,d.subject_,d.units_)) ++vacant;
    }
  }
  for (size_t i = 0; i < d.output_count_; ++i) {
    auto* f = p_->find(d.subject_, d.outputs_[i].key);
    if (!f) ++missing;
    else if (f->present && f->producer != wi) return result::invalid_argument;
  }
  if (missing > vacant) return result::exhausted;
  if (d.project_) {
    const auto checked = p_->preflight_projection(d, wi);
    if (checked == result::stale) return reject();
    if (checked != result::ok) return checked;
  }

  // A projection replacement/withdrawal and its ordinary facts are ONE
  // transaction. Collect dirty readers now, retire/wake them only after every
  // output has published. In particular a self-reader cannot interrupt copying.
  const bool projection_transaction = d.project_ ||
    (p_->effective_stride && p_->projections[d.subject_.slot].present &&
     p_->projections[d.subject_.slot].producer == wi);
  const bool visibility_transaction = d.carve_ ||
    (p_->visibility && p_->visibility[d.subject_.slot].present &&
     p_->visibility[d.subject_.slot].producer == wi);
  const bool units_transaction = d.publish_units_ ||
    (p_->streams && p_->streams[d.subject_.slot].present &&
     p_->streams[d.subject_.slot].producer == wi);
  const bool transaction = projection_transaction || visibility_transaction || units_transaction;
  const bool previously_draining = p_->processing_dirty;
  if (transaction) p_->processing_dirty = true;

  w.committed = d.ticket_;
  w.read_count = d.read_count_;
  for (size_t i = 0; i < d.read_count_; ++i) {
    auto const& observed = d.reads_[i];
    w.reads[i] = {observed.owner, observed.key, observed.nested_owner,
      p_->pending_fact(observed.owner, observed.key, observed.nested_owner)};
  }
  w.effective_read = d.effective_read_;
  w.effective_version = d.effective_read_version_;
  w.state = d.state_;
  w.candidates &= d.candidates_;
  for (size_t i = 0; i < d.nested_count_; ++i) {
    auto const& nested = d.nested_[i];
    if (nested.effective_version) {
      const auto global = p_->effective_node_base(d.subject_.slot) + nested.index;
      p_->effective_masks[global * p_->config.budget.rules + d.rule_] &= nested.candidates;
    } else {
      size_t global = p_->regions[d.subject_.slot].first_grammarlet + nested.index;
      p_->nested_masks[global * p_->config.budget.rules + d.rule_] &= nested.candidates;
    }
  }
  w.diag = mapped_diag;
  if (d.project_) p_->install_projection(d, wi);
  else if (projection_transaction) p_->retire_projection(d.subject_.slot);
  if (d.carve_) p_->install_visibility(d, wi, child_count);
  else if (visibility_transaction) p_->retire_visibility(d.subject_.slot);
  if (d.publish_units_) p_->install_units(d, wi);
  else if (units_transaction) {
    p_->withdraw_stream(d.subject_.slot);
  }
  // An omitted formerly produced fact is retired, never left executable.
  for (size_t f = 0; f < p_->config.budget.facts; ++f) {
    auto& rec = p_->facts[f];
    if (!rec.occupied || !rec.present || rec.producer != wi) continue;
    bool retained = false;
    for (size_t o = 0; o < d.output_count_; ++o) retained |= d.outputs_[o].key == rec.key;
    if (!retained) {
      rec.present = false;
      rec.version = ++p_->version_clock;
      --p_->stats.live_facts;
      p_->changed(rec.owner, rec.key);
    }
  }
  for (size_t i = 0; i < d.output_count_; ++i) {
    auto const& o = d.outputs_[i];
    auto r = p_->put(d.subject_, o.key, o.value, o.domain, wi);
    if (r != result::ok) {
      if (transaction) p_->processing_dirty = previously_draining;
      return r; // capacity and producer conflicts preflighted
    }
  }
  ++p_->stats.committed;
  ++p_->frontier_clock;
  if (d.state_ == availability::blocked) ++p_->stats.blocked;
  if (transaction) {
    p_->processing_dirty = previously_draining;
    p_->drain_dirty();
  }
  return result::ok;
}

run_report graph::run(size_t workers) noexcept {
  return run_internal(workers, 0, nullptr);
}
run_report graph::run_joined(size_t workers, size_t maximum_rounds,
                             run_checkpoint& out) noexcept {
  out = {};
  if (!maximum_rounds) { run_report r; r.status = result::invalid_argument; return r; }
  return run_internal(workers, maximum_rounds, &out);
}
run_report graph::resume_joined(run_checkpoint const& checkpoint, size_t workers,
                                size_t maximum_rounds, run_checkpoint& out) noexcept {
  const auto saved = checkpoint;
  out = {};
  run_report r;
  if (!valid() || !maximum_rounds || p_->running || p_->callbacks_running) {
    r.status = result::invalid_argument;
    return r;
  }
  if (!saved || saved.incarnation_ != p_->incarnation ||
      saved.source_ != p_->stats.source_revision || saved.topology_ != p_->topology_clock ||
      saved.facts_ != p_->version_clock || saved.frontier_ != p_->frontier_clock) {
    ++p_->stats.stale_rejected;
    r.status = result::stale;
    return r;
  }
  return run_internal(workers, maximum_rounds, &out);
}
run_report graph::run_internal(size_t workers, size_t maximum_rounds,
                               run_checkpoint* checkpoint) noexcept {
  run_report report;
  if (!valid() || workers == 0 || workers > 32 || p_->running || p_->callbacks_running) {
    report.status = result::invalid_argument;
    if (valid() && !p_->running && !p_->callbacks_running) {
      p_->resumed_calls = 0;
      ++p_->frontier_clock;
    }
    return report;
  }
  struct joined_guard {
    impl& value;
    ~joined_guard() { value.running = value.callbacks_running = false; }
  } guard{*p_};
  p_->running = true;
  ogi::thread_attr worker_attributes;
  if (p_->config.worker_stack_bytes &&
      !worker_attributes.set_stack_size<ogi::capi::expected_policy>(p_->config.worker_stack_bytes)) {
    report.status = result::invalid_argument;
    p_->resumed_calls = 0;
    ++p_->frontier_clock;
    return report;
  }
  auto save = [&]() noexcept {
    if (!checkpoint) return;
    checkpoint->incarnation_ = p_->incarnation;
    checkpoint->source_ = p_->stats.source_revision;
    checkpoint->topology_ = p_->topology_clock;
    checkpoint->facts_ = p_->version_clock;
    checkpoint->frontier_ = p_->frontier_clock;
    report.paused = true;
  };
  size_t used = p_->resumed_calls;
  for (;;) {
    const auto before_topology = p_->topology_clock;
    size_t n = 0;
    // One legacy callback excludes ALL children of its owner. Otherwise select
    // source/selector/key ordered children; serial children exclude private ones.
    for (size_t region_i = 0; region_i < p_->region_size; ++region_i) {
      const auto slot = p_->order[region_i];
      if (p_->pending_region(slot)) continue;
      bool legacy{};
      for (uint32_t r = 0; r < p_->rule_size; ++r) {
        const auto i = p_->wi(slot, r);
        if (p_->work[i].queued && !p_->work[i].input_pending) { p_->ready[n++] = i; legacy = true; break; }
      }
      if (legacy) continue;
      const auto first = n;
      auto before = [&](size_t a, size_t b) noexcept {
        auto const& x = p_->nested_work[a - p_->work_capacity];
        auto const& y = p_->nested_work[b - p_->work_capacity];
        return impl::nested_before(x, y);
      };
      for (size_t k = 0; k < p_->config.budget.nested_work_items; ++k) {
        auto const& child = p_->nested_work[k];
        if (!p_->contains(child.handle) || child.work.input_pending || !child.work.queued ||
            impl::nested_owner(child) != p_->regions[slot].handle) continue;
        const auto i = p_->work_capacity + k;
        size_t at = n;
        while (at > first && before(i, p_->ready[at - 1])) {
          p_->ready[at] = p_->ready[at - 1]; --at;
        }
        p_->ready[at] = i;
        ++n;
      }
      if (n == first) continue;
      if (p_->nested_work[p_->ready[first] - p_->work_capacity].rule.isolation ==
          nested_isolation::owner_serial) n = first + 1;
      else {
        size_t keep = first;
        for (size_t j = first; j < n; ++j)
          if (p_->nested_work[p_->ready[j] - p_->work_capacity].rule.isolation ==
              nested_isolation::private_staging) p_->ready[keep++] = p_->ready[j];
        n = keep;
      }
    }
    if (!n) break;
    if (used > p_->config.budget.work_steps || n > p_->config.budget.work_steps - used) {
      report.status = result::work_limit;
      p_->resumed_calls = 0;
      ++p_->frontier_clock;
      return report;
    }
    const size_t count = workers < n ? workers : n;
    // Every ticket/read-only inspection field is frozen before workers start.
    for (size_t j = 0; j < n; ++j) {
      const auto i = p_->ready[j];
      auto& w = p_->task(i);
      auto& d = p_->prepared(j);
      d = {};
      const auto slot = p_->task_owner(i);
      d.subject_ = p_->regions[slot].handle;
      d.content_version_ = p_->regions[slot].content_version;
      d.source_revision_ = p_->stats.source_revision;
      d.captured_clock_ = p_->version_clock;
      d.subject_source_ = p_->regions[slot].source;
      d.ticket_ = ++w.issued;
      d.candidates_ = w.candidates;
      w.queued = false;
      ++p_->frontier_clock;
      if (i < p_->work_capacity) d.rule_ = uint32_t(i % p_->config.budget.rules);
      else {
        auto& child = p_->nested_work[i - p_->work_capacity];
        d.nested_subject_ = true;
        d.rule_ = __UINT32_MAX__;
        d.candidates_ = p_->config.initial_candidates;
        p_->nested_publications[j] = {child.handle, child.epoch};
        ++child.calls;
      }
    }
    auto prepare_partition = [&](size_t part) noexcept {
      for (size_t j = part; j < n; j += count) {
        const auto i = p_->ready[j];
        auto& d = p_->prepared(j);
        if (i < p_->work_capacity) {
          auto const& rule = p_->rules[d.rule_];
          context ctx{*this, d};
          rule.apply(ctx, d, rule.user);
        } else {
          auto const& child = p_->nested_work[i - p_->work_capacity];
          context ctx{*this, d, p_->nested_publications[j].handle};
          if (child.subject_kind == nested_subject_kind::raw)
            (void)ctx.read(child.raw.owner, child.raw.input_key);
          child.rule.apply(ctx, d, child.rule.user);
          ogi::atomic_fetch_add(&p_->stats.nested_rule_calls, uint64_t{1}, ogi::memory_order::relaxed);
        }
        ogi::atomic_fetch_add(&p_->stats.rule_calls, uint64_t{1}, ogi::memory_order::relaxed);
      }
    };
    p_->callbacks_running = true;
    ogi::thread threads[31];
    for (size_t w = 1; w < count; ++w) {
      if (p_->config.worker_stack_bytes)
        threads[w - 1] = ogi::thread{worker_attributes, [&, w]() noexcept { prepare_partition(w); }};
      else threads[w - 1] = ogi::thread{[&, w]() noexcept { prepare_partition(w); }};
    }
    prepare_partition(0);
    for (size_t w = 1; w < count; ++w) threads[w - 1].join();
    p_->callbacks_running = false;
    report.calls += n;
    used += n;
    ++report.rounds;
    for (size_t j = 0; j < n; ++j) {
      const auto i = p_->ready[j];
      result committed;
      if (i < p_->work_capacity) committed = commit(p_->prepared(j));
      else {
        nested_delta d;
        d.value_ = p_->prepared(j);
        d.subject_ = p_->nested_publications[j].handle;
        d.epoch_ = p_->nested_publications[j].epoch;
        committed = commit(d);
      }
      if (committed == result::stale) p_->queue(i);
      else if (committed != result::ok && committed != result::duplicate) {
        report.status = committed;
        p_->resumed_calls = 0;
        ++p_->frontier_clock;
        return report;
      }
    }
    if (p_->topology_clock != before_topology) {
      p_->resumed_calls = used;
      report.topology_changed = true;
      save();
      return report;
    }
    if (checkpoint && report.rounds == maximum_rounds) {
      // Even an empty queue is a coordinator boundary: source-derived children
      // may be bound now and must inherit the work already spent. A subsequent
      // empty resume settles without starting callbacks and resets credit.
      p_->resumed_calls = used;
      save();
      return report;
    }
  }
  p_->resumed_calls = 0;
  for (size_t i = 0; i < p_->region_size; ++i) {
    const auto state = p_->state(p_->order[i]);
    report.blocked += state == availability::blocked;
    report.errors += state == availability::error;
  }
  return report;
}

diagnostic graph::region_diagnostic(region_handle h) const noexcept {
  if (!valid() || !p_->available(h)) return {};
  if (p_->regions[h.slot].structural_error) {
    diagnostic out{};
    out.source = p_->regions[h.slot].structural_source;
    constexpr char message[] = "mismatched or unexpected closing delimiter";
    ogi::span<char>{out.message, sizeof(out.message)}.copy_from(
        ogi::span<const char>{message, sizeof(message)});
    return out;
  }
  for (uint32_t r = 0; r < p_->rule_size; ++r) {
    auto const& w = p_->work[p_->wi(h.slot, r)];
    if (!w.input_pending && w.state == availability::error) return w.diag;
  }
  size_t first = p_->config.budget.nested_work_items;
  for (size_t i = 0; i < p_->config.budget.nested_work_items; ++i) {
    auto const& n = p_->nested_work[i];
    if (!n.active || n.work.input_pending || impl::nested_owner(n) != h ||
        n.work.state != availability::error) continue;
    if (first == p_->config.budget.nested_work_items) { first = i; continue; }
    auto const& prior = p_->nested_work[first];
    if (impl::nested_before(n, prior)) first = i;
  }
  if (first != p_->config.budget.nested_work_items) return p_->nested_work[first].work.diag;
  return {};
}
statistics graph::counters() const noexcept { return valid() ? p_->stats : statistics{}; }
uint64_t graph::source_revision() const noexcept { return valid() ? p_->stats.source_revision : 0; }
inspection_report graph::inspect_live(inspection_sink const& sink,
                                      inspection_limits const& limits) const noexcept {
  inspection_report report{};
  if(!valid())return report;
  if(p_->running||p_->callbacks_running) {
    report.status=inspection_status::busy;return report;
  }
  report.source_revision=p_->stats.source_revision;
  report.topology_revision=p_->topology_clock;
  report.counters=p_->stats;
  // Existing mutation/preparation/commit guards already reject callbacks.
  // Use that same boundary rather than a second public access protocol.
  struct callback_guard {
    impl& owner;
    explicit callback_guard(impl& value) noexcept:owner{value}{owner.callbacks_running=true;}
    ~callback_guard(){owner.callbacks_running=false;}
  } guard{*p_};
  report.status=inspection_status::complete;
  const auto offer=[&](uint64_t& kind) noexcept {
    if(report.records==limits.maximum_records) {
      report.status=inspection_status::record_limit;return false;
    }
    ++report.records;++kind;return true;
  };
  const auto stopped=[&]() noexcept {
    report.status=inspection_status::sink_stopped;return false;
  };
  const auto work_identity=[&](size_t index,inspection_work_identity& out) noexcept {
    if(index>=p_->ready_capacity)return false;
    if(index<p_->work_capacity) {
      const auto slot=uint32_t(index/p_->config.budget.rules);
      const auto rule=uint32_t(index%p_->config.budget.rules);
      if(rule>=p_->rule_size||!p_->applies(slot,rule))return false;
      out.kind=inspection_work_kind::ordinary;
      out.owner=p_->regions[slot].handle;out.rule_index=rule;
      out.rule_key=p_->rules[rule].key;return true;
    }
    const auto& nested=p_->nested_work[index-p_->work_capacity];
    if(!p_->contains(nested.handle))return false;
    out.kind=inspection_work_kind::nested;out.owner=impl::nested_owner(nested);
    out.nested=nested.handle;out.rule_key=nested.rule.key;return true;
  };
  const auto emit_work=[&](size_t index) noexcept {
    inspection_work row{};
    if(!work_identity(index,row.identity))return true;
    const auto& work=p_->task(index);
    row.owner_content=p_->regions[row.identity.owner.slot].content_version;
    if(row.identity.kind==inspection_work_kind::nested) {
      const auto& nested=p_->nested_work[index-p_->work_capacity];
      row.target=nested.binding.target;row.selector=impl::nested_selector(nested);
      row.owner_content=nested.owner_content;row.epoch=nested.epoch;row.calls=nested.calls;
      row.subject_kind=nested.subject_kind;row.input_key=nested.raw.input_key;
    }
    row.issued_ticket=work.issued;row.committed_ticket=work.committed;
    row.candidates=work.input_pending?p_->config.initial_candidates:work.candidates;
    row.state=work.input_pending?availability::pending:work.state;
    row.queued=work.queued;row.dirty=work.dirty;row.problem=work.input_pending?diagnostic{}:work.diag;
    if(!offer(report.work))return false;
    if(sink.work&&!sink.work(sink.user,row))return stopped();
    for(size_t i=0;i<work.read_count;++i) {
      const auto& read=work.reads[i];inspection_dependency edge{};
      edge.reader=row.identity;edge.key=read.key;
      if(read.nested_owner) {
        edge.space=inspection_namespace::nested;
        edge.nested_owner={read.owner.slot,read.owner.generation};
        edge.owner_alive=p_->contains(edge.nested_owner);
      } else {
        edge.space=read.owner?inspection_namespace::region:inspection_namespace::global;
        edge.owner=read.owner;edge.owner_alive=!read.owner||contains(read.owner);
      }
      edge.current=p_->observe(read.owner,read.key,read.nested_owner);
      if(!offer(report.dependencies))return false;
      if(sink.dependency&&!sink.dependency(sink.user,edge))return stopped();
    }
    if(work.effective_read) {
      inspection_projection_dependency edge{};edge.reader=row.identity;
      edge.owner=row.identity.owner;edge.observed_version=work.effective_version;
      edge.owner_alive=contains(edge.owner);edge.current=effective(edge.owner);
      if(!offer(report.projection_dependencies))return false;
      if(sink.projection_dependency&&!sink.projection_dependency(sink.user,edge))return stopped();
    }
    return true;
  };
  for(size_t i=0;i<p_->region_size;++i) {
    const auto owner=p_->regions[p_->order[i]].handle;
    inspection_region row{inspect(owner),region_diagnostic(owner),effective(owner),source_visibility(owner)};
    if(!offer(report.regions))return report;
    if(sink.region&&!sink.region(sink.user,row)){stopped();return report;}
    for(size_t g=0;g<grammarlet_count(owner);++g) {
      const auto node=grammarlet(owner,g);
      inspection_grammarlet value{owner,false,0,node.handle.index,node.parent.index,
        node.kind,node.source,node.first_token,node.token_count,node.candidates,node.closed};
      if(!offer(report.grammarlets))return report;
      if(sink.grammarlet&&!sink.grammarlet(sink.user,value)){stopped();return report;}
    }
    if(row.projection.present)for(size_t g=0;g<row.projection.grammarlet_count;++g) {
      const auto node=effective_grammarlet(row.projection.handle,g);
      span use{row.region.source.begin,row.region.source.begin};
      if(node.token_count) {
        use=effective_token_at(row.projection.handle,node.first_token).use;
        for(size_t t=1;t<node.token_count;++t) {
          const auto at=effective_token_at(row.projection.handle,node.first_token+t).use;
          if(at.begin<use.begin)use.begin=at.begin;
          if(at.end>use.end)use.end=at.end;
        }
        use.begin+=row.region.source.begin;use.end+=row.region.source.begin;
      }
      inspection_grammarlet value{owner,true,row.projection.handle.version,node.handle.index,
        node.parent.index,node.kind,use,node.first_token,node.token_count,node.candidates,node.closed};
      if(!offer(report.grammarlets))return report;
      if(sink.grammarlet&&!sink.grammarlet(sink.user,value)){stopped();return report;}
    }
    for(uint32_t rule=0;rule<p_->rule_size;++rule)
      if(p_->applies(owner.slot,rule)&&!emit_work(p_->wi(owner.slot,rule)))return report;
  }
  for(size_t i=0;i<p_->config.budget.nested_work_items;++i)
    if(!emit_work(p_->work_capacity+i))return report;
  for(size_t i=0;i<p_->config.budget.facts;++i) {
    const auto& fact=p_->facts[i];if(!fact.occupied)continue;
    inspection_fact row{};row.key=fact.key;
    if(fact.nested_owner) {
      row.space=inspection_namespace::nested;
      row.nested_owner={fact.owner.slot,fact.owner.generation};
      row.owner_alive=p_->contains(row.nested_owner);
    } else {
      row.space=fact.owner?inspection_namespace::region:inspection_namespace::global;
      row.owner=fact.owner;row.owner_alive=!fact.owner||contains(fact.owner);
    }
    row.current=p_->observe(fact.owner,fact.key,fact.nested_owner);
    row.has_producer=work_identity(fact.producer,row.producer);
    if(!offer(report.facts))return report;
    if(sink.fact&&!sink.fact(sink.user,row)){stopped();return report;}
  }
  return report;
}
size_t graph::line_at(size_t offset) const noexcept {
  if (!valid() || offset > p_->source_size) return 0;
  size_t n = 1;
  for (size_t i = 0; i < offset; ++i) n += p_->bytes[i] == '\n';
  return n;
}

region_view context::subject() const noexcept { return graph_->inspect(delta_->subject_); }
text_view context::bytes() const noexcept { return graph_->bytes(delta_->subject_); }
size_t context::token_count() const noexcept {
  const auto view = subject();
  return view.input == input_domain::raw ? view.token_count : 0;
}
token context::token_at(size_t i) const noexcept { return graph_->region_token(delta_->subject_, i); }
text_view context::text(token const& t) const noexcept { return graph_->token_text(t); }
fact_view context::read(region_handle owner, uint64_t k) noexcept {
  auto observed = graph_->fact(owner, k);
  for (size_t i = 0; i < delta_->read_count_; ++i) {
    if (!delta_->reads_[i].nested_owner && delta_->reads_[i].owner == owner &&
        delta_->reads_[i].key == k) return observed;
  }
  if (delta_->read_count_ == delta::max_reads) {
    delta_->overflow_ = true;
    return observed;
  }
  delta_->reads_[delta_->read_count_++] = {
      owner, k, observed.version, !owner || graph_->contains(owner)};
  return observed;
}
bool context::require(region_handle owner, uint64_t k, fact_value& v) noexcept {
  auto f = read(owner, k);
  if (!f.present) { delta_->block(); return false; }
  v = f.value;
  return true;
}
nested_work_view context::nested_subject() const noexcept {
  return graph_->inspect(nested_);
}
fact_view context::read_nested(nested_work_handle owner, uint64_t k) noexcept {
  const auto observed = graph_->fact(owner, k);
  const region_handle address{owner.slot, owner.generation};
  for (size_t i = 0; i < delta_->read_count_; ++i)
    if (delta_->reads_[i].nested_owner && delta_->reads_[i].owner == address &&
        delta_->reads_[i].key == k) return observed;
  if (delta_->read_count_ == delta::max_reads) {
    delta_->overflow_ = true;
    return observed;
  }
  delta_->reads_[delta_->read_count_++] = {address,k,observed.version,graph_->contains(owner),true};
  return observed;
}
bool context::require_nested(nested_work_handle owner, uint64_t k, fact_value& v) noexcept {
  const auto observed = read_nested(owner,k);
  if (!observed.present) { delta_->block(); return false; }
  v = observed.value;
  return true;
}
effective_view context::effective() noexcept {
  const auto support = graph_->effective_support(delta_->subject_);
  if (support.version) {
    if (support.nested) (void)read_nested(support.nested, support.key);
    else (void)read(support.owner, support.key);
  }
  auto view = graph_->effective(delta_->subject_);
  delta_->effective_read_ = true;
  delta_->effective_read_version_ = view.handle.version;
  return view;
}
bool context::visit_effective(effective_reader_visitor visitor, void* user) noexcept {
  if (!visitor || !graph_->p_->callbacks_running) {
    delta_->invalid_ = true;
    return false;
  }
  // Validate the whole input once. While callbacks run, graph mutation/commit
  // is already refused; do not set/clear the shared flag from worker threads.
  const auto view = graph_->effective(delta_->subject_);
  fact_reference support{};
  uint64_t identity{};
  // Domain is an owner identity property, independent of whether its input is
  // currently available. In particular, absent legacy input is still misuse.
  const bool derived = graph_->p_->contains(delta_->subject_) &&
    graph_->p_->regions[delta_->subject_.slot].effective_input;
  if (view.handle.owner) {
    auto const& owner = graph_->p_->regions[view.handle.owner.slot];
    if (derived) {
      support = owner.input_support;
      identity = owner.unit_identity;
    }
  }
  // Preserve effective()'s support namespace, missing reads, duplicate-read
  // handling, overflow and projection absence/version capture exactly.
  if (support.version) {
    if (support.nested) (void)read_nested(support.nested, support.key);
    else (void)read(support.owner, support.key);
  }
  delta_->effective_read_ = true;
  delta_->effective_read_version_ = view.handle.version;
  if (!derived) {
    delta_->invalid_ = true;
    return false;
  }
  if (delta_->overflow_ || !view.present) return false;
  const effective_reader reader{*graph_, view, identity, support};
  visitor(user, reader);
  return true;
}

}  // namespace ckit
