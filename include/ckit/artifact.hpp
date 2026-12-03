#pragma once

#include <ckit/core.hpp>

namespace ckit {

// Transport status only. A decoded shape proves neither semantic completion nor
// source currentness, payload-bank validity, ownership, lifetime or committability.
enum class artifact_read_status : uint8_t { absent, invalid, decoded };

template<class T> struct artifact_observation {
  uint64_t fact_version{};
  T value{};
};
template<class T> struct artifact_descriptor {
  uint64_t key{};
  fact_domain domain{fact_domain::semantic};
  bool (*decode)(fact_value const&, T&) noexcept{};
};

// Shape-check a caller-observed fact without reading the graph or capturing a
// dependency. Publication version zero and zero payloads remain valid shapes.
// Decode into private staging; every non-decoded result leaves output intact.
// A decoder must not alias output through external state. Its external mutations
// are not rolled back, and no payload lifetime is extended by this observation.
template<class T>
artifact_read_status check_artifact(fact_view const& fact, fact_domain domain,
    bool (*decode)(fact_value const&, T&) noexcept,
    artifact_observation<T>& output) noexcept {
  if (!decode || (domain != fact_domain::syntax && domain != fact_domain::semantic))
    return artifact_read_status::invalid;
  if (!fact.present) return artifact_read_status::absent;
  if (fact.domain != domain) return artifact_read_status::invalid;
  artifact_observation<T> staged{};
  if (!decode(fact.value, staged.value)) return artifact_read_status::invalid;
  staged.fact_version = fact.version;
  output = staged;
  return artifact_read_status::decoded;
}

// Preflight the descriptor before any read. The existing context captures even
// absence; the caller chooses whether to block, reject or inspect that outcome.
// Conditional authored prerequisites must invoke only their selected reads.
// Read limits and stale-work rejection remain the graph commit's responsibility.
template<class T>
artifact_read_status read_artifact(context& context, region_handle owner,
    artifact_descriptor<T> const& descriptor,
    artifact_observation<T>& output) noexcept {
  if (!descriptor.decode || (descriptor.domain != fact_domain::syntax &&
                             descriptor.domain != fact_domain::semantic))
    return artifact_read_status::invalid;
  return check_artifact(context.read(owner, descriptor.key), descriptor.domain,
                        descriptor.decode, output);
}
// Match context::read's constrained nested overload: {} still selects the
// region/global namespace, while an explicitly typed nested handle selects work.
template<class T, class H> requires (__is_same(H, nested_work_handle))
artifact_read_status read_artifact(context& context, H owner,
    artifact_descriptor<T> const& descriptor,
    artifact_observation<T>& output) noexcept {
  if (!descriptor.decode || (descriptor.domain != fact_domain::syntax &&
                             descriptor.domain != fact_domain::semantic))
    return artifact_read_status::invalid;
  return check_artifact(context.read(owner, descriptor.key), descriptor.domain,
                        descriptor.decode, output);
}

} // namespace ckit
