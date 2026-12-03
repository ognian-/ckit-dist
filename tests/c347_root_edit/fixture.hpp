#pragma once
// Independent kernel-input ORIGINAL: no C-language or producer implementation oracle.
#include <ckit/core.hpp>
#include <ckit/grammar.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace core347 {
inline const char* phase="setup";
[[noreturn]] inline void fail(const char* expression,int line) {
  ::fprintf(stderr,"Core347 ORIGINAL:%d %s phase=%s\n",line,expression,phase);::abort();
}
#define C347_CHECK(x) do { if(!(x)) ::core347::fail(#x,__LINE__); } while(false)
using namespace ckit;
inline constexpr uint64_t ids[4]{0,__UINT64_MAX__,17,18};
inline constexpr uint64_t source_key=7000,unit_key=7100,frontier_key=7200,
  answer_key=7300,nested_answer_key=7301,raw_answer_key=7302;
inline constexpr uint64_t publisher_key=7400,reader_key=7401;
inline fact_value number(uint64_t x){fact_value v{};v.words[0]=x;return v;}
inline result frame(text_view text,const token*,size_t,span* output,size_t cap,size_t& count,void*) noexcept {
  count=0;if(!text.size)return result::ok;if(!cap)return result::exhausted;
  output[0]={0,text.size};count=1;return result::ok;
}
inline options config(){
  options o{};o.frame_source=frame;o.prepared_input=true;o.initial_candidates=3;
  o.budget.source_bytes=64;o.budget.regions=16;o.budget.tokens=64;
  o.budget.facts=192;o.budget.rules=4;o.budget.work_steps=2000;
  o.budget.memory_bytes=4*1024*1024;o.budget.effective_tokens_per_region=8;
  o.budget.effective_spelling_bytes_per_region=16;o.budget.nested_work_items=8;
  o.budget.effective_source_slots=16;o.budget.effective_source_bytes=256;return o;
}
inline unsigned index_of(uint64_t id){
  for(unsigned i=0;i<4;++i){if(ids[i]==id)return i;}
  C347_CHECK(false);return 0;
}
struct state {
  char spelling[4][8]{"red;","oak;","sum;","tail;"};
  char generated_b[4]{"oak"};
  uint64_t revision[4]{1,1,1,1};
  spelling_source_input sources[4]{};effective_input_token tokens[4][2]{};
  effective_grammarlet_input grammar[4]{};effective_unit_input units[4]{};
  region_handle handles[4]{};
  size_t count{2};bool complete{},retain[4]{true,true,true,true};
  uint64_t serial{},publisher_calls{},reader_calls[4]{},action_calls[4]{},nested_calls{},raw_calls{};
};
inline fact_reference captured(context& c,region_handle owner,uint64_t key){
  fact_value v{};if(!c.require(owner,key,v))return {};
  const auto f=c.owner().fact(owner,key);C347_CHECK(f.present&&f.version);return {owner,{},key,f.version};
}
inline void publisher(context& c,delta& d,void* user) noexcept {
  auto& s=*static_cast<state*>(user);++s.publisher_calls;fact_value frontier{};
  if(!c.require({},frontier_key,frontier)){d.block();return;}
  C347_CHECK(frontier.words[0]==s.count&&s.count>=1&&s.count<=4);
  for(size_t i=0;i<s.count;++i){
    const auto src=captured(c,{},source_key+i);
    const auto unit=i<2?captured(c,{},unit_key+i):captured(c,s.handles[i==2?0:2],answer_key);
    if(!src.version||!unit.version){d.block();return;}
    const size_t n=::strlen(s.spelling[i]);
    s.sources[i]={ids[i],s.revision[i],src,{s.spelling[i],n}};
    s.tokens[i][0]=i==1
      ?effective_input_token{token_kind::identifier,{0,n-1},__UINT32_MAX__,{},{0,3},uint64_t(900+i)}
      :effective_input_token{token_kind::identifier,{0,n-1},uint32_t(i),{0,n-1},{},uint64_t(900+i)};
    s.tokens[i][1]={token_kind::punctuation,{n-1,n},uint32_t(i),{n-1,n},{},uint64_t(950+i)};
    s.grammar[i]={0,2,__UINT32_MAX__,grammarlet_kind::region};
    const text_view generated=i==1?text_view{s.generated_b,3}:text_view{};
    s.units[i]={ids[i],unit,region_kind::declaration,s.tokens[i],2,generated,n,&s.grammar[i],1,s.retain[i]};
  }
  // State-owned borrows remain stable THROUGH coordinator commit.
  d.publish_effective_units({s.sources,s.count,s.units,s.count,s.complete});d.complete();
}
struct stream {graph const* owner{};effective_handle projection{};};
inline grammar::token_view stream_at(void const* user,size_t i) noexcept {
  const auto& s=*static_cast<stream const*>(user);
  const auto t=s.owner->effective_token_at(s.projection,i);
  return {t.kind,s.owner->effective_text(s.projection,i)};
}
inline grammar::status dispatch(graph const& g,effective_handle h){
  const grammar::atom atoms[]{
    {grammar::atom_kind::token_kind,{},token_kind::identifier},
    {grammar::atom_kind::literal,literal(";")}};
  const grammar::production production{11,1,atoms,2};
  const grammar::syntax_description syntax{&production,1,true};
  const stream input{&g,h};grammar::syntax_matches matches{};
  return grammar::match(syntax,{&input,2,stream_at},0,2,matches);
}
inline grammar::native_result compute(context& c,void* user,uint16_t action,
    fact_value const* inputs,size_t count,fact_value& output,diagnostic&) noexcept {
  auto& s=*static_cast<state*>(user);const auto i=index_of(c.subject().unit_identity);
  C347_CHECK(action==0&&count==1);++s.action_calls[i];
  const auto v=c.effective();if(!v.present)return grammar::native_result::blocked;
  const auto word=c.owner().effective_text(v.handle,0);
  output=number(inputs[0].words[0]+word.size);output.words[1]=ids[i];return grammar::native_result::ready;
}
inline void reader(context& c,delta& d,void* user) noexcept {
  auto& s=*static_cast<state*>(user);const auto i=index_of(c.subject().unit_identity);++s.reader_calls[i];
  const auto v=c.effective();if(!v.present){d.block();return;}
  C347_CHECK(v.token_count==2&&v.grammarlet_count==1&&dispatch(c.owner(),v.handle)==grammar::status::matched);
  const grammar::requirement requirement{i<2?unit_key+i:answer_key,false};
  const grammar::clause clause{.native_action=0,.narrow=true,.emit=true,.candidates=1};
  const grammar::semantic_description semantics{&requirement,1,&clause,1,answer_key,fact_domain::semantic};
  const grammar::input_binding input{i<2?region_handle{}:s.handles[i==2?0:2],true,{}};
  const grammar::semantic_bindings bindings{&input,1,{grammar::target_kind::effective,0,{v.handle,0}},compute,&s,1};
  const auto r=grammar::apply(semantics,bindings,c,d);
  if(r==grammar::status::blocked){d.block();return;}
  C347_CHECK(r==grammar::status::matched);d.complete();
}
inline void nested_reader(context& c,delta& d,void* user) noexcept {
  auto& s=*static_cast<state*>(user);++s.nested_calls;
  const auto v=c.effective();fact_value input{};
  if(!v.present||!c.require(s.handles[3],answer_key,input)){d.block();return;}
  C347_CHECK(d.emit(nested_answer_key,number(input.words[0]+1)));d.complete();
}
inline void raw_reader(context& c,delta& d,void* user) noexcept {
  auto& s=*static_cast<state*>(user);++s.raw_calls;fact_value input{};
  if(!c.require({},unit_key,input)){d.block();return;}
  C347_CHECK(d.emit(raw_answer_key,number(input.words[0]+2)));d.complete();
}
inline void settle(graph& g,size_t workers){
  for(unsigned n=0;n<16;++n){const auto r=g.run(workers);C347_CHECK(r.status==result::ok&&!r.errors);
    if(!r.topology_changed)return;}
  C347_CHECK(false);
}
struct fixture {
  state data{};graph g{config()};region_handle root{};uint32_t publish_rule{},read_rule{};
  nested_work_handle nested{},raw{};size_t workers;
  explicit fixture(size_t count_workers,bool full=true):workers(count_workers){
    C347_CHECK(g.valid());C347_CHECK(g.add_rule({publisher_key,publisher,&data,kind_mask(region_kind::source_chunk)},&publish_rule)==result::ok);
    C347_CHECK(g.add_rule({reader_key,reader,&data,kind_mask(region_kind::declaration)},&read_rule)==result::ok);
    token t[]{{token_kind::identifier,{0,4}},{token_kind::punctuation,{4,5}}};
    C347_CHECK(g.set_source(literal("host;\n"),{t,2,false,nullptr,0})==result::ok&&g.region_count()==1);
    root=g.region(0).handle;C347_CHECK(g.inspect(root).kind==region_kind::source_chunk);
    for(unsigned i=0;i<4;++i)C347_CHECK(g.publish_fact({},source_key+i,number(1),fact_domain::syntax)==result::ok);
    C347_CHECK(g.publish_fact({},unit_key,number(7),fact_domain::syntax)==result::ok);
    C347_CHECK(g.publish_fact({},unit_key+1,number(13),fact_domain::syntax)==result::ok);
    publish(2,!full);settle(g,workers);
    if(full){publish(3,false);settle(g,workers);publish(4,true);settle(g,workers);}
  }
  region_handle find(uint64_t id) const {
    region_handle found{};for(size_t i=0;i<g.region_count();++i){const auto r=g.region(i);
      if(r.input==input_domain::effective&&r.unit_identity==id){C347_CHECK(!found);found=r.handle;}}
    C347_CHECK(found);return found;
  }
  void publish(size_t n,bool complete){
    data.count=n;data.complete=complete;auto f=number(n);f.words[1]=++data.serial;
    C347_CHECK(g.publish_fact({},frontier_key,f,fact_domain::syntax)==result::ok);
    delta output{};C347_CHECK(g.prepare(publish_rule,root,output)==result::ok&&g.commit(output)==result::ok);
    for(size_t i=0;i<n;++i)data.handles[i]=find(ids[i]);
  }
  void bind(){
    const auto b=g.effective(data.handles[1]);C347_CHECK(b.present);
    C347_CHECK(g.bind_nested({7500,nested_reader,&data},{ {b.handle,0},3},nested)==result::ok);
    C347_CHECK(g.bind_nested({7501,raw_reader,&data},raw_nested_binding{root,__UINT64_MAX__,9},raw)==result::ok);
    settle(g,workers);C347_CHECK(g.fact(nested,nested_answer_key).present&&g.fact(nested,nested_answer_key).value.words[0]==18);
    C347_CHECK(g.fact(raw,raw_answer_key).present&&g.fact(raw,raw_answer_key).value.words[0]==9);
  }
  result update(const char* bytes,bool token_kind_change=false){
    const size_t n=::strlen(bytes);token t[]{{token_kind_change?token_kind::quoted:token_kind::identifier,{0,n-2}},{token_kind::punctuation,{n-2,n-1}}};
    return g.update_source_chunk(root,{bytes,n},{t,2,false,nullptr,0});
  }
};
struct snapshot {
  region_handle owners[4]{};effective_view projections[4]{};fact_view answers[4]{};
  fact_reference references[4]{};const char* text[4]{};uint64_t content[4]{},reader_calls[4]{},action_calls[4]{};
  nested_work_handle nested{};fact_view nested_fact{};fact_reference nested_ref{};uint64_t nested_calls{};
};
inline snapshot save(fixture const& f){
  snapshot s{};for(unsigned i=0;i<4;++i){s.owners[i]=f.data.handles[i];s.projections[i]=f.g.effective(s.owners[i]);
    s.answers[i]=f.g.fact(s.owners[i],answer_key);C347_CHECK(s.projections[i].present&&s.answers[i].present);
    s.references[i]={s.owners[i],{},answer_key,s.answers[i].version};s.text[i]=f.g.effective_text(s.projections[i].handle,0).data;
    s.content[i]=f.g.inspect(s.owners[i]).content_version;s.reader_calls[i]=f.data.reader_calls[i];s.action_calls[i]=f.data.action_calls[i];}
  s.nested=f.nested;if(s.nested){s.nested_fact=f.g.fact(s.nested,nested_answer_key);s.nested_ref={{},s.nested,nested_answer_key,s.nested_fact.version};}
  s.nested_calls=f.data.nested_calls;return s;
}
inline void hidden(fixture& f,snapshot const& s,unsigned i){
  const auto owner=s.owners[i];C347_CHECK(f.g.contains(owner));
  C347_CHECK(!f.g.effective(owner).present&&!f.g.contains(s.projections[i].handle));
  C347_CHECK(!f.g.fact(owner,answer_key).present&&!f.g.current(s.references[i]));
  C347_CHECK(f.g.effective_text(s.projections[i].handle,0).size==0);
  C347_CHECK(!f.g.effective_grammarlet(s.projections[i].handle,0).handle);
  C347_CHECK(dispatch(f.g,s.projections[i].handle)!=grammar::status::matched);
  const auto calls=f.data.reader_calls[i],actions=f.data.action_calls[i];delta refused{};
  C347_CHECK(f.g.prepare(f.read_rule,owner,refused)!=result::ok);
  C347_CHECK(f.data.reader_calls[i]==calls&&f.data.action_calls[i]==actions);
}
inline void exact(fixture const& f,snapshot const& s){
  for(unsigned i=0;i<4;++i){C347_CHECK(f.data.handles[i]==s.owners[i]&&f.g.contains(s.owners[i]));
    const auto v=f.g.effective(s.owners[i]);const auto a=f.g.fact(s.owners[i],answer_key);
    C347_CHECK(v.present&&v.handle==s.projections[i].handle&&f.g.contains(v.handle));
    C347_CHECK(a.present&&a.version==s.answers[i].version&&a.value==s.answers[i].value&&f.g.current(s.references[i]));
    C347_CHECK(f.g.inspect(s.owners[i]).content_version==s.content[i]&&f.g.effective_text(v.handle,0).data==s.text[i]);
    C347_CHECK(f.g.effective_grammarlet(v.handle,0).candidates==1);
    C347_CHECK(f.data.reader_calls[i]==s.reader_calls[i]&&f.data.action_calls[i]==s.action_calls[i]);}
  if(s.nested){const auto n=f.g.fact(s.nested,nested_answer_key);C347_CHECK(f.nested==s.nested&&f.g.contains(s.nested));
    C347_CHECK(n.present&&n.version==s.nested_fact.version&&n.value==s.nested_fact.value&&f.g.current(s.nested_ref));
    C347_CHECK(f.data.nested_calls==s.nested_calls);}
}
inline void restore_prefixes(fixture& f){f.publish(2,false);f.publish(3,false);f.publish(4,true);}
} // namespace core347
