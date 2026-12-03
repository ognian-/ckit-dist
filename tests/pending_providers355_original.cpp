#include <ckit/core.hpp>
#include <ckit/grammar.hpp>
#include <ckit/inspection.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if(!(x)){fprintf(stderr,"c355-pending:%d: %s\n",__LINE__,#x);abort();} } while(false)
namespace {
using namespace ckit;
namespace gr=ckit::grammar;
constexpr uint64_t input_key=0x355100,stream_key=0x355101,provider_key=0x355102,answer_key=0x355103;
constexpr uint64_t unit_id=17;
struct fixture {
 region_handle root{},child{};nested_work_handle provider{};
 uint32_t publisher_index{},consumer_index{};
 effective_input_token token{};effective_grammarlet_input grammarlet{};effective_unit_input unit{};
 gr::requirement requirement{provider_key,false};
 gr::input_binding input{};gr::predicate bad_predicate{1,0,1,1};
 gr::clause clauses[2]{};gr::semantic_description description{};gr::semantic_bindings bindings{};
 gr::status last{gr::status::no_match};uint64_t consumer_calls{},provider_calls{},native_calls{};
};
result frame(text_view source,token const*,size_t,span* out,size_t capacity,size_t& count,void*) noexcept {
 if(!source.size||!capacity)return result::exhausted;
 out[0]={0,source.size};count=1;return result::ok;
}
void publish(context& c,delta& d,void* p) noexcept {
 auto& f=*static_cast<fixture*>(p);const auto support=c.read({},input_key);
 if(!support.present){d.block();return;}
 f.unit.support={{},{},input_key,support.version};
 effective_units_input packet{};packet.units=&f.unit;packet.unit_count=1;packet.complete=true;
 d.publish_effective_units(packet);CHECK(d.emit(stream_key,support.value,fact_domain::syntax));d.complete();
}
void provide(context& c,delta& d,void* p) noexcept {
 auto& f=*static_cast<fixture*>(p);++f.provider_calls;
 const auto input=c.effective();if(!input.present){d.block();return;}
 CHECK(input.token_count==1&&equal(c.owner().effective_text(input.handle,0),literal("seed")));
 // An authored, input-derived kernel value; not an injected C semantic verdict.
 fact_value value{};value.words[0]=10*c.owner().effective_text(input.handle,0).size;
 CHECK(d.emit(provider_key,value));d.complete();
}
gr::native_result calculate(context&,void* p,uint16_t action,fact_value const* inputs,size_t count,
                            fact_value& out,diagnostic&) noexcept {
 auto& f=*static_cast<fixture*>(p);++f.native_calls;CHECK(action==0&&count==1&&inputs);
 out.words[0]=inputs[0].words[0]+2;return gr::native_result::ready;
}
void consume(context& c,delta& d,void* p) noexcept {
 auto& f=*static_cast<fixture*>(p);++f.consumer_calls;
 f.last=gr::apply(f.description,f.bindings,c,d);
 if(f.last!=gr::status::matched)d.block();else d.complete();
}
options capacity(){
 options o{};o.prepared_input=true;o.frame_source=frame;
 o.budget.source_bytes=64;o.budget.regions=8;o.budget.tokens=16;o.budget.facts=64;o.budget.rules=2;
 o.budget.nested_work_items=4;o.budget.effective_tokens_per_region=4;
 o.budget.effective_spelling_bytes_per_region=64;
 o.budget.effective_source_slots=4;o.budget.effective_source_bytes=64;
 o.budget.memory_bytes=2*1024*1024;return o;
}
void run(graph& g){
 for(unsigned i=0;i<16;++i){const auto r=g.run(1);CHECK(r.status==result::ok&&!r.paused&&!r.errors);
  if(!r.topology_changed)return;
 }CHECK(false);
}
void answer(graph const& g,fixture const& f){
 const auto a=g.fact(f.root,answer_key);CHECK(a.present&&a.version&&a.value.words[0]==42);
}
void remap(graph& g,fixture& f){
 CHECK(g.effective_unit_count(f.root)==1);const auto child=g.effective_unit(f.root,0);
 CHECK(child.input==input_domain::effective&&child.parent==f.root&&child.unit_identity==unit_id);
 f.child=child.handle;const auto projection=g.effective(f.child);CHECK(projection.present&&projection.grammarlet_count==1);
 nested_binding binding{};binding.target={projection.handle,0};binding.selector=3;
 CHECK(g.bind_nested({provider_key,provide,&f},binding,f.provider)==result::ok);
 f.input={};f.input.nested=f.provider;
}
void reevaluate(graph& g,fixture& f,gr::status expected){
 const auto effects=f.native_calls;
 CHECK(g.refresh(f.consumer_index,f.root)==result::ok);
 delta prepared{};CHECK(g.prepare(f.consumer_index,f.root,prepared)==result::ok);
 CHECK(f.last==expected&&f.native_calls==effects);
 CHECK(g.commit(prepared)==result::ok&&!g.fact(f.root,answer_key).present);
}
struct wait_snapshot {
 region_handle reader{};nested_work_handle provider{};size_t matching{};inspection_dependency edge{};
 static bool capture(void* p,inspection_dependency const& offered) noexcept {
  auto& s=*static_cast<wait_snapshot*>(p);
  if(offered.reader.kind==inspection_work_kind::ordinary&&offered.reader.owner==s.reader&&
     offered.reader.rule_key==answer_key&&offered.space==inspection_namespace::nested&&
     offered.nested_owner==s.provider&&offered.key==provider_key){++s.matching;s.edge=offered;}
  return true;
 }
};
void captured_wait(graph const& g,fixture const& f){
 wait_snapshot snapshot{};snapshot.reader=f.root;snapshot.provider=f.provider;
 inspection_sink sink{};sink.user=&snapshot;sink.dependency=wait_snapshot::capture;
 const auto report=g.inspect_live(sink,{});CHECK(report.status==inspection_status::complete);
 // All queries below occur after the inspection callback has returned.
 CHECK(snapshot.matching==1&&snapshot.edge.owner_alive&&!snapshot.edge.current.present);
 CHECK(g.inspect(f.provider).handle==f.provider&&!g.fact(f.provider,provider_key).present);
}
void exercise(){
 fixture f{};f.token.kind=token_kind::identifier;f.token.use={0,4};f.token.generated={0,4};f.token.origin=1;
 f.grammarlet={0,1,UINT32_MAX,grammarlet_kind::region};
 f.unit.identity=unit_id;f.unit.kind=region_kind::declaration;f.unit.tokens=&f.token;f.unit.token_count=1;
 f.unit.generated_bytes=literal("seed");f.unit.byte_extent=4;f.unit.grammarlets=&f.grammarlet;
 f.unit.grammarlet_count=1;f.unit.retain_owner=true;
 f.clauses[0].native_action=0;f.clauses[0].emit=true;
 f.description={&f.requirement,1,f.clauses,1,answer_key,fact_domain::semantic};
 f.bindings.inputs=&f.input;f.bindings.count=1;f.bindings.action=calculate;
 f.bindings.user=&f;f.bindings.native_action_count=1;
 graph g{capacity()};CHECK(g.valid());
 CHECK(g.add_rule({stream_key,publish,&f,kind_mask(region_kind::source_chunk),true},&f.publisher_index)==result::ok);
 const token source_token{token_kind::identifier,{0,4}};const lexical_input lex{&source_token,1,false,nullptr,0};
 CHECK(g.set_source(literal("host"),lex)==result::ok&&g.region_count()==1);f.root=g.region(0).handle;
 fact_value source_support{};source_support.words[0]=1;
 CHECK(g.publish_fact({},input_key,source_support)==result::ok);run(g);remap(g,f);run(g);
 CHECK(g.fact(f.provider,provider_key).present);
 CHECK(g.add_rule({answer_key,consume,&f,kind_mask(region_kind::source_chunk),true},&f.consumer_index)==result::ok);
 run(g);CHECK(f.last==gr::status::matched);answer(g,f);

 // Whole-table preflight rejects an unused malformed trailing clause before ANY native effect.
 f.description.count=2;f.clauses[1].predicates=&f.bad_predicate;f.clauses[1].count=1;
 reevaluate(g,f,gr::status::invalid);
 f.description.count=1;f.input.owner=f.child; // nested+ordinary namespaces cannot both be selected.
 reevaluate(g,f,gr::status::invalid);f.input.owner={};
 CHECK(g.refresh(f.consumer_index,f.root)==result::ok);run(g);answer(g,f);

 // Quarantine withholds current authority; inspect the committed declared wait edge.
 const auto live=f.provider;const auto child=f.child;const auto old_value=g.fact(live,provider_key);
 CHECK(g.suspend_effective_unit(f.root,unit_id)==result::ok);
 CHECK(g.contains(child)&&g.inspect(live).handle==live&&!g.effective(child).present);
 const auto native_before=f.native_calls,consumer_before=f.consumer_calls;run(g);
 if(f.consumer_calls!=consumer_before)CHECK(f.consumer_calls>consumer_before&&f.last==gr::status::blocked);
 CHECK(f.native_calls==native_before&&!g.fact(f.root,answer_key).present);
 captured_wait(g,f);
 // Exact input may reactivate the old answer without rerunning its reader.
 CHECK(g.refresh(f.publisher_index,f.root)==result::ok);run(g);
 CHECK(g.effective_unit(f.root,0).handle==child&&g.contains(live));
 CHECK(g.fact(live,provider_key).present&&g.fact(live,provider_key).version==old_value.version);
 answer(g,f);

 // Refresh stales a prepared callback ticket without changing its lifetime identity.
 nested_delta stale_refresh{};CHECK(g.prepare(live,stale_refresh)==result::ok);
 CHECK(g.refresh(live)==result::ok&&!g.fact(live,provider_key).present);
 CHECK(g.commit(stale_refresh)!=result::ok&&!g.fact(live,provider_key).present);run(g);answer(g,f);

 nested_delta stale_retirement{};CHECK(g.prepare(live,stale_retirement)==result::ok);
 CHECK(g.suspend_effective_unit(f.root,unit_id)==result::ok);run(g);captured_wait(g,f);
 // Retire the callback while its input is pending; the input itself is neither consumed nor restored.
 CHECK(g.retire(live)==result::ok&&g.inspect(live).handle!=live);
 CHECK(g.contains(child)&&!g.effective(child).present&&!g.fact(live,provider_key).present);
 CHECK(g.commit(stale_retirement)!=result::ok&&!g.fact(live,provider_key).present);
 reevaluate(g,f,gr::status::invalid); // retired provider rejected before native, unlike live pending.
 CHECK(g.refresh(f.publisher_index,f.root)==result::ok);run(g);
 CHECK(g.effective_unit(f.root,0).handle==child);remap(g,f);
 CHECK(f.provider!=live&&!g.contains(live));run(g);
 CHECK(g.refresh(f.consumer_index,f.root)==result::ok);run(g);answer(g,f);
 nested_delta dead{};CHECK(g.prepare(live,dead)!=result::ok&&!g.contains(live));
 CHECK(g.counters().nested_work_live==1&&g.effective_unit_count(f.root)==1);
 printf("C355 pending providers workers=1 provider_calls=%llu consumer_calls=%llu native_calls=%llu; no concurrency claimed\n",
  (unsigned long long)f.provider_calls,(unsigned long long)f.consumer_calls,(unsigned long long)f.native_calls);
}
void fresh_pending_reader(){
 // A separate graph: the first consumer callback sees a genuinely pending provider.
 fixture f{};f.token.kind=token_kind::identifier;f.token.use={0,4};f.token.generated={0,4};f.token.origin=1;
 f.grammarlet={0,1,UINT32_MAX,grammarlet_kind::region};
 f.unit.identity=unit_id;f.unit.kind=region_kind::declaration;f.unit.tokens=&f.token;f.unit.token_count=1;
 f.unit.generated_bytes=literal("seed");f.unit.byte_extent=4;f.unit.grammarlets=&f.grammarlet;
 f.unit.grammarlet_count=1;f.unit.retain_owner=true;
 f.clauses[0].native_action=0;f.clauses[0].emit=true;
 f.description={&f.requirement,1,f.clauses,1,answer_key,fact_domain::semantic};
 f.bindings.inputs=&f.input;f.bindings.count=1;f.bindings.action=calculate;
 f.bindings.user=&f;f.bindings.native_action_count=1;
 graph g{capacity()};CHECK(g.valid());
 CHECK(g.add_rule({stream_key,publish,&f,kind_mask(region_kind::source_chunk),true},&f.publisher_index)==result::ok);
 const token source_token{token_kind::identifier,{0,4}};const lexical_input lex{&source_token,1,false,nullptr,0};
 CHECK(g.set_source(literal("host"),lex)==result::ok&&g.region_count()==1);f.root=g.region(0).handle;
 fact_value source_support{};source_support.words[0]=1;
 CHECK(g.publish_fact({},input_key,source_support)==result::ok);run(g);remap(g,f);run(g);
 const auto live=f.provider;const auto child=f.child;const auto value=g.fact(live,provider_key);
 CHECK(value.present&&value.value.words[0]==40);
 CHECK(g.suspend_effective_unit(f.root,unit_id)==result::ok);
 CHECK(g.contains(child)&&g.inspect(live).handle==live&&!g.effective(child).present&&!g.fact(live,provider_key).present);
 // Consumer registration happens only AFTER quarantine; it has no old output to reactivate.
 CHECK(g.add_rule({answer_key,consume,&f,kind_mask(region_kind::source_chunk),true},&f.consumer_index)==result::ok);
 CHECK(!f.consumer_calls&&!f.native_calls);
 delta waiting{};CHECK(g.prepare(f.consumer_index,f.root,waiting)==result::ok);
 CHECK(f.consumer_calls==1&&f.last==gr::status::blocked&&!f.native_calls);
 CHECK(g.commit(waiting)==result::ok&&!g.fact(f.root,answer_key).present);
 captured_wait(g,f);const auto waiting_calls=f.consumer_calls,native_before=f.native_calls;
 // No consumer refresh/enqueue follows publication: its declared missing read must wake it.
 CHECK(g.refresh(f.publisher_index,f.root)==result::ok);run(g);
 CHECK(g.effective_unit(f.root,0).handle==child&&g.inspect(live).handle==live);
 CHECK(g.fact(live,provider_key).present&&g.fact(live,provider_key).version==value.version);
 CHECK(f.consumer_calls>waiting_calls&&f.native_calls>native_before&&f.last==gr::status::matched);answer(g,f);
 CHECK(g.counters().nested_work_live==1&&g.effective_unit_count(f.root)==1);
 printf("C355 fresh pending reader workers=1 provider_calls=%llu consumer_calls=%llu native_calls=%llu; no concurrency claimed\n",
  (unsigned long long)f.provider_calls,(unsigned long long)f.consumer_calls,(unsigned long long)f.native_calls);
}
}
int main(){exercise();fresh_pending_reader();}
