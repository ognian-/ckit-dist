#pragma once
#include <ckit/core.hpp>
#include <ckit/grammar.hpp>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// EXTERNAL ORIGINAL CANDIDATE. Not applied, compiled or executed.
// Fixtures exercise the generic kernel; injected inputs below are labelled as
// such and are not evidence of source-derived C consumer semantics.
namespace nested_fixture {
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"nested_work:%s:%d: %s\n",__FILE__,__LINE__,#x); abort(); } } while(false)
constexpr uint64_t projection_key=101, value_key=102, extra_key=103,
                   sum_key=104, injected_kernel_input=105;
inline ckit::fact_value number(uint64_t n) noexcept { ckit::fact_value v{}; v.words[0]=n; return v; }
inline ckit::options options(size_t nested=12, size_t work=256) noexcept {
  ckit::options o{};o.initial_candidates=7;o.budget.source_bytes=512;
  o.budget.regions=8;o.budget.tokens=128;o.budget.facts=96;o.budget.rules=4;
  o.budget.memory_bytes=4*1024*1024;o.budget.effective_tokens_per_region=64;
  o.budget.nested_work_items=nested;o.budget.work_steps=work;return o;
}
struct projection_state { ckit::effective_token tokens[64]{}; uint64_t calls{}; };
inline void project(ckit::context& c,ckit::delta& d,void* user) noexcept {
  auto& s=*static_cast<projection_state*>(user);++s.calls;
  const auto owner=c.subject();CHECK(c.token_count()<=64);
  for(size_t i=0;i<c.token_count();++i) {
    const auto token=c.token_at(i);
    const ckit::span local{token.source.begin-owner.source.begin,token.source.end-owner.source.begin};
    s.tokens[i]={token.kind,local,{owner.handle,local}};
  }
  d.project(s.tokens,c.token_count());CHECK(d.emit(projection_key,number(1)));d.complete();
}
inline void settle(ckit::graph& g,size_t workers=1) noexcept {
  for(unsigned i=0;i<16;++i) { const auto r=g.run(workers);CHECK(r.status==ckit::result::ok);if(!r.topology_changed)return; }
  CHECK(false);
}
inline ckit::region_handle install(ckit::graph& g,projection_state& s,uint32_t& projector) noexcept {
  CHECK(g.add_rule({11,project,&s},&projector)==ckit::result::ok);
  CHECK(g.set_source(ckit::literal("unit({left;}{right;});"))==ckit::result::ok);
  CHECK(g.region_count()==1);settle(g);const auto h=g.region(0).handle;
  CHECK(g.effective(h).present);return h;
}
inline ckit::effective_grammarlet_handle brace(ckit::graph const& g,ckit::region_handle h,unsigned wanted) noexcept {
  const auto p=g.effective(h);CHECK(p.present);
  for(size_t i=0;i<p.grammarlet_count;++i) {
    const auto v=g.effective_grammarlet(p.handle,i);
    if(v.kind==ckit::grammarlet_kind::braces && !wanted--)return v.handle;
  }
  CHECK(false);return {};
}
struct overlap {
  unsigned arrived{},active{},peak{},serial_active{},serial_calls{};
  bool rendezvous{};
};
inline void enter(overlap& s,bool serial) noexcept {
  if(serial) {
    CHECK(__atomic_exchange_n(&s.serial_active,1u,__ATOMIC_SEQ_CST)==0);
    CHECK(__atomic_load_n(&s.active,__ATOMIC_SEQ_CST)==0);
    ++s.serial_calls;return;
  }
  const auto active=__atomic_add_fetch(&s.active,1u,__ATOMIC_SEQ_CST);
  CHECK(__atomic_load_n(&s.serial_active,__ATOMIC_SEQ_CST)==0);
  auto peak=__atomic_load_n(&s.peak,__ATOMIC_SEQ_CST);
  while(peak<active&&!__atomic_compare_exchange_n(&s.peak,&peak,active,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST)) {}
  if(!s.rendezvous)return;
  __atomic_add_fetch(&s.arrived,1u,__ATOMIC_SEQ_CST);
  timespec start{};CHECK(clock_gettime(CLOCK_MONOTONIC,&start)==0);
  while(__atomic_load_n(&s.arrived,__ATOMIC_SEQ_CST)<2) {
    timespec now{};CHECK(clock_gettime(CLOCK_MONOTONIC,&now)==0);
    // This deadline only diagnoses a serialized/deadlocked rendezvous. It is
    // not a speed, latency or throughput acceptance threshold.
    CHECK(now.tv_sec-start.tv_sec<10);sched_yield();
  }
}
inline void leave(overlap& s,bool serial) noexcept {
  if(serial)__atomic_store_n(&s.serial_active,0u,__ATOMIC_SEQ_CST);
  else CHECK(__atomic_sub_fetch(&s.active,1u,__ATOMIC_SEQ_CST)<2);
}
struct task {
  uint64_t value{},calls{};
  ckit::nested_work_handle input{};
  ckit::region_handle region{};
  uint64_t required_key{};
  overlap* concurrent{};
  bool serial{},omit_extra{},reject{},forbidden{};
  unsigned illegal{},extras{};
};
inline void apply(ckit::context& c,ckit::delta& d,void* user) noexcept {
  auto& s=*static_cast<task*>(user);CHECK(!s.forbidden);++s.calls;
  const auto view=c.nested_subject();CHECK(view.handle&&view.owner==c.subject().handle);
  if(s.concurrent)enter(*s.concurrent,s.serial);
  if(s.reject) { d.fail("nested fixture rejection");if(s.concurrent)leave(*s.concurrent,s.serial);return; }
  auto value=s.value;
  if(s.required_key) {
    ckit::fact_value input{};
    const bool ready=s.input?c.require(s.input,s.required_key,input):c.require(s.region,s.required_key,input);
    if(!ready) { d.block();if(s.concurrent)leave(*s.concurrent,s.serial);return; }
    value+=input.words[0];
  }
  CHECK(d.emit(value_key,number(value)));
  if(!s.omit_extra)CHECK(d.emit(extra_key,number(value+1)));
  for(unsigned i=0;i<s.extras;++i)CHECK(d.emit(200+i,number(i)));
  if(s.illegal==1)d.narrow(1);
  if(s.illegal==2)(void)d.narrow_grammarlet(0,1);
  if(s.illegal==3)(void)d.narrow_effective_grammarlet(view.target,1);
  if(s.illegal==4)d.project(nullptr,0);
  if(s.illegal==5)d.carve_source(false);
  if(s.illegal==6) {
    // Two initial outputs plus these six fill max_outputs; ninth must fail.
    for(unsigned i=0;i<6;++i)CHECK(d.emit(200+i,number(i)));
    CHECK(!d.emit(206,number(6)));
  }
  d.complete();if(s.concurrent)leave(*s.concurrent,s.serial);
}
inline ckit::nested_work_handle bind(ckit::graph& g,ckit::effective_grammarlet_handle target,
    uint32_t selector,task& s,ckit::nested_isolation isolation=ckit::nested_isolation::private_staging) noexcept {
  ckit::nested_work_handle h{};
  CHECK(g.bind_nested({21,apply,&s,isolation},{target,selector},h)==ckit::result::ok&&h);
  return h;
}
struct join {
  ckit::nested_work_handle left{},right{};
  uint64_t calls{};
};
inline ckit::grammar::native_result add(ckit::context&,void*,uint16_t,
    ckit::fact_value const* input,size_t count,ckit::fact_value& out,ckit::diagnostic&) noexcept {
  CHECK(count==2);out=number(input[0].words[0]+input[1].words[0]);
  return ckit::grammar::native_result::ready;
}
inline void joined(ckit::context& c,ckit::delta& d,void* user) noexcept {
  auto& s=*static_cast<join*>(user);++s.calls;
  if(!s.left||!s.right) { d.block();return; }
  namespace g=ckit::grammar;
  const g::requirement requirements[]{{value_key},{value_key}};
  const g::clause clauses[]{{nullptr,0,0,g::no_input,{},false,true}};
  const g::semantic_description description{requirements,2,clauses,1,sum_key};
  const g::input_binding inputs[]{{{},true,s.left},{{},true,s.right}};
  const auto status=g::apply(description,{inputs,2,{},add,nullptr,1},c,d);
  if(status==g::status::matched)d.complete();
  else if(status==g::status::blocked)d.block();
  else d.fail("nested fixture join failed");
}
inline void commit(ckit::graph& g,ckit::nested_work_handle h) noexcept {
  ckit::nested_delta d;CHECK(g.prepare(h,d)==ckit::result::ok);CHECK(g.commit(d)==ckit::result::ok);
}
} // namespace nested_fixture
