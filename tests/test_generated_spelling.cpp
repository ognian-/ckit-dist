#include <ckit/core.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
#define CHECK(x) do{if(!(x)){fprintf(stderr,"generated_spelling:%d %s\n",__LINE__,#x);abort();}}while(false)
constexpr uint64_t raw_ready=101,projected=102,observed=103,kept=104,paired=105;
ckit::fact_value number(uint64_t n){ckit::fact_value v{};v.words[0]=n;return v;}
ckit::options options(size_t quota=5) {
  ckit::options o{};o.initial_candidates=7;o.budget.source_bytes=256;o.budget.regions=8;
  o.budget.tokens=64;o.budget.facts=64;o.budget.rules=3;o.budget.memory_bytes=2*1024*1024;
  o.budget.effective_tokens_per_region=5;o.budget.effective_spelling_bytes_per_region=quota;return o;
}
ckit::source_anchor anchor(ckit::graph const& g,ckit::region_handle h,size_t ordinal) {
  const auto r=g.inspect(h);const auto t=g.region_token(h,ordinal);
  return {h,{t.source.begin-r.source.begin,t.source.end-r.source.begin}};
}
struct fixture {
  ckit::region_handle origin{},use{},keep{};
  ckit::effective_token tokens[5]{};char bytes[8]{};char letter{'x'};
  unsigned fault{},keep_calls{};uint64_t value{1};bool omit{},raw_only{};
};
void raw_rule(ckit::context& c,ckit::delta& d,void* user) noexcept {
  auto& f=*static_cast<fixture*>(user);
  if(c.subject().handle==f.origin)CHECK(d.emit(raw_ready,number(ckit::key(c.bytes()))));
  if(c.subject().handle==f.keep){++f.keep_calls;CHECK(d.emit(kept,number(7)));}
  d.complete();
}
void project_rule(ckit::context& c,ckit::delta& d,void* user) noexcept {
  auto& f=*static_cast<fixture*>(user);if(c.subject().handle!=f.use){d.complete();return;}
  ckit::fact_value input{};if(!c.require(f.origin,raw_ready,input)){d.block();return;}
  CHECK(d.emit(projected,number(f.value),ckit::fact_domain::syntax));
  if(f.omit){d.complete();return;}
  if(f.raw_only) {
    for(size_t i=0;i<4;++i){const auto a=anchor(c.owner(),f.use,i);f.tokens[i]={c.owner().region_token(f.use,i).kind,a.source,a};}
    d.project(f.tokens,4);d.complete();return;
  }
  const char bytes[]{'(','"',f.letter,'"',')'};memcpy(f.bytes,bytes,5);
  const auto use=anchor(c.owner(),f.use,0),origin=anchor(c.owner(),f.origin,0);
  f.tokens[0]={ckit::token_kind::identifier,use.source,use};
  f.tokens[1]={ckit::token_kind::punctuation,use.source,origin,{0,1}};
  f.tokens[2]={ckit::token_kind::quoted,use.source,origin,{1,4}};
  f.tokens[3]={ckit::token_kind::punctuation,use.source,origin,{4,5}};
  const auto semicolon=anchor(c.owner(),f.use,3);
  f.tokens[4]={ckit::token_kind::punctuation,semicolon.source,semicolon};
  size_t count=5;
  if(f.fault==1)f.tokens[2].generated={4,1};
  if(f.fault==2)f.tokens[2].generated={1,6};
  if(f.fault==3)f.tokens[2].generated={2,2};
  if(f.fault==4)f.tokens[2].spelling.source={0,0};
  if(f.fault==5)f.tokens[1].generated={0,2};
  if(f.fault==6)f.bytes[0]=')';
  if(f.fault==7){f.bytes[5]='!';count=6;}
  if(f.fault)CHECK(d.emit(paired,number(99)));
  d.project(f.tokens,5,{f.bytes,count});d.complete();
}
void read_rule(ckit::context& c,ckit::delta& d,void* user) noexcept {
  auto& f=*static_cast<fixture*>(user);if(c.subject().handle!=f.use){d.complete();return;}
  ckit::fact_value input{};if(!c.require(f.use,projected,input)){d.block();return;}
  const auto p=c.effective();if(!p.present){d.block();return;}
  CHECK(p.token_count==4||p.token_count==5);
  CHECK(ckit::equal(c.owner().effective_text(p.handle,0),ckit::literal("use")));
  CHECK(ckit::equal(c.owner().effective_text(p.handle,1),ckit::literal("(")));
  const auto group=c.owner().effective_grammarlet(p.handle,1);
  CHECK(p.grammarlet_count==2&&group.kind==ckit::grammarlet_kind::parentheses&&group.closed&&group.first_token==1);
  uint64_t value{};
  if(p.token_count==5){const auto text=c.owner().effective_text(p.handle,2);CHECK(text.size==3&&text.data[0]=='"'&&text.data[2]=='"');value=uint8_t(text.data[1]);}
  CHECK(d.emit(observed,number(value)));d.complete();
}
void install(ckit::graph& g,fixture& f,uint32_t (&rules)[3]) {
  CHECK(g.add_rule({101,raw_rule,&f},rules)==ckit::result::ok);
  CHECK(g.add_rule({102,project_rule,&f},rules+1)==ckit::result::ok);
  CHECK(g.add_rule({103,read_rule,&f},rules+2)==ckit::result::ok);
  CHECK(g.set_source(ckit::literal("origin;use();keep;"))==ckit::result::ok&&g.region_count()==3);
  f.origin=g.region(0).handle;f.use=g.region(1).handle;f.keep=g.region(2).handle;
}
void commit(ckit::graph& g,uint32_t rule,ckit::region_handle owner) {
  ckit::delta d;CHECK(g.prepare(rule,owner,d)==ckit::result::ok&&g.commit(d)==ckit::result::ok);
}
void owned_bytes_identity_and_atomic_preflight(size_t workers) {
  fixture f{};ckit::graph g{options()};uint32_t rules[3]{};install(g,f,rules);
  CHECK(g.run(workers).status==ckit::result::ok);const auto first=g.effective(f.use).handle;
  const auto keep=g.fact(f.keep,kept);const auto keep_calls=f.keep_calls;
  CHECK(g.fact(f.use,observed).value.words[0]=='x');
  memset(f.bytes,'?',sizeof f.bytes);memset(f.tokens,0,sizeof f.tokens);
  CHECK(ckit::equal(g.effective_text(first,2),ckit::literal("\"x\"")));
  const auto token=g.effective_token_at(first,2);
  CHECK(token.generated.begin==1&&token.generated.end==4&&token.spelling.owner==f.origin);
  const auto ready=g.fact(f.use,projected);ckit::delta old_reader;
  CHECK(g.prepare(rules[2],f.use,old_reader)==ckit::result::ok);
  f.letter='y';commit(g,rules[1],f.use);const auto second=g.effective(f.use).handle;
  CHECK(second!=first&&!g.contains(first)&&g.fact(f.use,projected).version==ready.version);
  CHECK(g.commit(old_reader)==ckit::result::stale&&g.run(workers).status==ckit::result::ok);
  CHECK(g.fact(f.use,observed).value.words[0]=='y');
  const auto seen=g.fact(f.use,observed);const auto before=g.counters();
  for(unsigned fault=1;fault<=7;++fault) {
    f.fault=fault;f.value=2;ckit::delta d;
    CHECK(g.prepare(rules[1],f.use,d)==ckit::result::ok);
    CHECK(g.commit(d)==(fault==7?ckit::result::exhausted:ckit::result::invalid_argument));
    CHECK(g.effective(f.use).handle==second&&g.fact(f.use,projected).version==ready.version&&
      g.fact(f.use,observed).version==seen.version&&!g.fact(f.use,paired).present&&
      g.counters().committed==before.committed);
    CHECK(ckit::equal(g.effective_text(second,2),ckit::literal("\"y\"")));
  }
  f.fault=0;f.value=1;commit(g,rules[1],f.use);CHECK(g.effective(f.use).handle==second);
  CHECK(g.fact(f.keep,kept).version==keep.version&&f.keep_calls==keep_calls);
}
void omission_refresh_raw_origin_and_owner_retirement(size_t workers) {
  fixture f{};ckit::graph g{options()};uint32_t rules[3]{};install(g,f,rules);
  CHECK(g.run(workers).status==ckit::result::ok);auto old=g.effective(f.use).handle;
  ckit::delta pending;CHECK(g.prepare(rules[2],f.use,pending)==ckit::result::ok);
  f.omit=true;commit(g,rules[1],f.use);
  CHECK(!g.effective(f.use).present&&!g.contains(old)&&!g.fact(f.use,observed).present&&
    g.effective_text(old,2).size==0&&g.fact(f.use,projected).present&&g.commit(pending)==ckit::result::stale);
  f.omit=false;commit(g,rules[1],f.use);CHECK(g.run(workers).status==ckit::result::ok);
  old=g.effective(f.use).handle;
  CHECK(g.refresh(rules[1],f.use)==ckit::result::ok&&!g.effective(f.use).present&&!g.contains(old));
  CHECK(g.run(workers).status==ckit::result::ok);old=g.effective(f.use).handle;
  const auto keep=g.fact(f.keep,kept);const auto keep_calls=f.keep_calls;
  ckit::delta raw_pending;CHECK(g.prepare(rules[1],f.use,raw_pending)==ckit::result::ok);
  CHECK(g.invalidate(f.origin)==ckit::result::ok&&!g.effective(f.use).present&&!g.contains(old));
  CHECK(g.commit(raw_pending)==ckit::result::stale&&g.run(workers).status==ckit::result::ok);
  old=g.effective(f.use).handle;const auto origin=f.origin;
  CHECK(g.replace(0,6,ckit::literal("changed"))==ckit::result::ok&&!g.contains(origin)&&
    !g.effective(f.use).present&&!g.contains(old));
  f.origin=g.region(0).handle;CHECK(g.run(workers).status==ckit::result::ok);
  CHECK(g.fact(f.keep,kept).version==keep.version&&f.keep_calls==keep_calls);
  old=g.effective(f.use).handle;const auto retired=f.use;
  const auto use_token=g.region_token(f.use,0);
  CHECK(g.replace(use_token.source.begin,3,ckit::literal("new"))==ckit::result::ok&&!g.contains(retired)&&!g.contains(old));
}
void zero_quota_keeps_raw_projection_and_stages_generated_exhaustion() {
  CHECK(ckit::limits{}.effective_spelling_bytes_per_region==0);
  fixture f{};f.raw_only=true;ckit::graph g{options(0)};uint32_t rules[3]{};install(g,f,rules);
  CHECK(g.run(1).status==ckit::result::ok);const auto old=g.effective(f.use).handle;
  const auto ready=g.fact(f.use,projected);CHECK(g.effective(f.use).token_count==4);
  f.raw_only=false;f.value=2;ckit::delta d;CHECK(g.prepare(rules[1],f.use,d)==ckit::result::ok);
  CHECK(g.commit(d)==ckit::result::exhausted&&g.effective(f.use).handle==old&&g.fact(f.use,projected).version==ready.version);
}
}
int main() {
  const size_t worker_counts[]{1,4};
  for(auto workers:worker_counts) {
    owned_bytes_identity_and_atomic_preflight(workers);
    omission_refresh_raw_origin_and_owner_retirement(workers);
  }
  zero_quota_keeps_raw_projection_and_stages_generated_exhaustion();
  puts("generated_spelling: copied bytes/descriptors, byte-only identity, punctuation, quota and atomic ranges, stale reads/origins/owners and default RAW projection: PASS");
}
