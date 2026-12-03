// Independent C346 ORIGINAL. Public injected kernel inputs, not C authority.
#include <ckit/core.hpp>
#include <ckit/effective_reader.hpp>
#include <ckit/inspection.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
namespace k=ckit;
const char* phase="setup";
[[noreturn]] void failed(const char* s,int n){fprintf(stderr,"C346 reader ORIGINAL:%d %s phase=%s\n",n,s,phase);abort();}
#define CHECK(x) do{if(!(x))failed(#x,__LINE__);}while(false)
constexpr uint64_t frontier=100,source_a=101,source_b=102,closure_a=103,closure_b=104,answer=105;
constexpr uint64_t producer_key=200,reader_key=201,nested_key=202;
k::fact_value number(uint64_t x){k::fact_value n{};n.words[0]=x;return n;}
k::result frame(k::text_view s,const k::token*,size_t,k::span* out,size_t cap,size_t& used,void*)noexcept{
 used=0;if(!s.size)return k::result::ok;if(!cap)return k::result::exhausted;out[used++]={0,s.size};return k::result::ok;
}
k::options options(){k::options o{};o.mode=k::coarse_mode::commands;o.frame_source=frame;
 o.budget.source_bytes=128;o.budget.regions=8;o.budget.tokens=64;o.budget.facts=192;o.budget.rules=8;o.budget.work_steps=4000;o.budget.memory_bytes=4*1024*1024;
 o.budget.effective_tokens_per_region=8;o.budget.effective_spelling_bytes_per_region=16;o.budget.effective_source_slots=4;o.budget.effective_source_bytes=64;o.budget.nested_work_items=4;return o;}
k::fact_reference support(k::context& c,uint64_t key){k::fact_value x{};CHECK(c.require({},key,x));const auto v=c.owner().fact({},key);CHECK(v.present&&v.version);return {{},{},key,v.version};}
struct packet {
 char first[8]{"red"},second[8]{"( );"},generated[2][2]{{"7"},{"7"}};
 k::spelling_source_input sources[2]{};k::effective_input_token tokens[2][5]{};k::effective_grammarlet_input grammar[2][2]{};k::effective_unit_input units[2]{};
};
void publish(k::context& c,k::delta& d,void* user)noexcept{
 auto& p=*static_cast<packet*>(user);k::fact_value n{};if(!c.require({},frontier,n)){d.block();return;}CHECK(n.words[0]>=1&&n.words[0]<=2);
 p.sources[0]={501,1,support(c,source_a),{p.first,3}};p.sources[1]={502,1,support(c,source_b),{p.second,4}};
 for(size_t u=0;u<size_t(n.words[0]);++u){
  p.tokens[u][0]={k::token_kind::identifier,{0,3},0,{0,3},{},700};
  p.tokens[u][1]={k::token_kind::punctuation,{3,4},1,{0,1},{},701};
  p.tokens[u][2]={k::token_kind::integer,{4,5},__UINT32_MAX__,{},{0,1},702};
  p.tokens[u][3]={k::token_kind::punctuation,{5,6},1,{2,3},{},703};
  p.tokens[u][4]={k::token_kind::punctuation,{6,7},1,{3,4},{},704};
  p.grammar[u][0]={0,5,__UINT32_MAX__,k::grammarlet_kind::region};p.grammar[u][1]={1,3,0,k::grammarlet_kind::parentheses};
  p.units[u]={u?11u:77u,support(c,u?closure_b:closure_a),k::region_kind::declaration,p.tokens[u],5,{p.generated[u],1},7,p.grammar[u],2};
 }
 // Persistent fixture storage remains unchanged through coordinator commit.
 d.publish_effective_units({p.sources,2,p.units,size_t(n.words[0]),n.words[0]==2});d.complete();
}
struct observation {k::graph* graph{};size_t calls{},inner_calls{};bool guards{};k::delta* pending{};uint32_t reader{};k::region_handle subject{};const char* spelling{};};
void count_only(void* p,k::effective_reader const&)noexcept{++*static_cast<size_t*>(p);}
void inspect_reader(void* user,k::effective_reader const& r)noexcept{
 auto& x=*static_cast<observation*>(user);++x.calls;const auto v=r.view();CHECK(v.present&&v.token_count==5&&v.grammarlet_count==2&&v.byte_extent==7);
 CHECK(r.input()==k::input_domain::effective&&(r.unit_identity()==77||r.unit_identity()==11)&&r.support()==x.graph->effective_support(v.handle.owner)&&x.graph->current(r.support()));
 const char* words[]{"red","(","7",")",";"};const k::token_kind kinds[]{k::token_kind::identifier,k::token_kind::punctuation,k::token_kind::integer,k::token_kind::punctuation,k::token_kind::punctuation};
 const k::span spans[]{{0,3},{3,4},{4,5},{5,6},{6,7}};
 for(size_t i=0;i<5;++i){k::effective_token t{};k::text_view text{};k::effective_origin_view o{};CHECK(r.token_at(i,t,text,&o));
  CHECK(t.kind==kinds[i]&&t.use.begin==spans[i].begin&&t.use.end==spans[i].end&&k::equal(text,k::literal(words[i]))&&o.origin==700+i&&o.source_backed==(i!=2));
  if(i!=2)CHECK(o.source_identity==(i?502u:501u)&&o.source_revision==1&&x.graph->current(o.support));
  CHECK(k::equal(text,x.graph->effective_text(v.handle,i)));if(!i)x.spelling=text.data;
 }
 const size_t bad_tokens[]{5,__SIZE_MAX__};for(size_t bad:bad_tokens){k::effective_token t{};t.use={91,93};k::text_view text{"sentinel",8};k::effective_origin_view o{};o.origin=919;
  unsigned char a[sizeof t],b[sizeof text],c[sizeof o];memcpy(a,&t,sizeof t);memcpy(b,&text,sizeof text);memcpy(c,&o,sizeof o);
  CHECK(!r.token_at(bad,t,text,&o)&&!memcmp(a,&t,sizeof t)&&!memcmp(b,&text,sizeof text)&&!memcmp(c,&o,sizeof o));
 }
 k::effective_grammarlet_view outer{},inner{};CHECK(r.grammarlet_at(0,outer)&&r.grammarlet_at(1,inner));
 CHECK(outer.kind==k::grammarlet_kind::region&&outer.first_token==0&&outer.token_count==5&&!outer.parent&&outer.closed);
 CHECK(inner.kind==k::grammarlet_kind::parentheses&&inner.first_token==1&&inner.token_count==3&&inner.parent==outer.handle&&inner.closed);
 const size_t bad_grammar[]{2,__SIZE_MAX__};for(size_t bad:bad_grammar){k::effective_grammarlet_view z{};z.first_token=919;unsigned char old[sizeof z];memcpy(old,&z,sizeof z);CHECK(!r.grammarlet_at(bad,z)&&!memcmp(old,&z,sizeof z));}
 if(x.guards){auto& g=*x.graph;const auto rev=g.source_revision(),top=g.topology_revision();const auto old=g.fact({},frontier);k::delta attempt;
  CHECK(g.set_source(k::literal("forbidden;"))!=k::result::ok&&g.append(k::literal("!"))!=k::result::ok);
  CHECK(g.publish_fact({},999,number(9))!=k::result::ok&&g.erase_fact({},frontier)!=k::result::ok&&g.invalidate(x.subject)!=k::result::ok);
  CHECK(g.refresh(x.reader,x.subject)!=k::result::ok&&g.prepare(x.reader,x.subject,attempt)!=k::result::ok);
  CHECK(g.commit(*x.pending)!=k::result::ok&&g.run(1).status!=k::result::ok);
  CHECK(g.visit_effective(v.handle,count_only,&x.inner_calls)!=k::result::ok&&!x.inner_calls);
  CHECK(g.source_revision()==rev&&g.topology_revision()==top&&g.fact({},frontier).version==old.version&&!g.fact({},999).present&&k::equal(g.source(),k::literal("host;\n")));
 }
}
struct reader_state {k::graph* graph{};bool capture{},overflow{},null_visitor{},visited{};size_t callbacks{};};
void read(k::context& c,k::delta& d,void* user)noexcept{
 auto& state=*static_cast<reader_state*>(user);if(state.overflow)for(size_t i=0;i<=k::delta::max_reads;++i)(void)c.read({},8000+i);
 observation o{state.graph};const bool visited=c.visit_effective(state.null_visitor?nullptr:inspect_reader,&o);
 // Shared flags are immutable during run(); observations are callback-local.
 // Diagnostics are enabled only by joined, manually prepared single probes.
 if(state.capture){state.visited=visited;state.callbacks=o.calls;}
 if(!visited){(void)d.emit(909,number(99));d.block();return;}(void)d.emit(answer,number(10));d.complete();
}
void settle(k::graph& g,size_t workers){for(unsigned i=0;i<16;++i){const auto r=g.run(workers);CHECK(r.status==k::result::ok&&!r.errors);if(!r.topology_changed)return;}CHECK(false);}
struct fixture {
 packet data{};k::graph g{options()};reader_state state{&g};uint32_t producer{},reader{};k::region_handle root{};
 fixture(){CHECK(g.valid());CHECK(g.add_rule({producer_key,publish,&data,k::kind_mask(k::region_kind::source_chunk)},&producer)==k::result::ok);
  CHECK(g.add_rule({reader_key,read,&state,k::kind_mask(k::region_kind::declaration)},&reader)==k::result::ok);
  CHECK(g.set_source(k::literal("host;\n"))==k::result::ok&&g.region_count()==1);root=g.region(0).handle;
  const uint64_t keys[]{frontier,source_a,source_b,closure_a,closure_b};for(auto key:keys)set(key,1);
 }
 void set(uint64_t key,uint64_t n){CHECK(g.publish_fact({},key,number(n),k::fact_domain::syntax)==k::result::ok);}
 void commit(){k::delta d;CHECK(g.prepare(producer,root,d)==k::result::ok&&g.commit(d)==k::result::ok);}
 k::region_handle unit(uint64_t id)const{for(size_t i=0;i<g.region_count();++i){const auto r=g.region(i);if(r.input==k::input_domain::effective&&r.unit_identity==id)return r.handle;}CHECK(false);return {};}
};
void projection_edges(k::graph const& g,k::region_handle owner,k::nested_work_handle nested){
 struct seen {k::region_handle owner;k::nested_work_handle nested;bool ordinary{},inner{};} x{owner,nested};k::inspection_sink sink{};sink.user=&x;
 sink.projection_dependency=[](void* p,k::inspection_projection_dependency const& d)noexcept{auto& a=*static_cast<seen*>(p);
  if(d.owner==a.owner){CHECK(d.owner_alive&&d.current.present&&d.observed_version==d.current.handle.version);
   a.ordinary|=d.reader.kind==k::inspection_work_kind::ordinary&&d.reader.rule_key==reader_key;a.inner|=d.reader.kind==k::inspection_work_kind::nested&&d.reader.nested==a.nested;}return true;};
 CHECK(g.inspect_live(sink,{})&&x.ordinary&&x.inner);
}
void current_reader(size_t workers){
 phase="derived token/text/origin/grammar metadata and ordinary/nested dependencies";fixture f{};f.commit();settle(f.g,workers);auto first=f.unit(77);const auto view=f.g.effective(first);
 observation direct{&f.g};CHECK(f.g.visit_effective(view.handle,inspect_reader,&direct)==k::result::ok&&direct.calls==1&&direct.spelling);
 CHECK(f.g.visit_effective(view.handle,nullptr,&direct)!=k::result::ok);
 f.data.first[0]='?';f.data.generated[0][0]='?';CHECK(!memcmp(direct.spelling,"red",3));
 observation copied{&f.g};CHECK(f.g.visit_effective(view.handle,inspect_reader,&copied)==k::result::ok&&copied.calls==1);
 f.data.first[0]='r';f.data.generated[0][0]='7';
 k::nested_work_handle nested{};const k::nested_rule rule{nested_key,read,&f.state,k::nested_isolation::owner_serial};const k::nested_binding binding{{view.handle,1},9};
 CHECK(f.g.bind_nested(rule,binding,nested)==k::result::ok);k::nested_delta nd;CHECK(f.g.prepare(nested,nd)==k::result::ok&&f.g.commit(nd)==k::result::ok&&f.g.fact(nested,answer).value.words[0]==10);
 projection_edges(f.g,first,nested);
 phase="nested read overflow cannot publish a blocked-result marker";f.state.capture=true;f.state.overflow=true;f.state.visited=false;f.state.callbacks=0;k::nested_delta overflow;
 const auto op=f.g.prepare(nested,overflow);CHECK((op==k::result::ok?f.g.commit(overflow):op)!=k::result::ok&&!f.state.visited&&!f.state.callbacks&&!f.g.fact(nested,909).present);f.state.overflow=false;f.state.capture=false;
 phase="joined callback rejects mutation/reentry and restores its guard";k::delta pending;CHECK(f.g.prepare(f.reader,first,pending)==k::result::ok);
 observation guard{&f.g};guard.guards=true;guard.pending=&pending;guard.reader=f.reader;guard.subject=first;
 CHECK(f.g.visit_effective(view.handle,inspect_reader,&guard)==k::result::ok&&guard.calls==1&&f.g.commit(pending)==k::result::ok);
 phase="prefix extension preserves unchanged source spelling";f.set(frontier,2);f.commit();settle(f.g,workers);CHECK(f.unit(77)==first&&f.g.effective_text(f.g.effective(first).handle,0).data==direct.spelling);
 CHECK(f.g.effective_stream(f.root).complete&&f.g.effective_stream(f.root).unit_count==2);k::nested_work_handle same{};CHECK(f.g.bind_nested(rule,binding,same)==k::result::ok&&same==nested);
 phase="source support withdrawal makes prepared ordinary/nested readers stale";k::delta old;CHECK(f.g.prepare(f.reader,first,old)==k::result::ok);k::nested_delta oldn;CHECK(f.g.prepare(nested,oldn)==k::result::ok);
 f.set(source_a,2);size_t calls{};CHECK(f.g.visit_effective(view.handle,count_only,&calls)!=k::result::ok&&!calls&&f.g.commit(old)==k::result::stale&&f.g.commit(oldn)==k::result::stale);f.commit();settle(f.g,workers);
 phase="closure support withdrawal also rejects a stale prepared read";first=f.unit(77);const auto fresh=f.g.effective(first);CHECK(f.g.prepare(f.reader,first,old)==k::result::ok);f.set(closure_a,2);calls=0;
 CHECK(f.g.visit_effective(fresh.handle,count_only,&calls)!=k::result::ok&&!calls&&f.g.commit(old)==k::result::stale);f.commit();settle(f.g,workers);
 phase="ordinary read overflow and null visitor cannot publish";first=f.unit(77);f.state.capture=true;f.state.overflow=true;f.state.visited=false;f.state.callbacks=0;k::delta over;const auto prep=f.g.prepare(f.reader,first,over);CHECK((prep==k::result::ok?f.g.commit(over):prep)!=k::result::ok&&!f.state.visited&&!f.state.callbacks&&!f.g.fact(first,909).present);f.state.overflow=false;
 f.state.null_visitor=true;f.state.visited=false;f.state.callbacks=0;k::delta null;const auto np=f.g.prepare(f.reader,first,null);CHECK((np==k::result::ok?f.g.commit(null):np)!=k::result::ok&&!f.state.visited&&!f.state.callbacks&&!f.g.fact(first,909).present);f.state.null_visitor=false;f.state.capture=false;
 phase="whole source retirement and later owner reuse invalidate old handles";const auto retired=f.g.effective(first).handle;CHECK(f.g.prepare(f.reader,first,old)==k::result::ok);
 CHECK(f.g.set_source(k::literal("replacement;\n"))==k::result::ok&&!f.g.contains(first)&&!f.g.contains(retired)&&f.g.commit(old)==k::result::stale);calls=0;CHECK(f.g.visit_effective(retired,count_only,&calls)!=k::result::ok&&!calls);
 f.root=f.g.region(0).handle;f.commit();settle(f.g,workers);observation again{&f.g};CHECK(f.g.visit_effective(f.g.effective(f.unit(77)).handle,inspect_reader,&again)==k::result::ok&&again.calls==1);
 printf("C346 ORIGINAL Core reader workers=%zu derived_metadata=1 ordinary_nested=1 guard_restored=1 source_closure_stale=1\n",workers);
}
struct legacy_state {k::graph* graph{};bool publish{},old_getter{},null{},visited{};size_t calls{};k::effective_token token{};};
void legacy(k::context& c,k::delta& d,void* p)noexcept{auto& x=*static_cast<legacy_state*>(p);if(x.publish){x.token={k::token_kind::identifier,{0,3},{c.subject().handle,{0,3}},{}};d.project(&x.token,1);d.complete();return;}
 if(x.old_getter){CHECK(!c.effective().present);d.block();return;}
 x.visited=c.visit_effective(x.null?nullptr:count_only,&x.calls);if(!x.visited)d.block();else d.complete();}
void absence_and_legacy(){
 phase="RAW reader misuse is invalid with no projection; old getter alone captures absence";k::graph g{options()};legacy_state state{&g},writer{&g};writer.publish=true;uint32_t index{},projector{};CHECK(g.add_rule({333,legacy,&state,k::kind_mask(k::region_kind::source_chunk)},&index)==k::result::ok&&g.add_rule({334,legacy,&writer,k::kind_mask(k::region_kind::source_chunk)},&projector)==k::result::ok&&g.set_source(k::literal("raw;\n"))==k::result::ok);
 const auto owner=g.region(0).handle;k::delta raw;const auto rp=g.prepare(index,owner,raw);CHECK((rp==k::result::ok?g.commit(raw):rp)!=k::result::ok&&!state.visited&&!state.calls);
 state.old_getter=true;k::delta absent;CHECK(g.prepare(index,owner,absent)==k::result::ok&&g.commit(absent)==k::result::ok);
 CHECK(g.prepare(index,owner,absent)==k::result::ok);k::delta projected;
 const auto projected_prepare=g.prepare(projector,owner,projected);
 if(projected_prepare!=k::result::ok)fprintf(stderr,"C346 ORIGINAL legacy diagnostic step=projected_prepare actual=%u name=%s expected=ok\n",unsigned(projected_prepare),k::result_name(projected_prepare));
 CHECK(projected_prepare==k::result::ok);
 const auto projected_commit=g.commit(projected);
 if(projected_commit!=k::result::ok)fprintf(stderr,"C346 ORIGINAL legacy diagnostic step=projected_commit actual=%u name=%s expected=ok\n",unsigned(projected_commit),k::result_name(projected_commit));
 CHECK(projected_commit==k::result::ok);
 const auto absent_commit=g.commit(absent);
 if(absent_commit!=k::result::stale)fprintf(stderr,"C346 ORIGINAL legacy diagnostic step=absent_commit actual=%u name=%s expected=stale\n",unsigned(absent_commit),k::result_name(absent_commit));
 CHECK(absent_commit==k::result::stale);
 const auto view=g.effective(owner);CHECK(view.present);size_t calls{};CHECK(g.visit_effective(view.handle,count_only,&calls)!=k::result::ok&&!calls);
 state.publish=false;state.old_getter=false;k::delta misuse;const auto p=g.prepare(index,owner,misuse);CHECK((p==k::result::ok?g.commit(misuse):p)!=k::result::ok&&!state.visited&&!state.calls);
 state.null=true;k::delta null;const auto q=g.prepare(index,owner,null);CHECK((q==k::result::ok?g.commit(null):q)!=k::result::ok&&!state.visited&&!state.calls);
}
}
int main(){current_reader(1);current_reader(4);absence_and_legacy();puts("C346 ORIGINAL Core reader PASS; injected kernel inputs only");}
