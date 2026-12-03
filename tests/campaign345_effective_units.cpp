// Independent C345 Core ORIGINAL. Authored kernel inputs are explicitly injected;
// these are not C preprocessing/semantic authority or private producer fixtures.
#include <ckit/core.hpp>
#include <ckit/inspection.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
const char* phase="setup";
[[noreturn]] void failed(const char* x,int line){fprintf(stderr,"C345 Core original:%d %s phase=%s\n",line,x,phase);abort();}
#define CHECK(x) do{if(!(x))failed(#x,__LINE__);}while(false)
constexpr uint64_t frontier_key=1001,source_a_key=1002,source_b_key=1003,unit_a_key=1004,unit_b_key=1005,answer_key=1006;
constexpr uint64_t publisher_rule=2001,reader_rule=2002;
ckit::fact_value number(uint64_t x){ckit::fact_value v{};v.words[0]=x;return v;}
ckit::result frame(ckit::text_view t,const ckit::token*,size_t,ckit::span* out,size_t capacity,size_t& used,void*)noexcept{
  used=0;if(!t.size)return ckit::result::ok;if(!capacity)return ckit::result::exhausted;out[0]={0,t.size};used=1;return ckit::result::ok;
}
ckit::options options(size_t source_slots=3){
  ckit::options o{};o.mode=ckit::coarse_mode::commands;o.frame_source=frame;o.budget.source_bytes=128;o.budget.regions=8;o.budget.tokens=64;o.budget.facts=128;o.budget.rules=4;o.budget.work_steps=1000;o.budget.memory_bytes=4*1024*1024;
  o.budget.effective_tokens_per_region=8;o.budget.effective_spelling_bytes_per_region=32;o.budget.effective_source_slots=source_slots;o.budget.effective_source_bytes=32;return o;
}
struct packet {
  char a[8]{"one;"},b[8]{"two;"};ckit::spelling_source_input sources[2]{};ckit::effective_input_token tokens[2][2]{};ckit::effective_grammarlet_input grammar[2]{};ckit::effective_unit_input units[2]{};
  bool invalid_index{};size_t calls{};
  void restore(){memcpy(a,"one;",5);memcpy(b,"two;",5);}
};
ckit::fact_reference support(ckit::context& c,uint64_t key){ckit::fact_value value{};CHECK(c.require({},key,value));const auto f=c.owner().fact({},key);CHECK(f.present&&f.version);return {{},{},key,f.version};}
void publish(ckit::context& c,ckit::delta& d,void* opaque)noexcept{
  auto& p=*static_cast<packet*>(opaque);++p.calls;ckit::fact_value count{};if(!c.require({},frontier_key,count)){d.block();return;}
  CHECK(count.words[0]==1||count.words[0]==2);const auto n=size_t(count.words[0]);
  const auto sa=support(c,source_a_key),ua=support(c,unit_a_key);p.sources[0]={70,1,sa,{p.a,4}};
  ckit::fact_reference sb{},ub{};if(n==2){sb=support(c,source_b_key);ub=support(c,unit_b_key);p.sources[1]={10,1,sb,{p.b,4}};}
  for(size_t i=0;i<n;++i){p.tokens[i][0]={ckit::token_kind::identifier,{0,3},uint32_t(i),{0,3},{},uint64_t(101+i)};p.tokens[i][1]={ckit::token_kind::punctuation,{3,4},uint32_t(i),{3,4},{},uint64_t(201+i)};
    p.grammar[i]={0,2,__UINT32_MAX__,ckit::grammarlet_kind::region};p.units[i]={i?100u:900u,i?ub:ua,ckit::region_kind::declaration,p.tokens[i],2,{},4,&p.grammar[i],1};}
  if(p.invalid_index)p.tokens[0][0].source_index=uint32_t(n);
  // All arrays/bytes above are fixture-owned and remain unchanged THROUGH
  // graph.commit, including after this callback returns.
  d.publish_effective_units({p.sources,n,p.units,n,n==2});d.complete();
}
void read(ckit::context& c,ckit::delta& d,void*)noexcept{
  const auto r=c.subject();CHECK(r.input==ckit::input_domain::effective);const auto v=c.effective();if(!v.present){d.block();return;}
  CHECK(v.token_count==2);const auto key=r.unit_identity==900?unit_a_key:unit_b_key;CHECK(r.unit_identity==900||r.unit_identity==100);ckit::fact_value input{};
  if(!c.require({},key,input)){d.block();return;}const auto word=c.owner().effective_text(v.handle,0),punct=c.owner().effective_text(v.handle,1);
  CHECK(ckit::equal(word,ckit::literal(r.unit_identity==900?"one":"two"))&&ckit::equal(punct,ckit::literal(";")));
  auto out=number(word.size+input.words[0]);out.words[1]=r.unit_identity;CHECK(d.emit(answer_key,out));d.complete();
}
void settle(ckit::graph& g,size_t workers){for(unsigned i=0;i<16;++i){const auto r=g.run(workers);CHECK(r.status==ckit::result::ok&&!r.errors);if(!r.topology_changed)return;}CHECK(false);}
struct fixture {
  packet data{};ckit::graph graph;uint32_t pub{},reader{};ckit::region_handle root{};
  explicit fixture(size_t slots=3):graph(options(slots)){
    CHECK(graph.valid());CHECK(graph.add_rule({publisher_rule,publish,&data,ckit::kind_mask(ckit::region_kind::source_chunk)},&pub)==ckit::result::ok);
    CHECK(graph.add_rule({reader_rule,read,nullptr,ckit::kind_mask(ckit::region_kind::declaration)},&reader)==ckit::result::ok);
    CHECK(graph.set_source(ckit::literal("host;\n"))==ckit::result::ok&&graph.region_count()==1);root=graph.region(0).handle;CHECK(graph.inspect(root).kind==ckit::region_kind::source_chunk);
    set(frontier_key,1);set(source_a_key,10);set(source_b_key,20);set(unit_a_key,11);set(unit_b_key,22);
  }
  void set(uint64_t key,uint64_t value){CHECK(graph.publish_fact({},key,number(value),ckit::fact_domain::syntax)==ckit::result::ok);}
  void commit(){ckit::delta d;CHECK(graph.prepare(pub,root,d)==ckit::result::ok&&graph.commit(d)==ckit::result::ok);}
  ckit::region_handle unit(uint64_t identity)const{for(size_t i=0;i<graph.region_count();++i){const auto r=graph.region(i);if(r.input==ckit::input_domain::effective&&r.unit_identity==identity)return r.handle;}CHECK(false);return {};}
};
void dependency(ckit::graph const& g,ckit::region_handle owner,uint64_t key){
  struct rows {ckit::region_handle owner;uint64_t key,version;bool seen;} rows{owner,key,g.fact({},key).version,false};ckit::inspection_sink sink{};sink.user=&rows;
  sink.dependency=[](void* p,ckit::inspection_dependency const& e)noexcept{auto& x=*static_cast<struct rows*>(p);
    if(e.reader.kind==ckit::inspection_work_kind::ordinary&&e.reader.owner==x.owner&&e.reader.rule_key==reader_rule&&e.space==ckit::inspection_namespace::global&&e.key==x.key){CHECK(e.owner_alive&&e.current.present&&e.current.version==x.version);x.seen=true;}return true;};
  const auto r=g.inspect_live(sink,{});CHECK(r&&rows.seen);
}
void ownership_prefix_and_currentness(size_t workers){
  phase="owned backing and independent closed-unit prefix";fixture f{};auto& g=f.graph;f.commit();
  const auto stream=g.effective_stream(f.root);CHECK(stream.present&&stream.current&&!stream.complete&&stream.unit_count==1);
  const auto first=f.unit(900);const auto view=g.effective(first);CHECK(view.present&&view.byte_extent==4);const auto old_text=g.effective_text(view.handle,0);CHECK(ckit::equal(old_text,ckit::literal("one")));
  f.data.a[0]='?';f.data.sources[0].identity=999;f.data.tokens[0][0].kind=ckit::token_kind::quoted;
  CHECK(ckit::equal(g.effective_text(view.handle,0),ckit::literal("one")));settle(g,workers);CHECK(g.fact(first,answer_key).present&&g.fact(first,answer_key).value.words[0]==14);dependency(g,first,unit_a_key);
  const auto answered=g.fact(first,answer_key);const auto first_content=g.inspect(first).content_version;f.data.restore();
  ckit::delta stale;CHECK(g.prepare(f.pub,f.root,stale)==ckit::result::ok);f.set(frontier_key,2);CHECK(g.commit(stale)==ckit::result::stale);
  f.commit();settle(g,workers);const auto complete=g.effective_stream(f.root);CHECK(complete.present&&complete.current&&complete.complete&&complete.unit_count==2);
  CHECK(f.unit(900)==first&&g.inspect(first).content_version==first_content&&g.fact(first,answer_key).version==answered.version);
  CHECK(g.effective_text(g.effective(first).handle,0).data==old_text.data);
  size_t at{};const uint64_t order[]{900,100};for(size_t i=0;i<g.region_count();++i){const auto r=g.region(i);if(r.input==ckit::input_domain::effective){CHECK(at<2&&r.unit_identity==order[at]&&r.input_ordinal==at);++at;}}CHECK(at==2);
  const auto second=f.unit(100);CHECK(g.fact(second,answer_key).value.words[0]==25);const auto origin=g.effective_origin(g.effective(second).handle,0);CHECK(origin.source_backed&&origin.source_identity==10&&origin.source_revision==1&&origin.spelling.begin==0&&origin.spelling.end==3&&g.current(origin.support));
  phase="a real captured read changes before coordinator commit";
  ckit::delta observed;CHECK(g.prepare(f.reader,first,observed)==ckit::result::ok);const auto prior=g.fact({},unit_a_key);const ckit::fact_reference reference{{},{},unit_a_key,prior.version};CHECK(g.current(reference));
  f.set(unit_a_key,31);CHECK(!g.current(reference)&&g.commit(observed)==ckit::result::stale);f.commit();settle(g,workers);CHECK(g.fact(f.unit(900),answer_key).value.words[0]==34);dependency(g,f.unit(900),unit_a_key);
  phase="invalid descriptor stages before any publication/backing copy";
  f.data.invalid_index=true;CHECK(g.refresh(f.pub,f.root)==ckit::result::ok);ckit::delta invalid;CHECK(g.prepare(f.pub,f.root,invalid)==ckit::result::ok);const auto before=g.counters();const auto old_stream=g.effective_stream(f.root);
  CHECK(g.commit(invalid)==ckit::result::invalid_argument);const auto after=g.counters();const auto same_stream=g.effective_stream(f.root);
  CHECK(after.effective_source_resident==before.effective_source_resident&&after.effective_source_copy_bytes==before.effective_source_copy_bytes&&same_stream.version==old_stream.version&&same_stream.unit_count==old_stream.unit_count);
  f.data.invalid_index=false;f.commit();settle(g,workers);
  phase="root retirement withdraws unit handles and prepared writes";
  const auto retired=f.unit(900);const auto effective=g.effective(retired).handle;ckit::delta pending;CHECK(g.prepare(f.reader,retired,pending)==ckit::result::ok);
  CHECK(g.set_source(ckit::literal("replacement;\n"))==ckit::result::ok&&!g.contains(retired)&&!g.contains(effective)&&g.commit(pending)==ckit::result::stale);
  CHECK(g.counters().effective_source_resident==0);printf("C345 Core original workers=%zu ordered_units=2 copied_borrows=1 stale_reads=1 retired=1\n",workers);
}
void source_ceiling(){
  phase="explicit resident-source slot limit refuses without partial source list";
  fixture f{1};auto& g=f.graph;f.commit();settle(g,1);const auto first=f.unit(900);const auto text=g.effective_text(g.effective(first).handle,0);
  f.set(frontier_key,2);ckit::delta candidate;CHECK(g.prepare(f.pub,f.root,candidate)==ckit::result::ok);const auto before=g.counters();const auto stream=g.effective_stream(f.root);
  CHECK(g.commit(candidate)==ckit::result::exhausted);const auto after=g.counters();const auto current=g.effective_stream(f.root);
  CHECK(before.effective_source_resident==after.effective_source_resident&&after.effective_source_resident<=1&&before.effective_source_copy_bytes==after.effective_source_copy_bytes&&current.version==stream.version&&current.unit_count==stream.unit_count);
  CHECK(g.contains(first)&&g.effective_text(g.effective(first).handle,0).data==text.data&&ckit::equal(g.effective_text(g.effective(first).handle,0),ckit::literal("one")));
}
}
int main(){ownership_prefix_and_currentness(1);ownership_prefix_and_currentness(4);source_ceiling();puts("C345 Core ORIGINAL effective-unit publisher/readset/order/backing/currentness/source-limit PASS; injected kernel facts only");}
