#include "grammar_detail.hpp"

namespace ckit::grammar::detail {
bool valid_token_kind(ckit::token_kind kind) noexcept {
  return unsigned(kind) <= unsigned(ckit::token_kind::newline);
}
bool valid_text(text_view text) noexcept { return text.data || !text.size; }

namespace {
struct syntax_preflight {
  terminal_bindings const& bindings;
  bool group_bound{};
  uint32_t active{}, complete{};
  bool family(size_t index) noexcept {
    if(index>=bindings.family_count)return false;
    const auto bit=uint32_t{1}<<index;
    if(active&bit)return false;
    if(complete&bit)return true;
    active|=bit;
    if(!description(bindings.families[index],true))return false;
    active&=~bit;complete|=bit;return true;
  }
  bool description(syntax_description const& description,bool child) noexcept {
    if(!description.alternatives||!description.count||
       description.count>max_alternatives||(child&&description.whole))return false;
    size_t atoms{};
    for(size_t i=0;i<description.count;++i) {
      auto const& production=description.alternatives[i];
      if(!production.atoms||!production.count||production.count>max_atoms-atoms)return false;
      atoms+=production.count;
      uint32_t captures{};bool consumes{};
      for(size_t j=0;j<production.count;++j) {
        auto const& atom=production.atoms[j];
        if(unsigned(atom.kind)>unsigned(atom_kind::closed_group)||
           !valid_token_kind(atom.token)||!valid_text(atom.literal))return false;
        if(atom.capture!=no_capture) {
          if(atom.capture>=max_captures)return false;
          const auto bit=uint32_t{1}<<atom.capture;
          if(captures&bit)return false;
          captures|=bit;
        }
        switch(atom.kind) {
          case atom_kind::literal:
            if(!atom.literal.size)return false;
            break;
          case atom_kind::token_kind:break;
          case atom_kind::native_terminal:
            if(!bindings.test||atom.terminal>=bindings.count)return false;
            break;
          case atom_kind::remainder:
            if(child||atom.lookahead||j+1!=production.count)return false;
            break;
          case atom_kind::family:
            if(!family(atom.terminal))return false;
            break;
          case atom_kind::closed_group:
            if(!group_bound||atom.terminal<=uint16_t(grammarlet_kind::region)||
               atom.terminal>uint16_t(grammarlet_kind::braces))return false;
            break;
        }
        consumes|=!atom.lookahead;
      }
      if(child&&!consumes)return false;
    }
    return true;
  }
};
} // namespace
bool syntax_valid(syntax_description const& description,
                  terminal_bindings const& bindings,bool group_bound) noexcept {
  if(bindings.family_count>max_alternatives||(bindings.family_count&&!bindings.families))return false;
  syntax_preflight checked{bindings,group_bound};
  for(size_t i=0;i<bindings.family_count;++i)if(!checked.family(i))return false;
  return checked.description(description,false);
}

bool clauses_valid(clause const* clauses, size_t count, size_t input_count) noexcept {
  if (input_count > max_inputs || !clauses || !count || count > max_alternatives)
    return false;
  for (size_t i = 0; i < count; ++i) {
    auto const& clause = clauses[i];
    if (clause.count > max_predicates || (clause.count && !clause.predicates) ||
        (clause.copy_input != no_input && clause.copy_input >= input_count))
      return false;
    for (size_t j = 0; j < clause.count; ++j) {
      auto const& predicate = clause.predicates[j];
      if (predicate.input >= input_count || predicate.word >= 16 ||
          (predicate.value & ~predicate.mask)) return false;
    }
  }
  return true;
}

} // namespace ckit::grammar::detail

namespace ckit::grammar {
using detail::valid_token_kind;
using detail::valid_text;
using detail::syntax_valid;
using detail::clauses_valid;

namespace {
struct syntax_continuation {
  production const* parent{};
  size_t next_atom{}, begin{};
  atom const* reference{};
  syntax_match const* candidate{};
  syntax_continuation const* outer{};
};
struct syntax_execution {
  token_stream const& stream;
  terminal_bindings const& bindings;
  size_t end{},maximum_steps{},steps{};
  bool whole{},incomplete{};
  status failure{status::matched};
  syntax_matches staged{};
  void finish(size_t cursor,syntax_match* candidate,syntax_continuation const* continuation) noexcept {
    if(continuation) {
      if(cursor<=continuation->begin){failure=status::invalid;return;}
      syntax_match copied{};syntax_match* parent{};
      if(continuation->candidate) {
        copied=*continuation->candidate;parent=&copied;
        if(continuation->reference->capture!=no_capture)
          copied.captures[continuation->reference->capture]={continuation->begin,cursor,true};
      }
      sequence(*continuation->parent,continuation->next_atom,
        continuation->reference->lookahead?continuation->begin:cursor,parent,continuation->outer);
      return;
    }
    if(whole&&cursor!=end)return;
    if(staged.count==max_alternatives){failure=status::exhausted;return;}
    candidate->consumed=cursor;staged.matches[staged.count++]=*candidate;
  }
  void sequence(production const& production,size_t position,size_t cursor,
      syntax_match* candidate,syntax_continuation const* continuation) noexcept {
    for(;position<production.count;++position) {
      if(failure!=status::matched)return;
      if(steps==maximum_steps){failure=status::exhausted;return;}
      ++steps;
      if(cursor==end){incomplete=true;return;}
      auto const& atom=production.atoms[position];
      if(atom.kind==atom_kind::family) {
        const syntax_continuation next{&production,position+1,cursor,&atom,candidate,continuation};
        auto const& family=bindings.families[atom.terminal];
        for(size_t i=0;i<family.count&&failure==status::matched;++i)
          sequence(family.alternatives[i],0,cursor,nullptr,&next);
        return;
      }
      size_t next=cursor+1;bool recognized{};
      if(atom.kind==atom_kind::remainder){recognized=true;next=end;}
      else {
        const auto token=stream.at(stream.user,cursor);
        if(!valid_token_kind(token.kind)||!valid_text(token.text)){failure=status::invalid;return;}
        switch(atom.kind) {
          case atom_kind::literal:recognized=equal(token.text,atom.literal);break;
          case atom_kind::token_kind:recognized=token.kind==atom.token;break;
          case atom_kind::native_terminal:
            recognized=bindings.test(bindings.user,atom.terminal,stream,cursor);break;
          case atom_kind::closed_group: {
            group_extent extent{};
            const auto requested=grammarlet_kind(atom.terminal);
            const auto result=stream.group(stream.user,cursor,stream.count,requested,extent);
            if(result==status::need_input){incomplete=true;return;}
            if(result==status::no_match)return;
            if(result!=status::matched||extent.kind!=requested||extent.begin!=cursor||
               extent.end<=cursor||extent.end>end){failure=status::invalid;return;}
            next=extent.end;recognized=true;break;
          }
          case atom_kind::remainder:case atom_kind::family:break;
        }
      }
      if(!recognized)return;
      if(candidate&&atom.capture!=no_capture)candidate->captures[atom.capture]={cursor,next,true};
      if(!atom.lookahead)cursor=next;
    }
    finish(cursor,candidate,continuation);
  }
};
} // namespace
status match(syntax_description const& description, token_stream const& stream,
             size_t begin, size_t end, syntax_matches& output,
             terminal_bindings bindings, size_t maximum_steps) noexcept {
  if(begin>end||end>stream.count||(stream.count&&!stream.at)||maximum_steps>max_steps||
     !syntax_valid(description,bindings,bool(stream.group)))return status::invalid;
  syntax_execution execution{stream,bindings,end,maximum_steps,0,description.whole};
  for(size_t i=0;i<description.count&&execution.failure==status::matched;++i) {
    auto const& production=description.alternatives[i];
    syntax_match candidate{};candidate.id=production.id;candidate.candidates=production.candidates;
    execution.sequence(production,0,begin,&candidate,nullptr);
  }
  if(execution.failure!=status::matched)return execution.failure;
  output=execution.staged;
  if(output.count)return status::matched;
  return execution.incomplete?status::need_input:status::no_match;
}

status select_clause(clause const* clauses, size_t clause_count,
                     input_view const* inputs, size_t input_count,
                     size_t& selected_clause) noexcept {
  if ((input_count && !inputs) || !clauses_valid(clauses, clause_count, input_count))
    return status::invalid;
  bool missing{};
  for (size_t i = 0; i < input_count; ++i) {
    auto const& input = inputs[i];
    if (input.enabled && input.present && !input.value) return status::invalid;
    missing |= input.enabled && !input.present;
  }
  if (missing) return status::blocked;
  for (size_t i = 0; i < clause_count; ++i) {
    auto const& clause = clauses[i];
    bool selected = clause.copy_input == no_input || inputs[clause.copy_input].enabled;
    for (size_t j = 0; selected && j < clause.count; ++j) {
      auto const& predicate = clause.predicates[j];
      auto const& input = inputs[predicate.input];
      selected = input.enabled &&
        (input.value->words[predicate.word] & predicate.mask) == predicate.value;
    }
    if (selected) { selected_clause = i; return status::matched; }
  }
  return status::no_match;
}

} // namespace ckit::grammar
