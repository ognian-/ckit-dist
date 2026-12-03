#include <ckit/grammar.hpp>
#include <stdio.h>
#include <stdlib.h>

namespace {
namespace g=ckit::grammar;
const char* stage="setup";
#define CHECK(x) do{if(!(x)){fprintf(stderr,"postfix composition:%d %s stage=%s\n",__LINE__,#x,stage);abort();}}while(false)
constexpr uint64_t sentinel=777;
g::atom literal(const char* text){g::atom a{};a.kind=g::atom_kind::literal;a.literal=ckit::literal(text);return a;}
g::token_view token(const char* text,bool number=false){return {number?ckit::token_kind::integer:ckit::token_kind::punctuation,ckit::literal(text)};}
struct event{uint16_t action{};uint32_t id{};g::token_range range{};uint64_t before{},child{},value{};};
struct fixture{
  g::token_view const* tokens{};size_t count{},events{},before{},items{},after{};mutable size_t reads{};
  uint32_t numbers[32]{};event log[128]{};uint16_t fail_action{g::no_native};
};
g::token_view at(void const* context,size_t i)noexcept{auto const& f=*static_cast<fixture const*>(context);CHECK(i<f.count);++f.reads;return f.tokens[i];}
g::status leaf(void* context,uint16_t action,uint32_t id,g::token_range range,uint64_t before,uint64_t child,uint64_t& out)noexcept{
  auto& f=*static_cast<fixture*>(context);CHECK(range.present&&range.begin<range.end&&range.end<=f.count&&f.events<128);
  switch(action){
    case 0:CHECK(id==22&&range.end==range.begin+1&&f.tokens[range.begin].kind==ckit::token_kind::integer&&f.tokens[range.begin].text.size==1&&range.begin<32);out=uint64_t(f.tokens[range.begin].text.data[0]-'0');++f.numbers[range.begin];break;
    case 1:CHECK(id==101&&!child);out=before;++f.before;break;
    case 2:CHECK(!id);out=before*10+child;++f.items;break;
    case 3:CHECK(id==103&&!child);out=before;++f.after;break;
    case 4:CHECK(id==75);out=child*3;break;
    case 5:out=20;break;
    case 6:out=before+child;break;
    default:CHECK(false);
  }
  f.log[f.events++]={action,id,range,before,child,out};
  return action==f.fail_action?g::status::native_error:g::status::matched;
}
g::status reduce(void*,uint16_t action,uint32_t id,g::token_range,uint64_t lhs,uint64_t rhs,uint64_t& out)noexcept{CHECK((!action&&id==31)||(action==1&&id==73)||(action==2&&id==74));out=action?rhs:lhs+rhs;return g::status::matched;}
g::status conditional(void*,uint16_t action,uint32_t id,g::token_range,g::token_range,uint64_t test,uint64_t yes,uint64_t no,uint64_t& out)noexcept{CHECK(!action&&id==71);out=test?yes:no;return g::status::matched;}
g::expression_callbacks callbacks(fixture& f){g::expression_callbacks c{};c.leaf=leaf;c.reduce=reduce;c.reduce3=conditional;c.user=&f;c.leaf_action_count=7;c.binary_action_count=3;c.conditional_action_count=1;return c;}
struct rules{
  g::atom prefix_atom{literal("@")},group_atom{literal("(")},number_atom{},group_end_atom{literal(")")},plus_atom{literal("+")},postfix_atom{literal("$")};
  g::production prefix{11,1,&prefix_atom,1},primary[2]{{21,2,&group_atom,1},{22,4,&number_atom,1}},group_end{41,0,&group_end_atom,1};
  g::syntax_description group_close{&group_end,1,false};g::operand_syntax_description operands{{&prefix,1,false},{primary,2,false}};
  g::predicate tests[3]{{0,0,1,1},{0,0,2,2},{0,0,4,4}};g::clause routes[3]{};
  g::operand_binding bindings[3]{{g::operand_phase::prefix,11,g::operand_form::prefix,5,6},{g::operand_phase::primary,21,g::operand_form::group,g::no_native,g::no_native,&group_close},{g::operand_phase::primary,22,g::operand_form::atom,g::no_native,0}};
  g::operand_semantic_description operand_meaning{routes,3,bindings,3};
  g::binary_operator plus{31,&plus_atom,1,1,g::associativity::left};g::binary_semantic_binding add{31,0};g::binary_syntax_description binary{&plus,1};g::binary_semantic_description binary_meaning{&add,1};
  g::atom question_atom{literal("?")},colon_atom{literal(":")},comma_atom{literal(",")},equal_atom{literal("=")};
  g::production question{71,0,&question_atom,1},colon{72,0,&colon_atom,1},comma{73,0,&comma_atom,1},equal{74,0,&equal_atom,1};
  g::conditional_syntax_description condition{&question,&colon};g::conditional_semantic_binding condition_meaning{71,72,0};g::sequence_syntax_description sequence{&comma};g::sequence_semantic_binding sequence_meaning{73,1};g::assignment_syntax_description assignment{&equal,1};g::binary_semantic_binding assigned{74,2};g::binary_semantic_description assignment_meaning{&assigned,1};
  g::production postfix_operation{75,0,&postfix_atom,1};
  g::atom open_atom{literal("[")},close_atom{literal("]")};g::production open{101,0,&open_atom,1},close{103,0,&close_atom,1};g::syntax_description opening{&open,1,false},closing{&close,1,false};
  g::composition_item item{g::composition_entry::binary,nullptr};uint16_t item_action{2};g::composition_syntax_description composed{&opening,&item,1,nullptr,&closing};g::composition_semantic_description composed_meaning{1,&item_action,1,3};
  g::postfix_syntax_description postfix{&postfix_operation,&composed};g::postfix_semantic_binding postfix_meaning{75,4,&composed_meaning};
  rules(){number_atom.kind=g::atom_kind::token_kind;number_atom.token=ckit::token_kind::integer;for(unsigned i=0;i<3;++i){routes[i].predicates=tests+i;routes[i].count=1;routes[i].native_action=uint16_t(i);}}
  g::expression_program program()const{return {&binary,&binary_meaning,&operands,&operand_meaning,&condition,&condition_meaning,&sequence,&sequence_meaning,&assignment,&assignment_meaning,&postfix,&postfix_meaning};}
};
g::status parse(rules const& r,fixture& f,size_t& cursor,uint64_t& value,g::binary_budget& budget,size_t groups=256,size_t operands=0){return g::parse_expression(r.program(),{&f,f.count,at},cursor,f.count,value,callbacks(f),budget,groups,operands);}
void event_is(fixture const& f,size_t i,uint16_t action,uint32_t id,size_t begin,size_t end,uint64_t before,uint64_t child,uint64_t value){CHECK(i<f.events);const auto& e=f.log[i];CHECK(e.action==action&&e.id==id&&e.range.present&&e.range.begin==begin&&e.range.end==end&&e.before==before&&e.child==child&&e.value==value);}
void lhs_is_evaluated_once_and_nested_children_keep_the_saved_value(){
  stage="saved_lhs_and_nested_children";rules r;
  const g::token_view nested[]{token("2",true),token("["),token("3",true),token("["),token("4",true),token("]"),token("]")};fixture f{nested,7};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==7&&value==54&&f.events==9&&f.before==2&&f.items==2&&f.after==2&&!budget.depth&&f.numbers[0]==1&&f.numbers[2]==1&&f.numbers[4]==1);
  event_is(f,1,1,101,1,2,2,0,2);event_is(f,3,1,101,3,4,3,0,3);event_is(f,5,2,0,4,5,3,4,34);event_is(f,6,3,103,5,6,34,0,34);event_is(f,7,2,0,2,6,2,34,54);event_is(f,8,3,103,6,7,54,0,54);
  const g::token_view chain[]{token("2",true),token("["),token("3",true),token("]"),token("["),token("4",true),token("]")};f={chain,7};cursor=0;budget={};CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==7&&value==234&&f.numbers[0]==1&&f.numbers[2]==1&&f.numbers[5]==1&&f.before==2&&f.items==2&&f.after==2);event_is(f,5,1,101,4,5,23,0,23);
  const g::token_view mixed[]{token("@"),token("2",true),token("$"),token("["),token("3",true),token("]"),token("+"),token("1",true)};f={mixed,8};cursor=0;budget={};CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==8&&value==84&&f.numbers[1]==1&&f.numbers[4]==1&&f.numbers[7]==1&&f.before==1&&f.items==1&&f.after==1);
  const g::token_view grouped[]{token("("),token("2",true),token("+"),token("1",true),token(")"),token("["),token("4",true),token("]")};f={grouped,8};cursor=0;budget={};CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==8&&value==34&&f.numbers[1]==1&&f.numbers[3]==1&&f.numbers[6]==1);
  puts("generic postfix: toy L[child]=10L+child yields nested54/chained234, exact before/item/after ranges preserve each saved LHS, and legacy$/prefix/group/binary precedence remains84/34 with each numeric source evaluated once");
}
void old_defaults_and_preflight_retain_their_existing_contract(){
  stage="old_defaults_and_preflight";rules r;const g::token_view input[]{token("2",true),token("$"),token("["),token("3",true),token("]")};r.postfix.composed=nullptr;r.postfix_meaning.composed=nullptr;fixture f{input,5};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==2&&value==6&&!f.before&&!f.items&&!f.after&&f.numbers[0]==1);
  auto program=r.program();program.postfix_syntax=nullptr;program.postfix_meaning=nullptr;f={input,5};cursor=0;budget={};CHECK(g::parse_expression(program,{&f,5,at},cursor,5,value,callbacks(f),budget)==g::status::matched&&cursor==1&&value==2&&f.events==1);
  for(unsigned variant=0;variant<2;++variant){rules invalid;if(!variant)invalid.postfix_meaning.composed=nullptr;else invalid.composed.closing=nullptr;f={input,5};cursor=0;value=sentinel;budget={};CHECK(parse(invalid,f,cursor,value,budget)==g::status::invalid&&!cursor&&value==sentinel&&!budget.steps&&!budget.depth&&!f.reads&&!f.events);}
  puts("generic postfix: old aggregate defaults retain only the ordinary tail, no-postfix programs retain atom-only behavior, and unpaired/malformed composed descriptions reject before token reads or native callbacks");
}
void child_failures_and_shared_depth_work_limits_stage_external_results(){
  stage="child_failure_and_shared_budget";rules r;const g::token_view incomplete[]{token("2",true),token("["),token("3",true)};fixture f{incomplete,3};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};CHECK(parse(r,f,cursor,value,budget)==g::status::need_input&&!cursor&&value==sentinel&&f.before==1&&f.items==1&&!f.after&&f.numbers[0]==1&&f.numbers[2]==1&&!budget.depth);
  const g::token_view complete[]{token("2",true),token("["),token("3",true),token("]")};f={complete,4};f.fail_action=2;cursor=0;value=sentinel;budget={};CHECK(parse(r,f,cursor,value,budget)==g::status::native_error&&!cursor&&value==sentinel&&f.before==1&&f.items==1&&!f.after&&!budget.depth);
  f={complete,4};cursor=0;budget={};CHECK(parse(r,f,cursor,value,budget,1)==g::status::matched&&cursor==4&&value==23&&!budget.depth);
  const g::token_view nested[]{token("2",true),token("["),token("3",true),token("["),token("4",true),token("]"),token("]")};
  f={nested,7};cursor=0;value=sentinel;budget={};CHECK(parse(r,f,cursor,value,budget,1)==g::status::exhausted&&!cursor&&value==sentinel&&f.before==1&&!f.items&&!f.after&&!budget.depth);
  f={nested,7};cursor=0;value=sentinel;budget={};CHECK(parse(r,f,cursor,value,budget,256,1)==g::status::exhausted&&!cursor&&value==sentinel&&f.before==1&&!f.items&&!f.after&&!budget.depth);
  f={nested,7};cursor=0;budget={};CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&value==54);const auto steps=budget.steps;CHECK(steps>1);f={nested,7};cursor=0;value=sentinel;budget={steps-1,256};CHECK(parse(r,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&budget.steps==steps-1&&!budget.depth);const auto charged=budget.steps;f={nested,7};budget.maximum_steps=65536;CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==7&&value==54&&budget.steps>charged&&!budget.depth);
  puts("generic postfix: incomplete children and native failures retain partial callbacks while staging cursor/value; nested children share group/operand frames and cumulative work without reparsing the LHS or resetting budget on retry");
}
}
int main(){lhs_is_evaluated_once_and_nested_children_keep_the_saved_value();old_defaults_and_preflight_retain_their_existing_contract();child_failures_and_shared_depth_work_limits_stage_external_results();puts("Generic composed postfix expressions: PASS");}
