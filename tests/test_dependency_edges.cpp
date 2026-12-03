#include <ckit/core.hpp>
#include <stdio.h>
#include <stdlib.h>

// Published inputs exercise the generic dependency kernel.
namespace {
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"dependency_edges:%d: %s\n",__LINE__,#x); abort(); } } while(false)
constexpr uint64_t input_base=0xfedcba9800000100ULL;
constexpr uint64_t projection_key=0x1234567800000001ULL;
constexpr uint64_t result_key=0x1234567800000002ULL;
constexpr uint64_t support_key=0x1234567800000003ULL;
constexpr uint64_t extra_key=0x1234567800000004ULL;
ckit::fact_value number(uint64_t n) noexcept { ckit::fact_value v{};v.words[0]=n;return v; }
ckit::options small_options() noexcept {
  ckit::options o{};o.initial_candidates=7;o.budget.source_bytes=512;
  o.budget.regions=4;o.budget.tokens=128;o.budget.facts=128;o.budget.rules=4;
  o.budget.memory_bytes=4*1024*1024;o.budget.effective_tokens_per_region=32;
  o.budget.nested_work_items=8;o.budget.work_steps=100000;return o;
}
void settle(ckit::graph& g,size_t workers=1) noexcept {
  for(unsigned i=0;i<16;++i) {const auto r=g.run(workers);CHECK(r.status==ckit::result::ok);if(!r.topology_changed)return;}
  CHECK(false);
}
struct projection_state { ckit::effective_token tokens[4][32]{}; };
void project(ckit::context& c,ckit::delta& d,void* user) noexcept {
  auto& p=*static_cast<projection_state*>(user);const auto h=c.subject();
  CHECK(h.handle.slot<4&&c.token_count()<=32);
  for(size_t i=0;i<c.token_count();++i) {
    const auto t=c.token_at(i);const ckit::span local{t.source.begin-h.source.begin,t.source.end-h.source.begin};
    p.tokens[h.handle.slot][i]={t.kind,local,{h.handle,local}};
  }
  d.project(p.tokens[h.handle.slot],c.token_count());CHECK(d.emit(projection_key,number(1)));d.complete();
}
ckit::effective_grammarlet_handle target(ckit::graph const& g,ckit::region_handle h) noexcept {
  const auto p=g.effective(h);CHECK(p.present&&p.grammarlet_count);return {p.handle,0};
}
void install(ckit::graph& g,projection_state& p,uint32_t& projector,ckit::text_view source) noexcept {
  CHECK(g.valid());CHECK(g.add_rule({1,project,&p},&projector)==ckit::result::ok);
  CHECK(g.set_source(source)==ckit::result::ok);settle(g);
}
ckit::nested_work_handle bind(ckit::graph& g,ckit::effective_grammarlet_handle t,
    uint32_t selector,ckit::refiner apply,void* user) noexcept {
  ckit::nested_work_handle h{};
  CHECK(g.bind_nested({2,apply,user,ckit::nested_isolation::private_staging},{t,selector},h)==ckit::result::ok&&h);
  return h;
}
void commit(ckit::graph& g,uint32_t r,ckit::region_handle h) noexcept {
  ckit::delta d;CHECK(g.prepare(r,h,d)==ckit::result::ok);CHECK(g.commit(d)==ckit::result::ok);
}
void commit(ckit::graph& g,ckit::nested_work_handle h) noexcept {
  ckit::nested_delta d;CHECK(g.prepare(h,d)==ckit::result::ok);CHECK(g.commit(d)==ckit::result::ok);
}
struct literal_rule { uint64_t key{},value{},calls{}; };
void literal(ckit::context&,ckit::delta& d,void* user) noexcept {
  auto& s=*static_cast<literal_rule*>(user);++s.calls;CHECK(d.emit(s.key,number(s.value)));d.complete();
}
void selector_value(ckit::context& c,ckit::delta& d,void*) noexcept {
  CHECK(d.emit(result_key,number(uint64_t(c.nested_subject().selector)+1)));d.complete();
}
void eleven_rules_and_every_nested_slot_in_bounded_arena() noexcept {
  ckit::options o{};o.budget.rules=11;o.budget.memory_bytes=32*1024*1024;
  // The projector uses source spelling, so it needs no generated-spelling bank.
  o.budget.effective_tokens_per_region=256;
  o.budget.nested_work_items=2304;
  CHECK(o.budget.source_bytes==256*1024&&o.budget.regions==256&&o.budget.tokens==32768&&o.budget.facts==4096);
  ckit::graph g{o};CHECK(g.valid());projection_state p{};uint32_t projector{};
  CHECK(g.add_rule({1,project,&p},&projector)==ckit::result::ok);
  literal_rule rules[10]{};
  for(unsigned i=0;i<10;++i) {
    rules[i]={0x7654321000000100ULL+i,100+i,0};uint32_t index=99;
    CHECK(g.add_rule({100+i,literal,&rules[i]},&index)==ckit::result::ok&&index==i+1);
  }
  uint32_t untouched=99;
  CHECK(g.add_rule({999,literal,&rules[0]},&untouched)==ckit::result::exhausted&&untouched==99);
  CHECK(g.set_source(ckit::literal("unit;"))==ckit::result::ok&&g.region_count()==1);settle(g);
  const auto owner=g.region(0).handle;const auto t=target(g,owner);
  for(unsigned i=0;i<10;++i)CHECK(rules[i].calls&&g.fact(owner,rules[i].key).value.words[0]==100+i);
  ckit::nested_work_handle handles[2304]{};bool seen[2304]{};
  for(uint32_t i=0;i<2304;++i) {
    handles[i]=bind(g,t,i,selector_value,nullptr);
    CHECK(handles[i].slot<2304&&!seen[handles[i].slot]);seen[handles[i].slot]=true;
  }
  CHECK(seen[0]&&seen[2303]&&g.counters().nested_work_live==2304);
  ckit::nested_work_handle sentinel{12345,67890};
  CHECK(g.bind_nested({2,selector_value,nullptr,ckit::nested_isolation::private_staging},
        {t,2304},sentinel)==ckit::result::exhausted&&sentinel.slot==12345&&sentinel.generation==67890);
  settle(g);
  for(uint32_t i=0;i<2304;++i)CHECK(g.contains(handles[i])&&g.fact(handles[i],result_key).value.words[0]==uint64_t(i)+1);
  const auto old=handles[2303];ckit::nested_delta saved;
  CHECK(g.prepare(old,saved)==ckit::result::ok);CHECK(g.retire(old)==ckit::result::ok);
  CHECK(!g.contains(old)&&!g.fact(old,result_key).present&&g.commit(saved)==ckit::result::stale);
  const auto replacement=bind(g,t,2304,selector_value,nullptr);
  CHECK(replacement.slot==old.slot&&replacement.generation!=old.generation);
  settle(g);CHECK(g.fact(replacement,result_key).value.words[0]==2305&&!g.fact(old,result_key).present);
  const auto s=g.counters();CHECK(s.nested_work_live==2304&&s.reserved_bytes<=32*1024*1024);
  printf("capacity rules=11 nested=2304 highest_slot=2303 live=%zu reserved=%zu peak=%zu owner=%zu\n",
         s.live_bytes,s.reserved_bytes,s.peak_bytes,s.owner_bytes);
}

struct producer_state { uint64_t values[8]{17,18,19,20,21,22,23,24};uint64_t calls{};bool forbidden{},omit{},reject{}; };
void produce(ckit::context&,ckit::delta& d,void* user) noexcept {
  auto& s=*static_cast<producer_state*>(user);CHECK(!s.forbidden);++s.calls;
  if(s.reject){d.fail("literal producer rejection");return;}
  for(unsigned i=0;i<8;++i)if(!s.omit||i!=7)CHECK(d.emit(input_base+i,number(s.values[i])));
  d.complete();
}
enum class input_kind { ordinary,nested };
struct input { input_kind kind{};ckit::region_handle owner{};ckit::nested_work_handle nested{};uint64_t key{}; };
struct reader_state {
  input reads[25]{};size_t count{};uint64_t calls{},empty_value{42};
  ckit::region_handle subject{};bool enabled{},repeat{},extra{};
};
ckit::fact_view read(ckit::context& c,input const& i) noexcept {
  return i.kind==input_kind::nested?c.read(i.nested,i.key):c.read(i.owner,i.key);
}
void consume(ckit::context& c,ckit::delta& d,void* user) noexcept {
  auto& s=*static_cast<reader_state*>(user);
  if(!s.enabled||c.subject().handle!=s.subject){d.block();return;}
  ++s.calls;uint64_t sum=s.count?0:s.empty_value,missing=0;
  for(size_t i=0;i<s.count;++i){const auto v=read(c,s.reads[i]);if(v.present)sum+=v.value.words[0];else ++missing;}
  if(s.repeat)for(size_t i=0;i<s.count;++i)(void)read(c,s.reads[i]);
  CHECK(d.emit(support_key,number(missing)));
  if(missing){d.block();return;}
  CHECK(d.emit(result_key,number(sum)));if(s.extra)CHECK(d.emit(extra_key,number(99)));d.complete();
}
void full_inputs(reader_state& s,ckit::region_handle owner,ckit::nested_work_handle producer) noexcept {
  s.subject=owner;s.enabled=true;s.repeat=true;s.count=24;
  for(unsigned i=0;i<8;++i) {
    s.reads[i]={input_kind::ordinary,{}, {},input_base+i};
    s.reads[8+i]={input_kind::ordinary,owner,{},input_base+i};
    s.reads[16+i]={input_kind::nested,{},producer,input_base+i};
  }
}
void read_exhaustion(ckit::graph& g,uint32_t r,ckit::region_handle owner) noexcept {
  ckit::delta d;const auto p=g.prepare(r,owner,d);
  if(p==ckit::result::ok)CHECK(g.commit(d)==ckit::result::exhausted);else CHECK(p==ckit::result::exhausted);
}
void read_exhaustion(ckit::graph& g,ckit::nested_work_handle h) noexcept {
  ckit::nested_delta d;const auto p=g.prepare(h,d);
  if(p==ckit::result::ok)CHECK(g.commit(d)==ckit::result::exhausted);else CHECK(p==ckit::result::exhausted);
}
void twenty_four_reads_saved_deltas_shrink_and_omission(size_t workers) noexcept {
  ckit::graph g{small_options()};projection_state p{};uint32_t projector{};install(g,p,projector,ckit::literal("unit;"));
  const auto owner=g.region(0).handle;producer_state source{};
  const auto producer=bind(g,target(g,owner),0,produce,&source);
  for(unsigned i=0;i<8;++i) {
    CHECK(g.publish_fact({},input_base+i,number(i+1))==ckit::result::ok);
    CHECK(g.publish_fact(owner,input_base+i,number(i+9))==ckit::result::ok);
  }
  reader_state ordinary{},nested{};full_inputs(ordinary,owner,producer);full_inputs(nested,owner,producer);
  uint32_t rule{};CHECK(g.add_rule({3,consume,&ordinary},&rule)==ckit::result::ok);
  const auto child=bind(g,target(g,owner),1,consume,&nested);settle(g,workers);
  CHECK(g.fact(owner,result_key).value.words[0]==300&&g.fact(child,result_key).value.words[0]==300);
  // Save by value, discard original storage, commit each public delta kind.
  ckit::delta first;CHECK(g.prepare(rule,owner,first)==ckit::result::ok);auto copied=first;first=ckit::delta{};
  CHECK(g.commit(copied)==ckit::result::ok&&g.commit(copied)==ckit::result::duplicate);
  ckit::nested_delta nfirst;CHECK(g.prepare(child,nfirst)==ckit::result::ok);auto ncopied=nfirst;nfirst=ckit::nested_delta{};
  CHECK(g.commit(ncopied)==ckit::result::ok&&g.commit(ncopied)==ckit::result::duplicate);
  const auto kept=g.fact(owner,result_key),nkept=g.fact(child,result_key);
  ordinary.count=nested.count=25;
  ordinary.reads[24]=nested.reads[24]={input_kind::ordinary,{}, {},input_base+8};
  CHECK(g.publish_fact({},input_base+8,number(25))==ckit::result::ok);
  read_exhaustion(g,rule,owner);read_exhaustion(g,child);
  CHECK(g.fact(owner,result_key).version==kept.version&&g.fact(child,result_key).version==nkept.version);
  ordinary.count=nested.count=24;
  ckit::delta old;ckit::nested_delta nold;
  CHECK(g.prepare(rule,owner,old)==ckit::result::ok&&g.prepare(child,nold)==ckit::result::ok);
  CHECK(g.publish_fact({},input_base,number(0))==ckit::result::ok);
  CHECK(g.commit(old)==ckit::result::stale&&g.commit(nold)==ckit::result::stale);
  settle(g,workers);CHECK(g.fact(owner,result_key).value.words[0]==299&&g.fact(child,result_key).value.words[0]==299);
  CHECK(g.prepare(rule,owner,old)==ckit::result::ok&&g.prepare(child,nold)==ckit::result::ok);
  source.values[7]=25;CHECK(g.refresh(producer)==ckit::result::ok);
  CHECK(g.commit(old)==ckit::result::stale&&g.commit(nold)==ckit::result::stale);
  settle(g,workers);CHECK(g.fact(owner,result_key).value.words[0]==300&&g.fact(child,result_key).value.words[0]==300);
  // Missing slot0 is still captured alongside slot23; blocked progress is current.
  CHECK(g.erase_fact({},input_base)==ckit::result::ok);settle(g,workers);
  CHECK(!g.fact(owner,result_key).present&&!g.fact(child,result_key).present);
  CHECK(g.fact(owner,support_key).value.words[0]==1&&g.fact(child,support_key).value.words[0]==1);
  CHECK(g.inspect(child).state==ckit::availability::blocked);
  CHECK(g.prepare(rule,owner,old)==ckit::result::ok&&g.prepare(child,nold)==ckit::result::ok);
  CHECK(g.publish_fact({},input_base,number(0))==ckit::result::ok);
  CHECK(g.commit(old)==ckit::result::stale&&g.commit(nold)==ckit::result::stale);
  settle(g,workers);CHECK(g.fact(owner,result_key).value.words[0]==300&&g.fact(child,result_key).value.words[0]==300);
  // Omit the last producer output at commit, without prior refresh.
  source.omit=true;commit(g,producer);
  CHECK(!g.fact(producer,input_base+7).present&&!g.fact(owner,result_key).present&&!g.fact(child,result_key).present);
  settle(g,workers);CHECK(g.fact(owner,support_key).value.words[0]==1&&g.fact(child,support_key).value.words[0]==1);
  source.omit=false;commit(g,producer);settle(g,workers);
  source.reject=true;CHECK(g.refresh(producer)==ckit::result::ok);settle(g,workers);
  CHECK(g.inspect(producer).state==ckit::availability::error&&!g.fact(owner,result_key).present&&!g.fact(child,result_key).present);
  source.reject=false;CHECK(g.refresh(producer)==ckit::result::ok);settle(g,workers);
  // Replacing each committed readset by empty must remove all old edges.
  ordinary.count=nested.count=0;commit(g,rule,owner);commit(g,child);settle(g,workers);
  CHECK(g.fact(owner,result_key).value.words[0]==42&&g.fact(child,result_key).value.words[0]==42);
  const auto ocalls=ordinary.calls,ncalls=nested.calls;
  const auto ov=g.fact(owner,result_key).version,nv=g.fact(child,result_key).version;
  CHECK(g.publish_fact({},input_base,number(123))==ckit::result::ok);
  CHECK(g.publish_fact(owner,input_base+7,number(456))==ckit::result::ok);
  source.values[7]=789;CHECK(g.refresh(producer)==ckit::result::ok);settle(g,workers);
  CHECK(ordinary.calls==ocalls&&nested.calls==ncalls&&g.fact(owner,result_key).version==ov&&g.fact(child,result_key).version==nv);
  printf("mixed24 workers=%zu sum=300 empty=42 dedup=24/48 present_zero_missing_omission_error_copy_shrink=checked\n",workers);
}

void equal_numeric_namespaces_and_full_keys() noexcept {
  ckit::graph g{small_options()};projection_state p{};uint32_t projector{};install(g,p,projector,ckit::literal("unit;"));
  const auto owner=g.region(0).handle;producer_state source{};const auto producer=bind(g,target(g,owner),0,produce,&source);settle(g);
  // The ordinary handle below has exactly the nested handle's bits. It is an
  // ordinary live owner OR an honestly absent owner; it is never a nested alias.
  const ckit::region_handle same_bits{producer.slot,producer.generation};const bool alive=g.contains(same_bits);
  if(alive)CHECK(g.publish_fact(same_bits,input_base,number(40))==ckit::result::ok);
  reader_state s{};s.enabled=true;s.subject=owner;s.count=24;s.repeat=true;
  for(unsigned i=0;i<22;++i){s.reads[i]={input_kind::ordinary,{}, {},input_base+100+i};CHECK(g.publish_fact({},input_base+100+i,number(0))==ckit::result::ok);}
  s.reads[22]={input_kind::ordinary,same_bits,{},input_base};s.reads[23]={input_kind::nested,{},producer,input_base};
  uint32_t rule{};CHECK(g.add_rule({3,consume,&s},&rule)==ckit::result::ok);settle(g);
  CHECK(g.fact(owner,support_key).present&&g.fact(owner,support_key).value.words[0]==uint64_t(!alive));
  if(alive)CHECK(g.fact(owner,result_key).value.words[0]==57);else CHECK(!g.fact(owner,result_key).present);
  s.count=25;s.reads[24]={input_kind::ordinary,{}, {},input_base+200};read_exhaustion(g,rule,owner);
  s.count=24;
  // Full64-bit keys with the same low32 bits are two distinct captured reads.
  const uint64_t low=input_base&0xffffffffULL;
  CHECK(g.publish_fact({},low,number(2))==ckit::result::ok&&g.publish_fact({},input_base,number(40))==ckit::result::ok);
  s.count=2;s.reads[0]={input_kind::ordinary,{}, {},input_base};s.reads[1]={input_kind::ordinary,{}, {},low};
  CHECK(g.refresh(rule,owner)==ckit::result::ok);settle(g);CHECK(g.fact(owner,result_key).value.words[0]==42);
  CHECK(g.publish_fact({},input_base,number(41))==ckit::result::ok);settle(g);CHECK(g.fact(owner,result_key).value.words[0]==43);
  CHECK(g.publish_fact({},low,number(3))==ckit::result::ok);settle(g);CHECK(g.fact(owner,result_key).value.words[0]==44);
}

ckit::region_handle named(ckit::graph const& g,ckit::text_view name) noexcept {
  for(size_t i=0;i<g.region_count();++i)if(ckit::equal(g.bytes(g.region(i).handle),name))return g.region(i).handle;
  CHECK(false);return {};
}
void retirement_reuse_and_absent_generation(size_t workers) noexcept {
  auto o=small_options();o.budget.regions=2;o.budget.nested_work_items=2;
  ckit::graph g{o};projection_state p{};uint32_t projector{};install(g,p,projector,ckit::literal("provider;reader;"));
  const auto provider=named(g,ckit::literal("provider;")),owner=named(g,ckit::literal("reader;"));
  CHECK(g.publish_fact(provider,input_base,number(40))==ckit::result::ok);
  producer_state source{};source.values[0]=2;const auto a=bind(g,target(g,provider),0,produce,&source);
  reader_state ordinary{},nested{};ordinary.enabled=true;ordinary.subject=owner;ordinary.count=2;
  ordinary.reads[0]={input_kind::ordinary,provider,{},input_base};ordinary.reads[1]={input_kind::nested,{},a,input_base};nested=ordinary;
  uint32_t rule{};CHECK(g.add_rule({3,consume,&ordinary},&rule)==ckit::result::ok);
  const auto b=bind(g,target(g,owner),0,consume,&nested);settle(g,workers);
  CHECK(g.fact(owner,result_key).value.words[0]==42&&g.fact(b,result_key).value.words[0]==42);
  ckit::delta old;ckit::nested_delta nold,old_provider;
  CHECK(g.prepare(rule,owner,old)==ckit::result::ok&&g.prepare(b,nold)==ckit::result::ok&&g.prepare(a,old_provider)==ckit::result::ok);
  const auto calls=source.calls;source.forbidden=true;
  CHECK(g.replace(0,9,ckit::literal(""))==ckit::result::ok&&g.contains(owner)&&!g.contains(provider)&&!g.contains(a));
  CHECK(!g.fact(owner,result_key).present&&!g.fact(b,result_key).present);
  CHECK(g.commit(old)==ckit::result::stale&&g.commit(nold)==ckit::result::stale&&g.commit(old_provider)==ckit::result::stale);
  ckit::nested_delta impossible;CHECK(g.prepare(a,impossible)!=ckit::result::ok&&source.calls==calls);
  settle(g,workers);CHECK(g.fact(owner,support_key).value.words[0]==2&&g.fact(b,support_key).value.words[0]==2);
  CHECK(g.replace(0,0,ckit::literal("replacement;"))==ckit::result::ok&&g.contains(owner));settle(g,workers);
  const auto next=named(g,ckit::literal("replacement;"));CHECK(next.slot==provider.slot&&next.generation!=provider.generation);
  producer_state replacement{};replacement.values[0]=99;
  const auto next_nested=bind(g,target(g,next),0,produce,&replacement);
  CHECK(next_nested.slot==a.slot&&next_nested.generation!=a.generation);
  CHECK(g.publish_fact(next,input_base,number(98))==ckit::result::ok);settle(g,workers);
  CHECK(!g.fact(provider,input_base).present&&!g.fact(a,input_base).present);
  CHECK(g.fact(next,input_base).value.words[0]==98&&g.fact(next_nested,input_base).value.words[0]==99);
  CHECK(!g.fact(owner,result_key).present&&!g.fact(b,result_key).present);
  const auto ocalls=ordinary.calls,ncalls=nested.calls;
  CHECK(g.publish_fact(next,input_base,number(97))==ckit::result::ok);
  replacement.values[0]=100;CHECK(g.refresh(next_nested)==ckit::result::ok);settle(g,workers);
  CHECK(ordinary.calls==ocalls&&nested.calls==ncalls&&source.calls==calls);
  // A noncurrent high-generation handle is absent even with a live same slot.
  const ckit::region_handle far{next.slot,next.generation^0x80000000u};
  const ckit::nested_work_handle nfar{next_nested.slot,next_nested.generation^0x80000000u};
  CHECK(!g.contains(far)&&!g.contains(nfar));
  ordinary.reads[0].owner=nested.reads[0].owner=far;ordinary.reads[1].nested=nested.reads[1].nested=nfar;
  CHECK(g.refresh(rule,owner)==ckit::result::ok&&g.refresh(b)==ckit::result::ok);settle(g,workers);
  CHECK(g.fact(owner,support_key).value.words[0]==2&&g.fact(b,support_key).value.words[0]==2);
  const auto far_ocalls=ordinary.calls,far_ncalls=nested.calls;
  CHECK(g.publish_fact(next,input_base,number(96))==ckit::result::ok);
  replacement.values[0]=101;CHECK(g.refresh(next_nested)==ckit::result::ok);settle(g,workers);
  CHECK(ordinary.calls==far_ocalls&&nested.calls==far_ncalls);
  CHECK(g.fact(owner,support_key).value.words[0]==2&&g.fact(b,support_key).value.words[0]==2);
  ordinary.reads[0].owner=nested.reads[0].owner=next;ordinary.reads[1].nested=nested.reads[1].nested=next_nested;
  CHECK(g.refresh(rule,owner)==ckit::result::ok&&g.refresh(b)==ckit::result::ok);settle(g,workers);
  CHECK(g.fact(owner,result_key).value.words[0]==197&&g.fact(b,result_key).value.words[0]==197);
  printf("retirement workers=%zu old_generations_absent stale_preflight_before_borrow fresh_sum=197\n",workers);
}
} // namespace
int main() {
  CHECK(ckit::delta::max_reads==24&&ckit::delta::max_outputs==8);
  eleven_rules_and_every_nested_slot_in_bounded_arena();
  twenty_four_reads_saved_deltas_shrink_and_omission(1);twenty_four_reads_saved_deltas_shrink_and_omission(4);
  equal_numeric_namespaces_and_full_keys();retirement_reuse_and_absent_generation(1);retirement_reuse_and_absent_generation(4);
  puts("dependency edges: public capacities, namespaces, stale observations, replacement and generations checked");
}
