#include "../src/shelf_thumbnail_policy.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <map>
#include <vector>
using namespace sys::shelfthumb;
int main(){
 static_assert(Requested(false,false)==128&&Requested(false,true)==320&&Requested(true,true)==1024);
 static_assert(Bytes(320,320)==409600&&Bytes(1024,1024)==4194304);
 static_assert(PendingPixelBudget==17399808);
 assert(!Within(321,320,320)&&Within(320,107,320)&&!Bytes(2048,2048));
 assert(PendingAllowed(23,1,true)&&!PendingAllowed(24,1,false)&&!PendingAllowed(10,2,true));
 auto wide=Contain(150,70,300,100), portrait=Contain(150,70,100,300);
 assert(std::abs(wide.w-150)<.01f&&std::abs(wide.h-50)<.01f&&std::abs(wide.y-10)<.01f);
 assert(std::abs(portrait.h-70)<.01f&&std::abs(portrait.w-70/3.f)<.01f);
 struct Entry{size_t bytes;uint64_t access;};std::map<int,Entry> cache;
 std::vector<int> evicted;
 for(int i=0;i<4;++i)cache[i]={Bytes(1024,1024),uint64_t(i)};
 cache[0].access=5;
 Reserve(cache,Bytes(320,320),[&](int k){evicted.push_back(k);});
 assert(evicted.size()==1&&evicted[0]==1&&cache.count(0));
 cache[4]={Bytes(320,320),6};
 size_t total=0;for(auto& e:cache)total+=e.second.bytes;assert(total<=DeviceBudget);
 cache.clear();evicted.clear();
 for(size_t i=0;i<DeviceEntries;++i)cache[int(i)]={0,uint64_t(i)};
 Reserve(cache,0,[&](int k){evicted.push_back(k);});
 assert(cache.size()==DeviceEntries-1&&evicted[0]==0);
 std::cout<<"Shelf thumbnail dimensions, aspect containment, pending limits and LRU cache: PASS\n";
}
