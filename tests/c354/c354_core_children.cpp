#include <ckit/core.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if(!(x)){fprintf(stderr,"c354-core-children:%d: %s\n",__LINE__,#x);abort();} } while(false)
namespace {
using namespace ckit;
constexpr uint64_t stream_key=0x35401,syntax_key=0x35402,name_key=0x35403,answer_key=0x35404;
constexpr uint64_t source_keys[2]{0x35410,0x35411},gate_keys[2]{0x35420,0x35421};
constexpr uint64_t child_ids[2]{0,903};
struct intervals {uint64_t calls{},active{},peak{};};
struct interval {
 intervals& value;
 explicit interval(intervals& v):value{v}{
  __atomic_fetch_add(&value.calls,uint64_t{1},__ATOMIC_RELAXED);
  const auto active=__atomic_add_fetch(&value.active,uint64_t{1},__ATOMIC_RELAXED);
  auto peak=__atomic_load_n(&value.peak,__ATOMIC_RELAXED);
  while(peak<active&&!__atomic_compare_exchange_n(&value.peak,&peak,active,false,__ATOMIC_RELAXED,__ATOMIC_RELAXED)){}
 }
 ~interval(){__atomic_fetch_sub(&value.active,uint64_t{1},__ATOMIC_RELAXED);}
};
struct fixture {
 region_handle root{},children[2]{};
 uint32_t publisher{},query{};bool query_bound{};
 char spelling[2][4098]{};effective_input_token tokens[2][2]{};
 effective_unit_input units[2]{};
 effective_grammarlet_input root_grammarlets[2]{};
 uint64_t source_versions[2]{},epoch{1},syntax_calls[2]{},name_calls[2]{};
 intervals actual{};
};
unsigned child_index(uint64_t identity){for(unsigned i=0;i<2;++i)if(identity==child_ids[i])return i;CHECK(false);return 0;}
void text(fixture& f,unsigned i,const char* source){
 CHECK(strlen(source)<sizeof f.spelling[i]);strcpy(f.spelling[i],source);
 const size_t bytes=strlen(source);f.units[i]={};f.units[i].identity=child_ids[i];
 f.units[i].kind=region_kind::declaration;f.units[i].tokens=f.tokens[i];
 f.units[i].generated_bytes={f.spelling[i],bytes};f.units[i].byte_extent=bytes;f.units[i].retain_owner=true;
 size_t count{};for(size_t p=0;p<bytes;){
  if(source[p]==' '){++p;continue;}const auto begin=p;while(p<bytes&&source[p]!=' ')++p;
  CHECK(count<2);auto& token=f.tokens[i][count++];token={};token.kind=token_kind::identifier;
  token.use={begin,p};token.generated={begin,p};token.origin=1000+i;
 }f.units[i].token_count=count;CHECK(count);
 auto& root=f.root_grammarlets[i];root={};
 root.first_token=0;root.token_count=static_cast<uint32_t>(f.units[i].token_count);
 root.parent=UINT32_MAX;root.kind=grammarlet_kind::region;
 f.units[i].grammarlets=&root;f.units[i].grammarlet_count=1;
}
result frame(text_view input,token const*,size_t,span* output,size_t capacity,size_t& count,void*) noexcept {
 if(!input.size||!capacity)return result::exhausted;output[0]={0,input.size};count=1;return result::ok;
}
void publisher(context& c,delta& d,void* p) noexcept {
 auto& f=*static_cast<fixture*>(p);interval counted{f.actual};
 CHECK(c.subject().input==input_domain::raw&&c.subject().kind==region_kind::source_chunk);
 for(unsigned i=0;i<2;++i){const auto support=c.read({},source_keys[i]);if(!support.present){d.block();return;}
  f.units[i].support={{},{},source_keys[i],support.version};
 }
 effective_units_input children{};children.units=f.units;children.unit_count=2;children.complete=true;
 d.publish_effective_units(children);fact_value membership{};membership.words[0]=f.epoch;membership.words[1]=2;
 CHECK(d.emit(stream_key,membership,fact_domain::syntax));d.complete();
}
void neutral(context& c,delta& d,void* p) noexcept {
 auto& f=*static_cast<fixture*>(p);interval counted{f.actual};const auto subject=c.subject();
 CHECK(subject.input==input_domain::effective);const auto which=child_index(subject.unit_identity);
 __atomic_fetch_add(&f.syntax_calls[which],uint64_t{1},__ATOMIC_RELAXED);
 const auto input=c.effective();if(!input.present){d.block();return;}
 fact_value syntax{};syntax.words[1]=input.token_count;
 for(size_t i=0;i<input.token_count;++i)syntax.words[0]+=equal(c.owner().effective_text(input.handle,i),literal("n"));
 CHECK(d.emit(syntax_key,syntax,fact_domain::syntax));d.complete();
}
void names(context& c,delta& d,void* p) noexcept {
 auto& f=*static_cast<fixture*>(p);interval counted{f.actual};
 const auto which=child_index(c.subject().unit_identity);
 __atomic_fetch_add(&f.name_calls[which],uint64_t{1},__ATOMIC_RELAXED);
 fact_value syntax{},gate{};
 // This explicit fixture-injected prerequisite is unresolved, not a negative NAME.
 if(!c.require(c.subject().handle,syntax_key,syntax)||!c.require({},gate_keys[which],gate)){d.block();return;}
 CHECK(gate.words[0]==1);CHECK(d.emit(name_key,syntax));d.complete();
}
void query(context& c,delta& d,void* p) noexcept {
 auto& f=*static_cast<fixture*>(p);interval counted{f.actual};fact_value membership{};
 // Capture conservative parent membership before using the coordinator binding.
 if(!c.require(c.subject().handle,stream_key,membership)){d.block();return;}CHECK(membership.words[1]==2);
 const unsigned order[]{1,0};
 for(unsigned which:order){fact_value name{};
  if(!c.require(f.children[which],name_key,name)){d.block();return;}
  if(name.words[0]>1){d.fail("conflicting current nearer NAME declarations");return;}
  if(name.words[0]==1){fact_value answer{};answer.words[0]=1;answer.words[1]=which?222:111;
   CHECK(d.emit(answer_key,answer));d.complete();return;}
 }
 fact_value negative{};CHECK(d.emit(answer_key,negative));d.complete();
}
void inject(graph& g,uint64_t key,uint64_t value){
 fact_value input{};input.words[0]=value;CHECK(g.publish_fact({},key,input)==result::ok);
}
void source(graph& g,fixture& f,unsigned i,const char* spelling){
 text(f,i,spelling);inject(g,source_keys[i],++f.source_versions[i]);++f.epoch;
}
void remap(graph& g,fixture& f){
 bool changed{};
 for(size_t i=0;i<g.effective_unit_count(f.root);++i){const auto row=g.effective_unit(f.root,i);
  CHECK(row.input==input_domain::effective&&row.parent==f.root);
  const auto which=child_index(row.unit_identity);
  if(f.children[which]!=row.handle){f.children[which]=row.handle;changed=true;}
 }
 if(changed&&f.query_bound)CHECK(g.refresh(f.query,f.root)==result::ok);
}
run_report settle(graph& g,fixture& f,size_t workers){
 for(unsigned i=0;i<24;++i){const auto report=g.run(workers);
  if(report.status!=result::ok||report.paused){
   const auto counters=g.counters();
   fprintf(stderr,"C354 Core settle failure phase=%s iteration=%u status=%u paused=%u errors=%zu topology_changed=%u workers=%zu calls=%zu rounds=%zu blocked=%zu\n",
    f.query_bound?"query-enabled":"initial-child-publish",i,unsigned(report.status),unsigned(report.paused),
    report.errors,unsigned(report.topology_changed),workers,report.calls,report.rounds,report.blocked);
   fprintf(stderr,"C354 Core public counters source_revision=%llu rule_calls=%llu committed=%llu live_facts=%llu live_bytes=%zu peak_bytes=%zu reserved_bytes=%zu owner_bytes=%zu nested_work_live=%zu nested_work_peak=%zu effective_source_resident=%zu effective_source_resident_bytes=%zu effective_input_token_copies=%llu effective_input_generated_copy_bytes=%llu\n",
    (unsigned long long)counters.source_revision,(unsigned long long)counters.rule_calls,
    (unsigned long long)counters.committed,(unsigned long long)counters.live_facts,
    counters.live_bytes,counters.peak_bytes,counters.reserved_bytes,counters.owner_bytes,
    counters.nested_work_live,counters.nested_work_peak,counters.effective_source_resident,
    counters.effective_source_resident_bytes,(unsigned long long)counters.effective_input_token_copies,
    (unsigned long long)counters.effective_input_generated_copy_bytes);
   fflush(stderr);
  }
  CHECK(report.status==result::ok&&!report.paused);
  remap(g,f);if(!report.topology_changed)return report;
 }CHECK(false);return{};
}
fact_view answer(graph const& g,fixture const& f){return g.fact(f.root,answer_key);}
void positive(graph const& g,fixture const& f,uint64_t expected){
 const auto out=answer(g,f);CHECK(out.present&&out.version&&out.value.words[0]==1&&out.value.words[1]==expected);
}
void negative(graph const& g,fixture const& f){
 const auto out=answer(g,f);CHECK(out.present&&out.version&&!out.value.words[0]);
}
options budget(){
 options o{};o.prepared_input=true;o.frame_source=frame;
 o.budget.source_bytes=128;o.budget.tokens=32;o.budget.regions=16;o.budget.facts=128;o.budget.rules=4;
 o.budget.effective_tokens_per_region=4;o.budget.effective_spelling_bytes_per_region=4096;
 // Explicit opt-in backing/origin capacity is required even for all-generated streams.
 o.budget.effective_source_slots=4;o.budget.effective_source_bytes=64;
 o.budget.memory_bytes=2*1024*1024;return o;
}
struct semantic_result {uint64_t nearer{},outer{},settled_negative{},conflict{},cancelled{},resource{},retirements{};};
semantic_result exercise(size_t workers){
 fixture f{};text(f,0,"n");text(f,1,"n");graph g{budget()};CHECK(g.valid());
 const token lexical_tokens[]{{token_kind::identifier,{0,5}},{token_kind::identifier,{6,9}},{token_kind::identifier,{10,13}}};
 const lexical_input lexical{lexical_tokens,3,false,nullptr,0};
 CHECK(g.add_rule({stream_key,publisher,&f,kind_mask(region_kind::source_chunk),true},&f.publisher)==result::ok);
 CHECK(g.add_rule({syntax_key,neutral,&f,kind_mask(region_kind::declaration)})==result::ok);
 CHECK(g.add_rule({name_key,names,&f,kind_mask(region_kind::declaration)})==result::ok);
 CHECK(g.set_source(literal("begin mid end"),lexical)==result::ok&&g.region_count()==1);
 f.root=g.region(0).handle;CHECK(g.inspect(f.root).input==input_domain::raw&&g.inspect(f.root).kind==region_kind::source_chunk);
 // Honest external source-version and NAME-prerequisite inputs, not C semantic publications.
 inject(g,source_keys[0],++f.source_versions[0]);inject(g,source_keys[1],++f.source_versions[1]);inject(g,gate_keys[0],1);
 settle(g,f,workers);CHECK(bool(f.children[0])&&bool(f.children[1]));
 CHECK(g.effective(f.children[1]).present&&g.fact(f.children[1],syntax_key).present&&!g.fact(f.children[1],name_key).present);
 const auto outer_fact=g.fact(f.children[0],name_key);CHECK(outer_fact.present&&outer_fact.value.words[0]==1);
 CHECK(g.add_rule({answer_key,query,&f,kind_mask(region_kind::source_chunk),true},&f.query)==result::ok);f.query_bound=true;
 settle(g,f,workers);CHECK(!answer(g,f).present); // nearer true pending never selects outer111
 CHECK(g.fact(f.children[0],name_key).version==outer_fact.version);
 semantic_result observed{};
 inject(g,gate_keys[1],1);settle(g,f,workers);positive(g,f,222);observed.nearer=answer(g,f).value.words[1];

 // A current completed negative NAME, unlike unknown input, permits the outer winner.
 source(g,f,1,"q");settle(g,f,workers);positive(g,f,111);observed.outer=answer(g,f).value.words[1];
 CHECK(g.erase_fact({},gate_keys[1])==ckit::result::ok);settle(g,f,workers);
 CHECK(g.fact(f.children[1],syntax_key).present&&!g.fact(f.children[1],name_key).present&&!answer(g,f).present);
 inject(g,gate_keys[1],1);settle(g,f,workers);positive(g,f,111);
 source(g,f,0,"q");settle(g,f,workers);negative(g,f);observed.settled_negative=1;

 // Closed conflict is not settled absence and cannot fall back.
 source(g,f,1,"n n");const auto conflict=settle(g,f,workers);
 CHECK(conflict.errors>0&&!answer(g,f).present&&g.fact(f.children[1],name_key).value.words[0]==2);observed.conflict=1;
 source(g,f,1,"q");settle(g,f,workers);negative(g,f);

 // Cancellation here means the documented refresh invalidation of a prepared ticket.
 delta cancelled{};CHECK(g.prepare(f.query,f.root,cancelled)==ckit::result::ok);
 CHECK(g.refresh(f.query,f.root)==ckit::result::ok&&!answer(g,f).present);
 CHECK(g.commit(cancelled)==ckit::result::stale&&!answer(g,f).present);observed.cancelled=1;
 settle(g,f,workers);negative(g,f);

 // A supported source change requiring4097 generated bytes cannot publish absence.
 source(g,f,0,"n");settle(g,f,workers);positive(g,f,111);
 const auto kept_outer=g.fact(f.children[0],name_key);
 char too_large[4098]{};memset(too_large,'n',4097);
 source(g,f,1,too_large);delta limited{};
 const auto prepared=g.prepare(f.publisher,f.root,limited);
 if(prepared==ckit::result::ok)CHECK(g.commit(limited)==ckit::result::exhausted);
 else CHECK(prepared==ckit::result::exhausted);
 CHECK(!answer(g,f).present);
 CHECK(g.fact(f.children[0],name_key).present&&g.fact(f.children[0],name_key).version==kept_outer.version);observed.resource=1;
 source(g,f,1,"q");CHECK(g.refresh(f.publisher,f.root)==ckit::result::ok);settle(g,f,workers);positive(g,f,111);

 // Real parent edit quarantines input; exact child input reconciliation restores support.
 const auto old_parent=f.root,old_child=f.children[0];const auto child_content=g.inspect(old_child).content_version;
 const auto child_input=g.effective(old_child).handle;const auto syntax_before=g.fact(old_child,syntax_key),name_before=g.fact(old_child,name_key);
 const auto neutral_calls=__atomic_load_n(&f.syntax_calls[0],__ATOMIC_RELAXED),name_calls=__atomic_load_n(&f.name_calls[0],__ATOMIC_RELAXED);
 CHECK(g.update_source_chunk(f.root,literal("begin NOW end"),lexical)==ckit::result::ok);
 CHECK(g.contains(old_parent)&&g.contains(old_child)&&!g.effective(old_child).present&&!g.fact(old_child,name_key).present);
 ++f.epoch;settle(g,f,workers);positive(g,f,111);
 CHECK(f.root==old_parent&&f.children[0]==old_child&&g.inspect(old_child).content_version==child_content&&g.effective(old_child).handle==child_input);
 CHECK(g.fact(old_child,syntax_key).version==syntax_before.version&&g.fact(old_child,name_key).version==name_before.version);
 CHECK(__atomic_load_n(&f.syntax_calls[0],__ATOMIC_RELAXED)==neutral_calls&&__atomic_load_n(&f.name_calls[0],__ATOMIC_RELAXED)==name_calls);

 const auto pending=f.children[1];const auto pending_name=g.fact(pending,name_key);
 CHECK(g.suspend_effective_unit(f.root,child_ids[1])==ckit::result::ok);
 CHECK(g.contains(pending)&&g.inspect(pending).state==availability::pending&&!g.effective(pending).present&&!g.fact(pending,name_key).present);
 settle(g,f,workers);CHECK(!answer(g,f).present);
 ++f.epoch;CHECK(g.refresh(f.publisher,f.root)==ckit::result::ok);settle(g,f,workers);
 CHECK(f.children[1]==pending&&g.fact(pending,name_key).version==pending_name.version);positive(g,f,111);

 region_handle dead[5]{};
 for(unsigned i=0;i<5;++i){dead[i]=f.children[1];CHECK(g.retire_effective_unit(f.root,child_ids[1])==ckit::result::ok&&!g.contains(dead[i]));
  ++f.epoch;CHECK(g.refresh(f.publisher,f.root)==ckit::result::ok);settle(g,f,workers);
  for(unsigned j=0;j<=i;++j)CHECK(f.children[1]!=dead[j]&&!g.contains(dead[j]));
  CHECK(g.effective_unit_count(f.root)==2&&g.region_count()<=3);positive(g,f,111);++observed.retirements;
 }
 const auto calls=__atomic_load_n(&f.actual.calls,__ATOMIC_RELAXED),active=__atomic_load_n(&f.actual.active,__ATOMIC_RELAXED),
   peak=__atomic_load_n(&f.actual.peak,__ATOMIC_RELAXED);
 CHECK(calls>0&&!active&&peak>0&&peak<=calls);
 printf("C354 Core workers=%zu actual_callback_calls=%llu active=%llu peak=%llu observed_overlap=%u\n",workers,
  (unsigned long long)calls,(unsigned long long)active,(unsigned long long)peak,unsigned(peak>1));
 return observed;
}
}
int main(){
 const auto one=exercise(1),four=exercise(4);
 CHECK(one.nearer==four.nearer&&one.outer==four.outer&&one.settled_negative==four.settled_negative&&
  one.conflict==four.conflict&&one.cancelled==four.cancelled&&one.resource==four.resource&&one.retirements==four.retirements);
 puts("C354 authored child NAME queries, pending/absence/conflict/cancel/resource, reconciliation and worker semantics checked");
}
