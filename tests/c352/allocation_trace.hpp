#pragma once
#include <stddef.h>
#include <stdint.h>
namespace core352_alloc {
struct attempt {size_t bytes{};uintptr_t address{};bool live{};size_t acquired_event{},released_event{};};
// Fixed observer storage only. Hooks never call a storage API or inspect banks.
void reset() noexcept;
void begin(size_t refuse_ordinal=0) noexcept;
size_t stop() noexcept;
size_t phase_begin() noexcept;
size_t attempt_count() noexcept;
attempt row(size_t) noexcept;
size_t live_count() noexcept;
size_t live_bytes() noexcept;
size_t phase_peak_bytes() noexcept;
size_t release_count() noexcept;
size_t released(size_t) noexcept;
bool overflowed() noexcept;
}
