// Independent C292 core original: public contract only, no consumer facts.
#include <ckit/semantic.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
namespace {
namespace s=ckit::semantic;namespace g=ckit::grammar;
constexpr uint64_t poison=0xfedcba9876543210ULL;const char* phase="setup";
#define CHECK(x) do{if(!(x)){fprintf(stderr,"native_literal:%d: %s phase=%s\n",__LINE__,#x,phase);abort();}}while(false)
static_assert(sizeof(s::result_kind)==1 && uint32_t(s::result_kind::literal)==0 && uint32_t(s::result_kind::copy)==1 && uint32_t(s::result_kind::truth)==2 && uint32_t(s::result_kind::native)==3 && uint32_t(s::result_kind::reject)==4 && uint32_t(s::result_kind::native_literal)==5);
struct item {
  uint64_t role{},payload{poison};s::node_id children[3]{s::no_node,s::no_node,s::no_node};
  g::status read_status{g::status::matched},reduce_status{g::status::matched};bool write{true};
};
struct event {char kind{};s::node_id id{};uint32_t detail{};};
struct fixture {
  item nodes[4]{};size_t count{1};event events[32]{};size_t event_count{};
  uint32_t reads[4]{},reductions[4]{},effects{};uint8_t masks[4]{};uint64_t captured[4][3]{};
  void log(char kind,s::node_id id,uint32_t detail=0) {CHECK(event_count<32);events[event_count++]={kind,id,detail};}
};
g::status read_node(void* user,s::node_id id,s::node_view& out) noexcept {
  auto& f=*static_cast<fixture*>(user);CHECK(id<f.count);f.log('r',id);++f.reads[id];out.facts.words[0]=f.nodes[id].role;
  for(unsigned i=0;i<3;++i)out.children[i]=f.nodes[id].children[i];
  return f.nodes[id].read_status;
}
g::status check_edge(void* user,s::node_id id,uint8_t slot,s::node_id child) noexcept {
  auto& f=*static_cast<fixture*>(user);CHECK(id<f.count && slot<3 && f.nodes[id].children[slot]==child);f.log('e',id,slot);return g::status::matched;
}
g::status reduce_node(void* user,uint16_t action,s::node_id id,const uint64_t* values,uint8_t mask,uint64_t& out) noexcept {
  auto& f=*static_cast<fixture*>(user);CHECK(id<f.count && action<3);f.log('n',id,action);++f.reductions[id];++f.effects;f.masks[id]=mask;
  for(unsigned i=0;i<3;++i)if(mask&(1u<<i))f.captured[id][i]=values[i];
  if(f.nodes[id].write)out=f.nodes[id].payload;
  return f.nodes[id].reduce_status;
}
s::bindings bind(fixture& f) {return {read_node,check_edge,reduce_node,&f,3};}
g::clause route(uint16_t action,g::predicate const* p=nullptr,size_t count=0) {g::clause out{};out.native_action=action;out.predicates=p;out.count=count;return out;}
struct rules {
  g::predicate roles[4]{},zero{0,0,~uint64_t{0},0};g::clause routes[4]{},selectors[4][2]{};
  s::continuation tails[4][2]{};s::node_recipe recipes[4]{};s::description description{routes,4,recipes,4};
  rules() {
    for(unsigned i=0;i<4;++i){roles[i]={0,0,~uint64_t{0},i};routes[i]=route(uint16_t(i),roles+i,1);selectors[i][0]=route(0);recipes[i]={0,selectors[i],1,tails[i],1};}
    tails[0][0].result={s::result_kind::native_literal,s::no_slot,0,0};
    tails[1][0].result={s::result_kind::native_literal,s::no_slot,1,42};
    tails[2][0]={3,{s::result_kind::native_literal,s::no_slot,2,42}};
    recipes[3].prefix_mask=1;recipes[3].route_count=recipes[3].tail_count=2;selectors[3][0]=route(0,&zero,1);selectors[3][1]=route(1);
    tails[3][0].result={s::result_kind::literal,s::no_slot,g::no_native,99};
    tails[3][1]={2,{s::result_kind::native_literal,s::no_slot,2,0}};
  }
};
struct scratch {
  uint64_t values[8]{};uint8_t states[8]{};
  scratch(){for(unsigned i=0;i<8;++i){values[i]=poison+i;states[i]=0x5a;}}
  s::workspace view(size_t count){return {values+1,states+1,count};}
  void guards(size_t count) const {CHECK(values[0]==poison && states[0]==0x5a);for(size_t i=count+1;i<8;++i)CHECK(values[i]==poison+i && states[i]==0x5a);}
};
s::outcome execute(rules const& r,fixture& f,size_t root,scratch& w,s::budget& b,uint64_t& out) {return s::execute(r.description,bind(f),f.count,root,w.view(f.count),b,out);}
void trace(fixture const& f,event const* wanted,size_t count) {CHECK(f.event_count==count);for(size_t i=0;i<count;++i)CHECK(f.events[i].kind==wanted[i].kind && f.events[i].id==wanted[i].id && f.events[i].detail==wanted[i].detail);}

void authored_values_discard_native_payload() {
  phase="authored0_42_MAX_and_opaque_payload";constexpr uint64_t literals[]{0,42,UINT64_MAX},payloads[]{0,1,UINT64_MAX,poison};unsigned cases{};
  for(auto literal:literals)for(unsigned mode=0;mode<5;++mode){rules r;r.tails[0][0].result.value=literal;fixture f;f.nodes[0].payload=payloads[mode<4?mode:0];f.nodes[0].write=mode<4;scratch w;s::budget b{};uint64_t out=poison;
    const auto got=execute(r,f,0,w,b,out);CHECK(got.status==g::status::matched && got.node==0 && out==literal && w.values[1]==literal && f.reads[0]==1 && f.reductions[0]==1 && f.effects==1 && !f.masks[0] && b.steps==4 && !b.depth);w.guards(1);++cases;}
  CHECK(cases==15);puts("C292 CORE:15 authored0/42/MAX versus0/1/MAX/poison/untouched payload cases, one reducer and4 steps");
}
void statuses_stage_output_and_preserve_private_effects() {
  phase="callback_status_normalization";constexpr g::status statuses[]{g::status::blocked,g::status::invalid,g::status::native_error,g::status::no_match,g::status::need_input,g::status::exhausted,g::status(255)};
  for(auto answer:statuses){rules r;r.tails[0][0].result.value=42;fixture f;f.nodes[0].reduce_status=answer;scratch w;s::budget b{};uint64_t out=poison;
    const auto got=execute(r,f,0,w,b,out);const auto expected=answer==g::status::blocked||answer==g::status::native_error?answer:g::status::invalid;
    CHECK(got.status==expected && got.node==0 && out==poison && f.reductions[0]==1 && f.effects==1 && b.steps==4 && !b.depth);w.guards(1);}
  puts("C292 CORE:7 callback failures normalize as held; authored result stages, private reducer effects remain");
}
void demanded_children_order_and_fault_node() {
  phase="chosen_children_then_native_literal";rules r;r.tails[0][0].result.value=7;r.tails[2][0].result.value=UINT64_MAX;fixture f;f.count=3;f.nodes[1].role=1;f.nodes[2].role=2;f.nodes[2].children[0]=0;f.nodes[2].children[1]=1;scratch w;s::budget b{};uint64_t out=poison;
  CHECK(execute(r,f,2,w,b,out).status==g::status::matched && out==UINT64_MAX && f.reductions[0]==1 && f.reductions[1]==1 && f.reductions[2]==1 && f.masks[2]==3 && f.captured[2][0]==7 && f.captured[2][1]==42);
  const event wanted[]{{'r',2},{'e',2,0},{'r',0},{'n',0,0},{'e',2,1},{'r',1},{'n',1,1},{'n',2,2}};trace(f,wanted,8);w.guards(3);
  constexpr g::status failures[]{g::status::blocked,g::status::invalid,g::status::native_error};
  for(auto answer:failures){fixture failed;failed.count=3;failed.nodes[1].role=1;failed.nodes[1].reduce_status=answer;failed.nodes[2].role=2;failed.nodes[2].children[0]=0;failed.nodes[2].children[1]=1;scratch failed_space;s::budget work{};out=poison;
    const auto got=execute(r,failed,2,failed_space,work,out);CHECK(got.status==answer && got.node==1 && out==poison && failed.reductions[0]==1 && failed.reductions[1]==1 && !failed.reductions[2] && !work.depth);trace(failed,wanted,7);failed_space.guards(3);}
  puts("C292 CORE: exact ascending requested-edge/child/reducer order and actual failing child, no parent callback after fault");
}
void authored_branch_skips_poison_and_memo_is_once() {
  phase="authored_values_select_and_skip";rules r;fixture f;f.count=4;f.nodes[1].role=1;f.nodes[3].role=3;f.nodes[3].children[0]=0;f.nodes[3].children[1]=999;f.nodes[0].payload=1;scratch w;s::budget b{};uint64_t out=poison;
  CHECK(execute(r,f,3,w,b,out).status==g::status::matched && out==99 && f.reads[0]==1 && !f.reads[1] && !f.reductions[3]);
  const event skipped[]{{'r',3},{'e',3,0},{'r',0},{'n',0,0}};trace(f,skipped,4);w.guards(4);
  rules selected;selected.tails[0][0].result.value=1;fixture yes;yes.count=4;yes.nodes[1].role=1;yes.nodes[3].role=3;yes.nodes[3].children[0]=0;yes.nodes[3].children[1]=1;scratch chosen;s::budget work{};out=poison;
  CHECK(execute(selected,yes,3,chosen,work,out).status==g::status::matched && out==0 && yes.reductions[3]==1 && yes.masks[3]==3 && yes.captured[3][0]==1 && yes.captured[3][1]==42);chosen.guards(4);
  phase="DAG_one_reducer_per_node";rules dag;dag.tails[0][0].result.value=7;fixture shared;shared.count=3;shared.nodes[2].role=2;shared.nodes[2].children[0]=shared.nodes[2].children[1]=0;scratch memo;s::budget steps{};steps.maximum_steps=11;out=poison;
  CHECK(execute(dag,shared,2,memo,steps,out).status==g::status::matched && out==42 && shared.reads[0]==1 && shared.reductions[0]==1 && shared.reductions[2]==1 && shared.captured[2][0]==7 && shared.captured[2][1]==7 && steps.steps==11 && !steps.depth);
  fixture tight;tight.count=3;tight.nodes[2].role=2;tight.nodes[2].children[0]=tight.nodes[2].children[1]=0;scratch stopped;s::budget cap{};cap.maximum_steps=10;out=poison;
  const auto got=execute(dag,tight,2,stopped,cap,out);CHECK(got.status==g::status::exhausted && got.node==2 && out==poison && tight.reductions[0]==1 && !tight.reductions[2] && cap.steps==10 && !cap.depth);memo.guards(3);stopped.guards(3);
  puts("C292 CORE: authored guard skips invalid child, true branch consumes authored child values, DAG memo11/10 exact steps");
}
void preflight_all_unused_results_and_aliases() {
  phase="all_unused_native_literal_preflight";
  for(unsigned fault=0;fault<8;++fault){rules r;r.tails[0][0].result={s::result_kind::literal,s::no_slot,g::no_native,7};r.tails[3][1].result.value=UINT64_MAX;auto& unused=r.tails[3][1].result;fixture f;scratch w;const auto saved=w;s::budget b{};auto bindings=bind(f);uint64_t out=poison;
    switch(fault){case 0:unused.slot=0;break;case 1:unused.action=g::no_native;break;case 2:unused.action=3;break;case 3:bindings.reduce=nullptr;break;case 4:unused.rejection=g::status::invalid;break;case 5:unused.kind=s::result_kind(255);break;case 6:bindings.action_count=0;break;case 7:unused.rejection=g::status::blocked;break;}
    const auto got=s::execute(r.description,bindings,1,0,w.view(1),b,out);CHECK(got.status==g::status::invalid && got.node==s::no_node && out==poison && !f.event_count && !b.steps && !b.depth && !memcmp(w.values,saved.values,sizeof w.values) && !memcmp(w.states,saved.states,sizeof w.states));}
  for(unsigned alias=0;alias<2;++alias){rules r;fixture f;scratch w;const auto saved=w;s::budget b{};uint64_t out=poison;auto space=w.view(1);auto* target=&out;
    if(alias==0)target=space.values;else space.states=reinterpret_cast<uint8_t*>(space.values);
    const auto got=s::execute(r.description,bind(f),1,0,space,b,*target);CHECK(got.status==g::status::invalid && got.node==s::no_node && out==poison && !f.event_count && !b.steps && !b.depth && !memcmp(w.values,saved.values,sizeof w.values) && !memcmp(w.states,saved.states,sizeof w.states));}
  puts("C292 CORE:8 unreachable-result faults plus2 scratch/output alias faults precede callbacks, budget and scratch mutation");
}
void native_equivalent_steps_and_cumulative_work() {
  phase="native_equivalent_result_charge";rules literal;literal.tails[0][0].result.value=42;rules native;native.tails[0][0].result={s::result_kind::native,s::no_slot,0,0};fixture a,c;a.nodes[0].payload=c.nodes[0].payload=17;scratch x,y;s::budget bx{},by{};uint64_t out=poison,raw=poison;
  CHECK(execute(literal,a,0,x,bx,out).status==g::status::matched && out==42);CHECK(execute(native,c,0,y,by,raw).status==g::status::matched && raw==17 && bx.steps==4 && by.steps==4 && a.reductions[0]==c.reductions[0]);
  fixture short_work;scratch z;s::budget cap{};cap.maximum_steps=3;out=poison;const auto too_short=execute(literal,short_work,0,z,cap,out);CHECK(too_short.status==g::status::exhausted && out==poison && !short_work.reductions[0] && cap.steps==3 && !cap.depth);
  fixture fresh;scratch reused;s::budget cumulative{};cumulative.maximum_steps=8;out=poison;
  CHECK(execute(literal,fresh,0,reused,cumulative,out).status==g::status::matched && cumulative.steps==4);
  CHECK(execute(literal,fresh,0,reused,cumulative,out).status==g::status::matched && cumulative.steps==8 && fresh.reads[0]==2 && fresh.reductions[0]==2);
  const auto events=fresh.event_count;out=poison;const auto exhausted=execute(literal,fresh,0,reused,cumulative,out);CHECK(exhausted.status==g::status::exhausted && out==poison && fresh.event_count==events && cumulative.steps==8 && !cumulative.depth);
  x.guards(1);y.guards(1);z.guards(1);reused.guards(1);puts("C292 CORE: same native4-step charge,3-step refusal before reducer, fresh calls and cumulative8 exhaustion without refuel");
}
} // namespace
int main(){authored_values_discard_native_payload();statuses_stage_output_and_preserve_private_effects();demanded_children_order_and_fault_node();authored_branch_skips_poison_and_memo_is_once();preflight_all_unused_results_and_aliases();native_equivalent_steps_and_cumulative_work();puts("C292 independent semantic native_literal: PASS");}
