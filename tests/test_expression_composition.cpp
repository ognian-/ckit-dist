#include <ckit/grammar.hpp>
#include <stdio.h>
#include <stdlib.h>

namespace {
namespace g=ckit::grammar;
const char* active="setup";
#define CHECK(x) do{if(!(x)){fprintf(stderr,"expression_composition:%d [%s] %s\n",__LINE__,active,#x);abort();}}while(false)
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
  auto& f=*static_cast<fixture*>(context);CHECK(range.present&&range.begin<range.end&&range.end<=f.count);
  switch(action){
    case 0:out=20;break;case 1:out=before+child;break;
    case 2:{const auto t=f.tokens[range.begin];CHECK(range.end==range.begin+1&&t.kind==ckit::token_kind::integer&&t.text.size==1);
      out=uint64_t(t.text.data[0]-'0');break;}
    case 4:out=child*3;break;
    case 5:CHECK(id==101&&!before&&!child);out=100;break;
    case 6:CHECK(!id);out=before+child;break;
    case 7:CHECK(id==104&&!child&&range.end==range.begin+1&&f.tokens[range.begin].kind==ckit::token_kind::quoted);out=before+30;break;
    case 8:CHECK(id==103&&!child);out=before*10;break;
    case 9:CHECK(id>=201&&id<=203&&!child);out=before*10+(id-200);break;
    case 10:CHECK(id>=201&&id<=203);out=before+child;break;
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
g::status parse(rules const& r,fixture& f,size_t& cursor,uint64_t& value,g::binary_budget& budget,size_t groups=256,size_t operands=0){
  return g::parse_composition(r.program(),r.syntax,r.meaning,{&f,f.count,at},cursor,f.count,value,callbacks(f),budget,groups,operands);
}
void event_is(fixture const& f,size_t i,uint16_t action,uint32_t id,size_t begin,size_t end,uint64_t before,uint64_t child,uint64_t value){
  CHECK(i<f.events_count);const auto& e=f.events[i];CHECK(e.action==action&&e.id==id&&e.range.present&&e.range.begin==begin&&e.range.end==end&&
    e.before==before&&e.child==child&&e.value==value);
}
void assignment_sequence_conditional_and_native_order(){
  active="authored child levels and independent completed values";rules r;
  const g::token_view arithmetic[]{token("["),token("2",true),token("+"),token("3",true),token("*"),token("4",true),token(","),quoted(),token("]")};
  fixture f{arithmetic,9};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==9&&value==1440&&f.events_count==9&&!budget.depth);
  event_is(f,0,5,101,0,1,0,0,100);event_is(f,4,11,32,4,5,3,4,12);
  event_is(f,5,10,31,2,3,2,12,14);event_is(f,6,6,0,1,6,100,14,114);
  event_is(f,7,7,104,7,8,114,0,144);event_is(f,8,8,103,8,9,144,0,1440);
  const g::token_view assigned[]{token("["),token("1",true),token("="),token("2",true),token(","),quoted(),token("]")};
  f={assigned,7};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==7&&value==1420&&f.events_count==7);
  event_is(f,3,13,74,2,3,1,2,12);event_is(f,4,6,0,1,4,100,12,112);
  const g::token_view middle[]{token("["),token("1",true),token("?"),token("2",true),token(","),token("4",true),token(":"),token("3",true),token(","),quoted(),token("]")};
  f={middle,11};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==11&&value==1340&&f.events_count==10);
  event_is(f,4,12,73,4,5,2,4,4);event_is(f,6,20,71,2,3,1,4,4);event_is(f,7,6,0,1,8,100,4,104);
  const g::token_view grouped[]{token("["),token("("),token("1",true),token(","),token("4",true),token(")"),token(","),quoted(),token("]")};
  f={grouped,9};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==9&&value==1340);
  event_is(f,4,6,0,1,6,100,4,104);
  const g::token_view prefix_postfix[]{token("["),token("@"),token("2",true),token("$"),token(","),quoted(),token("]")};
  f={prefix_postfix,7};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==7&&value==1560&&f.events_count==8);
  event_is(f,1,0,11,1,2,0,0,20);event_is(f,3,4,75,3,4,0,2,6);
  event_is(f,4,1,11,1,2,20,6,26);event_is(f,5,6,0,1,4,100,26,126);
  r.meaning.before_action=r.meaning.after_action=g::no_native;r.actions[0]=r.actions[1]=g::no_native;
  f={assigned,7};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&value==12&&f.events_count==3);
  puts("composition: literal1440/1420/1340/1560, assignment boundary, conditional-middle/group comma, prefix/postfix and exact native ranges/order");
}
void entry_level_and_syntax_item_boundaries(){
  active="one field entry modes retain nested grammar";rules r;
  r.syntax.count=r.meaning.count=1;r.syntax.separator=nullptr;
  r.meaning.before_action=r.meaning.after_action=g::no_native;r.actions[0]=g::no_native;
  const g::token_view sequence[]{token("["),token("1",true),token(","),token("4",true),token("]")};
  fixture f{sequence,5};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
  r.items[0].entry=g::composition_entry::sequence;
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==5&&value==4&&f.events_count==3);
  r.items[0].entry=g::composition_entry::assignment;f={sequence,5};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::no_match&&!cursor&&value==sentinel&&!budget.depth&&f.events_count==1&&
    f.diagnostic.problem==g::expression_problem::composition_close&&f.diagnostic.cursor==2&&f.diagnostic.head_id==1);
  const g::token_view choose[]{token("["),token("1",true),token("?"),token("2",true),token(":"),token("3",true),token("]")};
  r.items[0].entry=g::composition_entry::binary;f={choose,7};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::no_match&&!cursor&&value==sentinel&&f.diagnostic.cursor==2);
  r.items[0].entry=g::composition_entry::conditional;f={choose,7};cursor=0;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==7&&value==2);
  const g::token_view assignment[]{token("["),token("1",true),token("="),token("2",true),token("]")};
  f={assignment,5};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::no_match&&!cursor&&value==sentinel&&f.diagnostic.cursor==2);
  r.items[0].entry=g::composition_entry::assignment;f={assignment,5};cursor=0;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==5&&value==12);
  r.items[0]={g::composition_entry::syntax,&r.message_syntax};r.actions[0]=7;r.meaning.before_action=5;r.meaning.after_action=8;
  const g::token_view syntax[]{token("["),quoted(),token("]")};f={syntax,3};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==3&&value==1300&&f.events_count==3&&!f.guards);
  puts("composition: binary/conditional/assignment/sequence boundaries, syntax-only item and default accumulator behavior");
}
void whole_table_preflight_and_callback_staging(){
  active="all composition/program tables preflight before token reads";
  const g::token_view input[]{token("9",true)};
  for(unsigned bad=0;bad<31;++bad){rules r;fixture f{input,1};auto program=r.program();auto calls=callbacks(f);
    switch(bad){
      case 0:program.binary_syntax=nullptr;break;case 1:program.binary_meaning=nullptr;break;
      case 2:program.operands=nullptr;break;case 3:program.operand_meaning=nullptr;break;
      case 4:program.conditional_meaning=nullptr;break;case 5:program.sequence_meaning=nullptr;break;
      case 6:program.assignment_meaning=nullptr;break;case 7:program.postfix_meaning=nullptr;break;
      case 8:program.assignment_syntax=nullptr;program.assignment_meaning=nullptr;break;
      case 9:program.conditional_syntax=nullptr;program.conditional_meaning=nullptr;break;
      case 10:r.syntax.count=0;break;case 11:r.syntax.count=r.meaning.count=17;break;
      case 12:r.syntax.items=nullptr;break;case 13:r.syntax.opening=nullptr;break;
      case 14:r.syntax.closing=nullptr;break;case 15:r.syntax.separator=nullptr;break;
      case 16:r.items[0].entry=g::composition_entry(255);break;case 17:r.items[1].syntax=nullptr;break;
      case 18:r.items[0].syntax=&r.message_syntax;break;case 19:r.meaning.count=1;break;
      case 20:r.meaning.item_actions=nullptr;break;case 21:r.meaning.before_action=9;break;
      case 22:r.meaning.after_action=9;break;case 23:r.actions[1]=9;break;
      case 24:r.message_syntax.whole=true;break;case 25:r.separator_atom.lookahead=true;break;
      case 26:r.finish_atom.kind=g::atom_kind::remainder;break;case 27:r.start.count=0;break;
      case 28:calls.leaf=nullptr;break;case 29:calls.conditional_action_count=0;break;
      default:r.post.count=0;break;
    }
    size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
    CHECK(g::parse_composition(program,r.syntax,r.meaning,{&f,1,at},cursor,1,value,calls,budget)==g::status::invalid&&
      !cursor&&value==sentinel&&!budget.steps&&!budget.depth&&!f.reads&&!f.events_count&&!f.guards&&!f.lexical&&!f.diagnostics);
  }
  active="native partial effects persist but caller cursor/value are staged";
  const g::token_view complete[]{token("["),token("1",true),token(","),quoted(),token("]")};
  const uint16_t phases[]{5,6,7,8};const g::status failures[]{g::status::blocked,g::status::native_error,g::status::no_match};
  for(auto action:phases)for(auto failure:failures){rules r;fixture f{complete,5};f.fail_action=action;f.failure=failure;
    size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};const auto got=parse(r,f,cursor,value,budget);
    CHECK(got==(failure==g::status::no_match?g::status::invalid:failure)&&!cursor&&value==sentinel&&!budget.depth&&budget.steps&&f.events_count);
    CHECK(f.events[f.events_count-1].action==action&&f.events[f.events_count-1].value==(sentinel^1));
  }
  puts("composition:31 unused table/action errors before reads and12 native phase failures with distinct poison and staged caller output");
}
void delimiter_diagnostics_and_prefix_extent(){
  active="engine-owned separator/item/completion failures";rules r;
  const g::token_view missing_separator[]{token("["),token("1",true),quoted(),token("]")};
  const g::token_view missing_item[]{token("["),token("1",true),token(","),token("]")};
  const g::token_view missing_close[]{token("["),token("1",true),token(","),quoted()};
  const g::token_view wrong_close[]{token("["),token("1",true),token(","),quoted(),token(")")};
  struct row{g::token_view const* input;size_t count;g::status status;g::expression_problem problem;uint32_t item;size_t at;};
  const row rows[]{
    {missing_separator,4,g::status::no_match,g::expression_problem::composition_separator,0,2},
    {missing_item,4,g::status::no_match,g::expression_problem::composition_item,1,3},
    {missing_close,4,g::status::need_input,g::expression_problem::composition_close,2,4},
    {wrong_close,5,g::status::no_match,g::expression_problem::composition_close,2,4}
  };
  for(const auto& row:rows){fixture f{row.input,row.count};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
    CHECK(parse(r,f,cursor,value,budget)==row.status&&!cursor&&value==sentinel&&!budget.depth&&
      f.diagnostics&&f.diagnostic.problem==row.problem&&f.diagnostic.head_id==row.item&&f.diagnostic.cursor==row.at);}
  fixture empty{};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
  CHECK(parse(r,empty,cursor,value,budget)==g::status::need_input&&!cursor&&value==sentinel&&
    empty.diagnostic.problem==g::expression_problem::composition_open&&!empty.events_count);
  const g::token_view prefix[]{token("["),token("1",true),token(","),quoted(),token("]"),token("+"),token("2",true)};
  fixture f{prefix,7};cursor=0;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==5&&value==1310);
  puts("composition: exact missing separator/syntax field/EOF and wrong completion diagnostics; closing leaves following expression untouched");
}
void component_caps_and_shared_work_depth(){
  active="sixteen expression items and independent64 direct atoms";rules r;
  g::composition_item items[17]{};uint16_t actions[17]{};g::token_view input[40]{};size_t used{};
  input[used++]=token("[");
  for(unsigned i=0;i<16;++i){items[i].entry=g::composition_entry::assignment;actions[i]=g::no_native;
    if(i)input[used++]=token(",");input[used++]=token("1",true);}
  input[used++]=token("]");CHECK(used==33);
  r.syntax.items=items;r.syntax.count=r.meaning.count=16;r.meaning.item_actions=actions;r.meaning.before_action=r.meaning.after_action=g::no_native;
  fixture many{input,used};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
  CHECK(parse(r,many,cursor,value,budget)==g::status::matched&&cursor==33&&value==1&&many.events_count==16);
  r.syntax.count=r.meaning.count=17;fixture too_many{input,used};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,too_many,cursor,value,budget)==g::status::invalid&&!cursor&&value==sentinel&&!budget.steps&&!too_many.reads&&!too_many.events_count);
  rules wide;g::atom opening[62]{};g::token_view full[66]{};
  for(unsigned i=0;i<62;++i){opening[i]=literal("[");full[i]=token("[");}
  wide.start.atoms=opening;wide.start.count=61;full[61]=token("1",true);full[62]=token(",");full[63]=quoted();full[64]=token("]");
  fixture boundary{full,65};cursor=0;budget={};
  CHECK(parse(wide,boundary,cursor,value,budget)==g::status::matched&&cursor==65&&value==1310);
  wide.start.count=62;fixture excessive{full,65};cursor=0;value=sentinel;budget={};
  CHECK(parse(wide,excessive,cursor,value,budget)==g::status::invalid&&!cursor&&value==sentinel&&!budget.steps&&!excessive.reads&&!excessive.events_count);
  active="literal20 work,19 exhaustion and cumulative calls";
  rules simple;const g::token_view packet[]{token("["),token("1",true),token(","),quoted(),token("]")};
  fixture f{packet,5};cursor=0;value=sentinel;budget={};budget.maximum_steps=20;
  // Tuple frame, four component matches and four composition leaves:9.
  // Binary frame/call, four operand operations and five tail probes:11.
  CHECK(parse(simple,f,cursor,value,budget)==g::status::matched&&cursor==5&&value==1310&&budget.steps==20&&!budget.depth&&f.events_count==5);
  f={packet,5};cursor=0;value=sentinel;budget={};budget.maximum_steps=19;
  CHECK(parse(simple,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&budget.steps==19&&!budget.depth&&f.events_count==4);
  f={packet,5};cursor=0;budget={};budget.maximum_steps=40;
  CHECK(parse(simple,f,cursor,value,budget)==g::status::matched&&budget.steps==20);cursor=0;
  CHECK(parse(simple,f,cursor,value,budget)==g::status::matched&&budget.steps==40);
  const auto reads=f.reads,events=f.events_count;cursor=0;value=sentinel;
  CHECK(parse(simple,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&budget.steps==40&&f.reads==reads&&f.events_count==events);
  f={packet,5};budget={};budget.maximum_steps=0;
  CHECK(parse(simple,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&!budget.steps&&!f.reads&&!f.events_count);
  f={packet,5};budget={};budget.depth=3;budget.steps=11;cursor=0;
  CHECK(parse(simple,f,cursor,value,budget)==g::status::matched&&budget.depth==3&&budget.steps==31);
  f={packet,5};budget={};budget.maximum_depth=1;cursor=0;value=sentinel;
  CHECK(parse(simple,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&!budget.depth&&f.events_count==1);
  const g::token_view nested[]{token("["),token("@"),token("("),token("2",true),token(")"),token(","),quoted(),token("]")};
  f={nested,8};budget={};cursor=0;
  CHECK(parse(simple,f,cursor,value,budget,1,1)==g::status::exhausted&&!cursor&&value==sentinel&&!budget.depth&&f.events_count==2);
  f={nested,8};budget={};cursor=0;
  CHECK(parse(simple,f,cursor,value,budget,1,2)==g::status::matched&&cursor==8&&value==1520&&!budget.depth);
  f={nested,8};budget={};cursor=0;value=sentinel;
  CHECK(parse(simple,f,cursor,value,budget,0,2)==g::status::exhausted&&!cursor&&value==sentinel&&!budget.depth&&f.diagnostic.problem==g::expression_problem::group_depth);
  puts("composition: items16/17, directatoms64/65, literalwork20/19/cumulative40/zero, restoredentrydepth3 and shared child prefix/group limits");
}
struct repeated_rules:rules {
  g::atom packet_atom{literal("[")};g::production packet_primaries[3]{};
  g::predicate packet_predicates[4]{};g::clause packet_routes[4]{};g::operand_binding packet_bindings[4]{};
  g::atom header_atoms[6]{literal("A"),literal(":"),literal("B"),literal(":"),literal("D"),literal(":")};
  g::production headers[3]{{201,0,header_atoms,2},{202,0,header_atoms+2,2},{203,0,header_atoms+4,2}};
  g::syntax_description header{headers,3,false};g::composition_repetition repetition{&header,g::composition_entry::assignment,1,2};
  g::composition_binding composed[1]{};
  repeated_rules(){
    packet_primaries[0]=primaries[0];packet_primaries[1]=primaries[1];packet_primaries[2]={23,8,&packet_atom,1};
    operands.primaries={packet_primaries,3,false};
    for(unsigned i=0;i<4;++i){packet_predicates[i]={0,0,uint64_t(1)<<i,uint64_t(1)<<i};
      packet_routes[i].predicates=packet_predicates+i;packet_routes[i].count=1;packet_routes[i].native_action=uint16_t(i);
      if(i<3)packet_bindings[i]=bindings[i];}
    packet_bindings[3]={g::operand_phase::primary,23,g::operand_form::composition,g::no_native,g::no_native,nullptr,0};
    operand_meaning={packet_routes,4,packet_bindings,4};
    syntax.count=meaning.count=1;syntax.repeated=&repetition;meaning.repeat_before_action=9;meaning.repeat_after_action=10;
    composed[0]={&syntax,&meaning};
  }
  g::expression_callbacks calls(fixture& f) const{auto out=callbacks(f);out.leaf_action_count=11;out.compositions=composed;out.composition_count=1;return out;}
};
g::status repeated_parse(repeated_rules const& r,fixture& f,size_t& cursor,uint64_t& value,g::binary_budget& budget){
  return g::parse_expression(r.program(),{&f,f.count,at},cursor,f.count,value,r.calls(f),budget);
}
void repeated_headers_reenter_same_operand_machine(){
  active="headed repeat body assignment with conditional middle sequence";repeated_rules r;
  const g::token_view middle[]{token("["),token("0",true),token(","),token("A"),token(":"),token("1",true),token("?"),token("2",true),token(","),token("4",true),token(":"),token("3",true),token(","),token("B"),token(":"),token("5",true),token("]")};
  fixture f{middle,17};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
  CHECK(repeated_parse(r,f,cursor,value,budget)==g::status::matched&&cursor==17&&value==100570&&!budget.depth&&f.events_count==15);
  event_is(f,3,9,201,3,5,100,0,1001);event_is(f,10,10,201,5,12,1001,4,1005);
  event_is(f,11,9,202,13,15,1005,0,10052);event_is(f,13,10,202,15,16,10052,5,10057);
  active="composition operand recursively contains composition operand";
  const g::token_view nested[]{token("["),token("0",true),token(","),token("A"),token(":"),token("["),token("1",true),token(","),token("B"),token(":"),token("2",true),token("]"),token(","),token("B"),token(":"),token("3",true),token("]"),token("+"),token("2",true)};
  f={nested,19};cursor=0;value=sentinel;budget={};
  CHECK(repeated_parse(r,f,cursor,value,budget)==g::status::matched&&cursor==19&&value==1114152&&!budget.depth&&f.events_count==18);
  event_is(f,10,8,103,11,12,1014,0,10140);event_is(f,11,10,201,5,12,1001,10140,11141);
  event_is(f,15,8,103,16,17,111415,0,1114150);event_is(f,17,10,31,17,18,1114150,2,1114152);
  f={nested,19};cursor=0;value=sentinel;budget={};budget.maximum_depth=4;
  CHECK(repeated_parse(r,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&!budget.depth&&f.events_count==5);
  f={nested,19};cursor=0;value=sentinel;budget={};
  CHECK(g::parse_expression(r.program(),{&f,f.count,at},cursor,f.count,value,r.calls(f),budget,1)==g::status::exhausted&&
    !cursor&&value==sentinel&&!budget.depth&&f.events_count==4&&f.diagnostic.problem==g::expression_problem::group_depth);
  const g::token_view assignment[]{token("["),token("0",true),token(","),token("A"),token(":"),token("1",true),token("="),token("2",true),token(","),token("B"),token(":"),token("("),token("3",true),token(","),token("4",true),token(")"),token("]")};
  f={assignment,17};cursor=0;value=sentinel;budget={};
  CHECK(repeated_parse(r,f,cursor,value,budget)==g::status::matched&&cursor==17&&value==101360);
  puts("composition repetition: header/body ranges, conditional-middle comma100570, nested operand1114152 and assignment/grouped comma101360 with shared grammar");
}
void repeated_preflight_staging_limits_and_cumulative_work(){
  active="every local/repeated table preflight before ordinary numeric input";
  const g::token_view ordinary[]{token("9",true)};
  for(unsigned bad=0;bad<21;++bad){repeated_rules r;fixture f{ordinary,1};auto calls=r.calls(f);
    g::composition_binding extra[2]{r.composed[0],{}};
    switch(bad){
      case 0:calls.compositions=nullptr;break;case 1:calls.composition_count=17;break;
      case 2:r.composed[0].syntax=nullptr;break;case 3:r.composed[0].meaning=nullptr;break;
      case 4:r.repetition.header=nullptr;r.repetition.entry=g::composition_entry::syntax;break;case 5:r.repetition.minimum=0;break;
      case 6:r.repetition.maximum=0;break;case 7:r.repetition.minimum=3;break;
      case 8:r.repetition.entry=g::composition_entry::syntax;break;
      case 9:r.repetition.entry=g::composition_entry(255);break;
      case 10:r.syntax.separator=nullptr;break;case 11:r.syntax.repeated=nullptr;break;
      case 12:r.meaning.repeat_before_action=11;break;case 13:r.meaning.repeat_after_action=11;break;
      case 14:r.header.count=0;break;case 15:r.header.whole=true;break;
      case 16:r.header_atoms[0].kind=g::atom_kind::remainder;break;
      case 17:r.header_atoms[0].lookahead=true;break;
      case 18:r.packet_bindings[3].composition_index=1;break;
      case 19:r.packet_bindings[3].before_action=0;break;
      case 20:calls.compositions=extra;calls.composition_count=2;break;
    }
    size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
    CHECK(g::parse_expression(r.program(),{&f,f.count,at},cursor,f.count,value,calls,budget)==g::status::invalid&&
      !cursor&&value==sentinel&&!budget.steps&&!budget.depth&&!f.reads&&!f.events_count&&!f.guards&&!f.lexical);
  }
  const g::token_view packet[]{token("["),token("0",true),token(","),token("A"),token(":"),token("1",true),token("]")};
  const g::status statuses[]{g::status::blocked,g::status::native_error,g::status::no_match};
  for(uint16_t action=9;action<=10;++action)for(auto status:statuses){
    repeated_rules r;fixture f{packet,7};f.fail_action=action;f.failure=status;size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
    CHECK(repeated_parse(r,f,cursor,value,budget)==(status==g::status::no_match?g::status::invalid:status)&&!cursor&&value==sentinel&&!budget.depth&&
      f.events_count&&f.events[f.events_count-1].action==action&&f.events[f.events_count-1].value==(sentinel^1));
  }
  active="repeat minimum, missing header, maximum and EOF staging";
  const g::token_view empty[]{token("["),token("0",true),token("]")};
  const g::token_view missing[]{token("["),token("0",true),token(","),token(":"),token("1",true),token("]")};
  const g::token_view excessive[]{token("["),token("0",true),token(","),token("A"),token(":"),token("1",true),token(","),token("B"),token(":"),token("2",true),token(","),token("D"),token(":"),token("3",true),token("]")};
  struct row{g::token_view const* input;size_t count;g::status status;g::expression_problem problem;uint32_t member;size_t at;};
  const row rows[]{{empty,3,g::status::no_match,g::expression_problem::composition_item,1,2},
    {missing,6,g::status::no_match,g::expression_problem::composition_item,1,3},
    {excessive,15,g::status::exhausted,g::expression_problem::composition_item,3,10},
    {packet,6,g::status::need_input,g::expression_problem::composition_close,2,6}};
  for(const auto& row:rows){repeated_rules r;fixture f{row.input,row.count};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
    CHECK(repeated_parse(r,f,cursor,value,budget)==row.status&&!cursor&&value==sentinel&&!budget.depth&&
      f.diagnostics&&f.diagnostic.problem==row.problem&&f.diagnostic.head_id==row.member&&f.diagnostic.cursor==row.at);}
  active="same-machine repeat exact38 work/37 failure/cumulative76";repeated_rules r;fixture f{packet,7};
  size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};budget.maximum_steps=38;
  // Outer binary+operand selection5; composition opener/frame/before3;
  // control plus item action12; close probe/separator/header/before4;
  // body plus action12; successful close and final action2.
  CHECK(repeated_parse(r,f,cursor,value,budget)==g::status::matched&&cursor==7&&value==10020&&budget.steps==38&&!budget.depth&&f.events_count==7);
  f={packet,7};cursor=0;value=sentinel;budget={};budget.maximum_steps=37;
  CHECK(repeated_parse(r,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&budget.steps==37&&!budget.depth&&f.events_count==6);
  f={packet,7};budget={};budget.maximum_steps=76;
  CHECK(repeated_parse(r,f,cursor,value,budget)==g::status::matched&&budget.steps==38);cursor=0;
  CHECK(repeated_parse(r,f,cursor,value,budget)==g::status::matched&&budget.steps==76);
  const auto events=f.events_count,reads=f.reads;cursor=0;value=sentinel;
  CHECK(repeated_parse(r,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&budget.steps==76&&f.events_count==events&&f.reads==reads);
  f={packet,7};budget={};budget.maximum_depth=2;
  CHECK(repeated_parse(r,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&!budget.depth&&f.events_count==1);
  active="caller-owned32 repeated members under explicit work budget";
  g::token_view wide[131]{};size_t used{};wide[used++]=token("[");wide[used++]=token("0",true);
  uint64_t expected=100;
  for(unsigned i=0;i<32;++i){wide[used++]=token(",");wide[used++]=token("A");wide[used++]=token(":");wide[used++]=token("1",true);expected=expected*10+2;}
  wide[used++]=token("]");expected*=10;repeated_rules wide_rules;wide_rules.repetition.maximum=32;
  fixture wide_input{wide,used};cursor=0;value=sentinel;budget={};budget.maximum_steps=1024;
  CHECK(repeated_parse(wide_rules,wide_input,cursor,value,budget)==g::status::matched&&cursor==131&&value==expected&&budget.steps==534&&!budget.depth&&wide_input.events_count==100);
  puts("composition repetition:21 unused/local/repeat preflights, six distinct-poison native failures, minimum/header/maximum/EOF staging and cumulative38/37/76 work/depth; caller32 members/534steps remains bounded by work");
}
} // namespace
int main(){
  assignment_sequence_conditional_and_native_order();entry_level_and_syntax_item_boundaries();
  whole_table_preflight_and_callback_staging();delimiter_diagnostics_and_prefix_extent();component_caps_and_shared_work_depth();
  repeated_headers_reenter_same_operand_machine();
  repeated_preflight_staging_limits_and_cumulative_work();
  puts("expression composition: PASS");
}
