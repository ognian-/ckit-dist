#pragma once

#include <ckit/core.hpp>

namespace ckit {

inline constexpr uint32_t no_structural_group=__UINT32_MAX__;
struct structural_group_descriptor {
  size_t first_token{},token_count{};
  uint32_t parent{no_structural_group};
  grammarlet_kind kind{};
  bool closed{};
};
struct structural_group_source {
  void const* context{};
  size_t count{};
  bool (*read)(void const*,size_t,structural_group_descriptor&) noexcept{};
};
enum class group_index_status : uint8_t {ready,invalid,insufficient,unavailable};
class structural_group_index;

// Caller-owned live scratch objects. Contents are private index mechanics;
// neither this storage nor the resulting index establishes source currency.
class structural_group_index_entry {
  structural_group_descriptor descriptor_{};
  uint32_t ancestors_[4]{no_structural_group,no_structural_group,
                         no_structural_group,no_structural_group};
  size_t child_limit_{};
  friend class structural_group_index;
  friend group_index_status build_structural_group_index(size_t,
    structural_group_source const&,structural_group_index_entry*,size_t,
    structural_group_index&) noexcept;
 public:
  structural_group_index_entry() noexcept=default;
  ~structural_group_index_entry() noexcept=default;
};

// Borrowed immutable geometry. Copying this view extends no lifetime: scratch
// must stay live/unchanged and all source/support authority stays with callers.
// Descriptor ordinals are local indexes, never graph/source identity handles.
class structural_group_index {
  structural_group_index_entry const* entries_{};
  size_t count_{},tokens_{};
  friend group_index_status build_structural_group_index(size_t,
    structural_group_source const&,structural_group_index_entry*,size_t,
    structural_group_index&) noexcept;
 public:
  structural_group_index() noexcept=default;
  size_t size() const noexcept {return count_;}
  size_t token_count() const noexcept {return tokens_;}
  structural_group_descriptor const* group(size_t ordinal) const noexcept;
  uint32_t opening(size_t token,grammarlet_kind) const noexcept;
  uint32_t ancestor(uint32_t ordinal,grammarlet_kind) const noexcept;
};

// One synchronous acquisition per descriptor; the getter is not retained and
// must not mutate/reenter source or participating storage. Normalized input has
// one region root at ordinal0 covering all tokens, then delimiter groups in
// strictly increasing opening-token order with parent-before-child ordinals.
// Children are nonempty, contained and sibling-disjoint. Open parents/root
// and closed descendants are permitted independently; spelling is not checked.
// Closed flags impose no extra minimum size or strict-end containment rule.
//
// Requires count<=tokens+1, count representable by local uint32 indexes and
// at least count live scratch entries. No allocation or token/text access.
// Scratch must be private/disjoint from the source descriptor, out and any
// index already held in out. All backing read by the opaque getter must also
// be disjoint from scratch; the caller establishes that uncheckable precondition.
// Failure preserves out/its existing backing; private scratch may hold a
// prepared prefix. Success publishes a borrowing view after complete checking.
// Invalid geometry/callback -> invalid; short scratch -> insufficient;
// getter refusal -> unavailable. Actual accessibility/lifetime is caller-owned.
[[nodiscard]] group_index_status build_structural_group_index(size_t tokens,
    structural_group_source const&,structural_group_index_entry* scratch,
    size_t scratch_count,structural_group_index& out) noexcept;

} // namespace ckit
