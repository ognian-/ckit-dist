#include <ckit/core.hpp>
#include "../src/framing.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
#define CHECK(x) do{if(!(x)){fprintf(stderr,"%s:%d %s failed\n",__FILE__,__LINE__,#x);abort();}}while(false)
namespace framing=ckit::framing_detail;using mode=ckit::coarse_mode;using event=framing::token_event;
constexpr uint64_t stamped=9811,selected=9812;
struct fixture{uint64_t calls[32]{};};
ckit::options options(){ckit::options out{};out.mode=mode::c_units;out.initial_candidates=7;out.budget.source_bytes=4096;out.budget.tokens=256;out.budget.regions=16;out.budget.rules=2;out.budget.facts=128;out.budget.memory_bytes=4*1024*1024;return out;}
void stamp(ckit::context& c,ckit::delta& d,void* opaque)noexcept{if(c.subject().parent){ckit::fact_value ready{};if(!c.require(c.subject().parent,selected,ready)){d.block();return;}}auto& seen=*static_cast<fixture*>(opaque);CHECK(c.subject().handle.slot<32);++seen.calls[c.subject().handle.slot];ckit::fact_value value{};value.words[0]=c.token_count();value.words[1]=uint64_t(c.subject().kind);CHECK(d.emit(stamped,value));d.complete();}
void choose(ckit::context&,ckit::delta& d,void*)noexcept{ckit::fact_value value{};value.words[0]=1;CHECK(d.emit(selected,value));d.carve_source(true);d.complete();}
void install(ckit::graph& g,fixture& f,uint32_t* index=nullptr){CHECK(g.valid()&&g.add_rule({9813,stamp,&f,~ckit::kind_mask(ckit::region_kind::source_chunk)},index)==ckit::result::ok);}
void settle(ckit::graph& g,size_t workers){for(unsigned i=0;i<16;++i){const auto report=g.run(workers);CHECK(report.status==ckit::result::ok);if(!report.topology_changed)return;}CHECK(false);}
ckit::region_handle named(ckit::graph const& g,const char* name){for(size_t i=0;i<g.region_count();++i){const auto r=g.region(i);if(r.kind!=ckit::region_kind::source_chunk&&r.token_count&&ckit::equal(g.token_text(g.region_token(r.handle,0)),ckit::literal(name)))return r.handle;}CHECK(false);return {};}
size_t locate(ckit::text_view text,const char* needle){const auto n=strlen(needle);for(size_t i=0;i<=text.size&&n<=text.size-i;++i)if(!memcmp(text.data+i,needle,n))return i;return __SIZE_MAX__;}
ckit::result framed(ckit::text_view source,ckit::token const*,size_t,ckit::span* spans,size_t cap,size_t& count,void*)noexcept{count=0;const auto begin=locate(source,"/*<*/"),end=locate(source,"/*>*/");if(begin==__SIZE_MAX__&&end==__SIZE_MAX__)return ckit::result::ok;if(begin==__SIZE_MAX__||end==__SIZE_MAX__||begin+5>end)return ckit::result::invalid_argument;if(!cap)return ckit::result::exhausted;spans[count++]={begin+5,end};return ckit::result::ok;}

void authored_close_deferral_and_preserved_priorities(){
  struct row{mode language;event token;bool directive,error,next;int braces;bool expected;};const row cases[]{
    {mode::c_units,event::close_brace,false,false,false,0,true},{mode::c_units,event::close_brace,false,false,true,0,false},
    {mode::c_units,event::close_brace,false,true,true,0,true},{mode::commands,event::close_brace,false,false,true,0,false},
    {mode::c_units,event::close_brace,true,false,true,0,false},{mode::c_units,event::semicolon,false,false,true,0,true},
    {mode::c_units,event::close_brace,false,false,true,1,false},{mode::c_units,event::close_brace,false,false,false,1,false}};
  for(auto row:cases){framing::observations in{};in.mode=row.language;in.event=row.token;in.started=true;in.directive=row.directive;in.had_brace=true;in.structural_error=row.error;in.braces=row.braces;in.next_significant_is_semicolon=row.next;bool out=!row.expected;CHECK(framing::boundary_after(in,out)&&out==row.expected);}
  puts("brace_semicolon: authored normal C-unit close defers only for following semicolon; structural errors, commands, directives and nesting retain policy");
}
void actual_neutral_regions_trivia_and_incremental_retirement(size_t workers){
  fixture f{};ckit::graph g{options()};uint32_t leaf{};install(g,f,&leaf);
  constexpr char source[]="shape {\"};\" [1,{2}]}; after();";CHECK(g.set_source(ckit::literal(source))==ckit::result::ok);settle(g,workers);CHECK(g.region_count()==2);const auto shape=named(g,"shape");const auto r=g.inspect(shape);CHECK(r.kind==ckit::region_kind::block&&r.token_count==12&&g.grammarlet_count(shape)==4&&r.source.end==size_t(strstr(source,"; after")-source)+1&&ckit::equal(g.token_text(g.region_token(shape,r.token_count-1)),ckit::literal(";")));
  constexpr char trivia[]="blob {x}/*comment*/\n; func(){} tail;";CHECK(g.set_source(ckit::literal(trivia))==ckit::result::ok);settle(g,workers);CHECK(g.region_count()==3&&g.inspect(named(g,"blob")).source.end==size_t(strstr(trivia,"; func")-trivia)+1&&g.inspect(named(g,"func")).kind==ckit::region_kind::block&&g.inspect(named(g,"tail")).kind==ckit::region_kind::declaration);
  CHECK(g.set_source(ckit::literal("keep; shape{x}"))==ckit::result::ok);settle(g,workers);const auto keep=named(g,"keep"),old=named(g,"shape");const auto saved=g.fact(keep,stamped);const auto calls=f.calls[keep.slot];ckit::delta stale;CHECK(g.prepare(leaf,old,stale)==ckit::result::ok);
  CHECK(g.append(ckit::literal(";"))==ckit::result::ok&&!g.contains(old));settle(g,workers);const auto replacement=named(g,"shape");CHECK(replacement!=old&&g.commit(stale)==ckit::result::stale&&g.region_count()==2&&g.contains(keep)&&g.fact(keep,stamped).version==saved.version&&f.calls[keep.slot]==calls);
  CHECK(g.set_source(ckit::literal("pending {x"))==ckit::result::ok&&g.region(0).state==ckit::availability::need_input);settle(g,workers);CHECK(!g.fact(g.region(0).handle,stamped).present);CHECK(g.append(ckit::literal("}\n;"))==ckit::result::ok);settle(g,workers);CHECK(g.region_count()==1&&g.inspect(named(g,"pending")).state==ckit::availability::complete);
  puts("brace_semicolon: neutral nested/quoted shape has literal12 tokens/4 grammarlets and one semicolon owner; trivia join/function boundary, append NeedInput repair, retired owner/stale proposal and independent keep fact");
}
void opaque_source_range_fence_and_real_children(size_t workers){
  fixture f{};auto config=options();config.frame_source=framed;ckit::graph g{config};install(g,f);CHECK(g.add_rule({9814,choose,nullptr,ckit::kind_mask(ckit::region_kind::source_chunk)})==ckit::result::ok);
  constexpr char source[]="outside {x} /*<*/; inside {y};/*>*/ after;";CHECK(g.set_source(ckit::literal(source))==ckit::result::ok);settle(g,workers);CHECK(g.region_count()==5);const auto outside=named(g,"outside"),inside=named(g,"inside"),empty=named(g,";");
  CHECK(g.inspect(outside).source.end==size_t(strchr(source,'}')-source)+1&&!g.inspect(outside).parent&&g.inspect(inside).parent&&g.inspect(empty).parent==g.inspect(inside).parent);
  const auto owner=g.inspect(inside).parent;const auto visible=g.source_visibility(owner);CHECK(visible.present&&visible.selected&&visible.child_count==2&&g.inspect(inside).source.end==size_t(strstr(source,";/*>*/")-source)+1&&g.fact(inside,stamped).present);
  puts("brace_semicolon: close-brace lookahead stays inside active carve range; opaque source owns real semicolon and merged-brace children, no cross-frame consumption");
}
void region_budget_failure_preserves_previous_complete_owners(){
  fixture f{};auto config=options();config.budget.regions=2;ckit::graph g{config};install(g,f);CHECK(g.set_source(ckit::literal("keep; shape{x};"))==ckit::result::ok);settle(g,4);const auto keep=named(g,"keep"),shape=named(g,"shape");const auto before=g.fact(shape,stamped),kept=g.fact(keep,stamped);const auto revision=g.source_revision(),topology=g.topology_revision();
  CHECK(g.append(ckit::literal(" more;"))==ckit::result::exhausted&&g.source_revision()==revision&&g.topology_revision()==topology&&ckit::equal(g.source(),ckit::literal("keep; shape{x};"))&&g.contains(keep)&&g.contains(shape)&&g.fact(shape,stamped).version==before.version&&g.fact(keep,stamped).version==kept.version);
  puts("brace_semicolon: two actual owners fit unchanged quota; attempted third region exhausts atomically before source/topology/fact mutation");
}
}
int main(){authored_close_deferral_and_preserved_priorities();actual_neutral_regions_trivia_and_incremental_retirement(1);actual_neutral_regions_trivia_and_incremental_retirement(4);opaque_source_range_fence_and_real_children(1);opaque_source_range_fence_and_real_children(4);region_budget_failure_preserves_previous_complete_owners();puts("Brace-semicolon framing: PASS");}
