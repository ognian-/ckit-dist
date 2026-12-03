#include "fixture.hpp"
namespace t=core347;
using namespace ckit;
namespace {
void expected(t::fixture const& f,uint64_t a=10,uint64_t c=13,uint64_t d=17){
  const uint64_t values[]{a,16,c,d};
  for(unsigned i=0;i<4;++i){const auto v=f.g.fact(f.data.handles[i],t::answer_key);
    C347_CHECK(v.present&&v.value.words[0]==values[i]&&v.value.words[1]==t::ids[i]);}
}
void nested_hidden(t::fixture& f,t::snapshot const& s){
  C347_CHECK(!f.g.fact(s.nested,t::nested_answer_key).present&&!f.g.current(s.nested_ref));
  const auto calls=f.data.nested_calls;nested_delta refused{};
  C347_CHECK(f.g.prepare(s.nested,refused)!=result::ok&&f.data.nested_calls==calls);
}
void transitive_suspend(size_t workers){
  t::phase="isolated pending A gates C/D and nested reader on independent B";
  t::fixture f{workers};f.bind();expected(f);const auto s=t::save(f);
  C347_CHECK(f.g.suspend_effective_unit(f.root,0)==result::ok);
  t::hidden(f,s,0);t::hidden(f,s,2);t::hidden(f,s,3);nested_hidden(f,s);
  C347_CHECK(f.g.effective(s.owners[1]).present&&f.g.contains(s.projections[1].handle));
  C347_CHECK(f.g.fact(s.owners[1],t::answer_key).present&&f.g.current(s.references[1]));
  // C/D were gated by their real support chain before these explicit marks.
  // Mark them before omitting them from a partial stream, as the API requires.
  C347_CHECK(f.g.suspend_effective_unit(f.root,17)==result::ok);
  C347_CHECK(f.g.suspend_effective_unit(f.root,18)==result::ok);
  f.publish(2,false);C347_CHECK(f.g.contains(s.owners[2])&&f.g.contains(s.owners[3]));
  C347_CHECK(f.g.fact(s.owners[0],t::answer_key).version==s.answers[0].version);
  t::hidden(f,s,2);t::hidden(f,s,3);
  f.publish(3,false);C347_CHECK(f.g.fact(s.owners[2],t::answer_key).version==s.answers[2].version);
  t::hidden(f,s,3);f.publish(4,true);t::exact(f,s);t::settle(f.g,workers);t::exact(f,s);expected(f);
}
void root_edit_and_tickets(size_t workers){
  t::phase="real root edit retains owners but stales prepared authority";
  t::fixture f{workers};f.bind();expected(f);
  delta old_direct{};nested_delta old_nested{},old_raw{};
  C347_CHECK(f.g.prepare(f.read_rule,f.data.handles[0],old_direct)==result::ok);
  C347_CHECK(f.g.prepare(f.nested,old_nested)==result::ok&&f.g.prepare(f.raw,old_raw)==result::ok);
  const auto s=t::save(f);const auto root=f.root;const auto raw=f.raw;
  const auto input=f.g.fact({},t::unit_key);const fact_reference input_ref{{},{},t::unit_key,input.version};
  const auto revision=f.g.source_revision();char edited[]{"next;\n"};
  C347_CHECK(f.update(edited)==result::ok);edited[0]='?';
  C347_CHECK(f.g.contains(root)&&f.root==root&&f.g.source_revision()!=revision&&equal(f.g.source(),literal("next;\n")));
  C347_CHECK(f.g.fact({},t::unit_key).present&&f.g.fact({},t::unit_key).version==input.version&&f.g.current(input_ref));
  for(unsigned i=0;i<4;++i){t::hidden(f,s,i);}
  nested_hidden(f,s);
  C347_CHECK(!f.g.contains(raw)&&!f.g.fact(raw,t::raw_answer_key).present);
  C347_CHECK(f.g.commit(old_direct)==result::stale&&f.g.commit(old_nested)==result::stale&&f.g.commit(old_raw)==result::stale);
  t::restore_prefixes(f);t::exact(f,s);t::settle(f.g,workers);t::exact(f,s);expected(f);
  // Restoring exact supported input does not revive a pre-edit prepared write.
  C347_CHECK(f.g.commit(old_direct)==result::stale&&f.g.commit(old_nested)==result::stale);
}
void checkpoints_and_noops(size_t workers){
  t::phase="exact lexical no-op and changed-kind same-byte update";
  t::fixture f{workers};const auto s=t::save(f);const auto rev=f.g.source_revision(),top=f.g.topology_revision();
  // Publication copied both descriptors and spelling; these caller borrows ended
  // at commit. Restore our producer staging before the next publication.
  f.data.spelling[0][0]='?';f.data.tokens[0][0].kind=token_kind::quoted;
  f.data.generated_b[0]='?';
  f.data.sources[0].identity=12345;f.data.grammar[0].token_count=0;f.data.units[0].identity=12345;
  C347_CHECK(equal(f.g.effective_text(s.projections[0].handle,0),literal("red")));
  C347_CHECK(equal(f.g.effective_text(s.projections[1].handle,0),literal("oak")));
  C347_CHECK(core347::dispatch(f.g,s.projections[0].handle)==grammar::status::matched);
  C347_CHECK(f.g.effective_origin(s.projections[0].handle,0).source_identity==0);
  C347_CHECK(!f.g.effective_origin(s.projections[1].handle,0).source_backed);
  C347_CHECK(f.g.effective_origin(s.projections[1].handle,1).source_identity==__UINT64_MAX__);
  ::memcpy(f.data.spelling[0],"red;",5);
  ::memcpy(f.data.generated_b,"oak",4);
  const auto counters=f.g.counters();C347_CHECK(f.update("host;\n")==result::ok);
  C347_CHECK(f.g.source_revision()==rev&&f.g.topology_revision()==top);t::exact(f,s);
  C347_CHECK(f.g.counters().effective_source_copy_bytes==counters.effective_source_copy_bytes&&f.g.counters().effective_input_retirements==counters.effective_input_retirements);
  C347_CHECK(f.update("host;\n",true)==result::ok&&f.g.source_revision()!=rev);
  for(unsigned i=0;i<4;++i){t::hidden(f,s,i);}
  t::restore_prefixes(f);t::exact(f,s);t::settle(f.g,workers);t::exact(f,s);
  t::phase="joined checkpoint is refused after edit and after exact input resume";
  // Request a pause after a real benign round, rather than from an idle graph.
  f.bind();
  C347_CHECK(f.g.refresh(f.raw)==result::ok&&f.g.inspect(f.raw).queued);
  run_checkpoint saved{};const auto paused=f.g.run_joined(workers,1,saved);
  C347_CHECK(paused.status==result::ok&&paused.paused&&saved&&!paused.errors);
  const auto before=t::save(f);C347_CHECK(f.update("more;\n")==result::ok);
  run_checkpoint next{};const auto refused=f.g.resume_joined(saved,workers,1,next);
  C347_CHECK(refused.status==result::stale);
  for(unsigned i=0;i<4;++i){t::hidden(f,before,i);}
  t::restore_prefixes(f);t::exact(f,before);
  const auto still_refused=f.g.resume_joined(saved,workers,1,next);C347_CHECK(still_refused.status==result::stale);
  t::settle(f.g,workers);t::exact(f,before);
}
void changed_input(size_t workers){
  t::phase="changed retained input recomputes real readers and preserves unrelated B";
  t::fixture f{workers};f.bind();const auto s=t::save(f);
  C347_CHECK(f.g.suspend_effective_unit(f.root,0)==result::ok);
  C347_CHECK(f.g.suspend_effective_unit(f.root,17)==result::ok&&f.g.suspend_effective_unit(f.root,18)==result::ok);
  ::memcpy(f.data.spelling[0],"blue;",6);f.data.revision[0]=2;
  C347_CHECK(f.g.publish_fact({},t::source_key,t::number(2),fact_domain::syntax)==result::ok);
  f.publish(2,false);C347_CHECK(f.data.handles[0]==s.owners[0]&&f.data.handles[1]==s.owners[1]);
  const auto changed=f.g.effective(s.owners[0]);C347_CHECK(changed.present&&changed.handle!=s.projections[0].handle);
  C347_CHECK(!f.g.contains(s.projections[0].handle)&&!f.g.current(s.references[0])&&!f.g.fact(s.owners[0],t::answer_key).present);
  C347_CHECK(equal(f.g.effective_text(changed.handle,0),literal("blue")));
  C347_CHECK(f.g.fact(s.owners[1],t::answer_key).version==s.answers[1].version);
  t::settle(f.g,workers);C347_CHECK(f.g.fact(s.owners[0],t::answer_key).value.words[0]==11);
  f.publish(3,false);t::settle(f.g,workers);f.publish(4,true);t::settle(f.g,workers);expected(f,11,14,18);
  const unsigned changed_indices[]{0,2,3};for(unsigned i:changed_indices){C347_CHECK(f.data.handles[i]==s.owners[i]&&f.data.reader_calls[i]>s.reader_calls[i]);
    C347_CHECK(!f.g.current(s.references[i])&&f.g.fact(s.owners[i],t::answer_key).version!=s.answers[i].version);}
  C347_CHECK(f.data.reader_calls[1]==s.reader_calls[1]&&f.data.action_calls[1]==s.action_calls[1]);
  C347_CHECK(f.g.effective(s.owners[1]).handle==s.projections[1].handle&&f.g.fact(s.owners[1],t::answer_key).version==s.answers[1].version);
  const auto b=f.g.effective(s.owners[1]);
  C347_CHECK(f.g.bind_nested({7500,t::nested_reader,&f.data},nested_binding{{b.handle,0},3},f.nested)==result::ok);
  C347_CHECK(f.g.enqueue(f.nested)==result::ok);t::settle(f.g,workers);
  const auto n=f.g.fact(f.nested,t::nested_answer_key);C347_CHECK(n.present&&n.value.words[0]==19&&!f.g.current(s.nested_ref));
}
void partial_complete_and_default(size_t workers){
  t::phase="partial preserves omitted pending owners; complete retires unmatched";
  t::fixture f{workers};const auto s=t::save(f);
  C347_CHECK(f.g.suspend_effective_unit(f.root,17)==result::ok&&f.g.suspend_effective_unit(f.root,18)==result::ok);
  f.publish(2,false);const auto partial=f.g.effective_stream(f.root);
  C347_CHECK(partial.present&&partial.current&&!partial.complete&&partial.unit_count==2);
  t::hidden(f,s,2);t::hidden(f,s,3);f.publish(2,true);
  C347_CHECK(f.g.effective_stream(f.root).complete&&!f.g.contains(s.owners[2])&&!f.g.contains(s.owners[3]));
  f.publish(3,false);t::settle(f.g,workers);f.publish(4,true);t::settle(f.g,workers);expected(f);
  C347_CHECK(f.data.handles[2]!=s.owners[2]&&f.data.handles[3]!=s.owners[3]);
  C347_CHECK(!f.g.contains(s.projections[2].handle)&&!f.g.current(s.references[3]));
  t::phase="default effective replacement and explicit retirement do not resurrect";
  t::fixture legacy{workers,false};const auto a=legacy.data.handles[0],b=legacy.data.handles[1];
  const auto av=legacy.g.effective(a),bv=legacy.g.effective(b);legacy.data.retain[0]=legacy.data.retain[1]=false;
  // Exercise default replacement with genuinely changed source provenance.
  C347_CHECK(legacy.g.effective_origin(av.handle,0).source_revision==1&&legacy.g.effective_origin(bv.handle,1).source_revision==1);
  legacy.data.revision[0]=legacy.data.revision[1]=2;
  legacy.publish(2,true);C347_CHECK(!legacy.g.contains(a)&&!legacy.g.contains(b)&&!legacy.g.contains(av.handle)&&!legacy.g.contains(bv.handle));
  C347_CHECK(legacy.data.handles[0]!=a&&legacy.data.handles[1]!=b);t::settle(legacy.g,workers);
  const auto replacement_a=legacy.g.effective(legacy.data.handles[0]),replacement_b=legacy.g.effective(legacy.data.handles[1]);
  const auto origin_a=legacy.g.effective_origin(replacement_a.handle,0),origin_b=legacy.g.effective_origin(replacement_b.handle,1);
  C347_CHECK(replacement_a.present&&replacement_b.present&&origin_a.source_backed&&origin_b.source_backed&&origin_a.source_identity==0&&origin_b.source_identity==__UINT64_MAX__&&origin_a.source_revision==2&&origin_b.source_revision==2);
  C347_CHECK(legacy.g.fact(legacy.data.handles[0],t::answer_key).value.words[0]==10&&legacy.g.fact(legacy.data.handles[1],t::answer_key).value.words[0]==16);
  legacy.data.retain[0]=legacy.data.retain[1]=true;
  const auto stable=legacy.data.handles[0],retired=legacy.data.handles[1];const auto answer=legacy.g.fact(stable,t::answer_key);
  C347_CHECK(legacy.g.retire_effective_unit(legacy.root,__UINT64_MAX__)==result::ok&&!legacy.g.contains(retired));
  legacy.publish(2,true);t::settle(legacy.g,workers);
  C347_CHECK(legacy.data.handles[0]==stable&&legacy.g.fact(stable,t::answer_key).version==answer.version);
  C347_CHECK(legacy.data.handles[1]!=retired&&!legacy.g.contains(retired));
}
void preflight(size_t workers){
  t::phase="geometry and byte-budget preflight preserve installed source and authority";
  t::fixture f{workers};const auto s=t::save(f);const auto rev=f.g.source_revision(),top=f.g.topology_revision();
  const auto before=f.g.counters();token overlap[]{{token_kind::identifier,{0,4}},{token_kind::punctuation,{3,5}}};
  C347_CHECK(f.g.update_source_chunk(f.root,literal("next;\n"),{overlap,2,false,nullptr,0})==result::invalid_argument);
  t::exact(f,s);C347_CHECK(f.g.source_revision()==rev&&f.g.topology_revision()==top&&equal(f.g.source(),literal("host;\n")));
  char oversized[80];::memset(oversized,'x',sizeof oversized);oversized[78]=';';oversized[79]='\n';
  token large[]{{token_kind::identifier,{0,78}},{token_kind::punctuation,{78,79}}};
  C347_CHECK(f.g.update_source_chunk(f.root,{oversized,sizeof oversized},{large,2,false,nullptr,0})==result::exhausted);
  t::exact(f,s);C347_CHECK(f.g.source_revision()==rev&&f.g.topology_revision()==top&&equal(f.g.source(),literal("host;\n")));
  token valid[]{{token_kind::identifier,{0,4}},{token_kind::punctuation,{4,5}}};
  C347_CHECK(f.g.update_source_chunk(s.owners[0],literal("next;\n"),{valid,2,false,nullptr,0})!=result::ok);
  t::exact(f,s);const auto after=f.g.counters();
  C347_CHECK(after.effective_source_resident==before.effective_source_resident&&after.effective_source_copy_bytes==before.effective_source_copy_bytes&&after.effective_input_retirements==before.effective_input_retirements);
  C347_CHECK(f.update("next;\n")==result::ok&&f.g.contains(f.root));
  for(unsigned i=0;i<4;++i){t::hidden(f,s,i);}
  t::restore_prefixes(f);t::exact(f,s);t::settle(f.g,workers);t::exact(f,s);
}
struct owned_result {fact_value facts[4]{};effective_origin_view origins[4]{};char words[4][8]{};};
void ordinary_edits_and_owned_lifetime(size_t workers){
  t::phase="ordinary replace refusal/change and owned copies after root retirement";owned_result owned{};
  {t::fixture f{workers};const auto s=t::save(f);
    for(unsigned i=0;i<4;++i){owned.facts[i]=s.answers[i].value;owned.origins[i]=f.g.effective_origin(s.projections[i].handle,i==1?1:0);
      const auto word=f.g.effective_text(s.projections[i].handle,0);
      C347_CHECK(word.size<sizeof owned.words[i]);::memcpy(owned.words[i],word.data,word.size);}
    const auto rev=f.g.source_revision();token lexical[]{{token_kind::identifier,{0,5}},{token_kind::punctuation,{5,6}}};
    C347_CHECK(f.g.replace(f.g.source().size+1,0,literal("x"),{lexical,2,false,nullptr,0})==result::invalid_argument);
    t::exact(f,s);C347_CHECK(f.g.source_revision()==rev);
    C347_CHECK(f.g.replace(0,f.g.source().size,literal("newer;\n"),{lexical,2,false,nullptr,0})==result::ok);
    for(unsigned i=0;i<4;++i){C347_CHECK(!f.g.contains(s.projections[i].handle)&&!f.g.current(s.references[i])&&!f.g.fact(s.owners[i],t::answer_key).present);}
    // No assertion about the raw root's slot/generation policy for replace().
  }
  const uint64_t values[]{10,16,13,17};const char* words[]{"red","oak","sum","tail"};
  for(unsigned i=0;i<4;++i){C347_CHECK(owned.facts[i].words[0]==values[i]&&owned.facts[i].words[1]==t::ids[i]&&::strcmp(owned.words[i],words[i])==0);
    const auto& origin=owned.origins[i];C347_CHECK(origin.source_backed&&origin.source_identity==t::ids[i]&&origin.source_revision==1&&origin.origin==(i==1?950:900)+i&&origin.support.version);}
  {t::fixture f{workers};const auto s=t::save(f);const auto root=f.root;
    token input[]{{token_kind::identifier,{0,5}},{token_kind::punctuation,{5,6}}};
    C347_CHECK(f.g.set_source(literal("final;\n"),{input,2,false,nullptr,0})==result::ok&&!f.g.contains(root));
    for(unsigned i=0;i<4;++i)C347_CHECK(!f.g.contains(s.owners[i])&&!f.g.contains(s.projections[i].handle)&&!f.g.current(s.references[i]));
  }
}
}
int main(){
  const size_t worker_counts[]{1,4};for(size_t workers:worker_counts){
    transitive_suspend(workers);root_edit_and_tickets(workers);checkpoints_and_noops(workers);
    changed_input(workers);partial_complete_and_default(workers);preflight(workers);ordinary_edits_and_owned_lifetime(workers);
    ::printf("Core347 ORIGINAL workers=%zu identities=zero/fullwidth pending_authority=direct/transitive/nested exact_resume=storage/versions/no_rerun changed_readers=10:13:17->11:14:18 preflight=recovered retirement=owned_copies\n",workers);
  }
  ::puts("Core347 ORIGINAL root-edit/retention PASS kernel_inputs_only no_C_semantics_no_unbounded_race_claim");
}
