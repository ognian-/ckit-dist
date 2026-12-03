#include "nested_work_fixture.hpp"

using namespace nested_fixture;
namespace {
void namespaces_missing_wakeups_and_grammar_join() noexcept {
  projection_state p{};ckit::graph g{options()};uint32_t projector{};const auto owner=install(g,p,projector);
  task left{};left.required_key=injected_kernel_input;left.region=ckit::region_handle{};
  task right{};right.value=2;
  join sum{};uint32_t join_rule{};CHECK(g.add_rule({31,joined,&sum},&join_rule)==ckit::result::ok);
  sum.left=bind(g,brace(g,owner,0),0,left);sum.right=bind(g,brace(g,owner,1),0,right);
  CHECK(g.refresh(join_rule,owner)==ckit::result::ok);settle(g,4);
  CHECK(g.inspect(sum.left).state==ckit::availability::blocked&&!g.fact(sum.left,value_key).present);
  const auto kept=g.fact(sum.right,value_key);const auto kept_view=g.inspect(sum.right);const auto kept_calls=right.calls;
  CHECK(kept.present&&kept.value.words[0]==2&&!g.fact(owner,value_key).present&&!g.fact(owner,sum_key).present);
  CHECK(g.publish_fact(ckit::region_handle{},injected_kernel_input,number(40))==ckit::result::ok);settle(g,4);
  CHECK(g.fact(sum.left,value_key).value.words[0]==40&&g.fact(owner,sum_key).value.words[0]==42);
  CHECK(g.fact(sum.right,value_key).version==kept.version&&right.calls==kept_calls&&g.inspect(sum.right).epoch==kept_view.epoch);

  task downstream{};downstream.value=1;downstream.input=sum.left;downstream.required_key=value_key;
  const auto child=bind(g,brace(g,owner,0),1,downstream);settle(g,4);
  CHECK(g.fact(child,value_key).value.words[0]==41);
  ckit::delta old_join;CHECK(g.prepare(join_rule,owner,old_join)==ckit::result::ok);
  CHECK(g.publish_fact(ckit::region_handle{},injected_kernel_input,number(41))==ckit::result::ok);
  CHECK(!g.fact(sum.left,value_key).present&&!g.fact(child,value_key).present&&!g.fact(owner,sum_key).present);
  CHECK(g.fact(sum.right,value_key).version==kept.version&&g.commit(old_join)==ckit::result::stale);settle(g,4);
  CHECK(g.fact(child,value_key).value.words[0]==42&&g.fact(owner,sum_key).value.words[0]==43);
  CHECK(right.calls==kept_calls&&g.fact(sum.right,value_key).version==kept.version);

  // A present zero is completed support, not an absent or negative tombstone.
  CHECK(g.publish_fact(ckit::region_handle{},injected_kernel_input,number(0))==ckit::result::ok);settle(g,1);
  CHECK(g.inspect(sum.left).state==ckit::availability::complete&&g.fact(sum.left,value_key).present);
  CHECK(g.fact(owner,sum_key).value.words[0]==2&&g.fact(child,value_key).value.words[0]==1);
}
void ordinary_region_fact_changes_wake_only_actual_nested_reader() noexcept {
  projection_state p{};ckit::graph g{options()};uint32_t projector{};const auto owner=install(g,p,projector);
  CHECK(g.publish_fact(owner,injected_kernel_input,number(40))==ckit::result::ok);
  task left{};left.region=owner;left.required_key=injected_kernel_input;task right{};right.value=2;
  const auto a=bind(g,brace(g,owner,0),0,left),b=bind(g,brace(g,owner,1),0,right);settle(g,4);
  const auto kept=g.fact(b,value_key);const auto calls=right.calls;
  CHECK(g.fact(a,value_key).value.words[0]==40&&g.erase_fact(owner,injected_kernel_input)==ckit::result::ok);
  CHECK(!g.fact(a,value_key).present&&g.fact(b,value_key).version==kept.version);settle(g,4);
  CHECK(g.inspect(a).state==ckit::availability::blocked&&right.calls==calls);
  CHECK(g.publish_fact(owner,injected_kernel_input,number(41))==ckit::result::ok);settle(g,4);
  CHECK(g.fact(a,value_key).value.words[0]==41&&g.fact(b,value_key).version==kept.version&&right.calls==calls);
}
void omission_errors_and_slot_generation() noexcept {
  projection_state p{};ckit::graph g{options()};uint32_t projector{};const auto owner=install(g,p,projector);
  task source{};source.value=40;const auto first=bind(g,brace(g,owner,0),0,source);
  task reader{};reader.input=first;reader.required_key=extra_key;
  const auto dependent=bind(g,brace(g,owner,1),0,reader);settle(g,4);
  CHECK(g.fact(dependent,value_key).value.words[0]==41);
  source.omit_extra=true;CHECK(g.refresh(first)==ckit::result::ok);
  CHECK(!g.fact(first,value_key).present&&!g.fact(first,extra_key).present&&!g.fact(dependent,value_key).present);
  settle(g,4);CHECK(g.fact(first,value_key).value.words[0]==40&&!g.fact(first,extra_key).present);
  CHECK(g.inspect(dependent).state==ckit::availability::blocked&&!g.fact(dependent,value_key).present);
  source.omit_extra=false;CHECK(g.refresh(first)==ckit::result::ok);settle(g,1);
  CHECK(g.fact(dependent,value_key).value.words[0]==41);
  source.reject=true;CHECK(g.refresh(first)==ckit::result::ok);settle(g,4);
  CHECK(g.inspect(first).state==ckit::availability::error&&!g.fact(first,value_key).present);
  CHECK(!strcmp(g.nested_diagnostic(first).message,"nested fixture rejection"));
  CHECK(g.inspect(owner).state==ckit::availability::error&&!strcmp(g.region_diagnostic(owner).message,"nested fixture rejection"));
  source.reject=false;CHECK(g.refresh(first)==ckit::result::ok);
  CHECK(!g.nested_diagnostic(first).message[0]);settle(g,1);

  ckit::nested_delta old;CHECK(g.prepare(first,old)==ckit::result::ok);
  CHECK(g.retire(first)==ckit::result::ok&&!g.contains(first)&&!g.fact(first,value_key).present);
  CHECK(!g.fact(dependent,value_key).present&&g.commit(old)==ckit::result::stale);
  source.forbidden=true;const auto calls=source.calls;ckit::nested_delta impossible;
  CHECK(g.prepare(first,impossible)!=ckit::result::ok&&source.calls==calls);
  task replacement{};replacement.value=99;const auto next=bind(g,brace(g,owner,0),0,replacement);
  CHECK(next!=first);if(next.slot==first.slot)CHECK(next.generation!=first.generation);
  settle(g,4);CHECK(g.fact(next,value_key).value.words[0]==99&&!g.fact(first,value_key).present);
  // A reader of the retired namespace must never silently follow slot reuse.
  CHECK(!g.fact(dependent,value_key).present&&g.inspect(dependent).state==ckit::availability::blocked);
}
void direct_commit_omission_withdraws_only_the_omitted_key() noexcept {
  projection_state p{};ckit::graph g{options()};uint32_t projector{};const auto owner=install(g,p,projector);
  task source{};source.value=40;const auto first=bind(g,brace(g,owner,0),0,source);
  task extra_reader{};extra_reader.input=first;extra_reader.required_key=extra_key;
  const auto dependent=bind(g,brace(g,owner,1),0,extra_reader);
  task value_reader{};value_reader.value=2;value_reader.input=first;value_reader.required_key=value_key;
  const auto retained=bind(g,brace(g,owner,1),1,value_reader);settle(g,4);
  const auto value=g.fact(first,value_key),extra=g.fact(first,extra_key);
  const auto derived=g.fact(dependent,value_key),kept=g.fact(retained,value_key);const auto kept_calls=value_reader.calls;
  CHECK(value.value.words[0]==40&&extra.value.words[0]==41&&derived.value.words[0]==41&&kept.value.words[0]==42);
  source.omit_extra=true;ckit::nested_delta replacement;
  CHECK(g.prepare(first,replacement)==ckit::result::ok); // Deliberately NO refresh.
  CHECK(g.fact(first,extra_key).present&&g.fact(first,extra_key).version==extra.version);
  CHECK(g.fact(dependent,value_key).present&&g.fact(dependent,value_key).version==derived.version);
  CHECK(g.fact(first,value_key).present&&g.fact(first,value_key).version==value.version);
  CHECK(g.commit(replacement)==ckit::result::ok);
  CHECK(!g.fact(first,extra_key).present&&!g.fact(dependent,value_key).present);
  CHECK(g.fact(first,value_key).present&&g.fact(first,value_key).version==value.version&&g.fact(first,value_key).value.words[0]==40);
  CHECK(g.fact(retained,value_key).present&&g.fact(retained,value_key).version==kept.version&&value_reader.calls==kept_calls);
  settle(g,4);CHECK(g.inspect(dependent).state==ckit::availability::blocked&&!g.fact(dependent,value_key).present);
  CHECK(g.fact(retained,value_key).version==kept.version&&value_reader.calls==kept_calls);
  source.omit_extra=false;commit(g,first);settle(g,4);
  CHECK(g.fact(first,extra_key).present&&g.fact(first,extra_key).version>extra.version&&g.fact(dependent,value_key).value.words[0]==41);
  CHECK(g.fact(first,value_key).version==value.version&&g.fact(retained,value_key).version==kept.version&&value_reader.calls==kept_calls);
}
void opt_in_capacity_and_illegal_publication_are_staged() noexcept {
  {
    CHECK(ckit::limits{}.nested_work_items==0);projection_state p{};ckit::graph g{options(0)};
    uint32_t projector{};const auto owner=install(g,p,projector);task s{};
    ckit::nested_work_handle untouched{123,456};
    CHECK(g.bind_nested({21,apply,&s},{brace(g,owner,0),0},untouched)==ckit::result::exhausted);
    CHECK(untouched.slot==123&&untouched.generation==456&&s.calls==0);
  }
  projection_state p{};ckit::graph g{options(1)};uint32_t projector{};const auto owner=install(g,p,projector);
  task s{};s.value=7;const auto target=brace(g,owner,0);const auto h=bind(g,target,0,s);settle(g);
  ckit::nested_work_handle duplicate{};
  CHECK(g.bind_nested({21,apply,&s,ckit::nested_isolation::private_staging},{target,0},duplicate)==ckit::result::ok&&duplicate==h);
  CHECK(g.run(1).calls==0&&s.calls==1);
  task conflict{};ckit::nested_work_handle unchanged{123,456};
  CHECK(g.bind_nested({21,apply,&conflict,ckit::nested_isolation::private_staging},{target,0},unchanged)!=ckit::result::ok);
  CHECK(unchanged.slot==123&&unchanged.generation==456&&conflict.calls==0&&g.fact(h,value_key).value.words[0]==7);
  ckit::nested_work_handle untouched{123,456};
  CHECK(g.bind_nested({21,apply,&s},{target,1},untouched)==ckit::result::exhausted&&untouched.slot==123&&untouched.generation==456);
  const auto published=g.fact(h,value_key);const auto candidates=g.inspect(owner).candidates;
  const auto raw=g.grammarlet(owner,0).candidates,effective=g.effective_grammarlet(target.projection,target.index).candidates;
  for(unsigned illegal=1;illegal<=6;++illegal) {
    s.illegal=illegal;ckit::nested_delta d;const auto prepared=g.prepare(h,d);
    if(illegal==6)CHECK(prepared==ckit::result::exhausted);
    else CHECK(prepared==ckit::result::ok&&g.commit(d)==ckit::result::invalid_argument);
    CHECK(g.fact(h,value_key).present&&g.fact(h,value_key).version==published.version);
    CHECK(g.inspect(owner).candidates==candidates&&g.grammarlet(owner,0).candidates==raw);
    CHECK(g.effective_grammarlet(target.projection,target.index).candidates==effective&&!g.fact(h,200).present);
  }
}
void missing_read_stale_commit_and_fact_capacity() noexcept {
  {
    projection_state p{};ckit::graph g{options()};uint32_t projector{};const auto owner=install(g,p,projector);
    task s{};s.required_key=injected_kernel_input;const auto h=bind(g,brace(g,owner,0),0,s);
    ckit::nested_delta absent;CHECK(g.prepare(h,absent)==ckit::result::ok);
    CHECK(g.publish_fact(ckit::region_handle{},injected_kernel_input,number(42))==ckit::result::ok);
    CHECK(g.commit(absent)==ckit::result::stale&&!g.fact(h,value_key).present);
    CHECK(g.refresh(h)==ckit::result::ok);settle(g,4);CHECK(g.fact(h,value_key).value.words[0]==42);
  }
  {
    auto bounded=options();bounded.budget.facts=3;
    projection_state p{};ckit::graph g{bounded};uint32_t projector{};const auto owner=install(g,p,projector);
    task s{};s.value=42;const auto h=bind(g,brace(g,owner,0),0,s);settle(g);
    const auto before=g.fact(h,value_key),extra=g.fact(h,extra_key);s.extras=1;
    ckit::nested_delta more;CHECK(g.prepare(h,more)==ckit::result::ok&&g.commit(more)==ckit::result::exhausted);
    CHECK(g.fact(h,value_key).present&&g.fact(h,value_key).version==before.version);
    CHECK(g.fact(h,extra_key).present&&g.fact(h,extra_key).version==extra.version&&!g.fact(h,200).present);
  }
}
struct global_join { ckit::nested_work_handle child{};unsigned mode{};ckit::grammar::status observed{}; };
void global_and_nested(ckit::context& c,ckit::delta& d,void* user) noexcept {
  auto& s=*static_cast<global_join*>(user);if(!s.child){d.block();return;}
  namespace g=ckit::grammar;
  const g::requirement requirements[]{{injected_kernel_input},{value_key}};
  const g::clause clauses[]{{nullptr,0,0,g::no_input,{},false,true}};
  const g::semantic_description description{requirements,2,clauses,1,sum_key};
  // The first two-field initializer is the preexisting graph-wide binding.
  g::input_binding inputs[]{{{},true},{{},true,s.child}};
  if(s.mode==1)inputs[1].owner=c.subject().handle; // Both namespaces is invalid.
  if(s.mode==2)inputs[1].enabled=false; // A real child cannot be disabled away.
  s.observed=g::apply(description,{inputs,2,{},add,nullptr,1},c,d);
  if(s.observed==g::status::blocked)d.block();else d.complete();
}
void legacy_global_bindings_and_nested_preflight() noexcept {
  projection_state p{};ckit::graph g{options()};uint32_t projector{};const auto owner=install(g,p,projector);
  task s{};s.value=2;global_join join{};uint32_t rule{};
  CHECK(g.add_rule({31,global_and_nested,&join},&rule)==ckit::result::ok);
  join.child=bind(g,brace(g,owner,0),0,s);
  CHECK(g.publish_fact(ckit::region_handle{},injected_kernel_input,number(40))==ckit::result::ok);
  CHECK(g.refresh(rule,owner)==ckit::result::ok);settle(g,4);
  CHECK(join.observed==ckit::grammar::status::matched&&g.fact(owner,sum_key).value.words[0]==42);
  for(unsigned mode=1;mode<=2;++mode) {
    join.mode=mode;CHECK(g.refresh(rule,owner)==ckit::result::ok);settle(g,4);
    CHECK(join.observed==ckit::grammar::status::invalid&&!g.fact(owner,sum_key).present);
    CHECK(g.fact(join.child,value_key).value.words[0]==2);
  }
}
void projection_and_source_retire_before_callback_access() noexcept {
  projection_state p{};ckit::graph g{options()};uint32_t projector{};const auto owner=install(g,p,projector);
  task s{};s.value=42;const auto h=bind(g,brace(g,owner,0),0,s);settle(g,4);
  const auto projection=g.effective(owner).handle;ckit::nested_delta prepared;CHECK(g.prepare(h,prepared)==ckit::result::ok);
  CHECK(g.refresh(projector,owner)==ckit::result::ok&&!g.contains(h)&&!g.contains(projection));
  CHECK(!g.fact(h,value_key).present&&g.commit(prepared)==ckit::result::stale);
  s.forbidden=true;const auto calls=s.calls;ckit::nested_delta none;
  CHECK(g.prepare(h,none)!=ckit::result::ok&&s.calls==calls);settle(g,4);CHECK(s.calls==calls);
  task fresh{};fresh.value=43;const auto live=bind(g,brace(g,owner,0),0,fresh);settle(g,4);
  CHECK(g.prepare(live,prepared)==ckit::result::ok);fresh.forbidden=true;const auto fresh_calls=fresh.calls;
  CHECK(g.replace(0,4,ckit::literal("changed"))==ckit::result::ok&&!g.contains(owner)&&!g.contains(live));
  CHECK(g.commit(prepared)==ckit::result::stale&&g.prepare(live,none)!=ckit::result::ok&&fresh.calls==fresh_calls);
}
void literal_historical_FNV_keys() noexcept {
  CHECK(ckit::key({nullptr,0})==0x14650fb0739d0383ULL);
  CHECK(ckit::key(ckit::literal("T"))==0x44bd7fd473cd8655ULL);
  CHECK(ckit::key(ckit::literal("scope.type"))==0x04b4effb83a9629dULL);
  const char bytes[]{char(0),char(0x80),char(0xff),'A'};
  CHECK(ckit::key({bytes,sizeof bytes})==0xdcb51d9e12bc6d17ULL);
}
} // namespace
int main() {
  namespaces_missing_wakeups_and_grammar_join();ordinary_region_fact_changes_wake_only_actual_nested_reader();
  omission_errors_and_slot_generation();direct_commit_omission_withdraws_only_the_omitted_key();
  opt_in_capacity_and_illegal_publication_are_staged();missing_read_stale_commit_and_fact_capacity();
  legacy_global_bindings_and_nested_preflight();projection_and_source_retire_before_callback_access();
  literal_historical_FNV_keys();puts("nested namespaces, dependencies, ownership, retirement and historical key values: PASS");
}
