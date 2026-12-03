#pragma once

// Libogi's freestanding integer constants must be declared before libc's
// INT*_MAX macros. Keep this ordering when this is the first libogi header.
#include <ogi/type_traits.hpp>
#include <stddef.h>
#include <stdint.h>

namespace ckit {

struct text_view {
  char const* data{};
  size_t size{};
};

struct span {
  size_t begin{};
  size_t end{};
};

struct region_handle {
  uint32_t slot{__UINT32_MAX__};
  uint32_t generation{};
  constexpr explicit operator bool() const noexcept { return slot != __UINT32_MAX__; }
  friend constexpr bool operator==(region_handle, region_handle) noexcept = default;
};

enum class coarse_mode : uint8_t { commands, c_units };
enum class region_kind : uint8_t { command, directive, declaration, block, source_chunk };
constexpr uint32_t kind_mask(region_kind k) noexcept { return 1u << unsigned(k); }
enum class availability : uint8_t { pending, need_input, blocked, complete, error };
enum class token_kind : uint8_t { identifier, integer, quoted, punctuation, newline };
enum class fact_domain : uint8_t { syntax, semantic };
enum class grammarlet_kind : uint8_t { region, parentheses, brackets, braces };
enum class input_domain : uint8_t { raw, effective };

struct grammarlet_handle {
  region_handle owner{};
  uint32_t index{__UINT32_MAX__};
  constexpr explicit operator bool() const noexcept { return bool(owner) && index != __UINT32_MAX__; }
  friend constexpr bool operator==(grammarlet_handle, grammarlet_handle) noexcept = default;
};

struct grammarlet_view {
  grammarlet_handle handle{};
  grammarlet_handle parent{};
  grammarlet_kind kind{};
  span source{};
  size_t first_token{};  // region-relative token index
  size_t token_count{};
  uint64_t candidates{};
  bool closed{};
};

struct token {
  token_kind kind{};
  span source{};
};

// Coordinator-prepared lexical snapshot of the COMPLETE resulting source.
// Token spans are nonempty, sorted and nonoverlapping. Directive extents begin
// at their marker token and end at their logical line boundary; they are sorted,
// nonoverlapping whole-token intervals. Both counts are bounded by budget.tokens.
// All borrows expire on return: the graph copies the snapshot before publication.
// Language-specific normalization, recognition and physical mapping stay outside
// the graph. Requires options::prepared_input.
struct lexical_input {
  token const* tokens{};
  size_t token_count{};
  bool unfinished{};
  span const* directive_lines{};
  size_t directive_line_count{};
};

// Optional owner-local token projection. Both anchors are relative to a raw
// owner, never pointers into producer scratch. The use span belongs to the
// projected owner; spelling may belong to another live raw owner (a definition).
// Spelling remains a nonempty RAW source anchor, including for generated text.
// Optional generated ranges index bytes copied into this projection's owner
// bank; {0,0} selects raw spelling. No descriptor borrows producer text.
struct source_anchor {
  region_handle owner{};
  span source{};
};
struct effective_token {
  token_kind kind{};
  span use{};
  source_anchor spelling{};
  span generated{};
};
struct effective_handle {
  region_handle owner{};
  uint64_t version{};
  constexpr explicit operator bool() const noexcept { return bool(owner) && version != 0; }
  friend constexpr bool operator==(effective_handle, effective_handle) noexcept = default;
};
struct effective_view {
  effective_handle handle{};
  bool present{};
  size_t token_count{}, grammarlet_count{};
  size_t byte_extent{}; // Unit-local EOF for an effective-input child.
};
struct effective_grammarlet_handle {
  effective_handle projection{};
  uint32_t index{__UINT32_MAX__};
  constexpr explicit operator bool() const noexcept {
    return bool(projection) && index != __UINT32_MAX__;
  }
  friend constexpr bool operator==(effective_grammarlet_handle,
                                   effective_grammarlet_handle) noexcept = default;
};
struct effective_grammarlet_view {
  effective_grammarlet_handle handle{}, parent{};
  grammarlet_kind kind{};
  size_t first_token{}, token_count{};
  uint64_t candidates{};
  bool closed{};
};

// Sparse, generation-checked work/artifact identity. A page selector is opaque
// to the kernel and does not create another globally registered region rule.
struct nested_work_handle {
  uint32_t slot{__UINT32_MAX__};
  uint32_t generation{};
  constexpr explicit operator bool() const noexcept { return slot != __UINT32_MAX__; }
  friend constexpr bool operator==(nested_work_handle, nested_work_handle) noexcept = default;
};
enum class nested_isolation : uint8_t { owner_serial, private_staging };
enum class nested_subject_kind : uint8_t { effective, raw };
struct nested_binding {
  effective_grammarlet_handle target{};
  uint32_t selector{};
};
// The input fact value is opaque, consumer-owned immutable input. In particular,
// its source interval need not belong to the lifetime owner's raw byte domain.
struct raw_nested_binding {
  region_handle owner{};
  uint64_t input_key{};
  uint32_t selector{};
};
struct nested_work_view {
  nested_work_handle handle{};
  region_handle owner{};
  effective_grammarlet_handle target{};
  uint32_t selector{};
  uint64_t epoch{}, calls{}, issued_ticket{}, committed_ticket{};
  availability state{availability::pending};
  bool queued{};
  nested_subject_kind subject_kind{nested_subject_kind::effective};
  uint64_t input_key{};
};

// Fixed-size records keep the compiled interface independent of either language.
// Larger artifacts are consumer-owned and may be referenced by checked handles.
struct fact_value {
  uint64_t words[16]{};
  friend bool operator==(fact_value const&, fact_value const&) noexcept;
};

struct fact_view {
  bool present{};
  fact_domain domain{};
  uint64_t version{};
  fact_value value{};
};

// Valid nested selects that fact namespace; otherwise owner selects an ordinary
// fact ({} denotes graph-wide input). Version zero is not a current support.
struct fact_reference {
  region_handle owner{};
  nested_work_handle nested{};
  uint64_t key{}, version{};
  friend constexpr bool operator==(fact_reference, fact_reference) noexcept = default;
};
struct spelling_source_input {
  uint64_t identity{}, revision{};
  fact_reference support{};
  text_view bytes{};
};
struct effective_input_token {
  token_kind kind{};
  span use{}; // Unit-local coordinates, distinct from physical provenance.
  uint32_t source_index{__UINT32_MAX__}; // Ordinal in effective_units_input::sources.
  span spelling{}; // Source-relative raw spelling, when source_index is present.
  span generated{}; // Otherwise a range in this unit's generated_bytes.
  uint64_t origin{}; // Opaque consumer-owned provenance identity.
};
struct effective_grammarlet_input {
  uint32_t first_token{}, token_count{}, parent{__UINT32_MAX__};
  grammarlet_kind kind{};
};
struct effective_unit_input {
  uint64_t identity{};
  fact_reference support{};
  region_kind kind{};
  effective_input_token const* tokens{};
  size_t token_count{};
  text_view generated_bytes{};
  size_t byte_extent{};
  effective_grammarlet_input const* grammarlets{};
  size_t grammarlet_count{};
  // Explicit mapped source-owner reconciliation only, for the same active
  // parent, stream producer, opaque identity and kind. Exact supported input
  // keeps storage/versions; changed input invalidates that owner's artifacts.
  // The default retains the legacy retire-and-replace behavior.
  bool retain_owner{};
};
struct effective_units_input {
  spelling_source_input const* sources{};
  size_t source_count{};
  effective_unit_input const* units{};
  size_t unit_count{};
  bool complete{};
};
struct effective_stream_view {
  region_handle owner{};
  uint64_t version{};
  bool present{}, current{}, complete{};
  size_t unit_count{};
};
struct effective_origin_view {
  bool source_backed{};
  uint64_t source_identity{}, source_revision{};
  span spelling{};
  uint64_t origin{};
  fact_reference support{};
};

struct diagnostic {
  span source{};
  span origin{};
  char message[112]{};
};

struct region_view {
  region_handle handle{};
  span source{};
  region_kind kind{};
  availability state{availability::pending};
  uint64_t content_version{};
  uint64_t candidates{};
  size_t token_count{};
  region_handle parent{}; // Optional opaque raw chunk; never an inferred text identity.
  input_domain input{input_domain::raw};
  uint64_t unit_identity{};
  size_t input_ordinal{};
};

struct source_visibility_view {
  uint64_t version{};
  bool present{}, selected{};
  size_t child_count{};
};

struct limits {
  size_t source_bytes{256 * 1024};
  size_t regions{256};
  size_t tokens{32768};
  size_t facts{4096};
  size_t rules{8};
  size_t work_steps{100000};
  // Arena storage, including two source/token buffers. Exhaustion is returned,
  // never silently enlarged. A tiny compiled owner mapping (reported separately)
  // and joined native worker stacks/default OS limits are outside this budget.
  size_t memory_bytes{16 * 1024 * 1024};
  // Zero disables projection arrays. Otherwise reserve this many descriptors
  // per owner, containment (at most tokens+1) and per-rule candidate masks
  // inside memory_bytes. No per-delta token arrays exist.
  size_t effective_tokens_per_region{};
  // Optional graph-owned generated bytes per projected owner, inside
  // memory_bytes. Zero allocates no byte bank. Requires effective token storage.
  size_t effective_spelling_bytes_per_region{};
  // Opt-in sparse nested work, inside memory_bytes. Zero reserves no nested
  // records or prepared deltas and leaves the legacy region path unchanged.
  size_t nested_work_items{};
  // Opt-in graph-owned stable append-only logical spelling backing. Bounds
  // include all streams and resident retired versions still pinned by consumers.
  // Unchanged identity/revision keeps its address until all input owners retire.
  size_t effective_source_slots{};
  size_t effective_source_bytes{};
};

enum class result : uint8_t;
// Coordinator-only lexical framing of original source. Input/output borrows
// expire on return. Emit sorted, nonoverlapping whole-token byte intervals;
// they become opaque parents, not rewritten/copied source. Selection belongs
// to dependency-captured rules. Null leaves the legacy carving path unchanged.
using source_framer = result (*)(text_view, token const*, size_t,
                                  span*, size_t, size_t&, void*) noexcept;

struct options {
  coarse_mode mode{coarse_mode::commands};
  limits budget{};
  uint64_t initial_candidates{__UINT64_MAX__};
  source_framer frame_source{};
  void* frame_user{};
  // Joined native workers only; zero preserves the OS-default stack. The
  // coordinator stack is caller-owned. Native stacks are outside budget.memory_bytes.
  size_t worker_stack_bytes{};
  // Reserve two directive-extent banks inside memory_bytes for prepared lexical
  // input. Raw source/framing entry points remain available with this enabled.
  bool prepared_input{};
};

struct statistics {
  uint64_t source_revision{};
  uint64_t rule_calls{};
  uint64_t committed{};
  uint64_t blocked{};
  uint64_t stale_rejected{};
  uint64_t duplicate_rejected{};
  uint64_t queue_deduplicated{};
  uint64_t invalidated_regions{};
  uint64_t reused_regions{};
  uint64_t lexed_bytes{};
  uint64_t live_facts{};
  size_t live_bytes{};
  size_t peak_bytes{};
  size_t reserved_bytes{};
  size_t owner_bytes{};
  uint64_t nested_rule_calls{}, nested_retirements{};
  size_t nested_work_live{}, nested_work_peak{};
  size_t effective_source_resident{}, effective_source_resident_bytes{};
  uint64_t effective_source_copy_bytes{}, effective_input_token_copies{},
           effective_input_generated_copy_bytes{}, effective_input_retirements{};
};

enum class result : uint8_t {
  ok, invalid_argument, exhausted, invalid_handle, stale, duplicate, work_limit
};

class graph;
class context;
class effective_reader;
using effective_reader_visitor = void (*)(void*, effective_reader const&) noexcept;

class delta {
 public:
  static constexpr size_t max_reads = 24;
  static constexpr size_t max_outputs = 8;
  delta() noexcept = default;
  void narrow(uint64_t candidates) noexcept;
  bool narrow_grammarlet(uint32_t index, uint64_t candidates) noexcept;
  bool emit(uint64_t key, fact_value const& value,
            fact_domain domain = fact_domain::semantic) noexcept;
  // BORROWS unchanged producer-owned staging THROUGH commit, including after
  // a worker callback returns. Never pass a callback-stack temporary. After complete
  // preflight the coordinator copies descriptors AND generated bytes. Ranges
  // are relative to generated_bytes; empty ranges must be {0,0}. Raw spelling
  // anchors remain mandatory for origin/currentness and automatic retirement.
  // Project and effective narrowing cannot share a delta.
  void project(effective_token const*, size_t count,
               text_view generated_bytes = {}) noexcept;
  // Copies this small packet by value. All descriptor arrays and byte views are
  // producer-owned borrows THROUGH coordinator commit. Closed units have their
  // own current support and survive unrelated aggregate-frontier changes.
  // A raw source_chunk or current effective input owner may publish its own
  // direct child stream. The parent supplies lifetime, not semantic support;
  // each child still requires its exact independently current input support.
  // Backing inputs must not alias this graph's append-only spelling pool.
  void publish_effective_units(effective_units_input const&) noexcept;
  // Only for an opt-in source_chunk owner. Selected children use authoritative
  // whole-source tokens. Selection and ordinary outputs commit atomically;
  // producers must publish a fact for downstream captured dependencies.
  void carve_source(bool selected) noexcept;
  bool narrow_effective_grammarlet(effective_grammarlet_handle,
                                   uint64_t candidates) noexcept;
  void block() noexcept;
  void complete() noexcept;
  void fail(char const* message, span source = {}, span origin = {}) noexcept;
  availability state() const noexcept { return state_; }

 private:
  struct observation {
    region_handle owner{};
    uint64_t key{};
    uint64_t version{};
    bool owner_alive{true};
    bool nested_owner{};
  };
  struct output {
    uint64_t key{};
    fact_domain domain{};
    fact_value value{};
  };
  region_handle subject_{};
  uint64_t content_version_{};
  uint64_t source_revision_{};
  uint64_t captured_clock_{};
  span subject_source_{};
  uint64_t ticket_{};
  uint64_t candidates_{};
  uint32_t rule_{};
  size_t read_count_{};
  size_t output_count_{};
  observation reads_[max_reads]{};
  output outputs_[max_outputs]{};
  struct nested_refinement {
    uint32_t index{};
    uint64_t candidates{};
    uint64_t effective_version{}; // zero denotes a raw grammarlet refinement
  };
  nested_refinement nested_[max_outputs]{};
  size_t nested_count_{};
  availability state_{availability::complete};
  diagnostic diagnostic_{};
  bool overflow_{};
  bool invalid_{};
  bool carve_{};
  bool selected_{};
  effective_token const* projection_tokens_{};
  size_t projection_count_{};
  text_view projection_bytes_{};
  bool project_{};
  bool effective_read_{};
  bool nested_subject_{};
  uint64_t effective_read_version_{};
  effective_units_input units_{};
  bool publish_units_{};
  friend class graph;
  friend class context;
  friend class nested_delta;
};

class nested_delta {
 public:
  nested_delta() noexcept = default;
  availability state() const noexcept { return value_.state(); }
 private:
  delta value_{};
  nested_work_handle subject_{};
  uint64_t epoch_{};
  friend class graph;
};

using refiner = void (*)(context&, delta&, void*) noexcept;

struct rule {
  uint64_t key{};
  refiner apply{};
  void* user{};
  uint32_t kinds{__UINT32_MAX__};
  // Only meaningful for an opaque raw source_chunk; legacy default unchanged.
  bool open_source_chunk{};
};

struct nested_rule {
  uint64_t key{};
  refiner apply{};
  void* user{};
  nested_isolation isolation{nested_isolation::owner_serial};
};

class run_checkpoint {
 public:
  constexpr explicit operator bool() const noexcept { return incarnation_ != 0; }
 private:
  uint64_t incarnation_{}, source_{}, topology_{}, facts_{}, frontier_{};
  friend class graph;
};

struct run_report {
  result status{result::ok};
  size_t calls{};
  size_t rounds{};
  size_t blocked{};
  size_t errors{};
  // Already-prepared callbacks are joined/committed, but no fresh callback ran
  // against new topology. Remap consumer contexts before resuming. work_steps
  // remains cumulative across these resumes until settled/error/source edit.
  bool topology_changed{};
  bool paused{};
};

struct inspection_sink;
struct inspection_limits;
struct inspection_report;

class graph {
 public:
  explicit graph(options const& = {}) noexcept;
  ~graph() noexcept;
  graph(graph const&) = delete;
  graph& operator=(graph const&) = delete;
  bool valid() const noexcept;
  result add_rule(rule const&, uint32_t* index = nullptr) noexcept;
  result set_source(text_view) noexcept;
  result set_source(text_view, lexical_input const&) noexcept;
  // Joined, opt-in single opaque source_chunk update. Keeps that real root and
  // independently supported children. Full geometry preflight precedes change;
  // admitted updates quarantine all effective descendants, retire raw nested work,
  // invalidate raw rules and stale prepared tickets/checkpoints. Independent
  // coordinator-owned input facts survive. Exact lexical/source no-ops do not
  // change the graph. Mapped input publication revalidates children explicitly.
  result update_source_chunk(region_handle, text_view, lexical_input const&) noexcept;
  // Quarantine a real mapped child while its new input is pending. Its private
  // storage survives, but effective/fact authority and execution are unavailable,
  // including old readers transitively supported by that input. Inspection can
  // show the live owner as pending. Region contains reports lifetime, while
  // effective handles, current facts and execution withhold input authority.
  // A retain_owner publication can restore exact input without rerunning it;
  // a partial stream preserves omitted explicitly pending owners, while a
  // complete stream retires unmatched owners. Identity zero is valid, just as
  // for effective_unit_input. No retired owner is resurrected.
  // Descendants are also quarantined; restoring the direct child never resumes
  // them without an actual reconciliation by their own current parent.
  result suspend_effective_unit(region_handle parent, uint64_t identity) noexcept;
  // Explicit own-source edit retirement; never a semantic-dependency refresh.
  result retire_effective_unit(region_handle parent, uint64_t identity) noexcept;
  result replace(size_t begin, size_t erased, text_view inserted) noexcept;
  result replace(size_t begin, size_t erased, text_view inserted,
                 lexical_input const&) noexcept;
  result append(text_view) noexcept;
  text_view source() const noexcept;
  size_t region_count() const noexcept;
  region_view region(size_t ordered_index) const noexcept;
  region_view inspect(region_handle) const noexcept;
  // Generation-checked owner existence, including a live pending input owner.
  // This does not grant current input, fact, projection or execution authority.
  bool contains(region_handle) const noexcept;
  text_view bytes(region_handle) const noexcept;
  token region_token(region_handle, size_t index) const noexcept;
  text_view token_text(token const&) const noexcept;
  size_t grammarlet_count(region_handle) const noexcept;
  grammarlet_view grammarlet(region_handle, size_t index) const noexcept;
  // Read-only inspection does not capture dependencies; a rule must first use
  // context::effective(). Absent views retain their monotone tombstone version.
  effective_view effective(region_handle) const noexcept;
  effective_stream_view effective_stream(region_handle) const noexcept;
  // Current direct input children in their published ordinal order. The index
  // counts current children; region_view::input_ordinal is the original stream
  // ordinal and may be sparse. Pending children grant no input view here;
  // inspect()/contains(region_handle) retain the separate lifetime view. No
  // dependency capture occurs in these getters.
  size_t effective_unit_count(region_handle parent) const noexcept;
  region_view effective_unit(region_handle parent, size_t ordinal) const noexcept;
  fact_reference effective_support(region_handle) const noexcept;
  bool current(fact_reference const&) const noexcept;
  bool contains(effective_handle) const noexcept;
  effective_token effective_token_at(effective_handle, size_t ordinal) const noexcept;
  text_view effective_text(effective_handle, size_t ordinal) const noexcept;
  effective_origin_view effective_origin(effective_handle, size_t ordinal) const noexcept;
  effective_grammarlet_view effective_grammarlet(effective_handle, size_t index) const noexcept;
  // See <ckit/effective_reader.hpp>. Joined observation of a CURRENT derived
  // input only; no dependency capture. The synchronous callback cannot mutate,
  // prepare, commit or run this graph. Legacy projections use checked getters.
  result visit_effective(effective_handle, effective_reader_visitor, void*) const noexcept;
  // Observation ONLY: capture the producer's ordinary fact with context::require
  // before using child topology in a rule. Absent visibility has a tombstone
  // version; completed hidden and selected-empty are distinct from pending.
  source_visibility_view source_visibility(region_handle) const noexcept;
  uint64_t topology_revision() const noexcept;
  fact_view fact(region_handle owner, uint64_t key) const noexcept;
  // Explicit external inputs, including honestly labelled injected kernel facts.
  // Invalid owner {} denotes graph-wide input. Consumer bindings should instead
  // be source-derived outputs of a registered rule.
  result publish_fact(region_handle owner, uint64_t key, fact_value const&,
                      fact_domain = fact_domain::semantic) noexcept;
  result erase_fact(region_handle owner, uint64_t key) noexcept;
  // Consumer context/topology changes can conservatively invalidate a region
  // without changing its stable owner handle. This increments content_version.
  result invalidate(region_handle) noexcept;
  // Coordinator-owned context changed without a source edit. Retire this
  // applicable producer's outputs and dependent artifacts, reset its captured
  // state/candidates/diagnostic and queue recomputation. Prepared work becomes
  // stale; source revision and owner content identity stay unchanged.
  result refresh(uint32_t rule_index, region_handle) noexcept;
  result enqueue(uint32_t rule_index, region_handle) noexcept;
  result prepare(uint32_t rule_index, region_handle, delta&) noexcept;
  result commit(delta const&) noexcept;
  // Worker callbacks only prepare deltas; the coordinator validates/commits in
  // deterministic order. At most one callback per owner runs in a batch; user
  // artifacts private to that owner may therefore be prepared without a second
  // scheduler or per-stage locking. No mutation/edit API may race run()/prepare().
  run_report run(size_t workers = 1) noexcept;
  // Bind/refresh/retire only on the coordinator, outside callbacks. Identical
  // target/key/selector/user/isolation bindings reuse their live identity.
  result bind_nested(nested_rule const&, nested_binding const&, nested_work_handle&) noexcept;
  template<class B> requires (__is_same(B, raw_nested_binding))
  result bind_nested(nested_rule const& r, B const& b, nested_work_handle& h) noexcept {
    return bind_raw_nested(r, b, h);
  }
  // Constrained forwarding preserves legacy calls such as fact({}, key): an
  // untyped {} cannot select a nested namespace accidentally.
  template<class H> requires (__is_same(H, nested_work_handle))
  bool contains(H h) const noexcept { return contains_nested(h); }
  template<class H> requires (__is_same(H, nested_work_handle))
  nested_work_view inspect(H h) const noexcept { return inspect_nested(h); }
  template<class H> requires (__is_same(H, nested_work_handle))
  fact_view fact(H h, uint64_t k) const noexcept { return nested_fact(h, k); }
  result enqueue(nested_work_handle) noexcept;
  result refresh(nested_work_handle) noexcept;
  result retire(nested_work_handle) noexcept;
  result prepare(nested_work_handle, nested_delta&) noexcept;
  template<class D> requires (__is_same(D, nested_delta))
  result commit(D const& d) noexcept { return commit_nested(d); }
  diagnostic nested_diagnostic(nested_work_handle) const noexcept;
  // Joined pauses keep graph-owned queues/artifacts and cumulative work. Any
  // real source/fact/task/frontier mutation invalidates a saved checkpoint.
  // Starting a fresh joined slice after coordinator binding does not refuel.
  // The last requested round pauses even with no queued work; an empty next
  // resume settles, giving the coordinator a boundary to bind derived work.
  run_report run_joined(size_t workers, size_t maximum_rounds, run_checkpoint&) noexcept;
  run_report resume_joined(run_checkpoint const&, size_t workers,
                          size_t maximum_rounds, run_checkpoint&) noexcept;
  diagnostic region_diagnostic(region_handle) const noexcept;
  statistics counters() const noexcept;
  // See <ckit/inspection.hpp>. Current coordinator-only records, without
  // refinement, allocation, retained history or dependency capture.
  [[nodiscard]] inspection_report inspect_live(
    inspection_sink const&, inspection_limits const&) const noexcept;
  uint64_t source_revision() const noexcept;
  size_t line_at(size_t byte_offset) const noexcept;

 private:
  struct impl;
  impl* p_{};
  size_t impl_mapping_bytes_{};
  result replace_input(size_t, size_t, text_view, lexical_input const*) noexcept;
  run_report run_internal(size_t workers, size_t maximum_rounds, run_checkpoint*) noexcept;
  bool contains_nested(nested_work_handle) const noexcept;
  nested_work_view inspect_nested(nested_work_handle) const noexcept;
  fact_view nested_fact(nested_work_handle, uint64_t) const noexcept;
  result commit_nested(nested_delta const&) noexcept;
  result bind_raw_nested(nested_rule const&, raw_nested_binding const&, nested_work_handle&) noexcept;
  friend class context;
  friend class effective_reader;
};

class context {
 public:
  graph const& owner() const noexcept { return *graph_; }
  region_view subject() const noexcept;
  text_view bytes() const noexcept;
  size_t token_count() const noexcept;
  token token_at(size_t index) const noexcept;
  text_view text(token const&) const noexcept;
  fact_view read(region_handle owner, uint64_t key) noexcept;
  fact_view read(uint64_t key) noexcept { return read(delta_->subject_, key); }
  // Records even a missing read; absence never implies producer completion.
  bool require(region_handle owner, uint64_t key, fact_value& value) noexcept;
  nested_work_view nested_subject() const noexcept;
  template<class H> requires (__is_same(H, nested_work_handle))
  fact_view read(H h, uint64_t k) noexcept { return read_nested(h, k); }
  template<class H> requires (__is_same(H, nested_work_handle))
  bool require(H h, uint64_t k, fact_value& v) noexcept { return require_nested(h, k, v); }
  // Captures this owner's projection presence OR absence/version separately
  // from the 24 ordinary fact reads. Text views expire at the next source edit;
  // versioned handles may survive mapped disjoint edits. Generated node identity
  // is projection+ordinal, never uniqueness of an invocation/source span.
  effective_view effective() noexcept;
  // Captures the SAME support and presence/absence/version as effective().
  // Visits only a current derived input, once, synchronously. False means no
  // callback: absent input or read overflow; null/legacy misuse invalidates the
  // delta. The caller still chooses block/error handling for unavailable input.
  bool visit_effective(effective_reader_visitor, void*) noexcept;

 private:
  context(graph const& g, delta& d, nested_work_handle n = {}) noexcept
      : graph_{&g}, delta_{&d}, nested_{n} {}
  graph const* graph_{};
  delta* delta_{};
  nested_work_handle nested_{};
  fact_view read_nested(nested_work_handle, uint64_t) noexcept;
  bool require_nested(nested_work_handle, uint64_t, fact_value&) noexcept;
  friend class graph;
};

uint64_t key(text_view) noexcept;
text_view literal(char const*) noexcept;
bool equal(text_view, text_view) noexcept;
char const* result_name(result) noexcept;

}  // namespace ckit
