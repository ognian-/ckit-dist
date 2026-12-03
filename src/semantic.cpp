#include <ckit/semantic.hpp>
#include <ogi/storage_geometry.hpp>
#include "grammar_detail.hpp"

namespace ckit::semantic {
namespace {
using grammar::status;
constexpr uint8_t child_bits = (1u << max_children)-1;
bool routes_valid(grammar::clause const* routes,size_t count,size_t targets,
                  bool prefix,uint8_t mask=0) noexcept {
  if(!grammar::detail::clauses_valid(routes,count,1))return false;
  for(size_t i=0;i<count;++i) {
    const auto& route=routes[i];
    if(route.native_action==grammar::no_native||route.native_action>=targets||
       route.copy_input!=grammar::no_input||route.emit||route.narrow)return false;
    if(prefix)for(size_t p=0;p<route.count;++p) {
      const auto& predicate=route.predicates[p];
      if(predicate.word>=max_children||!(mask&(1u<<predicate.word)))return false;
    }
  }
  return true;
}
bool description_valid(description const& d,bindings const& b) noexcept {
  if(!b.read||!d.recipes||!d.recipe_count||d.recipe_count>grammar::max_alternatives||
     b.action_count>grammar::no_native||b.sequence_action_count>grammar::no_native||
     !routes_valid(d.routes,d.route_count,d.recipe_count,false))return false;
  for(size_t i=0;i<d.recipe_count;++i) {
    const auto& recipe=d.recipes[i];
    if((recipe.prefix_mask&~child_bits)||!recipe.tails||!recipe.tail_count||
       recipe.tail_count>grammar::max_alternatives||
       !routes_valid(recipe.routes,recipe.route_count,recipe.tail_count,true,recipe.prefix_mask))return false;
    for(size_t j=0;j<recipe.tail_count;++j) {
      const auto& tail=recipe.tails[j];const auto& result=tail.result;
      if((tail.child_mask&~child_bits)||(tail.child_mask&recipe.prefix_mask)||
         unsigned(result.kind)>unsigned(result_kind::native_sequence))return false;
      const auto visited=uint8_t(recipe.prefix_mask|tail.child_mask);
      const bool copies=result.kind==result_kind::copy||result.kind==result_kind::truth;
      if(copies ? result.slot>=max_children||!(visited&(1u<<result.slot)) : result.slot!=no_slot)return false;
      if(result.kind==result_kind::native_sequence) {
        if(recipe.prefix_mask||tail.child_mask||!b.sequence_child||!b.sequence_fold||
           result.action==grammar::no_native||result.action>=b.sequence_action_count)return false;
      } else if(result.kind==result_kind::native||result.kind==result_kind::native_literal) {
        if(!b.reduce||result.action==grammar::no_native||result.action>=b.action_count)return false;
      } else if(result.action!=grammar::no_native)return false;
      if(result.rejection!=status::no_match&&
         (result.kind!=result_kind::reject||result.rejection!=status::invalid))return false;
    }
  }
  return true;
}
bool workspace_valid(workspace w,size_t count,uint64_t const& output,budget const& work) noexcept {
  if(!count||w.count<count||!w.values||!w.states)return false;
  ogi::address_range values{},states{},result{},counter{};
  return ogi::checked_storage_range(w.values,w.count,sizeof(uint64_t),1,values)&&
    ogi::checked_storage_range(w.states,w.count,sizeof(uint8_t),1,states)&&
    ogi::checked_storage_range(&output,1,sizeof(uint64_t),1,result)&&
    ogi::checked_storage_range(&work,1,sizeof(budget),1,counter)&&
    !ogi::address_ranges_overlap(values,states)&&!ogi::address_ranges_overlap(values,result)&&
    !ogi::address_ranges_overlap(states,result)&&!ogi::address_ranges_overlap(counter,result)&&
    !ogi::address_ranges_overlap(counter,values)&&!ogi::address_ranges_overlap(counter,states);
}
status callback_status(status s) noexcept {
  return s==status::matched||s==status::blocked||s==status::invalid||s==status::native_error?s:status::invalid;
}
struct selected_node {
  node_recipe const* recipe{};
  node_id children[max_children]{no_node,no_node,no_node};
  size_t sequence_count{};
};
struct state {
  description const& description_;
  bindings const& bindings_;
  size_t count;
  workspace scratch;
  budget& work;
  bool charge() noexcept {
    if(work.steps==work.maximum_steps)return false;
    ++work.steps;return true;
  }
  // Observation/match scratch retires before descending another node.
  [[gnu::noinline]] outcome select_node(node_id id,selected_node& selected) noexcept {
    node_view observed{};
    auto result=callback_status(bindings_.read(bindings_.user,id,observed));
    if(result!=status::matched)return {result,id};
    if(!charge())return {status::exhausted,id};
    const grammar::input_view input{&observed.facts,true,true};size_t row{};
    result=grammar::select_clause(description_.routes,description_.route_count,&input,1,row);
    if(result!=status::matched)return {status::invalid,id};
    selected.recipe=description_.recipes+description_.routes[row].native_action;
    for(size_t i=0;i<max_children;++i)selected.children[i]=observed.children[i];
    selected.sequence_count=observed.sequence_count;
    return {status::matched,id};
  }
  [[gnu::noinline]] outcome select_tail(node_id id,node_recipe const& recipe,
      uint64_t const* values,continuation const*& selected) noexcept {
    if(!charge())return {status::exhausted,id};
    fact_value facts{};
    for(size_t i=0;i<max_children;++i)if(recipe.prefix_mask&(1u<<i))facts.words[i]=values[i];
    const grammar::input_view input{&facts,true,true};size_t row{};
    const auto result=grammar::select_clause(recipe.routes,recipe.route_count,&input,1,row);
    if(result!=status::matched)return {status::invalid,id};
    selected=recipe.tails+recipe.routes[row].native_action;return {status::matched,id};
  }
  outcome walk(node_id,uint64_t&) noexcept;
  outcome children(node_id parent,node_id const* ids,uint8_t mask,uint64_t* values) noexcept {
    for(uint8_t slot=0;slot<max_children;++slot)if(mask&(1u<<slot)) {
      if(!charge())return {status::exhausted,parent};
      const auto child=ids[slot];
      if(child>=count)return {status::invalid,parent};
      if(bindings_.edge) {
        const auto result=callback_status(bindings_.edge(bindings_.user,parent,slot,child));
        if(result!=status::matched)return {result,parent};
      }
      const auto result=walk(child,values[slot]);
      if(result.status!=status::matched)return result;
    }
    return {status::matched,parent};
  }
  outcome sequence(node_id parent,size_t size,result_recipe const& meaning,uint64_t& value) noexcept {
    // The caller's ordinary result charge covers begin. Child entry/memo and
    // recursion use walk(), so no fold can renew the shared work allowance.
    value=meaning.value;
    auto folded=callback_status(bindings_.sequence_fold(bindings_.user,meaning.action,
      sequence_phase::begin,parent,0,0,value));
    if(folded!=status::matched)return {folded,parent};
    for(size_t ordinal=0;ordinal<size;++ordinal) {
      if(!charge())return {status::exhausted,parent};
      node_id child=no_node;
      const auto observed=callback_status(bindings_.sequence_child(bindings_.user,parent,ordinal,child));
      if(observed!=status::matched)return {observed,parent};
      if(child>=count)return {status::invalid,parent};
      if(bindings_.edge) {
        const auto checked=callback_status(bindings_.edge(bindings_.user,parent,no_slot,child));
        if(checked!=status::matched)return {checked,parent};
      }
      uint64_t child_value{};
      const auto visited=walk(child,child_value);
      if(visited.status!=status::matched)return visited;
      if(!charge())return {status::exhausted,parent};
      folded=callback_status(bindings_.sequence_fold(bindings_.user,meaning.action,
        sequence_phase::element,parent,ordinal,child_value,value));
      if(folded!=status::matched)return {folded,parent};
    }
    if(!charge())return {status::exhausted,parent};
    folded=callback_status(bindings_.sequence_fold(bindings_.user,meaning.action,
      sequence_phase::end,parent,size,0,value));
    return {folded,parent};
  }
};
outcome state::walk(node_id id,uint64_t& output) noexcept {
  if(!charge())return {status::exhausted,id};
  if(scratch.states[id]==2){output=scratch.values[id];return {status::matched,id};}
  if(scratch.states[id]==1)return {status::invalid,id};
  if(work.depth==work.maximum_depth)return {status::exhausted,id};
  ++work.depth;scratch.states[id]=1;
  struct frame {
    state& owner;node_id id;
    ~frame(){if(owner.scratch.states[id]==1)owner.scratch.states[id]=0;--owner.work.depth;}
  } active{*this,id};
  selected_node selected{};
  auto result=select_node(id,selected);
  if(result.status!=status::matched)return result;
  const auto& recipe=*selected.recipe;uint64_t values[max_children]{};
  result=children(id,selected.children,recipe.prefix_mask,values);
  if(result.status!=status::matched)return result;
  continuation const* tail{};
  result=select_tail(id,recipe,values,tail);
  if(result.status!=status::matched)return result;
  result=children(id,selected.children,tail->child_mask,values);
  if(result.status!=status::matched)return result;
  if(!charge())return {status::exhausted,id};
  const auto& meaning=tail->result;uint64_t value{};
  switch(meaning.kind) {
    case result_kind::literal:value=meaning.value;break;
    case result_kind::copy:value=values[meaning.slot];break;
    case result_kind::truth:value=values[meaning.slot]!=0;break;
    case result_kind::native:
    case result_kind::native_literal: {
      const auto outcome=callback_status(bindings_.reduce(bindings_.user,meaning.action,id,values,
        uint8_t(recipe.prefix_mask|tail->child_mask),value));
      if(outcome!=status::matched)return {outcome,id};
      if(meaning.kind==result_kind::native_literal)value=meaning.value;
      break;
    }
    case result_kind::native_sequence: {
      result=sequence(id,selected.sequence_count,meaning,value);
      if(result.status!=status::matched)return result;
      break;
    }
    case result_kind::reject:return {meaning.rejection,id};
  }
  scratch.values[id]=value;scratch.states[id]=2;output=value;return {status::matched,id};
}
}

outcome execute(description const& d,bindings const& b,size_t node_count,node_id root,
                workspace scratch,budget& work,uint64_t& output) noexcept {
  if(!description_valid(d,b)||root>=node_count||!workspace_valid(scratch,node_count,output,work)||
     work.maximum_steps>max_steps||work.steps>work.maximum_steps||!work.maximum_depth||
     work.maximum_depth>max_depth||work.depth)return {grammar::status::invalid,no_node};
  for(size_t i=0;i<node_count;++i)scratch.states[i]=0;
  state evaluator{d,b,node_count,scratch,work};uint64_t value{};
  const auto result=evaluator.walk(root,value);
  if(result.status==grammar::status::matched)output=value;
  return result;
}
} // namespace ckit::semantic
