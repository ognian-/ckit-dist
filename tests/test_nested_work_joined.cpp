#include "nested_work_fixture.hpp"

using namespace nested_fixture;
namespace {
struct chain {
  projection_state projection{};ckit::graph graph;uint32_t projector{};
  ckit::region_handle owner{};task a{},b{},c{};
  ckit::nested_work_handle first{},second{},third{};
  explicit chain(size_t work=256):graph{options(12,work)} {
    owner=install(graph,projection,projector);a.value=40;
    first=bind(graph,brace(graph,owner,0),0,a);
    b.value=1;b.input=first;b.required_key=value_key;
    second=bind(graph,brace(graph,owner,1),0,b);
    c.value=1;c.input=second;c.required_key=value_key;
    third=bind(graph,brace(graph,owner,1),1,c);
  }
};
ckit::region_handle manual_projection(ckit::graph& g,projection_state& p,uint32_t& projector) noexcept {
  CHECK(g.add_rule({11,project,&p},&projector)==ckit::result::ok);
  CHECK(g.set_source(ckit::literal("unit({left;}{right;});"))==ckit::result::ok&&g.region_count()==1);
  const auto owner=g.region(0).handle;ckit::delta d;
  CHECK(g.prepare(projector,owner,d)==ckit::result::ok&&g.commit(d)==ckit::result::ok);
  CHECK(g.effective(owner).present);return owner;
}
void real_overlap_and_deterministic_results() noexcept {
  const size_t worker_counts[]{1,4};
  for(const auto workers:worker_counts) {
    projection_state p{};ckit::graph g{options()};uint32_t projector{};const auto owner=install(g,p,projector);
    overlap proof{};proof.rendezvous=workers==4;
    task left{};left.value=40;left.concurrent=&proof;
    task right{};right.value=2;right.concurrent=&proof;
    const auto a=bind(g,brace(g,owner,0),0,left),b=bind(g,brace(g,owner,1),0,right);
    settle(g,workers);
    CHECK(left.calls==1&&right.calls==1&&g.fact(a,value_key).value.words[0]==40&&g.fact(b,value_key).value.words[0]==2);
    CHECK(proof.active==0&&proof.serial_active==0);
    if(workers==4)CHECK(proof.arrived==2&&proof.peak==2);
    else CHECK(proof.arrived==0&&proof.peak==1);
  }
}
void legacy(ckit::context&,ckit::delta& d,void* user) noexcept {
  auto& proof=*static_cast<overlap*>(user);enter(proof,true);d.complete();leave(proof,true);
}
void legacy_owner_and_serial_child_exclude_private_siblings() noexcept {
  projection_state p{};ckit::graph g{options()};uint32_t projector{};const auto owner=install(g,p,projector);
  overlap proof{};task left{};left.value=40;left.concurrent=&proof;
  task right{};right.value=2;right.concurrent=&proof;
  const auto a=bind(g,brace(g,owner,0),0,left),b=bind(g,brace(g,owner,1),0,right);
  uint32_t legacy_rule{};CHECK(g.add_rule({31,legacy,&proof},&legacy_rule)==ckit::result::ok);
  CHECK(g.refresh(legacy_rule,owner)==ckit::result::ok);
  ckit::run_checkpoint next{};const auto first=g.run_joined(4,1,next);
  CHECK(first.status==ckit::result::ok&&first.paused&&next);
  CHECK(proof.serial_calls==1&&left.calls==0&&right.calls==0&&proof.active==0&&proof.serial_active==0);
  ckit::run_checkpoint done{};const auto resumed=g.resume_joined(next,4,8,done);
  CHECK(resumed.status==ckit::result::ok&&!resumed.paused&&!done);
  CHECK(g.fact(a,value_key).value.words[0]==40&&g.fact(b,value_key).value.words[0]==2);

  task serial{};serial.value=7;serial.serial=true;serial.concurrent=&proof;
  const auto s=bind(g,brace(g,owner,0),2,serial,ckit::nested_isolation::owner_serial);
  CHECK(g.refresh(a)==ckit::result::ok&&g.refresh(b)==ckit::result::ok);
  const auto left_before=left.calls,right_before=right.calls,serial_before=serial.calls;
  ckit::run_checkpoint boundary{};const auto batch=g.run_joined(4,1,boundary);
  CHECK(batch.status==ckit::result::ok&&batch.paused&&boundary);
  const auto private_calls=left.calls-left_before+right.calls-right_before,serial_calls=serial.calls-serial_before;
  // This proves admission, even if the OS happens to run admitted callbacks
  // sequentially: the one joined batch contains only one isolation group.
  CHECK((serial_calls==1&&private_calls==0)||(serial_calls==0&&private_calls>0));
  CHECK(batch.calls==serial_calls+private_calls&&proof.active==0&&proof.serial_active==0);
  ckit::run_checkpoint finished{};const auto tail=g.resume_joined(boundary,4,8,finished);
  CHECK(tail.status==ckit::result::ok&&!tail.paused&&!finished);
  CHECK(serial.calls==1&&proof.serial_calls==2&&proof.active==0&&proof.serial_active==0);
  CHECK(g.fact(s,value_key).value.words[0]==7&&g.fact(a,value_key).value.words[0]==40&&g.fact(b,value_key).value.words[0]==2);
}
void joined_pause_commits_only_complete_results_and_resumes_once() noexcept {
  chain f{};ckit::run_checkpoint one{};const auto first=f.graph.run_joined(4,1,one);
  CHECK(first.status==ckit::result::ok&&first.paused&&one);
  CHECK(f.graph.fact(f.first,value_key).value.words[0]==40);
  CHECK(!f.graph.fact(f.second,value_key).present&&!f.graph.fact(f.third,value_key).present);
  // B's missing-A read may be rejected as stale after A commits in this same
  // joined batch. It must be queued/pending or blocked, never a completed B.
  CHECK(f.graph.inspect(f.second).state!=ckit::availability::complete&&f.graph.inspect(f.third).state!=ckit::availability::complete);
  CHECK(f.a.calls==1&&f.b.calls==1&&f.c.calls==1);
  ckit::run_checkpoint two{};const auto second=f.graph.resume_joined(one,4,1,two);
  CHECK(second.status==ckit::result::ok&&second.paused&&two);
  CHECK(f.graph.fact(f.second,value_key).value.words[0]==41&&!f.graph.fact(f.third,value_key).present);
  const auto calls=f.a.calls+f.b.calls+f.c.calls;ckit::run_checkpoint rejected{};
  CHECK(f.graph.resume_joined(one,4,1,rejected).status==ckit::result::stale&&!rejected);
  CHECK(f.a.calls+f.b.calls+f.c.calls==calls);
  ckit::run_checkpoint three{};const auto third=f.graph.resume_joined(two,4,1,three);
  CHECK(third.status==ckit::result::ok&&third.calls==1&&third.rounds==1&&third.paused&&three);
  CHECK(f.graph.fact(f.third,value_key).value.words[0]==42&&f.a.calls==1&&f.b.calls==2&&f.c.calls==2);
  // The exact final joined boundary retains credit even with an empty queue.
  // An explicit empty resume settles without rerunning a completed callback.
  ckit::run_checkpoint settled{};const auto empty=f.graph.resume_joined(three,4,1,settled);
  CHECK(empty.status==ckit::result::ok&&empty.calls==0&&empty.rounds==0&&!empty.paused&&!settled);
  CHECK(f.a.calls==1&&f.b.calls==2&&f.c.calls==2);
  CHECK(f.graph.run(4).calls==0);
}
void unmatched_rule_addition_stales_a_saved_frontier() noexcept {
  chain f{};ckit::run_checkpoint token{},none{};CHECK(f.graph.run_joined(4,1,token).paused);
  unsigned callbacks{};
  const auto not_for_commands=[](ckit::context&,ckit::delta& d,void* user) noexcept {
    ++*static_cast<unsigned*>(user);d.complete();
  };
  CHECK(f.graph.add_rule({99,not_for_commands,&callbacks,ckit::kind_mask(ckit::region_kind::block)})==ckit::result::ok);
  const auto before=f.a.calls+f.b.calls+f.c.calls;
  CHECK(f.graph.resume_joined(token,4,1,none).status==ckit::result::stale&&!none&&callbacks==0);
  CHECK(f.a.calls+f.b.calls+f.c.calls==before);settle(f.graph,4);
  CHECK(callbacks==0&&f.graph.fact(f.third,value_key).value.words[0]==42);
}
void source_fact_binding_and_prepare_mutations_stale_checkpoints() noexcept {
  {
    chain f{};ckit::run_checkpoint token{},none{};CHECK(f.graph.run_joined(4,1,token).paused);
    const auto before=f.a.calls+f.b.calls+f.c.calls;
    CHECK(f.graph.publish_fact(ckit::region_handle{},injected_kernel_input,number(1))==ckit::result::ok);
    CHECK(f.graph.resume_joined(token,4,1,none).status==ckit::result::stale&&!none);
    CHECK(f.a.calls+f.b.calls+f.c.calls==before);settle(f.graph,4);CHECK(f.graph.fact(f.third,value_key).value.words[0]==42);
  }
  {
    chain f{};ckit::run_checkpoint token{},none{};CHECK(f.graph.run_joined(4,1,token).paused);
    task extra{};extra.value=7;const auto fourth=bind(f.graph,brace(f.graph,f.owner,0),3,extra);
    const auto before=f.a.calls+f.b.calls+f.c.calls;
    CHECK(f.graph.resume_joined(token,4,1,none).status==ckit::result::stale&&!none&&extra.calls==0);
    CHECK(f.a.calls+f.b.calls+f.c.calls==before);settle(f.graph,4);CHECK(f.graph.fact(fourth,value_key).value.words[0]==7);
  }
  {
    chain f{};ckit::run_checkpoint token{},none{};CHECK(f.graph.run_joined(4,1,token).paused);
    ckit::nested_delta prepared;CHECK(f.graph.prepare(f.second,prepared)==ckit::result::ok);
    const auto before=f.a.calls+f.b.calls+f.c.calls;
    CHECK(f.graph.resume_joined(token,4,1,none).status==ckit::result::stale&&!none);
    CHECK(f.a.calls+f.b.calls+f.c.calls==before&&f.graph.commit(prepared)==ckit::result::ok);
    settle(f.graph,4);CHECK(f.graph.fact(f.third,value_key).value.words[0]==42);
  }
  {
    chain f{};ckit::run_checkpoint token{},none{};CHECK(f.graph.run_joined(4,1,token).paused);
    const auto before=f.a.calls+f.b.calls+f.c.calls;
    CHECK(f.graph.replace(0,4,ckit::literal("changed"))==ckit::result::ok);
    CHECK(f.graph.resume_joined(token,4,1,none).status==ckit::result::stale&&!none);
    CHECK(f.a.calls+f.b.calls+f.c.calls==before&&!f.graph.contains(f.first));
  }
  {
    chain a{},b{};ckit::run_checkpoint token{},none{};CHECK(a.graph.run_joined(4,1,token).paused);
    CHECK(b.graph.resume_joined(token,4,1,none).status==ckit::result::stale&&!none);
    CHECK(b.a.calls==0&&b.b.calls==0&&b.c.calls==0);
  }
}
void joined_resume_cannot_renew_work_budget() noexcept {
  // Initial projection settles its own run. The next frontier has3 independent
  // first attempts, then one B retry, then one C retry:5 callback attempts.
  // A cap4 therefore cannot reach C42 by slicing the same run repeatedly.
  chain f{4};ckit::run_checkpoint token{};auto report=f.graph.run_joined(4,1,token);
  size_t calls=report.calls;
  for(unsigned i=0;i<8&&report.status==ckit::result::ok&&token;++i) {
    ckit::run_checkpoint next{};report=f.graph.resume_joined(token,4,1,next);
    calls+=report.calls;token=next;
  }
  CHECK(report.status==ckit::result::work_limit&&!report.paused&&!token);
  CHECK(calls==4&&f.a.calls+f.b.calls+f.c.calls==4&&!f.graph.fact(f.third,value_key).present);
}
void zero_manual_nested_budget_preserves_output_and_legacy_prepare() noexcept {
  // Legacy region prepare remains outside the new nested allowance. It can
  // establish projection inputs even when the nested callback allowance is0.
  projection_state projection{},seed_projection{};
  ckit::graph zero{options(12,0)},seed{options(12,1)};uint32_t projector{},seed_projector{};
  const auto owner=manual_projection(zero,projection,projector);
  ckit::delta again;CHECK(zero.prepare(projector,owner,again)==ckit::result::ok&&zero.commit(again)==ckit::result::ok);
  CHECK(projection.calls==2);
  const auto seed_owner=manual_projection(seed,seed_projection,seed_projector);
  task original{};original.value=7;const auto original_handle=bind(seed,brace(seed,seed_owner,0),0,original);
  ckit::nested_delta preserved;CHECK(seed.prepare(original_handle,preserved)==ckit::result::ok&&preserved.state()==ckit::availability::complete);
  task blocked{};blocked.value=42;const auto h=bind(zero,brace(zero,owner,0),0,blocked);
  const auto before=zero.inspect(h);const auto stats=zero.counters();
  CHECK(zero.prepare(h,preserved)==ckit::result::work_limit&&preserved.state()==ckit::availability::complete);
  const auto after=zero.inspect(h);
  CHECK(blocked.calls==0&&after.calls==before.calls&&after.issued_ticket==before.issued_ticket&&after.queued==before.queued);
  CHECK(zero.counters().rule_calls==stats.rule_calls&&zero.counters().nested_rule_calls==stats.nested_rule_calls&&!zero.fact(h,value_key).present);
  CHECK(seed.commit(preserved)==ckit::result::ok&&seed.fact(original_handle,value_key).value.words[0]==7);
  ckit::run_checkpoint no_credit{};const auto report=zero.run_joined(4,1,no_credit);
  CHECK(report.status==ckit::result::work_limit&&report.calls==0&&!no_credit&&blocked.calls==0);
}
void one_manual_nested_callback_uses_the_shared_allowance_once() noexcept {
  projection_state p{};ckit::graph g{options(12,1)};uint32_t projector{};const auto owner=manual_projection(g,p,projector);
  task first{};first.value=42;const auto a=bind(g,brace(g,owner,0),0,first);
  ckit::nested_delta accepted;CHECK(g.prepare(a,accepted)==ckit::result::ok&&g.commit(accepted)==ckit::result::ok);
  CHECK(first.calls==1&&g.fact(a,value_key).value.words[0]==42);
  ckit::nested_delta unchanged=accepted;const auto before=g.inspect(a);
  CHECK(g.prepare(a,unchanged)==ckit::result::work_limit&&g.commit(unchanged)==ckit::result::duplicate);
  const auto after=g.inspect(a);
  CHECK(first.calls==1&&after.calls==before.calls&&after.issued_ticket==before.issued_ticket&&after.queued==before.queued);
  task second{};second.value=7;const auto b=bind(g,brace(g,owner,1),0,second);
  ckit::run_checkpoint token{};const auto report=g.run_joined(4,1,token);
  CHECK(report.status==ckit::result::work_limit&&report.calls==0&&!token);
  CHECK(second.calls==0&&!g.fact(b,value_key).present&&g.counters().nested_rule_calls==1);
}
void exhausted_or_invalid_manual_publications_still_spend_one_callback() noexcept {
  const unsigned modes[]{1,6};
  for(unsigned mode:modes) {
    projection_state p{};ckit::graph g{options(12,1)};uint32_t projector{};const auto owner=manual_projection(g,p,projector);
    task s{};s.value=42;s.illegal=mode;const auto h=bind(g,brace(g,owner,0),0,s);
    ckit::nested_delta first;const auto prepared=g.prepare(h,first);
    if(mode==6)CHECK(prepared==ckit::result::exhausted&&first.state()==ckit::availability::complete);
    else CHECK(prepared==ckit::result::ok&&g.commit(first)==ckit::result::invalid_argument);
    CHECK(s.calls==1&&g.counters().nested_rule_calls==1&&!g.fact(h,value_key).present);
    s.illegal=0;CHECK(g.refresh(h)==ckit::result::ok);const auto before=g.inspect(h);
    ckit::nested_delta denied;CHECK(g.prepare(h,denied)==ckit::result::work_limit);
    const auto after=g.inspect(h);
    CHECK(s.calls==1&&after.calls==before.calls&&after.issued_ticket==before.issued_ticket&&after.queued==before.queued);
    ckit::run_checkpoint token{};const auto report=g.run_joined(4,1,token);
    CHECK(report.status==ckit::result::work_limit&&report.calls==0&&!token&&s.calls==1&&!g.fact(h,value_key).present);
  }
}
void empty_joined_frontier_binding_does_not_refuel_or_double_charge() noexcept {
  projection_state p{};ckit::graph g{options(12,3)};uint32_t projector{};const auto owner=manual_projection(g,p,projector);
  task a{},b{},c{},d{};a.value=40;b.value=2;c.value=7;d.value=9;
  const auto first=bind(g,brace(g,owner,0),0,a);ckit::nested_delta manual;
  CHECK(g.prepare(first,manual)==ckit::result::ok&&g.commit(manual)==ckit::result::ok);
  const auto second=bind(g,brace(g,owner,1),0,b);ckit::run_checkpoint one{};
  const auto first_slice=g.run_joined(4,1,one);
  CHECK(first_slice.status==ckit::result::ok&&first_slice.calls==1&&first_slice.paused&&one);
  CHECK(a.calls==1&&b.calls==1&&g.fact(second,value_key).value.words[0]==2);
  const auto third=bind(g,brace(g,owner,0),1,c);ckit::run_checkpoint stale{};
  CHECK(g.resume_joined(one,4,1,stale).status==ckit::result::stale&&!stale&&c.calls==0);
  ckit::run_checkpoint two{};const auto next=g.run_joined(4,1,two);
  CHECK(next.status==ckit::result::ok&&next.calls==1&&next.paused&&two);
  CHECK(c.calls==1&&g.fact(third,value_key).value.words[0]==7&&g.counters().nested_rule_calls==3);
  const auto fourth=bind(g,brace(g,owner,1),1,d);ckit::run_checkpoint exhausted{};
  const auto stopped=g.run_joined(4,1,exhausted);
  CHECK(stopped.status==ckit::result::work_limit&&stopped.calls==0&&!exhausted);
  CHECK(d.calls==0&&!g.fact(fourth,value_key).present&&a.calls+b.calls+c.calls+d.calls==3);
}
} // namespace
int main() {
  real_overlap_and_deterministic_results();legacy_owner_and_serial_child_exclude_private_siblings();
  joined_pause_commits_only_complete_results_and_resumes_once();
  source_fact_binding_and_prepare_mutations_stale_checkpoints();unmatched_rule_addition_stales_a_saved_frontier();
  joined_resume_cannot_renew_work_budget();zero_manual_nested_budget_preserves_output_and_legacy_prepare();
  one_manual_nested_callback_uses_the_shared_allowance_once();
  exhausted_or_invalid_manual_publications_still_spend_one_callback();
  empty_joined_frontier_binding_does_not_refuel_or_double_charge();
  puts("nested overlap, joined settlement, stale resume, manual/run shared credit and staged failure: PASS");
}
