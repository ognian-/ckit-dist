#include "grammar_detail.hpp"

namespace ckit::grammar {
namespace {
// Whole-program preflight sees the same optional geometry binding as match(),
// before any expression observation/leaf callback can run.
struct validation_callbacks : expression_callbacks {token_stream const& stream;};
bool phase_valid(operand_phase phase) noexcept {
  return phase==operand_phase::prefix||phase==operand_phase::primary;
}
bool description_valid(syntax_description const& description,bool empty,bool closing,
    terminal_bindings const& terminals,size_t& alternatives,size_t& atoms,bool group_bound) noexcept {
  if(!description.count)
    return empty&&!description.alternatives&&!description.whole;
  if(description.whole||!detail::syntax_valid(description,terminals,group_bound)||
     description.count>max_alternatives-alternatives)return false;
  alternatives+=description.count;
  for(size_t i=0;i<description.count;++i){
    auto const& head=description.alternatives[i];
    if(head.count>max_atoms-atoms)return false;
    atoms+=head.count;bool consumes{};
    for(size_t j=0;j<head.count;++j){
      auto const& atom=head.atoms[j];
      if(atom.kind==atom_kind::remainder||(closing&&atom.capture!=no_capture))return false;
      consumes|=!atom.lookahead;
    }
    if(!consumes)return false;
    for(size_t j=0;j<i;++j)
      if(description.alternatives[j].id==head.id)return false;
  }
  return true;
}
syntax_description const& phase_syntax(operand_syntax_description const& syntax,
                                      operand_phase phase) noexcept {
  return phase==operand_phase::prefix?syntax.prefixes:syntax.primaries;
}
bool operands_valid(operand_syntax_description const& syntax,
    operand_semantic_description const& semantics,validation_callbacks const& callbacks,
    bool binary_reduction,bool compositions=false) noexcept {
  if(!semantics.bindings||!semantics.binding_count||semantics.binding_count>max_alternatives||
     !detail::clauses_valid(semantics.routes,semantics.route_count,2)||
     (binary_reduction&&!callbacks.reduce))return false;
  size_t alternatives{},atoms{};
  if(!description_valid(syntax.prefixes,true,false,callbacks.terminals,alternatives,atoms,bool(callbacks.stream.group))||
     !description_valid(syntax.primaries,false,false,callbacks.terminals,alternatives,atoms,bool(callbacks.stream.group)))return false;
  if(semantics.binding_count!=syntax.prefixes.count+syntax.primaries.count)return false;
  syntax_description const* closers[max_alternatives]{};size_t closer_count{};
  for(size_t i=0;i<semantics.binding_count;++i){
    auto const& binding=semantics.bindings[i];
    if(!phase_valid(binding.phase)||unsigned(binding.form)>unsigned(operand_form::composition))return false;
    if(binding.form!=operand_form::composition&&binding.composition_index!=no_native)return false;
    auto const& heads=phase_syntax(syntax,binding.phase);size_t found{};
    for(size_t j=0;j<heads.count;++j)found+=heads.alternatives[j].id==binding.head_id;
    if(found!=1)return false;
    for(size_t j=0;j<i;++j)if(semantics.bindings[j].phase==binding.phase&&
        semantics.bindings[j].head_id==binding.head_id)return false;
    if(binding.phase==operand_phase::prefix&&binding.form!=operand_form::prefix)return false;
    if(binding.form==operand_form::atom){
      if(binding.before_action!=no_native||binding.value_action==no_native||binding.closing)return false;
    }else if(binding.form==operand_form::prefix){
      if(binding.value_action==no_native||binding.closing)return false;
    }else if(binding.form==operand_form::group){
      if(binding.before_action!=no_native||!binding.closing)return false;
      bool seen{};for(size_t j=0;j<closer_count;++j)seen|=closers[j]==binding.closing;
      if(!seen){
        if(!description_valid(*binding.closing,false,true,callbacks.terminals,alternatives,atoms,bool(callbacks.stream.group)))return false;
        closers[closer_count++]=binding.closing;
      }
    }else{
      if(!compositions||binding.phase!=operand_phase::primary||binding.before_action!=no_native||
         binding.value_action!=no_native||binding.closing||!callbacks.compositions||
         binding.composition_index>=callbacks.composition_count)return false;
    }
    if((binding.before_action!=no_native&&binding.before_action>=callbacks.leaf_action_count)||
       (binding.value_action!=no_native&&binding.value_action>=callbacks.leaf_action_count)||
       ((binding.before_action!=no_native||binding.value_action!=no_native)&&!callbacks.leaf))return false;
  }
  for(size_t i=0;i<semantics.route_count;++i){
    auto const& route=semantics.routes[i];
    if(route.native_action==no_native||route.native_action>=semantics.binding_count||
       route.copy_input!=no_input||route.emit||route.narrow)return false;
  }
  return true;
}
bool conditional_valid(conditional_syntax_description const& syntax,
    conditional_semantic_binding const& meaning,validation_callbacks const& callbacks) noexcept {
  if(!syntax.opener||!syntax.separator||!callbacks.reduce3||meaning.native_action==no_native||
     meaning.native_action>=callbacks.conditional_action_count||
     syntax.opener->id!=meaning.opener_id||syntax.separator->id!=meaning.separator_id)return false;
  size_t alternatives{},atoms{};
  const production* parts[]{syntax.opener,syntax.separator};
  for(auto const* part:parts){
    if(part->candidates||!description_valid({part,1,false},false,true,callbacks.terminals,alternatives,atoms,bool(callbacks.stream.group)))return false;
    for(size_t i=0;i<part->count;++i)if(part->atoms[i].lookahead)return false;
  }
  return true;
}
bool leaf_status(status result) noexcept {
  return result==status::matched||result==status::blocked||result==status::native_error;
}
bool sequence_valid(sequence_syntax_description const& syntax,
    sequence_semantic_binding const& meaning,conditional_syntax_description const& conditional,
    validation_callbacks const& callbacks) noexcept {
  if(!syntax.separator||!callbacks.reduce||meaning.native_action==no_native||
     meaning.native_action>=callbacks.binary_action_count||
     syntax.separator->id!=meaning.separator_id||syntax.separator->candidates)return false;
  size_t alternatives=2,atoms=conditional.opener->count+conditional.separator->count;
  if(!description_valid({syntax.separator,1,false},false,true,callbacks.terminals,alternatives,atoms,bool(callbacks.stream.group)))return false;
  for(size_t i=0;i<syntax.separator->count;++i)if(syntax.separator->atoms[i].lookahead)return false;
  return true;
}
bool assignment_valid(assignment_syntax_description const& syntax,
    binary_semantic_description const& meaning,conditional_syntax_description const& conditional,
    sequence_syntax_description const& sequence,validation_callbacks const& callbacks) noexcept {
  if(!syntax.operators||!syntax.count||!meaning.bindings||meaning.count!=syntax.count||!callbacks.reduce)return false;
  size_t alternatives=3,atoms=conditional.opener->count+conditional.separator->count+sequence.separator->count;
  if(!description_valid({syntax.operators,syntax.count,false},false,true,callbacks.terminals,alternatives,atoms,bool(callbacks.stream.group)))return false;
  for(size_t i=0;i<syntax.count;++i){
    const auto& op=syntax.operators[i];
    if(op.candidates)return false;
    for(size_t j=0;j<op.count;++j)if(op.atoms[j].lookahead)return false;
    size_t bindings{};
    for(size_t j=0;j<meaning.count;++j)bindings+=meaning.bindings[j].operator_id==op.id;
    if(bindings!=1)return false;
  }
  for(size_t i=0;i<meaning.count;++i)
    if(meaning.bindings[i].native_action==no_native||meaning.bindings[i].native_action>=callbacks.binary_action_count)return false;
  return true;
}
bool composition_parts_valid(composition_syntax_description const&,
    composition_semantic_description const&,validation_callbacks const&) noexcept;
bool postfix_valid(postfix_syntax_description const& syntax,postfix_semantic_binding const& meaning,
    conditional_syntax_description const& conditional,sequence_syntax_description const& sequence,
    assignment_syntax_description const& assignment,validation_callbacks const& callbacks) noexcept {
  if(!callbacks.leaf||bool(syntax.composed)!=bool(meaning.composed)||
     (!syntax.operation&&!syntax.composed))return false;
  size_t alternatives=3+assignment.count,atoms=conditional.opener->count+conditional.separator->count+sequence.separator->count;
  for(size_t i=0;i<assignment.count;++i)atoms+=assignment.operators[i].count;
  if(syntax.operation) {
    if(meaning.native_action==no_native||meaning.native_action>=callbacks.leaf_action_count||
       syntax.operation->id!=meaning.operation_id||syntax.operation->candidates||
       !description_valid({syntax.operation,1,false},false,true,callbacks.terminals,alternatives,atoms,bool(callbacks.stream.group)))return false;
    for(size_t i=0;i<syntax.operation->count;++i)if(syntax.operation->atoms[i].lookahead)return false;
  }
  if(syntax.composed&&(!composition_parts_valid(*syntax.composed,*meaning.composed,callbacks)||
     !description_valid(*syntax.composed->opening,false,false,callbacks.terminals,alternatives,atoms,bool(callbacks.stream.group))))return false;
  return true;
}
status validation_operand(void*,token_stream const&,size_t&,size_t,uint64_t&) noexcept {return status::invalid;}
status validation_reduce(void*,uint16_t,uint32_t,token_range,uint64_t,uint64_t,uint64_t&) noexcept {return status::invalid;}
bool composition_entries_valid(expression_program const&,composition_syntax_description const&) noexcept;
bool program_valid(expression_program const& p,validation_callbacks const& callbacks) noexcept {
  if(!p.binary_syntax||!p.binary_meaning||!p.operands||!p.operand_meaning||
     bool(callbacks.compositions)!=bool(callbacks.composition_count)||callbacks.composition_count>max_alternatives||
     !operands_valid(*p.operands,*p.operand_meaning,callbacks,p.binary_syntax->count!=0,true)||
     bool(p.conditional_syntax)!=bool(p.conditional_meaning)||bool(p.sequence_syntax)!=bool(p.sequence_meaning)||
     bool(p.assignment_syntax)!=bool(p.assignment_meaning)||bool(p.postfix_syntax)!=bool(p.postfix_meaning)||
     (p.sequence_syntax&&!p.conditional_syntax)||(p.assignment_syntax&&!p.sequence_syntax)||
     (p.postfix_syntax&&!p.assignment_syntax))return false;
  // Reuse the binary driver's complete compiled preflight. Zero work exits
  // before any operand, token, terminal or guard callback can execute.
  const binary_callbacks validation{validation_operand,validation_reduce,nullptr,callbacks.terminals,nullptr,callbacks.binary_action_count};
  binary_budget no_work{0,max_binary_depth};size_t cursor{};uint64_t value{};
  if(parse_binary(*p.binary_syntax,*p.binary_meaning,callbacks.stream,cursor,0,value,validation,no_work)!=status::exhausted)return false;
  if(p.conditional_syntax&&!conditional_valid(*p.conditional_syntax,*p.conditional_meaning,callbacks))return false;
  if(p.sequence_syntax&&!sequence_valid(*p.sequence_syntax,*p.sequence_meaning,*p.conditional_syntax,callbacks))return false;
  if(p.assignment_syntax&&!assignment_valid(*p.assignment_syntax,*p.assignment_meaning,*p.conditional_syntax,*p.sequence_syntax,callbacks))return false;
  if(p.postfix_syntax&&!postfix_valid(*p.postfix_syntax,*p.postfix_meaning,*p.conditional_syntax,
    *p.sequence_syntax,*p.assignment_syntax,callbacks))return false;
  for(size_t i=0;i<callbacks.composition_count;++i) {
    const auto& binding=callbacks.compositions[i];
    if(!binding.syntax||!binding.meaning||!composition_parts_valid(*binding.syntax,*binding.meaning,callbacks)||
       !composition_entries_valid(p,*binding.syntax))return false;
  }
  return true;
}
bool composition_parts_valid(composition_syntax_description const& syntax,
    composition_semantic_description const& meaning,validation_callbacks const& callbacks) noexcept {
  if(!syntax.items||!syntax.count||syntax.count>max_alternatives||
     meaning.count!=syntax.count||!meaning.item_actions||!syntax.opening||!syntax.closing||
     bool(syntax.separator)!=(syntax.count>1||syntax.repeated))return false;
  const auto action_valid=[&](uint16_t action) noexcept {
    return action==no_native||(callbacks.leaf&&action<callbacks.leaf_action_count);
  };
  if(!action_valid(meaning.before_action)||!action_valid(meaning.after_action)||
     !action_valid(meaning.repeat_before_action)||!action_valid(meaning.repeat_after_action)||
     !action_valid(meaning.prefix_before_action)||!action_valid(meaning.prefix_after_action)||
     (!syntax.repeated&&(meaning.repeat_before_action!=no_native||meaning.repeat_after_action!=no_native))||
     (!syntax.prefix&&(meaning.prefix_before_action!=no_native||meaning.prefix_after_action!=no_native)))return false;
  size_t alternatives{},atoms{};
  const auto component=[&](syntax_description const& part) noexcept {
    if(!description_valid(part,false,false,callbacks.terminals,alternatives,atoms,bool(callbacks.stream.group)))return false;
    for(size_t i=0;i<part.count;++i)for(size_t j=0;j<part.alternatives[i].count;++j)
      if(part.alternatives[i].atoms[j].lookahead)return false;
    return true;
  };
  if(!component(*syntax.opening)||!component(*syntax.closing)||(syntax.separator&&!component(*syntax.separator)))return false;
  if(syntax.prefix) {
    const auto& prefix=*syntax.prefix;
    if(syntax.count!=1||syntax.items[0].entry==composition_entry::syntax||
       unsigned(prefix.entry)>=unsigned(composition_entry::syntax)||!prefix.opening||!prefix.closing||
       !component(*prefix.opening)||!component(*prefix.closing))return false;
  }
  for(size_t i=0;i<syntax.count;++i) {
    const auto& item=syntax.items[i];
    if(unsigned(item.entry)>unsigned(composition_entry::syntax)||!action_valid(meaning.item_actions[i]))return false;
    if(item.entry==composition_entry::syntax) {
      if(!item.syntax||!component(*item.syntax))return false;
    } else if(item.syntax)return false;
  }
  if(syntax.repeated) {
    const auto& repeat=*syntax.repeated;
    if(!repeat.maximum||repeat.minimum>repeat.maximum||
       unsigned(repeat.entry)>=unsigned(composition_entry::syntax)||
       (repeat.header&&(!repeat.minimum||!component(*repeat.header))))return false;
  }
  return true;
}
bool composition_entries_valid(expression_program const& p,composition_syntax_description const& syntax) noexcept {
  const auto entry=[&](composition_entry value) noexcept {
    return (value!=composition_entry::conditional||p.conditional_syntax)&&
      (value!=composition_entry::assignment||p.assignment_syntax)&&(value!=composition_entry::sequence||p.sequence_syntax);
  };
  for(size_t i=0;i<syntax.count;++i)if(!entry(syntax.items[i].entry))return false;
  if(syntax.prefix&&!entry(syntax.prefix->entry))return false;
  return !syntax.repeated||entry(syntax.repeated->entry);
}
bool composition_valid(expression_program const& p,composition_syntax_description const& syntax,
    composition_semantic_description const& meaning,validation_callbacks const& callbacks) noexcept {
  return program_valid(p,callbacks)&&composition_parts_valid(syntax,meaning,callbacks)&&composition_entries_valid(p,syntax);
}
struct chosen_head {
  operand_binding const* binding{};
  token_range range{};
};
struct expression_state;
status composition_match(expression_state&,syntax_description const&,size_t,size_t,
    uint32_t&,token_range&) noexcept;
struct expression_state {
  binary_syntax_description const& binary_syntax;
  binary_semantic_description const& binary_semantics;
  operand_syntax_description const& syntax;
  operand_semantic_description const& semantics;
  token_stream stream;
  expression_callbacks const& callbacks;
  binary_budget& budget;
  size_t maximum_group_depth{},maximum_operand_depth{},group_depth{},prefix_depth{},operand_depth{};
  conditional_syntax_description const* conditional_syntax{};
  conditional_semantic_binding const* conditional_meaning{};
  sequence_syntax_description const* sequence_syntax{};
  sequence_semantic_binding const* sequence_meaning{};
  assignment_syntax_description const* assignment_syntax{};
  binary_semantic_description const* assignment_meaning{};
  postfix_syntax_description const* postfix_syntax{};
  postfix_semantic_binding const* postfix_meaning{};

  bool charge() noexcept {
    if(budget.steps==budget.maximum_steps)return false;
    ++budget.steps;return true;
  }
  status report(expression_problem problem,status outcome,operand_phase phase,
      chosen_head const& head,size_t cursor,size_t end) noexcept {
    if(callbacks.diagnose)callbacks.diagnose(callbacks.user,
      {problem,outcome,phase,head.binding?head.binding->head_id:0,head.range,cursor,end});
    return outcome;
  }
  // Keep ALL-match scratch off recursive operand/binary frames, including
  // optimized builds. Only the selected binding and consumed range survive.
  [[gnu::noinline]] status probe(operand_phase phase,size_t first,size_t end,
                                 chosen_head& out) noexcept {
    auto const& heads=phase_syntax(syntax,phase);
    if(!heads.count)return status::no_match;
    if(!charge())return status::exhausted;
    syntax_matches matches{};
    auto result=match(heads,stream,first,end,matches,callbacks.terminals);
    if(result!=status::matched)return result;
    if(!matches.count)return status::invalid;
    fact_value lexical{},observed{};lexical.words[1]=uint64_t(phase);
    for(size_t i=0;i<matches.count;++i){
      if(matches.matches[i].consumed<=first||matches.matches[i].consumed>end)return status::invalid;
      lexical.words[0]|=matches.matches[i].candidates;
    }
    bool present{};
    if(callbacks.observe){
      if(!charge())return status::exhausted;
      result=callbacks.observe(callbacks.user,phase,stream,first,end,matches,observed);
      if(!leaf_status(result))return status::invalid;
      if(result==status::native_error)return result;
      present=result==status::matched;
    }
    const input_view inputs[]{{&lexical,true,true},{&observed,callbacks.observe!=nullptr,present}};
    size_t selected{};
    result=select_clause(semantics.routes,semantics.route_count,inputs,2,selected);
    if(result!=status::matched)return result==status::no_match?status::invalid:result;
    auto const& binding=semantics.bindings[semantics.routes[selected].native_action];
    if(binding.phase!=phase)return status::invalid;
    for(size_t i=0;i<matches.count;++i)if(matches.matches[i].id==binding.head_id){
      out={&binding,{first,matches.matches[i].consumed,true}};return status::matched;
    }
    return status::invalid;
  }
  [[gnu::noinline]] status close(chosen_head const& head,size_t& cursor,size_t end) noexcept {
    if(!charge())return status::exhausted;
    syntax_matches matches{};
    const auto result=match(*head.binding->closing,stream,cursor,end,matches,callbacks.terminals);
    if(result!=status::matched)return result;
    if(!matches.count||matches.matches[0].consumed<=cursor||matches.matches[0].consumed>end)
      return status::invalid;
    cursor=matches.matches[0].consumed;return status::matched;
  }
  status leaf(uint16_t action,chosen_head const& head,uint64_t before,uint64_t child,
              uint64_t& out) noexcept {
    if(!charge())return status::exhausted;
    uint64_t value{};
    const auto result=callbacks.leaf(callbacks.user,action,head.binding->head_id,
      head.range,before,child,value);
    if(!leaf_status(result))return status::invalid;
    if(result==status::matched)out=value;
    return result;
  }
  static status operand_callback(void* opaque,token_stream const&,size_t& cursor,
      size_t end,uint64_t& value) noexcept {
    return static_cast<expression_state*>(opaque)->operand(cursor,end,value);
  }
  static status reduce_callback(void* opaque,uint16_t action,uint32_t id,
      token_range operation,uint64_t lhs,uint64_t rhs,uint64_t& out) noexcept {
    auto& self=*static_cast<expression_state*>(opaque);
    return self.callbacks.reduce(self.callbacks.user,action,id,operation,lhs,rhs,out);
  }
  static bool lexical_callback(void* opaque,token_stream const& tokens,size_t first,
                                size_t end) noexcept {
    auto& self=*static_cast<expression_state*>(opaque);
    return !self.callbacks.lexical_guard||
      self.callbacks.lexical_guard(self.callbacks.user,tokens,first,end);
  }
  status binary(size_t& cursor,size_t end,uint64_t& value) noexcept {
    const binary_callbacks leaves{operand_callback,reduce_callback,lexical_callback,
      callbacks.terminals,this,callbacks.binary_action_count};
    return parse_binary(binary_syntax,binary_semantics,stream,cursor,end,value,leaves,budget);
  }
  struct active_depth {
    size_t& value;
    explicit active_depth(size_t& target) noexcept:value(target){++value;}
    ~active_depth(){--value;}
  };
  [[gnu::noinline]] status tail(production const& part,size_t first,size_t end,
                                token_range& range) noexcept {
    if(!charge())return status::exhausted;
    syntax_matches matches{};
    const auto result=match({&part,1,false},stream,first,end,matches,callbacks.terminals);
    if(result!=status::matched)return result;
    if(matches.count!=1||matches.matches[0].id!=part.id||
       matches.matches[0].consumed<=first||matches.matches[0].consumed>end)return status::invalid;
    range={first,matches.matches[0].consumed,true};return status::matched;
  }
  status conditional_report(expression_problem problem,status outcome,
      token_range head,size_t cursor,size_t end) noexcept {
    if(callbacks.diagnose)callbacks.diagnose(callbacks.user,
      {problem,outcome,operand_phase::primary,conditional_meaning->opener_id,head,cursor,end});
    return outcome;
  }
  status conditional(size_t& cursor,size_t end,uint64_t& out) noexcept {
    size_t next=cursor;uint64_t test{};
    auto result=binary(next,end,test);
    if(result!=status::matched)return result;
    if(next==end){cursor=next;out=test;return status::matched;}
    token_range opening{};
    result=tail(*conditional_syntax->opener,next,end,opening);
    if(result==status::no_match){cursor=next;out=test;return status::matched;}
    if(result!=status::matched)
      return conditional_report(result==status::need_input?expression_problem::conditional_arm:
        expression_problem::grammar,result,opening,next,end);
    if(budget.depth==budget.maximum_depth||!charge())
      return conditional_report(expression_problem::grammar,status::exhausted,opening,next,end);
    active_depth depth{budget.depth};next=opening.end;
    if(next==end)return conditional_report(expression_problem::conditional_arm,status::need_input,opening,next,end);
    uint64_t yes{};
    result=sequence_syntax?sequence(next,end,yes):conditional(next,end,yes);
    if(result!=status::matched)return result;
    token_range separator{};
    result=tail(*conditional_syntax->separator,next,end,separator);
    if(result!=status::matched)
      return conditional_report(result==status::no_match||result==status::need_input?
        expression_problem::conditional_separator:expression_problem::grammar,result,opening,next,end);
    next=separator.end;
    if(next==end)return conditional_report(expression_problem::conditional_arm,status::need_input,opening,next,end);
    uint64_t no{};
    result=conditional(next,end,no);
    if(result!=status::matched)return result;
    if(!charge())return conditional_report(expression_problem::grammar,status::exhausted,opening,next,end);
    uint64_t value{};
    result=callbacks.reduce3(callbacks.user,conditional_meaning->native_action,
      conditional_meaning->opener_id,opening,separator,test,yes,no,value);
    if(!leaf_status(result))return status::invalid;
    if(result==status::matched){cursor=next;out=value;}
    return result;
  }
  status sequence_report(expression_problem problem,status outcome,
      token_range separator,size_t cursor,size_t end) noexcept {
    if(callbacks.diagnose)callbacks.diagnose(callbacks.user,
      {problem,outcome,operand_phase::primary,sequence_meaning->separator_id,separator,cursor,end});
    return outcome;
  }
  [[gnu::noinline]] status assignment_tail(size_t first,size_t end,uint32_t& id,
                                          token_range& range) noexcept {
    if(!charge())return status::exhausted;
    syntax_matches matches{};
    const auto result=match({assignment_syntax->operators,assignment_syntax->count,false},
      stream,first,end,matches,callbacks.terminals);
    if(result!=status::matched)return result;
    if(!matches.count)return status::invalid;
    size_t selected{};
    for(size_t i=0;i<matches.count;++i){
      if(matches.matches[i].consumed<=first||matches.matches[i].consumed>end)return status::invalid;
      if(matches.matches[i].consumed>matches.matches[selected].consumed)selected=i;
    }
    id=matches.matches[selected].id;range={first,matches.matches[selected].consumed,true};return status::matched;
  }
  status assignment_report(expression_problem problem,status outcome,uint32_t id,
      token_range operation,size_t cursor,size_t end) noexcept {
    if(callbacks.diagnose)callbacks.diagnose(callbacks.user,
      {problem,outcome,operand_phase::primary,id,operation,cursor,end});
    return outcome;
  }
  status assignment(size_t& cursor,size_t end,uint64_t& out) noexcept {
    size_t next=cursor;uint64_t left{};
    auto result=conditional(next,end,left);
    if(result!=status::matched)return result;
    if(next==end){cursor=next;out=left;return status::matched;}
    uint32_t id{};token_range operation{};
    result=assignment_tail(next,end,id,operation);
    if(result==status::no_match){cursor=next;out=left;return status::matched;}
    if(result!=status::matched)
      return assignment_report(result==status::need_input?expression_problem::assignment_arm:
        expression_problem::grammar,result,id,operation,next,end);
    if(budget.depth==budget.maximum_depth||!charge())
      return assignment_report(expression_problem::grammar,status::exhausted,id,operation,next,end);
    active_depth depth{budget.depth};next=operation.end;
    if(next==end)return assignment_report(expression_problem::assignment_arm,status::need_input,id,operation,next,end);
    uint64_t right{};
    result=assignment(next,end,right);
    if(result!=status::matched){
      if(result==status::no_match||result==status::need_input)
        return assignment_report(expression_problem::assignment_arm,result,id,operation,next,end);
      return result;
    }
    uint16_t action=no_native;
    for(size_t i=0;i<assignment_meaning->count;++i)
      if(assignment_meaning->bindings[i].operator_id==id)action=assignment_meaning->bindings[i].native_action;
    if(action==no_native)return assignment_report(expression_problem::grammar,status::invalid,id,operation,next,end);
    if(!charge())return assignment_report(expression_problem::grammar,status::exhausted,id,operation,next,end);
    uint64_t value{};
    result=callbacks.reduce(callbacks.user,action,id,operation,left,right,value);
    if(!leaf_status(result))return status::invalid;
    if(result==status::matched){cursor=next;out=value;}
    return result;
  }
  status sequence(size_t& cursor,size_t end,uint64_t& out) noexcept {
    size_t next=cursor;uint64_t value{};
    auto result=assignment_syntax?assignment(next,end,value):conditional(next,end,value);
    if(result!=status::matched)return result;
    while(next<end){
      token_range separator{};
      result=tail(*sequence_syntax->separator,next,end,separator);
      if(result==status::no_match)break;
      if(result!=status::matched)
        return sequence_report(expression_problem::grammar,result,separator,next,end);
      next=separator.end;
      if(next==end)return sequence_report(expression_problem::sequence_arm,status::need_input,separator,next,end);
      uint64_t rhs{};
      result=assignment_syntax?assignment(next,end,rhs):conditional(next,end,rhs);
      if(result!=status::matched){
        if(result==status::no_match||result==status::need_input)
          return sequence_report(expression_problem::sequence_arm,result,separator,next,end);
        return result;
      }
      if(!charge())return sequence_report(expression_problem::grammar,status::exhausted,separator,next,end);
      uint64_t reduced{};
      result=callbacks.reduce(callbacks.user,sequence_meaning->native_action,
        sequence_meaning->separator_id,separator,value,rhs,reduced);
      if(!leaf_status(result))return status::invalid;
      if(result!=status::matched)return result;
      value=reduced;
    }
    cursor=next;out=value;return status::matched;
  }
  status postfix_report(expression_problem problem,status outcome,token_range operation,
      size_t cursor,size_t end) noexcept {
    if(callbacks.diagnose)callbacks.diagnose(callbacks.user,
      {problem,outcome,operand_phase::primary,postfix_meaning->operation_id,operation,cursor,end});
    return outcome;
  }
  status postfix(size_t& cursor,size_t end,uint64_t& out) noexcept {
    size_t next=cursor;uint64_t value=out;
    while(next<end){
      token_range operation{};
      auto result=postfix_syntax->operation?tail(*postfix_syntax->operation,next,end,operation):status::no_match;
      // A partial postfix spelling can still be an operator at a lower
      // phase. Only complete postfix productions claim these tokens.
      if(result==status::no_match||result==status::need_input) {
        if(!postfix_syntax->composed)break;
        uint32_t id{};
        result=composition_match(*this,*postfix_syntax->composed->opening,next,end,id,operation);
        if(result==status::no_match||result==status::need_input)break;
        if(result!=status::matched)return postfix_report(expression_problem::grammar,result,operation,next,end);
        if(group_depth==maximum_group_depth||(maximum_operand_depth&&operand_depth==maximum_operand_depth))
          return postfix_report(expression_problem::group_depth,status::exhausted,operation,next,end);
        active_depth depth{group_depth},combined{operand_depth};
        auto child_cursor=next;uint64_t updated{};
        result=compose(*postfix_syntax->composed,*postfix_meaning->composed,child_cursor,end,updated,value);
        if(result!=status::matched)return result;
        next=child_cursor;value=updated;continue;
      }
      if(result!=status::matched)
        return postfix_report(expression_problem::grammar,result,operation,next,end);
      if(!charge())return postfix_report(expression_problem::grammar,status::exhausted,operation,next,end);
      uint64_t updated{};
      result=callbacks.leaf(callbacks.user,postfix_meaning->native_action,postfix_meaning->operation_id,
        operation,0,value,updated);
      if(!leaf_status(result))return status::invalid;
      if(result!=status::matched)return result;
      next=operation.end;value=updated;
    }
    cursor=next;out=value;return status::matched;
  }
  status entry(composition_entry level,size_t& cursor,size_t end,uint64_t& out) noexcept {
    switch(level) {
      case composition_entry::binary:return binary(cursor,end,out);
      case composition_entry::conditional:return conditional(cursor,end,out);
      case composition_entry::assignment:return assignment(cursor,end,out);
      case composition_entry::sequence:return sequence(cursor,end,out);
      case composition_entry::syntax:return status::invalid;
    }
    return status::invalid;
  }
  status compose(composition_syntax_description const&,composition_semantic_description const&,
      size_t&,size_t,uint64_t&,uint64_t initial=0) noexcept;
  status operand(size_t& cursor,size_t end,uint64_t& out) noexcept {
    chosen_head head{};auto phase=operand_phase::prefix;
    if(!charge())return report(expression_problem::grammar,status::exhausted,phase,head,cursor,end);
    if(callbacks.operand_guard&&
       !callbacks.operand_guard(callbacks.user,phase,stream,cursor,end))return status::native_error;
    auto result=probe(phase,cursor,end,head);
    if(result==status::need_input)
      return report(expression_problem::operand,result,phase,head,cursor,end);
    if(result==status::no_match){
      phase=operand_phase::primary;
      if(callbacks.operand_guard&&
         !callbacks.operand_guard(callbacks.user,phase,stream,cursor,end))return status::native_error;
      result=probe(phase,cursor,end,head);
      if(result==status::no_match||result==status::need_input)
        return report(expression_problem::operand,result,phase,head,cursor,end);
    }
    if(result!=status::matched){
      if(result==status::blocked||result==status::native_error)return result;
      return report(expression_problem::grammar,result,phase,head,cursor,end);
    }
    size_t next=head.range.end;uint64_t value{};
    auto const& binding=*head.binding;
    if(binding.form==operand_form::atom){
      result=leaf(binding.value_action,head,0,0,value);
    }else if(binding.form==operand_form::prefix){
      if(prefix_depth==budget.maximum_depth||
         (maximum_operand_depth&&operand_depth==maximum_operand_depth))
        return report(expression_problem::prefix_depth,status::exhausted,phase,head,cursor,end);
      active_depth depth{prefix_depth},combined{operand_depth};uint64_t before{},child{};
      if(binding.before_action!=no_native){
        result=leaf(binding.before_action,head,0,0,before);
        if(result!=status::matched)return result;
      }
      result=operand(next,end,child);
      if(result==status::matched)result=leaf(binding.value_action,head,before,child,value);
    }else if(binding.form==operand_form::group){
      if(group_depth==maximum_group_depth||
         (maximum_operand_depth&&operand_depth==maximum_operand_depth))
        return report(expression_problem::group_depth,status::exhausted,phase,head,cursor,end);
      active_depth depth{group_depth},combined{operand_depth};uint64_t child{};
      result=sequence_syntax?sequence(next,end,child):conditional_syntax?conditional(next,end,child):binary(next,end,child);
      if(result!=status::matched)return result;
      result=close(head,next,end);
      if(result!=status::matched)
        return report(expression_problem::closing,result,phase,head,next,end);
      if(binding.value_action==no_native)value=child;
      else result=leaf(binding.value_action,head,0,child,value);
    }else{
      if(group_depth==maximum_group_depth||(maximum_operand_depth&&operand_depth==maximum_operand_depth))
        return report(expression_problem::group_depth,status::exhausted,phase,head,cursor,end);
      active_depth depth{group_depth},combined{operand_depth};
      const auto& selected=callbacks.compositions[binding.composition_index];
      next=cursor;result=compose(*selected.syntax,*selected.meaning,next,end,value);
    }
    if(result==status::matched&&postfix_syntax&&binding.form!=operand_form::prefix)
      result=postfix(next,end,value);
    if(result==status::matched){cursor=next;out=value;}
    return result;
  }
};
status composition_report(expression_state& state,expression_problem problem,status result,
    size_t item,token_range range,size_t cursor,size_t end) noexcept {
  if(state.callbacks.diagnose)state.callbacks.diagnose(state.callbacks.user,
    {problem,result,operand_phase::primary,uint32_t(item),range,cursor,end});
  return result;
}
[[gnu::noinline]] status composition_match(expression_state& state,syntax_description const& syntax,
    size_t first,size_t end,uint32_t& id,token_range& range) noexcept {
  if(!state.charge())return status::exhausted;
  syntax_matches matches{};
  const auto result=match(syntax,state.stream,first,end,matches,state.callbacks.terminals);
  if(result!=status::matched)return result;
  if(!matches.count||matches.matches[0].consumed<=first||matches.matches[0].consumed>end)return status::invalid;
  id=matches.matches[0].id;range={first,matches.matches[0].consumed,true};return status::matched;
}
status composition_leaf(expression_state& state,uint16_t action,uint32_t id,token_range range,
    uint64_t before,uint64_t child,uint64_t& out) noexcept {
  if(!state.charge())return status::exhausted;
  uint64_t value{};
  const auto result=state.callbacks.leaf(state.callbacks.user,action,id,range,before,child,value);
  if(!leaf_status(result))return status::invalid;
  if(result==status::matched)out=value;
  return result;
}
status optional_composition_prefix(expression_state& state,composition_syntax_description const& syntax,
    composition_semantic_description const& meaning,size_t& next,size_t end,uint64_t& accumulated) noexcept {
  if(!syntax.prefix)return status::matched;
  const auto& prefix=*syntax.prefix;uint32_t opening_id{};token_range opening{};
  auto result=composition_match(state,*prefix.opening,next,end,opening_id,opening);
  if(result==status::no_match)return status::matched;
  if(result!=status::matched)
    return composition_report(state,expression_problem::composition_open,result,0,opening,next,end);
  next=opening.end;
  if(meaning.prefix_before_action!=no_native) {
    result=composition_leaf(state,meaning.prefix_before_action,opening_id,opening,accumulated,0,accumulated);
    if(result!=status::matched)return result;
  }
  const auto first=next;uint64_t child{};
  result=state.entry(prefix.entry,next,end,child);
  if(result!=status::matched)return result;
  if(next<=first||next>end)return status::invalid;
  const token_range body{first,next,true};uint32_t closing_id{};token_range closing{};
  result=composition_match(state,*prefix.closing,next,end,closing_id,closing);
  if(result!=status::matched)
    return composition_report(state,expression_problem::composition_close,result,0,closing,next,end);
  next=closing.end;
  if(meaning.prefix_after_action!=no_native)
    return composition_leaf(state,meaning.prefix_after_action,closing_id,body,accumulated,child,accumulated);
  return status::matched;
}
status expression_state::compose(composition_syntax_description const& syntax,
    composition_semantic_description const& meaning,size_t& cursor,size_t end,uint64_t& value,uint64_t initial) noexcept {
  if(budget.depth==budget.maximum_depth||!charge())return status::exhausted;
  expression_state::active_depth depth{budget.depth};size_t next=cursor;uint64_t accumulated=initial;
  uint32_t id{};token_range range{};
  auto result=composition_match(*this,*syntax.opening,next,end,id,range);
  if(result!=status::matched)return composition_report(*this,expression_problem::composition_open,result,0,range,next,end);
  next=range.end;
  if(meaning.before_action!=no_native) {
    result=composition_leaf(*this,meaning.before_action,id,range,accumulated,0,accumulated);
    if(result!=status::matched)return result;
  }
  result=optional_composition_prefix(*this,syntax,meaning,next,end,accumulated);
  if(result!=status::matched)return result;
  for(size_t i=0;i<syntax.count;++i) {
    const auto first=next;uint64_t child{};id=0;range={};
    const auto& item=syntax.items[i];
    switch(item.entry) {
      case composition_entry::binary:result=binary(next,end,child);break;
      case composition_entry::conditional:result=conditional(next,end,child);break;
      case composition_entry::assignment:result=assignment(next,end,child);break;
      case composition_entry::sequence:result=sequence(next,end,child);break;
      case composition_entry::syntax:
        result=composition_match(*this,*item.syntax,next,end,id,range);
        if(result==status::matched)next=range.end;
        break;
    }
    if(result!=status::matched) {
      if(item.entry!=composition_entry::syntax)return result;
      return composition_report(*this,expression_problem::composition_item,result,i,range,next,end);
    }
    if(next<=first||next>end)return status::invalid;
    range={first,next,true};
    if(meaning.item_actions[i]!=no_native) {
      result=composition_leaf(*this,meaning.item_actions[i],id,range,accumulated,child,accumulated);
      if(result!=status::matched)return result;
    } else if(item.entry!=composition_entry::syntax)accumulated=child;
    if(i+1<syntax.count) {
      range={};result=composition_match(*this,*syntax.separator,next,end,id,range);
      if(result!=status::matched)return composition_report(*this,expression_problem::composition_separator,result,i,range,next,end);
      next=range.end;
    }
  }
  if(syntax.repeated) {
    const auto& repeat=*syntax.repeated;size_t members{};
    for(;;) {
      range={};result=composition_match(*this,*syntax.closing,next,end,id,range);
      if(result==status::matched) {
        if(members<repeat.minimum)
          return composition_report(*this,expression_problem::composition_item,status::no_match,syntax.count+members,range,next,end);
        next=range.end;break;
      }
      if(result!=status::no_match)
        return composition_report(*this,expression_problem::composition_close,result,syntax.count+members,range,next,end);
      if(members==repeat.maximum)
        return composition_report(*this,expression_problem::composition_item,status::exhausted,syntax.count+members,{},next,end);
      range={};result=composition_match(*this,*syntax.separator,next,end,id,range);
      if(result!=status::matched)
        return composition_report(*this,expression_problem::composition_separator,result,syntax.count+members,range,next,end);
      next=range.end;range={next,next,true};uint32_t header_id{};
      if(repeat.header) {
        range={};result=composition_match(*this,*repeat.header,next,end,header_id,range);
        if(result!=status::matched)
          return composition_report(*this,expression_problem::composition_item,result,syntax.count+members,range,next,end);
        next=range.end;
      }
      if(meaning.repeat_before_action!=no_native) {
        result=composition_leaf(*this,meaning.repeat_before_action,header_id,range,accumulated,0,accumulated);
        if(result!=status::matched)return result;
      }
      result=optional_composition_prefix(*this,syntax,meaning,next,end,accumulated);
      if(result!=status::matched)return result;
      const auto first=next;uint64_t child{};
      result=entry(repeat.entry,next,end,child);
      if(result!=status::matched)return result;
      if(next<=first||next>end)return status::invalid;
      if(meaning.repeat_after_action!=no_native) {
        result=composition_leaf(*this,meaning.repeat_after_action,header_id,{first,next,true},accumulated,child,accumulated);
        if(result!=status::matched)return result;
      }
      ++members;
    }
  } else {
    range={};result=composition_match(*this,*syntax.closing,next,end,id,range);
    if(result!=status::matched)return composition_report(*this,expression_problem::composition_close,result,syntax.count,range,next,end);
    next=range.end;
  }
  if(meaning.after_action!=no_native) {
    result=composition_leaf(*this,meaning.after_action,id,range,accumulated,0,accumulated);
    if(result!=status::matched)return result;
  }
  cursor=next;value=accumulated;return status::matched;
}
} // namespace

status parse_composition(expression_program const& program,composition_syntax_description const& syntax,
    composition_semantic_description const& meaning,token_stream const& stream,size_t& cursor,
    size_t end,uint64_t& value,expression_callbacks const& callbacks,binary_budget& budget,
    size_t maximum_group_depth,size_t maximum_operand_depth) noexcept {
  const validation_callbacks checked{callbacks,stream};
  if(cursor>end||end>stream.count||(stream.count&&!stream.at)||maximum_group_depth>max_binary_depth||
     maximum_operand_depth>max_binary_depth||budget.maximum_steps>max_binary_steps||
     budget.maximum_depth>max_binary_depth||budget.steps>budget.maximum_steps||budget.depth>budget.maximum_depth||
     !composition_valid(program,syntax,meaning,checked))return status::invalid;
  auto fenced=stream;fenced.count=end;
  expression_state state{*program.binary_syntax,*program.binary_meaning,*program.operands,*program.operand_meaning,
    fenced,callbacks,budget,maximum_group_depth,maximum_operand_depth};
  state.conditional_syntax=program.conditional_syntax;state.conditional_meaning=program.conditional_meaning;
  state.sequence_syntax=program.sequence_syntax;state.sequence_meaning=program.sequence_meaning;
  state.assignment_syntax=program.assignment_syntax;state.assignment_meaning=program.assignment_meaning;
  state.postfix_syntax=program.postfix_syntax;state.postfix_meaning=program.postfix_meaning;
  return state.compose(syntax,meaning,cursor,end,value);
}

status parse_expression(expression_program const& program,token_stream const& stream,size_t& cursor,
    size_t end,uint64_t& value,expression_callbacks const& callbacks,binary_budget& budget,
    size_t maximum_group_depth,size_t maximum_operand_depth) noexcept {
  const validation_callbacks checked{callbacks,stream};
  if(cursor>end||end>stream.count||(stream.count&&!stream.at)||maximum_group_depth>max_binary_depth||
     maximum_operand_depth>max_binary_depth||budget.maximum_steps>max_binary_steps||
     budget.maximum_depth>max_binary_depth||budget.steps>budget.maximum_steps||budget.depth>budget.maximum_depth||
     !program_valid(program,checked))return status::invalid;
  auto fenced=stream;fenced.count=end;
  expression_state state{*program.binary_syntax,*program.binary_meaning,*program.operands,*program.operand_meaning,
    fenced,callbacks,budget,maximum_group_depth,maximum_operand_depth};
  state.conditional_syntax=program.conditional_syntax;state.conditional_meaning=program.conditional_meaning;
  state.sequence_syntax=program.sequence_syntax;state.sequence_meaning=program.sequence_meaning;
  state.assignment_syntax=program.assignment_syntax;state.assignment_meaning=program.assignment_meaning;
  state.postfix_syntax=program.postfix_syntax;state.postfix_meaning=program.postfix_meaning;
  size_t next=cursor;uint64_t result{};
  const auto outcome=state.entry(program.sequence_syntax?composition_entry::sequence:
    program.conditional_syntax?composition_entry::conditional:composition_entry::binary,next,end,result);
  if(outcome==status::matched){cursor=next;value=result;}
  return outcome;
}

status parse_expression(binary_syntax_description const& binary_syntax,
    binary_semantic_description const& binary_semantics,
    operand_syntax_description const& syntax,operand_semantic_description const& semantics,
    token_stream const& stream,size_t& cursor,size_t end,uint64_t& value,
    expression_callbacks const& callbacks,binary_budget& budget,size_t maximum_group_depth,
    size_t maximum_operand_depth) noexcept {
  const validation_callbacks checked{callbacks,stream};
  if(cursor>end||end>stream.count||(stream.count&&!stream.at)||
     maximum_group_depth>max_binary_depth||maximum_operand_depth>max_binary_depth||
     !operands_valid(syntax,semantics,checked,binary_syntax.count!=0))return status::invalid;
  auto fenced=stream;fenced.count=end;
  expression_state state{binary_syntax,binary_semantics,syntax,semantics,fenced,callbacks,
    budget,maximum_group_depth,maximum_operand_depth};
  return state.binary(cursor,end,value);
}
status parse_expression(binary_syntax_description const& binary_syntax,
    binary_semantic_description const& binary_semantics,
    operand_syntax_description const& syntax,operand_semantic_description const& semantics,
    conditional_syntax_description const& tail_syntax,conditional_semantic_binding const& tail_meaning,
    token_stream const& stream,size_t& cursor,size_t end,uint64_t& value,
    expression_callbacks const& callbacks,binary_budget& budget,size_t maximum_group_depth,
    size_t maximum_operand_depth) noexcept {
  const validation_callbacks checked{callbacks,stream};
  if(cursor>end||end>stream.count||(stream.count&&!stream.at)||
     maximum_group_depth>max_binary_depth||maximum_operand_depth>max_binary_depth||
     !operands_valid(syntax,semantics,checked,binary_syntax.count!=0)||!conditional_valid(tail_syntax,tail_meaning,checked))return status::invalid;
  auto fenced=stream;fenced.count=end;
  expression_state state{binary_syntax,binary_semantics,syntax,semantics,fenced,callbacks,
    budget,maximum_group_depth,maximum_operand_depth};
  state.conditional_syntax=&tail_syntax;state.conditional_meaning=&tail_meaning;
  return state.conditional(cursor,end,value);
}
status parse_expression(binary_syntax_description const& binary_syntax,
    binary_semantic_description const& binary_semantics,
    operand_syntax_description const& syntax,operand_semantic_description const& semantics,
    conditional_syntax_description const& tail_syntax,conditional_semantic_binding const& tail_meaning,
    sequence_syntax_description const& sequence_syntax,sequence_semantic_binding const& sequence_meaning,
    token_stream const& stream,size_t& cursor,size_t end,uint64_t& value,
    expression_callbacks const& callbacks,binary_budget& budget,size_t maximum_group_depth,
    size_t maximum_operand_depth) noexcept {
  const validation_callbacks checked{callbacks,stream};
  if(cursor>end||end>stream.count||(stream.count&&!stream.at)||
     maximum_group_depth>max_binary_depth||maximum_operand_depth>max_binary_depth||
     !operands_valid(syntax,semantics,checked,binary_syntax.count!=0)||!conditional_valid(tail_syntax,tail_meaning,checked)||
     !sequence_valid(sequence_syntax,sequence_meaning,tail_syntax,checked))return status::invalid;
  auto fenced=stream;fenced.count=end;
  expression_state state{binary_syntax,binary_semantics,syntax,semantics,fenced,callbacks,
    budget,maximum_group_depth,maximum_operand_depth};
  state.conditional_syntax=&tail_syntax;state.conditional_meaning=&tail_meaning;
  state.sequence_syntax=&sequence_syntax;state.sequence_meaning=&sequence_meaning;
  return state.sequence(cursor,end,value);
}
status parse_expression(binary_syntax_description const& binary_syntax,
    binary_semantic_description const& binary_semantics,
    operand_syntax_description const& syntax,operand_semantic_description const& semantics,
    conditional_syntax_description const& tail_syntax,conditional_semantic_binding const& tail_meaning,
    sequence_syntax_description const& sequence_syntax,sequence_semantic_binding const& sequence_meaning,
    assignment_syntax_description const& assignment_syntax,binary_semantic_description const& assignment_meaning,
    token_stream const& stream,size_t& cursor,size_t end,uint64_t& value,
    expression_callbacks const& callbacks,binary_budget& budget,size_t maximum_group_depth,
    size_t maximum_operand_depth) noexcept {
  const validation_callbacks checked{callbacks,stream};
  if(cursor>end||end>stream.count||(stream.count&&!stream.at)||
     maximum_group_depth>max_binary_depth||maximum_operand_depth>max_binary_depth||
     !operands_valid(syntax,semantics,checked,binary_syntax.count!=0)||!conditional_valid(tail_syntax,tail_meaning,checked)||
     !sequence_valid(sequence_syntax,sequence_meaning,tail_syntax,checked)||
     !assignment_valid(assignment_syntax,assignment_meaning,tail_syntax,sequence_syntax,checked))return status::invalid;
  auto fenced=stream;fenced.count=end;
  expression_state state{binary_syntax,binary_semantics,syntax,semantics,fenced,callbacks,
    budget,maximum_group_depth,maximum_operand_depth};
  state.conditional_syntax=&tail_syntax;state.conditional_meaning=&tail_meaning;
  state.sequence_syntax=&sequence_syntax;state.sequence_meaning=&sequence_meaning;
  state.assignment_syntax=&assignment_syntax;state.assignment_meaning=&assignment_meaning;
  return state.sequence(cursor,end,value);
}
status parse_expression(binary_syntax_description const& binary_syntax,
    binary_semantic_description const& binary_semantics,
    operand_syntax_description const& syntax,operand_semantic_description const& semantics,
    conditional_syntax_description const& tail_syntax,conditional_semantic_binding const& tail_meaning,
    sequence_syntax_description const& sequence_syntax,sequence_semantic_binding const& sequence_meaning,
    assignment_syntax_description const& assignment_syntax,binary_semantic_description const& assignment_meaning,
    postfix_syntax_description const& postfix_syntax,postfix_semantic_binding const& postfix_meaning,
    token_stream const& stream,size_t& cursor,size_t end,uint64_t& value,
    expression_callbacks const& callbacks,binary_budget& budget,size_t maximum_group_depth,
    size_t maximum_operand_depth) noexcept {
  const validation_callbacks checked{callbacks,stream};
  if(cursor>end||end>stream.count||(stream.count&&!stream.at)||
     maximum_group_depth>max_binary_depth||maximum_operand_depth>max_binary_depth||
     !operands_valid(syntax,semantics,checked,binary_syntax.count!=0)||!conditional_valid(tail_syntax,tail_meaning,checked)||
     !sequence_valid(sequence_syntax,sequence_meaning,tail_syntax,checked)||
     !assignment_valid(assignment_syntax,assignment_meaning,tail_syntax,sequence_syntax,checked)||
     !postfix_valid(postfix_syntax,postfix_meaning,tail_syntax,sequence_syntax,assignment_syntax,checked))return status::invalid;
  auto fenced=stream;fenced.count=end;
  expression_state state{binary_syntax,binary_semantics,syntax,semantics,fenced,callbacks,
    budget,maximum_group_depth,maximum_operand_depth};
  state.conditional_syntax=&tail_syntax;state.conditional_meaning=&tail_meaning;
  state.sequence_syntax=&sequence_syntax;state.sequence_meaning=&sequence_meaning;
  state.assignment_syntax=&assignment_syntax;state.assignment_meaning=&assignment_meaning;
  state.postfix_syntax=&postfix_syntax;state.postfix_meaning=&postfix_meaning;
  return state.sequence(cursor,end,value);
}
} // namespace ckit::grammar
