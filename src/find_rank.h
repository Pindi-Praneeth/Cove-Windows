#pragma once
#include "indexed_find_policy.h"
#include <algorithm>
#include <tuple>

namespace cove::ranking {
enum class Category {App,Action,Website,Setting,Theme,File};
enum Tier {Exact,Prefix,WordPrefix,Token,Weak,Missing};
struct Query {
    indexed::NameQuery query;
    explicit Query(std::wstring_view q):query(indexed::Trim(std::wstring(q))){}
    int Label(std::wstring_view name,bool filename=false) const {
        const auto n=indexed::Fold(name);
        const auto& q=query.folded;
        if(q.empty())return Missing;
        if(n==q)return Exact;
        if(filename){
            const auto dot=n.find_last_of(L'.');
            if(dot!=n.npos&&n.substr(0,dot)==q)return Exact;
        }
        if(n.starts_with(q))return Prefix;
        for(size_t i=1;i<n.size();++i)
            if(!indexed::TokenChar(n[i-1])&&indexed::TokenChar(n[i])&&
                std::wstring_view(n).substr(i).starts_with(q))return WordPrefix;
        if(query.MatchesFolded(n))return Token;
        return n.find(q)!=n.npos?Weak:Missing;
    }
    int Match(std::wstring_view name,std::wstring_view detail={},std::wstring_view alias={},bool filename=false) const {
        const auto primary=Label(name,filename);
        const auto alternative=Label(alias);
        // Explicit, maintained aliases may be exact; explanatory text is
        // always weak, irrespective of its position within the description.
        const auto description=Label(detail);
        return (std::min)({primary,alternative,description<Missing?static_cast<int>(Weak):static_cast<int>(Missing)});
    }
};
struct Key {
    int tier=Missing;
    Category category=Category::File;
    std::wstring name;
    int id=0;
    bool operator<(const Key& other)const {
        return std::tie(tier,category,name,id)<std::tie(other.tier,other.category,other.name,other.id);
    }
};
struct Row {
    Key key;
    size_t source=0;
    bool external=false;
    bool website=false;
};
inline std::vector<int> Ids(const std::vector<Row>& rows){
    std::vector<int> ids;ids.reserve(rows.size());
    for(const auto& row:rows)ids.push_back(row.key.id);
    return ids;
}
// Freeze the displayed order during a press/drag so asynchronous ranking
// cannot move the control underneath a deliberate pointer interaction.
inline void PreserveShown(std::vector<Row>& rows,const std::vector<int>& shown){
    std::stable_sort(rows.begin(),rows.end(),[&](const Row& a,const Row& b){
        return std::find(shown.begin(),shown.end(),a.key.id)<std::find(shown.begin(),shown.end(),b.key.id);
    });
}
}
