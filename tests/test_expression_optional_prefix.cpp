#include <ckit/grammar.hpp>
#include <stdio.h>
#include <stdlib.h>

namespace {
namespace g=ckit::grammar;
constexpr uint64_t sentinel=99999;
const char* active="setup";
#define CHECK(x) do{if(!(x)){fprintf(stderr,"optional composition prefix:%d [%s] %s\n",__LINE__,active,#x);abort();}}while(false)
g::atom literal(const char* text){g::atom a{};a.kind=g::atom_kind::literal;a.literal=ckit::literal(text);return a;}
g::token_view token(const char* text,bool number=false){return {number?ckit::token_kind::integer:ckit::token_kind::punctuation,ckit::literal(text)};}
struct event{uint16_t action;uint32_t id;g::token_range range;uint64_t before,child,value;};
struct fixture{g::token_view const* tokens{};size_t count{},reads{},events_count{},guards{},diagnostics{};event events[128]{};uint16_t fail_action{g::no_native};g::status failure{g::status::matched};g::expression_diagnostic diagnostic{};};
g::token_view at(void const* context,size_t index) noexcept{auto& f=*const_cast<fixture*>(static_cast<fixture const*>(context));CHECK(index<f.count);++f.reads;return f.tokens[index];}
void log(fixture& f,uint16_t action,uint32_t id,g::token_range range,uint64_t before,uint64_t child,uint64_t value){CHECK(f.events_count<128);f.events[f.events_count++]={action,id,range,before,child,value};}
g::status leaf(void* context,uint16_t action,uint32_t id,g::token_range range,uint64_t before,uint64_t child,uint64_t& out) noexcept{
  auto& f=*static_cast<fixture*>(context);CHECK(range.present&&range.begin<range.end&&range.end<=f.count);
  switch(action){
    case 0:CHECK(id==101&&!before&&!child);out=100;break;
    case 1:CHECK(id==22&&f.tokens[range.begin].text.size==1);out=uint64_t(f.tokens[range.begin].text.data[0]-'0');break;
    case 2:CHECK(!id);out=before+child;break;
    case 3:CHECK(id==103&&!child);out=before*10;break;
    case 4:CHECK(id==301&&!child);out=before;break;
    case 5:CHECK(id==302);out=before+100*child;break;
    default:CHECK(false);
  }
  if(action==f.fail_action)out=sentinel^1;
  log(f,action,id,range,before,child,out);return action==f.fail_action?f.failure:g::status::matched;
}
g::status reduce(void* context,uint16_t action,uint32_t id,g::token_range range,uint64_t lhs,uint64_t rhs,uint64_t& out) noexcept{CHECK(!action&&id==31);out=lhs+rhs;log(*static_cast<fixture*>(context),6,id,range,lhs,rhs,out);return g::status::matched;}
bool guard(void* context,g::operand_phase,g::token_stream const&,size_t,size_t) noexcept{++static_cast<fixture*>(context)->guards;return true;}
void diagnose(void* context,g::expression_diagnostic const& value) noexcept{auto& f=*static_cast<fixture*>(context);++f.diagnostics;f.diagnostic=value;}
struct rules{
  g::atom number{},plus{literal("+")},open_atom{literal("[")},close_atom{literal("]")},comma_atom{literal(",")},prefix_open_atom{literal("<")},prefix_close_atom{literal(">")};
  g::production primary{22,1,&number,1},opening_rule{101,0,&open_atom,1},closing_rule{103,0,&close_atom,1},separator_rule{102,0,&comma_atom,1},prefix_open_rule{301,0,&prefix_open_atom,1},prefix_close_rule{302,0,&prefix_close_atom,1};
  g::operand_syntax_description operands{{nullptr,0,false},{&primary,1,false}};
  g::predicate predicate{0,0,1,1};g::clause route{&predicate,1,0};
  g::operand_binding binding{g::operand_phase::primary,22,g::operand_form::atom,g::no_native,1,nullptr};
  g::operand_semantic_description operand_meaning{&route,1,&binding,1};
  g::binary_operator operation{31,&plus,1,1,g::associativity::left};g::binary_semantic_binding reduction{31,0};
  g::binary_syntax_description binary{&operation,1};g::binary_semantic_description binary_meaning{&reduction,1};
  g::syntax_description opening{&opening_rule,1,false},closing{&closing_rule,1,false},separator{&separator_rule,1,false},prefix_open{&prefix_open_rule,1,false},prefix_close{&prefix_close_rule,1,false};
  g::composition_item items[2]{{g::composition_entry::binary,nullptr},{g::composition_entry::binary,nullptr}};
  uint16_t actions[2]{2,2};g::composition_prefix prefix{&prefix_open,g::composition_entry::binary,&prefix_close};
  g::composition_repetition repeat{nullptr,g::composition_entry::binary,0,2};
  g::composition_syntax_description syntax{&opening,items,1,nullptr,&closing,nullptr,&prefix};
  g::composition_semantic_description meaning{0,actions,1,3,g::no_native,g::no_native,4,5};
  rules(){number.kind=g::atom_kind::token_kind;number.token=ckit::token_kind::integer;}
  g::expression_program program() const{return {&binary,&binary_meaning,&operands,&operand_meaning};}
};
g::status parse(rules const& r,fixture& f,size_t& cursor,uint64_t& value,g::binary_budget& budget){g::expression_callbacks calls{};calls.leaf=leaf;calls.reduce=reduce;calls.operand_guard=guard;calls.diagnose=diagnose;calls.user=&f;calls.leaf_action_count=6;calls.binary_action_count=1;return g::parse_composition(r.program(),r.syntax,r.meaning,{&f,f.count,at},cursor,f.count,value,calls,budget);}
void event_is(fixture const& f,size_t i,uint16_t action,uint32_t id,size_t begin,size_t end,uint64_t before,uint64_t child,uint64_t value){CHECK(i<f.events_count);const auto& e=f.events[i];CHECK(e.action==action&&e.id==id&&e.range.begin==begin&&e.range.end==end&&e.before==before&&e.child==child&&e.value==value);}
void optional_and_repeated_prefixes_have_independent_child_values(){
  active="absent/present/repeated prefix";rules r;const g::token_view absent[]{token("["),token("4",true),token("]")};fixture f{absent,3};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==3&&value==1040&&f.events_count==4&&!budget.depth);
  const g::token_view present[]{token("["),token("<"),token("2",true),token("+"),token("1",true),token(">"),token("4",true),token("]")};f={present,8};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==8&&value==4040&&f.events_count==9&&!budget.depth);
  event_is(f,1,4,301,1,2,100,0,100);event_is(f,5,5,302,2,5,100,3,400);event_is(f,7,2,0,6,7,400,4,404);
  r.syntax.repeated=&r.repeat;r.syntax.separator=&r.separator;r.meaning.repeat_after_action=2;
  const g::token_view repeated[]{token("["),token("1",true),token(","),token("<"),token("2",true),token(">"),token("3",true),token(","),token("<"),token("4",true),token(">"),token("5",true),token("]")};f={repeated,13};cursor=0;value=sentinel;budget={};
  CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==13&&value==7090&&!budget.depth);size_t before{},after{};for(size_t i=0;i<f.events_count;++i){before+=f.events[i].action==4;after+=f.events[i].action==5;}CHECK(before==2&&after==2);
  puts("optional prefix: absence1040, independent2+1 prefix/body4→4040 with closingID302/bodyrange[2,5], and repeated optional prefixes7090 preserve one expression machine");
}
void malformed_prefix_tables_are_preflighted_before_any_observation(){
  active="prefix preflight";const g::token_view input[]{token("["),token("4",true),token("]")};
  for(unsigned bad=0;bad<13;++bad){rules r;fixture f{input,3};switch(bad){case 0:r.prefix.opening=nullptr;break;case 1:r.prefix.closing=nullptr;break;case 2:r.prefix.entry=g::composition_entry::syntax;break;case 3:r.prefix.entry=g::composition_entry(255);break;case 4:r.syntax.count=r.meaning.count=2;r.syntax.separator=&r.separator;break;case 5:r.items[0].entry=g::composition_entry::syntax;r.items[0].syntax=&r.prefix_open;break;case 6:r.prefix_open.whole=true;break;case 7:r.prefix_open_atom.lookahead=true;break;case 8:r.prefix_close_atom.kind=g::atom_kind::remainder;break;case 9:r.meaning.prefix_before_action=6;break;case 10:r.meaning.prefix_after_action=6;break;case 11:r.syntax.prefix=nullptr;break;case 12:r.prefix.entry=g::composition_entry::conditional;break;}
    size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};CHECK(parse(r,f,cursor,value,budget)==g::status::invalid&&!cursor&&value==sentinel&&!budget.steps&&!budget.depth&&!f.reads&&!f.events_count&&!f.guards&&!f.diagnostics);
  }
  puts("optional prefix: thirteen invalid geometry/entry/action/orphan/unavailable-level tables reject before callbacks, token reads or work charges, even when the prefix is absent");
}
void prefix_failures_and_work_exhaustion_stage_external_cursor_and_value(){
  active="prefix failure staging";rules r;const g::token_view full[]{token("["),token("<"),token("2",true),token(">"),token("4",true),token("]")};
  const g::status failures[]{g::status::blocked,g::status::native_error,g::status::no_match};
  for(uint16_t action=4;action<=5;++action)for(auto failure:failures){fixture f{full,6};f.fail_action=action;f.failure=failure;size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};CHECK(parse(r,f,cursor,value,budget)==(failure==g::status::no_match?g::status::invalid:failure)&&!cursor&&value==sentinel&&!budget.depth&&f.events_count&&f.events[f.events_count-1].action==action&&f.events[f.events_count-1].value==(sentinel^1));}
  const g::token_view missing[]{token("["),token("<"),token("2",true),token("4",true),token("]")};fixture f{missing,5};size_t cursor{};uint64_t value=sentinel;g::binary_budget budget{};CHECK(parse(r,f,cursor,value,budget)==g::status::no_match&&!cursor&&value==sentinel&&!budget.depth&&f.diagnostics&&f.diagnostic.problem==g::expression_problem::composition_close&&f.diagnostic.cursor==3);for(size_t i=0;i<f.events_count;++i)CHECK(f.events[i].action!=5&&f.events[i].action!=2);
  f={missing,3};cursor=0;value=sentinel;budget={};CHECK(parse(r,f,cursor,value,budget)==g::status::need_input&&!cursor&&value==sentinel&&!budget.depth);
  f={full,6};cursor=0;value=sentinel;budget={};CHECK(parse(r,f,cursor,value,budget)==g::status::matched);const auto work=budget.steps;CHECK(work>1);
  f={full,6};cursor=0;value=sentinel;budget={};budget.maximum_steps=work-1;CHECK(parse(r,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&budget.steps==work-1&&!budget.depth);
  f={full,6};cursor=0;value=sentinel;budget={};budget.maximum_steps=work;CHECK(parse(r,f,cursor,value,budget)==g::status::matched&&cursor==6&&value==3040&&budget.steps==work&&!budget.depth);
  const auto reads=f.reads,events=f.events_count;cursor=0;value=sentinel;CHECK(parse(r,f,cursor,value,budget)==g::status::exhausted&&!cursor&&value==sentinel&&f.reads==reads&&f.events_count==events);
  puts("optional prefix: before/after callback failures, missing closer/EOF and exact/cumulative work exhaustion preserve external cursor/value while retaining actual partial callback effects");
}
}
int main(){optional_and_repeated_prefixes_have_independent_child_values();malformed_prefix_tables_are_preflighted_before_any_observation();prefix_failures_and_work_exhaustion_stage_external_cursor_and_value();puts("Expression optional composition prefix: PASS");}
