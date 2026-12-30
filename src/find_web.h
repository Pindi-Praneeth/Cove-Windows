#pragma once
#include "launch_links.h"

namespace cove::ranking {
inline constexpr int kFirstWebsiteId=20000;
inline bool ValidWebsite(const launch::Link& link){
    return launch::ValidName(link.name)&&launch::ValidUrl(link.url);
}
// Identity slots are assigned once per rendered query. Removed links are
// tombstones until the next query and can never be reused for a new target.
inline void RefreshWebsites(std::vector<launch::Link>& identities,const std::vector<launch::Link>& saved){
    for(const auto& link:saved){
        if(identities.size()>=launch::kMaxLinks)break;
        if(ValidWebsite(link)&&std::find(identities.begin(),identities.end(),link)==identities.end())
            identities.push_back(link);
    }
}
inline const launch::Link* ResolveWebsite(const std::vector<launch::Link>& identities,
    const std::vector<launch::Link>& saved,int id){
    if(id<kFirstWebsiteId)return nullptr;
    const auto slot=static_cast<size_t>(id-kFirstWebsiteId);
    if(slot>=identities.size())return nullptr;
    const auto& link=identities[slot];
    return ValidWebsite(link)&&std::find(saved.begin(),saved.end(),link)!=saved.end()?&link:nullptr;
}
}
