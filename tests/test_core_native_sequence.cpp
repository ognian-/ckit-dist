// Independent C330 Core original; curated contract + completed32a8158 API only.
#include <ckit/semantic.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
namespace s=ckit::semantic;
namespace g=ckit::grammar;
constexpr uint64_t poison=0xfedcba9876543210ULL;
constexpr size_t capacity=260;
const char* phase="setup";
unsigned successes{},failures{},preflights{},traces{};
[[noreturn]] void fail(const char* what,int line) noexcept {
  fprintf(stderr,"C330 sequence:%d %s phase=%s\n",line,what,phase);fflush(stderr);abort();
}
#define CHECK(x) do {if(!(x))fail(#x,__LINE__);}while(false)
static_assert(s::max_children==3&&s::max_depth==256&&s::max_steps==1048576);
static_assert(unsigned(s::result_kind::literal)==0&&unsigned(s::result_kind::copy)==1&&unsigned(s::result_kind::truth)==2&&unsigned(s::result_kind::native)==3&&unsigned(s::result_kind::reject)==4&&unsigned(s::result_kind::native_literal)==5&&unsigned(s::result_kind::native_sequence)==6);

struct event {
  char kind{};s::node_id parent{};size_t ordinal{};s::node_id child{s::no_node};
  uint64_t value{},accumulator{};uint8_t slot{s::no_slot};
};
enum class failure_site:uint8_t {none,read,leaf,child,edge,begin,element,end};
struct node {
  uint64_t role{},literal{3};size_t count{};
  s::node_id fixed[3]{s::no_node,s::no_node,s::no_node};
  s::node_id roots[8]{};
  bool repeat{};s::node_id repeated{};
};
struct fixture {
  node nodes[capacity]{};size_t count{1};
  event events[4096]{};size_t event_count{};
  size_t reads[capacity]{},reductions[capacity]{},observations[capacity]{},edges[capacity]{},begins[capacity]{},elements[capacity]{},ends[capacity]{},next_ordinal[capacity]{};
  failure_site failed_at{};g::status answer{g::status::matched};
  s::node_id failed_node{s::no_node};size_t failed_ordinal{};
  uint64_t seed{7};size_t effects{};
  void log(char kind,s::node_id parent,size_t ordinal=0,s::node_id child=s::no_node,uint64_t value=0,uint64_t accumulator=0,uint8_t slot=s::no_slot) noexcept {
    CHECK(event_count<4096);events[event_count++]={kind,parent,ordinal,child,value,accumulator,slot};
  }
  bool fails(failure_site at,s::node_id id,size_t ordinal=0) const noexcept {
    return failed_at==at&&failed_node==id&&failed_ordinal==ordinal;
  }
};
g::status read(void* raw,s::node_id id,s::node_view& out) noexcept {
  auto& f=*static_cast<fixture*>(raw);CHECK(id<f.count);const auto& n=f.nodes[id];
  ++f.reads[id];f.log('r',id);++f.effects;
  out={};out.facts.words[0]=n.role;out.facts.words[1]=n.literal;
  for(unsigned i=0;i<3;++i)out.children[i]=n.fixed[i];out.sequence_count=n.count;
  return f.fails(failure_site::read,id)?f.answer:g::status::matched;
}
g::status reduce(void* raw,uint16_t action,s::node_id id,const uint64_t*,uint8_t visited,uint64_t& out) noexcept {
  auto& f=*static_cast<fixture*>(raw);CHECK(id<f.count&&action==0&&!visited);
  ++f.reductions[id];++f.effects;f.log('n',id,0,s::no_node,f.nodes[id].literal);out=f.nodes[id].literal;
  return f.fails(failure_site::leaf,id)?f.answer:g::status::matched;
}
g::status sequence_child(void* raw,s::node_id parent,size_t ordinal,s::node_id& child) noexcept {
  auto& f=*static_cast<fixture*>(raw);CHECK(parent<f.count&&ordinal<f.nodes[parent].count&&ordinal==f.next_ordinal[parent]++);
  const auto& n=f.nodes[parent];if(n.repeat)child=n.repeated;else{CHECK(ordinal<8);child=n.roots[ordinal];}
  ++f.observations[parent];++f.effects;f.log('c',parent,ordinal,child);
  // A failing observation's output is intentionally invalid. Its status must
  // remain authoritative before any successful-result bounds check.
  if(f.fails(failure_site::child,parent,ordinal)){child=s::no_node;return f.answer;}
  return g::status::matched;
}
g::status edge(void* raw,s::node_id parent,uint8_t slot,s::node_id child) noexcept {
  auto& f=*static_cast<fixture*>(raw);CHECK(parent<f.count&&child<f.count);++f.edges[parent];++f.effects;
  const bool sequence=f.nodes[parent].role==1;
  CHECK(sequence?slot==s::no_slot:slot<3&&f.nodes[parent].fixed[slot]==child);
  const size_t ordinal=sequence?f.next_ordinal[parent]-1:slot;
  f.log('e',parent,ordinal,child,0,0,slot);
  return f.fails(failure_site::edge,parent,ordinal)?f.answer:g::status::matched;
}
g::status sequence_fold(void* raw,uint16_t action,s::sequence_phase fold,s::node_id parent,size_t ordinal,uint64_t value,uint64_t& accumulator) noexcept {
  auto& f=*static_cast<fixture*>(raw);CHECK(action==0&&parent<f.count);++f.effects;
  failure_site site{};
  if(fold==s::sequence_phase::begin){
    CHECK(!ordinal&&!value&&accumulator==f.seed);++f.begins[parent];f.next_ordinal[parent]=0;f.log('b',parent,ordinal,s::no_node,value,accumulator);accumulator+=100;site=failure_site::begin;
  }else if(fold==s::sequence_phase::element){
    CHECK(ordinal<f.nodes[parent].count&&ordinal+1==f.next_ordinal[parent]);++f.elements[parent];f.log('a',parent,ordinal,s::no_node,value,accumulator);accumulator+=(uint64_t(ordinal)+1)*value;site=failure_site::element;
  }else{
    CHECK(fold==s::sequence_phase::end&&ordinal==f.nodes[parent].count&&!value);++f.ends[parent];f.log('z',parent,ordinal,s::no_node,value,accumulator);accumulator+=1000+uint64_t(ordinal);site=failure_site::end;
  }
  return f.fails(site,parent,ordinal)?f.answer:g::status::matched;
}
s::bindings bind(fixture& f) noexcept {
  s::bindings out{read,edge,reduce,&f,1};out.sequence_child=sequence_child;out.sequence_fold=sequence_fold;out.sequence_action_count=1;return out;
}
g::clause route(uint16_t action,g::predicate const* predicate=nullptr,size_t count=0) noexcept {
  g::clause out{};out.native_action=action;out.predicates=predicate;out.count=count;return out;
}
struct rules {
  g::predicate roles[5]{};g::clause routes[5]{},selectors[5]{};
  s::continuation tails[5]{};s::node_recipe recipes[5]{};
  s::description description{routes,5,recipes,5};
  rules() noexcept {
    for(unsigned i=0;i<5;++i){roles[i]={0,0,~uint64_t{0},i};routes[i]=route(uint16_t(i),roles+i,1);selectors[i]=route(0);recipes[i]={0,selectors+i,1,tails+i,1};}
    tails[0].result={s::result_kind::native,s::no_slot,0};
    tails[1].result={s::result_kind::native_sequence,s::no_slot,0,7};
    tails[2]={1,{s::result_kind::copy,0}};
    tails[3].result={s::result_kind::literal,s::no_slot,g::no_native,99};
    tails[4].result={s::result_kind::reject};
  }
};
struct scratch {
  uint64_t values[capacity+2]{};uint8_t states[capacity+2]{};
  scratch() noexcept {for(size_t i=0;i<capacity+2;++i){values[i]=poison+i;states[i]=0x5a;}}
  s::workspace view(size_t count) noexcept {return {values+1,states+1,count};}
  void guards(size_t count) const noexcept {
    CHECK(values[0]==poison&&states[0]==0x5a);for(size_t i=count+1;i<capacity+2;++i)CHECK(values[i]==poison+i&&states[i]==0x5a);
  }
};
s::outcome execute(rules const& r,fixture& f,s::node_id root,scratch& w,s::budget& b,uint64_t& out) noexcept {
  return s::execute(r.description,bind(f),f.count,root,w.view(f.count),b,out);
}
void trace(fixture const& f,event const* expected,size_t count) noexcept {
  if(f.event_count!=count){for(size_t i=0;i<f.event_count;++i)fprintf(stderr,"%c%zu/%zu:%zu/%llu/%llu ",f.events[i].kind,f.events[i].parent,f.events[i].ordinal,f.events[i].child,(unsigned long long)f.events[i].value,(unsigned long long)f.events[i].accumulator);fputc('\n',stderr);}
  CHECK(f.event_count==count);for(size_t i=0;i<count;++i){const auto& a=f.events[i];const auto& e=expected[i];CHECK(a.kind==e.kind&&a.parent==e.parent&&a.ordinal==e.ordinal&&a.child==e.child&&a.value==e.value&&a.accumulator==e.accumulator&&a.slot==e.slot);}++traces;
}
void one_child(fixture& f) noexcept {f.count=2;f.nodes[0].literal=3;f.nodes[1].role=1;f.nodes[1].count=1;f.nodes[1].roots[0]=0;}
void defaults_opaque_and_selected_empty() noexcept {
  phase="held ordinary defaults ignore sequence metadata";
  rules old;old.tails[1].result={s::result_kind::literal,s::no_slot,g::no_native,55};fixture f;f.nodes[0].role=3;f.nodes[0].count=~size_t{0};f.nodes[0].fixed[0]=0;f.nodes[0].fixed[1]=s::no_node;
  s::bindings old_bindings{read,edge,reduce,&f,1};CHECK(!old_bindings.sequence_child&&!old_bindings.sequence_fold&&!old_bindings.sequence_action_count);
  scratch w;s::budget b{};uint64_t out=poison;const auto got=s::execute(old.description,old_bindings,1,0,w.view(1),b,out);
  CHECK(got.status==g::status::matched&&got.node==0&&out==99&&b.steps==4&&!b.depth&&f.event_count==1&&f.reads[0]==1&&f.effects==1);w.guards(1);++successes;
  phase="selected empty sequence runs begin/end with the authored seed";
  const uint64_t seeds[]{0,7,17,~uint64_t{0}};
  for(auto seed:seeds){rules r;r.tails[1].result.value=seed;fixture empty;empty.seed=seed;empty.nodes[0].role=1;scratch space;s::budget work{};work.maximum_steps=5;out=poison;
    const auto result=execute(r,empty,0,space,work,out);CHECK(result.status==g::status::matched&&result.node==0&&out==seed+1100&&work.steps==5&&!work.depth&&empty.begins[0]==1&&empty.ends[0]==1&&!empty.observations[0]&&!empty.edges[0]&&!empty.elements[0]);
    const event expected[]{{'r',0},{'b',0,0,s::no_node,0,seed},{'z',0,0,s::no_node,0,seed+100}};trace(empty,expected,3);space.guards(1);++successes;
  }
  rules r;fixture empty;empty.nodes[0].role=1;scratch space;s::budget cap{};cap.maximum_steps=4;out=poison;const auto stopped=execute(r,empty,0,space,cap,out);
  CHECK(stopped.status==g::status::exhausted&&stopped.node==0&&out==poison&&cap.steps==4&&!cap.depth&&empty.begins[0]==1&&!empty.ends[0]);++failures;
}
void ordered_roots_memo_and_fresh_observations() noexcept {
  phase="ordered roots, exact no_slot callbacks, repeated DAG memo and fresh calls";
  rules r;fixture f;f.count=3;f.nodes[0].literal=3;f.nodes[1].literal=5;f.nodes[2].role=1;f.nodes[2].count=3;f.nodes[2].roots[0]=0;f.nodes[2].roots[1]=1;f.nodes[2].roots[2]=0;
  scratch w;s::budget b{};b.maximum_steps=40;uint64_t out=poison;auto got=execute(r,f,2,w,b,out);
  CHECK(got.status==g::status::matched&&got.node==2&&out==1132&&b.steps==20&&!b.depth&&f.reads[0]==1&&f.reads[1]==1&&f.reads[2]==1&&f.reductions[0]==1&&f.reductions[1]==1&&f.elements[2]==3&&f.observations[2]==3&&f.edges[2]==3);
  const event expected[]{{'r',2},{'b',2,0,s::no_node,0,7},{'c',2,0,0},{'e',2,0,0},{'r',0},{'n',0,0,s::no_node,3},{'a',2,0,s::no_node,3,107},{'c',2,1,1},{'e',2,1,1},{'r',1},{'n',1,0,s::no_node,5},{'a',2,1,s::no_node,5,110},{'c',2,2,0},{'e',2,2,0},{'a',2,2,s::no_node,3,120},{'z',2,3,s::no_node,0,129}};
  trace(f,expected,16);w.guards(3);++successes;
  f.nodes[0].literal=7;f.event_count=0;out=poison;got=execute(r,f,2,w,b,out);
  CHECK(got.status==g::status::matched&&out==1148&&b.steps==40&&!b.depth&&f.reads[0]==2&&f.reads[1]==2&&f.reads[2]==2&&f.reductions[0]==2&&f.reductions[1]==2);++successes;
  f.event_count=0;out=poison;got=execute(r,f,2,w,b,out);CHECK(got.status==g::status::exhausted&&got.node==2&&out==poison&&b.steps==40&&!b.depth&&!f.event_count);++failures;
  phase="end exhaustion preserves all prior sequence private effects";
  fixture tight;tight.count=3;for(unsigned i=0;i<3;++i)tight.nodes[i]=f.nodes[i];tight.nodes[0].literal=3;scratch held;s::budget cap{};cap.maximum_steps=19;out=poison;got=execute(r,tight,2,held,cap,out);
  CHECK(got.status==g::status::exhausted&&got.node==2&&out==poison&&cap.steps==19&&!cap.depth&&tight.elements[2]==3&&!tight.ends[2]&&tight.reductions[0]==1&&tight.reductions[1]==1&&tight.effects>0);held.guards(3);++failures;
  phase="optional edge callback does not alter sequence visitation or charges";
  fixture no_edge;one_child(no_edge);scratch optional;s::budget work{};work.maximum_steps=11;auto bindings=bind(no_edge);bindings.edge=nullptr;out=poison;
  got=s::execute(r.description,bindings,2,1,optional.view(2),work,out);CHECK(got.status==g::status::matched&&out==1111&&work.steps==11&&no_edge.observations[1]==1&&no_edge.elements[1]==1&&!no_edge.edges[1]);++successes;
}
void nested_sequences_use_one_memo_domain() noexcept {
  phase="nested sequence fold receives completed child values from one DAG memo";
  rules r;fixture f;f.count=3;f.nodes[0].literal=3;f.nodes[1].role=1;f.nodes[1].count=2;f.nodes[1].roots[0]=f.nodes[1].roots[1]=0;f.nodes[2].role=1;f.nodes[2].count=3;f.nodes[2].roots[0]=1;f.nodes[2].roots[1]=0;f.nodes[2].roots[2]=1;
  // Inner=7+100+(1+2)*3+1002=1118. Outer=7+100+1118+6+3354+1003=5588.
  scratch w;s::budget b{};b.maximum_steps=27;uint64_t out=poison;const auto got=execute(r,f,2,w,b,out);
  CHECK(got.status==g::status::matched&&out==5588&&b.steps==27&&!b.depth&&f.reads[0]==1&&f.reads[1]==1&&f.reads[2]==1&&f.reductions[0]==1&&f.begins[1]==1&&f.ends[1]==1&&f.elements[1]==2&&f.elements[2]==3);w.guards(3);++successes;
}
void exact_small_work_boundaries() noexcept {
  phase="one-child sequence work charges distinguish parent operations and child entry";
  struct expected {size_t limit;g::status status;s::node_id node;size_t parent_reads,begins,observations,child_reads,reductions,elements,ends;};
  const expected cases[]{
    {0,g::status::exhausted,1,0,0,0,0,0,0,0},
    {1,g::status::exhausted,1,1,0,0,0,0,0,0},
    {3,g::status::exhausted,1,1,0,0,0,0,0,0},
    {4,g::status::exhausted,1,1,1,0,0,0,0,0},
    {5,g::status::exhausted,0,1,1,1,0,0,0,0},
    {6,g::status::exhausted,0,1,1,1,1,0,0,0},
    {8,g::status::exhausted,0,1,1,1,1,0,0,0},
    {9,g::status::exhausted,1,1,1,1,1,1,0,0},
    {10,g::status::exhausted,1,1,1,1,1,1,1,0},
    {11,g::status::matched,1,1,1,1,1,1,1,1}
  };
  for(const auto& e:cases){rules r;fixture f;one_child(f);scratch w;s::budget b{};b.maximum_steps=e.limit;uint64_t out=poison;const auto got=execute(r,f,1,w,b,out);
    CHECK(got.status==e.status&&got.node==e.node&&out==(e.status==g::status::matched?1111:poison)&&b.steps==e.limit&&!b.depth&&f.reads[1]==e.parent_reads&&f.begins[1]==e.begins&&f.observations[1]==e.observations&&f.edges[1]==e.observations&&f.reads[0]==e.child_reads&&f.reductions[0]==e.reductions&&f.elements[1]==e.elements&&f.ends[1]==e.ends);w.guards(2);
    if(e.status==g::status::matched)++successes;else ++failures;
  }
}
void statuses_fault_locations_and_recovery() noexcept {
  phase="sequence callback normalization, parent/child locations and staged output";
  const g::status statuses[]{g::status::blocked,g::status::invalid,g::status::native_error,g::status::no_match,g::status::need_input,g::status::exhausted,g::status(255)};
  const failure_site sites[]{failure_site::read,failure_site::leaf,failure_site::child,failure_site::edge,failure_site::begin,failure_site::element,failure_site::end};
  for(auto site:sites)for(auto answer:statuses){rules r;fixture f;one_child(f);f.failed_at=site;f.answer=answer;f.failed_node=site==failure_site::read||site==failure_site::leaf?0:1;f.failed_ordinal=site==failure_site::end?1:0;scratch w;s::budget b{};uint64_t out=poison;
    const auto got=execute(r,f,1,w,b,out);const auto wanted=answer==g::status::blocked||answer==g::status::native_error?answer:g::status::invalid;
    CHECK(got.status==wanted&&got.node==f.failed_node&&out==poison&&!b.depth&&f.effects>0);if(site==failure_site::child||site==failure_site::edge||site==failure_site::begin)CHECK(!f.reads[0]);if(site!=failure_site::end)CHECK(!f.ends[1]);w.guards(2);++failures;
    f.failed_at=failure_site::none;f.event_count=0;b={};out=poison;const auto repaired=execute(r,f,1,w,b,out);CHECK(repaired.status==g::status::matched&&out==1111&&b.steps==11&&!b.depth);++successes;
  }
  phase="authored child rejection keeps its child location and no_match status";
  rules r;fixture f;one_child(f);f.nodes[0].role=4;scratch w;s::budget b{};uint64_t out=poison;auto got=execute(r,f,1,w,b,out);CHECK(got.status==g::status::no_match&&got.node==0&&out==poison&&!b.depth&&!f.elements[1]&&!f.ends[1]);++failures;
  r.tails[4].result.rejection=g::status::invalid;b={};got=execute(r,f,1,w,b,out);CHECK(got.status==g::status::invalid&&got.node==0&&out==poison&&!b.depth);++failures;
}
void requested_cycles_ranges_and_opaque_sequences() noexcept {
  phase="only requested sequence IDs and cycles are validated";
  rules r;fixture f;f.count=2;f.nodes[0].role=1;f.nodes[0].count=1;f.nodes[0].roots[0]=1;f.nodes[1].role=1;f.nodes[1].count=1;f.nodes[1].roots[0]=0;scratch w;s::budget b{};uint64_t out=poison;
  auto got=execute(r,f,0,w,b,out);CHECK(got.status==g::status::invalid&&got.node==0&&out==poison&&!b.depth&&f.reads[0]==1&&f.reads[1]==1&&!f.elements[0]&&!f.elements[1]);++failures;
  fixture range;one_child(range);range.nodes[1].roots[0]=2;scratch bounds;s::budget cap{};out=poison;got=execute(r,range,1,bounds,cap,out);
  CHECK(got.status==g::status::invalid&&got.node==1&&out==poison&&cap.steps==5&&!cap.depth&&range.observations[1]==1&&!range.edges[1]&&!range.reads[0]);++failures;
  fixture opaque;opaque.count=2;opaque.nodes[0].role=3;opaque.nodes[0].count=~size_t{0};opaque.nodes[0].roots[0]=s::no_node;opaque.nodes[0].fixed[0]=0;opaque.nodes[1].role=1;opaque.nodes[1].count=1;opaque.nodes[1].roots[0]=1;scratch hidden;s::budget work{};out=poison;got=execute(r,opaque,0,hidden,work,out);
  CHECK(got.status==g::status::matched&&out==99&&work.steps==4&&!work.depth&&opaque.event_count==1&&!opaque.reads[1]&&!opaque.observations[0]&&!opaque.observations[1]);++successes;
  // Fixed-mask selection requests slot0 only. Its unrequested sequence/cycle
  // node in slot1 and malformed slot2 stay completely opaque.
  fixture fixed;fixed.count=3;fixed.nodes[0].literal=23;fixed.nodes[1].role=1;fixed.nodes[1].count=1;fixed.nodes[1].roots[0]=1;fixed.nodes[2].role=2;fixed.nodes[2].fixed[0]=0;fixed.nodes[2].fixed[1]=1;fixed.nodes[2].fixed[2]=s::no_node;scratch selected;s::budget ordinary{};out=poison;got=execute(r,fixed,2,selected,ordinary,out);
  CHECK(got.status==g::status::matched&&out==23&&ordinary.steps==9&&!ordinary.depth&&!fixed.reads[1]&&fixed.edges[2]==1&&!fixed.observations[1]);++successes;
}
void huge_counts_depth_and_held_limits() noexcept {
  phase="37 actual ordinals exceed fixed children3 and repeated node_count2";
  {rules r;fixture f;one_child(f);f.nodes[1].count=37;f.nodes[1].repeat=true;f.nodes[1].repeated=0;scratch w;s::budget b{};b.maximum_steps=119;uint64_t out=poison;const auto got=execute(r,f,1,w,b,out);
    CHECK(got.status==g::status::matched&&out==3253&&b.steps==119&&!b.depth&&f.reads[0]==1&&f.reductions[0]==1&&f.observations[1]==37&&f.edges[1]==37&&f.elements[1]==37&&f.next_ordinal[1]==37&&f.ends[1]==1);
    const auto& last_element=f.events[f.event_count-2];const auto& end=f.events[f.event_count-1];CHECK(last_element.kind=='a'&&last_element.ordinal==36&&last_element.value==3&&last_element.accumulator==2105&&end.kind=='z'&&end.ordinal==37&&end.accumulator==2216);w.guards(2);++successes;
  }
  phase="SIZE_MAX sequence count is bounded by shared WORK, not node_count";
  for(size_t limit=16;limit<=17;++limit){rules r;fixture f;one_child(f);f.nodes[1].count=~size_t{0};f.nodes[1].repeat=true;f.nodes[1].repeated=0;scratch w;s::budget b{};b.maximum_steps=limit;uint64_t out=poison;const auto got=execute(r,f,1,w,b,out);
    CHECK(got.status==g::status::exhausted&&got.node==(limit==16?1u:0u)&&out==poison&&b.steps==limit&&!b.depth&&f.reads[0]==1&&f.reductions[0]==1&&f.elements[1]==3&&f.observations[1]==(limit==16?3u:4u)&&f.edges[1]==f.observations[1]&&!f.ends[1]);w.guards(2);++failures;
  }
  phase="depth256 supported and255 fails at actual leaf with no renewed budget";
  rules r;fixture chain;chain.count=256;chain.nodes[0].literal=3;for(size_t i=1;i<chain.count;++i){chain.nodes[i].role=1;chain.nodes[i].count=1;chain.nodes[i].roots[0]=i-1;}
  scratch w;s::budget b{};b.maximum_depth=256;b.maximum_steps=1789;uint64_t out=poison;auto got=execute(r,chain,255,w,b,out);
  CHECK(got.status==g::status::matched&&out==282543&&b.steps==1789&&!b.depth);for(size_t i=0;i<256;++i)CHECK(chain.reads[i]==1);w.guards(256);++successes;
  chain.event_count=0;b={};b.maximum_depth=255;out=poison;got=execute(r,chain,255,w,b,out);CHECK(got.status==g::status::exhausted&&got.node==0&&out==poison&&!b.depth);w.guards(256);++failures;
}
void all_sequence_preflight_before_callbacks_or_scratch_reset() noexcept {
  phase="unused sequence recipe preflight before callbacks/work/scratch mutation";
  for(unsigned bad=0;bad<16;++bad){rules r;fixture f;f.nodes[0].role=3;scratch w;const auto saved=w;s::budget b{};b.maximum_steps=64;b.steps=2;const auto saved_budget=b;uint64_t out=poison;auto bindings=bind(f);
    switch(bad){
      case 0:bindings.sequence_child=nullptr;break;case 1:bindings.sequence_fold=nullptr;break;
      case 2:bindings.sequence_action_count=0;break;case 3:bindings.sequence_action_count=size_t(g::no_native)+1;break;
      case 4:r.tails[1].result.action=g::no_native;break;case 5:r.tails[1].result.action=1;break;
      case 6:r.tails[1].result.slot=0;break;case 7:r.recipes[1].prefix_mask=1;break;
      case 8:r.tails[1].child_mask=1;break;case 9:r.tails[1].result.rejection=g::status::invalid;break;
      case 10:r.tails[1].result.rejection=g::status::blocked;break;case 11:r.tails[1].result.kind=s::result_kind(255);break;
      case 12:r.selectors[1].native_action=1;break;case 13:bindings.read=nullptr;break;
      case 14:bindings.reduce=nullptr;break;case 15:bindings.action_count=size_t(g::no_native)+1;break;
    }
    const auto got=s::execute(r.description,bindings,1,0,w.view(1),b,out);CHECK(got.status==g::status::invalid&&got.node==s::no_node&&out==poison&&!f.event_count&&b.steps==saved_budget.steps&&b.depth==saved_budget.depth&&b.maximum_steps==saved_budget.maximum_steps&&b.maximum_depth==saved_budget.maximum_depth&&!memcmp(w.values,saved.values,sizeof w.values)&&!memcmp(w.states,saved.states,sizeof w.states));++preflights;
  }
  phase="workspace/output/budget geometry preflight keeps prior work and every byte";
  for(unsigned bad=0;bad<14;++bad){rules r;fixture f;one_child(f);scratch w;auto space=w.view(2);s::budget b{};b.maximum_steps=64;b.steps=2;uint64_t out=poison;uint64_t* target=&out;size_t nodes=2,root=1;
    switch(bad){case 0:nodes=0;break;case 1:root=2;break;case 2:space.count=1;break;case 3:space.values=nullptr;break;case 4:space.states=nullptr;break;case 5:space.states=reinterpret_cast<uint8_t*>(space.values);break;case 6:space.states=reinterpret_cast<uint8_t*>(&out);break;case 7:target=space.values;break;case 8:space.states=reinterpret_cast<uint8_t*>(&b);break;case 9:b.maximum_steps=s::max_steps+1;break;case 10:b.maximum_depth=0;break;case 11:b.maximum_depth=s::max_depth+1;break;case 12:b.depth=1;break;case 13:b.steps=b.maximum_steps+1;break;}
    const auto saved=w;const auto saved_budget=b;const auto saved_out=*target;const auto got=s::execute(r.description,bind(f),nodes,root,space,b,*target);
    CHECK(got.status==g::status::invalid&&got.node==s::no_node&&*target==saved_out&&!f.event_count&&b.steps==saved_budget.steps&&b.depth==saved_budget.depth&&b.maximum_steps==saved_budget.maximum_steps&&b.maximum_depth==saved_budget.maximum_depth&&!memcmp(w.values,saved.values,sizeof w.values)&&!memcmp(w.states,saved.states,sizeof w.states));++preflights;
  }
  phase="held sequence action ceiling accepts the greatest valid count";
  rules r;fixture f;f.nodes[0].role=1;auto bindings=bind(f);bindings.sequence_action_count=g::no_native;scratch w;s::budget b{};uint64_t out=poison;const auto got=s::execute(r.description,bindings,1,0,w.view(1),b,out);CHECK(got.status==g::status::matched&&out==1107&&b.steps==5);++successes;
}
} // namespace
int main() {
  defaults_opaque_and_selected_empty();ordered_roots_memo_and_fresh_observations();nested_sequences_use_one_memo_domain();exact_small_work_boundaries();statuses_fault_locations_and_recovery();requested_cycles_ranges_and_opaque_sequences();huge_counts_depth_and_held_limits();all_sequence_preflight_before_callbacks_or_scratch_reset();
  CHECK(successes&&failures&&preflights==30&&traces==5);
  printf("C330 Core sequence PASS successes=%u staged-failures=%u preflights=%u exact-traces=%u; fixed children3/depth256/work1048576 held\n",successes,failures,preflights,traces);
}
