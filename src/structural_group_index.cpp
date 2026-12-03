#include <ckit/structural_group_index.hpp>
#include <ogi/storage_geometry.hpp>

namespace ckit {

group_index_status build_structural_group_index(size_t tokens,
    structural_group_source const& source,structural_group_index_entry* scratch,
    size_t capacity,structural_group_index& out) noexcept {
  if(!source.read||!source.count||source.count>__UINT32_MAX__||source.count-1>tokens)
    return group_index_status::invalid;
  if(source.count>capacity)return group_index_status::insufficient;
  ogi::address_range writes{},source_descriptor{},output{},previous{};
  if(!ogi::checked_storage_range(scratch,source.count,sizeof(*scratch),alignof(structural_group_index_entry),writes)||
     !ogi::checked_storage_range(&source,1,sizeof source,alignof(structural_group_source),source_descriptor)||
     !ogi::checked_storage_range(&out,1,sizeof out,alignof(structural_group_index),output)||
     !ogi::checked_storage_range(out.entries_,out.count_,sizeof(*scratch),alignof(structural_group_index_entry),previous)||
     ogi::address_ranges_overlap(writes,source_descriptor)||
     ogi::address_ranges_overlap(writes,output)||ogi::address_ranges_overlap(writes,previous))
    return group_index_status::invalid;
  for(size_t i=0;i<source.count;++i) {
    structural_group_descriptor next{};
    if(!source.read(source.context,i,next))return group_index_status::unavailable;
    if(unsigned(next.kind)>unsigned(grammarlet_kind::braces)||
       next.first_token>tokens||next.token_count>tokens-next.first_token)
      return group_index_status::invalid;
    if(!i) {
      if(next.kind!=grammarlet_kind::region||next.parent!=no_structural_group||
         next.first_token||next.token_count!=tokens)return group_index_status::invalid;
    } else {
      if(next.kind==grammarlet_kind::region||next.parent>=i||!next.token_count||
         (i>1&&next.first_token<=scratch[i-1].descriptor_.first_token))
        return group_index_status::invalid;
      auto& parent=scratch[next.parent];const auto& bounds=parent.descriptor_;
      const auto end=bounds.first_token+bounds.token_count;
      if(next.first_token<bounds.first_token||next.first_token>end||
         next.token_count>end-next.first_token||next.first_token<parent.child_limit_)
        return group_index_status::invalid;
      parent.child_limit_=next.first_token+next.token_count;
      for(unsigned kind=0;kind<4;++kind)
        scratch[i].ancestors_[kind]=unsigned(bounds.kind)==kind?next.parent:parent.ancestors_[kind];
    }
    scratch[i].descriptor_=next;scratch[i].child_limit_=next.first_token;
    if(!i)for(auto& parent:scratch[i].ancestors_)parent=no_structural_group;
  }
  out.entries_=scratch;out.count_=source.count;out.tokens_=tokens;
  return group_index_status::ready;
}

structural_group_descriptor const* structural_group_index::group(size_t ordinal) const noexcept {
  return ordinal<count_?&entries_[ordinal].descriptor_:nullptr;
}
uint32_t structural_group_index::opening(size_t token,grammarlet_kind kind) const noexcept {
  if(unsigned(kind)>unsigned(grammarlet_kind::braces))return no_structural_group;
  size_t low{},high=count_;
  while(low<high) {
    const auto middle=low+(high-low)/2;
    if(entries_[middle].descriptor_.first_token<token)low=middle+1;else high=middle;
  }
  // Only root and its first delimiter can share an opening-token position.
  for(;low<count_&&entries_[low].descriptor_.first_token==token;++low)
    if(entries_[low].descriptor_.kind==kind)return uint32_t(low);
  return no_structural_group;
}
uint32_t structural_group_index::ancestor(uint32_t ordinal,grammarlet_kind kind) const noexcept {
  return ordinal<count_&&unsigned(kind)<=unsigned(grammarlet_kind::braces)?
    entries_[ordinal].ancestors_[unsigned(kind)]:no_structural_group;
}

} // namespace ckit
