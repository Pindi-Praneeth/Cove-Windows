#include "../src/find_web.h"
#include "../src/find_rank.h"
#include <cassert>
using namespace cove;
using namespace cove::ranking;
int main(){
    std::vector<launch::Link> identities, saved={{L"Sample site",L"https://example.com/"},{L"Other",L"https://example.org/"},{L"Invalid",L"file:///a"}};
    RefreshWebsites(identities,saved);
    assert(identities.size()==2);
    const int id=kFirstWebsiteId;
    assert(ResolveWebsite(identities,saved,id)->name==L"Sample site");
    std::swap(saved[0],saved[1]);RefreshWebsites(identities,saved);
    assert(ResolveWebsite(identities,saved,id)->name==L"Sample site");
    saved[1].url=L"https://example.net/";RefreshWebsites(identities,saved);
    assert(!ResolveWebsite(identities,saved,id));
    assert(ResolveWebsite(identities,saved,id+2)->url==L"https://example.net/");
    assert(!ResolveWebsite(identities,saved,id-1));
    assert(!ResolveWebsite(identities,saved,id+3));
    const Query q(L"sample site");
    assert(q.Match(L"Sample site")==Exact);
    assert(q.Match(L"Unrelated",L"Sample site")==Weak);
    // Explicitly selected identity is validated before a mocked dispatch.
    int launches=0;
    auto mockOpen=[&](int selected){
        if(const auto* link=ResolveWebsite(identities,saved,selected)){
            assert(launch::ValidUrl(link->url));++launches;
        }
    };
    mockOpen(id);assert(launches==0);
    mockOpen(id+2);assert(launches==1);
}
