#include <ckit/grammar.hpp>
#include <stdio.h>
#include <stdlib.h>

namespace {
namespace g=ckit::grammar;
const char* active="setup";
#define CHECK(x) do{if(!(x)){fprintf(stderr,"expression_arguments:%d [%s] %s\n",__LINE__,active,#x);abort();}}while(false)
constexpr uint64_t sentinel=99999;
g::atom literal(const char* text){g::atom a{};a.kind=g::atom_kind::literal;a.literal=ckit::literal(text);return a;}
g::atom category(ckit::token_kind kind){g::atom a{};a.kind=g::atom_kind::token_kind;a.token=kind;return a;}
g::token_view token(const char* text,bool integer=false){return {integer?ckit::token_kind::integer:ckit::token_kind::punctuation,ckit::literal(text)};}
g::token_view quoted(){return {ckit::token_kind::quoted,{"\"m\"",3}};}
struct event {uint16_t action;uint32_t id;g::token_range range;uint64_t before,child,value;};
struct fixture {
  g::token_view const* tokens{};size_t count{},events_count{},guards{},lexical{},diagnostics{};
  mutable size_t reads{};
  event events[1024]{};
  uint16_t fail_action{g::no_native};g::status failure{g::status::matched};
  g::expression_diagnostic diagnostic{};
};
g::token_view at(void const* context,size_t i) noexcept{
  const auto& f=*static_cast<fixture const*>(context);CHECK(i<f.count);++f.reads;return f.tokens[i];
}
void log(fixture& f,uint16_t action,uint32_t id,g::token_range range,uint64_t before,uint64_t child,uint64_t value){
  CHECK(f.events_count<1024);f.events[f.events_count++]={action,id,range,before,child,value};
}
g::status leaf(void* context,uint16_t action,uint32_t id,g::token_range range,uint64_t before,uint64_t child,uint64_t& out) noexcept{
  auto& f=*static_cast<fixture*>(context);CHECK(range.present&&range.begin<=range.end&&range.end<=f.count);
  if(action!=9)CHECK(range.begin<range.end);
  switch(action){
    case 0:out=20;break;case 1:out=before+child;break;
    case 2:{const auto t=f.tokens[range.begin];CHECK(range.end==range.begin+1&&t.kind==ckit::token_kind::integer&&t.text.size==1);
      out=uint64_t(t.text.data[0]-'0');break;}
    case 4:out=child*3;break;
    case 5:CHECK(id==101&&!before&&!child);out=100;break;
    case 6:CHECK(!id);out=before+child;break;
    case 7:CHECK(id==104&&!child&&range.end==range.begin+1&&f.tokens[range.begin].kind==ckit::token_kind::quoted);out=before+30;break;
    case 8:CHECK(id==103&&!child);out=before*10;break;
    case 9:CHECK(!child);if(!id){CHECK(range.begin==range.end);out=before*10+7;}else{CHECK(id==201&&range.end==range.begin+1);out=before*10+1;}break;
    case 10:CHECK(!id||id==201);out=before*10+child;break;
    default:CHECK(false);
  }
  if(action==f.fail_action)out=sentinel^1;
  log(f,action,id,range,before,child,out);return action==f.fail_action?f.failure:g::status::matched;
}
g::status reduce(void* context,uint16_t action,uint32_t id,g::token_range range,uint64_t lhs,uint64_t rhs,uint64_t& out) noexcept{
  auto& f=*static_cast<fixture*>(context);CHECK(action<4);
  out=action==0?lhs+rhs:action==1?lhs*rhs:action==2?rhs:lhs*10+rhs;
  log(f,uint16_t(10+action),id,range,lhs,rhs,out);return g::status::matched;
}
g::status conditional(void* context,uint16_t action,uint32_t id,g::token_range opener,g::token_range separator,
    uint64_t test,uint64_t yes,uint64_t no,uint64_t& out) noexcept{
  auto& f=*static_cast<fixture*>(context);CHECK(!action&&id==71&&separator.present);
  out=test?yes:no;log(f,20,id,opener,test,yes,out);return g::status::matched;
}
bool guard(void* context,g::operand_phase,g::token_stream const&,size_t,size_t) noexcept{
  ++static_cast<fixture*>(context)->guards;return true;
}
bool lexical(void* context,g::token_stream const&,size_t,size_t) noexcept{
  ++static_cast<fixture*>(context)->lexical;return true;
}
void diagnose(void* context,g::expression_diagnostic const& value) noexcept{
  auto& f=*static_cast<fixture*>(context);++f.diagnostics;f.diagnostic=value;
}
g::expression_callbacks callbacks(fixture& f){
  g::expression_callbacks c{};c.leaf=leaf;c.reduce=reduce;c.reduce3=conditional;c.operand_guard=guard;c.lexical_guard=lexical;
  c.diagnose=diagnose;c.user=&f;c.leaf_action_count=9;c.binary_action_count=4;c.conditional_action_count=1;return c;
}
struct rules {
  g::atom prefix_atom{literal("@")},open_atom{literal("(")},number_atom{category(ckit::token_kind::integer)},close_atom{literal(")")};
  g::production prefix{11,1,&prefix_atom,1},primaries[2]{{21,2,&open_atom,1},{22,4,&number_atom,1}},close{41,0,&close_atom,1};
  g::syntax_description close_group{&close,1,false};
  g::operand_syntax_description operands{{&prefix,1,false},{primaries,2,false}};
  g::predicate predicates[3]{{0,0,1,1},{0,0,2,2},{0,0,4,4}};
  g::clause routes[3]{};
  g::operand_binding bindings[3]{
    {g::operand_phase::prefix,11,g::operand_form::prefix,0,1,nullptr},
    {g::operand_phase::primary,21,g::operand_form::group,g::no_native,g::no_native,&close_group},
    {g::operand_phase::primary,22,g::operand_form::atom,g::no_native,2,nullptr}};
  g::operand_semantic_description operand_meaning{routes,3,bindings,3};
  g::atom plus{literal("+")},star{literal("*")},question_atom{literal("?")},colon_atom{literal(":")},comma_atom{literal(",")},equal_atom{literal("=")},postfix_atom{literal("$")};
  g::binary_operator operators[2]{{31,&plus,1,1,g::associativity::left},{32,&star,1,2,g::associativity::left}};
  g::binary_semantic_binding reductions[2]{{31,0},{32,1}};
  g::binary_syntax_description binary{operators,2};g::binary_semantic_description binary_meaning{reductions,2};
  g::production question{71,0,&question_atom,1},colon{72,0,&colon_atom,1},comma{73,0,&comma_atom,1},equal{74,0,&equal_atom,1},post{75,0,&postfix_atom,1};
  g::conditional_syntax_description condition{&question,&colon};g::conditional_semantic_binding condition_meaning{71,72,0};
  g::sequence_syntax_description sequence{&comma};g::sequence_semantic_binding sequence_meaning{73,2};
  g::assignment_syntax_description assignment{&equal,1};g::binary_semantic_binding assigned{74,3};
  g::binary_semantic_description assignment_meaning{&assigned,1};
  g::postfix_syntax_description postfix{&post};g::postfix_semantic_binding postfix_meaning{75,4};
  g::atom start_atom{literal("[")},separator_atom{literal(",")},finish_atom{literal("]")},message_atom{category(ckit::token_kind::quoted)};
  g::production start{101,0,&start_atom,1},separator{102,0,&separator_atom,1},finish{103,0,&finish_atom,1},message{104,0,&message_atom,1};
  g::syntax_description opening{&start,1,false},separating{&separator,1,false},closing{&finish,1,false},message_syntax{&message,1,false};
  g::composition_item items[2]{{g::composition_entry::assignment,nullptr},{g::composition_entry::syntax,&message_syntax}};
  uint16_t actions[2]{6,7};
  g::composition_syntax_description syntax{&opening,items,2,&separating,&closing};
  g::composition_semantic_description meaning{5,actions,2,8};
  rules(){for(unsigned i=0;i<3;++i){routes[i].predicates=predicates+i;routes[i].count=1;routes[i].native_action=uint16_t(i);}}
  g::expression_program program() const{
    return {&binary,&binary_meaning,&operands,&operand_meaning,&condition,&condition_meaning,&sequence,&sequence_meaning,
      &assignment,&assignment_meaning,&postfix,&postfix_meaning};
  }
};
struct arguments:rules {
  g::atom packet_atom{literal("[")},heading_atom{literal("H")};g::production packet_primaries[3]{},heading{201,0,&heading_atom,1};
  g::syntax_description heading_syntax{&heading,1,false};
  g::predicate packet_predicates[4]{};g::clause packet_routes[4]{};g::operand_binding packet_bindings[4]{};
  g::composition_repetition repetition{nullptr,g::composition_entry::assignment,0,1};g::composition_binding composed[1]{};
  arguments(){
    packet_primaries[0]=primaries[0];packet_primaries[1]=primaries[1];packet_primaries[2]={23,8,&packet_atom,1};operands.primaries={packet_primaries,3,false};
    for(unsigned i=0;i<4;++i){packet_predicates[i]={0,0,uint64_t(1)<<i,uint64_t(1)<<i};packet_routes[i].predicates=packet_predicates+i;packet_routes[i].count=1;packet_routes[i].native_action=uint16_t(i);if(i<3)packet_bindings[i]=bindings[i];}
    packet_bindings[3]={g::operand_phase::primary,23,g::operand_form::composition,g::no_native,g::no_native,nullptr,0};operand_meaning={packet_routes,4,packet_bindings,4};
    syntax.count=meaning.count=1;syntax.repeated=&repetition;meaning.repeat_before_action=9;meaning.repeat_after_action=10;composed[0]={&syntax,&meaning};
  }
  g::expression_callbacks calls(fixture& f) const{auto out=callbacks(f);out.leaf_action_count=11;out.compositions=composed;out.composition_count=1;return out;}
};
g::status parse(arguments const& r,fixture& f,size_t& cursor,uint64_t& value,g::binary_budget& budget,size_t groups=256){
  return g::parse_expression(r.program(),{&f,f.count,at},cursor,f.count,value,r.calls(f),budget,groups);
}
void event_is(fixture const& f,size_t i,uint16_t action,uint32_t id,size_t begin,size_t end,uint64_t before,uint64_t child,uint64_t value){
  CHECK(i<f.events_count);const auto& e=f.events[i];CHECK(e.action==action&&e.id==id&&e.range.present&&e.range.begin==begin&&e.range.end==end&&e.before==before&&e.child==child&&e.value==value);
}
void optional_members_real_assignment_and_nested_comma_rules(){
  active="optional headless bodies and exact ID0/ranges";arguments r;size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
  const g::token_view absent[]{token("["),token("4",true),token("]")};fixture f{absent,3};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==3&&value==1040&&f.events_count==4&&!budget.depth);
  const g::token_view pair[]{token("["),token("4",true),token(","),token("2",true),token("]")};f={pair,5};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==5&&value==104720&&f.events_count==7&&!budget.depth);
  event_is(f,3,9,0,3,3,104,0,1047);event_is(f,5,10,0,3,4,1047,2,10472);
  const g::token_view middle[]{token("["),token("1",true),token("?"),token("2",true),token(","),token("4",true),token(":"),token("3",true),token(","),token("5",true),token("]")};
  f={middle,11};cursor=0;value=sentinel;budget={};CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==11&&value==104750);
  event_is(f,8,9,0,9,9,104,0,1047);event_is(f,10,10,0,9,10,1047,5,10475);
  const g::token_view group[]{token("["),token("("),token("1",true),token(","),token("4",true),token(")"),token(","),token("2",true),token("]")};
  f={group,9};cursor=0;value=sentinel;budget={};CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==9&&value==104720);
  const g::token_view assignment[]{token("["),token("1",true),token(","),token("2",true),token("="),token("3",true),token("]")};
  f={assignment,7};cursor=0;value=sentinel;budget={};CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==7&&value==101930);
  const g::token_view headed[]{token("["),token("4",true),token(","),token("H"),token("2",true),token("]")};
  r.repetition.header=&r.heading_syntax;r.repetition.minimum=1;f={headed,6};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==6&&value==104120);event_is(f,3,9,201,3,4,104,0,1041);event_is(f,5,10,201,4,5,1041,2,10412);
  puts("expression_arguments: optional0/1 bodies, exact headless ID0/presentempty header and consuming body ranges; independent104720/104750/101930 values prove assignment/group/conditional-middle comma boundaries, headed control unchanged");
}
void preflight_native_failures_and_malformed_child_staging(){
  active="whole-local table preflight including unused headless repeats";const g::token_view ordinary[]{token("9",true)};
  for(unsigned bad=0;bad<10;++bad){arguments r;fixture f{ordinary,1};switch(bad){
    case 0:r.repetition.maximum=0;break;case 1:r.repetition.minimum=2;break;case 2:r.repetition.maximum=17;break;
    case 3:r.repetition.entry=g::composition_entry::syntax;break;case 4:r.repetition.entry=g::composition_entry(255);break;
    case 5:r.syntax.separator=nullptr;break;case 6:r.meaning.repeat_before_action=11;break;case 7:r.meaning.repeat_after_action=11;break;
    case 8:r.repetition.header=&r.heading_syntax;break;default:r.heading_syntax.whole=true;r.repetition.header=&r.heading_syntax;r.repetition.minimum=1;break;}
    size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
    if(bad==2){CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==1&&value==9&&f.events_count==1&&budget.steps&&!budget.depth);event_is(f,0,2,22,0,1,0,0,9);}
    else CHECK(parse(r,f,cursor,value,budget)==g::status::invalid&&!cursor&&value==sentinel&&!budget.steps&&!budget.depth&&!f.reads&&!f.events_count&&!f.guards&&!f.lexical);}
  const g::token_view pair[]{token("["),token("4",true),token(","),token("2",true),token("]")};
  const g::status failures[]{g::status::blocked,g::status::native_error,g::status::no_match};
  for(uint16_t action=9;action<=10;++action)for(auto status:failures){arguments r;fixture f{pair,5};f.fail_action=action;f.failure=status;size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
    CHECK(parse(r,f,cursor,value,budget)==(status==g::status::no_match?g::status::invalid:status)&&!cursor&&value==sentinel&&!budget.depth&&f.events_count&&f.events[f.events_count-1].action==action&&f.events[f.events_count-1].value==(sentinel^1));}
  const g::token_view missing[]{token("["),token("1",true),token(","),token("]")},open[]{token("["),token("1",true),token(",")};
  const g::token_view unclosed[]{token("["),token("1",true),token(","),token("2",true)},excess[]{token("["),token("1",true),token(","),token("2",true),token(","),token("3",true),token("]")};
  struct row{g::token_view const* tokens;size_t count;g::status status;};const row rows[]{{missing,4,g::status::no_match},{open,3,g::status::need_input},{unclosed,4,g::status::need_input},{excess,7,g::status::exhausted}};
  for(auto row:rows){arguments r;fixture f{row.tokens,row.count};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};CHECK(parse(r,f,cursor,value,budget)==row.status&&!cursor&&value==sentinel&&!budget.depth&&f.events_count>=3);}
  puts("expression_arguments:9 invalid unused headless/header/action preflights before reads, validmaximum17 preserves ordinary9/oneevent, six native partial-effect failures with poison, missing/EOF/excess member keeps external cursor/value staged");
}
void exact_work_depth_and_recursive_operand_reentry(){
  active="one shared budget for first and optional second assignment";arguments r;const g::token_view pair[]{token("["),token("4",true),token(","),token("2",true),token("]")};
  fixture f{pair,5};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};budget.maximum_steps=37;
  // Outer operand5 + tuple3 + first expression/item12 + close/separator/before3
  // + second expression/after12 + close/final2 =37, with no synthetic header match.
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&value==104720&&budget.steps==37&&!budget.depth&&f.events_count==7);
  f={pair,5};cursor=0;value=sentinel;budget={};budget.maximum_steps=36;CHECK(parse(r,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&budget.steps==36&&!budget.depth&&f.events_count==6);
  f={pair,5};cursor=0;value=sentinel;budget={};budget.maximum_steps=74;CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&budget.steps==37);cursor=0;CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&budget.steps==74);
  const auto reads=f.reads,events=f.events_count;cursor=0;value=sentinel;CHECK(parse(r,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&budget.steps==74&&f.reads==reads&&f.events_count==events);
  const g::token_view nested[]{token("["),token("1",true),token(","),token("["),token("2",true),token(","),token("3",true),token("]"),token("]"),token("+"),token("2",true)};
  f={nested,11};cursor=0;value=sentinel;budget={};CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==11&&value==1129002&&!budget.depth);
  f={nested,11};cursor=0;value=sentinel;budget={};budget.maximum_depth=4;CHECK(parse(r,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&!budget.depth&&f.events_count==5);
  f={nested,11};cursor=0;value=sentinel;budget={};CHECK(parse(r,f,cursor,value,budget,1)==g::status::exhausted&&!cursor&&value==sentinel&&!budget.depth&&f.events_count==4&&f.diagnostic.problem==g::expression_problem::group_depth);
  puts("expression_arguments: literal37/36/cumulative74 work shared across members, nested headless operand1129002, maxdepth4/group1 failures restore depth and stage output");
}
}
int main(){optional_members_real_assignment_and_nested_comma_rules();preflight_native_failures_and_malformed_child_staging();exact_work_depth_and_recursive_operand_reentry();puts("expression arguments: PASS");}
