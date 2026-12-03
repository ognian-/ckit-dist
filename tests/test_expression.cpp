#include <ckit/grammar.hpp>
#include <stdio.h>
#include <stdlib.h>

namespace {
namespace g = ckit::grammar;
[[noreturn]] void failed(char const* text, int line) noexcept {
  fprintf(stderr, "test_expression:%d: %s\n", line, text); abort();
}
#define CHECK(x) do { if (!(x)) failed(#x, __LINE__); } while (false)
g::atom literal(char const* text) noexcept {
  g::atom out{}; out.kind=g::atom_kind::literal; out.literal=ckit::literal(text); return out;
}
g::atom number() noexcept {
  g::atom out{}; out.kind=g::atom_kind::token_kind; out.token=ckit::token_kind::integer; return out;
}
g::token_view token(char const* text, bool integer=false) noexcept {
  return {integer?ckit::token_kind::integer:ckit::token_kind::punctuation,ckit::literal(text)};
}
struct event {
  uint16_t action{}; uint32_t id{}; g::token_range range{};
  uint64_t before{}, child{}, value{};
  uint64_t third{}; g::token_range separator{};
};
struct fixture {
  g::token_view const* tokens{}; size_t count{};
  event events[512]{}; size_t event_count{}, observes{}, reductions{}, guards{}, lexical_guards{};
  g::operand_phase phases[1024]{}; size_t positions[1024]{};
  g::status observation{g::status::matched}, leaf_result{g::status::matched};
  g::status conditional_result{g::status::matched};
  g::status sequence_result{g::status::matched};
  g::status assignment_result{g::status::matched};
  g::status postfix_result{g::status::matched};
  uint64_t support{}; bool reject_prefix{}, reject_primary{}, reject_operator{};
  uint64_t observed_candidates{}; size_t observed_matches{};
  g::expression_diagnostic diagnostic{}; size_t diagnostics{};
};
g::token_view at(void const* opaque,size_t index) noexcept {
  auto const& f=*static_cast<fixture const*>(opaque); CHECK(index<f.count); return f.tokens[index];
}
g::status observe(void* opaque,g::operand_phase,g::token_stream const&,size_t,size_t,
    g::syntax_matches const& matches,ckit::fact_value& out) noexcept {
  auto& f=*static_cast<fixture*>(opaque); ++f.observes; CHECK(matches.count);
  f.observed_matches=matches.count; f.observed_candidates=0;
  for(size_t i=0;i<matches.count;++i)f.observed_candidates|=matches.matches[i].candidates;
  out.words[0]=f.support; return f.observation;
}
g::status leaf(void* opaque,uint16_t action,uint32_t id,g::token_range head,
    uint64_t before,uint64_t child,uint64_t& out) noexcept {
  auto& f=*static_cast<fixture*>(opaque); CHECK(head.present&&head.end>head.begin);
  CHECK(f.event_count<512);
  switch(action){
    case 0: out=20; break;
    case 1: out=before+child; break;
    case 2: {
      auto const t=f.tokens[head.begin]; CHECK(head.end==head.begin+1&&t.kind==ckit::token_kind::integer&&t.text.size==1);
      out=uint64_t(t.text.data[0]-'0'); break;
    }
    case 3: out=100+child; break;
    case 4: out=child*3; break;
    default: CHECK(false);
  }
  f.events[f.event_count++]={action,id,head,before,child,out}; return action==4?f.postfix_result:f.leaf_result;
}
g::status reduce(void* opaque,uint16_t action,uint32_t id,g::token_range operation,
    uint64_t lhs,uint64_t rhs,uint64_t& out) noexcept {
  auto& f=*static_cast<fixture*>(opaque); CHECK(action<4&&f.event_count<512);
  out=action==3?lhs*10+rhs:action==2?rhs:action?lhs*rhs:lhs+rhs; ++f.reductions;
  f.events[f.event_count++]={uint16_t(10+action),id,operation,lhs,rhs,out};
  return action==3?f.assignment_result:action==2?f.sequence_result:g::status::matched;
}
bool operand_guard(void* opaque,g::operand_phase phase,g::token_stream const&,size_t first,size_t) noexcept {
  auto& f=*static_cast<fixture*>(opaque); CHECK(f.guards<1024);
  f.phases[f.guards]=phase; f.positions[f.guards++]=first;
  return phase==g::operand_phase::prefix?!f.reject_prefix:!f.reject_primary;
}
bool lexical_guard(void* opaque,g::token_stream const&,size_t,size_t) noexcept {
  auto& f=*static_cast<fixture*>(opaque); ++f.lexical_guards; return !f.reject_operator;
}
void diagnose(void* opaque,g::expression_diagnostic const& problem) noexcept {
  auto& f=*static_cast<fixture*>(opaque); f.diagnostic=problem; ++f.diagnostics;
}
g::expression_callbacks callbacks(fixture& f,bool observing=false) noexcept {
  return {observing?observe:nullptr,leaf,reduce,operand_guard,lexical_guard,diagnose,{},&f,4,2};
}

// Leaves only convert/store values. The engine owns child traversal, form
// selection, closure, precedence and semantic routing.
struct rules {
  g::atom prefix_atom{literal("@")}, open_atom{literal("(")}, integer_atom{number()}, close_atom{literal(")")};
  g::atom add_atom{literal("+")}, multiply_atom{literal("*")};
  g::production prefix{11,1,&prefix_atom,1};
  g::production primaries[3]{{21,2,&open_atom,1},{22,4,&integer_atom,1},{23,8,&open_atom,1}};
  g::production close{41,16,&close_atom,1};
  g::syntax_description closing{&close,1,false};
  g::operand_syntax_description syntax{{&prefix,1,false},{primaries,3,false}};
  g::operand_binding bindings[4]{
    {g::operand_phase::prefix,11,g::operand_form::prefix,0,1,nullptr},
    {g::operand_phase::primary,21,g::operand_form::group,g::no_native,g::no_native,&closing},
    {g::operand_phase::primary,22,g::operand_form::atom,g::no_native,2,nullptr},
    {g::operand_phase::primary,23,g::operand_form::group,g::no_native,3,&closing}};
  g::predicate prefix_test{0,0,1,1}, ordinary_group{0,0,2,2}, integer_test{0,0,4,4};
  g::predicate observed_group[2]{{0,0,8,8},{1,0,1,1}};
  g::clause routes[4]{};
  g::operand_semantic_description meaning{routes,4,bindings,4};
  g::binary_operator operators[2]{{31,&add_atom,1,1,g::associativity::left},
    {32,&multiply_atom,1,2,g::associativity::left}};
  g::binary_semantic_binding binary_bindings[2]{{31,0},{32,1}};
  g::binary_syntax_description binary{operators,2};
  g::binary_semantic_description binary_meaning{binary_bindings,2};
  g::atom question_atom{literal("?")}, colon_atom{literal(":")};
  g::production question{71,0,&question_atom,1}, colon{72,0,&colon_atom,1};
  g::conditional_syntax_description conditional{&question,&colon};
  g::conditional_semantic_binding conditional_meaning{71,72,0};
  g::atom comma_atom{literal(",")};
  g::production comma{73,0,&comma_atom,1};
  g::sequence_syntax_description sequence{&comma};
  g::sequence_semantic_binding sequence_meaning{73,2};
  g::atom assignment_atom{literal("=")};
  g::production assignment{74,0,&assignment_atom,1};
  g::assignment_syntax_description assignments{&assignment,1};
  g::binary_semantic_binding assignment_binding{74,3};
  g::binary_semantic_description assignment_meaning{&assignment_binding,1};
  g::atom postfix_atom{literal("$")};
  g::production postfix_operation{75,0,&postfix_atom,1};
  g::postfix_syntax_description postfix{&postfix_operation};
  g::postfix_semantic_binding postfix_meaning{75,4};
  rules() noexcept {
    routes[0].predicates=&prefix_test; routes[0].count=1; routes[0].native_action=0;
    routes[1].predicates=observed_group; routes[1].count=2; routes[1].native_action=3;
    routes[2].predicates=&ordinary_group; routes[2].count=1; routes[2].native_action=1;
    routes[3].predicates=&integer_test; routes[3].count=1; routes[3].native_action=2;
  }
};
g::status parse(rules const& r,fixture& f,size_t& cursor,uint64_t& value,g::binary_budget& budget,
    bool observing=false,size_t group_depth=256,size_t operand_depth=0) noexcept {
  return g::parse_expression(r.binary,r.binary_meaning,r.syntax,r.meaning,{&f,f.count,at},
    cursor,f.count,value,callbacks(f,observing),budget,group_depth,operand_depth);
}
g::status reduce_conditional(void* opaque,uint16_t action,uint32_t id,g::token_range question,
    g::token_range colon,uint64_t test,uint64_t yes,uint64_t no,uint64_t& out) noexcept {
  auto& f=*static_cast<fixture*>(opaque);CHECK(!action&&id==71&&question.present&&colon.present&&f.event_count<512);
  out=test?yes:no;f.events[f.event_count++]={20,id,question,test,yes,out,no,colon};return f.conditional_result;
}
g::status parse_conditional(rules const& r,fixture& f,size_t& cursor,uint64_t& value,
    g::binary_budget& budget) noexcept {
  auto calls=callbacks(f);calls.reduce3=reduce_conditional;calls.conditional_action_count=1;
  return g::parse_expression(r.binary,r.binary_meaning,r.syntax,r.meaning,r.conditional,r.conditional_meaning,
    {&f,f.count,at},cursor,f.count,value,calls,budget);
}
g::status parse_sequence(rules const& r,fixture& f,size_t& cursor,uint64_t& value,
    g::binary_budget& budget) noexcept {
  auto calls=callbacks(f);
  calls.binary_action_count=3;
  calls.reduce3=reduce_conditional;
  calls.conditional_action_count=1;
  return g::parse_expression(r.binary,r.binary_meaning,r.syntax,r.meaning,
    r.conditional,r.conditional_meaning,r.sequence,r.sequence_meaning,
    {&f,f.count,at},cursor,f.count,value,calls,budget);
}
void event_is(fixture const& f,size_t i,uint16_t action,uint32_t id,size_t begin,size_t end,
    uint64_t before,uint64_t child,uint64_t value) noexcept {
  CHECK(i<f.event_count); auto const& e=f.events[i];
  CHECK(e.action==action&&e.id==id&&e.range.present&&e.range.begin==begin&&e.range.end==end);
  CHECK(e.before==before&&e.child==child&&e.value==value);
}
g::status parse_assignment(rules const& r,fixture& f,size_t& cursor,uint64_t& value,
    g::binary_budget& budget) noexcept {
  auto calls=callbacks(f);calls.binary_action_count=4;calls.reduce3=reduce_conditional;calls.conditional_action_count=1;
  return g::parse_expression(r.binary,r.binary_meaning,r.syntax,r.meaning,
    r.conditional,r.conditional_meaning,r.sequence,r.sequence_meaning,
    r.assignments,r.assignment_meaning,{&f,f.count,at},cursor,f.count,value,calls,budget);
}
g::status parse_postfix(rules const& r,fixture& f,size_t& cursor,uint64_t& value,
    g::binary_budget& budget) noexcept {
  auto calls=callbacks(f);calls.leaf_action_count=5;calls.binary_action_count=4;calls.reduce3=reduce_conditional;calls.conditional_action_count=1;
  return g::parse_expression(r.binary,r.binary_meaning,r.syntax,r.meaning,
    r.conditional,r.conditional_meaning,r.sequence,r.sequence_meaning,
    r.assignments,r.assignment_meaning,r.postfix,r.postfix_meaning,
    {&f,f.count,at},cursor,f.count,value,calls,budget);
}
void forms_and_data_owned_routes() noexcept {
  g::token_view tokens[]{token("@"),token("("),token("2",true),token("+"),token("3",true),token(")"),token("*"),token("4",true)};
  rules r; fixture f{tokens,8}; size_t cursor{}; uint64_t value=999; g::binary_budget budget{};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==8&&value==100);
  CHECK(f.event_count==7&&f.reductions==2&&!f.observes&&!budget.depth&&budget.steps);
  event_is(f,0,0,11,0,1,0,0,20); event_is(f,1,2,22,2,3,0,0,2);
  event_is(f,2,2,22,4,5,0,0,3); event_is(f,3,10,31,3,4,2,3,5);
  event_is(f,4,1,11,0,1,20,5,25); event_is(f,5,2,22,7,8,0,0,4);
  event_is(f,6,11,32,6,7,25,4,100);
  CHECK(f.phases[0]==g::operand_phase::prefix&&f.positions[0]==0);
  CHECK(f.phases[1]==g::operand_phase::prefix&&f.positions[1]==1);
  CHECK(f.phases[2]==g::operand_phase::primary&&f.positions[2]==1);

  // With identical leaves/source, completed support selects the OTHER actual
  // group head. Its independently authored binding adds100 after its child.
  fixture observed{tokens,8}; observed.support=1; cursor=0; value=999; budget={};
  CHECK(parse(r,observed,cursor,value,budget,true)==g::status::matched&&value==500);
  event_is(observed,4,3,23,1,2,0,5,105);
  event_is(observed,5,1,11,0,1,20,105,125);
  g::token_view arithmetic[]{token("2",true),token("+"),token("3",true),token("*"),token("4",true)};
  fixture ordinary{arithmetic,5}; cursor=0; budget={};
  CHECK(parse(r,ordinary,cursor,value,budget)==g::status::matched&&value==14);
  r.operators[0].precedence=3; fixture changed{arithmetic,5}; cursor=0; budget={};
  CHECK(parse(r,changed,cursor,value,budget)==g::status::matched&&value==20);
  puts("expression: engine-owned atom/prefix/group children, prelude/close order and independent routing");
}
void observations_and_staged_failures() noexcept {
  g::token_view grouped[]{token("("),token("2",true),token(")")}; rules r;
  fixture pending{grouped,3}; pending.observation=g::status::blocked;
  size_t cursor{}; uint64_t value=777; g::binary_budget budget{};
  CHECK(parse(r,pending,cursor,value,budget,true)==g::status::blocked&&cursor==0&&value==777);
  CHECK(pending.observes==1&&!pending.event_count&&pending.observed_matches==2&&pending.observed_candidates==10);
  fixture negative{grouped,3}; cursor=0; budget={};
  CHECK(parse(r,negative,cursor,value,budget,true)==g::status::matched&&value==2);
  // A statically valid but absent head cannot run its value leaf.
  constexpr uint16_t absent_heads[]{0,2};
  for(auto absent:absent_heads){
    r.routes[2].native_action=absent; fixture wrong{grouped,3}; cursor=0; value=777; budget={};
    CHECK(parse(r,wrong,cursor,value,budget,true)==g::status::invalid&&cursor==0&&value==777&&!wrong.event_count);
  }
  r.routes[2].native_action=1;
  g::token_view absent_close[]{token("@"),token("("),token("2",true)};
  fixture incomplete{absent_close,3}; cursor=0; budget={};
  CHECK(parse(r,incomplete,cursor,value,budget)==g::status::need_input&&cursor==0&&value==777);
  CHECK(incomplete.event_count==2&&incomplete.diagnostics&&incomplete.diagnostic.problem==g::expression_problem::closing);
  CHECK(incomplete.diagnostic.head_id==21&&incomplete.diagnostic.head.begin==1&&budget.steps&&!budget.depth);
  g::token_view invalid_close[]{token("("),token("2",true),token("]")};
  fixture malformed{invalid_close,3}; cursor=0; budget={};
  CHECK(parse(r,malformed,cursor,value,budget)==g::status::no_match&&cursor==0&&value==777);
  CHECK(malformed.diagnostic.problem==g::expression_problem::closing&&malformed.diagnostic.cursor==2);
  g::token_view prefix[]{token("@"),token("2",true)};
  fixture native_failure{prefix,2}; native_failure.leaf_result=g::status::native_error; cursor=0; budget={};
  CHECK(parse(r,native_failure,cursor,value,budget)==g::status::native_error&&cursor==0&&value==777);
  CHECK(native_failure.event_count==1); // Prelude effect persists; child never ran.
  fixture guard{prefix,2}; guard.reject_prefix=true; cursor=0; budget={};
  CHECK(parse(r,guard,cursor,value,budget)==g::status::native_error&&!guard.event_count&&guard.guards==1);
  g::token_view atom[]{token("2",true)};fixture primary_guard{atom,1};primary_guard.reject_primary=true;cursor=0;budget={};
  CHECK(parse(r,primary_guard,cursor,value,budget)==g::status::native_error&&!primary_guard.event_count&&primary_guard.guards==2);
  fixture bad_observer{atom,1};bad_observer.observation=g::status::no_match;cursor=0;budget={};
  CHECK(parse(r,bad_observer,cursor,value,budget,true)==g::status::invalid&&!bad_observer.event_count);
  puts("expression: real blocked/completed observations, actual-head membership and staged failures");
}
void incomplete_prefix_is_not_absence() noexcept {
  rules r;g::atom prefix[]{literal("+"),literal("+")},integer=number();
  r.prefix.atoms=prefix;r.prefix.count=2;r.integer_atom=literal("+");r.bindings[2].value_action=0;
  r.primaries[2].atoms=&integer;r.bindings[3]={g::operand_phase::primary,23,g::operand_form::atom,g::no_native,2,nullptr};
  g::predicate integer_route{0,0,8,8};r.routes[1].predicates=&integer_route;r.routes[1].count=1;
  g::token_view incomplete[]{token("+")};fixture f{incomplete,1};size_t cursor{};uint64_t value=777;g::binary_budget budget{};
  CHECK(parse(r,f,cursor,value,budget,true)==g::status::need_input&&cursor==0&&value==777);
  CHECK(f.guards==1&&f.phases[0]==g::operand_phase::prefix&&!f.observes&&!f.event_count);
  CHECK(f.diagnostic.problem==g::expression_problem::operand&&f.diagnostic.phase==g::operand_phase::prefix);
  g::token_view complete[]{token("+"),token("+"),token("2",true)};fixture whole{complete,3};cursor=0;budget={};
  CHECK(parse(r,whole,cursor,value,budget)==g::status::matched&&cursor==3&&value==22);
  event_is(whole,0,0,11,0,2,0,0,20);event_is(whole,1,2,23,2,3,0,0,2);event_is(whole,2,1,11,0,2,20,2,22);
  g::token_view absent[]{token("2",true)};fixture plain{absent,1};cursor=0;budget={};
  CHECK(parse(r,plain,cursor,value,budget)==g::status::matched&&value==2&&plain.event_count==1);
  rules ordinary;g::token_view no_child[]{token("@")};fixture missing{no_child,1};cursor=0;value=777;budget={};
  CHECK(parse(ordinary,missing,cursor,value,budget)==g::status::need_input&&cursor==0&&value==777);
  CHECK(missing.event_count==1&&missing.diagnostic.problem==g::expression_problem::operand&&missing.diagnostic.cursor==1);
}
void whole_preflight_and_budgets() noexcept {
  g::token_view tokens[]{token("@"),token("2",true)};
  for(unsigned fault=0;fault<13;++fault){rules r;
    switch(fault){
      case 0:r.primaries[2].id=21;break;
      case 1:r.bindings[3].head_id=99;break;
      case 2:r.close_atom.lookahead=true;break;
      case 3:r.bindings[0].before_action=4;break;
      case 4:r.routes[3].native_action=4;break;
      case 5:r.routes[3].copy_input=2;break;
      case 6:r.integer_atom.capture=8;break;
      case 7:r.binary_bindings[1].native_action=2;break;
      case 8:r.prefix_atom.kind=g::atom_kind::remainder;break;
      case 9:r.bindings[2].value_action=g::no_native;break;
      case 10:r.meaning.route_count=17;break;
      case 11:r.primaries[2].count=65;break;
      case 12:r.routes[3].count=9;break;
    }
    fixture f{tokens,2}; size_t cursor{}; uint64_t value=777; g::binary_budget budget{};
    CHECK(parse(r,f,cursor,value,budget,true)==g::status::invalid&&cursor==0&&value==777);
    CHECK(!f.guards&&!f.observes&&!f.event_count&&!f.reductions&&!f.lexical_guards&&!f.diagnostics&&!budget.steps);
  }
  rules r; fixture limited{tokens,2}; size_t cursor{}; uint64_t value=777;
  g::binary_budget budget{1,256};
  CHECK(parse(r,limited,cursor,value,budget)==g::status::exhausted&&cursor==0&&value==777&&budget.steps&&!budget.depth);
  const auto charged=budget.steps;
  CHECK(parse(r,limited,cursor,value,budget)==g::status::exhausted&&budget.steps>=charged);
  // No test callback parses children. These chains exercise the compiled
  // driver with the same work/depth budget, whose active depth must unwind.
  g::token_view prefixes[128]{};for(size_t i=0;i<127;++i)prefixes[i]=token("@");prefixes[127]=token("2",true);
  fixture deep_prefix{prefixes,128};cursor=0;budget={};
  CHECK(parse(r,deep_prefix,cursor,value,budget)==g::status::matched&&cursor==128&&value==2542&&!budget.depth);
  fixture prefix_limit{prefixes,128};cursor=0;value=777;budget={65536,8};
  CHECK(parse(r,prefix_limit,cursor,value,budget)==g::status::exhausted&&cursor==0&&value==777&&!budget.depth);
  CHECK(prefix_limit.diagnostic.problem==g::expression_problem::prefix_depth);
  g::token_view groups[241]{};for(size_t i=0;i<120;++i)groups[i]=token("(");groups[120]=token("2",true);
  for(size_t i=121;i<241;++i)groups[i]=token(")");
  fixture deep_group{groups,241};cursor=0;budget={};
  CHECK(parse(r,deep_group,cursor,value,budget,false,120)==g::status::matched&&cursor==241&&value==2&&!budget.depth);
  CHECK(deep_group.event_count==1);
  fixture no_group{groups,241};cursor=0;value=777;budget={};
  CHECK(parse(r,no_group,cursor,value,budget,false,0)==g::status::exhausted&&cursor==0&&value==777&&!no_group.event_count);
  CHECK(no_group.diagnostic.problem==g::expression_problem::group_depth&&no_group.diagnostic.head.begin==0);
  puts("expression: whole late-table preflight, shared budgets and compact recursive composition");
}
void combined_operand_limit_is_optional_and_counts_forms() noexcept {
  rules r;
  // Eight alternating prefix/group pairs make16 active operand forms. The
  // atom is still legal at that depth; it adds no seventeenth form.
  for(unsigned extra=0;extra<3;++extra){
    g::token_view input[27]{};size_t count{};
    for(unsigned i=0;i<8;++i){input[count++]=token("@");input[count++]=token("(");}
    if(extra)input[count++]=token(extra==1?"@":"(");
    input[count++]=token("2",true);
    for(unsigned i=0;i<8+(extra==2);++i)input[count++]=token(")");
    fixture bounded{input,count};size_t cursor{};uint64_t value=777;g::binary_budget budget{};
    const auto result=parse(r,bounded,cursor,value,budget,false,256,16);
    CHECK(!budget.depth&&budget.steps);
    if(!extra){
      CHECK(result==g::status::matched&&cursor==count&&value==162&&bounded.event_count==17);
      event_is(bounded,8,2,22,16,17,0,0,2);
    }else{
      CHECK(result==g::status::exhausted&&cursor==0&&value==777&&bounded.event_count==8);
      CHECK(bounded.diagnostic.problem==(extra==1?g::expression_problem::prefix_depth:g::expression_problem::group_depth));
      CHECK(bounded.diagnostic.head.present&&bounded.diagnostic.head.begin==16&&bounded.diagnostic.head.end==17);
      // The seventeenth prefix has not emitted a prelude, nor has a group
      // entered its child. Raising only the new bound permits the SAME input.
      fixture admitted{input,count};cursor=0;budget={};
      CHECK(parse(r,admitted,cursor,value,budget,false,256,17)==g::status::matched&&cursor==count&&
        value==(extra==1?182u:162u)&&!budget.depth);
    }
  }
  g::token_view atom[]{token("2",true)};fixture invalid{atom,1};size_t cursor{};uint64_t value=777;
  g::binary_budget untouched{65536,256,11,0};
  CHECK(parse(r,invalid,cursor,value,untouched,true,256,257)==g::status::invalid&&cursor==0&&value==777);
  CHECK(untouched.steps==11&&!untouched.depth&&!invalid.event_count&&!invalid.guards&&
    !invalid.observes&&!invalid.lexical_guards&&!invalid.diagnostics);

  // The old independent group/prefix limits allow more than256 COMBINED
  // forms. Omitting the optional argument and passing0 must both retain that
  // admission; silently defaulting to256 would reject the last opening here.
  g::token_view deep[387]{};size_t count{};
  for(unsigned i=0;i<128;++i)deep[count++]=token("@");
  for(unsigned i=0;i<129;++i)deep[count++]=token("(");
  deep[count++]=token("2",true);for(unsigned i=0;i<129;++i)deep[count++]=token(")");
  CHECK(count==387);fixture defaulted{deep,count};cursor=0;g::binary_budget budget{};
  CHECK(g::parse_expression(r.binary,r.binary_meaning,r.syntax,r.meaning,{&defaulted,count,at},
    cursor,count,value,callbacks(defaulted),budget)==g::status::matched&&cursor==count&&value==2562&&!budget.depth);
  fixture disabled{deep,count};cursor=0;g::binary_budget explicit_budget{};
  CHECK(parse(r,disabled,cursor,value,explicit_budget,false,256,0)==g::status::matched&&cursor==count&&value==2562);
  CHECK(!explicit_budget.depth&&explicit_budget.steps==budget.steps&&disabled.event_count==257);
  fixture enabled{deep,count};cursor=0;value=777;budget={};
  CHECK(parse(r,enabled,cursor,value,budget,false,256,256)==g::status::exhausted&&cursor==0&&value==777);
  CHECK(!budget.depth&&enabled.event_count==128&&enabled.diagnostic.problem==g::expression_problem::group_depth&&
    enabled.diagnostic.head.begin==256);
  puts("expression: optional combined nesting16/17, prelude-before-limit fence and default-disabled admission above256");
}
void combined_depth_unwinds_without_resetting_work_or_effects() noexcept {
  rules r;g::token_view input[25]{};size_t count{};
  for(unsigned i=0;i<8;++i){input[count++]=token("@");input[count++]=token("(");}
  input[count++]=token("2",true);for(unsigned i=0;i<8;++i)input[count++]=token(")");
  // Reach the atom with all16 forms active; a native leaf can block or fail
  // there. No parent wrap runs on failure and no charged work is rolled back.
  r.bindings[0].before_action=g::no_native;
  constexpr g::status failures[]{g::status::blocked,g::status::native_error};
  for(auto failure:failures){
    fixture f{input,count};f.leaf_result=failure;size_t cursor{};uint64_t value=777;g::binary_budget budget{};
    CHECK(parse(r,f,cursor,value,budget,false,256,16)==failure&&cursor==0&&value==777);
    CHECK(!budget.depth&&budget.steps&&f.event_count==1&&!f.diagnostics);
    event_is(f,0,2,22,16,17,0,0,2);const auto charged=budget.steps;
    f.leaf_result=g::status::matched;
    CHECK(parse(r,f,cursor,value,budget,false,256,16)==g::status::matched&&cursor==count&&value==2);
    CHECK(!budget.depth&&budget.steps>charged&&f.event_count==10);
  }
  fixture limited{input,count};size_t cursor{};uint64_t value=777;g::binary_budget budget{20,256};
  CHECK(parse(r,limited,cursor,value,budget,false,256,16)==g::status::exhausted&&cursor==0&&value==777);
  CHECK(budget.steps==20&&!budget.depth);const auto effects=limited.event_count;
  CHECK(parse(r,limited,cursor,value,budget,false,256,16)==g::status::exhausted&&
    budget.steps==20&&!budget.depth&&limited.event_count==effects);
  budget.maximum_steps=65536;fixture retry{input,count};
  CHECK(parse(r,retry,cursor,value,budget,false,256,16)==g::status::matched&&cursor==count&&value==2&&
    budget.steps>20&&!budget.depth);
  puts("expression: mixed-depth blocked/error cleanup, preserved partial effects and one charged budget across recursion/retry");
}
void conditional_top_group_right_association_and_disabled_compatibility() noexcept {
  rules r;g::token_view input[]{token("1",true),token("?"),token("2",true),token(":"),token("3",true)};
  fixture f{input,5};size_t cursor{};uint64_t value=777;g::binary_budget budget{};
  CHECK(parse_conditional(r,f,cursor,value,budget)==g::status::matched&&cursor==5&&value==2&&f.event_count==4&&!budget.depth);
  event_is(f,3,20,71,1,2,1,2,2);CHECK(f.events[3].third==3&&f.events[3].separator.present&&f.events[3].separator.begin==3&&f.events[3].separator.end==4);
  fixture disabled{input,5};auto old=callbacks(disabled);old.reduce3=reduce_conditional;old.conditional_action_count=0;
  cursor=0;value=777;budget={};
  CHECK(g::parse_expression(r.binary,r.binary_meaning,r.syntax,r.meaning,{&disabled,5,at},cursor,5,value,old,budget)==g::status::matched&&cursor==1&&value==1&&disabled.event_count==1);
  g::token_view associated[]{token("1",true),token("?"),token("2",true),token(":"),token("0",true),token("?"),token("3",true),token(":"),token("4",true)};
  f={associated,9};cursor=0;budget={};CHECK(parse_conditional(r,f,cursor,value,budget)==g::status::matched&&cursor==9&&value==2&&f.event_count==7);
  event_is(f,5,20,71,5,6,0,3,4);CHECK(f.events[5].third==4&&f.events[5].separator.begin==7);
  event_is(f,6,20,71,1,2,1,2,2);CHECK(f.events[6].third==4&&f.events[6].separator.begin==3);
  g::token_view grouped[]{token("("),token("1",true),token("?"),token("2",true),token(":"),token("3",true),token(")"),token("*"),token("4",true)};
  f={grouped,9};cursor=0;budget={};CHECK(parse_conditional(r,f,cursor,value,budget)==g::status::matched&&cursor==9&&value==8&&f.event_count==6&&f.reductions==1);
  event_is(f,3,20,71,2,3,1,2,2);CHECK(f.events[3].third==3&&f.events[3].separator.begin==4);
  g::token_view prefix[]{token("@"),token("1",true),token("?"),token("2",true),token(":"),token("3",true)};
  f={prefix,6};cursor=0;budget={};CHECK(parse_conditional(r,f,cursor,value,budget)==g::status::matched&&cursor==6&&value==2);
  g::token_view prefix_group[]{token("@"),token("("),token("1",true),token("?"),token("2",true),token(":"),token("3",true),token(")")};
  f={prefix_group,8};cursor=0;budget={};CHECK(parse_conditional(r,f,cursor,value,budget)==g::status::matched&&cursor==8&&value==22);
  puts("expression: authored conditional TOP/GROUP, right association, raw three-child reductions, prefix remains operand and old overload disabled");
}
void conditional_geometry_preflight_and_transactional_failures() noexcept {
  g::token_view plain[]{token("2",true)};
  for(unsigned variant=0;variant<12;++variant){rules r;fixture f{plain,1};auto calls=callbacks(f);calls.reduce3=reduce_conditional;calls.conditional_action_count=1;
    switch(variant){case 0:r.question.id=73;break;case 1:r.colon.id=73;break;case 2:r.conditional_meaning.native_action=1;break;
      case 3:calls.reduce3=nullptr;break;case 4:calls.conditional_action_count=0;break;case 5:r.conditional.separator=nullptr;break;
      case 6:r.question.candidates=1;break;case 7:r.question_atom.capture=0;break;case 8:r.colon_atom.lookahead=true;break;
      case 9:r.question_atom.kind=g::atom_kind::remainder;break;case 10:r.question.count=0;break;default:r.conditional.opener=nullptr;break;}
    size_t cursor{};uint64_t value=777;g::binary_budget budget{};
    CHECK(g::parse_expression(r.binary,r.binary_meaning,r.syntax,r.meaning,r.conditional,r.conditional_meaning,{&f,1,at},cursor,1,value,calls,budget)==g::status::invalid&&!cursor&&value==777&&!budget.steps&&!budget.depth&&!f.event_count&&!f.guards&&!f.lexical_guards&&!f.observes&&!f.diagnostics);}
  rules r;g::atom atoms[65]{};for(unsigned i=0;i<65;++i)atoms[i]=literal(i<32?"?":":");
  r.question.atoms=atoms;r.question.count=32;r.colon.atoms=atoms+32;r.colon.count=32;
  fixture f{plain,1};size_t cursor{};uint64_t value=777;g::binary_budget budget{};
  CHECK(parse_conditional(r,f,cursor,value,budget)==g::status::matched&&cursor==1&&value==2&&f.event_count==1);
  r.colon.count=33;f={plain,1};cursor=0;value=777;budget={};
  CHECK(parse_conditional(r,f,cursor,value,budget)==g::status::invalid&&!cursor&&value==777&&!budget.steps&&!budget.depth&&!f.event_count&&!f.guards);
  g::token_view input[]{token("1",true),token("?"),token("2",true),token(":"),token("3",true)};
  const g::status outcomes[]{g::status::blocked,g::status::native_error,g::status::no_match};
  for(auto result:outcomes){rules actual;f={input,5};f.conditional_result=result;cursor=0;value=777;budget={};
    CHECK(parse_conditional(actual,f,cursor,value,budget)==(result==g::status::no_match?g::status::invalid:result)&&!cursor&&value==777&&f.event_count==4&&budget.steps&&!budget.depth);}
  puts("expression: unused-tail whole preflight before leaves, exact combined64/65 atoms and reduce3 failure staging without rolling back native effects");
}
void conditional_diagnostics_and_one_shared_budget() noexcept {
  rules r;g::token_view input[]{token("1",true),token("?"),token("2",true),token(":"),token("3",true)};
  for(size_t count=2;count<=4;++count){fixture f{input,count};size_t cursor{};uint64_t value=777;g::binary_budget budget{};
    CHECK(parse_conditional(r,f,cursor,value,budget)==g::status::need_input&&!cursor&&value==777&&budget.steps&&!budget.depth&&f.diagnostics);
    CHECK(f.diagnostic.problem==(count==3?g::expression_problem::conditional_separator:g::expression_problem::conditional_arm)&&f.diagnostic.cursor==count&&f.diagnostic.head_id==71&&f.diagnostic.head.begin==1&&f.diagnostic.head.end==2&&f.event_count==(count==2?1u:2u));}
  g::token_view wrong[]{token("1",true),token("?"),token("2",true),token(";"),token("3",true)};
  fixture f{wrong,5};size_t cursor{};uint64_t value=777;g::binary_budget budget{};
  CHECK(parse_conditional(r,f,cursor,value,budget)==g::status::no_match&&!cursor&&value==777&&f.event_count==2&&f.diagnostic.problem==g::expression_problem::conditional_separator&&f.diagnostic.cursor==3);
  g::token_view grouped[]{token("("),token("1",true),token("?"),token("2",true),token(":"),token("3",true),token(")"),token("*"),token("4",true)};
  f={grouped,9};cursor=0;budget={};CHECK(parse_conditional(r,f,cursor,value,budget)==g::status::matched&&value==8);
  const auto complete=budget.steps;CHECK(complete>1);fixture limited{grouped,9};cursor=0;value=777;budget={complete-1,256};
  CHECK(parse_conditional(r,limited,cursor,value,budget)==g::status::exhausted&&!cursor&&value==777&&budget.steps==complete-1&&!budget.depth&&limited.event_count);
  const auto charged=budget.steps;budget.maximum_steps=65536;fixture retry{grouped,9};
  CHECK(parse_conditional(r,retry,cursor,value,budget)==g::status::matched&&cursor==9&&value==8&&budget.steps>charged&&!budget.depth);
  puts("expression: missing arms/separator retain true ranges; TOP/GROUP consume one charged budget and restore active depth across retry");
}
void sequence_precedence_ranges_and_disabled_overloads() noexcept {
  rules r;
  g::token_view input[]{token("1", true), token(","), token("2", true), token(","),
                        token("3", true)};
  fixture f{input, 5};
  size_t cursor{};
  uint64_t value = 777;
  g::binary_budget budget{};
  CHECK(parse_sequence(r, f, cursor, value, budget) == g::status::matched && cursor == 5 &&
        value == 3);
  CHECK(f.event_count == 5 && f.reductions == 2 && !budget.depth);
  event_is(f, 2, 12, 73, 1, 2, 1, 2, 2);
  event_is(f, 4, 12, 73, 3, 4, 2, 3, 3);
  fixture old{input, 5};
  cursor = 0;
  value = 777;
  budget = {};
  CHECK(parse(r, old, cursor, value, budget) == g::status::matched && cursor == 1 && value == 1 &&
        old.event_count == 1);
  old = {input, 5};
  cursor = 0;
  value = 777;
  budget = {};
  CHECK(parse_conditional(r, old, cursor, value, budget) == g::status::matched && cursor == 1 &&
        value == 1 && old.event_count == 1);

  g::token_view middle[]{token("1", true), token("?"), token("2", true), token(","),
                         token("3", true), token(":"), token("4", true)};
  f = {middle, 7};
  cursor = 0;
  budget = {};
  CHECK(parse_sequence(r, f, cursor, value, budget) == g::status::matched && cursor == 7 &&
        value == 3 && f.event_count == 6);
  event_is(f, 3, 12, 73, 3, 4, 2, 3, 3);
  event_is(f, 5, 20, 71, 1, 2, 1, 3, 3);
  CHECK(f.events[5].third == 4 && f.events[5].separator.begin == 5);
  g::token_view outside[]{token("0", true), token("?"), token("2", true), token(":"),
                          token("3", true), token(","), token("4", true)};
  f = {outside, 7};
  cursor = 0;
  budget = {};
  CHECK(parse_sequence(r, f, cursor, value, budget) == g::status::matched && cursor == 7 &&
        value == 4 && f.event_count == 6);
  event_is(f, 3, 20, 71, 1, 2, 0, 2, 3);
  event_is(f, 5, 12, 73, 5, 6, 3, 4, 4);
  g::token_view grouped[]{token("("), token("1", true), token(","),      token("2", true),
                          token(")"), token("*"),       token("3", true)};
  f = {grouped, 7};
  cursor = 0;
  budget = {};
  CHECK(parse_sequence(r, f, cursor, value, budget) == g::status::matched && value == 6 &&
        f.event_count == 5);
  event_is(f, 2, 12, 73, 2, 3, 1, 2, 2);
  event_is(f, 4, 11, 32, 5, 6, 2, 3, 6);
  g::token_view prefix[]{token("@"), token("1", true), token(","), token("2", true)};
  f = {prefix, 4};
  cursor = 0;
  budget = {};
  CHECK(parse_sequence(r, f, cursor, value, budget) == g::status::matched && value == 2);
  event_is(f, 4, 12, 73, 2, 3, 21, 2, 2);
  g::token_view prefix_group[]{token("@"), token("("),       token("1", true),
                               token(","), token("2", true), token(")")};
  f = {prefix_group, 6};
  cursor = 0;
  budget = {};
  CHECK(parse_sequence(r, f, cursor, value, budget) == g::status::matched && value == 22);
  puts(
      "expression: sequence is left associative below conditional; middle/group reentry, actual ranges and both old overloads stay disabled");
}
void sequence_preflight_failures_and_one_budget() noexcept {
  g::token_view plain[]{token("2", true)};
  for (unsigned variant = 0; variant < 10; ++variant) {
    rules r;
    fixture f{plain, 1};
    auto calls = callbacks(f);
    calls.binary_action_count = 3;
    calls.reduce3 = reduce_conditional;
    calls.conditional_action_count = 1;
    switch (variant) {
    case 0:
      r.sequence.separator = nullptr;
      break;
    case 1:
      r.comma.id = 74;
      break;
    case 2:
      r.sequence_meaning.native_action = 3;
      break;
    case 3:
      calls.reduce = nullptr;
      break;
    case 4:
      calls.binary_action_count = 2;
      break;
    case 5:
      r.comma.candidates = 1;
      break;
    case 6:
      r.comma_atom.capture = 0;
      break;
    case 7:
      r.comma_atom.lookahead = true;
      break;
    case 8:
      r.comma_atom.kind = g::atom_kind::remainder;
      break;
    default:
      r.comma.count = 0;
      break;
    }
    size_t cursor{};
    uint64_t value = 777;
    g::binary_budget budget{};
    CHECK(g::parse_expression(r.binary, r.binary_meaning, r.syntax, r.meaning, r.conditional,
                              r.conditional_meaning, r.sequence, r.sequence_meaning, {&f, 1, at},
                              cursor, 1, value, calls, budget) == g::status::invalid);
    CHECK(!cursor && value == 777 && !budget.steps && !budget.depth && !f.event_count &&
          !f.guards && !f.observes && !f.lexical_guards && !f.diagnostics);
  }
  rules r;
  g::atom atoms[65]{};
  for (unsigned i = 0; i < 65; ++i)
    atoms[i] = literal(i < 21 ? "?" : i < 42 ? ":" : ",");
  r.question.atoms = atoms;
  r.question.count = 21;
  r.colon.atoms = atoms + 21;
  r.colon.count = 21;
  r.comma.atoms = atoms + 42;
  r.comma.count = 22;
  fixture f{plain, 1};
  size_t cursor{};
  uint64_t value = 777;
  g::binary_budget budget{};
  CHECK(parse_sequence(r, f, cursor, value, budget) == g::status::matched && value == 2 &&
        f.event_count == 1);
  r.comma.count = 23;
  f = {plain, 1};
  cursor = 0;
  value = 777;
  budget = {};
  CHECK(parse_sequence(r, f, cursor, value, budget) == g::status::invalid && !cursor &&
        value == 777 && !budget.steps && !f.event_count && !f.guards);
  g::token_view input[]{token("1", true), token(","), token("2", true)};
  const g::status failures[]{g::status::blocked, g::status::native_error, g::status::no_match};
  for (auto failure : failures) {
    rules actual;
    f = {input, 3};
    f.sequence_result = failure;
    cursor = 0;
    value = 777;
    budget = {};
    CHECK(parse_sequence(actual, f, cursor, value, budget) ==
          (failure == g::status::no_match ? g::status::invalid : failure));
    CHECK(!cursor && value == 777 && f.event_count == 3 && budget.steps && !budget.depth);
  }
  rules actual;
  f = {input, 2};
  cursor = 0;
  value = 777;
  budget = {};
  CHECK(parse_sequence(actual, f, cursor, value, budget) == g::status::need_input && !cursor &&
        value == 777);
  CHECK(f.event_count == 1 && f.diagnostic.problem == g::expression_problem::sequence_arm &&
        f.diagnostic.head_id == 73 && f.diagnostic.head.begin == 1 && f.diagnostic.head.end == 2 &&
        f.diagnostic.cursor == 2 && budget.steps && !budget.depth);
  g::token_view grouped[]{token("("), token("1", true), token(","),      token("2", true),
                          token(")"), token("*"),       token("3", true)};
  f = {grouped, 7};
  cursor = 0;
  budget = {};
  CHECK(parse_sequence(actual, f, cursor, value, budget) == g::status::matched && value == 6);
  const auto complete = budget.steps;
  CHECK(complete > 1);
  fixture limited{grouped, 7};
  cursor = 0;
  value = 777;
  budget = {complete - 1, 256};
  CHECK(parse_sequence(actual, limited, cursor, value, budget) == g::status::exhausted && !cursor &&
        value == 777 && budget.steps == complete - 1 && !budget.depth && limited.event_count);
  const auto charged = budget.steps;
  budget.maximum_steps = 65536;
  fixture retry{grouped, 7};
  CHECK(parse_sequence(actual, retry, cursor, value, budget) == g::status::matched && cursor == 7 &&
        value == 6 && budget.steps > charged && !budget.depth);
  puts(
      "expression: unused sequence geometry validates before work, three tails share64 atoms, callback/output staging and one charged budget");
}
void assignment_opt_in_right_association_and_precedence() noexcept {
  rules r;g::token_view input[]{token("1",true),token("="),token("2",true),token("="),token("3",true)};
  fixture f{input,5};size_t cursor{};uint64_t value=777;g::binary_budget budget{};
  CHECK(parse_assignment(r,f,cursor,value,budget)==g::status::matched&&cursor==5&&value==33&&f.event_count==5&&!budget.depth);
  event_is(f,3,13,74,3,4,2,3,23);event_is(f,4,13,74,1,2,1,23,33);
  // Old clients still parse only the original prefix: a caller requiring the
  // complete range continues to reject this unregistered assignment spelling.
  fixture old{input,5};cursor=0;value=777;budget={};
  CHECK(parse_sequence(r,old,cursor,value,budget)==g::status::matched&&cursor==1&&cursor!=old.count&&value==1&&old.event_count==1);
  g::token_view sequence[]{token("1",true),token("="),token("2",true),token(","),token("3",true)};
  f={sequence,5};cursor=0;budget={};CHECK(parse_assignment(r,f,cursor,value,budget)==g::status::matched&&cursor==5&&value==3&&f.event_count==5);
  event_is(f,2,13,74,1,2,1,2,12);event_is(f,4,12,73,3,4,12,3,3);
  g::token_view conditional[]{token("1",true),token("="),token("0",true),token("?"),token("2",true),token(":"),token("3",true)};
  f={conditional,7};cursor=0;budget={};CHECK(parse_assignment(r,f,cursor,value,budget)==g::status::matched&&cursor==7&&value==13&&f.event_count==6);
  event_is(f,4,20,71,3,4,0,2,3);event_is(f,5,13,74,1,2,1,3,13);
  g::token_view grouped[]{token("("),token("1",true),token("="),token("2",true),token(")"),token("*"),token("3",true)};
  f={grouped,7};cursor=0;budget={};CHECK(parse_assignment(r,f,cursor,value,budget)==g::status::matched&&cursor==7&&value==36&&f.event_count==5);
  event_is(f,2,13,74,2,3,1,2,12);event_is(f,4,11,32,5,6,12,3,36);
  g::token_view middle[]{token("1",true),token("?"),token("2",true),token("="),token("3",true),token(":"),token("4",true)};
  f={middle,7};cursor=0;budget={};CHECK(parse_assignment(r,f,cursor,value,budget)==g::status::matched&&cursor==7&&value==23);
  g::token_view last[]{token("0",true),token("?"),token("2",true),token(":"),token("3",true),token("="),token("4",true)};
  f={last,7};cursor=0;budget={};CHECK(parse_assignment(r,f,cursor,value,budget)==g::status::matched&&cursor==7&&value==34&&f.event_count==6);
  event_is(f,3,20,71,1,2,0,2,3);event_is(f,5,13,74,5,6,3,4,34);
  puts("expression: opt-in authored assignment is right associative below conditional above comma, group/middle reentry and old clients unchanged");
}
void assignment_preflight_diagnostics_and_shared_budget() noexcept {
  g::token_view plain[]{token("2",true)};
  for(unsigned variant=0;variant<8;++variant){rules r;fixture f{plain,1};g::production duplicates[2]{r.assignment,r.assignment};
    switch(variant){case 0:r.assignments.count=0;break;case 1:r.assignment.count=0;break;case 2:r.assignment.candidates=1;break;case 3:r.assignment_atom.capture=0;break;case 4:r.assignment_atom.lookahead=true;break;case 5:r.assignment_binding.operator_id=75;break;case 6:r.assignment_binding.native_action=4;break;default:r.assignments.operators=duplicates;r.assignments.count=2;break;}
    size_t cursor{};uint64_t value=777;g::binary_budget budget{};CHECK(parse_assignment(r,f,cursor,value,budget)==g::status::invalid&&!cursor&&value==777&&!budget.steps&&!budget.depth&&!f.event_count&&!f.guards&&!f.observes&&!f.lexical_guards&&!f.diagnostics);
  }
  rules r;g::token_view missing[]{token("1",true),token("=")};fixture f{missing,2};size_t cursor{};uint64_t value=777;g::binary_budget budget{};
  CHECK(parse_assignment(r,f,cursor,value,budget)==g::status::need_input&&!cursor&&value==777&&f.event_count==1&&f.diagnostics&&f.diagnostic.problem==g::expression_problem::assignment_arm&&f.diagnostic.head_id==74&&f.diagnostic.head.begin==1&&f.diagnostic.head.end==2&&f.diagnostic.cursor==2&&!budget.depth);
  g::token_view input[]{token("1",true),token("="),token("2",true)};const g::status failures[]{g::status::blocked,g::status::native_error,g::status::no_match};
  for(auto failure:failures){f={input,3};f.assignment_result=failure;cursor=0;value=777;budget={};CHECK(parse_assignment(r,f,cursor,value,budget)==(failure==g::status::no_match?g::status::invalid:failure)&&!cursor&&value==777&&f.event_count==3&&budget.steps&&!budget.depth);}
  f={input,3};cursor=0;budget={};CHECK(parse_assignment(r,f,cursor,value,budget)==g::status::matched&&value==12);const auto complete=budget.steps;CHECK(complete>1);
  fixture limited{input,3};cursor=0;value=777;budget={complete-1,256};CHECK(parse_assignment(r,limited,cursor,value,budget)==g::status::exhausted&&!cursor&&value==777&&budget.steps==complete-1&&!budget.depth);
  const auto charged=budget.steps;budget.maximum_steps=65536;fixture retry{input,3};CHECK(parse_assignment(r,retry,cursor,value,budget)==g::status::matched&&cursor==3&&value==12&&budget.steps>charged&&!budget.depth);
  puts("expression: assignment descriptor validates before leaves, missing RHS owns its range, reducer failures stage output and recursion shares one budget");
}
void postfix_opt_in_atom_group_before_prefix_and_fallback() noexcept {
  rules r;g::token_view input[]{token("@"),token("2",true),token("$")};fixture f{input,3};size_t cursor{};uint64_t value=777;g::binary_budget budget{};
  CHECK(parse_postfix(r,f,cursor,value,budget)==g::status::matched&&cursor==3&&value==26&&f.event_count==4);
  event_is(f,2,4,75,2,3,0,2,6);event_is(f,3,1,11,0,1,20,6,26);
  fixture old{input,3};cursor=0;budget={};CHECK(parse_assignment(r,old,cursor,value,budget)==g::status::matched&&cursor==2&&value==22&&old.event_count==3);
  g::token_view grouped[]{token("("),token("2",true),token("+"),token("3",true),token(")"),token("$")};f={grouped,6};cursor=0;budget={};CHECK(parse_postfix(r,f,cursor,value,budget)==g::status::matched&&cursor==6&&value==15&&f.event_count==4);event_is(f,3,4,75,5,6,0,5,15);
  g::token_view many[9]{token("2",true)};for(unsigned i=1;i<9;++i)many[i]=token("$");f={many,9};cursor=0;budget={65536,1};CHECK(parse_postfix(r,f,cursor,value,budget)==g::status::matched&&cursor==9&&value==13122&&f.event_count==9&&!budget.depth);event_is(f,8,4,75,8,9,0,4374,13122);
  // A partial optional postfix must leave '+' available to the lower binary
  // phase. Only a complete '++' production claims the two physical tokens.
  g::atom pair[]{literal("+"),literal("+")};r.postfix_operation.atoms=pair;r.postfix_operation.count=2;
  g::token_view addition[]{token("2",true),token("+"),token("3",true)};f={addition,3};cursor=0;budget={};CHECK(parse_postfix(r,f,cursor,value,budget)==g::status::matched&&cursor==3&&value==5&&f.reductions==1&&f.event_count==3);
  g::token_view complete[]{token("2",true),token("+"),token("+")};f={complete,3};cursor=0;budget={};CHECK(parse_postfix(r,f,cursor,value,budget)==g::status::matched&&cursor==3&&value==6&&f.event_count==2);event_is(f,1,4,75,1,3,0,2,6);
  f={addition,2};cursor=0;value=777;budget={};CHECK(parse_postfix(r,f,cursor,value,budget)==g::status::need_input&&!cursor&&value==777&&f.event_count==1&&f.diagnostic.problem==g::expression_problem::operand&&f.diagnostic.cursor==2&&!budget.depth);
  puts("expression: opt-in iterative atom/group postfix precedes prefix/cast, old overload disabled and incomplete postfix yields to binary tails");
}
void postfix_preflight_staging_and_joint_tail_budget() noexcept {
  g::token_view plain[]{token("2",true)};
  for(unsigned variant=0;variant<8;++variant){rules r;fixture f{plain,1};auto calls=callbacks(f);calls.leaf_action_count=5;calls.binary_action_count=4;calls.reduce3=reduce_conditional;calls.conditional_action_count=1;
    switch(variant){case 0:r.postfix.operation=nullptr;break;case 1:r.postfix_meaning.operation_id=76;break;case 2:r.postfix_meaning.native_action=5;break;case 3:r.postfix_operation.candidates=1;break;case 4:r.postfix_atom.capture=0;break;case 5:r.postfix_atom.lookahead=true;break;case 6:r.postfix_operation.count=0;break;default:calls.leaf=nullptr;break;}
    size_t cursor{};uint64_t value=777;g::binary_budget budget{};CHECK(g::parse_expression(r.binary,r.binary_meaning,r.syntax,r.meaning,r.conditional,r.conditional_meaning,r.sequence,r.sequence_meaning,r.assignments,r.assignment_meaning,r.postfix,r.postfix_meaning,{&f,1,at},cursor,1,value,calls,budget)==g::status::invalid&&!cursor&&value==777&&!budget.steps&&!budget.depth&&!f.event_count&&!f.guards&&!f.observes&&!f.lexical_guards&&!f.diagnostics);
  }
  rules r;g::atom atoms[61]{};for(auto& a:atoms)a=literal("$");r.postfix_operation.atoms=atoms;r.postfix_operation.count=60;fixture f{plain,1};size_t cursor{};uint64_t value=777;g::binary_budget budget{};CHECK(parse_postfix(r,f,cursor,value,budget)==g::status::matched&&value==2&&f.event_count==1);r.postfix_operation.count=61;f={plain,1};cursor=0;value=777;budget={};CHECK(parse_postfix(r,f,cursor,value,budget)==g::status::invalid&&!cursor&&value==777&&!budget.steps&&!f.event_count&&!f.guards);
  rules actual;g::token_view input[]{token("2",true),token("$")};const g::status failures[]{g::status::blocked,g::status::native_error,g::status::no_match};
  for(auto failure:failures){f={input,2};f.postfix_result=failure;cursor=0;value=777;budget={};CHECK(parse_postfix(actual,f,cursor,value,budget)==(failure==g::status::no_match?g::status::invalid:failure)&&!cursor&&value==777&&f.event_count==2&&budget.steps&&!budget.depth);}
  f={input,2};cursor=0;budget={};CHECK(parse_postfix(actual,f,cursor,value,budget)==g::status::matched&&value==6);const auto complete=budget.steps;CHECK(complete>1);fixture limited{input,2};cursor=0;value=777;budget={complete-1,256};CHECK(parse_postfix(actual,limited,cursor,value,budget)==g::status::exhausted&&!cursor&&value==777&&budget.steps==complete-1&&!budget.depth);const auto charged=budget.steps;budget.maximum_steps=65536;fixture retry{input,2};CHECK(parse_postfix(actual,retry,cursor,value,budget)==g::status::matched&&cursor==2&&value==6&&budget.steps>charged&&!budget.depth);
  puts("expression: postfix geometry/action preflight before leaves, combined tail64/65, staged callback errors and one charged work budget");
}
} // namespace
int main() {
  forms_and_data_owned_routes();
  observations_and_staged_failures();
  incomplete_prefix_is_not_absence();
  whole_preflight_and_budgets();
  combined_operand_limit_is_optional_and_counts_forms();
  combined_depth_unwinds_without_resetting_work_or_effects();
  conditional_top_group_right_association_and_disabled_compatibility();
  conditional_geometry_preflight_and_transactional_failures();
  conditional_diagnostics_and_one_shared_budget();
  sequence_precedence_ranges_and_disabled_overloads();
  sequence_preflight_failures_and_one_budget();
  assignment_opt_in_right_association_and_precedence();
  assignment_preflight_diagnostics_and_shared_budget();
  postfix_opt_in_atom_group_before_prefix_and_fallback();
  postfix_preflight_staging_and_joint_tail_budget();
}
