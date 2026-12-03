#include <ckit/core.hpp>
#include <stdio.h>
#include <stdlib.h>

namespace {
#define CHECK(x) do {if(!(x)){fprintf(stderr,"test_refresh:%d: %s\n",__LINE__,#x);abort();}}while(false)
constexpr uint64_t first=11,second=12,derived=13,independent=14,external=15;
ckit::fact_value number(uint64_t n) noexcept {ckit::fact_value v{};v.words[0]=n;return v;}
ckit::options options() noexcept {
  ckit::options o{};o.initial_candidates=7;o.budget.source_bytes=256;
  o.budget.regions=8;o.budget.tokens=64;o.budget.facts=32;o.budget.rules=4;
  o.budget.memory_bytes=1024*1024;return o;
}
void commit(ckit::graph& g,uint32_t rule,ckit::region_handle h) noexcept {
  ckit::delta d;CHECK(g.prepare(rule,h,d)==ckit::result::ok);CHECK(g.commit(d)==ckit::result::ok);
}
void settle(ckit::graph& g) noexcept {
  for(unsigned i=0;i<8;++i){const auto r=g.run(1);CHECK(r.status==ckit::result::ok);if(!r.topology_changed)return;}
  CHECK(false);
}
void unused(ckit::context&,ckit::delta& d,void*) noexcept {d.complete();}
struct pair_fixture {uint64_t value{7},writes{},reads{},others{};bool omit{},fail{};};
void write_pair(ckit::context&,ckit::delta& d,void* user) noexcept {
  auto& f=*static_cast<pair_fixture*>(user);++f.writes;
  if(f.fail){d.fail("fixture context rejected");return;}
  d.narrow(3);CHECK(d.narrow_grammarlet(0,3));
  CHECK(d.emit(first,number(f.value)));
  if(!f.omit)CHECK(d.emit(second,number(f.value+1)));
  d.complete();
}
void read_pair(ckit::context& c,ckit::delta& d,void* user) noexcept {
  ++static_cast<pair_fixture*>(user)->reads;ckit::fact_value a{},b{};
  if(!c.require(c.subject().handle,first,a)||!c.require(c.subject().handle,second,b))return;
  CHECK(d.emit(derived,number(a.words[0]+b.words[0])));d.narrow(1);
  CHECK(d.narrow_grammarlet(0,1));d.complete();
}
void unrelated(ckit::context&,ckit::delta& d,void* user) noexcept {
  ++static_cast<pair_fixture*>(user)->others;CHECK(d.emit(independent,number(99)));d.complete();
}
void facts_tickets_candidates_and_invalid_inputs() noexcept {
  pair_fixture f{};ckit::graph g{options()};uint32_t writer{},reader{},other{},inapplicable{};
  CHECK(g.add_rule({101,write_pair,&f},&writer)==ckit::result::ok);
  CHECK(g.add_rule({102,read_pair,&f},&reader)==ckit::result::ok);
  CHECK(g.add_rule({103,unrelated,&f},&other)==ckit::result::ok);
  CHECK(g.add_rule({104,unused,nullptr,ckit::kind_mask(ckit::region_kind::block)},&inapplicable)==ckit::result::ok);
  CHECK(g.set_source(ckit::literal("unit;"))==ckit::result::ok);
  const auto h=g.region(0).handle;CHECK(g.publish_fact({},external,number(88))==ckit::result::ok);
  settle(g);CHECK(g.fact(h,derived).value.words[0]==15);
  const auto revision=g.source_revision(),content=g.inspect(h).content_version;
  const auto stable=g.fact(h,independent),input=g.fact({},external);
  CHECK(stable.present&&input.present);
  const auto other_calls=f.others,invalidated=g.counters().invalidated_regions;
  CHECK(g.inspect(h).candidates==1&&g.grammarlet(h,0).candidates==1);

  // Legacy enqueue keeps published artifacts present until the callback runs.
  const auto prior=g.fact(h,first);const auto old_reads=f.reads;
  CHECK(g.enqueue(writer,h)==ckit::result::ok&&g.fact(h,first).version==prior.version);
  settle(g);CHECK(g.fact(h,first).version==prior.version&&f.reads==old_reads);

  // Invalid refresh must not consume a prepared ticket or mutate any artifacts.
  ckit::delta valid;CHECK(g.prepare(writer,h,valid)==ckit::result::ok);
  CHECK(g.refresh(99,h)==ckit::result::invalid_argument);
  CHECK(g.refresh(inapplicable,h)==ckit::result::invalid_argument);
  CHECK(g.refresh(writer,{h.slot,h.generation+1})==ckit::result::invalid_handle);
  CHECK(g.refresh(writer,{})==ckit::result::invalid_handle);
  CHECK(g.fact(h,first).version==prior.version&&g.inspect(h).candidates==1);
  CHECK(g.commit(valid)==ckit::result::ok);

  ckit::delta stale_writer,stale_reader;
  CHECK(g.prepare(writer,h,stale_writer)==ckit::result::ok);
  CHECK(g.prepare(reader,h,stale_reader)==ckit::result::ok);
  const auto before=f.writes;f.omit=true;
  CHECK(g.refresh(writer,h)==ckit::result::ok);
  CHECK(!g.fact(h,first).present&&!g.fact(h,second).present&&!g.fact(h,derived).present);
  CHECK(g.inspect(h).state==ckit::availability::pending&&g.inspect(h).candidates==7);
  CHECK(g.grammarlet(h,0).candidates==7);
  CHECK(g.fact(h,independent).version==stable.version&&g.fact({},external).version==input.version);
  CHECK(g.commit(stale_writer)==ckit::result::stale&&g.commit(stale_reader)==ckit::result::stale);
  CHECK(g.refresh(writer,h)==ckit::result::ok); // one queued callback, not two
  settle(g);CHECK(f.writes==before+1&&g.fact(h,first).value.words[0]==7);
  CHECK(!g.fact(h,second).present&&!g.fact(h,derived).present);
  f.omit=false;f.value=20;CHECK(g.refresh(writer,h)==ckit::result::ok);
  settle(g);CHECK(g.fact(h,derived).value.words[0]==41);
  CHECK(f.others==other_calls&&g.fact(h,independent).version==stable.version);
  CHECK(g.source_revision()==revision&&g.inspect(h).content_version==content);
  CHECK(g.counters().invalidated_regions==invalidated&&ckit::equal(g.source(),ckit::literal("unit;")));

  // Failure diagnostics and masks belong to the refreshed producer too.
  f.fail=true;CHECK(g.refresh(writer,h)==ckit::result::ok);commit(g,writer,h);
  CHECK(g.inspect(h).state==ckit::availability::error&&g.region_diagnostic(h).message[0]);
  f.fail=false;CHECK(g.refresh(writer,h)==ckit::result::ok);
  CHECK(g.inspect(h).state==ckit::availability::pending&&!g.region_diagnostic(h).message[0]);
  CHECK(g.inspect(h).candidates==7);settle(g);CHECK(g.fact(h,derived).value.words[0]==41);
}

struct projection_fixture {ckit::effective_token tokens[4]{};};
void project(ckit::context& c,ckit::delta& d,void* user) noexcept {
  auto& f=*static_cast<projection_fixture*>(user);CHECK(c.token_count()<=4);
  const auto subject=c.subject();
  for(size_t i=0;i<c.token_count();++i){const auto t=c.token_at(i);
    const ckit::span local{t.source.begin-subject.source.begin,t.source.end-subject.source.begin};
    f.tokens[i]={t.kind,local,{subject.handle,local}};
  }
  d.project(f.tokens,c.token_count());CHECK(d.emit(first,number(1)));d.complete();
}
void projected_reader(ckit::context& c,ckit::delta& d,void*) noexcept {
  ckit::fact_value v{};if(!c.require(c.subject().handle,first,v))return;
  const auto p=c.effective();if(!p.present){d.block();return;}
  CHECK(d.narrow_effective_grammarlet({p.handle,0},1));
  CHECK(d.emit(derived,number(p.token_count)));d.complete();
}
void effective_projection_retirement() noexcept {
  auto o=options();o.budget.effective_tokens_per_region=4;ckit::graph g{o};projection_fixture f{};
  uint32_t writer{},reader{};CHECK(g.add_rule({201,project,&f},&writer)==ckit::result::ok);
  CHECK(g.add_rule({202,projected_reader},&reader)==ckit::result::ok);
  CHECK(g.set_source(ckit::literal("unit;"))==ckit::result::ok);settle(g);
  const auto h=g.region(0).handle;const auto old=g.effective(h).handle;
  const auto revision=g.source_revision(),content=g.inspect(h).content_version;
  CHECK(old&&g.fact(h,derived).value.words[0]==2&&g.effective_grammarlet(old,0).candidates==1);
  ckit::delta pending;CHECK(g.prepare(reader,h,pending)==ckit::result::ok);
  CHECK(g.refresh(writer,h)==ckit::result::ok);
  CHECK(!g.effective(h).present&&!g.contains(old)&&!g.fact(h,derived).present);
  CHECK(g.effective(h).handle.version>old.version&&g.commit(pending)==ckit::result::stale);
  settle(g);const auto now=g.effective(h).handle;
  CHECK(now&&now!=old&&g.fact(h,derived).value.words[0]==2);
  CHECK(ckit::equal(g.effective_text(now,0),ckit::literal("unit")));
  CHECK(g.effective_grammarlet(now,0).candidates==1);
  CHECK(g.source_revision()==revision&&g.inspect(h).content_version==content);
}

ckit::result frame(ckit::text_view text,ckit::token const*,size_t,
                   ckit::span* out,size_t capacity,size_t& used,void*) noexcept {
  if(!capacity)return ckit::result::exhausted;
  out[0]={0,text.size};used=1;return ckit::result::ok;
}
struct visibility_fixture {bool selected{true};};
void select(ckit::context&,ckit::delta& d,void* user) noexcept {
  const bool selected=static_cast<visibility_fixture*>(user)->selected;
  d.carve_source(selected);CHECK(d.emit(first,number(selected)));d.complete();
}
void child(ckit::context& c,ckit::delta& d,void*) noexcept {
  ckit::fact_value v{};CHECK(c.subject().parent);
  if(!c.require(c.subject().parent,first,v))return;
  CHECK(v.words[0]==1);CHECK(d.emit(derived,number(22)));d.complete();
}
ckit::region_handle find_child(ckit::graph const& g,ckit::region_handle parent) noexcept {
  for(size_t i=0;i<g.region_count();++i)if(g.region(i).parent==parent)return g.region(i).handle;
  return {};
}
void selected_visibility_retirement() noexcept {
  auto o=options();o.mode=ckit::coarse_mode::c_units;o.frame_source=frame;
  ckit::graph g{o};visibility_fixture f{};uint32_t writer{},reader{};
  CHECK(g.add_rule({301,select,&f,ckit::kind_mask(ckit::region_kind::source_chunk)},&writer)==ckit::result::ok);
  CHECK(g.add_rule({302,child,nullptr,~ckit::kind_mask(ckit::region_kind::source_chunk)},&reader)==ckit::result::ok);
  CHECK(g.set_source(ckit::literal("child;"))==ckit::result::ok);
  const auto parent=g.region(0).handle;settle(g);const auto old=find_child(g,parent);
  CHECK(old&&g.fact(old,derived).value.words[0]==22&&g.source_visibility(parent).child_count==1);
  const auto visible=g.source_visibility(parent);const auto revision=g.source_revision();
  const auto content=g.inspect(parent).content_version,topology=g.topology_revision();
  ckit::delta pending;CHECK(g.prepare(reader,old,pending)==ckit::result::ok);
  f.selected=false;CHECK(g.refresh(writer,parent)==ckit::result::ok);
  CHECK(!g.source_visibility(parent).present&&!g.contains(old)&&!g.fact(old,derived).present);
  CHECK(g.source_visibility(parent).version>visible.version&&g.topology_revision()>topology);
  CHECK(g.commit(pending)==ckit::result::stale);
  settle(g);CHECK(g.source_visibility(parent).present&&!g.source_visibility(parent).selected);
  CHECK(!find_child(g,parent)&&g.source_visibility(parent).child_count==0);
  f.selected=true;CHECK(g.refresh(writer,parent)==ckit::result::ok);settle(g);
  const auto now=find_child(g,parent);CHECK(now&&now!=old&&g.fact(now,derived).value.words[0]==22);
  CHECK(g.source_revision()==revision&&g.inspect(parent).content_version==content);
}
}
int main(){facts_tickets_candidates_and_invalid_inputs();effective_projection_retirement();selected_visibility_retirement();
  puts("refresh_multioutput_stale_tickets_dedup_identity_projection_visibility=checked");}
