#include <ckit/semantic.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
namespace {
namespace s = ckit::semantic;
namespace g = ckit::grammar;
char const* active = "setup";
[[noreturn]] void fail(char const* text, int line) noexcept {
  fprintf(stderr,"test_semantic_plans:%d [%s]: %s\n",line,active,text); abort();
}
#define CHECK(x) do { if (!(x)) fail(#x,__LINE__); } while(false)
constexpr uint64_t sentinel=0xfedcba9876543210ULL;
struct node {
  uint64_t role{},literal{};
  s::node_id child[3]{s::no_node,s::no_node,s::no_node};
  g::status read_result{g::status::matched},reduce_result{g::status::matched};
};
struct event { char kind{};s::node_id id{};size_t detail{}; };
struct fixture {
  node nodes[130]{};size_t count{};
  event events[1024]{};size_t event_count{},reads[130]{},reductions[130]{};
  bool ordered_edges{};g::status edge_result{g::status::matched};
  void log(char kind,s::node_id id,size_t detail=0) noexcept {
    CHECK(event_count<1024);events[event_count++]={kind,id,detail};
  }
};
g::status read(void* opaque,s::node_id id,s::node_view& out) noexcept {
  auto& f=*static_cast<fixture*>(opaque);CHECK(id<f.count);
  auto const& n=f.nodes[id];f.log('r',id);++f.reads[id];
  out.facts.words[0]=n.role;out.facts.words[1]=n.literal;
  for(size_t i=0;i<3;++i)out.children[i]=n.child[i];
  return n.read_result;
}
g::status edge(void* opaque,s::node_id parent,uint8_t slot,s::node_id child) noexcept {
  auto& f=*static_cast<fixture*>(opaque);
  CHECK(parent<f.count&&slot<3&&f.nodes[parent].child[slot]==child);f.log('e',parent,slot);
  if(f.edge_result!=g::status::matched)return f.edge_result;
  return f.ordered_edges&&child>=parent?g::status::invalid:g::status::matched;
}
g::status reduce(void* opaque,uint16_t action,s::node_id id,
                 uint64_t const* values,uint8_t visited,uint64_t& out) noexcept {
  auto& f=*static_cast<fixture*>(opaque);CHECK(id<f.count&&action<3);
  f.log('n',id,action);++f.reductions[id];out=sentinel^1;
  if(f.nodes[id].reduce_result!=g::status::matched)return f.nodes[id].reduce_result;
  if(action==0){CHECK(!visited);out=f.nodes[id].literal;}
  else if(action==1){CHECK(visited==1);out=values[0]+3;}
  else{CHECK(visited==3);out=values[0]+values[1];}
  return g::status::matched;
}
s::bindings bind(fixture& f) noexcept {return {read,edge,reduce,&f,3};}
struct scratch {
  uint64_t values[132]{};uint8_t states[132]{};
  scratch() noexcept {for(size_t i=0;i<132;++i){values[i]=sentinel+i;states[i]=0x5a;}}
  s::workspace view(size_t count) noexcept {return {values+1,states+1,count};}
  void guards(size_t used) const noexcept {
    CHECK(values[0]==sentinel&&states[0]==0x5a);
    for(size_t i=used+1;i<132;++i)CHECK(values[i]==sentinel+i&&states[i]==0x5a);
  }
};
g::clause route(uint16_t action,g::predicate const* predicates=nullptr,size_t count=0) noexcept {
  g::clause out{};out.native_action=action;out.predicates=predicates;out.count=count;return out;
}
s::result_recipe result(s::result_kind kind,uint8_t slot=s::no_slot,
                        uint16_t action=g::no_native,uint64_t value=0) noexcept {
  return {kind,slot,action,value};
}
// Independent fixture language: literal, copy, add-three, sum, AND, select,
// opaque boundary and authored rejection. No consumer AST or MIR is involved.
struct rules {
  g::predicate roles[8]{},zero{0,0,~uint64_t{0},0};
  g::clause routes[8]{},selectors[8][2]{};
  s::continuation tails[8][2]{};s::node_recipe recipes[8]{};
  s::description description{routes,8,recipes,8};
  rules() noexcept {
    for(size_t i=0;i<8;++i){
      roles[i]={0,0,~uint64_t{0},i};routes[i]=route(uint16_t(i),roles+i,1);
      selectors[i][0]=route(0);selectors[i][1]=route(1);
      recipes[i]={0,selectors[i],1,tails[i],1};
    }
    tails[0][0].result=result(s::result_kind::native,s::no_slot,0);
    tails[1][0]={1,result(s::result_kind::copy,0)};
    tails[2][0]={1,result(s::result_kind::native,s::no_slot,1)};
    tails[3][0]={3,result(s::result_kind::native,s::no_slot,2)};
    for(size_t i=4;i<=5;++i){
      recipes[i].prefix_mask=1;recipes[i].route_count=recipes[i].tail_count=2;
      selectors[i][0]=route(0,&zero,1);
    }
    tails[4][0].result=result(s::result_kind::literal,s::no_slot,g::no_native,0);
    tails[4][1]={2,result(s::result_kind::truth,1)};
    tails[5][0]={4,result(s::result_kind::copy,2)};
    tails[5][1]={2,result(s::result_kind::copy,1)};
    tails[6][0].result=result(s::result_kind::literal,s::no_slot,g::no_native,99);
    tails[7][0].result=result(s::result_kind::reject);
  }
  void all_children() noexcept {
    for(size_t i=4;i<=5;++i){
      recipes[i].prefix_mask=0;recipes[i].route_count=recipes[i].tail_count=1;
      selectors[i][0]=route(0);
      tails[i][0]={uint8_t(i==4?3:7),result(s::result_kind::literal,s::no_slot,g::no_native,1)};
    }
  }
};
s::outcome execute(rules const& r,fixture& f,s::node_id root,scratch& w,
                   s::budget& budget,uint64_t& out) noexcept {
  return s::execute(r.description,bind(f),f.count,root,w.view(f.count),budget,out);
}
void trace(fixture const& f,event const* expected,size_t count) noexcept {
  if(f.event_count!=count){
    for(size_t i=0;i<f.event_count;++i)fprintf(stderr,"%c%zu/%zu ",f.events[i].kind,f.events[i].id,f.events[i].detail);
    fputc('\n',stderr);
  }
  CHECK(f.event_count==count);
  for(size_t i=0;i<count;++i)
    CHECK(f.events[i].kind==expected[i].kind&&f.events[i].id==expected[i].id&&f.events[i].detail==expected[i].detail);
}
void dag_order_memo_and_fresh_calls() noexcept {
  active="DAG order, shared child memo and fresh current observations";
  rules r;fixture f;f.count=5;f.ordered_edges=true;
  f.nodes[0].read_result=g::status::native_error;
  f.nodes[1].literal=7;f.nodes[2].role=1;f.nodes[2].child[0]=1;
  f.nodes[3].role=2;f.nodes[3].child[0]=1;
  f.nodes[4].role=3;f.nodes[4].child[0]=2;f.nodes[4].child[1]=3;
  scratch w;s::budget b{};b.maximum_steps=21;uint64_t out=sentinel;
  auto got=execute(r,f,4,w,b,out);
  CHECK(got.status==g::status::matched&&got.node==4&&out==17&&b.steps==21&&!b.depth);
  const event expected[]{{'r',4},{'e',4,0},{'r',2},{'e',2,0},{'r',1},{'n',1,0},
    {'e',4,1},{'r',3},{'e',3,0},{'n',3,1},{'n',4,2}};
  trace(f,expected,11);CHECK(!f.reads[0]&&f.reads[1]==1&&!f.reductions[2]);w.guards(5);
  f.nodes[1].literal=11;f.event_count=0;b={};b.maximum_steps=21;out=sentinel;
  got=execute(r,f,4,w,b,out);
  CHECK(got.status==g::status::matched&&out==25&&f.reads[1]==2&&f.reads[4]==2);
  trace(f,expected,11);w.guards(5);
  active="late cumulative exhaustion preserves output but not native private effects";
  f.event_count=0;b={};b.maximum_steps=20;out=sentinel;got=execute(r,f,4,w,b,out);
  CHECK(got.status==g::status::exhausted&&got.node==4&&out==sentinel&&b.steps==20&&!b.depth);
  CHECK(f.reductions[1]==3&&f.reductions[3]==3&&f.reductions[4]==2);w.guards(5);
  puts("semantic plans: literal17/25 DAG, exact order, memo21/20 and fresh calls");
}
void shape_all_versus_guard_and_selection() noexcept {
  active="separate all-child shape and demanded selection";
  rules shape;shape.all_children();rules value;fixture f;f.count=4;
  f.nodes[0].literal=0;f.nodes[1].role=7;f.nodes[2].literal=42;
  f.nodes[3].role=5;for(size_t i=0;i<3;++i)f.nodes[3].child[i]=i;
  scratch w;s::budget b{};uint64_t out=sentinel;
  auto got=execute(shape,f,3,w,b,out);
  CHECK(got.status==g::status::no_match&&got.node==1&&out==sentinel&&!b.depth);
  CHECK(f.reads[0]==1&&f.reads[1]==1&&!f.reads[2]);
  f.event_count=0;b={};out=sentinel;got=execute(value,f,3,w,b,out);
  CHECK(got.status==g::status::matched&&out==42&&f.reads[1]==1&&f.reads[2]==1);
  const event selected[]{{'r',3},{'e',3,0},{'r',0},{'n',0,0},{'e',3,2},{'r',2},{'n',2,0}};
  trace(f,selected,7);w.guards(4);
  // Unrequested edges are neither checked nor dereferenced.
  f.nodes[3].child[1]=s::no_node;f.event_count=0;b={};
  CHECK(execute(value,f,3,w,b,out).status==g::status::matched&&out==42);trace(f,selected,7);
  f.nodes[0].literal=1;f.event_count=0;b={};out=sentinel;
  got=execute(value,f,3,w,b,out);CHECK(got.status==g::status::invalid&&got.node==3&&out==sentinel);
  f.nodes[3].child[1]=1;f.nodes[1].role=0;f.nodes[1].literal=19;f.event_count=0;b={};
  CHECK(execute(value,f,3,w,b,out).status==g::status::matched&&out==19);
  active="guarded child and truth normalization";
  f.nodes[3].role=4;f.nodes[0].literal=0;f.nodes[1].read_result=g::status::blocked;b={};out=sentinel;
  CHECK(execute(value,f,3,w,b,out).status==g::status::matched&&out==0);
  f.nodes[0].literal=8;b={};out=sentinel;got=execute(value,f,3,w,b,out);
  CHECK(got.status==g::status::blocked&&got.node==1&&out==sentinel);
  f.nodes[1].read_result=g::status::matched;f.nodes[1].literal=~uint64_t{0};b={};
  CHECK(execute(value,f,3,w,b,out).status==g::status::matched&&out==1);
  f.nodes[1].literal=0;b={};CHECK(execute(value,f,3,w,b,out).status==g::status::matched&&out==0);
  puts("semantic plans: all-arm shape, lazy guard/select, skipped poison, truth0/1");
}
void callback_failures_and_authored_rejections() noexcept {
  active="blocked/native faults, invalid callback statuses and exact fault nodes";
  const g::status failures[]{g::status::blocked,g::status::invalid,g::status::native_error,
    g::status::no_match,g::status::need_input,g::status::exhausted,g::status(255)};
  for(unsigned phase=0;phase<3;++phase)for(auto failure:failures){
    rules r;fixture f;f.count=2;f.nodes[0].literal=7;f.nodes[1].role=1;f.nodes[1].child[0]=0;
    if(phase==0)f.nodes[0].read_result=failure;
    else if(phase==1)f.edge_result=failure;else f.nodes[0].reduce_result=failure;
    scratch w;s::budget b{};uint64_t out=sentinel;const auto got=execute(r,f,1,w,b,out);
    const auto expected=failure==g::status::blocked||failure==g::status::native_error?failure:g::status::invalid;
    CHECK(got.status==expected&&got.node==(phase==1?1u:0u)&&out==sentinel&&!b.depth);w.guards(2);
    f.nodes[0].read_result=f.nodes[0].reduce_result=f.edge_result=g::status::matched;
    f.event_count=0;b={};CHECK(execute(r,f,1,w,b,out).status==g::status::matched&&out==7);
  }
  active="authored rejection is distinct from invalid selector support";
  rules r;fixture f;f.count=1;f.nodes[0].role=7;scratch w;s::budget b{};uint64_t out=sentinel;
  auto got=execute(r,f,0,w,b,out);CHECK(got.status==g::status::no_match&&got.node==0&&out==sentinel);
  r.tails[7][0].result.rejection=g::status::invalid;b={};
  got=execute(r,f,0,w,b,out);CHECK(got.status==g::status::invalid&&got.node==0&&out==sentinel);
  f.nodes[0].role=999;b={};got=execute(r,f,0,w,b,out);
  CHECK(got.status==g::status::invalid&&got.node==0&&out==sentinel&&!f.reductions[0]);
  f.count=2;f.nodes[0].role=0;f.nodes[0].literal=1;f.nodes[1].role=4;f.nodes[1].child[0]=0;
  r.recipes[4].route_count=1;b={};out=sentinel;got=execute(r,f,1,w,b,out);
  CHECK(got.status==g::status::invalid&&got.node==1&&out==sentinel);
  puts("semantic plans: staged callback failures, authored rejection and missing selectors");
}
void whole_table_preflight() noexcept {
  active="whole-table geometry including unused recipes and tails";
  for(unsigned bad=0;bad<44;++bad){
    rules r;fixture f;f.count=1;f.nodes[0].literal=7;scratch w;const auto saved=w;
    auto bindings=bind(f);s::budget b{};uint64_t out=sentinel;
    switch(bad){
      case 0:r.description.routes=nullptr;break;case 1:r.description.route_count=0;break;
      case 2:r.description.route_count=17;break;case 3:r.description.recipes=nullptr;break;
      case 4:r.description.recipe_count=0;break;case 5:r.description.recipe_count=17;break;
      case 6:r.routes[7].native_action=8;break;case 7:r.routes[7].native_action=g::no_native;break;
      case 8:r.routes[7].copy_input=0;break;case 9:r.routes[7].emit=true;break;
      case 10:r.routes[7].narrow=true;break;case 11:r.routes[7].count=9;break;
      case 12:r.routes[7].predicates=nullptr;break;case 13:r.roles[7].input=1;break;
      case 14:r.roles[7].word=16;break;case 15:r.roles[7].mask=0;r.roles[7].value=1;break;
      case 16:r.recipes[7].prefix_mask=8;break;case 17:r.recipes[7].routes=nullptr;break;
      case 18:r.recipes[7].route_count=0;break;case 19:r.recipes[7].route_count=17;break;
      case 20:r.recipes[7].tails=nullptr;break;case 21:r.recipes[7].tail_count=0;break;
      case 22:r.recipes[7].tail_count=17;break;case 23:r.selectors[7][0].native_action=1;break;
      case 24:r.selectors[7][0].copy_input=0;break;case 25:r.selectors[7][0].emit=true;break;
      case 26:r.selectors[7][0].narrow=true;break;
      case 27:r.selectors[7][0]=route(0,&r.zero,1);break;
      case 28:r.tails[7][0].child_mask=8;break;
      case 29:r.recipes[7].prefix_mask=r.tails[7][0].child_mask=1;break;
      case 30:r.tails[7][0].result.kind=s::result_kind(255);break;
      case 31:r.tails[7][0].result=result(s::result_kind::literal,0);break;
      case 32:r.tails[7][0].result=result(s::result_kind::copy,3);break;
      case 33:r.tails[7][0].result=result(s::result_kind::copy,0);break;
      case 34:r.tails[7][0].result=result(s::result_kind::truth,0);break;
      case 35:r.tails[7][0].result=result(s::result_kind::native,s::no_slot,3);break;
      case 36:r.tails[7][0].result=result(s::result_kind::native);break;
      case 37:r.tails[7][0].result=result(s::result_kind::literal,s::no_slot,0);break;
      case 38:r.tails[7][0].result.rejection=g::status::blocked;break;
      case 39:r.tails[7][0].result=result(s::result_kind::literal);r.tails[7][0].result.rejection=g::status::invalid;break;
      case 40:bindings.read=nullptr;break;case 41:bindings.reduce=nullptr;break;
      case 42:bindings.action_count=size_t(g::no_native)+1;break;
      default:r.recipes[0].tail_count=2;r.tails[0][1].result=result(s::result_kind::native,s::no_slot,3);break;
    }
    const auto got=s::execute(r.description,bindings,1,0,w.view(1),b,out);
    CHECK(got.status==g::status::invalid&&got.node==s::no_node&&out==sentinel&&
      !f.event_count&&!b.steps&&!b.depth);
    CHECK(!memcmp(w.values,saved.values,sizeof w.values)&&!memcmp(w.states,saved.states,sizeof w.states));
  }
  puts("semantic plans:44 malformed tables before callbacks/scratch mutation");
}
void scratch_alias_and_budget_preflight() noexcept {
  active="scratch capacities, aliases and malformed budget before mutation";
  for(unsigned bad=0;bad<16;++bad){
    rules r;fixture f;f.count=2;scratch w;auto space=w.view(2);s::budget b{};
    size_t count=2,root=0;uint64_t out=sentinel;uint64_t* target=&out;
    switch(bad){
      case 0:count=0;break;case 1:root=2;break;case 2:space.count=1;break;
      case 3:space.values=nullptr;break;case 4:space.states=nullptr;break;
      case 5:space.states=reinterpret_cast<uint8_t*>(space.values);break;
      case 6:space.states=reinterpret_cast<uint8_t*>(&out);break;
      case 7:target=space.values;break;case 8:space.states=reinterpret_cast<uint8_t*>(&b);break;
      case 9:b.maximum_steps=s::max_steps+1;break;case 10:b.maximum_depth=0;break;
      case 11:b.maximum_depth=s::max_depth+1;break;case 12:b.steps=b.maximum_steps+1;break;
      case 13:b.depth=1;break;
      case 14:space.values=&b.steps;break;
      default:target=&b.steps;break;
    }
    const auto saved=w;const auto saved_budget=b;const auto saved_output=*target;
    const auto got=s::execute(r.description,bind(f),count,root,space,b,*target);
    CHECK(got.status==g::status::invalid&&got.node==s::no_node&&*target==saved_output&&!f.event_count);
    CHECK(!memcmp(w.values,saved.values,sizeof w.values)&&!memcmp(w.states,saved.states,sizeof w.states));
    CHECK(b.steps==saved_budget.steps&&b.depth==saved_budget.depth&&
      b.maximum_steps==saved_budget.maximum_steps&&b.maximum_depth==saved_budget.maximum_depth);
  }
  puts("semantic plans: scratch/result/budget alias and extent preflight, no writes");
}
void cycles_requested_edges_and_opaque_leaves() noexcept {
  active="requested cycles/ranges versus opaque boundaries and optional edge checks";
  rules r;fixture f;f.count=2;f.nodes[0].role=f.nodes[1].role=1;
  f.nodes[0].child[0]=1;f.nodes[1].child[0]=0;scratch w;s::budget b{};uint64_t out=sentinel;
  auto got=execute(r,f,0,w,b,out);
  CHECK(got.status==g::status::invalid&&got.node==0&&out==sentinel&&!b.depth);
  f.nodes[0].role=6;f.nodes[0].child[0]=0;f.event_count=0;b={};
  CHECK(execute(r,f,0,w,b,out).status==g::status::matched&&out==99&&f.event_count==1);
  f.nodes[0].role=1;f.nodes[0].child[0]=2;b={};out=sentinel;
  got=execute(r,f,0,w,b,out);CHECK(got.status==g::status::invalid&&got.node==0&&out==sentinel);
  f.nodes[0].child[0]=1;f.nodes[1].role=0;f.nodes[1].literal=23;f.ordered_edges=true;b={};
  CHECK(execute(r,f,0,w,b,out).status==g::status::invalid&&out==sentinel);
  auto bindings=bind(f);bindings.edge=nullptr;b={};
  CHECK(s::execute(r.description,bindings,2,0,w.view(2),b,out).status==g::status::matched&&out==23);
  w.guards(2);
  puts("semantic plans: requested cycle/range checks, opaque self-edge and forward IDs");
}

void ast128_and_cumulative_budget() noexcept {
  active="AST128 remains supported beyond syntax256 work";
  rules r;fixture f;f.count=128;f.nodes[0].literal=37;
  for(size_t i=1;i<128;++i){f.nodes[i].role=1;f.nodes[i].child[0]=i-1;}
  scratch w;s::budget b{};b.maximum_steps=639;b.maximum_depth=128;uint64_t out=sentinel;
  auto got=execute(r,f,127,w,b,out);
  CHECK(got.status==g::status::matched&&got.node==127&&out==37&&b.steps==639&&!b.depth);
  for(size_t i=0;i<128;++i)CHECK(f.reads[i]==1);w.guards(128);
  f.event_count=0;b={};b.maximum_steps=638;out=sentinel;got=execute(r,f,127,w,b,out);
  CHECK(got.status==g::status::exhausted&&got.node==127&&out==sentinel&&b.steps==638&&!b.depth);
  f.event_count=0;b={};b.maximum_depth=127;got=execute(r,f,127,w,b,out);
  CHECK(got.status==g::status::exhausted&&got.node==0&&out==sentinel&&!b.depth);w.guards(128);
  active="work persists between calls, without renewing memo or budget";
  fixture one;one.count=1;one.nodes[0].literal=9;scratch single;s::budget work{};work.maximum_steps=8;
  CHECK(execute(r,one,0,single,work,out).status==g::status::matched&&out==9&&work.steps==4);
  CHECK(execute(r,one,0,single,work,out).status==g::status::matched&&out==9&&work.steps==8);
  const auto events=one.event_count;out=sentinel;
  got=execute(r,one,0,single,work,out);
  CHECK(got.status==g::status::exhausted&&out==sentinel&&work.steps==8&&!work.depth&&one.event_count==events);
  work={};work.maximum_steps=0;got=execute(r,one,0,single,work,out);
  CHECK(got.status==g::status::exhausted&&out==sentinel&&!work.steps&&!work.depth&&one.event_count==events);
  single.guards(1);
  puts("semantic plans: AST128 chain639/638, depth128/127, persistent work8 and zero-work staging");
}
} // namespace
int main(){
  dag_order_memo_and_fresh_calls();shape_all_versus_guard_and_selection();
  callback_failures_and_authored_rejections();whole_table_preflight();
  scratch_alias_and_budget_preflight();cycles_requested_edges_and_opaque_leaves();ast128_and_cumulative_budget();
  puts("semantic plans: PASS");
}
