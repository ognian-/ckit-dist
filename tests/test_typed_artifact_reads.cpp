// C287 independent kernel original. publish_fact calls below are explicitly
// injected kernel-unit inputs, never evidence of source-derived C semantics.
#include <ckit/artifact.hpp>
#include <ckit/artifact.hpp>
#include <ckit/grammar.hpp>
#include "nested_work_fixture.hpp" // Held projection/brace setup only.
#undef CHECK
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
using result=ckit::result;using status=ckit::artifact_read_status;
using domain=ckit::fact_domain;
const char* stage="transport";
#define CHECK(x) do {if(!(x)){fprintf(stderr,"typed_artifact:%d: %s stage=%s\n",__LINE__,#x,stage);abort();}}while(false)
constexpr uint64_t tag=0x287a11, input_key=7101, output_key=7102;
struct value {uint64_t payload_epoch{},number{};bool negative{};};
using observation=ckit::artifact_observation<value>;
using descriptor=ckit::artifact_descriptor<value>;
uint64_t decoder_calls{},external_decoder_effects{};
static_assert(uint8_t(status::absent)==0 && uint8_t(status::invalid)==1 && uint8_t(status::decoded)==2);
static_assert(observation{}.fact_version==0 && observation{}.value.payload_epoch==0 &&
  descriptor{}.key==0 && descriptor{}.domain==domain::semantic && descriptor{}.decode==nullptr);

ckit::fact_value encoded(value input) noexcept {
  ckit::fact_value out{};out.words[0]=tag;out.words[1]=input.payload_epoch;
  out.words[2]=input.number;out.words[3]=uint64_t(input.negative);return out;
}
bool decode(ckit::fact_value const& input,value& out) noexcept {
  ++decoder_calls;
  if(input.words[0]!=tag || input.words[3]>1)return false;
  for(unsigned i=4;i<16;++i)if(input.words[i])return false;
  out={input.words[1],input.words[2],bool(input.words[3])};return true;
}
bool local_mutation_then_failure(ckit::fact_value const&,value& out) noexcept {
  ++external_decoder_effects;out={111,222,true};return false;
}
observation sentinel() noexcept {return {777,{888,999,true}};}
void unchanged(observation const& out) noexcept {
  CHECK(out.fact_version==777 && out.value.payload_epoch==888 && out.value.number==999 && out.value.negative);
}
descriptor typed(uint64_t key=input_key) noexcept {return {key,domain::semantic,decode};}
ckit::fact_value result_value(observation const& in) noexcept {
  ckit::fact_value out{};out.words[0]=in.value.number;out.words[1]=in.value.payload_epoch;
  out.words[2]=uint64_t(in.value.negative);out.words[3]=in.fact_version;return out;
}
ckit::fact_value number(uint64_t n) noexcept {ckit::fact_value out{};out.words[0]=n;return out;}
void settle(ckit::graph& g,uint32_t workers) noexcept {
  const auto report=g.run(workers);CHECK(report.status==result::ok && !report.topology_changed);
}

void transport_is_not_completion() {
  stage="literal_transport_and_staging";observation out=sentinel();const auto calls=decoder_calls;
  ckit::fact_view missing{};
  CHECK(ckit::check_artifact(missing,domain::semantic,decode,out)==status::absent);unchanged(out);
  CHECK(decoder_calls==calls);
  ckit::fact_view raw{true,domain::semantic,0,encoded({0,0,false})};
  CHECK(ckit::check_artifact(raw,domain::semantic,decode,out)==status::decoded);
  CHECK(out.fact_version==0 && out.value.payload_epoch==0 && out.value.number==0 && !out.value.negative);
  raw={true,domain::semantic,91,encoded({7,0,true})};
  CHECK(ckit::check_artifact(raw,domain::semantic,decode,out)==status::decoded);
  CHECK(out.fact_version==91 && out.value.payload_epoch==7 && out.value.number==0 && out.value.negative);
  out=sentinel();raw.domain=domain::syntax;const auto before_wrong_domain=decoder_calls;
  CHECK(ckit::check_artifact(raw,domain::semantic,decode,out)==status::invalid);unchanged(out);
  CHECK(decoder_calls==before_wrong_domain);
  CHECK(ckit::check_artifact(raw,domain::syntax,decode,out)==status::decoded && out.fact_version==91);
  out=sentinel();raw.domain=domain::semantic;raw.value.words[4]=1;
  CHECK(ckit::check_artifact(raw,domain::semantic,decode,out)==status::invalid);unchanged(out);
  raw.value=encoded({0,42,false});raw.value.words[0]=0;
  CHECK(ckit::check_artifact(raw,domain::semantic,decode,out)==status::invalid);unchanged(out);
  raw.value=encoded({0,42,false});const auto side_effects=external_decoder_effects;
  CHECK(ckit::check_artifact(raw,domain::semantic,local_mutation_then_failure,out)==status::invalid);unchanged(out);
  CHECK(external_decoder_effects==side_effects+1); // External effects are not rolled back.
  descriptor null_decoder=typed();null_decoder.decode=nullptr;
  CHECK(ckit::check_artifact(raw,domain::semantic,null_decoder.decode,out)==status::invalid);unchanged(out);
  CHECK(ckit::check_artifact(raw,domain(255),decode,out)==status::invalid);unchanged(out);
  CHECK(ckit::check_artifact(missing,domain(255),decode,out)==status::invalid);unchanged(out);
  puts("C287 typed transport: zero publication/payload epochs, completed-negative, domains and staged decoder failures");
}

struct reader {
  ckit::region_handle consumer{},input{};ckit::nested_work_handle nested_input{};
  descriptor description{typed()};bool nested_subject{},use_global{},invalid_marker{};
  uint64_t calls{};status last{status::invalid};observation observed{sentinel()};
};
void read_one(ckit::context& c,ckit::delta& d,void* user) noexcept {
  auto& s=*static_cast<reader*>(user);
  if(!s.nested_subject && c.subject().handle!=s.consumer){d.complete();return;}
  ++s.calls;auto out=sentinel();
  s.last=s.nested_input?ckit::read_artifact(c,s.nested_input,s.description,out):
    (s.use_global?ckit::read_artifact(c,{},s.description,out):ckit::read_artifact(c,s.input,s.description,out));
  if(s.last!=status::decoded)unchanged(out);
  s.observed=out; // Fixture accounting is consumer state, outside graph rollback.
  if(s.invalid_marker){CHECK(s.last==status::invalid);CHECK(d.emit(output_key,number(4321)));d.complete();return;}
  if(s.last==status::absent){d.block();return;}
  if(s.last==status::invalid){d.fail("invalid injected typed support");return;}
  CHECK(d.emit(output_key,result_value(out)));d.complete();
}
ckit::options region_options() noexcept {
  ckit::options o{};o.budget.source_bytes=256;o.budget.regions=4;o.budget.tokens=32;
  o.budget.rules=2;o.budget.facts=32;o.budget.work_steps=128;o.budget.memory_bytes=1024*1024;return o;
}
void install_reader(ckit::graph& g,reader& s,uint32_t& rule) {
  CHECK(g.set_source(ckit::literal("support;reader;"))==result::ok && g.region_count()==2);
  s.input=g.region(0).handle;s.consumer=g.region(1).handle;
  CHECK(g.add_rule({7100,read_one,&s},&rule)==result::ok);
  CHECK(g.refresh(rule,s.consumer)==result::ok);
}
void region_absence_wakeup_and_stale_work(uint32_t workers) {
  stage="region_capture_absence_wakeup_stale";reader s{};ckit::graph g{region_options()};uint32_t rule{};install_reader(g,s,rule);
  settle(g,workers);CHECK(s.last==status::absent && g.inspect(s.consumer).state==ckit::availability::blocked && !g.fact(s.consumer,output_key).present);
  CHECK(g.publish_fact(s.input,input_key,encoded({0,0,false}))==result::ok);settle(g,workers);
  const auto zero=g.fact(s.consumer,output_key);CHECK(zero.present && zero.value.words[0]==0 && zero.value.words[2]==0);
  CHECK(zero.value.words[3]==g.fact(s.input,input_key).version && s.last==status::decoded);
  CHECK(g.publish_fact(s.input,input_key,encoded({7,0,true}))==result::ok);settle(g,workers);
  CHECK(g.fact(s.consumer,output_key).present && g.fact(s.consumer,output_key).value.words[2]==1);
  ckit::delta old;CHECK(g.prepare(rule,s.consumer,old)==result::ok);
  CHECK(g.publish_fact(s.input,input_key,encoded({8,42,false}))==result::ok);
  CHECK(g.commit(old)==result::stale && !g.fact(s.consumer,output_key).present);settle(g,workers);
  CHECK(g.fact(s.consumer,output_key).value.words[0]==42 && s.observed.value.payload_epoch==8);
  CHECK(g.prepare(rule,s.consumer,old)==result::ok && g.erase_fact(s.input,input_key)==result::ok);
  CHECK(g.commit(old)==result::stale && !g.fact(s.consumer,output_key).present);settle(g,workers);
  CHECK(s.last==status::absent && g.prepare(rule,s.consumer,old)==result::ok);
  CHECK(g.publish_fact(s.input,input_key,encoded({9,43,false}))==result::ok);
  CHECK(g.commit(old)==result::stale && !g.fact(s.consumer,output_key).present);settle(g,workers);
  CHECK(g.fact(s.consumer,output_key).value.words[0]==43);
}
void invalid_descriptor_preflight_captures_nothing(uint32_t workers) {
  stage="invalid_descriptor_preflight_no_region_dependency";
  for(unsigned variant=0;variant<2;++variant){reader s{};s.invalid_marker=true;
    if(variant==0)s.description.decode=nullptr;else s.description.domain=domain(255);
    ckit::graph g{region_options()};uint32_t rule{};install_reader(g,s,rule);const auto decodes=decoder_calls;
    settle(g,workers);CHECK(g.fact(s.consumer,output_key).value.words[0]==4321 && decoder_calls==decodes);
    ckit::delta prepared;CHECK(g.prepare(rule,s.consumer,prepared)==result::ok);const auto calls=s.calls;
    CHECK(g.publish_fact(s.input,input_key,encoded({1,42,false}))==result::ok);
    CHECK(g.commit(prepared)==result::ok);settle(g,workers);
    CHECK(s.calls==calls && g.fact(s.consumer,output_key).value.words[0]==4321 && decoder_calls==decodes);
  }
  // The literal {} call above also compiles the unambiguous legacy graph-wide
  // overload. Exercise it with real captured graph-wide support here.
  reader s{};s.use_global=true;ckit::graph g{region_options()};uint32_t rule{};install_reader(g,s,rule);
  settle(g,workers);CHECK(s.last==status::absent);
  CHECK(g.publish_fact({},input_key,encoded({0,42,false}))==result::ok);settle(g,workers);
  CHECK(g.fact(s.consumer,output_key).value.words[0]==42);
}

struct read_budget {size_t count{24};bool invalid{};};
void read_many(ckit::context& c,ckit::delta& d,void* user) noexcept {
  auto const& s=*static_cast<read_budget*>(user);uint64_t sum{};
  for(size_t i=0;i<s.count;++i){auto description=typed(7400+i);if(s.invalid)description.decode=nullptr;
    auto out=sentinel();const auto got=ckit::read_artifact(c,{},description,out);
    if(s.invalid){CHECK(got==status::invalid);unchanged(out);}else{CHECK(got==status::decoded);sum+=out.value.number;}}
  CHECK(d.emit(output_key,number(s.invalid?4321:sum)));d.complete();
}
void existing_read_budget_is_not_a_transport_status() {
  stage="existing24_read_budget_and_staged_exhaustion";static_assert(ckit::delta::max_reads==24);
  read_budget input{};ckit::graph g{region_options()};CHECK(g.set_source(ckit::literal("reader;"))==result::ok);
  const auto owner=g.region(0).handle;uint32_t rule{};CHECK(g.add_rule({7401,read_many,&input},&rule)==result::ok);
  for(uint64_t i=0;i<25;++i)CHECK(g.publish_fact({},7400+i,encoded({0,i+1,false}))==result::ok);
  ckit::delta prepared;CHECK(g.prepare(rule,owner,prepared)==result::ok && g.commit(prepared)==result::ok);
  const auto kept=g.fact(owner,output_key);CHECK(kept.present && kept.value.words[0]==300);
  input.count=25;const auto got=g.prepare(rule,owner,prepared);
  if(got==result::ok)CHECK(g.commit(prepared)==result::exhausted);else CHECK(got==result::exhausted);
  CHECK(g.fact(owner,output_key).version==kept.version && g.fact(owner,output_key).value.words[0]==300);
  input.invalid=true;const auto decodes=decoder_calls;
  CHECK(g.prepare(rule,owner,prepared)==result::ok && g.commit(prepared)==result::ok);
  CHECK(g.fact(owner,output_key).value.words[0]==4321 && decoder_calls==decodes);
}

constexpr uint64_t select_key=7200,left_key=7201,right_key=7202,selected_key=7203;
struct selection {ckit::region_handle consumer{},left{},right{};uint64_t calls{},leaves[2]{};};
ckit::grammar::native_result selected_leaf(ckit::context& c,void* user,uint16_t action,
    ckit::fact_value const*,size_t count,ckit::fact_value& out,ckit::diagnostic& error) noexcept {
  auto& s=*static_cast<selection*>(user);CHECK(action<2 && count==1);++s.leaves[action];auto value=sentinel();
  const auto got=ckit::read_artifact(c,action?s.right:s.left,typed(action?right_key:left_key),value);
  if(got==status::absent){unchanged(value);return ckit::grammar::native_result::blocked;}
  if(got==status::invalid){unchanged(value);strcpy(error.message,"selected injected transport invalid");return ckit::grammar::native_result::error;}
  out=result_value(value);return ckit::grammar::native_result::ready;
}
void select_one(ckit::context& c,ckit::delta& d,void* user) noexcept {
  auto& s=*static_cast<selection*>(user);if(c.subject().handle!=s.consumer){d.complete();return;}++s.calls;
  namespace grammar=ckit::grammar;
  const grammar::requirement requirements[]{{select_key}};
  const grammar::predicate predicates[]{{0,0,1,0},{0,0,1,1}};
  grammar::clause clauses[2]{};for(unsigned i=0;i<2;++i){clauses[i].predicates=&predicates[i];clauses[i].count=1;clauses[i].native_action=uint16_t(i);clauses[i].emit=true;}
  const grammar::semantic_description description{requirements,1,clauses,2,selected_key};
  const grammar::input_binding inputs[]{{{},true}};
  const auto got=grammar::apply(description,{inputs,1,{},selected_leaf,&s,2},c,d);
  if(got==grammar::status::matched)d.complete();else if(got==grammar::status::blocked)d.block();else d.fail("selected injected transport invalid");
}
void authored_selection_reads_only_selected_support(uint32_t workers) {
  stage="authored_selected_only_dynamic_descriptor_read";selection s{};auto options=region_options();options.budget.regions=4;
  ckit::graph g{options};CHECK(g.set_source(ckit::literal("left;right;consumer;"))==result::ok && g.region_count()==3);
  s.left=g.region(0).handle;s.right=g.region(1).handle;s.consumer=g.region(2).handle;uint32_t rule{};
  CHECK(g.add_rule({7204,select_one,&s},&rule)==result::ok);
  CHECK(g.refresh(rule,s.consumer)==result::ok);
  CHECK(g.publish_fact({},select_key,number(0))==result::ok && g.publish_fact(s.left,left_key,encoded({1,42,false}))==result::ok);
  settle(g,workers);const auto kept=g.fact(s.consumer,selected_key);CHECK(kept.present && kept.value.words[0]==42 && s.leaves[0] && !s.leaves[1]);
  ckit::delta prepared;CHECK(g.prepare(rule,s.consumer,prepared)==result::ok);const auto calls=s.calls,left_calls=s.leaves[0];
  CHECK(g.publish_fact(s.right,right_key,number(999),domain::syntax)==result::ok);
  CHECK(g.commit(prepared)==result::ok);settle(g,workers);
  CHECK(s.calls==calls && s.leaves[0]==left_calls && !s.leaves[1] && g.fact(s.consumer,selected_key).version==kept.version);
  CHECK(g.erase_fact(s.right,right_key)==result::ok);settle(g,workers);CHECK(s.calls==calls);
  CHECK(g.publish_fact({},select_key,number(1))==result::ok);settle(g,workers);
  CHECK(s.leaves[1] && g.inspect(s.consumer).state==ckit::availability::blocked && !g.fact(s.consumer,selected_key).present);
  CHECK(g.publish_fact(s.right,right_key,encoded({0,0,true}))==result::ok);settle(g,workers);
  CHECK(g.fact(s.consumer,selected_key).present && g.fact(s.consumer,selected_key).value.words[0]==0 && g.fact(s.consumer,selected_key).value.words[2]==1);
  CHECK(g.publish_fact(s.right,right_key,number(999),domain::syntax)==result::ok);settle(g,workers);
  CHECK(g.inspect(s.consumer).state==ckit::availability::error && !g.fact(s.consumer,selected_key).present);
  CHECK(g.publish_fact(s.right,right_key,encoded({2,44,false}))==result::ok);settle(g,workers);
  CHECK(g.fact(s.consumer,selected_key).value.words[0]==44);
}

struct producer {bool publish{};value payload{};};
void produce_nested(ckit::context&,ckit::delta& d,void* user) noexcept {
  auto const& s=*static_cast<producer*>(user);if(s.publish)CHECK(d.emit(input_key,encoded(s.payload)));d.complete();
}
void nested_capture_retirement_and_preflight(uint32_t workers) {
  stage="nested_capture_generation_and_retirement";
  nested_fixture::projection_state projection{};producer source{};reader reader{};reader.nested_subject=true;
  ckit::graph g{nested_fixture::options()};uint32_t projector{};const auto owner=nested_fixture::install(g,projection,projector);
  ckit::nested_work_handle input{},consumer{};
  const auto left=nested_fixture::brace(g,owner,0),right=nested_fixture::brace(g,owner,1);
  CHECK(g.bind_nested({7300,produce_nested,&source,ckit::nested_isolation::private_staging},{left,0},input)==result::ok);
  reader.nested_input=input;
  CHECK(g.bind_nested({7301,read_one,&reader,ckit::nested_isolation::private_staging},{right,0},consumer)==result::ok);
  settle(g,workers);CHECK(reader.last==status::absent && g.inspect(consumer).state==ckit::availability::blocked);
  source.publish=true;source.payload={0,42,false};CHECK(g.refresh(input)==result::ok);settle(g,workers);
  CHECK(g.fact(consumer,output_key).value.words[0]==42 && reader.observed.fact_version==g.fact(input,input_key).version);
  ckit::nested_delta stale;CHECK(g.prepare(consumer,stale)==result::ok);
  source.payload={1,43,false};CHECK(g.refresh(input)==result::ok);
  CHECK(g.commit(stale)==result::stale && !g.fact(consumer,output_key).present);settle(g,workers);
  CHECK(g.fact(consumer,output_key).value.words[0]==43);
  reader.description.decode=nullptr;reader.invalid_marker=true;CHECK(g.refresh(consumer)==result::ok);settle(g,workers);
  CHECK(g.prepare(consumer,stale)==result::ok);const auto calls=reader.calls;
  source.payload={2,44,false};CHECK(g.refresh(input)==result::ok && g.commit(stale)==result::ok);settle(g,workers);
  CHECK(reader.calls==calls && g.fact(consumer,output_key).value.words[0]==4321);
  reader.description=typed();reader.invalid_marker=false;CHECK(g.refresh(consumer)==result::ok);settle(g,workers);
  CHECK(g.fact(consumer,output_key).value.words[0]==44 && g.prepare(consumer,stale)==result::ok);
  CHECK(g.retire(input)==result::ok && !g.contains(input) && g.commit(stale)==result::stale);settle(g,workers);
  CHECK(reader.last==status::absent && !g.fact(consumer,output_key).present);
  ckit::nested_work_handle replacement{};source.payload={3,99,false};
  CHECK(g.bind_nested({7300,produce_nested,&source,ckit::nested_isolation::private_staging},{left,0},replacement)==result::ok && replacement!=input);
  if(replacement.slot==input.slot)CHECK(replacement.generation!=input.generation);
  settle(g,workers);CHECK(g.fact(replacement,input_key).present && !g.fact(consumer,output_key).present);
  reader.nested_input=replacement;CHECK(g.refresh(consumer)==result::ok);settle(g,workers);
  CHECK(g.fact(consumer,output_key).value.words[0]==99 && g.prepare(consumer,stale)==result::ok);
  CHECK(g.refresh(projector,owner)==result::ok && !g.contains(consumer) && g.commit(stale)==result::stale);
  CHECK(!g.fact(consumer,output_key).present);
}
} // namespace

int main() {
  transport_is_not_completion();existing_read_budget_is_not_a_transport_status();constexpr uint32_t widths[]{1,4};for(auto workers:widths){
    region_absence_wakeup_and_stale_work(workers);invalid_descriptor_preflight_captures_nothing(workers);
    authored_selection_reads_only_selected_support(workers);nested_capture_retirement_and_preflight(workers);
    printf("C287 actual region/nested typed captures, authored selected-only demand, stale rejection: workers=%u\n",workers);
  }
}
