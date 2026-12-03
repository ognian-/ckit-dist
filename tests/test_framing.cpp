#include <ckit/core.hpp>
#include "../src/framing.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
[[noreturn]] void failed(const char* expression,int line) noexcept {
  fprintf(stderr,"test_framing:%d: %s\n",line,expression);abort();
}
#define REQUIRE(x) do { if(!(x))failed(#x,__LINE__); } while(false)
namespace framing=ckit::framing_detail;
using mode=ckit::coarse_mode;
using event=framing::token_event;
constexpr mode languages[]{mode::commands,mode::c_units};
constexpr bool custom_modes[]{false,true};

void literal_token_and_policy_matrices() {
  struct lexical {ckit::token_kind kind;const char* text;event expected;};
  const lexical tokens[]{
    {ckit::token_kind::newline,"\n",event::newline},
    {ckit::token_kind::punctuation,";",event::semicolon},
    {ckit::token_kind::punctuation,"#",event::hash},
    {ckit::token_kind::identifier,"#",event::other},
    {ckit::token_kind::punctuation,"%:",event::hash},
    {ckit::token_kind::identifier,"%:",event::other},
    {ckit::token_kind::punctuation,"}",event::close_brace},
    {ckit::token_kind::punctuation,"%>",event::close_brace},
    {ckit::token_kind::quoted,"\";}#\"",event::other},
    {ckit::token_kind::identifier,"name",event::other},
    {ckit::token_kind::integer,"123",event::other},
    {ckit::token_kind::punctuation,"(",event::other},
    {ckit::token_kind::punctuation,";;",event::other}};
  for(const auto& t:tokens){event out=event::hash;REQUIRE(framing::classify_token(t.kind,ckit::literal(t.text),out)&&out==t.expected);}
  for(const auto language:languages){
    framing::token_observation observed{};
    REQUIRE(framing::classify_token(ckit::token_kind::punctuation,ckit::literal("%>"),observed,language));
    const bool c=language==mode::c_units;
    REQUIRE(observed.event==(c?event::close_brace:event::other)&&observed.delimiter==(c?'}':0));
  }
  event out=event::hash;
  REQUIRE(framing::classify_token(ckit::token_kind::newline,{nullptr,0},out)&&out==event::newline);
  REQUIRE(framing::classify_token(ckit::token_kind::identifier,{nullptr,0},out)&&out==event::other);
  out=event::hash;
  REQUIRE(!framing::classify_token(static_cast<ckit::token_kind>(255),{"x",1},out)&&out==event::hash);
  REQUIRE(!framing::classify_token(ckit::token_kind::identifier,{nullptr,1},out)&&out==event::hash);

  const event events[]{event::newline,event::semicolon,event::hash,event::close_brace,event::other};
  using start=framing::start_action;
  const start starts[2][5]{{start::skip,start::skip,start::ordinary,start::ordinary,start::ordinary},
    {start::skip,start::ordinary,start::directive,start::ordinary,start::ordinary}};
  const ckit::region_kind kinds[2][4]{{ckit::region_kind::command,ckit::region_kind::command,ckit::region_kind::command,ckit::region_kind::command},
    {ckit::region_kind::declaration,ckit::region_kind::directive,ckit::region_kind::block,ckit::region_kind::directive}};
  for(unsigned m=0;m<2;++m){for(unsigned i=0;i<5;++i){framing::observations o{};o.mode=m?mode::c_units:mode::commands;o.event=events[i];
      start selected{};REQUIRE(framing::start(o,selected)&&selected==starts[m][i]);}
    for(unsigned flags=0;flags<4;++flags){framing::observations o{};o.mode=m?mode::c_units:mode::commands;o.directive=bool(flags&1);o.had_brace=bool(flags&2);
      ckit::region_kind kind{};REQUIRE(framing::classify_region(o,kind)&&kind==kinds[m][flags]);}}
  // The four mechanical prerequisites are independent; only all four flush.
  const bool flush[16]{false,false,false,false,false,false,false,false,false,false,false,false,false,false,false,true};
  for(unsigned flags=0;flags<16;++flags){framing::observations o{};o.mode=mode::c_units;o.started=bool(flags&1);o.directive=bool(flags&2);
    o.custom_frames=bool(flags&4);o.physical_line_crossed=bool(flags&8);bool selected=true;
    REQUIRE(framing::flush_before(o,selected)&&selected==flush[flags]);}
  struct boundary {mode language;event token;int p,q,b;bool directive,brace,error,expected;};
  const boundary boundaries[]{
    {mode::commands,event::newline,0,0,0,false,false,false,true},
    {mode::commands,event::semicolon,0,0,0,false,false,false,true},
    {mode::commands,event::close_brace,0,0,0,false,true,false,false},
    {mode::commands,event::hash,0,0,0,false,false,false,false},
    {mode::commands,event::semicolon,1,0,0,false,false,false,false},
    {mode::commands,event::newline,0,1,0,false,false,false,false},
    {mode::commands,event::semicolon,0,0,1,false,true,false,false},
    {mode::commands,event::newline,1,1,1,false,true,true,true},
    {mode::c_units,event::newline,0,0,0,true,false,false,true},
    {mode::c_units,event::semicolon,0,0,0,true,false,false,false},
    {mode::c_units,event::close_brace,0,0,0,true,false,false,false},
    {mode::c_units,event::newline,0,0,0,false,false,false,false},
    {mode::c_units,event::semicolon,0,0,0,false,false,false,true},
    {mode::c_units,event::close_brace,0,0,0,false,true,false,true},
    {mode::c_units,event::close_brace,0,0,0,false,false,false,false},
    {mode::c_units,event::semicolon,1,0,0,false,false,false,false},
    {mode::c_units,event::semicolon,0,1,0,false,false,false,false},
    {mode::c_units,event::semicolon,1,1,0,false,false,true,true},
    {mode::c_units,event::semicolon,1,1,1,false,true,true,false},
    {mode::c_units,event::semicolon,-1,0,0,false,false,true,true}};
  for(const auto& row:boundaries){framing::observations o{};o.mode=row.language;o.event=row.token;o.parentheses=row.p;o.brackets=row.q;o.braces=row.b;
    o.directive=row.directive;o.had_brace=row.brace;o.structural_error=row.error;bool selected=!row.expected;
    REQUIRE(framing::boundary_after(o,selected)&&selected==row.expected);}
  struct ending {mode language;bool directive,custom,unfinished;int p,q,b;bool incomplete,physical;};
  const ending endings[]{
    {mode::commands,false,false,false,0,0,0,true,false},
    {mode::commands,false,false,true,0,0,0,true,false},
    {mode::c_units,false,false,false,0,0,0,true,false},
    {mode::c_units,true,false,false,0,0,0,false,false},
    {mode::c_units,true,true,false,0,0,0,false,true},
    {mode::c_units,true,true,true,0,0,0,true,true},
    {mode::c_units,false,true,false,1,0,0,true,false},
    {mode::c_units,false,true,false,0,0,1,true,false}};
  for(const auto& row:endings){framing::observations o{};o.mode=row.language;o.started=true;o.directive=row.directive;o.custom_frames=row.custom;o.unfinished=row.unfinished;
    o.parentheses=row.p;o.brackets=row.q;o.braces=row.b;framing::eof_decision selected{};
    REQUIRE(framing::finish_eof(o,selected)&&selected.incomplete==row.incomplete&&selected.physical_end==row.physical);}
  puts("framing: literal token/start/kind/flush/boundary/EOF matrices use actual syntax and meaning engines");
}

constexpr uint64_t stamped=9701,gate=9702,selected=9703;
struct fixture {uint64_t calls[32]{};};
ckit::options options(mode language=mode::commands) {
  ckit::options o{};o.mode=language;o.initial_candidates=7;o.budget.source_bytes=4096;
  o.budget.tokens=256;o.budget.regions=24;o.budget.rules=2;o.budget.facts=128;o.budget.memory_bytes=4*1024*1024;return o;
}
// Kernel-only readiness/visibility fixtures. No C or scripting acceptance is
// claimed; language consumers independently validate the framed source.
void stamp(ckit::context& c,ckit::delta& d,void* opaque) noexcept {
  if(c.subject().parent){ckit::fact_value ready{};if(!c.require(c.subject().parent,selected,ready)){d.block();return;}}
  auto& f=*static_cast<fixture*>(opaque);REQUIRE(c.subject().handle.slot<32);++f.calls[c.subject().handle.slot];
  ckit::fact_value v{};v.words[0]=c.token_count();v.words[1]=uint64_t(c.subject().kind);
  REQUIRE(d.emit(stamped,v));d.narrow(3);d.complete();
}
void choose(ckit::context& c,ckit::delta& d,void*) noexcept {
  ckit::fact_value v{};if(!c.require({},gate,v)){d.block();return;}REQUIRE(d.emit(selected,v));d.carve_source(v.words[0]!=0);d.complete();
}
void install(ckit::graph& g,fixture& f,uint32_t* stamp_index=nullptr) {
  REQUIRE(g.valid());REQUIRE(g.add_rule({9711,stamp,&f,~ckit::kind_mask(ckit::region_kind::source_chunk)},stamp_index)==ckit::result::ok);
}
void settle(ckit::graph& g,size_t workers=4) {
  for(unsigned i=0;i<16;++i){const auto report=g.run(workers);REQUIRE(report.status==ckit::result::ok);if(!report.topology_changed)return;}
  failed("finite source framing settles",__LINE__);
}
ckit::region_handle named(const ckit::graph& g,const char* text) {
  for(size_t i=0;i<g.region_count();++i){const auto r=g.region(i);if(r.kind!=ckit::region_kind::source_chunk&&r.token_count&&
      ckit::equal(g.token_text(g.region_token(r.handle,0)),ckit::literal(text)))return r.handle;}
  failed("expected source region",__LINE__);
}
ckit::region_handle chunk(const ckit::graph& g) {
  for(size_t i=0;i<g.region_count();++i)if(g.region(i).kind==ckit::region_kind::source_chunk)return g.region(i).handle;
  failed("expected opaque source chunk",__LINE__);
}
ckit::result empty_frame(ckit::text_view,const ckit::token*,size_t,ckit::span*,size_t,size_t& used,void*) noexcept {used=0;return ckit::result::ok;}
size_t locate(ckit::text_view text,const char* needle) {
  const auto n=strlen(needle);for(size_t i=0;i<=text.size&&n<=text.size-i;++i)if(!memcmp(text.data+i,needle,n))return i;return __SIZE_MAX__;
}
ckit::result one_frame(ckit::text_view text,const ckit::token*,size_t,ckit::span* spans,size_t capacity,size_t& used,void*) noexcept {
  used=0;const auto begin=locate(text,"/*<*/"),end=locate(text,"/*>*/");
  if(begin==__SIZE_MAX__&&end==__SIZE_MAX__)return ckit::result::ok;
  if(begin==__SIZE_MAX__||end==__SIZE_MAX__||begin+5>end)return ckit::result::invalid_argument;
  if(!capacity)return ckit::result::exhausted;spans[0]={begin+5,end};used=1;return ckit::result::ok;
}

void actual_modes_comments_quotes_and_eof() {
  fixture f{};ckit::graph commands{options()};install(commands,f);
  REQUIRE(commands.set_source(ckit::literal(";;\nalpha(\"x;[)]\");\n beta([1,{2}]);\n"))==ckit::result::ok);settle(commands);
  REQUIRE(commands.region_count()==2);const auto a=named(commands,"alpha"),b=named(commands,"beta");
  REQUIRE(commands.inspect(a).kind==ckit::region_kind::command&&commands.inspect(a).token_count==5&&commands.grammarlet_count(a)==2);
  REQUIRE(commands.inspect(b).token_count==11&&commands.grammarlet_count(b)==4);
  REQUIRE(ckit::equal(commands.token_text(commands.region_token(a,2)),ckit::literal("\"x;[)]\"")));
  constexpr char physical[]="#define N 1/*\n*/int f(void){return 7;}\n";
  for(bool custom:custom_modes){fixture observed{};auto plan=options(mode::c_units);if(custom)plan.frame_source=empty_frame;
    ckit::graph g{plan};install(g,observed);REQUIRE(g.set_source(ckit::literal(physical))==ckit::result::ok);settle(g);
    REQUIRE(g.region_count()==(custom?2u:1u)&&g.region(0).kind==ckit::region_kind::directive);
    REQUIRE(g.region(0).source.end==(custom?size_t(strchr(physical,'\n')-physical)+1:sizeof physical-1));
    if(custom){const auto fn=named(g,"int");REQUIRE(g.inspect(fn).kind==ckit::region_kind::block&&g.inspect(fn).token_count==10);}
    REQUIRE(g.set_source(ckit::literal("#define N 1"))==ckit::result::ok);settle(g);
    REQUIRE(g.region_count()==1&&g.region(0).state==ckit::availability::complete);}
  for(mode language:languages){fixture observed{};ckit::graph g{options(language)};install(g,observed);
    REQUIRE(g.set_source(ckit::literal("pending"))==ckit::result::ok&&g.region(0).state==ckit::availability::need_input);
    settle(g);REQUIRE(g.counters().rule_calls==0);REQUIRE(g.append(ckit::literal(";"))==ckit::result::ok);settle(g);
    REQUIRE(g.region(0).state==ckit::availability::complete&&g.fact(g.region(0).handle,stamped).present);}
  puts("framing: actual command/C modes, quoted delimiters, physical comment newline and legacy directive EOF");
}

void append_mismatch_atomic_bounds_and_reuse() {
  fixture f{};ckit::graph g{options()};install(g,f);
  REQUIRE(g.set_source(ckit::literal("keep;\nload(\"part"))==ckit::result::ok);settle(g);
  const auto keep=named(g,"keep"),pending=named(g,"load");const auto saved=g.fact(keep,stamped);const auto before=g.inspect(keep);const auto calls=f.calls[keep.slot];
  REQUIRE(g.inspect(pending).state==ckit::availability::need_input&&!g.fact(pending,stamped).present);
  REQUIRE(g.append(ckit::literal(" two\");\n"))==ckit::result::ok&&!g.contains(pending));settle(g);
  REQUIRE(g.contains(keep)&&g.inspect(keep).content_version==before.content_version&&g.fact(keep,stamped).version==saved.version&&f.calls[keep.slot]==calls);
  const auto load=named(g,"load");REQUIRE(g.inspect(load).state==ckit::availability::complete&&g.grammarlet_count(load)==2);
  const auto old=g.grammarlet(load,1).handle;const auto at=locate(g.source()," two");
  REQUIRE(g.replace(at,4,ckit::literal(" three"))==ckit::result::ok&&!g.contains(load));settle(g);
  REQUIRE(g.grammarlet(named(g,"load"),1).handle!=old&&g.fact(keep,stamped).version==saved.version&&f.calls[keep.slot]==calls);
  for(mode language:languages){fixture observed{};ckit::graph broken{options(language)};install(broken,observed);
    REQUIRE(broken.set_source(ckit::literal("[)]\n"))==ckit::result::ok&&broken.region(0).state==ckit::availability::error);
    const auto error=broken.region_diagnostic(broken.region(0).handle);REQUIRE(error.source.begin==1&&error.source.end==2&&strstr(error.message,"delimiter"));
    settle(broken);REQUIRE(broken.counters().rule_calls==0);}
  auto cap=options();cap.budget.regions=2;fixture observed{};ckit::graph limited{cap};install(limited,observed);
  REQUIRE(limited.set_source(ckit::literal("keep;"))==ckit::result::ok);settle(limited);const auto retained=named(limited,"keep");const auto fact=limited.fact(retained,stamped);const auto revision=limited.source_revision();
  REQUIRE(limited.set_source(ckit::literal("one;two;three;"))==ckit::result::exhausted);
  REQUIRE(ckit::equal(limited.source(),ckit::literal("keep;"))&&limited.contains(retained)&&limited.source_revision()==revision&&limited.fact(retained,stamped).version==fact.version);
  puts("framing: NeedInput append, structural mismatch priority, owner retirement and atomic region exhaustion");
}

void opaque_children_retire_and_recover(size_t workers) {
  fixture f{};auto plan=options(mode::c_units);plan.frame_source=one_frame;ckit::graph g{plan};uint32_t leaf{};install(g,f,&leaf);
  REQUIRE(g.add_rule({9712,choose,nullptr,ckit::kind_mask(ckit::region_kind::source_chunk)})==ckit::result::ok);
  constexpr char source[]="keep;\n/*<*/child([1]);/*>*/\nafter;\n";
  REQUIRE(g.set_source(ckit::literal(source))==ckit::result::ok);settle(g,workers);const auto parent=chunk(g),keep=named(g,"keep");
  REQUIRE(g.inspect(parent).state==ckit::availability::blocked&&!g.source_visibility(parent).present&&g.grammarlet_count(parent)==1);
  ckit::fact_value enabled{};enabled.words[0]=1;REQUIRE(g.publish_fact({},gate,enabled)==ckit::result::ok);settle(g,workers);
  const auto child=named(g,"child");const auto stable=g.fact(keep,stamped);const auto calls=f.calls[keep.slot];
  REQUIRE(g.inspect(child).parent==parent&&g.grammarlet_count(child)==3&&g.source_visibility(parent).selected&&g.source_visibility(parent).child_count==1);
  ckit::delta stale;REQUIRE(g.prepare(leaf,child,stale)==ckit::result::ok);enabled.words[0]=0;
  REQUIRE(g.publish_fact({},gate,enabled)==ckit::result::ok);settle(g,workers);
  REQUIRE(!g.contains(child)&&g.commit(stale)==ckit::result::stale&&g.source_visibility(parent).present&&!g.source_visibility(parent).selected&&!g.source_visibility(parent).child_count);
  REQUIRE(g.fact(keep,stamped).version==stable.version&&f.calls[keep.slot]==calls);
  enabled.words[0]=1;REQUIRE(g.publish_fact({},gate,enabled)==ckit::result::ok);settle(g,workers);
  const auto replacement=named(g,"child");REQUIRE(replacement!=child&&g.inspect(replacement).parent==parent&&g.grammarlet_count(replacement)==3);
  const auto revision=g.source_revision();const auto topology=g.topology_revision();
  REQUIRE(g.set_source(ckit::literal("outer( /*<*/child;/*>*/);"))==ckit::result::invalid_argument);
  REQUIRE(g.source_revision()==revision&&g.topology_revision()==topology&&g.contains(replacement)&&ckit::equal(g.source(),ckit::literal(source)));
  REQUIRE(g.set_source(ckit::literal("keep;/*<*//*>*/after;"))==ckit::result::ok);settle(g,workers);
  const auto empty=g.source_visibility(chunk(g));REQUIRE(empty.present&&empty.selected&&empty.child_count==0);
}
} // namespace
int main(){literal_token_and_policy_matrices();actual_modes_comments_quotes_and_eof();append_mismatch_atomic_bounds_and_reuse();
  opaque_children_retire_and_recover(1);opaque_children_retire_and_recover(4);puts("source framing grammar tests passed");}
