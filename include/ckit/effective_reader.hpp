#pragma once

#include <ckit/core.hpp>

namespace ckit {

// A synchronous read of one current derived effective input. Only graph/context
// visit_effective constructs this noncopyable reader. Its object and any pointer
// to it expire when the visitor returns; never retain it across graph mutation.
// No whole-unit contiguous storage promise is made: each token can name a
// different source backing or the unit's separate generated bank.
//
// Returned text views have the SAME graph-owned lifetime as effective_text:
// they can be retained only with the existing owner/generation/support contract.
// Unchanged source backing is stable across prefix extension. Retired child
// generated storage and whole-root backing may be reused, so consumers must
// retire dependent artifacts/cached views before that reuse. A reader does not
// extend storage lifetime or grant currentness after its callback.
class effective_reader {
 public:
  effective_reader(effective_reader const&) = delete;
  effective_reader& operator=(effective_reader const&) = delete;
  effective_reader(effective_reader&&) = delete;
  effective_reader& operator=(effective_reader&&) = delete;

  effective_view view() const noexcept;
  input_domain input() const noexcept;
  uint64_t unit_identity() const noexcept;
  fact_reference support() const noexcept;
  // Bounds/storage refusal leaves every output untouched. Opening already
  // validated current closure/source support; these accesses do not rescan it.
  bool token_at(size_t ordinal, effective_token&, text_view&,
                effective_origin_view* origin = nullptr) const noexcept;
  bool grammarlet_at(size_t index, effective_grammarlet_view&) const noexcept;

 private:
  effective_reader(graph const&, effective_view, uint64_t, fact_reference) noexcept;
  ~effective_reader() noexcept;
  graph const* graph_{};
  effective_view view_{};
  uint64_t unit_identity_{};
  fact_reference support_{};
  friend class graph;
  friend class context;
};

} // namespace ckit
