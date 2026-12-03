#include "allocation_trace.hpp"
namespace {
bool armed{},overflow{};size_t used{},first{},ordinal{},refusal{},released_count{};
size_t clock_tick{},phase_peak{};
core352_alloc::attempt attempts[128]{};size_t releases[256]{};
bool admit(size_t bytes,size_t& slot) noexcept {
  slot=~size_t{0};if(!armed)return true;
  ++ordinal;if(used==128){overflow=true;return false;}
  slot=used++;attempts[slot]={bytes,0,false};return ordinal!=refusal;
}
void acquired(size_t slot,void* p) noexcept {
  if(slot!=~size_t{0}){attempts[slot].address=reinterpret_cast<uintptr_t>(p);attempts[slot].live=p!=nullptr;
    if(p)attempts[slot].acquired_event=++clock_tick;
    size_t live=0;for(size_t i=0;i<used;++i)if(attempts[i].live)live+=attempts[i].bytes;
    if(live>phase_peak)phase_peak=live;}
}
}
extern "C" void* __real_malloc(size_t);
extern "C" void* __real_calloc(size_t,size_t);
extern "C" void __real_free(void*);
extern "C" void* __wrap_malloc(size_t bytes) noexcept {
  size_t slot;if(!admit(bytes,slot))return nullptr;
  void* p=__real_malloc(bytes);acquired(slot,p);return p;
}
extern "C" void* __wrap_calloc(size_t count,size_t bytes) noexcept {
  const bool wraps=bytes && count>~size_t{0}/bytes;
  size_t slot;if(!admit(wraps?~size_t{0}:count*bytes,slot))return nullptr;
  void* p=__real_calloc(count,bytes);acquired(slot,p);return p;
}
extern "C" void __wrap_free(void* p) noexcept {
  if(p){const auto address=reinterpret_cast<uintptr_t>(p);
    for(size_t i=0;i<used;++i)if(attempts[i].live && attempts[i].address==address){
      attempts[i].live=false;attempts[i].released_event=++clock_tick;
      if(released_count<256)releases[released_count++]=i;else overflow=true;break;}}
  __real_free(p);
}
namespace core352_alloc {
void reset() noexcept {armed=false;overflow=false;used=first=ordinal=refusal=released_count=clock_tick=phase_peak=0;}
void begin(size_t refuse_ordinal) noexcept {first=used;ordinal=0;refusal=refuse_ordinal;phase_peak=live_bytes();armed=true;}
size_t stop() noexcept {armed=false;return ordinal;}
size_t phase_begin() noexcept {return first;}
size_t attempt_count() noexcept {return used;}
attempt row(size_t i) noexcept {return i<used?attempts[i]:attempt{};}
size_t live_count() noexcept {size_t n=0;for(size_t i=0;i<used;++i)n+=attempts[i].live;return n;}
size_t live_bytes() noexcept {size_t n=0;for(size_t i=0;i<used;++i)if(attempts[i].live)n+=attempts[i].bytes;return n;}
size_t phase_peak_bytes() noexcept {return phase_peak;}
size_t release_count() noexcept {return released_count;}
size_t released(size_t i) noexcept {return i<released_count?releases[i]:~size_t{0};}
bool overflowed() noexcept {return overflow;}
}
