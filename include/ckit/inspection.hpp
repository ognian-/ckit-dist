#pragma once

#include <ckit/core.hpp>

namespace ckit {

// Inspection is a synchronous coordinator operation over CURRENT records.
// It is neither a refinement request nor a retained history/snapshot owner.
enum class inspection_status : uint8_t {
  complete, invalid_graph, busy, record_limit, sink_stopped
};
enum class inspection_namespace : uint8_t { global, region, nested };
enum class inspection_work_kind : uint8_t { ordinary, nested };
struct inspection_work_identity {
  inspection_work_kind kind{inspection_work_kind::ordinary};
  region_handle owner{};
  nested_work_handle nested{};
  uint32_t rule_index{__UINT32_MAX__};
  uint64_t rule_key{};
};
struct inspection_region {
  region_view region{};
  diagnostic problem{};
  effective_view projection{};
  source_visibility_view visibility{};
};
struct inspection_grammarlet {
  region_handle owner{};
  bool effective{};
  uint64_t projection_version{}; // zero for raw containment
  uint32_t index{__UINT32_MAX__}, parent{__UINT32_MAX__};
  grammarlet_kind kind{};
  span source{}; // absolute use span; effective spelling remains token-owned
  size_t first_token{}, token_count{};
  uint64_t candidates{};
  bool closed{};
};
struct inspection_work {
  inspection_work_identity identity{};
  effective_grammarlet_handle target{}; // nested work only
  uint32_t selector{};
  uint64_t owner_content{}, epoch{}, calls{}; // calls is nested callback attempts
  uint64_t issued_ticket{}, committed_ticket{}, candidates{};
  availability state{availability::pending};
  bool queued{}, dirty{};
  diagnostic problem{};
  nested_subject_kind subject_kind{nested_subject_kind::effective};
  uint64_t input_key{};
};
struct inspection_fact {
  inspection_namespace space{inspection_namespace::global};
  region_handle owner{};
  nested_work_handle nested_owner{};
  uint64_t key{};
  bool owner_alive{}, has_producer{};
  fact_view current{};
  inspection_work_identity producer{};
};
struct inspection_dependency {
  inspection_work_identity reader{};
  inspection_namespace space{inspection_namespace::global};
  region_handle owner{};
  nested_work_handle nested_owner{};
  uint64_t key{};
  bool owner_alive{};
  // Committed edges retain identity only. These values describe the target
  // NOW, not a version/aliveness allegedly captured by an earlier callback.
  fact_view current{};
};
struct inspection_projection_dependency {
  inspection_work_identity reader{};
  region_handle owner{};
  uint64_t observed_version{}; // this read really retains its captured version
  bool owner_alive{};
  effective_view current{};
};
struct inspection_sink {
  void* user{};
  bool (*region)(void*, inspection_region const&) noexcept{};
  bool (*grammarlet)(void*, inspection_grammarlet const&) noexcept{};
  bool (*work)(void*, inspection_work const&) noexcept{};
  bool (*fact)(void*, inspection_fact const&) noexcept{};
  bool (*dependency)(void*, inspection_dependency const&) noexcept{};
  bool (*projection_dependency)(void*, inspection_projection_dependency const&) noexcept{};
};
struct inspection_limits {
  uint64_t maximum_records{262144};
};
struct inspection_report {
  inspection_status status{inspection_status::invalid_graph};
  uint64_t source_revision{}, topology_revision{};
  // Counts include offered rows when a callback returns false. Null callbacks
  // suppress delivery, not enumeration or charging against maximum_records.
  uint64_t records{}, regions{}, grammarlets{}, work{}, facts{}, dependencies{},
           projection_dependencies{};
  statistics counters{};
  constexpr explicit operator bool() const noexcept {
    return status == inspection_status::complete;
  }
};

[[nodiscard]] const char* inspection_status_name(inspection_status) noexcept;

} // namespace ckit
