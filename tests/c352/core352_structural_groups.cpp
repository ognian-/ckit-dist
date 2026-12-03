#include <ckit/structural_group_index.hpp>
#include <ckit/grammar.hpp>
#include "allocation_trace.hpp"
#include <stdio.h>
#include <stdint.h>

namespace {
using namespace ckit;
namespace g = ckit::grammar;
unsigned failures{}, checks{};
void check(bool yes,const char* what,int line) noexcept {
  ++checks;if(!yes){++failures;fprintf(stderr,"Core352:%d: %s\n",line,what);}
}
#define CHECK(x) check(bool(x),#x,__LINE__)
group_index_status build(size_t tokens,structural_group_source const& source,
    structural_group_index_entry* scratch,size_t capacity,structural_group_index& out) noexcept {
  core352_alloc::begin();
  const auto status=build_structural_group_index(tokens,source,scratch,capacity,out);
  const auto allocations=core352_alloc::stop();CHECK(allocations==0);return status;
}
constexpr uint32_t none=no_structural_group;
struct reads {size_t count{},ordinals[32]{};};
struct descriptors {
  structural_group_descriptor rows[8]{};
  size_t count{};size_t refuse{~size_t{0}};reads* observed{};
};
bool acquire(void const* opaque,size_t i,structural_group_descriptor& out) noexcept {
  auto const& s=*static_cast<descriptors const*>(opaque);
  if(s.observed){const size_t n=s.observed->count++;if(n<32)s.observed->ordinals[n]=i;}
  if(i>=s.count || i==s.refuse)return false;
  out=s.rows[i];return true;
}
descriptors geometry(reads& trace) noexcept {
  descriptors s{};s.count=6;s.observed=&trace;
  s.rows[0]={0,23,none,grammarlet_kind::region,false};
  s.rows[1]={0,18,0,grammarlet_kind::parentheses,false};
  s.rows[2]={2,5,1,grammarlet_kind::brackets,true};
  s.rows[3]={3,3,2,grammarlet_kind::braces,true};
  s.rows[4]={9,4,1,grammarlet_kind::parentheses,true};
  s.rows[5]={18,5,0,grammarlet_kind::brackets,true};
  return s;
}
bool same(structural_group_descriptor const& a,structural_group_descriptor const& b) noexcept {
  return a.first_token==b.first_token && a.token_count==b.token_count &&
    a.parent==b.parent && a.kind==b.kind && a.closed==b.closed;
}
void old_index_held(structural_group_index const& out,
    structural_group_index const& old,structural_group_descriptor const* root,descriptors const& expected) noexcept {
  CHECK(out.size()==old.size() && out.token_count()==old.token_count());
  CHECK(out.group(0)==root);
  for(size_t i=0;i<expected.count;++i)CHECK(out.group(i) && same(*out.group(i),expected.rows[i]));
  CHECK(out.ancestor(3,grammarlet_kind::parentheses)==1);
  CHECK(out.opening(18,grammarlet_kind::brackets)==5);
}
void index_geometry() noexcept {
  reads trace{};auto source=geometry(trace);
  structural_group_index_entry backing[8]{};
  structural_group_index index{};
  CHECK(build(23,{&source,source.count,acquire},backing,8,index)==group_index_status::ready);
  CHECK(trace.count==6 && index.size()==6 && index.token_count()==23);
  for(size_t i=0;i<6;++i){CHECK(trace.ordinals[i]==i);CHECK(index.group(i) && same(*index.group(i),source.rows[i]));}
  CHECK(index.group(6)==nullptr && index.group(~size_t{0})==nullptr);
  CHECK(index.opening(0,grammarlet_kind::parentheses)==1);
  CHECK(index.opening(2,grammarlet_kind::brackets)==2);
  CHECK(index.opening(3,grammarlet_kind::braces)==3);
  CHECK(index.opening(9,grammarlet_kind::parentheses)==4);
  CHECK(index.opening(10,grammarlet_kind::parentheses)==none);
  CHECK(index.opening(23,grammarlet_kind::brackets)==none);
  CHECK(index.opening(0,static_cast<grammarlet_kind>(255))==none);
  CHECK(index.ancestor(3,grammarlet_kind::brackets)==2);
  CHECK(index.ancestor(3,grammarlet_kind::parentheses)==1);
  CHECK(index.ancestor(3,grammarlet_kind::region)==0);
  CHECK(index.ancestor(3,grammarlet_kind::braces)==none);
  CHECK(index.ancestor(4,grammarlet_kind::parentheses)==1);
  CHECK(index.ancestor(0,grammarlet_kind::region)==none);
  CHECK(index.ancestor(none,grammarlet_kind::region)==none);
  CHECK(index.ancestor(1,static_cast<grammarlet_kind>(255))==none);
  CHECK(trace.count==6); // queries never reacquire descriptor callbacks
  structural_group_index_entry detached_backing[8]{};structural_group_index detached{};reads detached_trace{};
  {
    auto short_lived=geometry(detached_trace);
    CHECK(build(23,{&short_lived,6,acquire},detached_backing,8,detached)==group_index_status::ready);
  }
  CHECK(detached.group(3) && detached.group(3)->first_token==3 && detached.group(3)->token_count==3);
  CHECK(detached.opening(18,grammarlet_kind::brackets)==5 && detached.ancestor(3,grammarlet_kind::parentheses)==1);
  CHECK(detached_trace.count==6); // getter/context lifetime ended; scratch remains live
  // A closed one-token child can share the root's complete extent. No token
  // spelling is supplied, so this cannot establish language readiness.
  reads tiny_trace{};descriptors tiny{};tiny.count=2;tiny.observed=&tiny_trace;
  tiny.rows[0]={0,1,none,grammarlet_kind::region,false};
  tiny.rows[1]={0,1,0,grammarlet_kind::brackets,true};
  structural_group_index_entry tiny_backing[2]{};structural_group_index narrow{};
  CHECK(build(1,{&tiny,2,acquire},tiny_backing,2,narrow)==group_index_status::ready);
  CHECK(narrow.group(1) && narrow.group(1)->closed && narrow.ancestor(1,grammarlet_kind::region)==0);
  reads empty_trace{};descriptors empty{};empty.count=1;empty.observed=&empty_trace;
  empty.rows[0]={0,0,none,grammarlet_kind::region,true};
  structural_group_index_entry empty_backing[1]{};structural_group_index eof{};
  CHECK(build(0,{&empty,1,acquire},empty_backing,1,eof)==group_index_status::ready);
  CHECK(eof.size()==1 && eof.token_count()==0);

  const auto old=index;const auto* root=index.group(0);
  structural_group_index_entry scratch[8]{};
  // All these preflight failures must occur before descriptor acquisition.
  for(unsigned trial=0;trial<6;++trial){
    trace={};auto input=structural_group_source{&source,6,acquire};
    auto* destination=scratch;size_t capacity=8,tokens=23;
    group_index_status wanted=group_index_status::invalid;
    if(trial==0){capacity=5;wanted=group_index_status::insufficient;}
    if(trial==1)destination=nullptr;
    if(trial==2)input.read=nullptr;
    if(trial==3)input.count=0;
    if(trial==4)tokens=3;
    if(trial==5)destination=backing; // live old output backing, forbidden overlap
    CHECK(build(tokens,input,destination,capacity,index)==wanted);
    CHECK(trace.count==0);old_index_held(index,old,root,source);
  }
  // Each invalid descriptor is independent; scratch is private, output is old.
  for(unsigned trial=0;trial<11;++trial){
    trace={};auto bad=geometry(trace);
    if(trial==0)bad.rows[0].parent=0;
    if(trial==1)bad.rows[0].kind=grammarlet_kind::braces;
    if(trial==2)bad.rows[0].token_count=22;
    if(trial==3)bad.rows[2].parent=5;
    if(trial==4)bad.rows[2].token_count=0;
    if(trial==5)bad.rows[2].kind=grammarlet_kind::region;
    if(trial==6)bad.rows[2].first_token=0;
    if(trial==7)bad.rows[4].first_token=6; // overlaps sibling [2,7)
    if(trial==8)bad.rows[3].token_count=8; // escapes its actual parent [2,7)
    if(trial==9)bad.rows[5].token_count=6; // exceeds token EOF
    if(trial==10)bad.rows[5].token_count=~size_t{0};
    CHECK(build(23,{&bad,6,acquire},scratch,8,index)==group_index_status::invalid);
    CHECK(trace.count>0 && trace.count<=6);old_index_held(index,old,root,source);
  }
  trace={};source.refuse=3;
  CHECK(build(23,{&source,6,acquire},scratch,8,index)==group_index_status::unavailable);
  CHECK(trace.count==4);for(size_t i=0;i<4;++i)CHECK(trace.ordinals[i]==i);
  old_index_held(index,old,root,source);
}

struct observed {size_t at{},groups{},native{},last_count{},last_open{};};
struct stream_source {
  observed* trace{};g::status response{g::status::matched};
  g::group_extent extent{0,6,grammarlet_kind::parentheses};
  const char* first{"("};
};
g::token_view token_at(void const* opaque,size_t i) noexcept {
  auto const& s=*static_cast<stream_source const*>(opaque);++s.trace->at;
  static const char* const words[]={"(","a","[","b","]",")",";"};
  if(i>=7)return {};
  if(i==0)return {s.first[0]=='n'?token_kind::identifier:token_kind::punctuation,{s.first,1}};
  return {i==1 || i==3 ? token_kind::identifier:token_kind::punctuation,{words[i],1}};
}
g::status group_at(void const* opaque,size_t opener,size_t count,grammarlet_kind,
    g::group_extent& out) noexcept {
  auto const& s=*static_cast<stream_source const*>(opaque);
  ++s.trace->groups;s.trace->last_count=count;s.trace->last_open=opener;
  if(s.response==g::status::matched)out=s.extent;
  return s.response;
}
bool native_test(void const* opaque,uint16_t terminal,g::token_stream const&,size_t i) noexcept {
  ++static_cast<observed*>(const_cast<void*>(opaque))->native;
  return terminal==0 && i==6;
}
g::atom group_atom(grammarlet_kind kind,uint8_t capture=g::no_capture,bool look=false) noexcept {
  g::atom a{};a.kind=g::atom_kind::closed_group;a.terminal=uint16_t(kind);a.capture=capture;a.lookahead=look;return a;
}
g::atom family_atom(uint16_t family,uint8_t capture,bool look=false) noexcept {
  g::atom a{};a.kind=g::atom_kind::family;a.terminal=family;a.capture=capture;a.lookahead=look;return a;
}
g::syntax_matches sentinel() noexcept {
  g::syntax_matches r{};r.count=3;
  for(size_t i=0;i<g::max_alternatives;++i){r.matches[i].id=uint32_t(800+i);r.matches[i].candidates=0x510+i;r.matches[i].consumed=70+i;
    for(size_t j=0;j<g::max_captures;++j)r.matches[i].captures[j]={i+j,40+i+j,true};}
  return r;
}
bool same(g::syntax_matches const& a,g::syntax_matches const& b) noexcept {
  if(a.count!=b.count)return false;
  for(size_t i=0;i<g::max_alternatives;++i){auto const& x=a.matches[i];auto const& y=b.matches[i];
    if(x.id!=y.id || x.candidates!=y.candidates || x.consumed!=y.consumed)return false;
    for(size_t j=0;j<g::max_captures;++j)if(x.captures[j].begin!=y.captures[j].begin || x.captures[j].end!=y.captures[j].end || x.captures[j].present!=y.captures[j].present)return false;}
  return true;
}
void capture(g::syntax_matches const& out,size_t slot,size_t begin,size_t end) noexcept {
  CHECK(out.count==1);auto const& r=out.matches[0].captures[slot];CHECK(r.present && r.begin==begin && r.end==end);
}
void grammar_groups() noexcept {
  observed trace{};stream_source source{&trace};g::token_stream stream{&source,6,token_at,group_at};
  auto atom=group_atom(grammarlet_kind::parentheses,2);g::production p{41,0x20,&atom,1};g::syntax_description description{&p,1,true};
  g::syntax_matches out=sentinel();
  CHECK(g::match(description,stream,0,6,out)==g::status::matched);
  CHECK(out.count==1 && out.matches[0].id==41 && out.matches[0].candidates==0x20 && out.matches[0].consumed==6);
  capture(out,2,0,6);CHECK(trace.groups>0 && trace.last_count==6 && trace.last_open==0);
  g::atom look_atoms[]={group_atom(grammarlet_kind::parentheses,1,true),group_atom(grammarlet_kind::parentheses,3)};
  g::production look{42,0x40,look_atoms,2};g::syntax_description looks{&look,1,true};
  trace={};CHECK(g::match(looks,stream,0,6,out)==g::status::matched);
  capture(out,1,0,6);capture(out,3,0,6);CHECK(out.matches[0].consumed==6 && trace.groups>=2);
  // A family capture is the child extent; child slot2 never leaks outward.
  g::syntax_description families[]={{&p,1,false}};
  g::atom composed[]={family_atom(0,4),{}};composed[1].kind=g::atom_kind::native_terminal;composed[1].terminal=0;
  g::production outer{43,0x80,composed,2};g::syntax_description outer_description{&outer,1,true};
  g::terminal_bindings bindings{native_test,&trace,1,families,1};
  stream.count=7;trace={};CHECK(g::match(outer_description,stream,0,7,out,bindings)==g::status::matched);
  capture(out,4,0,6);CHECK(!out.matches[0].captures[2].present && out.matches[0].consumed==7 && trace.native>0);
  stream.count=6;
  // Thirty group atoms distributed over ten family invocations exceed16 even
  // without counting family traversal. Each child and the root separately fit.
  g::atom child_atoms[]={group_atom(grammarlet_kind::parentheses,g::no_capture,true),
    group_atom(grammarlet_kind::parentheses,g::no_capture,true),group_atom(grammarlet_kind::parentheses)};
  g::production child{44,0,child_atoms,3};g::syntax_description child_family{&child,1,false};
  g::atom ten[10]{};for(size_t i=0;i<10;++i)ten[i]=family_atom(0,g::no_capture,i!=9);
  g::production chain{45,1,ten,10};g::syntax_description chain_description{&chain,1,true};
  g::terminal_bindings family_bindings{};family_bindings.families=&child_family;family_bindings.family_count=1;
  out=sentinel();trace={};CHECK(g::match(chain_description,stream,0,6,out,family_bindings,16)==g::status::exhausted);
  CHECK(same(out,sentinel()));
  trace={};CHECK(g::match(chain_description,stream,0,6,out,family_bindings,256)==g::status::matched);
  CHECK(out.count==1 && out.matches[0].consumed==6 && trace.groups>=30);
  const g::status outcomes[]={g::status::no_match,g::status::need_input,g::status::invalid,
    g::status::blocked,g::status::exhausted,g::status::native_error};
  for(auto response:outcomes){source.response=response;source.first=response==g::status::no_match?"n":"(";out=sentinel();trace={};
    const auto wanted=response==g::status::no_match || response==g::status::need_input ? response:g::status::invalid;
    CHECK(g::match(description,stream,0,6,out)==wanted);
    CHECK(same(out,wanted==g::status::invalid?sentinel():g::syntax_matches{}));}
  source.response=g::status::matched;source.first="(";
  for(unsigned trial=0;trial<5;++trial){source.extent={0,6,grammarlet_kind::parentheses};size_t fence=6;
    if(trial==0)source.extent.begin=1;
    if(trial==1)source.extent.end=0;
    if(trial==2)source.extent.end=7;
    if(trial==3)source.extent.kind=grammarlet_kind::brackets;
    if(trial==4)fence=5; // stream count remains6: callback receives stream bound
    out=sentinel();trace={};CHECK(g::match(description,stream,0,fence,out)==g::status::invalid);
    CHECK(same(out,sentinel()) && trace.last_count==6);}
  source.extent={0,6,grammarlet_kind::parentheses};
  // An unrelated group alternative must not hide a viable ordinary token.
  source.response=g::status::need_input;
  g::atom literal{};literal.kind=g::atom_kind::literal;literal.literal={"(",1};
  g::production alternatives[]={p,{46,0x100,&literal,1}};g::syntax_description priority{alternatives,2,false};
  out=sentinel();CHECK(g::match(priority,stream,0,6,out)==g::status::matched);
  CHECK(out.count==1 && out.matches[0].id==46 && out.matches[0].consumed==1);
  source.response=g::status::no_match;source.first="n";literal.literal={"n",1};
  CHECK(g::match(priority,stream,0,6,out)==g::status::matched);
  CHECK(out.count==1 && out.matches[0].id==46);
  source.response=g::status::matched;source.first="(";
  // Whole-table validation includes unused families and binary spellings.
  for(unsigned trial=0;trial<3;++trial){
    auto local_stream=stream;auto invalid_atom=group_atom(grammarlet_kind::region);
    g::production invalid_production{47,0,&invalid_atom,1};g::syntax_description invalid_family{&invalid_production,1,false};
    g::terminal_bindings unused{};unused.test=native_test;unused.user=&trace;unused.count=1;
    g::atom native{};native.kind=g::atom_kind::native_terminal;native.terminal=0;
    g::production top{48,0,&native,1};g::syntax_description top_description{&top,1,false};
    if(trial==0){unused.families=families;unused.family_count=1;local_stream.group=nullptr;}
    if(trial==1){unused.families=&invalid_family;unused.family_count=1;}
    if(trial==2){invalid_atom=group_atom(grammarlet_kind::parentheses);invalid_production.atoms=&invalid_atom;
      unused.families=&invalid_family;unused.family_count=1;invalid_family.whole=true;}
    out=sentinel();trace={};CHECK(g::match(top_description,local_stream,0,6,out,unused)==g::status::invalid);
    CHECK(same(out,sentinel()) && trace.at==0 && trace.groups==0 && trace.native==0);
  }
}
struct binary_effects {size_t operands{},reductions{};};
g::status operand(void* opaque,g::token_stream const&,size_t& cursor,size_t end,uint64_t& value) noexcept {
  ++static_cast<binary_effects*>(opaque)->operands;if(cursor==end)return g::status::need_input;
  ++cursor;value=9;return g::status::matched;
}
g::status reduction(void* opaque,uint16_t,uint32_t,g::token_range,uint64_t,uint64_t,uint64_t& value) noexcept {
  ++static_cast<binary_effects*>(opaque)->reductions;value=18;return g::status::matched;
}
void forbidden_binary_group() noexcept {
  observed trace{};stream_source source{&trace};g::token_stream stream{&source,6,token_at,group_at};
  auto a=group_atom(grammarlet_kind::parentheses);g::binary_operator op{77,&a,1,1,g::associativity::left};
  g::binary_syntax_description syntax{&op,1};g::binary_semantic_binding row{77,0};
  g::binary_semantic_description semantics{&row,1};binary_effects effects{};g::binary_callbacks callbacks{};
  callbacks.operand=operand;callbacks.reduce=reduction;callbacks.user=&effects;callbacks.native_action_count=1;
  g::binary_budget budget{};size_t cursor=0;uint64_t value=0x352;
  CHECK(g::parse_binary(syntax,semantics,stream,cursor,6,value,callbacks,budget)==g::status::invalid);
  CHECK(cursor==0 && value==0x352 && effects.operands==0 && effects.reductions==0 && trace.at==0 && trace.groups==0);
}
struct indexed_stream {
  structural_group_index const* index{};bool current{true};observed* trace{};
};
g::token_view indexed_token(void const*,size_t i) noexcept {
  static const char* const text[]={"(","q","[","{","x","}","]","a","b","(","y","z",")","a","b","c","d","e","[","u","v","w","]"};
  if(i>=23)return {};
  const char first=text[i][0];return {first>='a' && first<='z'?token_kind::identifier:token_kind::punctuation,{text[i],1}};
}
g::status indexed_group(void const* opaque,size_t opener,size_t count,grammarlet_kind kind,g::group_extent& out) noexcept {
  auto const& s=*static_cast<indexed_stream const*>(opaque);++s.trace->groups;s.trace->last_count=count;
  if(!s.current)return g::status::need_input; // independent consumer support policy
  if(count!=s.index->token_count())return g::status::invalid;
  const auto ordinal=s.index->opening(opener,kind);if(ordinal==none)return g::status::no_match;
  auto const* row=s.index->group(ordinal);if(!row || row->first_token!=opener)return g::status::invalid;
  if(!row->closed)return g::status::need_input;
  const size_t end=row->first_token+row->token_count;
  const char opening=kind==grammarlet_kind::parentheses?'(':kind==grammarlet_kind::brackets?'[':'{';
  const char closing=kind==grammarlet_kind::parentheses?')':kind==grammarlet_kind::brackets?']':'}';
  if(end>count || indexed_token(nullptr,opener).text.data[0]!=opening || indexed_token(nullptr,end-1).text.data[0]!=closing)return g::status::invalid;
  out={opener,end,kind};return g::status::matched;
}
void indexed_closed_child() noexcept {
  reads acquired{};auto descriptors=geometry(acquired);structural_group_index_entry entries[8]{};structural_group_index index{};
  const auto built=build(23,{&descriptors,6,acquire},entries,8,index);
  CHECK(built==group_index_status::ready);if(built!=group_index_status::ready)return;
  observed trace{};indexed_stream input{&index,true,&trace};g::token_stream stream{&input,23,indexed_token,indexed_group};
  auto a=group_atom(grammarlet_kind::brackets,5);g::production p{81,0x200,&a,1};g::syntax_description description{&p,1,true};g::syntax_matches out{};
  CHECK(g::match(description,stream,2,7,out)==g::status::matched);capture(out,5,2,7);
  CHECK(trace.last_count==23 && !index.group(0)->closed && !index.group(1)->closed && index.group(2)->closed);
  auto open=group_atom(grammarlet_kind::parentheses);g::production open_p{82,0,&open,1};g::syntax_description open_d{&open_p,1,false};
  CHECK(g::match(open_d,stream,0,23,out)==g::status::need_input && same(out,g::syntax_matches{}));
  input.current=false;CHECK(g::match(description,stream,2,7,out)==g::status::need_input);
  CHECK(same(out,g::syntax_matches{})); // unchanged geometry never supplies authority
  input.current=true;CHECK(g::match(description,stream,2,7,out)==g::status::matched);capture(out,5,2,7);
}
}
int main(){index_geometry();grammar_groups();forbidden_binary_group();indexed_closed_child();
  printf("core352_structural_groups: %u checks; %u failures\n",checks,failures);return failures?1:0;}
