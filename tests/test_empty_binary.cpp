#include <ckit/grammar.hpp>
#include <stdio.h>
#include <stdlib.h>

namespace {
namespace g=ckit::grammar;
constexpr uint64_t poison=0x91a37;
#define CHECK(v) do{if(!(v)){fprintf(stderr,"empty_binary:%d: %s\n",__LINE__,#v);abort();}}while(false)
g::token_view name(const char* s){return {ckit::token_kind::identifier,ckit::literal(s)};}
g::token_view punctuation(const char* s){return {ckit::token_kind::punctuation,ckit::literal(s)};}
struct fixture {
  const g::token_view* tokens{};size_t count{},reads{},operands{},leaves{},reductions{},guards{};
  g::status outcome{g::status::matched};
};
g::token_view at(void const* opaque,size_t i) noexcept {
  auto& f=*const_cast<fixture*>(static_cast<fixture const*>(opaque));
  CHECK(i<f.count);++f.reads;return f.tokens[i];
}
g::status operand(void* opaque,g::token_stream const& stream,size_t& cursor,size_t end,uint64_t& out) noexcept {
  auto& f=*static_cast<fixture*>(opaque);++f.operands;
  if(f.outcome!=g::status::matched){if(cursor<end)++cursor;out=poison^1;return f.outcome;}
  if(cursor==end)return g::status::need_input;
  if(stream.at(stream.user,cursor).kind!=ckit::token_kind::identifier)return g::status::no_match;
  out=1000+cursor++;return g::status::matched;
}
g::status reduce(void* opaque,uint16_t action,uint32_t id,g::token_range range,
                 uint64_t lhs,uint64_t rhs,uint64_t& out) noexcept {
  auto& f=*static_cast<fixture*>(opaque);++f.reductions;
  CHECK(!action&&id==7&&range.present&&range.begin==1&&range.end==2);
  out=lhs+rhs;return g::status::matched;
}
bool guard(void* opaque,g::operand_phase,g::token_stream const&,size_t,size_t) noexcept {
  ++static_cast<fixture*>(opaque)->guards;return true;
}
g::status leaf(void* opaque,uint16_t action,uint32_t id,g::token_range range,
               uint64_t before,uint64_t child,uint64_t& out) noexcept {
  auto& f=*static_cast<fixture*>(opaque);++f.leaves;
  CHECK(!action&&id==2&&range.present&&range.end==range.begin+1&&!before&&!child);
  CHECK(f.tokens[range.begin].kind==ckit::token_kind::identifier);
  out=1000+range.begin;return f.outcome;
}
g::binary_callbacks raw_callbacks(fixture& f){g::binary_callbacks c{};c.operand=operand;c.user=&f;return c;}
g::expression_callbacks expression_callbacks(fixture& f){g::expression_callbacks c{};
  c.leaf=leaf;c.user=&f;c.operand_guard=guard;c.leaf_action_count=1;return c;}
struct nonempty {
  g::atom plus{g::atom_kind::literal,ckit::literal("+")};
  g::binary_operator op{7,&plus,1,1,g::associativity::left};
  g::binary_semantic_binding binding{7,0};
  g::binary_syntax_description syntax{&op,1};g::binary_semantic_description meaning{&binding,1};
};
void raw_values_work_and_failures(){
  const g::token_view tokens[]{name("x"),punctuation("+"),name("y")};fixture f{tokens,3};
  const g::binary_syntax_description syntax{};const g::binary_semantic_description meaning{};
  size_t cursor{};uint64_t value=poison;g::binary_budget budget{2,1};
  CHECK(g::parse_binary(syntax,meaning,{&f,3,at},cursor,3,value,raw_callbacks(f),budget)==g::status::matched&&
    cursor==1&&value==1000&&f.operands==1&&f.reads==1&&!f.reductions&&budget.steps==2&&!budget.depth);
  // Empty binary tables stop at any following token; a consumer owns its tail.
  f={tokens,3};cursor=2;value=poison;budget={2,1};
  CHECK(g::parse_binary(syntax,meaning,{&f,3,at},cursor,3,value,raw_callbacks(f),budget)==g::status::matched&&
    cursor==3&&value==1002&&budget.steps==2&&!budget.depth);
  for(size_t limit=0;limit<2;++limit){f={tokens,3};cursor=0;value=poison;budget={limit,1};
    CHECK(g::parse_binary(syntax,meaning,{&f,3,at},cursor,3,value,raw_callbacks(f),budget)==g::status::exhausted&&
      !cursor&&value==poison&&budget.steps==limit&&!budget.depth&&!f.operands&&!f.reads);}
  f={tokens,3};budget={4,1};
  for(unsigned call=0;call<3;++call){cursor=0;value=poison;const auto outcome=g::parse_binary(syntax,meaning,{&f,3,at},cursor,1,value,raw_callbacks(f),budget);
    CHECK(outcome==(call<2?g::status::matched:g::status::exhausted)&&cursor==(call<2?1u:0u)&&value==(call<2?1000u:poison)&&
      budget.steps==(call?4u:2u)&&!budget.depth&&f.operands==(call<2?call+1:2u));}
  f={tokens,3};cursor=0;value=poison;budget={8,0};
  CHECK(g::parse_binary(syntax,meaning,{&f,3,at},cursor,1,value,raw_callbacks(f),budget)==g::status::exhausted&&
    !cursor&&value==poison&&!budget.steps&&!budget.depth&&!f.operands);
  const g::status failures[]{g::status::no_match,g::status::need_input,g::status::blocked,g::status::native_error,g::status::exhausted};
  for(auto status:failures){f={tokens,3};f.outcome=status;cursor=1;value=poison;budget={10,4,3,2};
    CHECK(g::parse_binary(syntax,meaning,{&f,3,at},cursor,3,value,raw_callbacks(f),budget)==status&&
      cursor==1&&value==poison&&budget.steps==5&&budget.depth==2&&f.operands==1&&!f.reads);}
  f={};cursor=0;value=poison;budget={};
  CHECK(g::parse_binary(syntax,meaning,{},cursor,0,value,raw_callbacks(f),budget)==g::status::need_input&&
    !cursor&&value==poison&&budget.steps==2&&!budget.depth&&f.operands==1);
}
void raw_preflight_and_nonempty(){
  const g::token_view tokens[]{name("x"),punctuation("+"),name("y")};nonempty real{};
  for(unsigned i=0;i<9;++i){fixture f{tokens,3};auto syntax=g::binary_syntax_description{};auto meaning=g::binary_semantic_description{};
    auto callbacks=raw_callbacks(f);
    if(i==0)syntax.operators=&real.op;
    if(i==1)meaning.bindings=&real.binding;
    if(i==2)syntax.count=1;
    if(i==3)meaning.count=1;
    if(i==4)meaning=real.meaning;
    if(i==5)syntax=real.syntax;
    if(i==6)callbacks.operand=nullptr;
    if(i==7){syntax=real.syntax;meaning=real.meaning;callbacks.native_action_count=1;}
    if(i==8){syntax=real.syntax;meaning=real.meaning;callbacks.reduce=reduce;callbacks.native_action_count=0;}
    size_t cursor{};uint64_t value=poison;g::binary_budget budget{16,4,3,1};
    CHECK(g::parse_binary(syntax,meaning,{&f,3,at},cursor,3,value,callbacks,budget)==g::status::invalid&&
      !cursor&&value==poison&&budget.steps==3&&budget.depth==1&&!f.reads&&!f.operands&&!f.reductions);}
  fixture f{tokens,3};auto callbacks=raw_callbacks(f);callbacks.reduce=reduce;callbacks.native_action_count=1;
  size_t cursor{};uint64_t value=poison;g::binary_budget budget{};
  CHECK(g::parse_binary(real.syntax,real.meaning,{&f,3,at},cursor,3,value,callbacks,budget)==g::status::matched&&
    cursor==3&&value==2002&&f.operands==2&&f.reductions==1&&budget.steps==6&&!budget.depth);
  // A malformed operator still rejects before the first operand.
  real.op.association=static_cast<g::associativity>(255);f={tokens,3};cursor=0;value=poison;budget={};
  CHECK(g::parse_binary(real.syntax,real.meaning,{&f,3,at},cursor,3,value,callbacks,budget)==g::status::invalid&&
    !cursor&&value==poison&&!budget.steps&&!f.operands&&!f.reads);
}
struct grouped {
  g::atom opening{g::atom_kind::literal,ckit::literal("(")},identifier{g::atom_kind::token_kind,{},ckit::token_kind::identifier},closing{g::atom_kind::literal,ckit::literal(")")};
  g::production heads[2]{{1,1,&opening,1},{2,2,&identifier,1}},close{3,0,&closing,1};
  g::syntax_description closers{&close,1,false};
  g::operand_syntax_description syntax{{},{heads,2,false}};
  g::predicate predicates[2]{{0,0,1,1},{0,0,2,2}};g::clause routes[2]{};
  g::operand_binding bindings[2]{{g::operand_phase::primary,1,g::operand_form::group,g::no_native,g::no_native,&closers},
    {g::operand_phase::primary,2,g::operand_form::atom,g::no_native,0,nullptr}};
  g::operand_semantic_description meaning{routes,2,bindings,2};
  g::binary_syntax_description binary{};g::binary_semantic_description binary_meaning{};
  grouped(){for(unsigned i=0;i<2;++i){routes[i].predicates=predicates+i;routes[i].count=1;routes[i].native_action=uint16_t(i);}}
  g::expression_program program()const{return {&binary,&binary_meaning,&syntax,&meaning};}
};
void grouped_values_and_guards(){
  const g::token_view tokens[]{punctuation("("),punctuation("("),name("x"),punctuation(")"),punctuation(")"),punctuation(","),name("y")};
  grouped rules{};
  for(unsigned mode=0;mode<2;++mode){const bool legacy=mode!=0;fixture f{tokens,7};size_t cursor{};uint64_t value=poison;g::binary_budget budget{};
    const auto result=legacy?g::parse_expression(rules.binary,rules.binary_meaning,rules.syntax,rules.meaning,{&f,7,at},cursor,7,value,expression_callbacks(f),budget,2):
      g::parse_expression(rules.program(),{&f,7,at},cursor,7,value,expression_callbacks(f),budget,2);
    CHECK(result==g::status::matched&&cursor==5&&value==1002&&f.leaves==1&&!f.reductions&&!budget.depth);
    const auto work=budget.steps;CHECK(work>2);
    fixture limited{tokens,7};size_t next{};uint64_t staged=poison;g::binary_budget short_budget{work-1,256};
    CHECK(g::parse_expression(rules.program(),{&limited,7,at},next,7,staged,expression_callbacks(limited),short_budget,2)==g::status::exhausted&&
      !next&&staged==poison&&short_budget.steps==work-1&&!short_budget.depth);}
  for(unsigned limit=0;limit<2;++limit){fixture f{tokens,7};size_t cursor{};uint64_t value=poison;g::binary_budget budget{};
    CHECK(g::parse_expression(rules.program(),{&f,7,at},cursor,7,value,expression_callbacks(f),budget,limit)==g::status::exhausted&&
      !cursor&&value==poison&&!budget.depth&&!f.leaves);}
  const g::token_view incomplete[]{punctuation("("),name("x")};fixture f{incomplete,2};size_t cursor{};uint64_t value=poison;g::binary_budget budget{};
  CHECK(g::parse_expression(rules.program(),{&f,2,at},cursor,2,value,expression_callbacks(f),budget)==g::status::need_input&&
    !cursor&&value==poison&&f.leaves==1&&!budget.depth);
  const g::token_view invalid[]{punctuation("("),name("x"),punctuation("+"),name("y"),punctuation(")")};f={invalid,5};cursor=0;value=poison;budget={};
  CHECK(g::parse_expression(rules.program(),{&f,5,at},cursor,5,value,expression_callbacks(f),budget)==g::status::no_match&&
    !cursor&&value==poison&&f.leaves==1&&!budget.depth);
}
void whole_program_reducer_demand(){
  const g::token_view tokens[]{name("x"),punctuation("+"),name("y")};grouped rules{};nonempty real{};
  rules.binary=real.syntax;rules.binary_meaning=real.meaning;
  for(unsigned mode=0;mode<2;++mode){const bool legacy=mode!=0;fixture f{tokens,3};auto callbacks=expression_callbacks(f);callbacks.binary_action_count=1;
    size_t cursor{};uint64_t value=poison;g::binary_budget budget{};
    const auto result=legacy?g::parse_expression(rules.binary,rules.binary_meaning,rules.syntax,rules.meaning,{&f,3,at},cursor,3,value,callbacks,budget):
      g::parse_expression(rules.program(),{&f,3,at},cursor,3,value,callbacks,budget);
    CHECK(result==g::status::invalid&&!cursor&&value==poison&&!budget.steps&&!f.reads&&!f.guards&&!f.leaves);}
  g::atom open{g::atom_kind::literal,ckit::literal("[")},close{g::atom_kind::literal,ckit::literal("]")};
  g::production start{11,0,&open,1},finish{12,0,&close,1},item{13,0,&rules.identifier,1};
  g::syntax_description opening{&start,1,false},closing{&finish,1,false},item_syntax{&item,1,false};
  g::composition_item entry{g::composition_entry::syntax,&item_syntax};uint16_t action=g::no_native;
  g::composition_syntax_description syntax{&opening,&entry,1,nullptr,&closing};
  g::composition_semantic_description meaning{g::no_native,&action,1,g::no_native};
  const g::token_view composed[]{punctuation("["),name("x"),punctuation("]")};fixture f{composed,3};
  auto callbacks=expression_callbacks(f);callbacks.binary_action_count=1;size_t cursor{};uint64_t value=poison;g::binary_budget budget{};
  CHECK(g::parse_composition(rules.program(),syntax,meaning,{&f,3,at},cursor,3,value,callbacks,budget)==g::status::invalid&&
    !cursor&&value==poison&&!budget.steps&&!f.reads&&!f.guards&&!f.leaves);
  rules.binary={};rules.binary_meaning={};f={composed,3};callbacks=expression_callbacks(f);cursor=0;value=poison;budget={};
  CHECK(g::parse_composition(rules.program(),syntax,meaning,{&f,3,at},cursor,3,value,callbacks,budget)==g::status::matched&&
    cursor==3&&!value&&!f.leaves&&!f.reductions&&!budget.depth);
}
} // namespace
int main(){raw_values_work_and_failures();raw_preflight_and_nonempty();grouped_values_and_guards();whole_program_reducer_demand();
  puts("canonical empty binary tables preserve opaque operands, grouped reentry, staging and nonempty callback demand");return 0;}
