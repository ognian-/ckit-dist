#include <ckit/inspection.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Original kernel fixtures intentionally inject a graph-wide input. They do
// not establish source-derived C semantics; the C/Driver tests do that.
namespace {
[[noreturn]] void fail(const char* expression,int line) noexcept {
  fprintf(stderr,"live_graph_inspection:%d: %s\n",line,expression);abort();
}
#define CHECK(x) do {if(!(x))fail(#x,__LINE__);}while(false)
constexpr uint64_t projected_key=0x8231000000000001ULL;
constexpr uint64_t source_key=0x8231000000000002ULL;
constexpr uint64_t injected_key=0x8231000000000003ULL;
constexpr uint64_t answer_key=0x8231000000000004ULL;
constexpr uint64_t producer_rule_key=0x8231000000000010ULL;
constexpr uint64_t consumer_rule_key=0x8231000000000011ULL;
constexpr uint64_t nested_rule_key=0x8231000000000012ULL;
ckit::fact_value number(uint64_t n) noexcept {ckit::fact_value v{};v.words[0]=n;return v;}

struct capture {
  ckit::inspection_region regions[16]{};size_t region_count{};
  ckit::inspection_grammarlet grammarlets[128]{};size_t grammarlet_count{};
  ckit::inspection_work work[128]{};size_t work_count{};
  ckit::inspection_fact facts[128]{};size_t fact_count{};
  ckit::inspection_dependency dependencies[128]{};size_t dependency_count{};
  ckit::inspection_projection_dependency projections[128]{};size_t projection_count{};
};
bool region(void* p,ckit::inspection_region const& x) noexcept {
  auto& c=*static_cast<capture*>(p);CHECK(c.region_count<16);c.regions[c.region_count++]=x;return true;
}
bool grammarlet(void* p,ckit::inspection_grammarlet const& x) noexcept {
  auto& c=*static_cast<capture*>(p);CHECK(c.grammarlet_count<128);c.grammarlets[c.grammarlet_count++]=x;return true;
}
bool work(void* p,ckit::inspection_work const& x) noexcept {
  auto& c=*static_cast<capture*>(p);CHECK(c.work_count<128);c.work[c.work_count++]=x;return true;
}
bool fact(void* p,ckit::inspection_fact const& x) noexcept {
  auto& c=*static_cast<capture*>(p);CHECK(c.fact_count<128);c.facts[c.fact_count++]=x;return true;
}
bool dependency(void* p,ckit::inspection_dependency const& x) noexcept {
  auto& c=*static_cast<capture*>(p);CHECK(c.dependency_count<128);c.dependencies[c.dependency_count++]=x;return true;
}
bool projection(void* p,ckit::inspection_projection_dependency const& x) noexcept {
  auto& c=*static_cast<capture*>(p);CHECK(c.projection_count<128);c.projections[c.projection_count++]=x;return true;
}
ckit::inspection_sink sink(capture& c) noexcept {return {&c,region,grammarlet,work,fact,dependency,projection};}
ckit::inspection_report inspect(ckit::graph const& g,capture& c) noexcept {
  c={};const auto out=g.inspect_live(sink(c),{});CHECK(out.status==ckit::inspection_status::complete);
  CHECK(out.records==out.regions+out.grammarlets+out.work+out.facts+out.dependencies+out.projection_dependencies);
  CHECK(out.regions==c.region_count&&out.grammarlets==c.grammarlet_count&&out.work==c.work_count);
  CHECK(out.facts==c.fact_count&&out.dependencies==c.dependency_count&&out.projection_dependencies==c.projection_count);
  CHECK(out.source_revision==g.source_revision()&&out.topology_revision==g.topology_revision());return out;
}
bool ordinary(ckit::inspection_work_identity const& id,ckit::region_handle owner,uint32_t rule) noexcept {
  return id.kind==ckit::inspection_work_kind::ordinary&&id.owner==owner&&id.rule_index==rule;
}
bool nested(ckit::inspection_work_identity const& id,ckit::nested_work_handle h) noexcept {
  return id.kind==ckit::inspection_work_kind::nested&&id.nested==h;
}
const ckit::inspection_dependency* find_global(capture const& c,uint64_t reader_key,uint64_t target_key) noexcept {
  for(size_t i=0;i<c.dependency_count;++i) {
    const auto& d=c.dependencies[i];if(d.reader.rule_key==reader_key&&d.space==ckit::inspection_namespace::global&&d.key==target_key)return &d;
  }
  return nullptr;
}
const ckit::inspection_fact* find_region_fact(capture const& c,ckit::region_handle owner,uint64_t key) noexcept {
  for(size_t i=0;i<c.fact_count;++i) {
    const auto& f=c.facts[i];if(f.space==ckit::inspection_namespace::region&&f.owner==owner&&f.key==key)return &f;
  }
  return nullptr;
}

ckit::options options() noexcept {
  ckit::options o{};o.initial_candidates=7;o.budget.source_bytes=512;o.budget.regions=8;
  o.budget.tokens=128;o.budget.facts=128;o.budget.rules=4;o.budget.memory_bytes=4*1024*1024;
  o.budget.effective_tokens_per_region=32;o.budget.nested_work_items=16;return o;
}
void settle(ckit::graph& g,size_t workers) noexcept {
  for(unsigned n=0;n<16;++n){const auto r=g.run(workers);CHECK(r.status==ckit::result::ok);if(!r.topology_changed)return;}CHECK(false);
}
struct projection_state {ckit::effective_token tokens[8][32]{};};
void project(ckit::context& c,ckit::delta& d,void* opaque) noexcept {
  auto& p=*static_cast<projection_state*>(opaque);const auto owner=c.subject();
  CHECK(owner.handle.slot<8&&c.token_count()<=32);
  for(size_t i=0;i<c.token_count();++i){const auto t=c.token_at(i);const ckit::span local{t.source.begin-owner.source.begin,t.source.end-owner.source.begin};p.tokens[owner.handle.slot][i]={t.kind,local,{owner.handle,local}};}
  d.project(p.tokens[owner.handle.slot],c.token_count());CHECK(d.emit(projected_key,number(1),ckit::fact_domain::syntax));d.complete();
}
struct producer_state {ckit::region_handle owner{};uint64_t value{40},calls{};};
void produce(ckit::context& c,ckit::delta& d,void* opaque) noexcept {
  auto& s=*static_cast<producer_state*>(opaque);if(c.subject().handle!=s.owner){d.complete();return;}
  ++s.calls;CHECK(d.emit(source_key,number(s.value)));d.complete();
}
struct reader_state {ckit::region_handle owner{},source{};uint64_t calls{};};
void read_answer(ckit::context& c,ckit::delta& d,void* opaque) noexcept {
  auto& s=*static_cast<reader_state*>(opaque);if(c.subject().handle!=s.owner){d.complete();return;}
  ++s.calls;(void)c.effective();const auto a=c.read(s.source,source_key),b=c.read(ckit::region_handle{},injected_key);
  if(!a.present||!b.present){d.block();return;}CHECK(d.emit(answer_key,number(a.value.words[0]+b.value.words[0])));d.complete();
}
struct fixture {
  ckit::graph graph{options()};projection_state p{};producer_state producer{};reader_state reader{};
  uint32_t projector{},producer_index{},consumer_index{};ckit::region_handle spare{};
  explicit fixture(size_t workers) noexcept {
    CHECK(graph.valid()&&graph.add_rule({1,project,&p},&projector)==ckit::result::ok);
    CHECK(graph.set_source(ckit::literal("source;consumer({left;}{right;});spare;"))==ckit::result::ok);
    settle(graph,workers);CHECK(graph.region_count()==3);
    producer.owner=graph.region(0).handle;reader.owner=graph.region(1).handle;reader.source=producer.owner;spare=graph.region(2).handle;
    CHECK(graph.add_rule({producer_rule_key,produce,&producer},&producer_index)==ckit::result::ok);
    CHECK(graph.add_rule({consumer_rule_key,read_answer,&reader},&consumer_index)==ckit::result::ok);settle(graph,workers);
  }
};

void real_reads_wait_wakeup_and_currentness(size_t workers) noexcept {
  fixture f{workers};auto& g=f.graph;capture before{},after{},again{};
  const auto first=inspect(g,before);CHECK(first.regions==3&&before.dependency_count>=2);
  const auto* missing=find_global(before,consumer_rule_key,injected_key);
  CHECK(missing&&ordinary(missing->reader,f.reader.owner,f.consumer_index)&&missing->owner_alive&&!missing->current.present);
  const auto* produced=find_region_fact(before,f.producer.owner,source_key);
  CHECK(produced&&produced->owner_alive&&produced->current.present&&produced->current.value.words[0]==40);
  CHECK(produced->has_producer&&ordinary(produced->producer,f.producer.owner,f.producer_index)&&produced->producer.rule_key==producer_rule_key);
  CHECK(!g.fact(f.reader.owner,answer_key).present);
  bool blocked=false,projection_read=false;
  for(size_t i=0;i<before.work_count;++i)if(ordinary(before.work[i].identity,f.reader.owner,f.consumer_index))blocked=before.work[i].state==ckit::availability::blocked;
  for(size_t i=0;i<before.projection_count;++i)if(ordinary(before.projections[i].reader,f.reader.owner,f.consumer_index)){
    const auto& p=before.projections[i];projection_read=p.owner==f.reader.owner&&p.owner_alive&&p.current.present&&p.observed_version==p.current.handle.version;
  }
  CHECK(blocked&&projection_read);
  CHECK(g.publish_fact(ckit::region_handle{},injected_key,number(2))==ckit::result::ok);settle(g,workers);
  CHECK(g.fact(f.reader.owner,answer_key).value.words[0]==42);inspect(g,after);
  const auto* present=find_global(after,consumer_rule_key,injected_key);CHECK(present&&present->current.present&&present->current.value.words[0]==2);
  const auto old_source=g.fact(f.producer.owner,source_key);const auto calls=f.producer.calls;
  ckit::delta stale;CHECK(g.prepare(f.consumer_index,f.reader.owner,stale)==ckit::result::ok);
  CHECK(g.publish_fact(ckit::region_handle{},injected_key,number(3))==ckit::result::ok);
  CHECK(!g.fact(f.reader.owner,answer_key).present&&g.fact(f.producer.owner,source_key).version==old_source.version);
  CHECK(g.commit(stale)==ckit::result::stale);settle(g,workers);CHECK(g.fact(f.reader.owner,answer_key).value.words[0]==43&&f.producer.calls==calls);
  const auto counter=g.counters();const auto view=g.inspect(f.spare);const auto seen=inspect(g,again);capture repeated{};const auto twice=inspect(g,repeated);
  CHECK(counter.rule_calls==g.counters().rule_calls&&counter.committed==g.counters().committed);
  CHECK(counter.source_revision==g.counters().source_revision&&seen.records==twice.records&&seen.dependencies==twice.dependencies);
  CHECK(g.inspect(f.spare).handle==view.handle&&g.inspect(f.spare).content_version==view.content_version);
  CHECK(strcmp(ckit::inspection_status_name(ckit::inspection_status::complete),"")!=0);
}

void nested_identity_and_retirement(size_t workers) noexcept {
  fixture f{workers};auto& g=f.graph;CHECK(g.publish_fact(ckit::region_handle{},injected_key,number(2))==ckit::result::ok);settle(g,workers);
  const auto p=g.effective(f.reader.owner);CHECK(p.present);
  reader_state child=f.reader;ckit::nested_work_handle h{};
  CHECK(g.bind_nested({nested_rule_key,read_answer,&child,ckit::nested_isolation::private_staging},{{p.handle,0},17},h)==ckit::result::ok);settle(g,workers);
  CHECK(g.fact(h,answer_key).present&&g.fact(h,answer_key).value.words[0]==42);
  capture c{};inspect(g,c);bool found=false,has_fact=false,has_edge=false;
  for(size_t i=0;i<c.work_count;++i)if(nested(c.work[i].identity,h)){
    const auto& w=c.work[i];CHECK(w.identity.owner==f.reader.owner&&w.identity.rule_key==nested_rule_key&&w.target.projection==p.handle&&w.target.index==0&&w.selector==17&&w.state==ckit::availability::complete);found=true;
  }
  for(size_t i=0;i<c.fact_count;++i)if(c.facts[i].space==ckit::inspection_namespace::nested&&c.facts[i].nested_owner==h&&c.facts[i].key==answer_key){const auto& x=c.facts[i];CHECK(x.current.present&&x.current.value.words[0]==42&&x.owner_alive&&x.has_producer&&nested(x.producer,h));has_fact=true;}
  for(size_t i=0;i<c.dependency_count;++i)if(nested(c.dependencies[i].reader,h)&&c.dependencies[i].key==injected_key){CHECK(c.dependencies[i].space==ckit::inspection_namespace::global&&c.dependencies[i].current.present);has_edge=true;}
  CHECK(found&&has_fact&&has_edge);ckit::nested_delta stale;CHECK(g.prepare(h,stale)==ckit::result::ok);
  CHECK(g.retire(h)==ckit::result::ok&&!g.contains(h)&&g.commit(stale)==ckit::result::stale);
  capture retired{};inspect(g,retired);
  for(size_t i=0;i<retired.work_count;++i)CHECK(!nested(retired.work[i].identity,h));
  for(size_t i=0;i<retired.dependency_count;++i)CHECK(!nested(retired.dependencies[i].reader,h));
  for(size_t i=0;i<retired.fact_count;++i)if(retired.facts[i].space==ckit::inspection_namespace::nested&&retired.facts[i].nested_owner==h)CHECK(!retired.facts[i].current.present);
  ckit::nested_work_handle replacement{};CHECK(g.bind_nested({nested_rule_key,read_answer,&child,ckit::nested_isolation::private_staging},{{p.handle,0},18},replacement)==ckit::result::ok&&replacement!=h);settle(g,workers);
  CHECK(!g.contains(h)&&g.fact(replacement,answer_key).value.words[0]==42);
  capture projected{};inspect(g,projected);bool raw=false,effective=false;
  for(size_t i=0;i<projected.grammarlet_count;++i){const auto& x=projected.grammarlets[i];if(x.owner!=f.reader.owner)continue;CHECK(x.source.begin>=g.inspect(x.owner).source.begin&&x.source.end<=g.inspect(x.owner).source.end);if(x.effective){CHECK(x.projection_version==p.handle.version);effective=true;}else{CHECK(x.projection_version==0);raw=true;}}
  CHECK(raw&&effective);
}

bool reject_region(void*,ckit::inspection_region const&) noexcept {return false;}
struct guard_probe {ckit::graph* graph{};uint32_t rule{};ckit::region_handle owner{};bool called{};};
bool guard_region(void* opaque,ckit::inspection_region const&) noexcept {
  auto& p=*static_cast<guard_probe*>(opaque);if(p.called)return true;p.called=true;
  CHECK(p.graph->inspect_live({},{}).status==ckit::inspection_status::busy);
  CHECK(p.graph->contains(p.owner));CHECK(p.graph->append(ckit::literal("mutation;"))!=ckit::result::ok);
  CHECK(p.graph->publish_fact(ckit::region_handle{},injected_key,number(99))!=ckit::result::ok);
  ckit::delta d;CHECK(p.graph->prepare(p.rule,p.owner,d)!=ckit::result::ok);CHECK(p.graph->run().status!=ckit::result::ok);return true;
}
struct busy_probe {ckit::inspection_status status{ckit::inspection_status::complete};};
void inspect_during_rule(ckit::context& c,ckit::delta& d,void* opaque) noexcept {
  static_cast<busy_probe*>(opaque)->status=c.owner().inspect_live({},{}).status;d.complete();
}
void bounds_stop_and_guards() noexcept {
  fixture f{1};auto& g=f.graph;const auto baseline=g.counters();
  const auto zero=g.inspect_live({}, {0});CHECK(zero.status==ckit::inspection_status::record_limit&&zero.records==0);
  const auto one=g.inspect_live({}, {1});CHECK(one.status==ckit::inspection_status::record_limit&&one.records==1);
  ckit::inspection_sink stop{};stop.region=reject_region;const auto stopped=g.inspect_live(stop,{});
  CHECK(stopped.status==ckit::inspection_status::sink_stopped&&stopped.regions==1&&stopped.records>=1);
  const auto full=g.inspect_live({},{});CHECK(full.status==ckit::inspection_status::complete&&full.records>1);
  const auto exact=g.inspect_live({}, {full.records});CHECK(exact.status==ckit::inspection_status::complete&&exact.records==full.records);
  guard_probe probe{&g,f.consumer_index,f.reader.owner};ckit::inspection_sink guarded{};guarded.user=&probe;guarded.region=guard_region;
  CHECK(g.inspect_live(guarded,{}).status==ckit::inspection_status::complete&&probe.called);
  CHECK(g.source_revision()==baseline.source_revision&&g.counters().rule_calls==baseline.rule_calls&&!g.fact({},injected_key).present);
  busy_probe during{};uint32_t rule{};CHECK(g.add_rule({99,inspect_during_rule,&during},&rule)==ckit::result::ok);settle(g,1);CHECK(during.status==ckit::inspection_status::busy);
  auto tiny=options();tiny.budget.memory_bytes=0;ckit::graph invalid{tiny};CHECK(!invalid.valid());CHECK(invalid.inspect_live({},{}).status==ckit::inspection_status::invalid_graph);
}
}
int main() {
  real_reads_wait_wakeup_and_currentness(1);real_reads_wait_wakeup_and_currentness(4);
  nested_identity_and_retirement(1);nested_identity_and_retirement(4);bounds_stop_and_guards();
  puts("live graph inspection: actual missing/current reads, producers, nested generations, projection reads, bounds and guards PASS");
}
